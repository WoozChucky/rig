// interp.h: the IR interpreter (issue #114), which runs compile-time code
// inside the compiler: #run (#115) and build.rig (#116) build on it.
//
// It runs the IR lowering makes (ir.h), the same the LLVM backend compiles,
// with the same meaning (spec 10.8, and 10.2 to 10.4): wrapping integers,
// IEEE 754 floats, saturating float-to-int casts, memmove copies. A program
// gives the same results interpreted as compiled.
//
// Its memory is native, laid out as the target's (10.3): a pointer is a
// plain address, so C's functions work on interpreted data directly.
// - Each IR_LOCAL is a slot on the interpreter's own data stack, 8 MB
//   (RIG_STACK_SIZE, as the compiler's thread), one slot per call whatever
//   block it's in, as the backend allocates every slot at the procedure's
//   entry. Each frame's bookkeeping is on that stack too, so endless
//   recursion always ends there, as the runtime error "stack overflow".
// - Globals are mapped into native memory from their bytes, their
//   relocations written as real addresses.
// - A Rig procedure's value is an address in a range of the compiler's own
//   code (rig_thunk_entries, thunk.h), which the interpreter maps back to
//   the procedure: distinct, stable and non-null, as the program's own
//   procedure values are. C that calls one fails the run (below). A call of
//   an address in that range that is no procedure's, or of a procedure only
//   declared, with no blocks (IR made by hand: on-demand lowering lowers
//   every body a run reaches before the run), fails: "call of an address
//   that isn't a procedure".
//
// C is called for real. A foreign procedure is found by its C name (the
// one #foreign libc "free" or #foreign raylib "Init" gives, or else its
// own) the first time it's needed (called, its value taken, a global's
// relocation written), and its value is that native address. A library's
// procedure (#foreign raylib, Ir_Proc.library) is found only in its
// library's dynamic file, the one rig build would find for it (library.h),
// loaded by its absolute path the first time any run needs one of its
// functions, in any of those ways, and kept loaded for the process's life,
// by its C name as it is (ir_windows_c_name's names are the C runtime's);
// a Linux system library's that its file doesn't export is then looked for
// as a libc procedure's is, but for interp_add_c_library's libraries, as
// glibc's libpthread.so.0 has its functions in libc.so.6. It fails when
// the library has no dynamic file ("#run can't call 'NAME': raylib has no
// dynamic library here (looked for lib/raylib.dll)"), when the file can't
// be loaded ("#run can't call 'NAME': raylib's dynamic library
// lib/raylib.dll can't be loaded: REASON"), or when the file doesn't
// export it ("'NAME' isn't in raylib's dynamic library lib/raylib.dll").
// A libc procedure is found:
// - on Windows, a standard C function is the compiler's own copy
//   (interp_c_library_function): the compiler's C runtime is linked in
//   statically, and compile-time printf must write into its stdout buffer,
//   memory malloc gives must be the heap free takes back; setlocale is a
//   wrapper of the compiler's that sets ucrtbase.dll's locale too, so
//   ucrtbase.dll's functions and a library's C follow the locale the
//   compiler's copies read (spec 10.8, issue #273); on Linux, only what
//   libc_nonshared.a links in statically is (atexit, at_quick_exit,
//   pthread_atfork), which libc.so.6 doesn't export;
// - anything else is the system's (os_find_c_function): kernel32.dll's or
//   ucrtbase.dll's on Windows (a time function of a time_t by its 64-bit
//   name, which the backend declares: ir_windows_c_name), libc's (and the
//   dynamic loader's it depends on), then libm's, on Linux;
// - then each library interp_add_c_library added, in order, by the same
//   name (bin/unit-tests --interpret's --c-library, a test's own C);
// - a name found nowhere fails, "'NAME' isn't in the C library at compile
//   time".
// A call of one, or of any non-null address outside the Rig procedures'
// range, goes through a thunk (thunk.h), the arguments typed by the
// callee's parameters and, past them, a variadic call's by their values'
// types; a null address fails, "null procedure call", as the compiled
// program's check does. A struct C takes or returns by value crosses as
// lowering made it for the host (c_abi.h, issue #236): its pieces are
// scalar arguments and results like any other, a ptr byval's bytes the
// thunk copies onto the stack, and a struct returned in memory comes back
// through the pointer passed first, so the thunk takes every result from
// rax, rdx, xmm0 and xmm1. C can't call back into the interpreter, so a C
// call given a Rig procedure, as any pointer argument, fixed or variadic,
// fails: "a Rig procedure can't be passed to C at compile time, for now".
// The IR can't tell a procedure-typed parameter from a *void, so both are
// refused, and so is a pointer or a procedure value inside a struct C takes
// by value, wherever it lies in it (Ir_Param.addresses). One C gets some
// other way (in memory a pointer argument points to, as an integer) isn't
// seen, but when C calls it, the call of C that is running fails the same
// way, and the C is left where it was (rig_c_called_rig). Outside a call of
// the run's, on a thread C made, say, the process ends with a message. On
// Windows a call of any C function but the compiler's own copies has the
// compiler's streams flushed before it and ucrtbase.dll's after it
// (os_before_c_call), so what a library prints comes out in order with the
// code's printf, as in the built program. A C function that ends the
// process (exit) ends the compiler, a library's exit after the compiler's
// own exit work, as the compiler's exit would (os_load_library).
//
// A #compiler procedure (spec 7.9) has no body and no C function: the
// compiler does it, in C++ (compiler_module.h does the Compiler module's).
// Its call goes neither to a frame nor through a thunk, but to a hook the
// interpreter is given (interp_set_compiler), with the call's IR arguments
// as they are: a struct or a string, parameter or result, is the address of
// its bytes in the interpreter's memory, which is native, so the hook reads
// and writes them in place. Without a hook, the call fails. A failure the
// hook gives fails the run as any other, with the frames of the calls that
// led there.
//
// The loop is iterative, with an explicit stack of frames: it never
// recurses in C++, so deep recursion in Rig can't overflow the compiler's
// own stack. There is no step limit: an endless loop runs until Ctrl-C.
//
// A failure (a runtime check's panic, the stack running out, a call the
// interpreter can't make, a C function that is nowhere, a failure the
// #compiler hook gives) stops the run, with its message and the chain of
// calls that led there, innermost first, for the caller to report as a
// compile-time error.

#pragma once

#include "ir.h"

// A frame of a failed run: a procedure of the source, and where it was, the
// failing instruction or the call it was waiting on.
struct Interp_Frame {
    String proc;   // its source_name
    Position pos;  // an instruction's position: its statement's first token, a check's place, or a #compiler
                   // call's callee name
};

struct Interp_Result {
    bool ok;
    Array<u64> results;          // ok: one per IR result, canonical bits (below)
    String message;              // failed: "division by zero", "stack overflow", ...
    bool panicked;               // failed by IR_PANIC, whose text, empty or not, is panic_text
    String panic_text;           // failed by IR_PANIC: its bytes as the program writes them; empty otherwise
    Array<Interp_Frame> frames;  // failed: innermost first, compiler-made procedures left out; none when
                                 // the run failed before it started (a program that can't run at all,
                                 // a C function run by itself, a first frame that doesn't fit)
};

// One compile-time world: a module's globals, its procedures' addresses, a
// data stack. Its fields are interp.cpp's own.
struct Interp;

// A new interpreter of m: allocates the RIG_STACK_SIZE data stack. Nothing
// of m is mapped until a run. Also installs, once per process, the crash
// hook that flushes C's streams when C crashes the compiler
// (os_flush_streams_on_crash): its signal handlers, and on Windows its
// exception filter and invalid-parameter handler, are process-wide.
// interp_free puts the global C locale back to "C" (os_c_locale_reset), so
// the next interpreter's runs start in "C", as a program does, whatever
// this one's set.
Interp *interp_new(Ir_Module *m);
void interp_free(Interp *in);

// Runs m->procs[proc] with args (one per IR param, hidden result pointers
// first) to its return or its failure; a foreign procedure, its C function
// called with them. Globals and procedures the module gained since the last
// run are mapped first. What results point into stays: the data stack
// until the next run, which starts it empty again; the globals until
// interp_free, every run seeing what earlier ones left there. The Strings
// of *result live in `a`; its Arrays are on the heap, as every Array is
// (base.h), and the caller frees them with array_free. The run's C
// functions use the program's C locale, the global one, which lasts from
// run to run; after it, however it ended, the calling thread's are back in
// a "C" of their own, for the compiler's work (os_c_locale_for_run, spec
// 10.8), and the thread blocks the signals it blocked before it
// (os_put_back_signals).
//
// Values, arguments and results alike, are canonical: a u64 holding the
// type's bits zero-extended from its width, an i1 0 or 1, an f32's bits in
// the low 32, an f64's all 64, a ptr the address.
void interp_run(Interp *in, s32 proc, Array<u64> args, Arena *a, Interp_Result *result);

// A #compiler procedure's call (spec 7.9, 10.8): the compiler does it in
// C++, in place of a body. args are the call's IR arguments, canonical: an
// aggregate's is its address in native memory, the hidden result pointers
// first. Scalar results go to results[0..]. `at` is the call's place (its
// name). Returns {} when it worked; otherwise the failure's message, in
// `a`, which fails the run with the caller's frames, as a runtime error.
typedef String Interp_Compiler_Call(void *context, Ir_Proc *proc, Array<u64> args, u64 *results, Position at,
                                    Arena *a);

// The hook for in's #compiler calls; without one, each fails: "'NAME' can
// only be called while compiling".
void interp_set_compiler(Interp *in, Interp_Compiler_Call *call, void *context);

// A Rig procedure's compile-time value: the address standing for it.
u64 interp_proc_address(Interp *in, s32 proc);

// The Rig procedure whose compile-time value is `address`, or -1.
s32 interp_proc_at(Interp *in, u64 address);

// The first foreign procedure, from m->procs[from] on, whose C function,
// found so far (called, its value taken, or written into a global), is at
// `address`; -1 when there is none. Two procedures may name one function,
// so a caller wanting each of them starts again after the one it got.
s32 interp_c_function_at(Interp *in, u64 address, s32 from);

// A global's compile-time bytes, once a run, or interp_map, has mapped it.
u8 *interp_global(Interp *in, s32 global);

// Maps what the module gained since the last run or map, its globals and
// its procedures' places, as a run does first, without running anything:
// so a caller may hand a run the address of a global the run will read,
// a #modify block's run a type's description (spec 7.12). False, with
// nothing mapped, when a global's relocation names a C function that is
// nowhere: its message in *error, in `a`, as a run fails with it.
bool interp_map(Interp *in, Arena *a, String *error);

// The mapped global whose bytes start at `address`, or -1: an address
// inside a global's bytes but not at their start is none.
s32 interp_global_at(Interp *in, u64 address);

// A library (os_load_library's handle) whose functions every interpreter
// finds a libc procedure's in after the C library's, for bin/unit-tests
// --interpret's --c-library: process-wide, searched in the order added,
// and kept for the process's life. A foreign procedure the C library has
// is always the C library's, so a test's library can't shadow one, and a
// library's procedure (#foreign raylib) is looked for in its own library
// alone, never here. rig itself adds none, so a #run of rig build finds
// only what spec 10.8 says.
void interp_add_c_library(void *library);

// "    in NAME (PATH:L:C)\n" for each frame, PATH from paths[pos.file].
String interp_frames_text(Arena *a, Array<Interp_Frame> frames, Array<String> paths);

// interp_c_functions.cpp: on Windows, the C17 functions of <stdio.h>,
// <stdlib.h>, <string.h>, <math.h>, <ctype.h>, <time.h>, <locale.h> that
// are functions (not macros), each as the compiler's own, overloads cast
// to C's signature, aligned_alloc left out, setlocale a wrapper that sets
// ucrtbase.dll's locale too; on Linux, the compiler's own copies
// of what libc_nonshared.a links in statically (atexit, at_quick_exit,
// pthread_atfork), which libc.so.6 doesn't export. Null for any other
// name.
void *interp_c_library_function(String name);
