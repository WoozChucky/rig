// c_abi.h: how C passes a struct or a union by value (issue #236).
//
// Rig passes its own aggregates by address and returns them through a
// hidden pointer (spec 10.4), but C has rules of its own on each platform,
// and a foreign procedure, a #c_call procedure and a call through a #c_call
// procedure type must follow them, as the C compiler on the other side
// does. This is the classifier lowering asks, for a C signature and a
// target, how each parameter and the result cross. These are clang's rules
// for the types Rig has, checked against the pinned clang's lowering of the
// same C types (docs/superpowers/plans/2026-11-29-c-structs-by-value.md,
// Facts 1 and 2; tests/unit/test_c_abi.cpp):
//
// - System V AMD64 (Linux; clang's X86_64ABIInfo::classify). An aggregate
//   over 16 bytes is MEMORY: passed on the stack (byval), returned through
//   a hidden pointer (sret). One of 16 bytes or fewer is split into
//   eightbytes, each classed by what lies in it: INTEGER when it holds any
//   integer, bool, enum, pointer, procedure value or a string's or view's
//   count and pointer; SSE when it holds floats alone. (A resizable array
//   is 40 bytes, so what holds one is MEMORY.)
//   Each eightbyte is a piece, passed in the next integer register (rdi,
//   rsi, rdx, rcx, r8, r9) or SSE register (xmm0 to xmm7), and returned in
//   rax and rdx, or xmm0 and xmm1. An aggregate whose pieces don't all fit
//   in the registers still free goes on the stack whole, and later
//   arguments still take registers.
// - Windows x64 (Microsoft's rule): an aggregate of 1, 2, 4 or 8 bytes is
//   one integer of its size, whatever its fields (a struct of two floats
//   is an i64, in rcx or rax, never in xmm0). Any other size is passed as
//   a pointer to a copy the caller makes, and returned through a hidden
//   pointer. Registers go by position, so none runs out.
// - AAPCS64 as Apple has it (macOS on Apple Silicon; clang's
//   AArch64ABIInfo, DarwinPCS). A homogeneous floating-point aggregate
//   (HFA: 1 to 4 float32s, or 1 to 4 float64s, at any depth, nothing else,
//   no padding; a union counts when each member is one of the same type)
//   is one piece per float, 4 or 8 bytes apart, in v0 to v7, and returned
//   in v0 to v3. Any other aggregate of 16 bytes or fewer is one or two
//   i64 pieces, in x0 to x7, returned in x0 and x1. A larger one is passed
//   as a pointer to a copy the caller makes, and returned through a hidden
//   pointer, in x8. A parameter's pieces are one block, in registers whole
//   or, when not enough are left, on the stack whole, and then no later
//   argument takes a register of that kind: LLVM does that for an array
//   type, so the pieces cross as one [N x T] (Ir_Param.block).
//
// No aggregate of size 0 is ever here, nor one holding a struct or union
// of size 0 at any depth (Type.empty_inside): the checker refuses both as
// C parts (checker.cpp's check_c_part, spec 7.6), since C has no empty
// struct (an extension of size 0, passed as nothing, on Linux, and 4
// bytes, an i32, in clang's C for Windows, the plan's Fact 9), so what
// holds one is laid out differently there. Nor is one whose size a mistake
// hides (Type.size_unknown), which may be 0 here and isn't refused: no #run
// that holds one runs (check_run.cpp's walk_struct), and a program with an
// error isn't lowered.
//
// A piece's IR type is i64 or f64 on SysV, one per eightbyte, where clang
// writes i24, i40 or <2 x float>: the IR has no such types, and the
// registers and stack slots are the same (an eightbyte's bytes past the
// value are undefined in both). On Windows it is exactly clang's iN. On
// AAPCS64 an HFA's are clang's own; another aggregate's are its i64s,
// where clang writes one i64, or [2 x i64].
//
// Rig has no long double, __int128, __m128, nor over-aligned or packed
// structs, so the classes they need (X87, SSEUP, and MEMORY for an
// unaligned field) aren't here.

#pragma once

#include "ir.h"

// How one parameter or the result crosses.
enum C_Pass : u8 {
    C_PASS_SCALAR,     // not an aggregate: as Rig passes it, ir_type_of / ir_ext_of
    C_PASS_PIECES,     // in registers: piece_count IR scalars, piece_stride bytes apart from 0
    C_PASS_MEMORY,     // SysV: a parameter as ptr byval(size); a result through sret
    C_PASS_REFERENCE,  // Windows, AAPCS64: a parameter as a ptr to the caller's copy; a result through sret
};

struct C_Part {
    C_Pass pass;
    s32 piece_count;   // C_PASS_PIECES: 1 or 2; on AAPCS64 up to 4, an HFA's floats
    Ir_Type pieces[4];
    s32 piece_stride = 0;  // C_PASS_PIECES: bytes from one piece to the next: 8, or 4 for float32s
    bool block = false;    // C_PASS_PIECES on AAPCS64: the pieces are one argument (Ir_Param.block)
};

struct C_Signature {
    Array<C_Part> params;  // one per Rig parameter, in order
    C_Part result;         // C_PASS_SCALAR with no type when there's none
    bool has_result;       // a result crosses: in a register, or through sret; false with none or void
    bool sret;             // result is MEMORY or REFERENCE: a hidden first ptr parameter
};

// How C passes `params` and `result` (null: none) on target t. Every
// aggregate given is laid out, and of size above 0 (asserted). A top-level
// array, view, resizable array or string, which the checker refuses there
// (spec 7.6), is classified as the struct of its layout. The parts are
// heap memory: c_signature_free frees them.
C_Signature c_signature(Target t, Type **params, s64 param_count, Type *result);
void c_signature_free(C_Signature *s);

// SysV alone: the eightbytes' pieces of aggregate t, of size above 0 and
// holding no empty struct (asserted), 1 or 2; 0 for MEMORY (over 16
// bytes).
s32 c_sysv_pieces(Type *t, Ir_Type pieces[2]);

// The bytes a PIECES aggregate's temporary has: its size rounded up to 8 on
// SysV and AAPCS64, so each piece loads and stores a whole eightbyte (or
// float) inside it; its size on Windows, whose one piece is the whole value.
s64 c_piece_bytes(Target t, Type *aggregate);
