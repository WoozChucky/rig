// llvm_backend.cpp: Rig's IR to LLVM (see llvm_backend.h).

#include "llvm_backend.h"
#include "version.h"  // the debug information's producer

#include "ast.h"  // a struct type's declaration (Type.decl): where it and its fields are
#include "link.h"  // MACOS_OLDEST

#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/DebugInfo.h>
#include <llvm-c/Error.h>
#include <llvm-c/Support.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <llvm-c/Transforms/PassBuilder.h>

Target target_host() {
    if (HOST_IS_WINDOWS) return TARGET_WINDOWS_X64;
    if (HOST_IS_MACOS) return TARGET_MACOS_ARM64;
    return TARGET_LINUX_X64;
}

bool target_is_built(Target t) {
    return t != TARGET_MACOS_ARM64 || HOST_IS_MACOS;
}

const char *target_triple(Target t) {
    switch (t) {
    case TARGET_WINDOWS_X64: return "x86_64-pc-windows-msvc";
    case TARGET_LINUX_X64: return "x86_64-pc-linux-gnu";
    case TARGET_MACOS_ARM64: return "arm64-apple-macosx" MACOS_OLDEST;
    }
    RIG_ASSERT(!"unknown target");
    return "";
}

const char *target_cpu(Target t) {
    return t == TARGET_MACOS_ARM64 ? "apple-m1" : "x86-64";
}

// LLVM, set up the first time it's needed, before any target machine is
// made: its X86 target, and on macOS its AArch64 one, and its options. Rig is single-threaded, so a flag
// is enough.
//
// One option: no DWARF name index. With DWARF 5, LLVM writes a
// .debug_names section, an index of the program's names, unless the
// compile unit says not to, as clang's does unless it's given -gpubnames
// (nameTableKind: None), which LLVM's C API can't say. gdb doesn't use an
// index it didn't make itself: it says "warning: .debug_names not created
// by gdb; ignoring" at every start, and indexes the DWARF itself. So the
// index is turned off for the whole process with llc's option
// -accel-tables=Disable, which LLVM's C API takes only as a command line,
// parsed once. It's about DWARF only: CodeView, on Windows, has no such
// index. An option LLVM doesn't know doesn't end the process: the C API
// parses with its errors sent nowhere (llvm::nulls()), so it ignores one,
// without a word (measured with this one misspelt: `rig build` built, and
// on Linux wrote .debug_names again). So an LLVM that dropped or renamed
// it would bring the index back unnoticed but for the tests: every gdb
// debugger test (tests/debug/*.gdb.expect) says gdb mustn't print its
// warning.
static void initialise_llvm() {
    static bool done = false;
    if (done) return;
    LLVMInitializeX86TargetInfo();
    LLVMInitializeX86Target();
    LLVMInitializeX86TargetMC();
    LLVMInitializeX86AsmPrinter();
#ifdef __APPLE__
    LLVMInitializeAArch64TargetInfo();
    LLVMInitializeAArch64Target();
    LLVMInitializeAArch64TargetMC();
    LLVMInitializeAArch64AsmPrinter();
#endif
    const char *options[] = {"rig", "-accel-tables=Disable"};
    LLVMParseCommandLineOptions(2, options, nullptr);
    done = true;
}

// A message LLVM allocated, copied to the arena and given back to LLVM.
static String take_message(Arena *a, char *message) {
    String s = string_copy(a, str(message ? message : ""));
    if (message) LLVMDisposeMessage(message);
    return s;
}

// A Rig type's debug type: its metadata node (DIType), and how many levels
// it has, the types in its longest chain of parts, itself included, as
// debug_type counts them (see DEBUG_TYPE_LEVELS).
struct Debug_Type {
    LLVMMetadataRef node;
    s32 levels;
};

// What one translation needs, freed together by backend_free.
struct Backend {
    Target target;
    // The module is to be optimised (run_passes), so it's built for that:
    // its debug information says it's optimised, each definition is marked
    // "no-builtins" (mark_definition), every stack slot is zeroed before the
    // body runs (build_body), and C's memory functions are declared whatever
    // the module holds (declare_memory_functions).
    bool optimize;
    LLVMContextRef context;
    LLVMModuleRef module;
    LLVMTargetMachineRef machine;
    LLVMValueRef panic;       // the runtime's __rig_panic, when the module panics
    LLVMTypeRef panic_type;   // its type, void (ptr, i64)
    // The debug information (see "Debug information" below): null, and no
    // files, for a module with no source files (one built by hand), which
    // gets none.
    LLVMDIBuilderRef debug;   // makes the metadata nodes, until finalised
    LLVMMetadataRef unit;     // the compile unit, DICompileUnit
    LLVMMetadataRef *files;   // each source file's DIFile, by Position.file (Ir_Module.sources)
    s64 file_count;           // how many: one per source file
    // Each Rig type's debug type, made the first time a variable, a
    // procedure or another type needs it (debug_type). The key is the
    // Type's address, as bytes: each Rig type exists once (types.h), so its
    // address names it.
    Table<Debug_Type> debug_types;
    // Each module's DINamespace, by the module's name, made the first time
    // one of its declarations needs it (debug_namespace).
    Table<LLVMMetadataRef> namespaces;
    Arena *arena;             // where the build allocates: the tables' keys, types' names
    Type *context_type;       // Preload's Context (Ir_Module.context_type), for the debug types of
                              // procedure types: one that isn't #c_call takes a *Context
                              // (spec 10.7); null without Preload
    Type *allocator_type;     // Preload's Allocator (Ir_Module.allocator_type), the debug type of a
                              // [..]T's allocator member (spec 10.7); null without Preload (a
                              // compile-time module, which can lack it even with Preload,
                              // never comes here)
    String *names;            // each procedure's name in LLVM, by IR index: its own, but where LLVM
                              // changed it, as one called memset; empty for one with no body
    String *global_names;     // each global's name in LLVM, by IR index, as `names`
};

static LLVMTypeRef llvm_type(LLVMContextRef c, Ir_Type t) {
    switch (t) {
    case IR_VOID: return LLVMVoidTypeInContext(c);
    case IR_I1: return LLVMInt1TypeInContext(c);
    case IR_I8: return LLVMInt8TypeInContext(c);
    case IR_I16: return LLVMInt16TypeInContext(c);
    case IR_I32: return LLVMInt32TypeInContext(c);
    case IR_I64: return LLVMInt64TypeInContext(c);
    case IR_PTR: return LLVMPointerTypeInContext(c, 0);
    case IR_F32: return LLVMFloatTypeInContext(c);
    case IR_F64: return LLVMDoubleTypeInContext(c);
    }
    RIG_ASSERT(!"unknown IR type");
    return nullptr;
}

// The type a value of IR type t has in memory: its own, but for a bool (an
// i1), which is a byte there, C's _Bool. LLVM's own i1 in memory is a byte
// too, but loading one is undefined unless the byte is 0 or 1, and a byte C
// wrote or a pointer cast reached may be anything; so a slot or a global of
// a bool is an i8, stored as 0 or 1 and read as byte != 0 (build_instr).
static LLVMTypeRef memory_type(LLVMContextRef c, Ir_Type t) {
    return t == IR_I1 ? LLVMInt8TypeInContext(c) : llvm_type(c, t);
}

// An array of n bytes, [n x i8]: a local of bytes, or a run of a global's.
static LLVMTypeRef bytes_type(LLVMContextRef c, s64 n) {
    return LLVMArrayType2(LLVMInt8TypeInContext(c), (u64)n);
}

// What a function returns: void for no result, the type of one, and for
// several an LLVM literal struct of their types, { i64, i64 }, returned
// whole. A Rig procedure's several results are its own: how the struct is
// passed is LLVM's business, and both sides of every call agree because
// LLVM builds both. A C signature has two only for an aggregate C returns
// in two registers (Ir_Proc.c_abi, c_abi.h), and there the struct is of its
// two eightbytes' pieces, each an i64 or a double, not clang's own type for
// it (a Rectangle's { <2 x float>, <2 x float> }, an S12's { i64, i32 }),
// but returned in the registers that type is: { i64, i64 } comes back in
// rax and rdx, { double, double } in xmm0 and xmm1, { i64, double } in rax
// and xmm0 and { double, i64 } in xmm0 and rax, as the System V convention
// returns a struct of those two eightbytes, so the C on the other side
// reads it where it looks.
static LLVMTypeRef return_type(LLVMContextRef c, Ir_Proc *p, Arena *a) {
    if (p->results.count == 0) return LLVMVoidTypeInContext(c);
    if (p->results.count == 1) return llvm_type(c, p->results[0].type);
    RIG_ASSERT(!p->is_foreign || p->c_abi);
    LLVMTypeRef *fields = arena_new_array<LLVMTypeRef>(a, p->results.count);
    for (s64 i = 0; i < p->results.count; i++) fields[i] = llvm_type(c, p->results[i].type);
    return LLVMStructTypeInContext(c, fields, (unsigned)p->results.count, 0);
}

// A procedure's LLVM function type: its parameters and what it returns. A
// variadic one's (C's printf, declared with '..') lists its fixed
// parameters and is marked variadic, i32 (ptr, ...): a call gives its extra
// arguments after them, each of the type it already has (lowering promoted
// them as C does), and LLVM passes them by the target's variadic
// convention. That differs from a fixed parameter's: on x86-64 System V
// the caller sets al to the number of vector registers the arguments use
// (the callee's va_start saves those registers only when al says so); on
// Windows x64 a double goes in its integer register as well as its xmm
// register, since the callee reads the arguments as one array. A call
// through a fixed-parameter type would do neither, so the function type
// must say variadic.
//
// A block of parameters (Ir_Param.block: an aggregate's pieces C takes as
// one argument, on macOS) is one LLVM parameter, an array of the pieces'
// type: [2 x i64], [3 x float]. LLVM puts an array argument in registers
// whole or on the stack whole, as AAPCS64 says of a composite, and clang
// passes the same C so.
static LLVMTypeRef function_type(LLVMContextRef c, Ir_Proc *p, Arena *a) {
    LLVMTypeRef *params = arena_new_array<LLVMTypeRef>(a, p->params.count ? p->params.count : 1);
    unsigned count = 0;
    for (s64 i = 0; i < p->params.count; i += p->params[i].block ? p->params[i].block : 1) {
        LLVMTypeRef type = llvm_type(c, p->params[i].type);
        params[count++] = p->params[i].block ? LLVMArrayType2(type, (u64)p->params[i].block) : type;
    }
    return LLVMFunctionType(return_type(c, p, a), params, count, p->is_variadic);
}

// IR parameter i's position among its LLVM function's parameters, where a
// block (Ir_Param.block) is one; i is a block's first, or in none.
static unsigned llvm_param_index(Ir_Proc *p, s64 i) {
    unsigned index = 0;
    for (s64 k = 0; k < i; k += p->params[k].block ? p->params[k].block : 1) index++;
    return index;
}

// An attribute on a function's parameter or result, or on a call's
// argument or result: LLVM's index i, 0 the result and i the i-th
// parameter counting from 1.
static void add_attribute_at(LLVMValueRef function_or_call, bool is_call, unsigned i, LLVMAttributeRef attribute) {
    if (is_call) {
        LLVMAddCallSiteAttribute(function_or_call, (LLVMAttributeIndex)i, attribute);
    } else {
        LLVMAddAttributeAtIndex(function_or_call, (LLVMAttributeIndex)i, attribute);
    }
}

// Widening an i1, i8 or i16 parameter or result (Ir_Ext).
//
// On Linux, gcc and clang widen an i8 or i16 argument to 32 bits at the
// call: sign-extended if its type is signed, zero-extended if unsigned. The
// System V document doesn't say so, but clang-built code relies on it: a
// callee taking a short may use its 32-bit register as it is, without
// widening it again. LLVM widens only what's marked signext or zeroext, on
// the function and on each call, so clang marks every such parameter on
// x86_64-pc-linux-gnu, and every such return value too (the callee then
// widens what it returns).
//
// The Windows x64 convention leaves the upper bits undefined, so the side
// that receives a narrow value widens it itself. clang marks nothing on
// x86_64-pc-windows-msvc but a bool, and Rig does the same.
//
// A bool (C's _Bool, Rig's bool, an i1) is marked zeroext on both: clang
// does so on every target. A bool is passed as a whole byte or more, 0 or
// 1 with every other bit zero, and C code on the receiving side may rely
// on those bits.
//
// Both checked against the pinned clang 23.1.4's -S -emit-llvm on
// x86_64-pc-linux-gnu, x86_64-pc-windows-msvc and x86_64-w64-windows-gnu,
// for a call to `signed char f(signed char, unsigned char, short, unsigned
// short, int, long long, _Bool)` and to `static short g(short, unsigned
// char)`: on Linux every i8 and i16 parameter and return is marked, on the
// declaration, the static definition and both calls; on both Windows
// triples only the _Bool, zeroext.
//
// Rig's own procedures are marked like foreign ones, as clang marks a static
// C function: one rule for every function and every call to it, so a call
// and its callee always agree on who widens.
static const char *extension_attribute(Target t, Ir_Param param) {
    if (param.type == IR_I1) return "zeroext";
    if (t == TARGET_WINDOWS_X64 || param.ext == IR_EXT_NONE) return nullptr;
    return param.ext == IR_EXT_SIGN ? "signext" : "zeroext";
}

static void mark_extensions(Backend *b, Ir_Proc *p, LLVMValueRef function_or_call, bool is_call) {
    LLVMContextRef c = b->context;
    // Index 0, the result: several results are one struct, which has none.
    for (s64 i = 0; i <= p->params.count; i++) {
        if (i == 0 && p->results.count != 1) continue;
        const char *name = extension_attribute(b->target, i == 0 ? p->results[0] : p->params[i - 1]);
        if (!name) continue;
        unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
        unsigned at = i == 0 ? 0 : llvm_param_index(p, i - 1) + 1;
        add_attribute_at(function_or_call, is_call, at, LLVMCreateEnumAttribute(c, kind, 0));
    }
}

// Marks the parameters through which a procedure's aggregates are passed
// in memory, as clang marks them, on the function and on each call alike,
// so the two agree on where the bytes are.
//
// The hidden pointer an aggregate result is returned through, the first
// parameter, is sret, "struct return": sret(<type>), the type being what it
// points at, here as many bytes as the aggregate has (ir_has_sret says
// which procedures have one). On both targets LLVM then returns the
// pointer as well, in rax, as the C conventions say a function returning a
// struct in memory does (the caller ignores it: it has the pointer
// already). A C signature has one when C returns its aggregate in memory
// (c_abi.h: over 16 bytes on Linux; on Windows any size but 1, 2, 4 and 8),
// and C code on the other side writes the result through it. A Rig
// procedure has one whenever its one result is an aggregate (spec 10.4):
// no C code calls it, but the code is then what C makes of a function
// returning a struct in memory, for whatever reads it, a profiler or a
// debugger. (The debug information doesn't rely on it: a Rig procedure's
// type says it returns nothing and takes the pointer,
// begin_procedure_debug_info, and the pointer is the parameter result$,
// declare_variables.) A Rig procedure with several results has none
// marked: only one parameter can be sret, and a scalar result is returned
// in rax itself. On macOS none of Rig's is: arm64 has a register of its own
// for an sret pointer, x8, and lldb, calling a procedure whose first
// parameter is described as result$, passes it in x0, as it does any first
// parameter. A C signature's is marked there too, and goes in x8, where C
// looks for it.
//
// A parameter whose Ir_Param.byval is set, an aggregate C passes on the
// stack on Linux (c_abi.h's MEMORY, over 16 bytes or out of registers), is
// byval([N x i8]) align 8: the ptr the IR passes is where the bytes are,
// and LLVM copies them into the argument area, each argument there aligned
// to 8 as the System V convention lays it out, where the callee finds
// them, as clang's ptr byval(%struct.Matrix) align 8. In a definition the
// ptr is the address of that copy, the callee's own. At a call the align
// also promises LLVM the ptr is aligned to 8, so the caller's copy it
// points at is, whatever the aggregate's own alignment (lower.cpp's
// pass_c_argument), as clang aligns its. Without the mark LLVM would pass
// the pointer itself, in a register, where C looks for the bytes on the
// stack. Windows has none: there a struct C passes in memory is passed by
// reference, a plain ptr to the caller's copy (lowering made it), as clang
// passes it.
static void mark_c_parameters(Backend *b, Ir_Proc *p, LLVMValueRef function_or_call, bool is_call) {
    LLVMContextRef c = b->context;
    if (ir_has_sret(p) && (p->c_abi || b->target != TARGET_MACOS_ARM64)) {
        RIG_ASSERT(p->results.count == 0 && p->params.count > 0 && p->params[0].type == IR_PTR);
        RIG_ASSERT(p->source_results.count == 1 && type_is_aggregate(p->source_results[0]));
        unsigned kind = LLVMGetEnumAttributeKindForName("sret", strlen("sret"));
        add_attribute_at(function_or_call, is_call, 1,
                         LLVMCreateTypeAttribute(c, kind, bytes_type(c, p->source_results[0]->size)));
    }
    for (s64 i = 0; i < p->params.count; i++) {
        if (p->params[i].byval == 0) continue;
        RIG_ASSERT(p->c_abi && p->params[i].type == IR_PTR);
        unsigned byval = LLVMGetEnumAttributeKindForName("byval", strlen("byval"));
        unsigned align = LLVMGetEnumAttributeKindForName("align", strlen("align"));
        unsigned at = llvm_param_index(p, i) + 1;
        add_attribute_at(function_or_call, is_call, at,
                         LLVMCreateTypeAttribute(c, byval, bytes_type(c, p->params[i].byval)));
        add_attribute_at(function_or_call, is_call, at, LLVMCreateEnumAttribute(c, align, 8));
    }
}

static void add_function_attribute(LLVMContextRef c, LLVMValueRef function, const char *name) {
    unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
    LLVMAddAttributeAtIndex(function, LLVMAttributeFunctionIndex, LLVMCreateEnumAttribute(c, kind, 0));
}

static void add_string_attribute(LLVMContextRef c, LLVMValueRef function, const char *key, const char *value) {
    LLVMAttributeRef attribute =
        LLVMCreateStringAttribute(c, key, (unsigned)strlen(key), value, (unsigned)strlen(value));
    LLVMAddAttributeAtIndex(function, LLVMAttributeFunctionIndex, attribute);
}

// Marks a function the module defines (not one it only declares) with what
// every definition needs on the target.
//
// On both, keeping the frame pointer: "frame-pointer"="all", what clang's
// -fno-omit-frame-pointer sets. Each function then starts by saving the
// caller's rbp and pointing rbp at the saved copy, so the frames make a
// chain, each rbp leading to the one before, with the return address beside
// it. A debugger or a profiler follows the chain to walk the stack without
// reading unwind tables, and a debugger finds a frame's variables at fixed
// offsets from its rbp. Without it LLVM may use rbp as one more register
// in a function that doesn't need a frame pointer.
//
// On Linux, also probing the stack: "probe-stack"="inline-asm", what
// clang's -fstack-clash-protection sets. Below the stack is a guard page,
// which no program may touch, so a stack that grows into it crashes rather
// than overwriting whatever memory lies below. A function whose frame is
// bigger than a page (a [100000]u8 local) moves the stack pointer past the
// guard page in one step, and its first write could land beyond it, in
// another thread's stack or the heap, with no crash. With the attribute
// LLVM touches each page of a big frame in order, from the top, so the
// guard page is always hit first. Windows' code does this already: LLVM
// calls __chkstk for a frame bigger than a page on any Windows target,
// which touches every page the same way. It calls it by name, so the
// name is taken before the program's procedures are made, as C's memset
// is (declare_stack_probe).
//
// When optimising, also knowing no C library function: "no-builtins", what
// clang's -fno-builtin sets. LLVM's optimiser knows C's library functions
// by name and type alone, whether the module only declares the function or
// defines it, and internal or not. Rig names don't clash with C names
// (spec 7.6), so without the attribute a program's own procedure called
// like one would be taken for C's, both ways. A call of the program's
// sqrt(4.0) would be folded into 2.0, its body never run. And a call LLVM
// makes of a C function in place of another, puts for a printf of a plain
// line, would go to the program's own puts, which has that name in the
// module. With the attribute LLVM treats every call in the function as an
// ordinary call: it rewrites none, not even a call of a foreign C
// function, and makes no call of a C function of its own (a loop that
// zeroes bytes stays a loop, not a memset). Its intrinsics are another
// matter: llvm.memset still becomes a call of C's memset, by name
// (declare_memory_functions). Unoptimised, no pass runs that could take a
// procedure for C's, so the attribute is left out.
static void mark_definition(Backend *b, LLVMValueRef function) {
    add_string_attribute(b->context, function, "frame-pointer", "all");
    if (b->target != TARGET_WINDOWS_X64) add_string_attribute(b->context, function, "probe-stack", "inline-asm");
    if (b->optimize) add_string_attribute(b->context, function, "no-builtins", "");
}

// Whether any procedure of the module has an instruction of operation op.
static bool module_has(Ir_Module *m, Ir_Op op) {
    for (s64 i = 0; i < m->procs.count; i++) {
        Ir_Proc *p = m->procs[i];
        for (s64 k = 0; k < p->blocks.count; k++) {
            Ir_Block *block = p->blocks[k];
            for (s64 n = 0; n < block->instrs.count; n++) {
                if (block->instrs[n].op == op) return true;
            }
        }
    }
    return false;
}

// The C library's memmove, memset and memcpy, declared before the program's
// own functions, in a module that copies or zeroes memory, and in every
// optimised module:
//
//   declare ptr @memmove(ptr, ptr, i64)
//   declare ptr @memset(ptr, i32, i64)
//   declare ptr @memcpy(ptr, ptr, i64)
//
// IR_COPY and IR_ZERO are LLVM's llvm.memmove and llvm.memset intrinsics,
// which LLVM makes into stores when the size is small and otherwise into
// calls to C's memmove and memset (or memcpy, when it can prove the two
// sides don't overlap), by name. Nothing in the module calls these
// declarations; they're here to take the names, as build_runtime takes
// write and exit: a program's own procedure called memset is then the one
// LLVM renames (memset.1), so LLVM's call goes to C's memset and not to the
// program's. The optimiser may make these intrinsics of its own too, in a
// module that has neither IR_COPY nor IR_ZERO, so an optimised module
// takes the names whatever it holds. It makes no other call of a C
// function, and takes none of the program's procedures for C's
// (mark_definition). In the declarations, size_t is 64 bits on both
// targets, and C's int 32.
static void declare_memory_functions(Backend *b) {
    LLVMContextRef c = b->context;
    LLVMTypeRef ptr = LLVMPointerTypeInContext(c, 0), i32 = LLVMInt32TypeInContext(c),
                i64 = LLVMInt64TypeInContext(c);
    LLVMTypeRef move_params[] = {ptr, ptr, i64};
    LLVMTypeRef move_type = LLVMFunctionType(ptr, move_params, 3, 0);
    LLVMAddFunction(b->module, "memmove", move_type);
    LLVMTypeRef set_params[] = {ptr, i32, i64};
    LLVMAddFunction(b->module, "memset", LLVMFunctionType(ptr, set_params, 3, 0));
    LLVMAddFunction(b->module, "memcpy", move_type);
}

// Windows' stack probe, declared before the program's own functions on
// that target:
//
//   declare void @__chkstk()
//
// LLVM calls __chkstk, by name, at the start of every function whose frame
// is bigger than a page (mark_definition), with its own convention: the
// frame's size in rax, nothing else touched. Taking the name here, as
// declare_memory_functions takes memset's, makes a program's own __chkstk
// the one LLVM renames (__chkstk.1), so the probe still reaches Rig's
// runtime's (runtime/windows.c). Nothing calls the declaration, so an
// object that has no big frame doesn't name it. (Linux's probes are
// inline: the name is free there.)
static void declare_stack_probe(Backend *b) {
    if (b->target != TARGET_WINDOWS_X64) return;
    LLVMAddFunction(b->module, "__chkstk", LLVMFunctionType(LLVMVoidTypeInContext(b->context), nullptr, 0, 0));
}

// The runtime: the code a program needs that it didn't write. So far one
// routine, defined in each module that panics, internal to it:
//
//   define internal void @__rig_panic(ptr %message, i64 %count) noreturn {
//     call i32 @fflush(ptr null)
//     call i64 @write(i32 2, ptr %message, i64 %count)   ; Windows: i32 @_write(i32 2, ptr, i32)
//     call void @exit(i32 101)
//     unreachable
//   }
//
// First it flushes every C stream (fflush(NULL)): stdout is buffered when
// it's a pipe or a file, so what the program printed before the error is
// still in its buffer, and written after the message it would come out
// after it wherever the two streams meet (`prog 2>&1 | less`, a CI log).
// Then it writes the message to stderr (file descriptor 2) with the C
// library's unbuffered write, in one call (messages are a line, and a pipe
// takes that much at once), and exits through C's exit. 101 is Rust's
// status for a panic, on both systems. Windows' C library names its write
// _write, with an int count.
//
// It's built before the program's own functions and globals, so the C names
// are taken first: a program's procedure or global that's also called write
// (or fflush, or exit) is the one LLVM renames (write.1), and as an
// internal symbol it works the same under any name. A program's own foreign
// declaration of exit (or fflush) is then the same function as the
// runtime's (see declare_foreign_functions).
//
// It has no source, so no debug information: no subprogram, and no location
// on its instructions (a debugger steps over it, and shows the panicking
// call's line in the procedure that called it).
static void build_runtime(Backend *b) {
    LLVMContextRef c = b->context;
    LLVMTypeRef ptr = LLVMPointerTypeInContext(c, 0), i32 = LLVMInt32TypeInContext(c),
                i64 = LLVMInt64TypeInContext(c);
    bool windows = b->target == TARGET_WINDOWS_X64;
    LLVMTypeRef count_type = windows ? i32 : i64;

    LLVMTypeRef write_params[] = {i32, ptr, count_type};
    LLVMTypeRef write_type = LLVMFunctionType(count_type, write_params, 3, 0);
    LLVMValueRef write_function = LLVMAddFunction(b->module, windows ? "_write" : "write", write_type);
    LLVMTypeRef flush_params[] = {ptr};
    LLVMTypeRef flush_type = LLVMFunctionType(i32, flush_params, 1, 0);
    LLVMValueRef flush_function = LLVMAddFunction(b->module, "fflush", flush_type);
    LLVMTypeRef exit_params[] = {i32};
    LLVMTypeRef exit_type = LLVMFunctionType(LLVMVoidTypeInContext(c), exit_params, 1, 0);
    LLVMValueRef exit_function = LLVMAddFunction(b->module, "exit", exit_type);
    add_function_attribute(c, exit_function, "noreturn");

    LLVMTypeRef panic_params[] = {ptr, i64};
    b->panic_type = LLVMFunctionType(LLVMVoidTypeInContext(c), panic_params, 2, 0);
    b->panic = LLVMAddFunction(b->module, "__rig_panic", b->panic_type);
    LLVMSetLinkage(b->panic, LLVMInternalLinkage);
    add_function_attribute(c, b->panic, "noreturn");
    mark_definition(b, b->panic);

    LLVMBuilderRef builder = LLVMCreateBuilderInContext(c);
    LLVMPositionBuilderAtEnd(builder, LLVMAppendBasicBlockInContext(c, b->panic, "entry"));
    LLVMValueRef flush_args[] = {LLVMConstPointerNull(ptr)};
    LLVMBuildCall2(builder, flush_type, flush_function, flush_args, 1, "");
    LLVMValueRef count = LLVMGetParam(b->panic, 1);
    if (windows) count = LLVMBuildTrunc(builder, count, i32, "");
    LLVMValueRef write_args[] = {LLVMConstInt(i32, 2, 0), LLVMGetParam(b->panic, 0), count};
    LLVMBuildCall2(builder, write_type, write_function, write_args, 3, "");
    LLVMValueRef exit_args[] = {LLVMConstInt(i32, 101, 0)};
    LLVMBuildCall2(builder, exit_type, exit_function, exit_args, 1, "");
    LLVMBuildUnreachable(builder);
    LLVMDisposeBuilder(builder);
}

static LLVMOpcode llvm_opcode(Ir_Op op) {
    switch (op) {
    case IR_ADD: return LLVMAdd;
    case IR_SUB: return LLVMSub;
    case IR_MUL: return LLVMMul;
    case IR_SDIV: return LLVMSDiv;
    case IR_UDIV: return LLVMUDiv;
    case IR_SREM: return LLVMSRem;
    case IR_UREM: return LLVMURem;
    case IR_AND: return LLVMAnd;
    case IR_OR: return LLVMOr;
    case IR_XOR: return LLVMXor;
    case IR_SHL: return LLVMShl;
    case IR_LSHR: return LLVMLShr;
    case IR_ASHR: return LLVMAShr;
    case IR_FADD: return LLVMFAdd;
    case IR_FSUB: return LLVMFSub;
    case IR_FMUL: return LLVMFMul;
    case IR_FDIV: return LLVMFDiv;
    default: RIG_ASSERT(!"not a binary operation"); return LLVMAdd;
    }
}

static LLVMIntPredicate llvm_predicate(Ir_Pred p) {
    switch (p) {
    case IR_EQ: return LLVMIntEQ;
    case IR_NE: return LLVMIntNE;
    case IR_SLT: return LLVMIntSLT;
    case IR_SLE: return LLVMIntSLE;
    case IR_SGT: return LLVMIntSGT;
    case IR_SGE: return LLVMIntSGE;
    case IR_ULT: return LLVMIntULT;
    case IR_ULE: return LLVMIntULE;
    case IR_UGT: return LLVMIntUGT;
    case IR_UGE: return LLVMIntUGE;
    default: RIG_ASSERT(!"not an integer predicate"); return LLVMIntEQ;
    }
}

// fcmp's predicates (Ir_Pred): ordered ones are false when either operand is
// NaN, une ("unordered or not equal") is true then.
static LLVMRealPredicate llvm_real_predicate(Ir_Pred p) {
    switch (p) {
    case IR_FOEQ: return LLVMRealOEQ;
    case IR_FUNE: return LLVMRealUNE;
    case IR_FOLT: return LLVMRealOLT;
    case IR_FOLE: return LLVMRealOLE;
    case IR_FOGT: return LLVMRealOGT;
    case IR_FOGE: return LLVMRealOGE;
    default: RIG_ASSERT(!"not a float predicate"); return LLVMRealOEQ;
    }
}

// A float constant of IR type t (f32 or f64), from the double whose bits
// IR_CONST keeps. LLVMConstReal takes a double and converts it to the
// constant's type, rounding to the nearest value (ties to even), as fptrunc
// does at run time: 1/3 as an f32 is 0.3333333432674408..., which LLVM
// prints as f0x3EAAAAAB, the float's own bits (a float that six significant
// digits give back exactly, as 0.1's, it prints in decimal, 1.000000e-01).
// (LLVM rounds, rather than a C++ (float) cast here, because C++ leaves the
// cast of a double beyond float's range undefined; LLVM gives infinity.)
static LLVMValueRef float_constant(LLVMContextRef c, Ir_Type t, u64 bits) {
    return LLVMConstReal(llvm_type(c, t), f64_from_bits(bits));
}

// A float converted to an integer type, toward zero, saturating: LLVM's
// llvm.fptosi.sat.iN.fM (signed) or llvm.fptoui.sat.iN.fM (unsigned). Plain
// fptosi gives poison when the value doesn't fit (1e30 in an i32, or NaN),
// and anything may follow from poison; these give the type's largest or
// smallest value instead, and 0 for NaN (spec 6.4). An intrinsic is a
// function LLVM knows, declared in the module the first time it's used and
// called like any other; its name is made from the types it's used with,
// the result's first.
static LLVMValueRef build_saturating(Backend *b, LLVMBuilderRef builder, bool is_signed, LLVMValueRef value,
                                     LLVMTypeRef to) {
    const char *name = is_signed ? "llvm.fptosi.sat" : "llvm.fptoui.sat";
    unsigned id = LLVMLookupIntrinsicID(name, strlen(name));
    RIG_ASSERT(id != 0);
    LLVMTypeRef types[] = {to, LLVMTypeOf(value)};
    LLVMValueRef function = LLVMGetIntrinsicDeclaration(b->module, id, types, 2);
    LLVMTypeRef type = LLVMIntrinsicGetType(b->context, id, types, 2);
    return LLVMBuildCall2(builder, type, function, &value, 1, "");
}

// One procedure's translation: its LLVM blocks, and each IR value's LLVM
// value, by number; and the module's functions and globals, by IR index.
struct Body {
    LLVMBuilderRef builder;
    LLVMBasicBlockRef *blocks;  // block_count of them
    s64 block_count;
    LLVMValueRef *values;  // value_count of them, null until defined
    s32 value_count;
    LLVMValueRef *functions;  // one per Ir_Module.procs
    s64 function_count;
    LLVMValueRef *globals;  // one per Ir_Module.globals
    s64 global_count;
    // The procedure's debug scopes, one per Ir_Scope: scopes[0] its
    // subprogram, the others its lexical blocks. Null when it has no
    // subprogram (a procedure the compiler makes, or a module with no
    // source files, one built by hand), and then no instruction gets a
    // location.
    LLVMMetadataRef *scopes;
    s64 scope_count;
    // The procedure's file, its Position.file, set when scopes is: every
    // position in it, its scopes', instructions' and variables', is in that
    // file (ir.h's "Positions").
    s32 file;
};

// The LLVM value of %n. Blocks are translated in order, so a value used
// before it's defined (a block using one from a later block) is a bug in
// whatever made the IR.
static LLVMValueRef value(Body *body, s32 n) {
    RIG_ASSERT(n >= 0 && n < body->value_count && body->values[n]);
    return body->values[n];
}

// Block n's, procedure n's and global n's LLVM counterparts. An index out of
// range (a jump whose target was never set, still ir_emit's -1) is a bug in
// whatever made the IR: it stops here, where the mistake shows, instead of
// reading past the array.
static LLVMBasicBlockRef llvm_block(Body *body, s32 n) {
    RIG_ASSERT(n >= 0 && n < body->block_count);
    return body->blocks[n];
}

static LLVMValueRef llvm_function(Body *body, s32 n) {
    RIG_ASSERT(n >= 0 && n < body->function_count);
    return body->functions[n];
}

static LLVMValueRef llvm_global(Body *body, s32 n) {
    RIG_ASSERT(n >= 0 && n < body->global_count);
    return body->globals[n];
}

// --- Debug information ---------------------------------------------------
//
// A debugger knows nothing of Rig: it reads tables the compiler leaves in
// the program, in a format it knows. On Linux that's DWARF, sections of the
// executable (.debug_info, .debug_line, ...); on Windows it's CodeView,
// records in the object file (.debug$S, .debug$T) that the linker gathers
// into a PDB beside the program (link.cpp's /DEBUG). LLVM writes both from
// the same description, metadata nodes in the module, which a DIBuilder
// makes:
//
// - The files (DIFile: a path and a checksum), one for each file of the
//   program (#load, spec 2.13). Each node below that has a place in the
//   source names the file it's in: a procedure's, a struct's or a global's
//   declaration's.
// - The compile unit (DICompileUnit): one per object, saying who made it,
//   in which language, from which file: the main one.
// - A subprogram (DISubprogram) per procedure: its name, file and line, the
//   line its body starts on, and its type. Linked to the LLVM function, it
//   tells the debugger which machine code is which procedure, so `break
//   sort` and a backtrace's names work.
// - Lexical blocks (DILexicalBlock): the parts of a procedure where some
//   names are visible, nested inside its subprogram as the IR's scopes are:
//   the source's blocks, and inside them the one each local's declaration
//   starts (ir.h's "Scopes"); a variable belongs to the one that declares
//   it. For gdb, a loop's or a block's that declares none declares a type
//   (mark_scopes).
// - The line table: every instruction of the body carries a location
//   (DILocation, attached as !dbg): a line, a column and a scope, a
//   subprogram or a block, whose file is the location's (a location names
//   none of its own). LLVM turns the locations into a table from
//   machine addresses to lines, which is what a debugger reads to set a
//   breakpoint on a line, to show where the program stopped, and to step a
//   line at a time. The prologue's instructions have none: each parameter's
//   stack slot and the store of its incoming value into it, before the
//   body's first line, which is where a debugger's breakpoint on the
//   procedure stops.
// - Types (DIType): how to read a variable's bytes, a number of some size
//   and encoding (DIBasicType), a pointer or a struct's or a union's member
//   (DIDerivedType), a struct, a union or an array (DICompositeType).
// - Variables: a local or a parameter (DILocalVariable) in its scope, with
//   its name, line and type, and where it lives, said by a declare record
//   (#dbg_declare) naming its stack slot; a global (DIGlobalVariable)
//   attached to the LLVM global that holds it.
// - Constants (ir.h's "Constants", issue #172), each named as in the
//   source, of the type a debugger shows it as. A top-level number, bool
//   or null is a DIGlobalVariable attached to nothing, in a global
//   variable expression whose expression is its value (DW_OP_constu V,
//   DW_OP_stack_value): CodeView's S_CONSTANT, DWARF's DW_AT_const_value.
//   A body's is a DILocalVariable in its scope whose value a value record
//   (#dbg_value) gives, for the whole of its scope: S_CONSTANT and
//   DW_AT_const_value inside its block. (A global variable expression
//   scoped to the block, as C's static local, won't do for a value:
//   CodeView writes a constant one at the top level whatever its scope,
//   so a block's LIMIT would hide nothing, and DWARF gives it no location
//   at all.) A constant holding data, or a pointer to a literal, is a
//   DIGlobalVariable attached to its read-only const.N, as a Rig global is
//   to its own: a body's scoped to its block.
// - Namespaces (DINamespace, issue #252, spec 10.7), one per module, named
//   after it (debug_namespace): each of a module's procedures, globals,
//   top-level constants, structs, unions and enums, and its generics'
//   instances, is scoped in its module's, still in its file, so cdb names
//   them json::skip_spaces and struct json::Color. The program's and
//   Preload's are in none. The unit stays C (begin_debug_info), and gdb,
//   which reads no namespace of a C unit, names them as before,
//   skip_spaces, so its `break skip_spaces` stops in every module's.
//   Within a namespace no two types share a name (Type.debug_name; a view
//   or a resizable array, in none, is named after its element's,
//   []json::Color: composite_name), as cdb finds the layout behind a
//   pointer by the struct's name alone.
//
// The IR knows all of it (ir.h's "Debug information"): each instruction's
// position and scope, each procedure's source name, position, scopes and
// variables, each global's Rig type, the top-level constants, the module's
// source files, which a position's file indexes. Only modules with source
// files get any; the procedures the compiler makes have no source name and
// get none.

// A source file's name in CodeView. LLVM's CodeView writer makes the full
// path of each file it names (CodeViewDebug's getFullFilepath) from the
// DIFile's name and directory, as clang hands them over (often a relative
// name and its directory), and it does so by text:
// - a name that starts with '/' it takes as a Unix path and keeps as it is;
// - a name with a drive (':' second, C:\dev\x.rig) it keeps, then tidies;
// - any other name it puts after the directory and a '\' first.
// Tidying turns every '/' into '\', drops "\.\" and "\..\" with what they
// cancel, and makes every doubled '\' single. Rig's names are absolute
// already, and a drive path comes through unchanged. A UNC path, a file on
// a network share (\\server\share\dir\x.rig, where a VS Code workspace on
// a share puts it), doesn't: it has no drive, so it went after the
// directory, and its leading "\\" was made "\": built from C:\, it was
// C:\localhost\C$\dir\x.rig, a file nobody has, so a debugger couldn't
// show the source. So it's named with a '/' first, /\server\share\dir\x.rig:
// to LLVM a Unix path, kept whole; to Windows, which takes either slash as
// a separator, the same UNC path. Measured with cdb, which takes a
// breakpoint on a file by any of its names, the share's (`bp
// \`\\server\share\dir\x.rig:6\``), the file's alone, or a drive path ending
// the same, and shows the source from the share. All forward slashes,
// //server/share/dir/x.rig, is kept too, but cdb then takes no breakpoint
// in the file at all: it reads a name's directories by its backslashes.
// (Linux has no UNC paths: there a name starting "\\" is a relative name
// like any other, and nothing changes.)
void llvm_debug_file_names(Arena *a, String source_path, String directory, Target t, String *file,
                           String *file_directory) {
    *file = source_path;
    *file_directory = directory;
    bool unc = source_path.count >= 2 && (source_path.data[0] == '\\' || source_path.data[0] == '/') &&
               (source_path.data[1] == '\\' || source_path.data[1] == '/');
    if (t != TARGET_WINDOWS_X64 || !unc) return;
    *file = string_copy(a, source_path);
    ((u8 *)file->data)[0] = '/';
    for (s64 i = 1; i < file->count; i++) {
        if (file->data[i] == '/') ((u8 *)file->data)[i] = '\\';
    }
}

// Starts the module's debug information: the builder, the files, the
// compile unit, and the module flags that say which format LLVM writes.
static void begin_debug_info(Backend *b, Ir_Module *m, Arena *a) {
    b->debug = LLVMCreateDIBuilder(b->module);

    // Each file by its absolute path (an editor's breakpoints name it so;
    // a UNC path as llvm_debug_file_names says), with the directory rig ran
    // in, and the MD5 of its bytes, in hex, so a debugger can tell the file
    // it shows has changed since the build.
    b->file_count = m->sources.count;
    b->files = arena_new_array<LLVMMetadataRef>(a, b->file_count);
    for (s64 i = 0; i < m->sources.count; i++) {
        Ir_Source *source = &m->sources[i];
        char checksum[33];
        for (int k = 0; k < 16; k++) snprintf(checksum + 2 * k, 3, "%02x", source->md5[k]);
        String name = {}, directory = {};
        llvm_debug_file_names(a, source->path, m->directory, b->target, &name, &directory);
        b->files[i] = LLVMDIBuilderCreateFileWithChecksum(b->debug, (const char *)name.data, (size_t)name.count,
                                                          (const char *)directory.data, (size_t)directory.count,
                                                          CSK_MD5, checksum, 32, nullptr, 0);
    }

    // The language is C99: a debugger evaluates the expressions it's given
    // in the unit's language, and C's are Rig's (a.count, a[i]; Rig's p.*
    // is C's *p).
    //
    // gdb shows a few instances' names as C++ would read them: Box(*u8) as
    // `Box* u8`, a declaration of u8 as a pointer to Box (spec 10.7). Every
    // language whose types gdb prints as C's does the same, since gdb's C
    // type printer reads a struct's name as C++ unless /r is given: C11, C17,
    // D, Go and gdb's minimal language too. The ones that don't, Rust,
    // Pascal, Modula-2 and Ada, print values and read expressions their own
    // way: Rust prints a struct as `Pair(int, bool) {first: 7, second: true}`
    // and fails on `print head.next.*`, Ada prints `(first => 7, ...)` and
    // refuses the `.`, and Pascal reads `&b` as a syntax error. A type
    // printer in Python mends `whatis b`, but makes `ptype` of a struct
    // worse, printing its name alone, without its fields; it leaves
    // `print &b` as it was, and gdb won't load one a program carries from
    // outside its default auto-load safe-path. So the unit stays C99, and
    // `whatis/r` shows the name as it is, struct Box(*u8). (Measured with
    // gdb 17.1, the unit given each language in turn.)
    //
    // The producer is rig, the commit it was built from and the LLVM that
    // made the code, "rig 0.1.0 (3f9c2a1b7d4e) (LLVM X.Y.Z)" (version.h), so
    // a program's debug information says which compiler made it. It once
    // said "clang version", since cdb read an aggregate parameter's record
    // for a value at an address held in memory
    // (S_DEFRANGE_REGISTER_REL_INDIR) only from a compiler of that name.
    // That parameter is now described as the pointer it is, in its stack
    // slot, which cdb reads whatever the compiler's name, and measured with
    // both names, cdb shows every debugger test's variables, parameters,
    // globals and aggregates alike (issue #104). (rustc's names
    // clang, "clang LLVM (rustc version ...)", for gdb's sake: gdb trusts
    // the line table to find a prologue's end only for a producer that
    // starts with "clang ". Rig's needn't: gdb also reads DWARF 5's
    // prologue_end, which LLVM writes.) Optimised when the module is (as
    // clang's -O2 -g says, so a debugger expects variables it can't show);
    // full emission (types and variables too, not only lines). Its file is
    // the main one, the file rig build was given, as a C unit's is the .c
    // file compiled, not its headers.
    String producer = version_producer(a, build_stamp(), llvm_version(a));
    b->unit = LLVMDIBuilderCreateCompileUnit(b->debug, LLVMDWARFSourceLanguageC99, b->files[0],
                                             (const char *)producer.data, (size_t)producer.count, b->optimize, "", 0,
                                             0, "", 0, LLVMDWARFEmissionFull, 0, 0, 0, "", 0, "", 0);

    // The flags: which version of LLVM's debug metadata this is (a module
    // whose version LLVM doesn't know has its debug information dropped),
    // and which format to write: CodeView on Windows, DWARF 5 on Linux (as
    // clang; gdb reads it), and DWARF 4 on macOS, since the lldb of Xcode
    // 15.3 refuses version 5, and a later one reads both.
    LLVMTypeRef i32 = LLVMInt32TypeInContext(b->context);
    struct Flag {
        const char *key;
        unsigned value;
    };
    Flag flags[2] = {{"Debug Info Version", LLVMDebugMetadataVersion()},
                     {"Dwarf Version", b->target == TARGET_MACOS_ARM64 ? 4u : 5u}};
    if (b->target == TARGET_WINDOWS_X64) flags[1] = {"CodeView", 1};
    for (Flag &f : flags) {
        LLVMAddModuleFlag(b->module, LLVMModuleFlagBehaviorWarning, f.key, strlen(f.key),
                          LLVMValueAsMetadata(LLVMConstInt(i32, f.value, 0)));
    }
}

// DWARF's numbers for what the DIBuilder takes as a plain unsigned (DWARF 5,
// section 7; llvm-c's headers name none of them). A base type's encoding
// says how a debugger reads its bits: as a signed or unsigned integer, an
// unsigned char (shown as a character too, and a pointer to them as the
// text it points at), a boolean (false or true), or an IEEE float.
static const unsigned DW_ATE_boolean = 0x02;
static const unsigned DW_ATE_float = 0x04;
static const unsigned DW_ATE_signed = 0x05;
static const unsigned DW_ATE_unsigned = 0x07;
static const unsigned DW_ATE_unsigned_char = 0x08;
// The tags of a struct type and of a union type (spec 3.19), which a
// replaceable composite and a declaration are made with (composite_tag).
static const unsigned DW_TAG_structure_type = 0x13;
static const unsigned DW_TAG_union_type = 0x17;

// Attaches `variable`, a constant's, to the global that holds its data. On
// macOS the global becomes internal, so that it has a symbol: the linker
// leaves the DWARF in the object files, and a debugger (dsymutil too) finds
// where a variable is in the program by its symbol, which private data
// hasn't. A pointer to a literal that a constant names is the one literal
// it changes: the others stay private.
static void attach_constant(Backend *b, LLVMValueRef global, LLVMMetadataRef variable) {
    if (b->target == TARGET_MACOS_ARM64) LLVMSetLinkage(global, LLVMInternalLinkage);
    LLVMGlobalAddDebugInfo(global, variable);
}

// How many levels a debug type may have, as debug_type counts them: the
// types in its longest chain of parts (a field's type, a pointee, an
// element), itself included. A program can nest types without a limit the
// checker sets: structs held by value, each declared after the one it holds
// (the checker lays each out before the next needs it), or structs each
// holding a pointer to the next (which needs no layout at all). debug_type
// makes a type's parts first, a call per level: a chain of 30000 structs
// overflowed the compiler's 8 MB stack (RIG_STACK_SIZE), with no message. So
// that no stage overflows silently (ast.h's MAX_DEPTH), debug_type goes at
// most MAX_DEPTH calls deep: a type it would make below that is its stand-in
// (stand_in_debug_type) instead of its own debug type, and so is a part
// whose count is MAX_DEPTH already.
//
// What this bounds is debug_type's recursion, not every chain in the
// metadata. A part that leads back to a struct still being made (B's back:
// *A, made while A's members are) counts the struct as one level, the
// temporary it finds (debug_struct), and keeps that count once the struct is
// done: so a chain that passes through such cycles can be longer than
// MAX_DEPTH and isn't cut. With A0 :: struct { p: *B0; } and B0 :: struct {
// back: *A0; x: int; }, and each Ak and Bk the same but for Bk also holding,
// by value, a chain of 990 structs down to one that holds a *A(k-1), every
// count stays under MAX_DEPTH, yet the chain from A20 is 20 such links
// long (llvm_debug_types_through_cycles_are_not_cut). debug_type's own
// recursion is bounded all the same, by its depth (here it finds A(k-1)
// made already when it makes Ak, a link at a time). LLVM's walks over the
// metadata (the verifier's, and the code generator's writing DWARF or
// CodeView) cope with such chains too, as measured: with 600 links, a chain
// of about 600000 types, and globals g0 : A0 ... g600 : A600 (whose types
// are made first, A0 first) and a local w : A600 in main, `rig build`
// succeeds on both systems in about 10 s.
static const s32 DEBUG_TYPE_LEVELS = MAX_DEPTH;

// The debug type made for t, or one with a null node when there's none yet
// (TYPE_VOID's, null, is never remembered). A Type's address is the table's
// key (Backend.debug_types). The value is copied out: table_get's pointer
// lasts only until a new key is put, which a call to debug_type may do.
static Debug_Type cached_debug_type(Backend *b, Type *t) {
    Debug_Type *made = table_get(&b->debug_types, String{(const u8 *)&t, sizeof t});
    return made ? *made : Debug_Type{};
}

// Remembers `made` as t's debug type, which t has none of yet. The key's
// bytes must outlive the table, so they're copied into the arena (a
// lookup's needn't be).
static Debug_Type remember_debug_type(Backend *b, Type *t, Debug_Type made) {
    RIG_ASSERT(!table_get(&b->debug_types, String{(const u8 *)&t, sizeof t}));
    Type **key = arena_new<Type *>(b->arena);
    *key = t;
    table_put(&b->debug_types, String{(const u8 *)key, sizeof *key}, made);
    return made;
}

// The DIFile of the source file `pos` is in.
static LLVMMetadataRef debug_file(Backend *b, Position pos) {
    RIG_ASSERT(pos.file >= 0 && pos.file < b->file_count);
    return b->files[pos.file];
}

// The namespace a module's declarations are in, named `name` (spec 10.7):
// a DINamespace at the top, in no other, made once; null for an empty name,
// the program's and Preload's, which are in none. Not exported: its names
// are written qualified (cdb's json::skip_spaces).
static LLVMMetadataRef debug_namespace(Backend *b, String name) {
    if (!name.count) return nullptr;
    LLVMMetadataRef *made = table_get(&b->namespaces, name);
    if (made) return *made;
    LLVMMetadataRef ns = LLVMDIBuilderCreateNameSpace(b->debug, nullptr, (const char *)name.data,
                                                      (size_t)name.count, 0);
    table_put(&b->namespaces, string_copy(b->arena, name), ns);
    return ns;
}

// The scope of a declaration in namespace `name` (debug_namespace), declared
// in `file`: the namespace, or, in none, `file`.
static LLVMMetadataRef declaration_scope(Backend *b, String name, LLVMMetadataRef file) {
    LLVMMetadataRef ns = debug_namespace(b, name);
    return ns ? ns : file;
}

// The declaration of t, a struct's or an enum's, at the line that declares
// it; null for any other type. An enum the compiler declares itself is at
// line 0 of no file: it has none either.
static Ast *type_declaration(Type *t) {
    if (t->kind == TYPE_STRUCT) return t->decl;
    if (t->kind == TYPE_ENUM && t->enum_decl->pos.line > 0) return t->enum_decl;
    return nullptr;
}

// Where a type is declared, the DIFile it and its members are in and its
// line: a struct's and an enum's are its declaration's. Any other type (a
// view, a string, a resizable array, an array's stand-in), which no line
// declares, is in the main file, the compile unit's, at line 0.
static LLVMMetadataRef type_debug_file(Backend *b, Type *t) {
    Ast *declaration = type_declaration(t);
    return declaration ? debug_file(b, declaration->pos) : b->files[0];
}

static unsigned type_debug_line(Type *t) {
    Ast *declaration = type_declaration(t);
    return declaration ? (unsigned)declaration->pos.line : 0;
}

// The scope of t's debug type: a module's struct's, union's or enum's, an
// instance's of its generic too, is its module's namespace (Type.debug_scope,
// spec 10.7); any other's is its file (type_debug_file).
static LLVMMetadataRef type_debug_scope(Backend *b, Type *t) {
    return declaration_scope(b, t->debug_scope, type_debug_file(b, t));
}

// A member of the struct type `in`, which is in `file`: a field's name,
// line, size and offset (in bytes here; in bits, as DWARF has them, in the
// node) and debug type.
static LLVMMetadataRef debug_member(Backend *b, LLVMMetadataRef in, LLVMMetadataRef file, String name,
                                    unsigned line, s64 size, s64 offset, LLVMMetadataRef type) {
    return LLVMDIBuilderCreateMemberType(b->debug, in, (const char *)name.data, (size_t)name.count, file, line,
                                         (u64)size * 8, 0, (u64)offset * 8, LLVMDIFlagZero, type);
}

// The tag of t's composite debug type: a union's for a union, an anonymous
// one too (spec 3.19); a struct's for a struct, a view, a string, a
// resizable array, and an array's stand-in.
static unsigned composite_tag(Type *t) {
    return t->kind == TYPE_STRUCT && t->is_union ? DW_TAG_union_type : DW_TAG_structure_type;
}

// The name of t's composite debug type: a struct's or a union's own, as a
// debugger names it (Type.debug_name: Node$2, an instance's Box(json::Color);
// spec 10.7), in its namespace (type_debug_scope); empty for an anonymous
// member's, which C's have none of either (spec 3.19); any other type's,
// in no namespace, as Rig names it with its element named as a debugger
// names it (type_name_debug: "[]int", "string", "[]json::Color",
// "[..]Node$2"). So no two of the program's types share a name in one
// namespace, which cdb needs: it finds the layout behind a pointer by the
// struct's name alone, and json's []Color and paint's would otherwise be
// one "[]Color".
static String composite_name(Backend *b, Type *t) {
    if (t->kind != TYPE_STRUCT) return type_name_debug(b->arena, t);
    return t->debug_name.count ? t->debug_name : t->name;
}

// What stands for t below DEBUG_TYPE_LEVELS levels: one level, with no
// parts. A pointer is a pointer to no type, as *void's (a debugger shows
// the address). Anything else, a struct, a union, a view, a string, a
// resizable array or an array, is a declaration (DW_AT_declaration;
// LLVMDIFlagFwdDecl) of its name (composite_name) and its size, with no
// members, a union's as a union (composite_tag): a debugger shows it as a
// struct or a union it doesn't know the inside of, unless it finds one of
// that name defined (gdb looks a declared struct up by name).
static Debug_Type stand_in_debug_type(Backend *b, Type *t) {
    if (t->kind == TYPE_POINTER) return {LLVMDIBuilderCreatePointerType(b->debug, nullptr, 64, 0, 0, nullptr, 0), 1};
    String name = composite_name(b, t);
    unsigned line = type_debug_line(t);
    LLVMMetadataRef file = type_debug_file(b, t);
    return {LLVMDIBuilderCreateForwardDecl(b->debug, composite_tag(t), (const char *)name.data, (size_t)name.count,
                                           type_debug_scope(b, t), file, line, 0, (u64)t->size * 8,
                                           (u32)t->align * 8, "", 0),
            1};
}

static Debug_Type debug_type_at(Backend *b, Type *t, s32 depth);

// The debug type of `part` (a field's type, a pointee, an element) of a
// type made `depth` levels down: part's own, or its stand-in when its own
// has DEBUG_TYPE_LEVELS levels already (one more, the type holding it,
// would be too many). *levels, the holding type's, becomes at least one
// more than the part's.
static LLVMMetadataRef part_debug_type(Backend *b, Type *part, s32 depth, s32 *levels) {
    Debug_Type made = debug_type_at(b, part, depth + 1);
    if (made.levels >= DEBUG_TYPE_LEVELS) made = stand_in_debug_type(b, part);
    if (*levels < made.levels + 1) *levels = made.levels + 1;
    return made.node;
}

// A struct type, t, named `name`, made `depth` levels down, in its file at
// its line (type_debug_file, type_debug_line: a view, a string or a
// resizable array, which no line declares, is in the main file at line 0),
// scoped in its module's namespace or else its file (type_debug_scope).
// A union is made the same way as a union type (composite_tag, spec 3.19),
// and an anonymous member's struct or union has no name, as C's has none,
// at its keyword's line (its declaration, Type.decl); a tagged union's
// members are the two tagged_members makes. A struct can hold a pointer to
// itself (Node's next: *Node), or a view or a resizable array of itself
// (Tree's children: []Tree), so making a member's type can lead back to
// the struct before it's made. So it's made in three steps:
//   1. a temporary node, a replaceable composite, stands for it: remembered
//      as t's debug type (of one level: a part that leads back to it adds
//      none, then and after, see DEBUG_TYPE_LEVELS), it's what a pointer
//      back finds and names;
//   2. the members are made (make_members), each scoped in the temporary
//      and in the struct's file;
//   3. the real struct type is made with them, and LLVMMetadataReplaceAll-
//      UsesWith makes every node that names the temporary (the members, the
//      pointer back) name the real one instead, and frees the temporary.
// LLVM's metadata nodes are uniqued, made once for each set of contents, so
// what a node names can't change after it's made: the temporary is how a
// node can name what doesn't exist yet.
static Debug_Type debug_struct(Backend *b, Type *t, String name, s32 depth,
                               s64 (*make_members)(Backend *b, Type *t, s32 depth, LLVMMetadataRef in,
                                                   LLVMMetadataRef file, LLVMMetadataRef *members,
                                                   s32 *levels)) {
    LLVMMetadataRef file = type_debug_file(b, t);
    LLVMMetadataRef scope = type_debug_scope(b, t);
    unsigned line = type_debug_line(t);
    LLVMMetadataRef temporary = LLVMDIBuilderCreateReplaceableCompositeType(
        b->debug, composite_tag(t), (const char *)name.data, (size_t)name.count, scope, file, line, 0,
        (u64)t->size * 8, (u32)t->align * 8, LLVMDIFlagZero, "", 0);
    remember_debug_type(b, t, Debug_Type{temporary, 1});
    // A tagged union has two at most, whatever its members: the tag, and the
    // union of its members unless all are void (tagged_members).
    s64 most = t->kind == TYPE_STRUCT ? (t->is_tagged ? 2 : t->fields.count) : t->kind == TYPE_RESIZABLE ? 4 : 2;
    LLVMMetadataRef *members = arena_new_array<LLVMMetadataRef>(b->arena, most ? most : 1);
    s32 levels = 1;
    s64 count = make_members(b, t, depth, temporary, file, members, &levels);
    // A union is a union type, its members all at offset 0 (spec 3.19).
    LLVMMetadataRef real =
        composite_tag(t) == DW_TAG_union_type
            ? LLVMDIBuilderCreateUnionType(b->debug, scope, (const char *)name.data, (size_t)name.count, file, line,
                                           (u64)t->size * 8, (u32)t->align * 8, LLVMDIFlagZero, members,
                                           (unsigned)count, 0, "", 0)
            : LLVMDIBuilderCreateStructType(b->debug, scope, (const char *)name.data, (size_t)name.count, file, line,
                                            (u64)t->size * 8, (u32)t->align * 8, LLVMDIFlagZero, nullptr, members,
                                            (unsigned)count, 0, nullptr, "", 0);
    LLVMMetadataReplaceAllUsesWith(temporary, real);
    // The table's entry becomes the real type, in place: the pointer is used
    // at once, before anything puts a key.
    Debug_Type *entry = table_get(&b->debug_types, String{(const u8 *)&t, sizeof t});
    RIG_ASSERT(entry);
    *entry = Debug_Type{real, levels};
    return *entry;
}

// A struct a program declares: its fields, in order, each at its offset and
// its declaration's line. The checker adds a struct's fields (Type.fields)
// in the order its declaration has them (Ast_Struct.fields), and a second
// field of one name is an error, which stops the build before this: so
// field i is the declaration's field i. So for a union, all at offset 0,
// and an anonymous member's struct or union, whose declaration is its own
// fields' (spec 3.19); the anonymous member itself is a member with no
// name, at its keyword's line, of that type, as clang describes C's.
static s64 struct_members(Backend *b, Type *t, s32 depth, LLVMMetadataRef in, LLVMMetadataRef file,
                          LLVMMetadataRef *members, s32 *levels) {
    RIG_ASSERT(t->fields.count == t->decl->fields.count);
    for (s64 i = 0; i < t->fields.count; i++) {
        Type_Field *field = &t->fields[i];
        Ast_Field *declared = t->decl->fields[i];
        RIG_ASSERT(field->type);  // a field's type is null only after an error
        RIG_ASSERT(string_eq(declared->name, field->name));
        members[i] = debug_member(b, in, file, field->name, (unsigned)declared->pos.line, field->type->size,
                                  field->offset, part_debug_type(b, field->type, depth, levels));
    }
    return t->fields.count;
}

// A tagged union, t (spec 3.20, 10.7): the C struct it's laid out as,
// `struct { tag; union { ... }; }`, of two members, at its declaration's
// line:
// - `tag`, at 0, of an enumeration with no name, an enumerator for each
//   member, named as the member and valued its index, over the tag's type,
//   as debug_enum makes an enum's (an s32's values kept at 64 bits, for
//   cdb), so a debugger shows `tag = circle`;
// - when any member holds something, a member with no name at the
//   members' offset, of a union with no name of those members, each at 0
//   and at its declaration's line, as clang describes C's anonymous union:
//   so `s.circle` shows the member in a debugger, as in C. A void member
//   holds nothing to show, and is only an enumerator. A member named tag
//   is tag$ in the union (below).
// The union has no Type of its own, so it's made here as debug_struct
// makes one, a replaceable temporary first, which its members are scoped
// in, then the real union: a member's type that leads back to the tagged
// union finds the tagged union's own temporary (debug_struct's step 1).
// The union is a level of its own, below the struct: its members' types
// are made two levels down, and a stand-in when they'd leave the union
// DEBUG_TYPE_LEVELS levels or more (as part_debug_type does a level up),
// so the struct has no more than that; and for the union's level,
// debug_type_at makes a tagged union its stand-in a level higher than
// another type. The enumeration and its base type are two levels, never
// cut.
static s64 tagged_members(Backend *b, Type *t, s32 depth, LLVMMetadataRef in, LLVMMetadataRef file,
                          LLVMMetadataRef *members, s32 *levels) {
    RIG_ASSERT(t->fields.count == t->decl->fields.count && t->fields.count > 0);
    unsigned line = type_debug_line(t);
    Type *tag = t->tag_type;
    LLVMMetadataRef *names = arena_new_array<LLVMMetadataRef>(b->arena, t->fields.count);
    u64 bits = tag->is_signed && tag->size == 4 ? 64 : (u64)tag->size * 8;
    for (s64 i = 0; i < t->fields.count; i++) {
        String name = t->fields[i].name;
        u64 words[1] = {(u64)i};
        names[i] = LLVMDIBuilderCreateEnumeratorOfArbitraryPrecision(b->debug, (const char *)name.data,
                                                                     (size_t)name.count, bits, words, !tag->is_signed);
    }
    LLVMMetadataRef base = debug_type_at(b, tag, depth + 2).node;
    LLVMMetadataRef enumeration =
        LLVMDIBuilderCreateEnumerationType(b->debug, file, "", 0, file, line, (u64)tag->size * 8,
                                           (u32)tag->align * 8, names, (unsigned)t->fields.count, base);
    if (*levels < 3) *levels = 3;
    members[0] = debug_member(b, in, file, str("tag"), line, tag->size, 0, enumeration);

    // The union: its size the largest member's, rounded up to the largest
    // alignment, as C's.
    s64 held = 0, size = 0, align = 1;
    for (s64 i = 0; i < t->fields.count; i++) {
        Type *member = t->fields[i].type;
        RIG_ASSERT(member);  // a field's type is null only after an error
        if (member == &type_void) continue;
        held++;
        if (member->size > size) size = member->size;
        if (member->align > align) align = member->align;
    }
    if (!held) return 1;
    size = (size + align - 1) / align * align;
    LLVMMetadataRef temporary =
        LLVMDIBuilderCreateReplaceableCompositeType(b->debug, DW_TAG_union_type, "", 0, file, file, line, 0,
                                                    (u64)size * 8, (u32)align * 8, LLVMDIFlagZero, "", 0);
    LLVMMetadataRef *parts = arena_new_array<LLVMMetadataRef>(b->arena, held);
    s32 union_levels = 1;
    s64 n = 0;
    for (s64 i = 0; i < t->fields.count; i++) {
        Type_Field *field = &t->fields[i];
        if (field->type == &type_void) continue;
        Debug_Type made = debug_type_at(b, field->type, depth + 2);
        if (made.levels >= DEBUG_TYPE_LEVELS - 1) made = stand_in_debug_type(b, field->type);
        if (union_levels < made.levels + 1) union_levels = made.levels + 1;
        // A member named tag is tag$, a name no Rig member can have but both
        // debuggers take in an expression (as result$): listed as tag, it
        // would make `s.tag` name two members, the tag and, through the
        // anonymous union, it, and gdb crashes on that. As tag$, `s.tag` is
        // the tag and `s.tag$` the member (spec 10.7).
        String name = string_eq(field->name, str("tag")) ? str("tag$") : field->name;
        parts[n++] = debug_member(b, temporary, file, name, (unsigned)t->decl->fields[i]->pos.line,
                                  field->type->size, 0, made.node);
    }
    LLVMMetadataRef real = LLVMDIBuilderCreateUnionType(b->debug, file, "", 0, file, line, (u64)size * 8,
                                                        (u32)align * 8, LLVMDIFlagZero, parts, (unsigned)held, 0,
                                                        "", 0);
    LLVMMetadataReplaceAllUsesWith(temporary, real);
    if (*levels < union_levels + 1) *levels = union_levels + 1;
    members[1] = debug_member(b, in, file, String{}, line, size, t->fields[0].offset, real);
    return 2;
}

// A view, []T, or a string: the struct they're laid out as (types.h),
// { count: int; data: *T; }. A debugger shows its fields (a.count,
// a.data[i]), and a string's data, a pointer to u8's (unsigned chars), as
// text. (The data pointer is no Rig type of its own here: T is the part.)
static s64 view_members(Backend *b, Type *t, s32 depth, LLVMMetadataRef in, LLVMMetadataRef file,
                        LLVMMetadataRef *members, s32 *levels) {
    LLVMMetadataRef element = part_debug_type(b, t->element, depth, levels);
    LLVMMetadataRef data = LLVMDIBuilderCreatePointerType(b->debug, element, 64, 0, 0, nullptr, 0);
    LLVMMetadataRef count = part_debug_type(b, &type_int, depth, levels);
    members[0] = debug_member(b, in, file, str("count"), 0, 8, VIEW_COUNT_OFFSET, count);
    members[1] = debug_member(b, in, file, str("data"), 0, 8, VIEW_DATA_OFFSET, data);
    return 2;
}

// A resizable array, [..]T (spec 3.17): the struct it's laid out as
// (types.h), a view's count and data, then allocated, an int, and
// allocator, Preload's Allocator (Backend.allocator_type). A debugger shows
// its members as a view's (a.count, a.data[i]), and a.allocated, and the
// allocator's procedure and data.
static s64 resizable_members(Backend *b, Type *t, s32 depth, LLVMMetadataRef in, LLVMMetadataRef file,
                             LLVMMetadataRef *members, s32 *levels) {
    RIG_ASSERT(b->allocator_type);  // the checker refused a [..]T without Preload's Resizable_Array
    view_members(b, t, depth, in, file, members, levels);
    LLVMMetadataRef allocated = part_debug_type(b, &type_int, depth, levels);
    LLVMMetadataRef allocator = part_debug_type(b, b->allocator_type, depth, levels);
    members[2] = debug_member(b, in, file, str("allocated"), 0, 8, RESIZABLE_ALLOCATED_OFFSET, allocated);
    members[3] = debug_member(b, in, file, str("allocator"), 0, b->allocator_type->size, RESIZABLE_ALLOCATOR_OFFSET,
                              allocator);
    return 4;
}

// A pointer to the debug type `to`, 64 bits (null for `to`: void *).
static LLVMMetadataRef debug_pointer(Backend *b, LLVMMetadataRef to) {
    return LLVMDIBuilderCreatePointerType(b->debug, to, 64, 0, 0, nullptr, 0);
}

// An enum, t (spec 3.18, 10.7): an enumeration type named as the enum, at
// its declaration, of an enumerator per member, in order, over its integer
// type's base type (its class type), as C's enum with a fixed underlying
// type is, so a debugger shows a value by its member's name, and a number
// that's no member's as the number. A member's value is the low bits of
// the checker's 64 (which keeps a constant of a signed type sign-extended,
// and of an unsigned one zero-extended), read as unsigned when the integer
// type is (so u64's largest is 18446744073709551615, not -1), as wide as
// the enum but for an s32's, which keeps all 64. cdb matches a value
// against its members by how CodeView writes them, which follows their
// width: an s8's or s16's -2 written as 64 bits is no member's, and an
// s32's written as 32 bits is an unsigned 32-bit number (LF_ULONG), which
// cdb doesn't match against the sign-extended variable either (clang has
// the same flaw for C++), so only at 64 bits is it found. A signed value
// is the same number in DWARF at any width, so gdb sees no difference. An
// enum_flags is the same: how a debugger shows a value of several members
// is its own (gdb writes (A | B) when every member is a bit of its own).
// Two levels, the enum and its base type, which holds no other type: no
// cycle leads through it, and it's never cut.
static Debug_Type debug_enum(Backend *b, Type *t) {
    Ast_Enum *e = t->enum_decl;
    LLVMMetadataRef *members = arena_new_array<LLVMMetadataRef>(b->arena, e->members.count ? e->members.count : 1);
    for (s64 i = 0; i < e->members.count; i++) {
        Ast_Const *member = e->members[i];
        RIG_ASSERT(member->is_constant);  // a member without a value is an error, which stops
                                          // the build
        u64 words[1] = {(u64)member->constant};
        // All 64 for an s32's, whose 32 would be LF_ULONG (above).
        u64 bits = t->is_signed && t->size == 4 ? 64 : (u64)t->size * 8;
        members[i] = LLVMDIBuilderCreateEnumeratorOfArbitraryPrecision(
            b->debug, (const char *)member->name.data, (size_t)member->name.count, bits, words, !t->is_signed);
    }
    LLVMMetadataRef file = type_debug_file(b, t);
    LLVMMetadataRef base = debug_type_at(b, t->underlying, 0).node;
    // Named as a debugger names it (Type.debug_name: Mode$2 beside another
    // file's #scope_file Mode), in its module's namespace (type_debug_scope).
    String name = t->debug_name.count ? t->debug_name : t->name;
    LLVMMetadataRef node = LLVMDIBuilderCreateEnumerationType(
        b->debug, type_debug_scope(b, t), (const char *)name.data, (size_t)name.count, file, type_debug_line(t),
        (u64)t->size * 8, (u32)t->align * 8, members, (unsigned)e->members.count, base);
    return remember_debug_type(b, t, Debug_Type{node, 2});
}

// The subroutine type of a signature: its parameters' types and its
// results' (spec 10.4). How a procedure of it is called, which for Rig's
// own convention isn't how C would pass the same types: an aggregate is
// never passed or returned in registers. A struct, array, view, resizable
// array or string parameter is a pointer to the caller's copy, so its type
// here is a pointer to the aggregate. An aggregate result isn't returned
// at all: the caller passes a pointer to its memory for the result (a
// temporary, or the variable the call declares: spec 10.4), which
// `return` writes the value into, a hidden parameter before the visible
// ones (one per aggregate result, in order).
// So the list is the result's type first, the one scalar result when
// there's exactly one, and none (null) otherwise: no scalar result, or
// several, which LLVM returns together in a way no C type describes; then
// those pointers, then `context`, the *Context a procedure that takes the
// context is given (spec 7.10; null for none), then the visible
// parameters. Its parts are made `depth` levels down (part_debug_type,
// which raises *levels), or, with depth -1, as a procedure's own
// (debug_type: begin_procedure_debug_info, whose context, when it takes
// one, is its first parameter variable, so among `params` already).
//
// With by_value, the signature is C's (a #c_call or foreign procedure's,
// or a #c_call type's: Ir_Proc.c_abi), whose structs, unions and tagged
// unions cross as C passes them (c_abi.h), and it describes them as C's
// debug information does: a parameter of the struct's own type, and the
// struct as the result, with no pointer before the parameters. How the
// struct then travels, in registers, copied onto the stack, by a pointer
// to a copy or through an sret pointer, is the platform's C rule, which
// the debugger applies itself, as it does to C's own functions. Such a
// signature has one result at most and takes no context (the checker
// refuses several results, "can return at most one value", and spec 7.10
// gives C no context).
static LLVMMetadataRef debug_signature(Backend *b, Type **params, s64 param_count, Type **results,
                                       s64 result_count, Type *context, bool by_value, s32 depth, s32 *levels) {
    // The results returned (rather than through a pointer), and the one,
    // when there's exactly one.
    s64 pointers = 0, returned = 0;
    Type *direct = nullptr;
    for (s64 i = 0; i < result_count; i++) {
        if (type_is_aggregate(results[i]) && !by_value) {
            pointers++;
        } else {
            returned++;
            direct = results[i];
        }
    }
    LLVMMetadataRef *types = arena_new_array<LLVMMetadataRef>(b->arena, 2 + pointers + param_count);
    s64 count = 0;
    types[count++] = returned == 1 ? (depth < 0 ? debug_type_at(b, direct, 0).node
                                                : part_debug_type(b, direct, depth, levels))
                                   : nullptr;
    // The aggregate results' pointers, the context, the parameters (each
    // aggregate a pointer to it, unless by_value).
    for (s64 i = 0; i <= result_count + param_count; i++) {
        Type *t = i < result_count ? results[i] : i == result_count ? context : params[i - result_count - 1];
        if (!t || (i < result_count && (by_value || !type_is_aggregate(t)))) continue;
        LLVMMetadataRef type = depth < 0 ? debug_type_at(b, t, 0).node : part_debug_type(b, t, depth, levels);
        types[count++] = type_is_aggregate(t) && !by_value ? debug_pointer(b, type) : type;
    }
    // A signature is in no file (many procedures, in any files, share
    // one), and LLVM keeps none for it: the file given is the main one.
    return LLVMDIBuilderCreateSubroutineType(b->debug, b->files[0], types, (unsigned)count, LLVMDIFlagZero);
}

// The debug type of a Rig type, t, `depth` levels below the type a
// variable, a procedure or a global asked for (0 for that one): made the
// first time it's asked for, then the same node every time.
//
// - Integers, bool and floats are base types, named as in Rig, of their
//   size, with their encoding: s8 ... s64 and int signed, u16 ... u64
//   unsigned, u8 an unsigned char (so a debugger shows a *u8, and a
//   string's data, as text), bool a boolean, float32 and float64 floats.
// - *T is a pointer to T's debug type; *void to none (C's void *, which a
//   debugger shows as an address only).
// - A struct is a struct type of its fields, each a member at its offset;
//   a union, a union type of its members, all at offset 0. An anonymous
//   member is a member with no name, of its own struct or union type with
//   no name, which a debugger shows as C's (spec 3.19).
// - A tagged union is the C struct it's laid out as: `tag`, an enumeration
//   with no name of its members, and a union with no name of the members
//   that hold something (tagged_members, spec 3.20, 10.7).
// - An enum is an enumeration type of its members (debug_enum).
// - [N]T is an array of N T's.
// - []T, string and [..]T are the structs they're laid out as, named as
//   Rig names them ("[]int", "string", "[..]int"): a [..]T's four members
//   are a view's two, then allocated and allocator (resizable_members).
// - A procedure type is a pointer to the subroutine type of its signature
//   (debug_signature), as a C function pointer is: a debugger shows a
//   value as the address and the procedure there (gdb: `(int (*)(int,
//   int)) 0x401136 <add>`), and can call through it.
//
// This calls itself at most DEBUG_TYPE_LEVELS - 1 levels down, and no
// count it keeps is more than DEBUG_TYPE_LEVELS, wherever the type is made
// (though a chain through cycles can be longer than its count says: see
// DEBUG_TYPE_LEVELS). A type made DEBUG_TYPE_LEVELS - 1 levels down is its
// stand-in (a declaration, or a pointer to no type), and so is a part
// whose own count is DEBUG_TYPE_LEVELS already (part_debug_type); a tagged
// union is its stand-in one level sooner, since its members' types are two
// levels below it (their union is one: tagged_members). So made first on
// its own, a long chain of types is cut where it reaches the limit, and a
// type that holds the chain's head is cut at the head. A cut is for good:
// the type remembered is the one with the stand-in. So with
// S1 :: struct { s: S0; } ... S50000 :: struct { s: S49999; },
// a variable v of S50000 made first has v.s ... down to S49002, 998 fields
// down, whose s is a declared S49001, which gdb shows in full only if
// another variable needed S49001's own definition
// (llvm_debug_types_stop_at_a_depth).
static Debug_Type debug_type_at(Backend *b, Type *t, s32 depth) {
    if (t->kind == TYPE_VOID) return {nullptr, 0};  // only behind a pointer: *void
    Debug_Type made = cached_debug_type(b, t);
    if (made.node) return made;
    switch (t->kind) {
    case TYPE_INTEGER:
    case TYPE_BOOL:
    case TYPE_FLOAT: {
        unsigned encoding = t->kind == TYPE_BOOL    ? DW_ATE_boolean
                            : t->kind == TYPE_FLOAT ? DW_ATE_float
                            : t->is_signed          ? DW_ATE_signed
                            : t->size == 1          ? DW_ATE_unsigned_char
                                                    : DW_ATE_unsigned;
        LLVMMetadataRef base = LLVMDIBuilderCreateBasicType(b->debug, (const char *)t->name.data,
                                                            (size_t)t->name.count, (u64)t->size * 8, encoding,
                                                            LLVMDIFlagZero);
        return remember_debug_type(b, t, Debug_Type{base, 1});
    }
    case TYPE_ENUM: return debug_enum(b, t);
    default: break;
    }
    bool tagged = t->kind == TYPE_STRUCT && t->is_tagged;
    if (depth >= DEBUG_TYPE_LEVELS - (tagged ? 2 : 1)) return stand_in_debug_type(b, t);
    s32 levels = 1;
    switch (t->kind) {
    case TYPE_POINTER: {
        // The pointee first. Making it may have made this pointer already (a
        // *S whose S holds a *S): then that one is the pointer.
        LLVMMetadataRef pointee = part_debug_type(b, t->pointee, depth, &levels);
        made = cached_debug_type(b, t);
        if (made.node) return made;
        return remember_debug_type(
            b, t, Debug_Type{LLVMDIBuilderCreatePointerType(b->debug, pointee, 64, 0, 0, nullptr, 0), levels});
    }
    case TYPE_ARRAY: {
        // N of the element, indexed from 0: a subrange of N elements (of 0
        // for [0]T). (The element first, which may have made this array, as
        // above.)
        LLVMMetadataRef element = part_debug_type(b, t->element, depth, &levels);
        made = cached_debug_type(b, t);
        if (made.node) return made;
        LLVMMetadataRef range = LLVMDIBuilderGetOrCreateSubrange(b->debug, 0, t->count);
        return remember_debug_type(
            b, t,
            Debug_Type{LLVMDIBuilderCreateArrayType(b->debug, (u64)t->size * 8, (u32)t->align * 8, element, &range, 1),
                       levels});
    }
    case TYPE_PROC: {
        // Its parts first, which may have made this type already (a
        // procedure type taking a struct that holds one): then that one is it.
        // A type that isn't #c_call is one of procedures that take the
        // context (spec 7.10), so its signature lists the *Context after the
        // result pointers, and a debugger's call through a value of it passes
        // one (gdb's `print f(context, 10, 20)`). A #c_call type's is C's,
        // its structs by value, as a call through it passes them (spec
        // 10.4). (Context holds an Allocator, whose procedure type takes a
        // *Context: a cycle through a struct, which debug_struct breaks.)
        Type *context = b->context_type && !t->is_c_call ? type_pointer_to(b->context_type) : nullptr;
        LLVMMetadataRef signature = debug_signature(b, t->params, t->param_count, t->results, t->result_count,
                                                    context, t->is_c_call, depth, &levels);
        made = cached_debug_type(b, t);
        if (made.node) return made;
        return remember_debug_type(b, t, Debug_Type{debug_pointer(b, signature), levels});
    }
    case TYPE_VIEW:
    case TYPE_STRING: return debug_struct(b, t, composite_name(b, t), depth, view_members);
    case TYPE_RESIZABLE: return debug_struct(b, t, composite_name(b, t), depth, resizable_members);
    case TYPE_STRUCT:
        return debug_struct(b, t, composite_name(b, t), depth, t->is_tagged ? tagged_members : struct_members);
    default: RIG_ASSERT(!"a type no variable has"); return {};
    }
}

// The debug type of t, a variable's, a procedure's result or parameter's,
// or a global's: null for none (void).
static LLVMMetadataRef debug_type(Backend *b, Type *t) {
    return debug_type_at(b, t, 0).node;
}

// How many hidden result pointers procedure p has: one per aggregate
// result (spec 10.4), its first parameters. A C signature's (Ir_Proc.c_abi)
// count none: its aggregate result is returned as C returns it, in pieces,
// through an sret pointer C passes, or not at all (c_abi.h). So
// declare_variables makes no result$ for it, and its parameters' ArgNo are
// their own, v->arg, as C's are, whatever it's passed as. (Without this,
// a #c_call body returning its aggregate in pieces, which has no pointer,
// would take its first piece for one.)
static s64 result_pointers(Ir_Proc *p) {
    if (p->c_abi) return 0;
    s64 count = 0;
    for (s64 i = 0; i < p->source_results.count; i++) count += type_is_aggregate(p->source_results[i]);
    return count;
}

// Makes the blocks and loops of p that declare nothing themselves blocks for
// gdb. It keeps one place of a line per lexical block, the first, so a
// breakpoint on a `while` line stops at every test only when the loop is a
// block of its own, apart from the jump into it, and one on a deferred line
// in every copy only when each copy is one. But LLVM's DWARF writer leaves a
// lexical block that declares nothing out, and gdb knows none such, while a
// local is in the block its declaration starts, not in the loop's or the
// copy's (ir.h's "Scopes"). So each such scope that is a loop's, or holds a
// declaration's, declares a type, block$: LLVM and gdb keep a block that
// does, and no debugger lists a type among a frame's variables. (LLVM leaves
// out a block that declares only a label.) It's no Rig name (as result$
// isn't), and is a name for void. In no file and at no line, it's as small as
// it can be. None is needed optimised, when a local is in its block's scope,
// nor in CodeView: cdb keeps every place of a line.
static void mark_scopes(Backend *b, Arena *a, Ir_Proc *p, Body *body) {
    if (b->optimize || b->target == TARGET_WINDOWS_X64) return;
    bool *declares = arena_new_array<bool>(a, p->scopes.count);
    bool *needs_block = arena_new_array<bool>(a, p->scopes.count);
    for (s64 i = 0; i < p->vars.count; i++) declares[p->vars[i].scope] = true;
    for (s64 i = 1; i < p->scopes.count; i++) {
        Ir_Scope *s = &p->scopes[i];
        if (s->of_loop) needs_block[i] = true;
        if (s->of_declaration) needs_block[s->parent] = true;
    }
    for (s64 i = 1; i < p->scopes.count; i++) {
        if (declares[i] || !needs_block[i]) continue;
        LLVMDIBuilderCreateTypedef(b->debug, nullptr, "block$", 6, nullptr, 0, body->scopes[i], 0);
    }
}

// The subprogram of procedure p, given to its LLVM function, and its
// lexical blocks, in body->scopes. Nothing for a procedure without a source
// name (one the compiler made) or in a module without debug information.
static void begin_procedure_debug_info(Backend *b, Arena *a, Ir_Proc *p, LLVMValueRef function, Body *body) {
    // Preload's __runtime_init and __save_command_line have none either
    // (Ir_Proc.no_debug_info), as the compiler's own procedures: a debugger
    // steps over main's calls of them.
    if (!b->debug || p->source_name.count == 0 || p->no_debug_info) return;
    RIG_ASSERT(p->scopes.count > 0);
    // The procedure's type: a list of types, its result's first (null for
    // none), then its parameters' (debug_signature). It says how the
    // procedure is called (spec 10.4), the same in DWARF and CodeView, the
    // same as a value of its procedure type says.
    //
    // A debugger calling a procedure from an expression passes the
    // parameters its debug information shows, as C passes them, and takes
    // the result from where C leaves one. Described so, that is what the
    // procedure expects: gdb's `print sum(context, &q)` and cdb's `.call
    // sum(context, &q)` pass the context (spec 7.10: the hidden *Context
    // after the result pointers, the variable context where the debugger
    // stopped) and q's address, and gdb's `print make(&q, context, 7)` and
    // cdb's `.call make(&q, context, 7)` the address make writes its Pair
    // to first, and a `finish` out of make shows no value. Described as C
    // would pass the types, a debugger would pass a struct by value where sum
    // expects its address, leave make's result pointer out (crashing the
    // program), and read a returned struct from rax and rdx, as C returns 16
    // bytes, showing whatever those registers held (measured with gdb). DWARF
    // can mark a struct type as passed by reference
    // (DW_CC_pass_by_reference), but gdb honours that only in a C++ unit
    // (measured: in a C unit, sum(q) still passed q by value), and C++'s
    // expressions take C++'s keywords, so a Rig variable named `new` or
    // `class` couldn't be printed; nor can the mark be put on an array.
    //
    // gdb takes only the result from this type: DWARF describes a defined
    // function's parameters by its parameter variables, and cdb counts
    // those to check a call's arguments (measured: without the result
    // pointer's, `.call make(9)` was taken, 9 put where the pointer goes).
    // So declare_variables makes the same parameters variables: each
    // result pointer, then the context when the procedure takes it (its
    // first Ir_Var, arg 1), then each visible parameter, an aggregate one as
    // the pointer it is.
    //
    // A #c_call procedure (Ir_Proc.c_abi) is called by C, which passes its
    // structs as C does, and so does a debugger told so: its type is C's,
    // a struct parameter of the struct's type and a struct result the
    // result (debug_signature's by_value), as clang describes the same C
    // function. Its parameters are its own variables, a struct one in the
    // slot the prologue filled (declare_variables), with no result$: gdb's
    // `print scale(v, 3)` passes v in xmm0 on Linux, as C would, and a
    // `finish` shows the Vector2 scale returned there. (cdb's `.call` can't
    // pass a struct by value at all, so it can't call one.)
    s64 params = 0;
    while (params < p->vars.count && p->vars[params].arg > 0) params++;
    Type **param_types = arena_new_array<Type *>(a, params);
    for (s64 i = 0; i < params; i++) {
        RIG_ASSERT(p->vars[i].arg == i + 1);
        param_types[i] = p->vars[i].type;
    }
    LLVMMetadataRef type = debug_signature(b, param_types, params, p->source_results.data, p->source_results.count,
                                           nullptr, p->c_abi, -1, nullptr);
    // Its Rig name, and no linkage name (the symbol's): given one, gdb
    // names the procedure by it, so a Rig `write` that LLVM renamed write.1
    // (C's write was taken first) would be write.1 to `break` and `bt`.
    // Local to the unit unless exported, as its symbol is; a definition;
    // prototyped, as a C function with a parameter list is; optimised when
    // the module is, as the compile unit says. In the file it's declared
    // in, which is where its scopes, its variables and so every line of its
    // body are (ir.h's "Positions"): a location names no file of its own,
    // and takes its scope's, so a breakpoint on a line of a loaded file,
    // and a stop or a backtrace there, finds that file. A module's is
    // scoped in its module's namespace (Ir_Proc.debug_scope, spec 10.7),
    // still in its file: cdb names it json::skip_spaces, and gdb, which
    // reads no namespace in a C unit, skip_spaces.
    LLVMMetadataRef file = debug_file(b, p->pos);
    LLVMMetadataRef subprogram = LLVMDIBuilderCreateFunction(
        b->debug, declaration_scope(b, p->debug_scope, file), (const char *)p->source_name.data,
        (size_t)p->source_name.count, nullptr, 0, file,
        (unsigned)p->pos.line, type, !p->is_export, 1, (unsigned)p->body.line, LLVMDIFlagPrototyped, b->optimize);
    LLVMSetSubprogram(function, subprogram);

    // Scope 0 is the body, the subprogram itself; each other scope is a
    // lexical block inside its parent, which comes before it, in the
    // procedure's file. But optimised, the one a local's declaration starts
    // stands for its parent, as if the local were declared for the whole
    // block, unless it hides a name a debugger shows (Ir_Scope.hides).
    // There a debugger knows where a local has a value, and which, from
    // LLVM's records of each value it's given, not from a slot, so it shows
    // none before the declaration, and LLVM drops the records outside the
    // local's scope: a declaration's store is outside it, and what is known
    // of the value there would be lost (<value unavailable> where the whole
    // block's scope shows it). In the block of its way out, a copy of
    // deferred code would then be in the scope of every local declared there,
    // one that hides a name it reads too, so it's where its defer was
    // reached instead (Ir_Scope.reached).
    body->scopes = arena_new_array<LLVMMetadataRef>(a, p->scopes.count);
    body->scope_count = p->scopes.count;
    body->scopes[0] = subprogram;
    body->file = p->pos.file;
    for (s64 i = 1; i < p->scopes.count; i++) {
        Ir_Scope *s = &p->scopes[i];
        RIG_ASSERT(s->parent >= 0 && s->parent < i);
        RIG_ASSERT(s->pos.file == body->file);
        if (b->optimize && s->of_declaration && s->hides != HIDES_SHOWN) {
            body->scopes[i] = body->scopes[s->parent];
            continue;
        }
        s32 parent = b->optimize && s->reached >= 0 ? s->reached : s->parent;
        body->scopes[i] = LLVMDIBuilderCreateLexicalBlock(b->debug, body->scopes[parent], file,
                                                          (unsigned)s->pos.line, (unsigned)s->pos.col);
    }
    mark_scopes(b, a, p, body);
}

// The location the next instructions built get: instr's line, column and
// scope, or none. A procedure with no subprogram has no locations at all;
// in one with a subprogram, every instruction from the IR has a position
// but the prologue's (ir.h's "Positions"), which gets none.
//
// On Windows the column is 0, as clang-cl writes it: CodeView's line table
// starts a new entry at each change of column, so a line holding a call
// and its argument's computation would be several entries, and cdb refuses
// a breakpoint on a line with several (and steps through each).
static void set_location(Backend *b, Body *body, Ir_Instr *instr) {
    if (!body->scopes) return;
    LLVMMetadataRef location = nullptr;
    if (instr->pos.line > 0) {
        RIG_ASSERT(instr->scope >= 0 && instr->scope < body->scope_count);
        RIG_ASSERT(instr->pos.file == body->file);
        unsigned column = b->target == TARGET_WINDOWS_X64 ? 0 : (unsigned)instr->pos.col;
        location = LLVMDIBuilderCreateDebugLocation(b->context, (unsigned)instr->pos.line, column,
                                                    body->scopes[instr->scope], nullptr);
    }
    LLVMSetCurrentDebugLocation2(body->builder, location);
}

// One instruction, appended where the builder is. Each LLVM instruction it
// makes gets the IR instruction's location (set_location), the calls LLVM
// makes for a copy or a zero included.
static void build_instr(Backend *b, Arena *a, Ir_Module *m, Body *body, Ir_Instr *instr) {
    LLVMContextRef c = b->context;
    LLVMBuilderRef builder = body->builder;
    LLVMValueRef v = nullptr;
    set_location(b, body, instr);
    switch (instr->op) {
    case IR_CONST:
        // LLVM's integer constants are integers only: a ptr constant, which
        // is always 0, is LLVM's null, and a float one is a real constant.
        if (ir_is_float(instr->type)) {
            v = float_constant(c, instr->type, instr->constant);
        } else if (instr->type == IR_PTR) {
            RIG_ASSERT(instr->constant == 0);
            v = LLVMConstNull(llvm_type(c, IR_PTR));
        } else {
            v = LLVMConstInt(llvm_type(c, instr->type), instr->constant, 0);
        }
        break;
    case IR_ADDR: v = llvm_global(body, instr->target); break;
    case IR_PROC_ADDR: v = llvm_function(body, instr->target); break;
    case IR_CALL:
    case IR_CALL_INDIRECT: {
        // A call through a procedure value is a call of the ptr, with the
        // function type and attributes a call of the procedure itself has:
        // its signature's.
        bool direct = instr->op == IR_CALL;
        Ir_Proc *callee = direct ? m->procs[instr->target] : instr->signature;
        LLVMValueRef function = direct ? llvm_function(body, instr->target) : value(body, instr->a);
        // A block's arguments (Ir_Param.block) are put into one array.
        LLVMValueRef *args = arena_new_array<LLVMValueRef>(a, instr->args.count ? instr->args.count : 1);
        unsigned count = 0;
        for (s64 k = 0; k < instr->args.count;) {
            s32 block = k < callee->params.count ? callee->params[k].block : 0;
            if (!block) {
                args[count++] = value(body, instr->args[k++]);
                continue;
            }
            LLVMValueRef array = LLVMGetUndef(LLVMArrayType2(llvm_type(c, callee->params[k].type), (u64)block));
            for (s32 j = 0; j < block; j++) {
                array = LLVMBuildInsertValue(builder, array, value(body, instr->args[k + j]), (unsigned)j, "");
            }
            args[count++] = array;
            k += block;
        }
        LLVMValueRef call = LLVMBuildCall2(builder, function_type(c, callee, a), function, args, count, "");
        mark_extensions(b, callee, call, true);
        mark_c_parameters(b, callee, call, true);
        if (callee->results.count == 1) {
            v = call;
        } else if (callee->results.count > 1) {
            // The struct taken apart: one value per result, consecutive.
            RIG_ASSERT(instr->result >= 0 && instr->result + callee->results.count <= body->value_count);
            for (s64 k = 0; k < callee->results.count; k++) {
                body->values[instr->result + k] = LLVMBuildExtractValue(builder, call, (unsigned)k, "");
            }
            return;
        }
        break;
    }
    case IR_SEXT: v = LLVMBuildSExt(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_ZEXT: v = LLVMBuildZExt(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_TRUNC: v = LLVMBuildTrunc(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_FPEXT: v = LLVMBuildFPExt(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_FPTRUNC: v = LLVMBuildFPTrunc(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_SITOFP: v = LLVMBuildSIToFP(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_UITOFP: v = LLVMBuildUIToFP(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_FPTOSI_SAT:
    case IR_FPTOUI_SAT:
        v = build_saturating(b, builder, instr->op == IR_FPTOSI_SAT, value(body, instr->a),
                             llvm_type(c, instr->type));
        break;
    case IR_LOCAL: return;  // its alloca is already in the entry block (build_body)
    case IR_LOAD:
        v = LLVMBuildLoad2(builder, memory_type(c, instr->type), value(body, instr->a), "");
        // A bool is a byte in memory (memory_type): any byte but 0 is true.
        if (instr->type == IR_I1) v = LLVMBuildICmp(builder, LLVMIntNE, v, LLVMConstNull(LLVMTypeOf(v)), "");
        break;
    case IR_STORE: {
        // A bool is stored as the byte 0 or 1.
        LLVMValueRef stored = value(body, instr->a);
        if (instr->type == IR_I1) stored = LLVMBuildZExt(builder, stored, memory_type(c, IR_I1), "");
        LLVMBuildStore(builder, stored, value(body, instr->b));
        break;
    }
    case IR_ADD:
    case IR_SUB:
    case IR_MUL:
    case IR_SDIV:
    case IR_UDIV:
    case IR_SREM:
    case IR_UREM:
    case IR_AND:
    case IR_OR:
    case IR_XOR:
    case IR_SHL:
    case IR_LSHR:
    case IR_ASHR:
    case IR_FADD:
    case IR_FSUB:
    case IR_FMUL:
    case IR_FDIV:
        // LLVMBuildBinOp sets no flag: no nsw, nuw or exact on integers, and
        // no fast-math flag on floats (spec 6.4).
        v = LLVMBuildBinOp(builder, llvm_opcode(instr->op), value(body, instr->a), value(body, instr->b), "");
        break;
    case IR_FNEG: v = LLVMBuildFNeg(builder, value(body, instr->a), ""); break;
    case IR_CMP:
        v = LLVMBuildICmp(builder, llvm_predicate(instr->pred), value(body, instr->a), value(body, instr->b), "");
        break;
    case IR_FCMP:
        v = LLVMBuildFCmp(builder, llvm_real_predicate(instr->pred), value(body, instr->a), value(body, instr->b),
                          "");
        break;
    case IR_SELECT:
        v = LLVMBuildSelect(builder, value(body, instr->c), value(body, instr->a), value(body, instr->b), "");
        break;
    case IR_PTRADD: {
        // getelementptr i8, ptr %a, i64 %b: the address %b bytes on, without
        // inbounds (LLVMBuildGEP2 sets no flag). With inbounds, an address
        // outside the object %a points into would be poison; Rig's pointer
        // arithmetic may go anywhere, and only a load or store through the
        // result can be wrong (spec 6.4).
        LLVMValueRef offset = value(body, instr->b);
        v = LLVMBuildGEP2(builder, LLVMInt8TypeInContext(c), value(body, instr->a), &offset, 1, "");
        break;
    }
    case IR_PTRTOINT: v = LLVMBuildPtrToInt(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_INTTOPTR: v = LLVMBuildIntToPtr(builder, value(body, instr->a), llvm_type(c, instr->type), ""); break;
    case IR_COPY:
        // llvm.memmove, not llvm.memcpy, which would assume the two sides
        // don't overlap: Rig's `a = a;` and a struct copied into itself
        // through a pointer must work. Alignment 1 on both sides, since
        // nothing is assumed about where a pointer points; LLVM still copies
        // in wide moves on x86, which doesn't need aligned addresses.
        LLVMBuildMemMove(builder, value(body, instr->a), 1, value(body, instr->b), 1,
                         LLVMConstInt(LLVMInt64TypeInContext(c), instr->constant, 0));
        break;
    case IR_ZERO:
        LLVMBuildMemSet(builder, value(body, instr->a), LLVMConstNull(LLVMInt8TypeInContext(c)),
                        LLVMConstInt(LLVMInt64TypeInContext(c), instr->constant, 0), 1);
        break;
    case IR_JUMP: LLVMBuildBr(builder, llvm_block(body, instr->target)); break;
    case IR_BRANCH:
        LLVMBuildCondBr(builder, value(body, instr->c), llvm_block(body, instr->target),
                        llvm_block(body, instr->target2));
        break;
    case IR_SWITCH: {
        // LLVM's switch: the default's block, then each case's value, a
        // constant of the switch's type, and its block. LLVM lowers it as C's
        // switch is, to a jump table, a search or a chain of compares.
        LLVMTypeRef type = llvm_type(c, instr->type);
        LLVMValueRef sw = LLVMBuildSwitch(builder, value(body, instr->a), llvm_block(body, instr->target),
                                          (unsigned)instr->cases.count);
        for (s64 k = 0; k < instr->cases.count; k++) {
            LLVMAddCase(sw, LLVMConstInt(type, instr->cases[k].value, 0), llvm_block(body, instr->cases[k].block));
        }
        break;
    }
    case IR_RET:
        if (instr->args.count == 0) {
            LLVMBuildRetVoid(builder);
        } else if (instr->args.count == 1) {
            LLVMBuildRet(builder, value(body, instr->args[0]));
        } else {
            // Several results: the struct, built one field at a time from
            // poison (a value with nothing in it yet), returned whole. Its
            // type is the values' own, not taken from the procedure: when the
            // two disagree (a ret of two values from a procedure with one
            // result), the struct is still well formed and LLVM's verifier
            // reports the mismatched return, as for 0 or 1 values.
            LLVMValueRef *values = arena_new_array<LLVMValueRef>(a, instr->args.count);
            LLVMTypeRef *fields = arena_new_array<LLVMTypeRef>(a, instr->args.count);
            for (s64 k = 0; k < instr->args.count; k++) {
                values[k] = value(body, instr->args[k]);
                fields[k] = LLVMTypeOf(values[k]);
            }
            LLVMValueRef all = LLVMGetPoison(LLVMStructTypeInContext(c, fields, (unsigned)instr->args.count, 0));
            for (s64 k = 0; k < instr->args.count; k++) {
                all = LLVMBuildInsertValue(builder, all, values[k], (unsigned)k, "");
            }
            LLVMBuildRet(builder, all);
        }
        break;
    case IR_PANIC: {
        LLVMValueRef args[2];
        if (instr->target >= 0) {
            // A string literal's bytes but the zero that ends them.
            Ir_Global *g = &m->globals[instr->target];
            RIG_ASSERT(g->type == IR_VOID && !g->has_layout && g->bytes.count > 0);
            args[0] = llvm_global(body, instr->target);
            args[1] = LLVMConstInt(LLVMInt64TypeInContext(c), (u64)(g->bytes.count - 1), 0);
        } else {
            // A message made at run time: where its bytes are, and how many.
            args[0] = value(body, instr->a);
            args[1] = value(body, instr->b);
        }
        LLVMBuildCall2(builder, b->panic_type, b->panic, args, 2, "");
        LLVMBuildUnreachable(builder);
        break;
    }
    case IR_UNREACHABLE: LLVMBuildUnreachable(builder); break;
    }
    if (instr->result >= 0) {
        RIG_ASSERT(instr->result < body->value_count);
        body->values[instr->result] = v;
    }
}

// A number constant's bits (Ir_Var.constant) as its debug information
// gives them, which a debugger reads by the constant's type, its low bytes
// as wide as the type: a float32's, which the IR keeps as a double's,
// become the float's own 32 bits, zero-extended. The double is a float32's
// value already (the checker rounds it: check_expr.cpp's round_to), an
// infinity or a NaN included, so the cast is exact. Any other is unchanged.
static u64 debug_constant_bits(Type *t, u64 bits) {
    if (t->kind != TYPE_FLOAT || t->size != 4) return bits;
    f32 value = (f32)f64_from_bits(bits);
    u32 narrow = 0;
    memcpy(&narrow, &value, sizeof narrow);
    return narrow;
}

// The flags of a parameter the compiler made, result$ or the context: marked
// artificial, but for lldb (declare_variables says why).
static LLVMDIFlags hidden_parameter_flags(Backend *b) {
    return b->target == TARGET_MACOS_ARM64 ? LLVMDIFlagZero : LLVMDIFlagArtificial;
}

// Procedure p's variables (Ir_Var), each a DILocalVariable in its scope,
// at its line, of its type, and declared where it lives: a declare record
// (#dbg_declare) says the variable is the memory a stack slot (an alloca)
// holds, for the whole of its scope. At -O0 every variable stays in its
// slot, at a fixed offset from the frame pointer, so that one fact is true
// wherever the program stops, and the debugger reads and writes it there.
// A body's constants, which p->vars holds too, have no slot and are
// described otherwise (the last two kinds below). The records go at the
// end of the entry block, before any of its code: the builder is there,
// after the hoisted allocas (build_body).
//
// - A local, an iterator, it_index or a scalar parameter (IR_VAR_SLOT)
//   lives in its own slot: lowering stores a parameter there on entry and
//   reads it from there, as clang does at -O0, so the slot is where the
//   program itself keeps it. A parameter's is a parameter variable, with
//   its place among the parameters (ArgNo). So is a C signature's struct
//   parameter (Ir_Proc.c_abi): lowering's prologue stores its pieces into
//   a slot of the struct's, or copies the struct there from C's pointer,
//   so the variable is the struct, by value, as its procedure's type says
//   (begin_procedure_debug_info), and as clang's -O0 keeps a struct C
//   passed in registers. But on Windows a struct, union or tagged union
//   parameter of any size but 1, 2, 4 and 8 (Ir_Var.by_reference, which
//   lowering marks) is passed by a pointer to a copy, and cdb reads a
//   parameter of such a struct as that pointer: where the variable is, it
//   takes the first 8 bytes for the struct's address (measured: a Matrix
//   slot holding 1.0 in m0 was shown as `struct Matrix * m = 0x3f800000`).
//   So the variable is a slot holding the address of the struct's own
//   slot, stored here, of the struct's type: cdb shows `struct Matrix * m`
//   at that address, and takes `m->m15`, the body's own copy, the one it
//   reads (so a value a debugger writes there is the one the program goes
//   on with).
//   Why not as clang does: clang declares such a C parameter on the slot
//   that holds C's pointer, with the expression DW_OP_deref, and cdb then
//   shows the struct by value. That depends on the PDB's producer, though.
//   Measured with this backend's producer (begin_debug_info): the address
//   slot declared with DW_OP_deref, cdb read the address once more than
//   the expression says, and showed `struct Matrix * m = 0x3f800000`
//   again; and clang's own C, so declared, showed the same when its
//   producer was made Rig's, or when it was linked into a Rig program. So
//   the slot here holds the address cdb expects, with no expression. On
//   macOS, where such a struct of more than 16 bytes is passed by a pointer
//   too, the variable is the struct's own slot, as on Linux.
// - An aggregate parameter (IR_VAR_ADDRESS) is the address of the caller's
//   copy, which arrives in a register, and a register is soon used for
//   something else (gdb would say <optimized out>). So the address is
//   stored into a slot of its own here, and the variable is the slot,
//   typed as the pointer it holds, a pointer to the aggregate (`[]int *`):
//   what the procedure takes, as its type says
//   (begin_procedure_debug_info), so a debugger calls it with an address
//   (gdb's `print sum(context, &q)`, the context first: below). gdb shows
//   the address and takes `p->a`, `*p` and `p.a` (it reads `.` through a
//   pointer too); cdb takes `p->a`; Visual Studio's debugger, VS Code's on
//   Windows, shows the fields and takes `a.count`, as it does for any pointer
//   to a struct. (The variable could be the value at the address the slot
//   holds instead, the declare's expression DW_OP_deref, as clang declares an
//   argument passed by its address: gdb would show the struct, but call the
//   procedure with it by value. And on Windows LLVM writes a deref'd slot as
//   CodeView's S_DEFRANGE_REGISTER_REL_INDIR, "at the address held at this
//   offset from the frame pointer", which cdb reads but Visual Studio's
//   debugger doesn't: the parameter would be missing from its Variables view.
//   A C++ reference, `[]int &`, would be closer to a parameter, but LLVM-C
//   makes a reference type without a size, and CodeView would then call it a
//   32-bit pointer.)
// - Each hidden result pointer of a Rig procedure (one per aggregate
//   result, the IR's first parameters; a C signature's sret pointer is
//   none, result_pointers) is a parameter variable too, the first ones, so
//   a debugger shows it and calls the procedure with it, before the
//   context: gdb's `print make(&q, context, 7)`, cdb's `.call make(&q,
//   context, 7)`. It's stored into a slot of its own like an aggregate
//   parameter's address, and the variable is the slot: a pointer to the
//   result's type. It's named result$ (result$1, result$2, ... for
//   several), which can't be a Rig name (Rig's names are C's: letters,
//   digits and '_'), but which both debuggers take in an expression (gdb's
//   `print result$`, cdb's `?? result$`), where gdb would take $result for
//   one of its own convenience variables. (What it points at, the caller's
//   memory for the result, holds the result once `return` has written it
//   there, or, when a local the procedure returns lives there, as that
//   local changes: below.) It's artificial (DW_AT_artificial): made by the
//   compiler, not declared in the source. But on macOS neither it nor the
//   context is marked so (hidden_parameter_flags): lldb leaves an artificial
//   parameter out of the procedure's type, and so refused `expression
//   twice(context, 3)`, and took `twice(3)`, passing 3 as the context.
// - A local the procedure returns, living in an aggregate result's memory
//   (IR_VAR_RESULT, issue #274: lowering's find_returned_locals), has no
//   slot of its own: it's declared on that result's result$ slot, the one
//   above, which holds its address. How differs by system, as each one's
//   debuggers read it right (measured with a Pair of four ints, `q :=
//   make(5);`, stopped at make's `return p;`):
//   - On Linux it's the value there, of the local's own type, the
//     declare's expression DW_OP_deref, as clang declares a C variable
//     living in its sret memory: gdb's `info locals` shows `p = {a = 5, b
//     = 6, ...}`, `print p.b` is 6, `&p` is result$, and `set var p.c =
//     42` writes main's q.c.
//   - On Windows it's a pointer to its type in the slot, with no
//     expression, as an aggregate parameter is (above): cdb's `dv /t` is
//     `struct Pair * p = 0x...`, result$'s value, and `?? p->b` is 6;
//     `?? p->c = 42` writes q.c. Declared by value with DW_OP_deref,
//     LLVM writes it as CodeView's S_DEFRANGE_REGISTER_REL_INDIR: cdb's dx
//     reads that right, but its ?? reads `p.a` and fails at `p.b` with a
//     memory access error, and `?? p.c = 42` writes somewhere else. (Nor,
//     as the parameter's paragraph above says, does Visual Studio's
//     debugger read that record, though it wasn't tried for this local.)
// - The context (spec 7.10) is a variable in a slot (IR_VAR_SLOT) named
//   context, artificial too (Ir_Var.artificial): in a procedure that takes
//   it, the hidden parameter after the result pointers, its ArgNo the one
//   after theirs (arg 1 in lowering's count, which leaves them out); in
//   main and a run's procedure, a local holding default_context's address;
//   in a push_context's block, a local of the block holding the pushed
//   context's address.
// - A constant that is a number, a bool or null (IR_VAR_CONSTANT) has no
//   storage: it's a DILocalVariable whose value a value record
//   (#dbg_value) at the same place gives, for the whole of its scope, so
//   LLVM writes it as a constant inside its block (CodeView's S_CONSTANT,
//   DWARF's DW_AT_const_value; the debug comment says why not a global
//   variable expression). The value is an i64 of its bits, a float's too
//   (debug_constant_bits): given a double, LLVM's CodeView writer drops it
//   (cdb's <value unavailable>), while the variable's type tells a
//   debugger how to read the bits. Having no storage, it isn't one of the
//   variables VS Code's Variables view lists (that's a frame's locals with
//   a place in memory), though its Watch, hover and Debug Console find it.
// - A constant in read-only data (IR_VAR_GLOBAL) is a DIGlobalVariable
//   scoped to its block, attached to its const.N (llvm_global, of the
//   globals build_body set). The DIBuilder lists it in its subprogram's
//   retained nodes, as LLVM's verifier wants a function's own globals. In
//   deferred code each copy declares it again: one const.N with a
//   variable per copy, each in its copy's block.
//
// Those stores run before the body, with no location (the builder has
// none yet), as lowering's stores of the scalar parameters have none: the
// prologue ends at the first instruction with a location, and a breakpoint
// on the procedure stops there, so with the stores before it the
// parameters are in their slots when it does.
static void declare_variables(Backend *b, Arena *a, Ir_Proc *p, Body *body) {
    if (!body->scopes) return;
    LLVMContextRef c = b->context;
    LLVMBuilderRef builder = body->builder;
    // The slots of the result pointers and of the aggregate parameters'
    // addresses first, every alloca together at the top, then the stores into
    // them. The result pointers are the IR's first parameters, %0 on (spec
    // 10.4). A local living in a result's memory has no slot of its own:
    // it's declared on its result pointer's. A constant has no storage here.
    s64 pointers = result_pointers(p);
    LLVMValueRef *pointer_slots = arena_new_array<LLVMValueRef>(a, pointers ? pointers : 1);
    for (s64 i = 0; i < pointers; i++) {
        RIG_ASSERT(i < p->params.count && p->params[i].type == IR_PTR);
        pointer_slots[i] = LLVMBuildAlloca(builder, llvm_type(c, IR_PTR), "");
    }
    LLVMValueRef *storage = arena_new_array<LLVMValueRef>(a, p->vars.count ? p->vars.count : 1);
    bool cdb = b->target == TARGET_WINDOWS_X64;  // a referenced parameter's slot holds its address (see above)
    for (s64 i = 0; i < p->vars.count; i++) {
        Ir_Var *v = &p->vars[i];
        if (v->kind == IR_VAR_CONSTANT || v->kind == IR_VAR_GLOBAL) continue;
        if (v->kind == IR_VAR_RESULT) {
            RIG_ASSERT(v->value >= 0 && v->value < pointers);
            storage[i] = pointer_slots[v->value];
        } else if (v->kind == IR_VAR_SLOT && !(v->by_reference && cdb)) {
            storage[i] = value(body, v->value);
        } else {
            RIG_ASSERT(v->kind == IR_VAR_SLOT ||
                       (v->value >= 0 && v->value < p->params.count && p->params[v->value].type == IR_PTR));
            storage[i] = LLVMBuildAlloca(builder, llvm_type(c, IR_PTR), "");
        }
    }
    for (s64 i = 0; i < p->vars.count; i++) {
        // An aggregate parameter's address, or a referenced one's own slot's.
        if (p->vars[i].kind == IR_VAR_ADDRESS || (p->vars[i].by_reference && cdb)) {
            LLVMBuildStore(builder, value(body, p->vars[i].value), storage[i]);
        }
    }
    for (s64 i = 0; i < pointers; i++) LLVMBuildStore(builder, value(body, (s32)i), pointer_slots[i]);

    LLVMMetadataRef plain = LLVMDIBuilderCreateExpression(b->debug, nullptr, 0);
    // Each variable is in the procedure's file, as its scopes are.
    LLVMMetadataRef file = debug_file(b, p->pos);
    // The result pointers, parameters 1 to `pointers` (the context and the
    // visible ones come after them), at the procedure's own line: the i-th
    // points at the i-th aggregate result.
    s64 aggregate = 0;
    for (s64 i = 0; i < pointers; i++) {
        while (!type_is_aggregate(p->source_results[aggregate])) aggregate++;
        LLVMMetadataRef type = debug_pointer(b, debug_type(b, p->source_results[aggregate++]));
        String name = pointers == 1 ? str("result$") : string_printf(a, "result$%lld", (long long)i + 1);
        unsigned line = (unsigned)p->pos.line;
        LLVMMetadataRef variable = LLVMDIBuilderCreateParameterVariable(
            b->debug, body->scopes[0], (const char *)name.data, (size_t)name.count, (unsigned)i + 1, file, line,
            type, 1, hidden_parameter_flags(b));
        unsigned column = b->target == TARGET_WINDOWS_X64 ? 0 : (unsigned)p->pos.col;
        LLVMMetadataRef location = LLVMDIBuilderCreateDebugLocation(c, line, column, body->scopes[0], nullptr);
        LLVMDIBuilderInsertDeclareRecordAtEnd(b->debug, pointer_slots[i], variable, plain, location,
                                              body->blocks[0]);
    }
    for (s64 i = 0; i < p->vars.count; i++) {
        Ir_Var *v = &p->vars[i];
        RIG_ASSERT(v->scope >= 0 && v->scope < body->scope_count);
        RIG_ASSERT(v->pos.file == body->file);
        LLVMMetadataRef scope = body->scopes[v->scope];
        LLVMMetadataRef type = debug_type(b, v->type);
        const char *name = (const char *)v->name.data;
        unsigned line = (unsigned)v->pos.line;
        if (v->kind == IR_VAR_GLOBAL) {
            // Data, a pointer to a literal or a procedure that hides a name:
            // its const.N, in its block (see above).
            LLVMMetadataRef variable = LLVMDIBuilderCreateGlobalVariableExpression(
                b->debug, scope, name, (size_t)v->name.count, "", 0, file, line, type, 1, plain, nullptr, 0);
            attach_constant(b, llvm_global(body, v->value), variable);
            continue;
        }
        // An aggregate parameter: a pointer in its slot (see above). A
        // visible parameter's ArgNo counts the result pointers before it,
        // and its v->arg the context before it too. A local living in a
        // result's memory, on result$'s slot (see above): on Windows a
        // pointer to its type, as an aggregate parameter is; on Linux its
        // type, at the address the slot holds, DW_OP_deref (DWARF's 0x06).
        LLVMMetadataRef expression = plain;
        if (v->kind == IR_VAR_ADDRESS) type = debug_pointer(b, type);
        if (v->kind == IR_VAR_RESULT && b->target == TARGET_WINDOWS_X64) {
            type = debug_pointer(b, type);
        } else if (v->kind == IR_VAR_RESULT) {
            u64 deref = 0x06;
            expression = LLVMDIBuilderCreateExpression(b->debug, &deref, 1);
        }
        // AlwaysPreserve: kept even if LLVM finds no use of it (an optimiser
        // could drop a variable that's never read; a debugger still shows
        // it). One the compiler made, the context (spec 7.10: the hidden
        // parameter, or a slot holding it: main's, a run's or a
        // push_context's), is artificial, as result$ is.
        LLVMDIFlags flags = !v->artificial ? LLVMDIFlagZero
                            : v->arg > 0   ? hidden_parameter_flags(b)
                                           : LLVMDIFlagArtificial;
        LLVMMetadataRef variable =
            v->arg > 0 ? LLVMDIBuilderCreateParameterVariable(b->debug, scope, name, (size_t)v->name.count,
                                                              (unsigned)(pointers + v->arg), file, line, type, 1,
                                                              flags)
                       : LLVMDIBuilderCreateAutoVariable(b->debug, scope, name, (size_t)v->name.count, file, line,
                                                         type, 1, flags, 0);
        // The record's own location: the declaration's line, in its scope
        // (column 0 on Windows, as every location there: set_location).
        unsigned column = b->target == TARGET_WINDOWS_X64 ? 0 : (unsigned)v->pos.col;
        LLVMMetadataRef location = LLVMDIBuilderCreateDebugLocation(c, line, column, scope, nullptr);
        if (v->kind == IR_VAR_CONSTANT) {
            // A number: its value, as an i64 of its bits (see above).
            LLVMValueRef bits = LLVMConstInt(LLVMInt64TypeInContext(c), debug_constant_bits(v->type, v->constant), 0);
            LLVMDIBuilderInsertDbgValueRecordAtEnd(b->debug, bits, variable, plain, location, body->blocks[0]);
        } else {
            LLVMDIBuilderInsertDeclareRecordAtEnd(b->debug, storage[i], variable, expression, location,
                                                  body->blocks[0]);
        }
    }
}

// One procedure's body. `functions` holds every procedure's LLVM function,
// by IR index, `globals` every global's.
static void build_body(Backend *b, Arena *a, Ir_Module *m, Ir_Proc *p, LLVMValueRef function,
                       LLVMValueRef *functions, LLVMValueRef *globals) {
    LLVMContextRef c = b->context;
    RIG_ASSERT(p->blocks.count > 0);
    Body body = {};
    body.builder = LLVMCreateBuilderInContext(c);
    // Every LLVM block up front, named as the IR's, so a jump or a branch
    // can name a block that isn't built yet. The first is the entry.
    body.blocks = arena_new_array<LLVMBasicBlockRef>(a, p->blocks.count);
    body.block_count = p->blocks.count;
    for (s64 k = 0; k < p->blocks.count; k++) {
        const char *name = string_cstr(a, string_printf(a, "b%lld", (long long)k));
        body.blocks[k] = LLVMAppendBasicBlockInContext(c, function, name);
    }
    body.values = arena_new_array<LLVMValueRef>(a, p->value_count ? p->value_count : 1);
    body.value_count = p->value_count;
    // A block's parameters (Ir_Param.block) are its array's elements, taken
    // out once the builder is in the entry block, below.
    for (s64 i = 0; i < p->params.count; i += p->params[i].block ? p->params[i].block : 1) {
        body.values[i] = LLVMGetParam(function, llvm_param_index(p, i));
    }
    body.functions = functions;
    body.function_count = m->procs.count;
    body.globals = globals;
    body.global_count = m->globals.count;
    begin_procedure_debug_info(b, a, p, function, &body);

    // Every stack slot's alloca at the top of the entry block, whichever
    // block its IR_LOCAL is in. An alloca takes stack space each time it
    // runs, until the function returns: one in a loop's body would take more
    // on every iteration, and a long loop would overflow the stack. In the
    // entry block each runs once; it's also where LLVM's mem2reg looks for
    // the slots it can turn into registers. A local of bytes (a struct's, an
    // array's) is an alloca of [N x i8] with the alignment it asks for; a
    // bool's slot is a byte (memory_type).
    //
    // They have no location (the builder has none yet), as clang leaves
    // its own: they belong to no statement, and they become no code of
    // their own. A static alloca in the entry block is a slot of the frame
    // the prologue sets up, an offset from the frame pointer, so no
    // instruction runs for it and the line table has nothing to name.
    // (Code that does run before the body, as a store of a parameter into
    // its slot, gets no location for another reason: the prologue ends,
    // and a breakpoint on the procedure stops, at the first instruction
    // with a location, so a store with one would end it before the
    // parameters were all stored.)
    LLVMPositionBuilderAtEnd(body.builder, body.blocks[0]);
    for (s64 i = 0; i < p->params.count; i++) {
        s32 block = p->params[i].block;
        if (!block) continue;
        LLVMValueRef array = body.values[i];
        for (s32 j = 0; j < block; j++) {
            body.values[i + j] = LLVMBuildExtractValue(body.builder, array, (unsigned)j, "");
        }
        i += block - 1;
    }
    for (s64 k = 0; k < p->blocks.count; k++) {
        Ir_Block *block = p->blocks[k];
        for (s64 n = 0; n < block->instrs.count; n++) {
            Ir_Instr *instr = &block->instrs[n];
            if (instr->op != IR_LOCAL) continue;
            RIG_ASSERT(instr->result >= 0);  // ir_emit numbers every local
            LLVMValueRef slot = nullptr;
            if (instr->type == IR_VOID) {
                RIG_ASSERT(instr->align > 0 && (instr->align & (instr->align - 1)) == 0);
                slot = LLVMBuildAlloca(body.builder, bytes_type(c, (s64)instr->constant), "");
                LLVMSetAlignment(slot, instr->align);
            } else {
                slot = LLVMBuildAlloca(body.builder, memory_type(c, instr->type), "");
            }
            body.values[instr->result] = slot;
        }
    }
    declare_variables(b, a, p, &body);

    // Optimised, every stack slot holds zeros before the body runs. A `---`
    // local's slot is never stored to by its declaration, and reading it
    // first gives an unspecified value (spec 8.6); unoptimised that's the
    // bytes the slot held, but to the optimiser a read of memory nothing
    // stored is undefined, and a branch on it unreachable: it would drop the
    // code after it. Zero is one unspecified value, and the optimiser removes
    // the stores the body overwrites. A slot of bytes is zeroed with a
    // memset, as an IR_ZERO is. (A `---` local in a loop still holds its
    // previous iteration's value, as unoptimised.) These run before the
    // body, with no location, as declare_variables' stores do.
    for (s64 k = 0; b->optimize && k < p->blocks.count; k++) {
        Ir_Block *block = p->blocks[k];
        for (s64 n = 0; n < block->instrs.count; n++) {
            Ir_Instr *instr = &block->instrs[n];
            if (instr->op != IR_LOCAL) continue;
            LLVMValueRef slot = body.values[instr->result];
            if (instr->type == IR_VOID) {
                LLVMBuildMemSet(body.builder, slot, LLVMConstNull(LLVMInt8TypeInContext(c)),
                                LLVMConstInt(LLVMInt64TypeInContext(c), instr->constant, 0), instr->align);
            } else {
                LLVMBuildStore(body.builder, LLVMConstNull(memory_type(c, instr->type)), slot);
            }
        }
    }

    for (s64 k = 0; k < p->blocks.count; k++) {
        LLVMPositionBuilderAtEnd(body.builder, body.blocks[k]);
        Ir_Block *block = p->blocks[k];
        for (s64 n = 0; n < block->instrs.count; n++) {
            build_instr(b, a, m, &body, &block->instrs[n]);
        }
    }
    LLVMDisposeBuilder(body.builder);
}

// A zero tail at least this long is a zeroinitializer of its own, after the
// bytes before it, rather than zeros written out in one array with them
// (clang does the same for an array with a long tail of zeros): the
// compiler never holds a big global's zeros, only the bytes the IR gives.
static const s64 LONG_ZEROS = 4096;

// The pieces of a global of bytes, in order: runs of bytes and addresses,
// their types and (when `values` isn't null) their values.
struct Global_Pieces {
    LLVMTypeRef *types;
    LLVMValueRef *values;
    s64 count;
};

static void add_piece(Global_Pieces *p, LLVMTypeRef type, LLVMValueRef value) {
    p->types[p->count] = type;
    if (p->values) p->values[p->count] = value;
    p->count++;
}

// Bytes [from, to) of the global g as pieces: the bytes the IR gives, read
// where they are, and zeros past them (g->bytes.count may be less than
// g->size). All zeros is a zeroinitializer, [N x i8] of no bytes at all;
// given bytes followed by a long tail of zeros (LONG_ZEROS) are two pieces,
// the bytes and the zeroinitializer; with a short tail they're one array,
// its bytes copied out with their zeros.
static void add_byte_run(LLVMContextRef c, Arena *a, Global_Pieces *p, Ir_Global *g, s64 from, s64 to) {
    if (to <= from) return;
    s64 given = g->bytes.count < from ? from : (g->bytes.count < to ? g->bytes.count : to);  // given in [from, given)
    bool zero = true;
    for (s64 i = from; i < given && zero; i++) zero = g->bytes.data[i] == 0;
    if (zero) {
        add_piece(p, bytes_type(c, to - from), p->values ? LLVMConstNull(bytes_type(c, to - from)) : nullptr);
        return;
    }
    const char *bytes = (const char *)g->bytes.data + from;
    if (given < to && to - given < LONG_ZEROS) {
        // A short tail: the run's bytes in one array, the zeros written out.
        if (p->values) {
            char *copy = (char *)arena_alloc(a, (u64)(to - from), 1);  // zeroed
            memcpy(copy, bytes, (size_t)(given - from));
            bytes = copy;
        }
        given = to;
    }
    add_piece(p, bytes_type(c, given - from),
              p->values ? LLVMConstStringInContext2(c, bytes, (size_t)(given - from), 1) : nullptr);
    if (given < to) {
        add_piece(p, bytes_type(c, to - given), p->values ? LLVMConstNull(bytes_type(c, to - given)) : nullptr);
    }
}

// A variable of bytes, or a data constant's bytes, as LLVM has it: its
// type, and, given `globals` and `functions` (every global's and
// procedure's LLVM value, by IR index, m->globals.count and m->procs.count
// of them), its first value in *init.
//
// When it's one run of bytes it's an array of them, [N x i8]
// (zeroinitializer when they're all 0, as a global given no value is,
// whatever its size). Otherwise it's a packed struct (no padding between
// its fields, so each is at the offset it's meant to be) of its pieces: its
// runs of bytes, a long tail of zeros (add_byte_run), and the addresses
// between them. An address isn't a number until the program is linked and
// loaded, so it's a ptr constant, for which LLVM writes the linker a
// relocation:
//
//   @table = internal global <{ [8 x i8], ptr, [8 x i8] }>
//            <{ [8 x i8] c"\03\00\00\00\00\00\00\00", ptr @str.0, [8 x i8] zeroinitializer }>, align 8
//
// A procedure's address is the same: ptr @add.
static LLVMTypeRef byte_global(LLVMContextRef c, Arena *a, Ir_Module *m, Ir_Global *g, LLVMValueRef *globals,
                               LLVMValueRef *functions, LLVMValueRef *init) {
    RIG_ASSERT(g->bytes.count <= g->size);
    // At most two pieces for a run of bytes before each address, the
    // address, and two for the run after the last.
    s64 most = 3 * g->relocs.count + 2;
    Global_Pieces p = {};
    p.types = arena_new_array<LLVMTypeRef>(a, most);
    p.values = globals ? arena_new_array<LLVMValueRef>(a, most) : nullptr;
    s64 at = 0;
    for (s64 i = 0; i <= g->relocs.count; i++) {
        // The run of bytes up to the next address, or to the end.
        bool last = i == g->relocs.count;
        Ir_Reloc r = last ? Ir_Reloc{} : g->relocs[i];
        s64 end = last ? g->size : r.offset;
        // The relocations in increasing order, none overlapping another, and
        // each inside the global and naming one: checked before any byte is
        // read.
        RIG_ASSERT(end >= at && end <= g->size);
        s64 targets = r.is_proc ? m->procs.count : m->globals.count;
        RIG_ASSERT(last || (r.offset + 8 <= g->size && r.global >= 0 && r.global < targets));
        add_byte_run(c, a, &p, g, at, end);
        if (last) break;
        // The address, 8 bytes, which the IR's bytes leave zero.
        for (s64 k = 0; k < 8 && r.offset + k < g->bytes.count; k++) RIG_ASSERT(g->bytes.data[r.offset + k] == 0);
        LLVMValueRef address = !globals ? nullptr : r.is_proc ? functions[r.global] : globals[r.global];
        add_piece(&p, LLVMPointerTypeInContext(c, 0), address);
        at = r.offset + 8;
    }
    if (p.count == 0) {
        // No bytes at all: [0 x i8].
        if (globals) *init = LLVMConstNull(bytes_type(c, 0));
        return bytes_type(c, 0);
    }
    if (p.count == 1 && g->relocs.count == 0) {
        if (globals) *init = p.values[0];
        return p.types[0];
    }
    if (globals) *init = LLVMConstStructInContext(c, p.values, (unsigned)p.count, 1);
    return LLVMStructTypeInContext(c, p.types, (unsigned)p.count, 1);
}

// The program's foreign procedures, each a declaration of its C function
// (ir_c_name: its C name, #foreign libc "free", or else its own), into
// `functions` at its index. They're declared before the program's globals
// and its own procedures, as the runtime's functions are (build_runtime),
// so a C name is always C's: a procedure or a global of the program with
// the same name, free or malloc, is the one LLVM renames (free.1), and as
// an internal symbol it works the same under any name. Rig names don't
// clash with C names, so the program may well have both (spec 7.6), and the
// optimiser, which knows C's functions by name, mustn't take the program's
// for C's (mark_definition). Not every symbol of the program is internal,
// though: main is exported, the entry point the program's start-up code
// calls by that name, and renamed main.1 the program wouldn't link. So no
// other procedure or global of the program is named main: main is the
// program's main's symbol alone, a module's main procedure or global being
// MODULE.main and any other of the program's main$2 (lower.cpp's
// symbol_of), and the checker refuses main as a C name, and the names
// starting with __rig_, of the runtime's procedures, which a foreign
// declaration would take (__rig_panic is defined before this, and the
// declaration would be the one renamed): check_c_name.
//
// One C function is one declaration. A C name declared already, by the
// runtime (exit, say) or by another foreign procedure (free :: (p: *void)
// #foreign libc; beside c_free :: (p: *void) #foreign libc "free";), is
// that declaration: a second would be renamed, free.1, and the linker would
// find no such function. Each procedure's calls still go through its own
// function type and attributes (build_instr), so each is called as it's
// declared, whatever the declaration says; whether they agree with C is the
// program's business, as in C. The declaration is marked as the first one
// says: another's widening attributes could contradict it (an s8's signext
// beside a u8's zeroext), and the verifier refuses both on one parameter.
//
// On Windows a few C names are declared under another (ir_windows_c_name),
// so a foreign procedure links to the function a C program's call reaches.
// The name declared is the one looked up, so time and _time64 declared both
// are one declaration there too. Those are the C runtime's names: a
// library's procedure (Ir_Proc.library) is declared under its C name as it
// is, since a library's own time is its own (spec 10.6).
static void declare_foreign_functions(Backend *b, Ir_Module *m, Arena *a, LLVMValueRef *functions) {
    for (s64 i = 0; i < m->procs.count; i++) {
        Ir_Proc *p = m->procs[i];
        if (!p->is_foreign) continue;
        String c_name = ir_c_name(p);
        if (b->target == TARGET_WINDOWS_X64 && p->library < 0) c_name = ir_windows_c_name(c_name);
        const char *name = string_cstr(a, c_name);
        LLVMValueRef existing = LLVMGetNamedFunction(b->module, name);
        if (existing && LLVMIsDeclaration(existing)) {
            functions[i] = existing;
            continue;
        }
        functions[i] = LLVMAddFunction(b->module, name, function_type(b->context, p, a));
        mark_extensions(b, p, functions[i], false);
        mark_c_parameters(b, p, functions[i], false);
    }
}

// The top-level constants (Ir_Module.constants) a debugger shows, each a
// DIGlobalVariable named as in the source, a module's in its namespace
// (Ir_Var.debug_scope, spec 10.7), of the type it's shown as, local to the
// unit as a Rig global is, at its line of the file that declares it (the
// debug comment's "Constants"). A number, a bool or null (IR_VAR_CONSTANT)
// is in a global variable expression of its value, DW_OP_constu of its bits
// and DW_OP_stack_value, attached to nothing: the DIBuilder lists it in the
// unit's globals, and LLVM writes it as CodeView's S_CONSTANT, DWARF's
// DW_AT_const_value. (A negative integer's bits are its two's complement,
// extended to 64: a debugger reads them by the type, as wide as it is,
// signed or not.) Data, or a pointer to a literal (IR_VAR_GLOBAL), is in
// one whose expression is empty, attached to its const.N, `globals`' LLVM
// global: its memory is the variable.
static void describe_constants(Backend *b, Ir_Module *m, LLVMValueRef *globals) {
    LLVMMetadataRef plain = LLVMDIBuilderCreateExpression(b->debug, nullptr, 0);
    for (s64 i = 0; i < m->constants.count; i++) {
        Ir_Var *v = &m->constants[i];
        LLVMMetadataRef expression = v->kind == IR_VAR_CONSTANT
            ? LLVMDIBuilderCreateConstantValueExpression(b->debug, debug_constant_bits(v->type, v->constant))
            : plain;
        LLVMMetadataRef variable = LLVMDIBuilderCreateGlobalVariableExpression(
            b->debug, declaration_scope(b, v->debug_scope, b->unit), (const char *)v->name.data,
            (size_t)v->name.count, "", 0, debug_file(b, v->pos), (unsigned)v->pos.line, debug_type(b, v->type), 1,
            expression, nullptr, 0);
        if (v->kind == IR_VAR_GLOBAL) {
            RIG_ASSERT(v->value >= 0 && v->value < m->globals.count);
            attach_constant(b, globals[v->value], variable);
        } else {
            RIG_ASSERT(v->kind == IR_VAR_CONSTANT);
        }
    }
}

// Builds and verifies the LLVM module for `m`, and the target machine that
// compiles it. When `optimize` is set, the module is built to be optimised
// (Backend.optimize says how) and the machine compiles at LLVM's default
// level, which optimises; otherwise the machine compiles at its lowest.
// When `optimize` is set, the module itself is optimised afterwards, by
// run_passes (backend_prepare, llvm_emit_object). False with `error` set
// when LLVM doesn't know the target or the module doesn't verify; either way
// the caller calls backend_free.
//
// Also false when a C signature of the module passes or returns an
// aggregate (Ir_Module.uses_c_abi) and the module was lowered for another
// target: lowering laid the aggregate out as that target's C passes it (a
// Vector2 is a double on Linux, an i64 on Windows: c_abi.h), so built for
// this one, it would pass it where this C doesn't look. A module with none
// is the same for both, and builds for either.
static bool backend_build(Backend *b, Ir_Module *m, Target t, bool optimize, Arena *a, String *error) {
    if (m->uses_c_abi && m->target != t) {
        *error = string_printf(a, "the module was lowered for '%s', not '%s'", target_triple(m->target),
                               target_triple(t));
        return false;
    }
    initialise_llvm();
    const char *triple = target_triple(t);
    b->target = t;
    b->optimize = optimize;
    b->arena = a;
    b->context_type = m->context_type;  // here, since part_debug_type sees only b
    b->allocator_type = m->allocator_type;
    b->context = LLVMContextCreate();
    b->module = LLVMModuleCreateWithNameInContext("rig", b->context);
    LLVMSetTarget(b->module, triple);

    LLVMTargetRef target = nullptr;
    char *message = nullptr;
    if (LLVMGetTargetFromTriple(triple, &target, &message)) {
        *error = take_message(a, message);
        return false;
    }
    // Position-independent code on Linux, so the object links into a PIE as
    // well as a fixed-address executable, and on macOS, whose programs are
    // all position-independent; Windows' default is right for it.
    LLVMRelocMode reloc = t == TARGET_WINDOWS_X64 ? LLVMRelocDefault : LLVMRelocPIC;
    LLVMCodeGenOptLevel level = optimize ? LLVMCodeGenLevelDefault : LLVMCodeGenLevelNone;
    b->machine = LLVMCreateTargetMachine(target, triple, target_cpu(t), "", level, reloc, LLVMCodeModelDefault);
    LLVMTargetDataRef layout = LLVMCreateTargetDataLayout(b->machine);
    LLVMSetModuleDataLayout(b->module, layout);
    LLVMDisposeTargetData(layout);
    if (m->sources.count > 0) begin_debug_info(b, m, a);

    // The runtime first, so its C names are taken before the program's.
    if (module_has(m, IR_PANIC)) build_runtime(b);
    // C's memory functions where LLVM may call them: for a copy or a zero,
    // or anywhere once the optimiser runs.
    if (optimize || module_has(m, IR_COPY) || module_has(m, IR_ZERO)) declare_memory_functions(b);
    declare_stack_probe(b);
    LLVMValueRef *functions = arena_new_array<LLVMValueRef>(a, m->procs.count ? m->procs.count : 1);
    b->names = arena_new_array<String>(a, m->procs.count ? m->procs.count : 1);
    declare_foreign_functions(b, m, a, functions);

    // The globals in two passes: every one made first, with its type, then,
    // once the functions are made too, each given its first value. A
    // variable of bytes, or a constant's bytes, may hold the address of any
    // global (a relocation), a later one too, or of a procedure, and that
    // address is the LLVM global or function itself, which must exist by
    // then.
    LLVMContextRef c = b->context;
    LLVMValueRef *globals = arena_new_array<LLVMValueRef>(a, m->globals.count ? m->globals.count : 1);
    b->global_names = arena_new_array<String>(a, m->globals.count ? m->globals.count : 1);
    for (s64 i = 0; i < m->globals.count; i++) {
        Ir_Global *g = &m->globals[i];
        LLVMValueRef global = nullptr;
        if (g->type == IR_VOID && !g->has_layout) {
            // A string literal's constant bytes, read-only.
            global = LLVMAddGlobal(b->module, bytes_type(c, g->bytes.count), string_cstr(a, g->name));
            LLVMSetGlobalConstant(global, 1);
            LLVMSetLinkage(global, LLVMPrivateLinkage);
            LLVMSetUnnamedAddress(global, LLVMGlobalUnnamedAddr);
            LLVMSetAlignment(global, 1);
        } else if (g->type == IR_VOID && g->is_read_only) {
            // A data constant's bytes, laid out as a variable of bytes is,
            // but a constant: the object file puts it with the read-only
            // data, and LLVM may read its bytes where the program does.
            // Private, as a literal's bytes are (on macOS until a debugger's
            // variable is attached: attach_constant), but not unnamed_addr, so
            // LLVM never merges it with an equal constant: each constant
            // has an address of its own.
            RIG_ASSERT(g->align > 0 && (g->align & (g->align - 1)) == 0);
            global = LLVMAddGlobal(b->module, byte_global(c, a, m, g, nullptr, nullptr, nullptr),
                                   string_cstr(a, g->name));
            LLVMSetGlobalConstant(global, 1);
            LLVMSetLinkage(global, LLVMPrivateLinkage);
            LLVMSetAlignment(global, g->align);
        } else if (g->type == IR_VOID) {
            // A variable of bytes, writable and internal like the program's
            // procedures, aligned as the IR says.
            RIG_ASSERT(g->align > 0 && (g->align & (g->align - 1)) == 0);
            global = LLVMAddGlobal(b->module, byte_global(c, a, m, g, nullptr, nullptr, nullptr),
                                   string_cstr(a, g->name));
            LLVMSetLinkage(global, LLVMInternalLinkage);
            LLVMSetAlignment(global, g->align);
        } else {
            // A variable of a scalar type, internal too (a bool's a byte).
            global = LLVMAddGlobal(b->module, memory_type(c, g->type), string_cstr(a, g->name));
            LLVMSetLinkage(global, LLVMInternalLinkage);
        }
        size_t length = 0;
        const char *name = LLVMGetValueName2(global, &length);
        b->global_names[i] = string_copy(a, String{(const u8 *)name, (s64)length});
        globals[i] = global;
    }
    // Each Rig global a debugger can show: a DIGlobalVariable of its type,
    // named as in the source (Ir_Global.source_name; its symbol may be a
    // module's, json.count, or a repeated one's, count$2, and LLVM may have
    // renamed it, as it does a procedure's), a module's in its namespace
    // (Ir_Global.debug_scope, spec 10.7), local to the unit as the symbol is,
    // at its line of the file that declares it, in a global variable
    // expression whose expression is empty (the variable is the global's
    // memory itself), attached to the LLVM global (!dbg). What the compiler
    // makes (str.N, string.N, array.N, const.N, and type_info.N with its
    // .members, .parameters, .results, .names and .values arrays and its
    // .parameter.K values) has no Rig type, and none of its own: a constant's
    // const.N gets that constant's variable instead, from the constants
    // (describe_constants, and declare_variables for a body's), one per
    // declaration of it lowered: each copy of deferred code declares it again
    // (declare_variables). One holding a view's elements, or an expression
    // #run's value, has none.
    for (s64 i = 0; b->debug && i < m->globals.count; i++) {
        Ir_Global *g = &m->globals[i];
        if (!g->rig_type) continue;
        LLVMMetadataRef expression = LLVMDIBuilderCreateExpression(b->debug, nullptr, 0);
        String name = g->source_name.count ? g->source_name : g->name;  // a module built by hand may have none
        LLVMMetadataRef variable = LLVMDIBuilderCreateGlobalVariableExpression(
            b->debug, declaration_scope(b, g->debug_scope, b->unit), (const char *)name.data, (size_t)name.count,
            "", 0, debug_file(b, g->pos), (unsigned)g->pos.line, debug_type(b, g->rig_type), 1, expression,
            nullptr, 0);
        LLVMGlobalAddDebugInfo(globals[i], variable);
    }
    if (b->debug) describe_constants(b, m, globals);

    // Every function of the program first, so a body can call one defined
    // after it. (The foreign ones are declared already.) A #compiler
    // procedure is none: the compiler does it while compiling, and lowering
    // refused every call the program would make, so nothing names it.
    for (s64 i = 0; i < m->procs.count; i++) {
        Ir_Proc *p = m->procs[i];
        if (p->is_foreign || p->is_compiler) continue;
        functions[i] = LLVMAddFunction(b->module, string_cstr(a, p->name), function_type(c, p, a));
        size_t length = 0;
        const char *name = LLVMGetValueName2(functions[i], &length);
        b->names[i] = string_copy(a, String{(const u8 *)name, (s64)length});
        if (!p->is_export) LLVMSetLinkage(functions[i], LLVMInternalLinkage);
        mark_definition(b, functions[i]);
        mark_extensions(b, p, functions[i], false);
        mark_c_parameters(b, p, functions[i], false);
    }
    for (s64 i = 0; i < m->globals.count; i++) {
        Ir_Global *g = &m->globals[i];
        LLVMValueRef init = nullptr;
        if (g->type == IR_VOID && !g->has_layout) {
            // The bytes already end with their zero, so LLVM mustn't add
            // another.
            init = LLVMConstStringInContext2(c, (const char *)g->bytes.data, (size_t)g->bytes.count, 1);
        } else if (g->type == IR_VOID) {
            byte_global(c, a, m, g, globals, functions, &init);
        } else if (g->type == IR_PTR) {
            RIG_ASSERT(g->initial == 0);
            init = LLVMConstNull(llvm_type(c, IR_PTR));
        } else if (ir_is_float(g->type)) {
            init = float_constant(c, g->type, g->initial);
        } else {
            init = LLVMConstInt(memory_type(c, g->type), g->initial, 0);
        }
        LLVMSetInitializer(globals[i], init);
    }
    for (s64 i = 0; i < m->procs.count; i++) {
        Ir_Proc *p = m->procs[i];
        if (!p->is_foreign && !p->is_compiler) build_body(b, a, m, p, functions[i], functions, globals);
    }

    // The debug information is complete: the builder resolves what it left
    // open (the unit's lists of everything it made) before the verifier,
    // which checks the debug information too, reads it.
    if (b->debug) LLVMDIBuilderFinalize(b->debug);
    if (LLVMVerifyModule(b->module, LLVMReturnStatusAction, &message)) {
        *error = take_message(a, message);
        return false;
    }
    if (message) LLVMDisposeMessage(message);
    return true;
}

// LLVM's default<O2> pipeline, the one clang runs for -O2, on b->module:
// SROA, inlining, constant propagation, loop and vector work, and the rest.
// The passes are given b->machine, so they weigh instructions by what they
// cost on x86-64. The module has verified already (backend_build), and the
// pipeline keeps it valid, debug information included. False with `error`
// set when LLVM refuses the pipeline: only an LLVM that no longer knew
// default<O2> would.
static bool run_passes(Backend *b, Arena *a, String *error) {
    LLVMPassBuilderOptionsRef options = LLVMCreatePassBuilderOptions();
    LLVMErrorRef failure = LLVMRunPasses(b->module, "default<O2>", b->machine, options);
    LLVMDisposePassBuilderOptions(options);
    if (!failure) return true;
    // Taking the message consumes the error; the message is LLVM's to free.
    char *message = LLVMGetErrorMessage(failure);
    *error = string_copy(a, str(message));
    LLVMDisposeErrorMessage(message);
    return false;
}

static void backend_free(Backend *b) {
    table_free(&b->debug_types);
    table_free(&b->namespaces);
    if (b->debug) LLVMDisposeDIBuilder(b->debug);
    if (b->machine) LLVMDisposeTargetMachine(b->machine);
    if (b->module) LLVMDisposeModule(b->module);
    if (b->context) LLVMContextDispose(b->context);
}

// The module llvm_ir_text prints: built and verified, then optimised when
// `optimize` is set. False with `error` set when LLVM doesn't know the
// target, the module doesn't verify, it was lowered for another target
// than t (backend_build) or LLVM refuses the pipeline; either way
// the caller calls backend_free. llvm_emit_object takes the same two steps
// itself, to time each.
static bool backend_prepare(Backend *b, Ir_Module *m, Target t, bool optimize, Arena *a, String *error) {
    return backend_build(b, m, t, optimize, a, error) && (!optimize || run_passes(b, a, error));
}

bool llvm_ir_text(Arena *a, Ir_Module *m, Target t, String *text, String *error, bool optimize) {
    Backend b = {};
    bool ok = backend_prepare(&b, m, t, optimize, a, error);
    if (ok) *text = take_message(a, LLVMPrintModuleToString(b.module));
    backend_free(&b);
    return ok;
}

s64 target_memory_limit(Target t) {
    switch (t) {
    case TARGET_WINDOWS_X64: return 0x77000000;
    case TARGET_LINUX_X64: return (s64)1 << 31;
    case TARGET_MACOS_ARM64: return 0x78000000;
    }
    RIG_ASSERT(!"unknown target");
    return 0;
}

void llvm_say_too_big(Ir_Module *m, Target t, Arena *a, String *error, Diagnostics *d) {
    Ir_Global *largest = nullptr;
    s64 total = 0;
    for (s64 i = 0; i < m->globals.count; i++) {
        Ir_Global *g = &m->globals[i];
        if (g->is_removed) continue;
        total += g->size;
        if (g->pos.line > 0 && (!largest || g->size > largest->size)) largest = g;
    }
    const char *most = t == TARGET_WINDOWS_X64 ? "Windows runs" : t == TARGET_MACOS_ARM64 ? "macOS runs"
                                                                                          : "its code can reach";
    *error = string_printf(a, "the program and its variables take more than %lld bytes, the most %s",
                           (long long)target_memory_limit(t), most);
    if (d && largest && total > target_memory_limit(t) / 2) diag_error(d, largest->pos, STR_FMT, STR_ARG(*error));
}

// The bytes of m's variables and constants that count against
// target_memory_limit, those still in LLVM's module; the others it marks
// (Ir_Global.is_removed). On Windows and macOS all of them count together.
// On Linux only those with a place in the file, as the zeroed variables come
// after everything else, and the linker says when code can't reach one; and
// only those on one side of the code, the side with more of them: the linker
// puts the constants before the code and the variables after it, each with a
// reach of its own. A constant that holds an address is after it too, among
// what the system may fill in as the program starts.
static s64 data_size(Backend *b, Ir_Module *m) {
    LLVMTargetDataRef layout = LLVMGetModuleDataLayout(b->module);
    bool linux_x64 = b->target == TARGET_LINUX_X64;
    s64 before = 0, after = 0;
    for (s64 i = 0; i < m->globals.count; i++) {
        String name = b->global_names[i];
        LLVMValueRef global = LLVMGetNamedGlobalWithLength(b->module, (const char *)name.data, (size_t)name.count);
        m->globals[i].is_removed = !global;
        if (!global) continue;
        bool constant = LLVMIsGlobalConstant(global);
        if (linux_x64 && !constant && LLVMIsNull(LLVMGetInitializer(global))) continue;
        s64 size = (s64)LLVMABISizeOfType(layout, LLVMGlobalGetValueType(global));
        if (constant && !m->globals[i].relocs.count) before += size;
        else after += size;
    }
    if (linux_x64) return before > after ? before : after;
    return before + after;
}

// What LLVM says while it writes the object goes here (take_diagnostic).
struct Emission {
    Backend *b;
    Ir_Module *m;
    String *error;  // set when the object is no good
    Diagnostics *d;
};

// The bytes p's own variables and temporaries take, and in *at the largest's
// position: p's own when it has none, as a parameter C passes by value. A
// scalar's few are left out.
static u64 locals_size(Ir_Proc *p, Position *at) {
    *at = p->pos;
    u64 largest = 0, total = 0;
    for (s64 k = 0; k < p->blocks.count; k++) {
        Ir_Block *block = p->blocks[k];
        for (s64 n = 0; n < block->instrs.count; n++) {
            Ir_Instr *instr = &block->instrs[n];
            if (instr->op != IR_LOCAL || instr->type != IR_VOID) continue;
            total += instr->constant;
            if (instr->constant <= largest) continue;
            largest = instr->constant;
            *at = instr->pos.line ? instr->pos : p->pos;
        }
    }
    return total;
}

// Says that the frame of `function`, as LLVM names it, is larger than
// FRAME_MAX_SIZE (llvm_emit_object). p is its procedure; null, and said
// with no place, for a function the optimiser made under a name of its own.
static void say_frame_too_big(Emission *e, Ir_Proc *p, String function) {
    Position at = {};
    if (p && locals_size(p, &at) < FRAME_MAX_SIZE / 2) at = p->pos;  // most of it is inlined procedures'
    String name = p && p->message_name.count ? p->message_name : function;
    *e->error = string_printf(e->b->arena,
                              "'" STR_FMT "' needs more than %lld bytes of stack for its variables, the most a "
                              "procedure can have",
                              STR_ARG(name), (long long)FRAME_MAX_SIZE);
    if (!e->d || !p) return;
    e->d->context = p->context;
    diag_error(e->d, at, STR_FMT, STR_ARG(*e->error));
    e->d->context = {};
}

// LLVM's handler of its own messages while the object is written. One is
// ours: "FILE:LINE:0: stack frame size (4294967368) exceeds limit
// (2147483520) in function 'main'", a warning LLVM gives for the function
// attribute "warn-stack-size" (limit_frames), once it knows the frame, its
// own spills and an outgoing call's arguments included. The C API gives
// only its text, whose last name is the function's. The procedure is found
// by that name (Backend.names), not by its LLVM function: when the
// optimiser drops an argument, it puts a new function in its place, with
// its name, and the new one may be where another, removed, was. Any other
// error fails the build with LLVM's words, and any other warning is
// printed, as LLVM would without a handler.
static void take_diagnostic(LLVMDiagnosticInfoRef info, void *data) {
    Emission *e = (Emission *)data;
    LLVMDiagnosticSeverity severity = LLVMGetDiagInfoSeverity(info);
    if (severity != LLVMDSError && severity != LLVMDSWarning) return;
    String text = take_message(e->b->arena, LLVMGetDiagInfoDescription(info));
    const char *in = " in function '";
    const char *at = strstr(string_cstr(e->b->arena, text), "stack frame size (");
    const char *name = nullptr;
    while (at && (at = strstr(at, in))) name = at++;  // the last: FILE may hold the words too
    if (name) {
        name += strlen(in);
        String function = {(const u8 *)name, (s64)strlen(name) - 1};  // its closing quote left out
        Ir_Proc *p = nullptr;
        for (s64 i = 0; i < e->m->procs.count; i++) {
            if (string_eq(e->b->names[i], function)) p = e->m->procs[i];
        }
        say_frame_too_big(e, p, function);
    } else if (severity == LLVMDSError) {
        *e->error = text;
    } else {
        fprintf(stderr, "warning: " STR_FMT "\n", STR_ARG(text));
    }
}

// Has LLVM say which definitions' frames are larger than FRAME_MAX_SIZE
// (take_diagnostic). Given just before the object is written, so that the
// optimiser and llvm_ir_text never see it.
static void limit_frames(Backend *b) {
    const char *limit = string_cstr(b->arena, string_printf(b->arena, "%lld", (long long)FRAME_MAX_SIZE));
    for (LLVMValueRef f = LLVMGetFirstFunction(b->module); f; f = LLVMGetNextFunction(f)) {
        if (!LLVMIsDeclaration(f)) add_string_attribute(b->context, f, "warn-stack-size", limit);
    }
}

// backend_prepare's two steps, then the object file, the clock read around
// each (Llvm_Times); a step not reached takes no time.
bool llvm_emit_object(Ir_Module *m, Target t, String path, bool optimize, Arena *a, String *error,
                      Llvm_Times *times, Diagnostics *d) {
    Llvm_Times taken = {};
    Backend b = {};
    s64 start = os_nanoseconds();
    bool ok = backend_build(&b, m, t, optimize, a, error);
    taken.module = os_nanoseconds() - start;
    String said = {};
    Emission emission = {&b, m, &said, d};
    if (!ok && strstr(string_cstr(a, *error), "huge 'byval' arguments are unsupported")) {
        // On Linux, a struct of 4 GiB or more passed as C does, which no
        // LLVM module may hold: the callers' frames are too large for it.
        for (s64 i = 0; i < m->procs.count; i++) {
            Position at;
            Ir_Proc *p = m->procs[i];
            if (locals_size(p, &at) > (u64)FRAME_MAX_SIZE) say_frame_too_big(&emission, p, p->name);
        }
        if (said.count) *error = said;
    }
    if (ok && optimize) {
        start = os_nanoseconds();
        ok = run_passes(&b, a, error);
        taken.optimising = os_nanoseconds() - start;
    }
    if (ok && data_size(&b, m) > target_memory_limit(t)) {
        llvm_say_too_big(m, t, a, error, d);
        ok = false;
    }
    if (ok) {
        start = os_nanoseconds();
        char *message = nullptr;
        limit_frames(&b);
        LLVMContextSetDiagnosticHandler(b.context, take_diagnostic, &emission);
        // LLVM takes a char *, though it doesn't change the name.
        if (LLVMTargetMachineEmitToFile(b.machine, b.module, (char *)string_cstr(a, path), LLVMObjectFile,
                                        &message)) {
            // LLVM's message is the system's alone ("permission denied");
            // the path says which file.
            String reason = take_message(a, message);
            *error = string_printf(a, "cannot write '" STR_FMT "': " STR_FMT, STR_ARG(path), STR_ARG(reason));
            ok = false;
        } else if (message) {
            LLVMDisposeMessage(message);
        }
        if (said.count) {
            os_remove_tree(path);
            *error = said;
            ok = false;
        }
        taken.object = os_nanoseconds() - start;
    }
    backend_free(&b);
    if (times) *times = taken;
    return ok;
}
