// llvm_backend.h: Rig's IR to LLVM, through LLVM's C API.
//
// Each call builds a fresh LLVM module from the IR, verifies it, optimises
// it when asked (below), and then prints it or writes an object file. The
// rest of this paragraph is the module as built. Each IR block is one LLVM
// basic block, and every stack slot's alloca is in the entry block,
// whichever block asked for it. Rig's procedures are internal, the entry
// point and foreign procedures external, each foreign one declared under
// its C name (#foreign libc "free"), or on Windows, for a few of the C
// runtime's functions (the time functions of a time_t, hypotf), under the
// Universal C Runtime's name for them (declare_foreign_functions), one
// declaration per C function; a procedure with several results returns
// them as one LLVM struct, as does a C signature whose aggregate result C
// returns in two registers; and a C signature's aggregates that C passes
// in memory are marked as clang marks them, sret for a result and, on
// Linux, byval for a parameter. A #compiler procedure (spec 7.9) is no
// function of the module: the compiler does it, while compiling, and a
// module that reaches the backend calls none (lowering refuses such a
// call). Constant bytes are private constant arrays, Rig's global
// variables internal globals. No instruction carries nsw, nuw or exact:
// Rig's integers wrap (spec 6.4). On Linux, i8 and i16 parameters and
// results are marked signext or zeroext, on every function and call, as
// clang marks them; on Windows they aren't; an i1 is zeroext on both.
//
// A module with a panic also gets the runtime's __rig_panic, which writes
// the message to stderr with C's write (_write on Windows) and exits with
// status 101 through C's exit.
//
// By default nothing is optimised: the module is compiled as built, at
// LLVM's lowest code generation level, as a debugger wants it. With
// optimize (spec 10.2), LLVM's default<O2> pipeline runs on the module once
// it verifies, and the target machine compiles at its default (optimising)
// level. Debug information is kept either way, and says whether the code is
// optimised. Optimised, every stack slot is zeroed before the procedure's
// body runs, so a `---` local read before it's assigned is a value (zero,
// one unspecified value: spec 8.6), not the undefined read of memory nothing
// stored that the optimiser would take it for.

#pragma once

#include "ir.h"  // and with it Target and target_host()

// "x86_64-pc-windows-msvc", "x86_64-pc-linux-gnu".
const char *target_triple(Target t);
// The processor LLVM builds for: x86-64's baseline, or apple-m1, the first
// Apple Silicon, which every Mac running macOS 14 has or exceeds (clang's
// default for arm64-apple-macosx).
const char *target_cpu(Target t);

// How large a program for target t can be, in bytes (spec 9.4): on Windows
// and macOS all it takes in memory, its code, its variables and its
// constants together; on Linux how far its code reaches, so it may take
// more:
// - Windows starts no program whose image is larger than 0x77000000 bytes,
//   a little under the 2 GiB its file format allows.
// - macOS puts a program up to 80 MiB past 0x100000000, as it chooses at
//   each start, and the libraries every program needs at 0x180000000: one
//   that doesn't fit in between aborts as it starts. That's 2 GiB, less 128
//   MiB for where it starts. Measured on macOS 26, not documented.
// - On Linux, code reaches a variable, and the C library through a table
//   the linker puts after the initialised variables, by a signed 32-bit
//   distance. It reaches the constants, before it, as far the other way. A
//   zeroed variable that starts within reach may end past it: its elements'
//   addresses are worked out in 64 bits.
s64 target_memory_limit(Target t);

// The most bytes a procedure's stack frame can have, on every system. In a
// larger one LLVM's x86-64 code is wrong: where a variable is further from
// the frame pointer than a signed 32-bit offset tells, x[i] is compiled as
// x[0]. 128 less than those 2 GiB, which LLVM leaves out of the size of a
// frame that uses the red zone, the bytes below the stack pointer.
const s64 FRAME_MAX_SIZE = ((s64)1 << 31) - 128;

// Says that m's program takes more than target_memory_limit(t): "the
// program and its variables take more than 1996488704 bytes, the most
// Windows runs", at the largest of its variables and constants, those the
// optimiser removed left out (Ir_Global.is_removed). In *error, and to `d`
// when it's given, but not when they take at most half of that: a C
// object's variables are the rest, and no place in the source is at fault.
void llvm_say_too_big(Ir_Module *m, Target t, Arena *a, String *error, Diagnostics *d);

// The LLVM module as text (LLVMPrintModuleToString), optimised when
// `optimize` is set. False with `error` set when it doesn't verify or, with
// optimize, when LLVM refuses the optimisation pipeline; and when its C
// signatures pass an aggregate (Ir_Module.uses_c_abi) and it was lowered
// for another target than t, "the module was lowered for '...'".
bool llvm_ir_text(Arena *a, Ir_Module *m, Target t, String *text, String *error, bool optimize = false);

// The names of one of a module's source files (its Ir_Source's path, and
// Ir_Module's directory) as the debug information hands them to LLVM
// for target t: the same, but on Windows for a file on a network share
// (a UNC path, \\server\share\dir\file.rig), whose name LLVM gets with a
// '/' first, /\server\share\dir\file.rig: a form its CodeView writer
// keeps as it is, which Windows reads as the same path (llvm_backend.cpp
// says why).
void llvm_debug_file_names(Arena *a, String source_path, String directory, Target t, String *file,
                           String *file_directory);

// The time of llvm_emit_object's parts, in nanoseconds, for rig build's
// report (spec 10.1), each read once around it on the monotonic clock.
struct Llvm_Times {
    s64 module;      // the IR into LLVM's module, verified (backend_build)
    s64 optimising;  // default<O2> (run_passes); 0 without optimize
    s64 object;      // the object file's code made and written
};

// Writes an object file (COFF on Windows, ELF on Linux) for the CPU x86-64,
// optimised when `optimize` is set. False with `error` set when the module
// doesn't verify, when LLVM refuses the optimisation pipeline (with
// optimize), when LLVM can't write the file ("cannot write 'PATH':
// permission denied") or its code, with LLVM's words, or when the module
// was lowered for another target than t, as llvm_ir_text says. When `times`
// is given, it gets the time each part took, a part that wasn't reached 0.
//
// False too for a program that couldn't run (spec 9.4):
// - When the variables and constants still there once it's optimised, those
//   that count on t, take more than target_memory_limit (llvm_say_too_big).
//   Nothing is written then.
// - When a procedure's frame is larger than FRAME_MAX_SIZE: "'main' needs
//   more than 2147483520 bytes of stack for its variables, the most a
//   procedure can have", at the largest of them, or at the procedure's name
//   when most of the frame is that of procedures inlined into it. It's said
//   for each such procedure, *error holding the last, and the object is
//   removed.
// Each is reported to `d` too, when it's given and the place is known, the
// second followed by an instance's chain.
bool llvm_emit_object(Ir_Module *m, Target t, String path, bool optimize, Arena *a, String *error,
                      Llvm_Times *times = nullptr, Diagnostics *d = nullptr);
