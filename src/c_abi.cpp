// c_abi.cpp: how C passes a struct or a union by value (see c_abi.h).

#include "c_abi.h"

// The SysV classes an eightbyte of a type Rig has can be (the AMD64 psABI,
// 3.2.3; clang's X86_64ABIInfo::Class): NONE for one nothing lies in yet.
enum C_Class : u8 {
    C_CLASS_NONE,
    C_CLASS_INTEGER,
    C_CLASS_SSE,
};

// Two classes of one eightbyte merged, as clang's X86_64ABIInfo::merge
// does: equal ones stay, NONE gives way to the other, and INTEGER wins over
// SSE. So a float sharing an eightbyte with an int (struct { f: float32;
// i: s32; }), or a union of the two, goes in an integer register, where C
// reads it, and never in xmm0.
static C_Class c_class_merge(C_Class a, C_Class b) {
    if (a == b || b == C_CLASS_NONE) return a;
    if (a == C_CLASS_NONE) return b;
    return C_CLASS_INTEGER;
}

// Merges class c into each eightbyte the `size` bytes at `offset` touch, of
// an aggregate of 16 bytes at most (so two eightbytes).
static void c_class_bytes(C_Class classes[2], s64 offset, s64 size, C_Class c) {
    for (s64 e = offset / 8; e <= (offset + size - 1) / 8; e++) {
        RIG_ASSERT(e < 2);
        classes[e] = c_class_merge(classes[e], c);
    }
}

// Classes the eightbytes of type t, at `offset` in an aggregate of 16 bytes
// at most, as clang's X86_64ABIInfo::classify does: a struct by its fields,
// a union by its members (all at 0), a tagged union by its tag (an integer
// at 0, Type.tag_type: its fields are only its members) and its members,
// an array by its elements, each at its own offset. A float is SSE; every
// other scalar (an integer, bool, an enum, a pointer, a procedure value)
// is INTEGER, and so is a string or a view, a count and a pointer, as C's
// struct of its layout is (spec 7.6); a resizable array, 40 bytes, is
// never here, as what holds one is always MEMORY. Something of size 0
// (a void member, an empty struct, an array of either) adds nothing, so an
// array of a million empty structs isn't walked.
static void c_classify(Type *t, s64 offset, C_Class classes[2]) {
    if (!t || t->size == 0) return;  // a field's type null: its own mistake, reported
    switch (t->kind) {
    case TYPE_FLOAT: c_class_bytes(classes, offset, t->size, C_CLASS_SSE); return;
    case TYPE_STRUCT:
        if (t->is_tagged) c_classify(t->tag_type, offset, classes);
        for (s64 i = 0; i < t->fields.count; i++) c_classify(t->fields[i].type, offset + t->fields[i].offset, classes);
        return;
    case TYPE_ARRAY:
        for (s64 i = 0; i < t->count; i++) c_classify(t->element, offset + i * t->element->size, classes);
        return;
    default: c_class_bytes(classes, offset, t->size, C_CLASS_INTEGER); return;
    }
}

s32 c_sysv_pieces(Type *t, Ir_Type pieces[2]) {
    RIG_ASSERT(type_is_aggregate(t));
    if (t->size == 0 || t->size > 16) return 0;
    C_Class classes[2] = {C_CLASS_NONE, C_CLASS_NONE};
    c_classify(t, 0, classes);
    s32 count = (s32)((t->size + 7) / 8);
    // An eightbyte nothing lies in would be padding alone, which Rig's
    // layouts never make (no type is aligned to more than 8, so a size
    // rounded up to its alignment ends inside the eightbyte of its last
    // field). Were one NONE, it would go as an integer piece of undefined
    // bytes, which C ignores.
    for (s32 i = 0; i < count; i++) pieces[i] = classes[i] == C_CLASS_SSE ? IR_F64 : IR_I64;
    return count;
}

s64 c_piece_bytes(Target t, Type *aggregate) {
    return t == TARGET_LINUX_X64 ? (aggregate->size + 7) / 8 * 8 : aggregate->size;
}

// The integer register of a Windows aggregate of `size` bytes, 1, 2, 4 or
// 8: i8, i16, i32 or i64; IR_VOID for any other size, passed by reference.
static Ir_Type c_windows_piece(s64 size) {
    switch (size) {
    case 1: return IR_I8;
    case 2: return IR_I16;
    case 4: return IR_I32;
    case 8: return IR_I64;
    default: return IR_VOID;
    }
}

// The part of a parameter or result of type t on Windows (Microsoft's x64
// rule, clang's WinX86_64ABIInfo::classify): an aggregate of 1, 2, 4 or 8
// bytes in an integer register, any other by reference (sret, a result).
// Parameters go by position, so none depends on the ones before it.
static C_Part c_windows_part(Type *t) {
    if (!type_is_aggregate(t)) return {C_PASS_SCALAR, 0, {}};
    Ir_Type piece = c_windows_piece(t->size);
    if (piece == IR_VOID) return {C_PASS_REFERENCE, 0, {}};
    return {C_PASS_PIECES, 1, {piece, IR_VOID}};
}

// The part of a SysV parameter of type t, given the integer and SSE
// registers still free (*ints, *sses), which it takes from, as clang's
// X86_64ABIInfo::computeInfo does: a scalar takes one of its kind while one
// is left, and goes on the stack, taking none, when none is; an aggregate
// takes all its pieces' registers when they all fit, and otherwise goes to
// MEMORY, on the stack whole, taking none, so a later argument may still
// fit in what's left. Size 0 is ignored. A result's part is the same, with
// registers enough (rax and rdx, xmm0 and xmm1 are always free for it).
static C_Part c_sysv_part(Type *t, s32 *ints, s32 *sses) {
    if (!type_is_aggregate(t)) {
        s32 *left = t->kind == TYPE_FLOAT ? sses : ints;
        if (*left > 0) (*left)--;
        return {C_PASS_SCALAR, 0, {}};
    }
    if (t->size == 0) return {C_PASS_IGNORED, 0, {}};
    C_Part part = {C_PASS_PIECES, 0, {}};
    part.piece_count = c_sysv_pieces(t, part.pieces);
    if (part.piece_count == 0) return {C_PASS_MEMORY, 0, {}};
    s32 need_ints = 0, need_sses = 0;
    for (s32 i = 0; i < part.piece_count; i++) {
        if (part.pieces[i] == IR_F64) need_sses++;
        else need_ints++;
    }
    if (need_ints > *ints || need_sses > *sses) return {C_PASS_MEMORY, 0, {}};
    *ints -= need_ints;
    *sses -= need_sses;
    return part;
}

C_Signature c_signature(Target t, Type **params, s64 param_count, Type *result) {
    C_Signature s = {};
    bool windows = t == TARGET_WINDOWS_X64;
    if (result && result->kind != TYPE_VOID) {
        s32 ints = 2, sses = 2;  // rax and rdx, xmm0 and xmm1
        s.result = windows ? c_windows_part(result) : c_sysv_part(result, &ints, &sses);
        s.sret = s.result.pass == C_PASS_MEMORY || s.result.pass == C_PASS_REFERENCE;
        s.has_result = s.result.pass != C_PASS_IGNORED;
    }
    // SysV's six integer and eight SSE argument registers; the sret
    // pointer, a hidden first argument, takes rdi.
    s32 ints = s.sret ? 5 : 6, sses = 8;
    array_reserve(&s.params, param_count);
    for (s64 i = 0; i < param_count; i++) {
        array_add(&s.params, windows ? c_windows_part(params[i]) : c_sysv_part(params[i], &ints, &sses));
    }
    return s;
}

void c_signature_free(C_Signature *s) {
    array_free(&s->params);
    *s = {};
}
