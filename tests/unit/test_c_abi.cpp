// test_c_abi.cpp: how C passes a signature's parameters and result on each
// target (issue #236, c_abi.h). Every expected part is the pinned clang's
// lowering of the same C types (clang -x c -S -emit-llvm), for
// x86_64-unknown-linux-gnu and x86_64-pc-windows-msvc, but where Rig's IR
// types a SysV piece i64 or f64 for each eightbyte (c_abi.h says why), and
// where an empty struct's size differs: Rig's is 0 bytes and MSVC's C's 4.
// An empty struct is never classified, alone or inside another, as the
// checker refuses both as C parts (spec 7.6). The plan is
// docs/superpowers/plans/2026-11-29-c-structs-by-value.md, whose Facts 1
// and 2 list clang's lowerings, and Fact 9 the empty struct's sizes.

#include "test.h"

// The types the tests classify, each declared in Rig as its C type is in
// clang's probes: raylib's Color, Vector2, Rectangle and Matrix, sizes that
// aren't a multiple of 8, integers and floats sharing an eightbyte,
// unions, tagged unions, fields Rig has and C hasn't (a string, a view,
// an enum), and a zero-length array, which takes no room in C either.
static const char *const C_ABI_TYPES =
    "Kind :: enum u8 { A; B; }\n"
    "Color :: struct { r: u8; g: u8; b: u8; a: u8; }\n"
    "Vector2 :: struct { x: float32; y: float32; }\n"
    "Vector3 :: struct { x: float32; y: float32; z: float32; }\n"
    "Rectangle :: struct { x: float32; y: float32; width: float32; height: float32; }\n"
    "Matrix :: struct {\n"
    "    m0: float32; m1: float32; m2: float32; m3: float32;\n"
    "    m4: float32; m5: float32; m6: float32; m7: float32;\n"
    "    m8: float32; m9: float32; m10: float32; m11: float32;\n"
    "    m12: float32; m13: float32; m14: float32; m15: float32;\n"
    "}\n"
    "S1 :: struct { b: [1]u8; }\n"
    "S2 :: struct { b: [2]u8; }\n"
    "S3 :: struct { b: [3]u8; }\n"
    "S5 :: struct { b: [5]u8; }\n"
    "S6 :: struct { s: [3]s16; }\n"
    "S7 :: struct { b: [7]u8; }\n"
    "S8 :: struct { a: s64; }\n"
    "S12 :: struct { a: s64; b: s32; }\n"
    "S16 :: struct { a: s64; b: s64; }\n"
    "S24 :: struct { a: s64; b: s64; c: s32; }\n"
    "S32 :: struct { a: s64; b: s64; c: s64; d: s64; }\n"
    "D1 :: struct { d: float64; }\n"
    "D2 :: struct { a: float64; b: float64; }\n"
    "ID :: struct { i: s64; d: float64; }\n"
    "DI :: struct { d: float64; i: s64; }\n"
    "FI :: struct { f: float32; i: s32; }\n"
    "IFD :: struct { i: s32; f: float32; d: float64; }\n"
    "Pad :: struct { c: u8; d: float64; }\n"
    "UIF :: union { i: s32; f: float32; }\n"
    "UDI :: union { d: float64; i: s64; }\n"
    "UFD :: union { f: [2]float32; d: float64; }\n"
    "SU :: struct { union { f: float32; i: s32; }; g: float32; }\n"
    "NV :: struct { a: Vector2; b: Vector2; }\n"
    "Tagged :: union #tagged { f: float32; i: s32; }\n"
    "Tagged16 :: union #tagged { d: float64; i: s64; }\n"
    "TF :: union #tagged { a: float32; b: float32; }\n"
    "TD :: union #tagged { a: float64; b: float64; }\n"
    "P1 :: struct { p: *void; }\n"
    "PN :: struct { p: *void; n: s64; }\n"
    "F3I :: struct { f: [3]float32; i: s32; }\n"
    "F4 :: struct { f: [4]float32; }\n"
    "BF :: struct { b: bool; f: float32; }\n"
    "ZA :: struct { i: s32; z: [0]s64; }\n"
    "FZ :: struct { a: float32; b: float32; z: [0]float32; }\n"
    "Names :: struct { s: string; }\n"
    "Flagged :: struct { k: Kind; f: float32; }\n"
    "Shape :: union #tagged { on: void; off: void; }\n"
    "IA :: struct { i: s64; f: [2]float32; }\n"
    "DT :: struct { d: float64; t: Shape; }\n"
    "FP :: struct { f: float32; cb: () #c_call; }\n"
    "VW :: struct { v: []float32; }\n"
    "II :: struct { a: s32; b: s32; }\n"
    "L3 :: struct { a: s64; b: s64; c: s64; }\n"
    "D4 :: struct { a: float64; b: float64; c: float64; d: float64; }\n"
    "FD :: struct { f: float32; d: float64; }\n"
    "F5 :: struct { a: float32; b: float32; c: float32; d: float32; e: float32; }\n"
    "A2D :: struct { d: [2]float64; }\n"
    "UFF :: union { a: float32; b: float32; }\n"
    "HF :: struct { h: s16; f: float32; }\n"
    "main :: () { }\n";

// C_ABI_TYPES, checked with Preload, its tree in *tree.
static void check_c_abi_types(Arena *a, Ast_File **tree) {
    CHECK_STR(check_with_preload(a, C_ABI_TYPES, tree), "");
}

// The type called `name` in f: one of C_ABI_TYPES' structs, unions or its
// enum, or a built-in type by its name (s64, float32, bool, ...); *void
// for "*void".
static Type *c_abi_type(Ast_File *f, const char *name) {
    if (strcmp(name, "*void") == 0) return type_pointer_to(type_from_name(str("void")));
    if (Type *built_in = type_from_name(str(name))) return built_in;
    Ast *decl = top_level_named(f, name);
    if (decl->kind == AST_ENUM) return ((Ast_Enum *)decl)->declared;
    RIG_ASSERT(decl->kind == AST_STRUCT);
    return ((Ast_Struct *)decl)->declared;
}

// A part as the tests write it: "scalar", "pieces i64 f64", "memory" or
// "reference".
static String c_part_text(Arena *a, C_Part part) {
    switch (part.pass) {
    case C_PASS_SCALAR: return str("scalar");
    case C_PASS_MEMORY: return str("memory");
    case C_PASS_REFERENCE: return str("reference");
    case C_PASS_PIECES: break;
    }
    String text = str("pieces");
    for (s32 i = 0; i < part.piece_count; i++) {
        text = string_printf(a, STR_FMT " %s", STR_ARG(text), ir_type_name(part.pieces[i]));
    }
    // 8 between pieces, as on Linux, goes unsaid; so does a part that isn't
    // one block.
    if (part.piece_stride != 8) text = string_printf(a, STR_FMT " stride %d", STR_ARG(text), part.piece_stride);
    if (part.block) text = string_printf(a, STR_FMT " block", STR_ARG(text));
    return text;
}

// A signature as the tests write it: each parameter's part after its type's
// name, then "-> " and the result's part, "sret" when it's passed through
// one, or "-> none" when no result crosses: "S16 memory, S8 pieces i64 ->
// none". `names` are the parameters' types' names, then the result's (or
// null), as c_abi_type finds them.
static String c_signature_text(Arena *a, Ast_File *f, Target t, const char *const *names, s64 param_count,
                               const char *result) {
    Type **params = arena_new_array<Type *>(a, param_count > 0 ? param_count : 1);
    for (s64 i = 0; i < param_count; i++) params[i] = c_abi_type(f, names[i]);
    C_Signature s = c_signature(t, params, param_count, result ? c_abi_type(f, result) : nullptr);
    String text = {};
    for (s64 i = 0; i < s.params.count; i++) {
        text = string_printf(a, STR_FMT "%s%s " STR_FMT, STR_ARG(text), i ? ", " : "", names[i],
                             STR_ARG(c_part_text(a, s.params[i])));
    }
    String to = !s.has_result ? str("none") : s.sret ? str("sret") : c_part_text(a, s.result);
    text = string_printf(a, STR_FMT " -> " STR_FMT, STR_ARG(text), STR_ARG(to));
    c_signature_free(&s);
    return text;
}

// One type, its part as a parameter and as a result.
struct C_Abi_Row {
    const char *type;
    const char *part;
};

// Each row's type classified alone, as a parameter and as a result: the
// same part both ways, but a result in memory (or by reference) goes
// through sret. A row that fails names
// its type in what was got and what was expected.
static void check_c_abi_rows(Arena *a, Ast_File *f, Target t, const C_Abi_Row *rows, s64 count) {
    for (s64 i = 0; i < count; i++) {
        const char *part = rows[i].part;
        bool sret = strcmp(part, "memory") == 0 || strcmp(part, "reference") == 0;
        const char *result = sret ? "sret" : part;
        String expected = string_printf(a, "%s %s -> none", rows[i].type, part);
        CHECK_STR(c_signature_text(a, f, t, &rows[i].type, 1, nullptr), string_cstr(a, expected));
        expected = string_printf(a, " -> %s", result);
        String got = c_signature_text(a, f, t, nullptr, 0, rows[i].type);
        CHECK_STR(string_printf(a, "%s" STR_FMT, rows[i].type, STR_ARG(got)),
                  string_cstr(a, string_printf(a, "%s" STR_FMT, rows[i].type, STR_ARG(expected))));
    }
}

TEST(c_abi_classifies_like_clang_on_linux) {
    // The plan's Fact 1: SysV's eightbyte classes, each eightbyte one
    // piece, i64 when anything in it is an integer (or a pointer, a bool, an
    // enum, a string's count or data), f64 when it holds floats alone.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    static const C_Abi_Row rows[] = {
        {"Color", "pieces i64"},
        {"Vector2", "pieces f64"},
        {"Vector3", "pieces f64 f64"},
        {"Rectangle", "pieces f64 f64"},
        {"Matrix", "memory"},
        {"S1", "pieces i64"},
        {"S2", "pieces i64"},
        {"S3", "pieces i64"},
        {"S5", "pieces i64"},
        {"S6", "pieces i64"},
        {"S7", "pieces i64"},
        {"S8", "pieces i64"},
        {"S12", "pieces i64 i64"},
        {"S16", "pieces i64 i64"},
        {"S24", "memory"},
        {"S32", "memory"},
        {"D1", "pieces f64"},
        {"D2", "pieces f64 f64"},
        {"ID", "pieces i64 f64"},
        {"DI", "pieces f64 i64"},
        {"FI", "pieces i64"},
        {"IFD", "pieces i64 f64"},
        {"Pad", "pieces i64 f64"},
        {"UIF", "pieces i64"},
        {"UDI", "pieces i64"},
        {"UFD", "pieces f64"},
        {"SU", "pieces i64"},
        {"NV", "pieces f64 f64"},
        {"Tagged", "pieces i64"},
        {"Tagged16", "pieces i64 i64"},
        // A tagged union's tag (a u8 at 0, not one of its fields) makes its
        // eightbyte INTEGER, floats beside it or not: clang's i64 for
        // { unsigned char tag; union { float a; float b; }; }, and its i8,
        // double for the same of two doubles.
        {"TF", "pieces i64"},
        {"TD", "pieces i64 f64"},
        {"P1", "pieces i64"},
        {"PN", "pieces i64 i64"},
        {"F3I", "pieces f64 i64"},
        {"F4", "pieces f64 f64"},
        {"BF", "pieces i64"},
        // A zero-length array takes no room, but aligns the struct as its
        // element: clang's i32 for { int i; long long z[0]; } (8 bytes),
        // the eightbyte Rig's i64.
        {"ZA", "pieces i64"},
        {"Names", "pieces i64 i64"},
        {"Flagged", "pieces i64"},
        {"Shape", "pieces i64"},
        // An array's elements, and a tagged union's tag, at the offset of
        // the field holding them: clang's i64, <2 x float> for
        // { long long i; float f[2]; }, and its double, i8 for
        // { double d; struct { unsigned char tag; } t; }.
        {"IA", "pieces i64 f64"},
        {"DT", "pieces f64 i64"},
        // A procedure value is INTEGER, and so are a view's count and
        // pointer: clang's float, ptr for { float f; void (*cb)(void); },
        // and its i64, ptr for { long long count; float *data; }.
        {"FP", "pieces f64 i64"},
        {"VW", "pieces i64 i64"},
    };
    check_c_abi_rows(&a, f, TARGET_LINUX_X64, rows, sizeof rows / sizeof rows[0]);
    arena_free(&a);
}

TEST(c_abi_classifies_like_clang_on_macos) {
    // On arm64-apple-macosx (AAPCS64 as Apple has it, clang's
    // AArch64ABIInfo): a homogeneous floating-point aggregate, 1 to 4
    // fields of one float type and nothing else, one piece per field, 4
    // apart for float32s; any other aggregate of 16 bytes or fewer in
    // eightbytes, each an i64 whatever it holds; larger by reference, and
    // a result through sret. Every part in pieces is one block, which C
    // puts in registers whole or on the stack whole.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    static const C_Abi_Row rows[] = {
        {"II", "pieces i64 block"},
        {"S3", "pieces i64 block"},
        {"S16", "pieces i64 i64 block"},
        {"L3", "reference"},
        {"S24", "reference"},
        {"Vector3", "pieces f32 f32 f32 stride 4 block"},
        {"Rectangle", "pieces f32 f32 f32 f32 stride 4 block"},
        {"NV", "pieces f32 f32 f32 f32 stride 4 block"},
        {"D4", "pieces f64 f64 f64 f64 block"},
        {"D2", "pieces f64 f64 block"},
        {"FD", "pieces i64 i64 block"},
        {"F5", "reference"},
        {"Matrix", "reference"},
        {"A2D", "pieces f64 f64 block"},
        {"UFF", "pieces f32 stride 4 block"},
        {"UFD", "pieces i64 block"},
        {"HF", "pieces i64 block"},
        {"Color", "pieces i64 block"},
        {"TF", "pieces i64 block"},
        {"Tagged16", "pieces i64 i64 block"},
        {"F3I", "pieces i64 i64 block"},
        {"VW", "pieces i64 i64 block"},
        // A zero-length array makes a struct no HFA, as in clang's
        // isHomogeneousAggregate, though it adds no float: an i64.
        {"FZ", "pieces i64 block"},
    };
    check_c_abi_rows(&a, f, TARGET_MACOS_ARM64, rows, sizeof rows / sizeof rows[0]);
    // A scalar is as Rig passes it, however many came before.
    const char *scalars[] = {"Kind", "Kind", "Kind", "Kind", "Kind", "Kind", "Kind", "Kind", "Kind"};
    CHECK_STR(c_signature_text(&a, f, TARGET_MACOS_ARM64, scalars, 9, "Kind"),
              "Kind scalar, Kind scalar, Kind scalar, Kind scalar, Kind scalar, Kind scalar, Kind scalar, "
              "Kind scalar, Kind scalar -> scalar");
    CHECK_EQ(c_piece_bytes(TARGET_MACOS_ARM64, c_abi_type(f, "S3")), 8);
    CHECK_EQ(c_piece_bytes(TARGET_MACOS_ARM64, c_abi_type(f, "Vector3")), 16);
    CHECK_EQ(c_piece_bytes(TARGET_MACOS_ARM64, c_abi_type(f, "D4")), 32);
    arena_free(&a);
}

TEST(c_abi_classifies_like_clang_on_windows) {
    // The plan's Fact 2: sizes 1, 2, 4 and 8 go whole in an integer
    // register, whatever their fields (Vector2 and D1 too, never in xmm0:
    // the plan's Review Focus 5); every other size goes as a pointer to the
    // caller's copy, and comes back through sret. ZA's zero-length array
    // takes no room, as in clang's C: 8 bytes, its i64.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    static const C_Abi_Row rows[] = {
        {"Color", "pieces i32"},
        {"Vector2", "pieces i64"},
        {"D1", "pieces i64"},
        {"UFD", "pieces i64"},
        {"UIF", "pieces i32"},
        {"Tagged", "pieces i64"},
        {"TF", "pieces i64"},
        {"P1", "pieces i64"},
        {"S1", "pieces i8"},
        {"S2", "pieces i16"},
        {"S8", "pieces i64"},
        {"FI", "pieces i64"},
        {"Flagged", "pieces i64"},
        {"Shape", "pieces i8"},
        {"S3", "reference"},
        {"S5", "reference"},
        {"S6", "reference"},
        {"S7", "reference"},
        {"Vector3", "reference"},
        {"S12", "reference"},
        {"Rectangle", "reference"},
        {"S16", "reference"},
        {"D2", "reference"},
        {"DI", "reference"},
        {"Tagged16", "reference"},
        {"TD", "reference"},
        {"F4", "reference"},
        {"Names", "reference"},
        {"IA", "reference"},
        {"DT", "reference"},
        {"FP", "reference"},
        {"VW", "reference"},
        {"S24", "reference"},
        {"S32", "reference"},
        {"Matrix", "reference"},
        {"ZA", "pieces i64"},
    };
    check_c_abi_rows(&a, f, TARGET_WINDOWS_X64, rows, sizeof rows / sizeof rows[0]);
    arena_free(&a);
}

TEST(c_abi_runs_out_of_registers_like_clang) {
    // The plan's Review Focus 1. On Linux, parameters take rdi to r9 and
    // xmm0 to xmm7 in order, and a struct that doesn't fit whole in the
    // registers still free goes on the stack (byval, memory), while later
    // ones still take registers; an sret result's pointer takes rdi first.
    // On Windows a parameter's register is its position's, so nothing runs
    // out: what doesn't fit 1, 2, 4 or 8 bytes goes by reference, as ever.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    static const char *const late[] = {"s64", "s64", "s64", "s64", "s64", "S16", "S8"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, late, 7, nullptr),
              "s64 scalar, s64 scalar, s64 scalar, s64 scalar, s64 scalar, S16 memory, S8 pieces i64 -> none");
    CHECK_STR(c_signature_text(&a, f, TARGET_WINDOWS_X64, late, 7, nullptr),
              "s64 scalar, s64 scalar, s64 scalar, s64 scalar, s64 scalar, S16 reference, S8 pieces i64 -> none");

    static const char *const mixed[] = {"float64", "float64", "float64", "float64", "float64",
                                        "float64", "float64", "s64",     "DI",      "DI"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, mixed, 10, nullptr),
              "float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, "
              "float64 scalar, s64 scalar, DI pieces f64 i64, DI memory -> none");
    CHECK_STR(c_signature_text(&a, f, TARGET_WINDOWS_X64, mixed, 10, nullptr),
              "float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, "
              "float64 scalar, s64 scalar, DI reference, DI reference -> none");

    static const char *const sret_regs[] = {"s64", "s64", "s64", "s64", "s64", "S16"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, sret_regs, 6, "S24"),
              "s64 scalar, s64 scalar, s64 scalar, s64 scalar, s64 scalar, S16 memory -> sret");
    CHECK_STR(c_signature_text(&a, f, TARGET_WINDOWS_X64, sret_regs, 6, "S24"),
              "s64 scalar, s64 scalar, s64 scalar, s64 scalar, s64 scalar, S16 reference -> sret");
    // After four integers, S16 fits in the last two of rdi to r9, r8 and
    // r9; an sret pointer takes one of them, and S16 goes on the stack.
    static const char *const fits[] = {"s64", "s64", "s64", "s64", "S16"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, fits, 5, "S16"),
              "s64 scalar, s64 scalar, s64 scalar, s64 scalar, S16 pieces i64 i64 -> pieces i64 i64");
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, fits, 5, "S24"),
              "s64 scalar, s64 scalar, s64 scalar, s64 scalar, S16 memory -> sret");

    static const char *const exhaust_sse[] = {"float64", "float64", "float64", "float64",
                                              "float64", "float64", "float64", "Vector2"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, exhaust_sse, 8, nullptr),
              "float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, "
              "float64 scalar, Vector2 pieces f64 -> none");

    static const char *const five_rects[] = {"Rectangle", "Rectangle", "Rectangle", "Rectangle", "Rectangle"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, five_rects, 5, nullptr),
              "Rectangle pieces f64 f64, Rectangle pieces f64 f64, Rectangle pieces f64 f64, "
              "Rectangle pieces f64 f64, Rectangle memory -> none");
    CHECK_STR(c_signature_text(&a, f, TARGET_WINDOWS_X64, five_rects, 5, nullptr),
              "Rectangle reference, Rectangle reference, Rectangle reference, Rectangle reference, "
              "Rectangle reference -> none");

    // An aggregate's integer pieces take integer registers as scalars do:
    // three S16s fill rdi to r9, and the fourth goes on the stack (clang's
    // i64 x6, then ptr byval(S16)).
    static const char *const four_s16[] = {"S16", "S16", "S16", "S16"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, four_s16, 4, nullptr),
              "S16 pieces i64 i64, S16 pieces i64 i64, S16 pieces i64 i64, S16 memory -> none");
    CHECK_STR(c_signature_text(&a, f, TARGET_WINDOWS_X64, four_s16, 4, nullptr),
              "S16 reference, S16 reference, S16 reference, S16 reference -> none");

    // A scalar that finds no register left goes on the stack and takes
    // none, so the struct after it still fits in what's left of the other
    // kind: the ninth double is on the stack, and the D1 after it too, but
    // the S8 takes rdi.
    static const char *const after_stack[] = {"float64", "float64", "float64", "float64", "float64",
                                              "float64", "float64", "float64", "float64", "D1",
                                              "S8"};
    CHECK_STR(c_signature_text(&a, f, TARGET_LINUX_X64, after_stack, 11, nullptr),
              "float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, float64 scalar, "
              "float64 scalar, float64 scalar, float64 scalar, D1 memory, S8 pieces i64 -> none");
    arena_free(&a);
}

TEST(c_abi_scalars_are_unchanged) {
    // What isn't an aggregate passes as Rig's IR has always passed it, on
    // both targets, and no result goes through sret.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    static const char *const params[] = {"s8", "u16", "float32", "*void", "bool", "Kind"};
    static const Target targets[] = {TARGET_LINUX_X64, TARGET_WINDOWS_X64};
    for (Target t : targets) {
        CHECK_STR(c_signature_text(&a, f, t, params, 6, "s16"),
                  "s8 scalar, u16 scalar, float32 scalar, *void scalar, bool scalar, Kind scalar -> scalar");
        CHECK_STR(c_signature_text(&a, f, t, params, 6, nullptr),
                  "s8 scalar, u16 scalar, float32 scalar, *void scalar, bool scalar, Kind scalar -> none");
        CHECK_STR(c_signature_text(&a, f, t, params, 0, "void"), " -> none");
        Type *s16 = type_from_name(str("s16"));
        C_Signature s = c_signature(t, nullptr, 0, s16);
        CHECK(s.has_result);
        CHECK(!s.sret);
        CHECK_EQ(s.result.pass, C_PASS_SCALAR);
        CHECK_EQ(s.params.count, 0);
        c_signature_free(&s);
    }
    arena_free(&a);
}

TEST(c_abi_piece_bytes) {
    // A PIECES aggregate's temporary (the plan's Decision 3): on Linux its
    // size rounded up to the eightbytes its pieces load and store, so no
    // piece reads or writes past the value's own bytes; on Windows its one
    // piece is the whole value, so its size.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    CHECK_EQ(c_piece_bytes(TARGET_LINUX_X64, c_abi_type(f, "S3")), 8);
    CHECK_EQ(c_piece_bytes(TARGET_LINUX_X64, c_abi_type(f, "Vector3")), 16);
    CHECK_EQ(c_piece_bytes(TARGET_LINUX_X64, c_abi_type(f, "S16")), 16);
    CHECK_EQ(c_piece_bytes(TARGET_LINUX_X64, c_abi_type(f, "Color")), 8);
    CHECK_EQ(c_piece_bytes(TARGET_WINDOWS_X64, c_abi_type(f, "Color")), 4);
    CHECK_EQ(c_piece_bytes(TARGET_WINDOWS_X64, c_abi_type(f, "S1")), 1);
    CHECK_EQ(c_piece_bytes(TARGET_WINDOWS_X64, c_abi_type(f, "Vector2")), 8);

    // c_sysv_pieces alone: 0 for a struct in memory.
    Ir_Type pieces[2] = {};
    CHECK_EQ(c_sysv_pieces(c_abi_type(f, "Matrix"), pieces), 0);
    CHECK_EQ(c_sysv_pieces(c_abi_type(f, "DI"), pieces), 2);
    CHECK_EQ(pieces[0], IR_F64);
    CHECK_EQ(pieces[1], IR_I64);
    arena_free(&a);
}
