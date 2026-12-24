// thunk.h: calling C from the interpreter (issue #114), and the addresses
// that stand for Rig procedures there, for C that calls one (issue #212).
//
// The interpreter holds a C call's arguments as values (interp.h's
// canonical u64s) and the C function as an address it found at run time,
// so it can't write the call in C++: C++ calls only functions whose
// parameter types it knows when it is compiled. A thunk is the few
// instructions that make such a call by hand: it loads the arguments into
// the registers and stack slots the host's calling convention says, calls,
// and keeps the result registers. There is one per convention, written in
// assembly in thunk.cpp:
//
// - Windows x64: the first four arguments by position in rcx, rdx, r8, r9,
//   or xmm0 to xmm3 for a float; the rest on the stack, above 32 bytes the
//   caller leaves for the callee to save those registers in.
// - System V AMD64 (Linux): integers and pointers in rdi, rsi, rdx, rcx,
//   r8, r9, and floats in xmm0 to xmm7, each counted apart; the rest on the
//   stack, in order; al the number of xmm registers a variadic callee
//   should save.
// - AAPCS64 as Apple has it (macOS on arm64): integers and pointers in x0
//   to x7, and floats in v0 to v7, each counted apart; the rest on the
//   stack, in order, each at its own size's alignment and taking only its
//   size (an s8 1 byte, an s32 4). Every variadic argument goes on the
//   stack, in 8 bytes, whatever registers are free. A struct's pieces C
//   takes as one (a block) go in consecutive registers of their kind, or
//   on the stack whole once too few are left. The address C writes an
//   aggregate result to goes in x8.
//
// thunk_place lays the arguments out in a Thunk_Call, rig_thunk_call makes
// the call, and thunk_results reads the results back as canonical values.
// The arguments are integers, pointers and floats, as Rig's IR passes them,
// and a struct C passes by value is what lowering made of it (c_abi.h): one
// or two of those scalars, its pieces, or a pointer to a copy. The one
// thing the thunk does with memory is SysV's MEMORY class: a ptr byval
// argument's bytes are copied onto the stack, as C's caller copies the
// struct there. The results are what comes back in rax and rdx, xmm0 and
// xmm1: a scalar, or a struct's two pieces on SysV (a struct C returns in
// memory comes back through the pointer lowering passes first, sret). On
// macOS they're x0 and x1, and v0 to v3, for an HFA's four floats.

#pragma once

#include "ir.h"

// THUNK_ARM64: the host's convention is Apple's arm64 one. THUNK_HAS_ONE:
// there's a thunk for the host at all, x86-64's or that one.
#if defined(__aarch64__) && defined(__APPLE__)
#define THUNK_ARM64 1
#else
#define THUNK_ARM64 0
#endif
#if defined(__x86_64__) || THUNK_ARM64
#define THUNK_HAS_ONE 1
#else
#define THUNK_HAS_ONE 0
#endif

// A call as the thunk makes it. The assembly reads and writes these fields
// at fixed offsets (thunk.cpp checks each with a static_assert).
#if THUNK_ARM64
struct Thunk_Call {
    void *target;     // 0    the C function
    u64 ints[8];      // 8    x0..x7
    u64 floats[8];    // 72   v0..v7's low 64 bits (an f32 in the low 32)
    u64 *stack;       // 136  the stack arguments' bytes, 8 to a word, the first at the lowest address
    u64 stack_count;  // 144  words
    u64 x8;           // 152  the address an aggregate result is written to (sret)
    u64 x0;           // 160  out: x0 after the call
    u64 x1;           // 168  out: x1 after the call
    u64 v[4];         // 176  out: v0..v3's low 64 bits after the call
};
#else
struct Thunk_Call {
    void *target;      // 0    the C function
    u64 ints[6];       // 8    Windows: rcx rdx r8 r9; SysV: rdi rsi rdx rcx r8 r9
    u64 floats[8];     // 56   xmm0..: Windows 4, SysV 8; each register's low 64 bits (an f32 in the low 32)
    u64 *stack;        // 120  the stack arguments, the first at the lowest address
    u64 stack_count;   // 128
    u64 vector_count;  // 136  SysV: al, how many xmm registers hold arguments
    u64 rax;           // 144  out: rax after the call
    u64 xmm0;          // 152  out: xmm0's low 64 bits after the call
    u64 rdx;           // 160  out: rdx after the call
    u64 xmm1;          // 168  out: xmm1's low 64 bits after the call
};
#endif

// Calls call->target with the registers and stack arguments *call holds,
// and writes rax, rdx, xmm0 and xmm1 back into it. Whatever the function
// returns is in those: a scalar in rax or xmm0, and on SysV a struct's two
// pieces each in the next of its kind, rax then rdx, xmm0 then xmm1 (an
// integer and a float piece are rax and xmm0). extern "C": the assembly
// defines the symbol by its plain name, which a C++ declaration would
// mangle.
extern "C" void rig_thunk_call(Thunk_Call *call);

// The addresses that stand for Rig procedures at compile time (interp.h):
// THUNK_ENTRIES places THUNK_ENTRY_SIZE bytes apart in the compiler's own
// code, each a jump to rig_c_called_rig, so C that calls one, whatever way
// it got it, arrives there as at any function of C's, on whichever thread.
constexpr u64 THUNK_ENTRY_SIZE = 16;
constexpr u64 THUNK_ENTRIES = 65536;  // thunk.cpp's .rept
extern "C" const u8 rig_thunk_entries[];

// Where C that calls a Rig procedure arrives (interp.cpp). It never returns.
extern "C" [[noreturn]] void rig_c_called_rig();

// One argument of a C call, as the interpreter gathers it from the
// callee's C signature (interp_c_argument).
struct Thunk_Argument {
    u64 value;      // its canonical bits; a byval's: the address of its bytes
    Ir_Type type;
    Ir_Ext ext;     // IR_EXT_SIGN: an i8 or i16 widened before it's placed (SysV)
    s32 block;      // Ir_Param.block: on the first of an aggregate's pieces C takes as one, their count; 0 otherwise
    s64 byval;      // Ir_Param.byval: SysV's MEMORY bytes; 0 otherwise
    bool variadic;  // past a variadic callee's fixed parameters
    bool sret;      // the hidden pointer C returns an aggregate through, always argument 0
};

// The most results C returns in registers: x86-64's two, AAPCS64's four
// (an HFA's floats).
constexpr s64 THUNK_MAX_RESULTS = 4;

// Lays out C call arguments for the host's convention: args[i] is argument
// i. SysV sign-extends an IR_EXT_SIGN i8 or i16 to the whole register or
// stack slot; Windows passes every value as it is. A byval argument
// (Ir_Param.byval) points at that many bytes: on SysV they are copied onto
// the stack, in the place the argument takes in order among the others, as
// ceil(byval / 8) slots, the last one's bytes past the struct 0, and it
// takes no register. Windows never has one, passing such a struct as a ptr
// to a copy instead. x86-64 places a block's pieces, a variadic argument
// and the sret pointer as any other. `stack` is scratch storage for the
// stack arguments.
//
// Every argument field of *call is written (target isn't); `stack` is
// emptied first, and call->stack points into it, so it must outlive the
// call and not grow before it. A byval argument's bytes are read here, so
// they may change once thunk_place returns.
void thunk_place(Thunk_Call *call, const Thunk_Argument *args, s64 count, Array<u64> *stack);

// Each of the `count` results, typed results[i].type, as canonical bits
// into out[i]: integers and pointers from rax then rdx, floats from xmm0
// then xmm1, each from the next of its kind, in order (an i64 and an f64,
// a struct's two pieces, are rax and xmm0; two f64s xmm0 and xmm1). The
// bits above a narrow integer, which neither convention defines, are
// masked off, and an i1 is the register & 1. count is at most 2, which is
// all C returns in registers; with 0, nothing is written.
void thunk_results(Thunk_Call *call, const Ir_Param *results, s64 count, u64 *out);
