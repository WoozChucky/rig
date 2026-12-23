// test_bindings_clang.cpp: rig bindings' reading of a C header into the C
// model (bindings_read_header, bindings.h), through the real libclang
// beside bin/unit-tests and clang's own headers beside it, as rig bindings
// finds them. Each test writes its header into .build/tests/bindings_unit/
// and asserts on the model, as spec 10.10 says the header is read: its
// numbers, its structs and unions with clang's layouts, its enums, its
// functions, its macros, a system header's types and clang's errors. The
// tests of the C library's own headers, <stdio.h> and <time.h>, are
// skipped on a host without them (bindings_test_c_headers).

#include "test.h"

// Writes `text` as .build/tests/bindings_unit/NAME.h and reads it into *b,
// with `arg` and `arg2` as clang's arguments when given. Its result, with
// clang's errors and the message in *clang_errors and *error; a libclang
// that doesn't load fails the test, and reads nothing.
static bool bindings_test_read(Arena *a, const char *name, const char *text, Bindings *b, String *clang_errors,
                               String *error, const char *arg = nullptr, const char *arg2 = nullptr) {
    *b = {};
    String path = path_join(a, bindings_test_directory(a), string_printf(a, "%s.h", name));
    CHECK(os_write_file(path, str(text)));
    Clang_Api api = {};
    String load_error = {};
    bool loaded = clang_api_load(a, libclang_path(a), &api, &load_error);
    CHECK(loaded);
    if (!loaded) return false;
    String said = {};
    clang_use_host_sdk(a, &said);
    Array<String> args = {};
    if (arg) array_add(&args, str(arg));
    if (arg2) array_add(&args, str(arg2));
    bool ok = bindings_read_header(a, &api, path, args, clang_resource_dir(a), b, clang_errors, error);
    array_free(&args);
    return ok;
}

// bindings_test_read of a header that must read: clang's errors, if any,
// are printed, and fail the test.
static void bindings_test_read_ok(Arena *a, const char *name, const char *text, Bindings *b,
                                  const char *arg = nullptr, const char *arg2 = nullptr) {
    String clang_errors = {}, error = {};
    bool ok = bindings_test_read(a, name, text, b, &clang_errors, &error, arg, arg2);
    if (!ok) fprintf(stderr, "  " STR_FMT STR_FMT "\n", STR_ARG(clang_errors), STR_ARG(error));
    CHECK(ok);
}

// Whether the platform's C headers, which a header's #include <stdio.h>
// needs (spec 10.10), are here; otherwise the test is skipped (test_skip),
// and returns. On Windows they're the Windows SDK's, which building the
// tests needs, so always. On macOS they're the SDK's (macos_sdk). On Linux
// they're the C library's, libc6-dev's /usr/include/stdio.h, which a system
// with glibc's shared libraries alone, as CI's debian:stable-slim
// container, hasn't. bin/run-tests asks the same of a tests/bindings case
// with a c_headers file (c_headers_present).
static bool bindings_test_c_headers() {
#if defined(_WIN32)
    return true;
#elif defined(__APPLE__)
    Arena a = arena_make();
    String sdk = {}, version = {}, error = {};
    bool present = macos_sdk(&a, &sdk, &version, &error) &&
                   os_file_exists(path_join(&a, sdk, str("usr/include/stdio.h")));
    arena_free(&a);
    if (!present) test_skip("the C library's headers aren't installed (no usr/include/stdio.h in a macOS SDK)");
    return present;
#else
    if (os_file_exists(str("/usr/include/stdio.h"))) return true;
    test_skip("the C library's headers aren't installed (no /usr/include/stdio.h: libc6-dev)");
    return false;
#endif
}

// The index of the first declaration of `kind` with C name `name`, or -1.
static s32 bindings_test_find(const Bindings *b, Decl_Kind kind, const char *name) {
    for (s64 i = 0; i < b->decls.count; i++) {
        if (b->decls.data[i].kind == kind && string_eq(b->decls.data[i].c_name, str(name))) return (s32)i;
    }
    return -1;
}

// The declaration of `kind` named `name`, failing the test (and giving an
// empty one, so the test goes on) when there's none.
static const Bind_Decl *bindings_test_decl(const Bindings *b, Decl_Kind kind, const char *name) {
    static const Bind_Decl none = {};
    s32 i = bindings_test_find(b, kind, name);
    if (i < 0) fprintf(stderr, "  no declaration '%s' of kind %d\n", name, (int)kind);
    CHECK(i >= 0);
    return i >= 0 ? &b->decls.data[i] : &none;
}

// A record's field named `name`, or an empty one, of an empty type, so the
// test goes on, failing the test.
static C_Field bindings_test_field(const Bind_Decl *d, const char *name) {
    for (s64 i = 0; i < d->fields.count; i++) {
        if (string_eq(d->fields.data[i].name, str(name))) return d->fields.data[i];
    }
    fprintf(stderr, "  no field '%s' in '" STR_FMT "'\n", name, STR_ARG(d->c_name));
    CHECK(false);
    static C_Type none = {};
    C_Field field = {};
    field.type = &none;
    return field;
}

// Whether `text` holds `part`.
static bool bindings_test_contains(String text, const char *part) {
    String p = str(part);
    for (s64 i = 0; i + p.count <= text.count; i++) {
        if (string_eq(string_slice(text, i, p.count), p)) return true;
    }
    return false;
}

// Whether `text` ends with `end`.
static bool bindings_test_ends_with(String text, const char *end) {
    String e = str(end);
    return text.count >= e.count && string_eq(string_slice(text, text.count - e.count, e.count), e);
}

// The declaration a C_NAMED type names, or an empty one, failing the test.
static const Bind_Decl *bindings_test_named(const Bindings *b, const C_Type *t) {
    static const Bind_Decl none = {};
    bool named = t && t->kind == C_NAMED && t->decl >= 0 && t->decl < b->decls.count;
    CHECK(named);
    return named ? &b->decls.data[t->decl] : &none;
}

// Whether `t` is the integer type of `size` bytes, signed or not, plain
// char or not.
static bool bindings_test_int(const C_Type *t, s32 size, bool is_signed, bool is_char) {
    return t && t->kind == C_INT && t->size == size && t->is_signed == is_signed && t->is_char == is_char;
}

// The type of a function's parameter `i`, or null.
static const C_Type *bindings_test_param(const Bind_Decl *function, s64 i) {
    const C_Type *f = function->type;
    if (!f || f->kind != C_FUNCTION || i >= f->params.count) return nullptr;
    return f->params.data[i].type;
}

// Every C number type of spec 10.10 by its canonical type, plain char
// apart; pointers to text and to void; a system header's typedefs of
// numbers seen through to the numbers, size_t an 8-byte unsigned integer on
// both systems, long 4 bytes on Windows and 8 on Linux.
TEST(read_numbers) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "numbers",
                          "#include <stddef.h>\n"
                          "#include <stdint.h>\n"
                          "void numbers(_Bool b, signed char sc, unsigned char uc, short s, unsigned short us,\n"
                          "             int i, unsigned u, long l, unsigned long ul, long long ll,\n"
                          "             unsigned long long ull, float f, double d, char c, char *text,\n"
                          "             const char *ctext, void *p, void **pp, size_t n, int32_t i32);\n",
                          &b);
    const Bind_Decl *f = bindings_test_decl(&b, DECL_FUNCTION, "numbers");
    CHECK(f->type && f->type->kind == C_FUNCTION && f->type->params.count == 20);
    if (!f->type || f->type->params.count != 20) {
        arena_free(&a);
        return;
    }
    CHECK(f->type->result->kind == C_VOID);
    CHECK(bindings_test_param(f, 0)->kind == C_BOOL);
    CHECK_EQ(bindings_test_param(f, 0)->size, 1);
    CHECK(bindings_test_int(bindings_test_param(f, 1), 1, true, false));
    CHECK(bindings_test_int(bindings_test_param(f, 2), 1, false, false));
    CHECK(bindings_test_int(bindings_test_param(f, 3), 2, true, false));
    CHECK(bindings_test_int(bindings_test_param(f, 4), 2, false, false));
    CHECK(bindings_test_int(bindings_test_param(f, 5), 4, true, false));
    CHECK(bindings_test_int(bindings_test_param(f, 6), 4, false, false));
    s32 long_size = HOST_IS_WINDOWS ? 4 : 8;
    CHECK(bindings_test_int(bindings_test_param(f, 7), long_size, true, false));
    CHECK(bindings_test_int(bindings_test_param(f, 8), long_size, false, false));
    CHECK(bindings_test_int(bindings_test_param(f, 9), 8, true, false));
    CHECK(bindings_test_int(bindings_test_param(f, 10), 8, false, false));
    CHECK(bindings_test_param(f, 11)->kind == C_FLOAT && bindings_test_param(f, 11)->size == 4);
    CHECK(bindings_test_param(f, 12)->kind == C_FLOAT && bindings_test_param(f, 12)->size == 8);
    // Plain char: signed on both systems, and marked as plain.
    CHECK(bindings_test_int(bindings_test_param(f, 13), 1, true, true));
    // char *, const char *: const is dropped.
    for (s64 i = 14; i <= 15; i++) {
        const C_Type *t = bindings_test_param(f, i);
        CHECK(t->kind == C_POINTER && bindings_test_int(t->element, 1, true, true));
    }
    CHECK(bindings_test_param(f, 16)->kind == C_POINTER && bindings_test_param(f, 16)->element->kind == C_VOID);
    const C_Type *pp = bindings_test_param(f, 17);
    CHECK(pp->kind == C_POINTER && pp->element->kind == C_POINTER && pp->element->element->kind == C_VOID);
    CHECK(bindings_test_int(bindings_test_param(f, 18), 8, false, false));
    CHECK(bindings_test_int(bindings_test_param(f, 19), 4, true, false));
    CHECK_STR(f->type->params.data[18].name, "n");
    // Each parameter's type as C spells it, and its size, for the options
    // file's type messages.
    CHECK_STR(f->type->params.data[7].spelling, "long");
    CHECK_EQ(f->type->params.data[7].size, long_size);
    CHECK_STR(f->type->params.data[15].spelling, "const char *");
    CHECK_EQ(f->type->params.data[15].size, 8);
    CHECK_STR(f->type->params.data[18].spelling, "size_t");
    CHECK_EQ(f->type->params.data[18].size, 8);
    CHECK_STR(f->type->params.data[19].spelling, "int32_t");
    CHECK_EQ(f->type->params.data[19].size, 4);
    // Nothing but the function: size_t and int32_t are numbers, not
    // declarations of their own.
    CHECK_EQ(b.decls.count, 1);
    CHECK_STR(b.header_name, "numbers.h");
    arena_free(&a);
}

// Records as clang lays them out: an anonymous union and struct as fields
// with no name whose type is their record, a record named only by a field
// with that field and its record as its parent, a struct declared inside
// another after it, bit-fields with their widths and bit offsets, an
// unnamed bit-field, a flexible array member, of no size, an incomplete
// struct, a packed one's size, a struct pointing at itself, a struct
// declared before its definition, once, where first declared, records with
// no name that a field holds through a pointer or an array, or that only a
// typedef of a pointer to it names, and a field's function pointer's
// parameter names.
TEST(read_records) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "records",
                          "#include <stddef.h>\n"
                          "typedef struct Anon { int kind; union { int i; float f; }; struct { short lo, hi; };\n"
                          "                      struct { int x; } pos; } Anon;\n"
                          "struct Outer { struct Inner { int a; } inner; char name[8]; char c; long l;\n"
                          "               unsigned long ul; wchar_t w; size_t n; };\n"
                          "typedef struct Bits { int x; unsigned a:3; unsigned b:5; int y; unsigned char z:1; } Bits;\n"
                          "typedef struct Gap { int a; int : 4; int b : 2; } Gap;\n"
                          "typedef struct Flex { int n; int data[]; } Flex;\n"
                          "typedef struct Handle Handle;\n"
                          "#pragma pack(push, 1)\n"
                          "typedef struct Packed { char c; int i; } Packed;\n"
                          "#pragma pack(pop)\n"
                          "struct Node { struct Node *next; int value; };\n"
                          "struct Later;\n"
                          "void use_later(struct Later *later);\n"
                          "struct Later { int x; };\n"
                          "typedef struct Holder { struct { int x; } *ptr; struct { int y; } arr[2]; } Holder;\n"
                          "typedef struct { int z; } *PFOO;\n"
                          "typedef struct { int w; } *PBAR, BAR;\n"
                          "struct Ops { int (*cb)(int level, const char *text); };\n",
                          &b);

    s32 anon_index = bindings_test_find(&b, DECL_STRUCT, "Anon");
    const Bind_Decl *anon = bindings_test_decl(&b, DECL_STRUCT, "Anon");
    CHECK(anon->is_tag && !anon->from_system && !anon->anonymous_member);
    CHECK_EQ(anon->size, 16);
    CHECK_EQ(anon->align, 4);
    CHECK_EQ(anon->fields.count, 4);
    if (anon->fields.count == 4) {
        CHECK_STR(anon->fields.data[0].name, "kind");
        CHECK(bindings_test_int(anon->fields.data[0].type, 4, true, false));
        CHECK_EQ(anon->fields.data[0].bit_width, -1);
        // The anonymous union and struct: no name, their record as type.
        CHECK_STR(anon->fields.data[1].name, "");
        CHECK_EQ(anon->fields.data[1].offset_bits, 32);
        const Bind_Decl *u = bindings_test_named(&b, anon->fields.data[1].type);
        CHECK(u->kind == DECL_UNION && u->anonymous_member && u->parent == -1);
        CHECK_EQ(bindings_test_field(u, "i").offset_bits, 0);
        CHECK_EQ(bindings_test_field(u, "f").offset_bits, 0);
        CHECK(bindings_test_field(u, "f").type->kind == C_FLOAT);
        CHECK_STR(anon->fields.data[2].name, "");
        CHECK_EQ(anon->fields.data[2].offset_bits, 64);
        const Bind_Decl *s = bindings_test_named(&b, anon->fields.data[2].type);
        CHECK(s->kind == DECL_STRUCT && s->anonymous_member);
        CHECK_EQ(bindings_test_field(s, "lo").offset_bits, 0);
        CHECK_EQ(bindings_test_field(s, "hi").offset_bits, 16);
        // pos: a named field whose record has no name of its own.
        CHECK_STR(anon->fields.data[3].name, "pos");
        CHECK_EQ(anon->fields.data[3].offset_bits, 96);
        const Bind_Decl *pos = bindings_test_named(&b, anon->fields.data[3].type);
        CHECK(pos->kind == DECL_STRUCT && !pos->anonymous_member);
        CHECK_STR(pos->c_name, "");
        CHECK_EQ(pos->parent, anon_index);
        CHECK_STR(pos->parent_field, "pos");
    }
    const Bind_Decl *anon_typedef = bindings_test_decl(&b, DECL_TYPEDEF, "Anon");
    CHECK_EQ(bindings_test_named(&b, anon_typedef->type) - b.decls.data, anon_index);

    s32 outer_index = bindings_test_find(&b, DECL_STRUCT, "Outer");
    const Bind_Decl *outer = bindings_test_decl(&b, DECL_STRUCT, "Outer");
    const Bind_Decl *inner = bindings_test_named(&b, bindings_test_field(outer, "inner").type);
    CHECK_STR(inner->c_name, "Inner");
    CHECK_EQ(inner->parent, -1);
    CHECK(bindings_test_find(&b, DECL_STRUCT, "Inner") > outer_index);  // declared inside it, so after it
    const C_Type *name = bindings_test_field(outer, "name").type;
    CHECK(name->kind == C_ARRAY && name->count == 8 && bindings_test_int(name->element, 1, true, true));
    CHECK(bindings_test_int(bindings_test_field(outer, "l").type, HOST_IS_WINDOWS ? 4 : 8, true, false));
    CHECK(bindings_test_int(bindings_test_field(outer, "ul").type, HOST_IS_WINDOWS ? 4 : 8, false, false));
    // wchar_t: unsigned short on Windows, int on Linux.
    CHECK(bindings_test_int(bindings_test_field(outer, "w").type, HOST_IS_WINDOWS ? 2 : 4, !HOST_IS_WINDOWS, false));
    CHECK(bindings_test_int(bindings_test_field(outer, "n").type, 8, false, false));
    CHECK_EQ(outer->size, HOST_IS_WINDOWS ? 40 : 48);
    // Each field's type as C spells it, and its size, for the options
    // file's type messages.
    CHECK_STR(bindings_test_field(outer, "l").spelling, "long");
    CHECK_EQ(bindings_test_field(outer, "l").size, HOST_IS_WINDOWS ? 4 : 8);
    CHECK_STR(bindings_test_field(outer, "n").spelling, "size_t");
    CHECK_EQ(bindings_test_field(outer, "n").size, 8);
    CHECK_STR(bindings_test_field(outer, "name").spelling, "char[8]");
    CHECK_EQ(bindings_test_field(outer, "name").size, 8);
    CHECK_STR(bindings_test_field(outer, "inner").spelling, "struct Inner");
    CHECK_EQ(bindings_test_field(outer, "inner").size, 4);

    const Bind_Decl *bits = bindings_test_decl(&b, DECL_STRUCT, "Bits");
    CHECK_EQ(bits->size, 16);
    const char *bit_names[] = {"x", "a", "b", "y", "z"};
    s64 bit_offsets[] = {0, 32, 35, 64, 96};
    s32 bit_widths[] = {-1, 3, 5, -1, 1};
    for (s64 i = 0; i < 5; i++) {
        C_Field field = bindings_test_field(bits, bit_names[i]);
        CHECK_EQ(field.offset_bits, bit_offsets[i]);
        CHECK_EQ(field.bit_width, bit_widths[i]);
    }
    CHECK(bindings_test_int(bindings_test_field(bits, "z").type, 1, false, false));

    const Bind_Decl *gap = bindings_test_decl(&b, DECL_STRUCT, "Gap");
    CHECK_EQ(gap->fields.count, 3);
    if (gap->fields.count == 3) {
        CHECK_STR(gap->fields.data[1].name, "");
        CHECK_EQ(gap->fields.data[1].bit_width, 4);
        CHECK_EQ(gap->fields.data[1].offset_bits, 32);
        CHECK_EQ(gap->fields.data[2].bit_width, 2);
    }

    const Bind_Decl *flex = bindings_test_decl(&b, DECL_STRUCT, "Flex");
    C_Field data = bindings_test_field(flex, "data");
    CHECK(data.type && data.type->kind == C_ARRAY && data.type->count == 0);
    CHECK_EQ(data.offset_bits, 32);
    CHECK_EQ(flex->size, 4);
    // No size, clang's error, which the type option's message says so.
    CHECK(data.size < 0);

    const Bind_Decl *handle = bindings_test_decl(&b, DECL_STRUCT, "Handle");
    CHECK_EQ(handle->size, -2);
    CHECK_EQ(handle->align, -2);
    CHECK_EQ(handle->fields.count, 0);
    CHECK(!handle->from_system);

    const Bind_Decl *packed = bindings_test_decl(&b, DECL_STRUCT, "Packed");
    CHECK_EQ(packed->size, 5);
    CHECK_EQ(packed->align, 1);
    CHECK_EQ(bindings_test_field(packed, "i").offset_bits, 8);

    s32 node_index = bindings_test_find(&b, DECL_STRUCT, "Node");
    const C_Type *next = bindings_test_field(bindings_test_decl(&b, DECL_STRUCT, "Node"), "next").type;
    CHECK(next->kind == C_POINTER && next->element->kind == C_NAMED && next->element->decl == node_index);

    // struct Later: one declaration, where it's first declared (before
    // use_later), with its definition's field.
    s64 laters = 0;
    for (s64 i = 0; i < b.decls.count; i++) laters += string_eq(b.decls.data[i].c_name, str("Later"));
    CHECK_EQ(laters, 1);
    CHECK(bindings_test_find(&b, DECL_STRUCT, "Later") < bindings_test_find(&b, DECL_FUNCTION, "use_later"));
    CHECK_EQ(bindings_test_decl(&b, DECL_STRUCT, "Later")->fields.count, 1);
    CHECK_EQ(bindings_test_decl(&b, DECL_STRUCT, "Later")->line, 14);

    // A field's record reached through a pointer or an array: the field
    // and its record name it.
    s32 holder_index = bindings_test_find(&b, DECL_STRUCT, "Holder");
    const Bind_Decl *holder = bindings_test_decl(&b, DECL_STRUCT, "Holder");
    const C_Type *ptr = bindings_test_field(holder, "ptr").type;
    CHECK(ptr && ptr->kind == C_POINTER);
    if (ptr && ptr->kind == C_POINTER) {
        const Bind_Decl *ptr_record = bindings_test_named(&b, ptr->element);
        CHECK(ptr_record->kind == DECL_STRUCT && !ptr_record->anonymous_member);
        CHECK_STR(ptr_record->c_name, "");
        CHECK_EQ(ptr_record->parent, holder_index);
        CHECK_STR(ptr_record->parent_field, "ptr");
    }
    const C_Type *arr = bindings_test_field(holder, "arr").type;
    CHECK(arr && arr->kind == C_ARRAY);
    if (arr && arr->kind == C_ARRAY) {
        const Bind_Decl *arr_record = bindings_test_named(&b, arr->element);
        CHECK_EQ(arr_record->parent, holder_index);
        CHECK_STR(arr_record->parent_field, "arr");
    }
    // A record only a pointer's typedef names: that typedef is its parent,
    // with no field; one another typedef names itself has none.
    s32 pfoo_index = bindings_test_find(&b, DECL_TYPEDEF, "PFOO");
    const C_Type *pfoo = bindings_test_decl(&b, DECL_TYPEDEF, "PFOO")->type;
    CHECK(pfoo && pfoo->kind == C_POINTER);
    if (pfoo && pfoo->kind == C_POINTER) {
        const Bind_Decl *pfoo_record = bindings_test_named(&b, pfoo->element);
        CHECK_STR(pfoo_record->c_name, "");
        CHECK_EQ(pfoo_record->parent, pfoo_index);
        CHECK_STR(pfoo_record->parent_field, "");
    }
    const Bind_Decl *bar_record = bindings_test_named(&b, bindings_test_decl(&b, DECL_TYPEDEF, "BAR")->type);
    CHECK_EQ(bar_record->parent, -1);
    const C_Type *pbar = bindings_test_decl(&b, DECL_TYPEDEF, "PBAR")->type;
    CHECK(pbar && pbar->kind == C_POINTER && pbar->element->kind == C_NAMED &&
          &b.decls.data[pbar->element->decl] == bar_record);

    // A field's function pointer, its parameters named by its declarator.
    const C_Type *cb = bindings_test_field(bindings_test_decl(&b, DECL_STRUCT, "Ops"), "cb").type;
    CHECK(cb && cb->kind == C_POINTER && cb->element->kind == C_FUNCTION && cb->element->params.count == 2);
    if (cb && cb->kind == C_POINTER && cb->element->params.count == 2) {
        CHECK_STR(cb->element->params.data[0].name, "level");
        CHECK_STR(cb->element->params.data[1].name, "text");
    }
    arena_free(&a);
}

// Enums: a fixed integer type, a negative member, an anonymous enum (no
// name, its members), a typedef of an anonymous enum (the enum unnamed, the
// typedef naming it), and a member too big for int, which clang gives an
// unsigned type on Linux, and int still on Windows, as MSVC does.
TEST(read_enums) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "enums",
                          "enum Fixed : unsigned char { F_A = 1, F_B = 200 };\n"
                          "enum Neg { N_A = -1, N_B = 5 };\n"
                          "enum { LONELY = 7 };\n"
                          "typedef enum { SHADE_LIGHT, SHADE_DARK } Shade;\n"
                          "enum Big { BIG = 0x80000000 };\n",
                          &b);
    const Bind_Decl *fixed = bindings_test_decl(&b, DECL_ENUM, "Fixed");
    CHECK(fixed->is_tag && bindings_test_int(fixed->integer, 1, false, false));
    CHECK_EQ(fixed->members.count, 2);
    if (fixed->members.count == 2) {
        CHECK_STR(fixed->members.data[1].name, "F_B");
        CHECK_EQ(fixed->members.data[1].unsigned_value, 200);
    }

    const Bind_Decl *neg = bindings_test_decl(&b, DECL_ENUM, "Neg");
    CHECK(bindings_test_int(neg->integer, 4, true, false));
    CHECK_EQ(neg->members.count, 2);
    if (neg->members.count == 2) {
        CHECK_STR(neg->members.data[0].name, "N_A");
        CHECK_EQ(neg->members.data[0].value, -1);
        CHECK_EQ(neg->members.data[1].value, 5);
    }

    // The two enums with no tag, in order: the anonymous one, then Shade's.
    s32 unnamed[2] = {-1, -1};
    s64 found = 0;
    for (s64 i = 0; i < b.decls.count; i++) {
        if (b.decls.data[i].kind == DECL_ENUM && b.decls.data[i].c_name.count == 0 && found < 2) {
            unnamed[found++] = (s32)i;
        }
    }
    CHECK_EQ(found, 2);
    if (found == 2) {
        const Bind_Decl *lonely = &b.decls.data[unnamed[0]];
        CHECK_EQ(lonely->members.count, 1);
        if (lonely->members.count == 1) {
            CHECK_STR(lonely->members.data[0].name, "LONELY");
            CHECK_EQ(lonely->members.data[0].value, 7);
        }
        const Bind_Decl *shade = bindings_test_decl(&b, DECL_TYPEDEF, "Shade");
        CHECK(shade->type && shade->type->kind == C_NAMED && shade->type->decl == unnamed[1]);
        CHECK_EQ(b.decls.data[unnamed[1]].members.count, 2);
        CHECK(unnamed[1] < bindings_test_find(&b, DECL_TYPEDEF, "Shade"));
    }

    const Bind_Decl *big = bindings_test_decl(&b, DECL_ENUM, "Big");
    CHECK(bindings_test_int(big->integer, 4, HOST_IS_WINDOWS, false));
    CHECK_EQ(big->members.count, 1);
    if (big->members.count == 1) CHECK_EQ(big->members.data[0].unsigned_value, 0x80000000ull);
    arena_free(&a);
}

// Functions and function pointers: variadic, a va_list parameter (a
// different type on each system), static inline, inline alone, static alone
// and static only in a first declaration, a variable, unnamed parameters,
// arrays decayed to pointers, a function returning a function pointer, the
// names of a typedef's and a parameter's function pointer, int f() taking
// nothing, long double, which Rig has no type for, a function and a
// function pointer of another calling convention than C's, and a function
// and a variable declared again more completely, read from their last
// declaration; and each parameter's type as C spells it as it passes it,
// an array's or a function's as a pointer, a va_list's as va_list, and a
// result's, with its size, none for an incomplete struct by value.
TEST(read_functions) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "functions",
                          "#include <stdarg.h>\n"
                          "int sum(int count, ...);\n"
                          "void vlog(const char *fmt, va_list args);\n"
                          "static inline int helper(int x) { return x; }\n"
                          "extern int global_count;\n"
                          "void unnamed(int, float);\n"
                          "void takes_array(int a[4], int m[2][3]);\n"
                          "int (*get_cb(void))(int);\n"
                          "typedef int (*Cmp)(const void *a, const void *b);\n"
                          "typedef void (*Log)(int, const char *, va_list);\n"
                          "void set_cb(int (*cb)(int level, const char *text));\n"
                          "int no_proto();\n"
                          "long double ld(void);\n"
                          "#ifdef _WIN32\n"
                          "void __vectorcall other(int x);\n"
                          "typedef void (__vectorcall *OtherCb)(int);\n"
                          "#else\n"
                          "void __attribute__((ms_abi)) other(int x);\n"
                          "typedef void (__attribute__((ms_abi)) *OtherCb)(int);\n"
                          "#endif\n"
                          "inline int inline_only(int x) { return x; }\n"
                          "static int static_only(int x);\n"
                          "static int redecl(int);\n"
                          "int redecl(int x);\n"
                          "int later_proto();\n"
                          "int later_proto(int x, double y);\n"
                          "int later_named(int, int);\n"
                          "int later_named(int x, int y);\n"
                          "extern int later_size[];\n"
                          "extern int later_size[3];\n"
                          "void takes_callbacks(int (*cbs[2])(int), void handler(int), char *names[2]);\n"
                          "struct Inc;\n"
                          "void by_value(struct Inc s);\n"
                          "struct Inc ret_inc(void);\n",
                          &b);
    const Bind_Decl *sum = bindings_test_decl(&b, DECL_FUNCTION, "sum");
    CHECK(sum->type && sum->type->variadic && sum->type->params.count == 1);
    CHECK(sum->c_calling_convention && !sum->is_static_or_inline);
    CHECK(bindings_test_int(sum->type->result, 4, true, false));
    if (sum->type && sum->type->params.count == 1) CHECK_STR(sum->type->params.data[0].name, "count");

    const Bind_Decl *vlog = bindings_test_decl(&b, DECL_FUNCTION, "vlog");
    CHECK(bindings_test_param(vlog, 1) && bindings_test_param(vlog, 1)->kind == C_VA_LIST);
    CHECK(!vlog->type->variadic);
    // Spelt va_list, and passed as a pointer, on both systems: Linux's is an
    // array of one 24-byte struct, which C passes as a pointer to it.
    CHECK_STR(vlog->type->params.data[1].spelling, "va_list");
    CHECK_EQ(vlog->type->params.data[1].size, 8);

    CHECK(bindings_test_decl(&b, DECL_FUNCTION, "helper")->is_static_or_inline);
    const Bind_Decl *global = bindings_test_decl(&b, DECL_VARIABLE, "global_count");
    CHECK(bindings_test_int(global->type, 4, true, false));

    const Bind_Decl *unnamed = bindings_test_decl(&b, DECL_FUNCTION, "unnamed");
    CHECK_EQ(unnamed->type->params.count, 2);
    if (unnamed->type->params.count == 2) {
        CHECK_STR(unnamed->type->params.data[0].name, "");
        CHECK_STR(unnamed->type->params.data[1].name, "");
        CHECK(unnamed->type->params.data[1].type->kind == C_FLOAT);
    }

    const Bind_Decl *takes = bindings_test_decl(&b, DECL_FUNCTION, "takes_array");
    const C_Type *a4 = bindings_test_param(takes, 0), *m23 = bindings_test_param(takes, 1);
    CHECK(a4 && a4->kind == C_POINTER && bindings_test_int(a4->element, 4, true, false));
    CHECK(m23 && m23->kind == C_POINTER && m23->element->kind == C_ARRAY && m23->element->count == 3);
    CHECK_STR(takes->type->params.data[1].name, "m");
    // As C passes them, so spelt and sized: pointers.
    CHECK_STR(takes->type->params.data[0].spelling, "int *");
    CHECK_EQ(takes->type->params.data[0].size, 8);
    CHECK_STR(takes->type->params.data[1].spelling, "int (*)[3]");
    const Bind_Decl *callbacks = bindings_test_decl(&b, DECL_FUNCTION, "takes_callbacks");
    CHECK_EQ(callbacks->type->params.count, 3);
    if (callbacks->type->params.count == 3) {
        CHECK_STR(callbacks->type->params.data[0].spelling, "int (**)(int)");
        CHECK_STR(callbacks->type->params.data[1].spelling, "void (*)(int)");
        CHECK_STR(callbacks->type->params.data[2].spelling, "char **");
        CHECK_EQ(callbacks->type->params.data[1].size, 8);
    }
    // A result's spelling and size, for the options file's FUNC.return.
    CHECK_STR(sum->result_spelling, "int");
    CHECK_EQ(sum->result_size, 4);
    // An incomplete struct passed or returned by value has no size, clang's
    // error, which the type option's message says so.
    const Bind_Decl *by_value = bindings_test_decl(&b, DECL_FUNCTION, "by_value");
    CHECK_STR(by_value->type->params.data[0].spelling, "struct Inc");
    CHECK(by_value->type->params.data[0].size < 0);
    const Bind_Decl *ret_inc = bindings_test_decl(&b, DECL_FUNCTION, "ret_inc");
    CHECK_STR(ret_inc->result_spelling, "struct Inc");
    CHECK(ret_inc->result_size < 0);

    // int (*get_cb(void))(int): no parameters of its own, its result a
    // pointer to a function of one.
    const Bind_Decl *get_cb = bindings_test_decl(&b, DECL_FUNCTION, "get_cb");
    CHECK_EQ(get_cb->type->params.count, 0);
    const C_Type *result = get_cb->type->result;
    CHECK(result->kind == C_POINTER && result->element->kind == C_FUNCTION);
    CHECK_EQ(result->element->params.count, 1);

    const Bind_Decl *cmp = bindings_test_decl(&b, DECL_TYPEDEF, "Cmp");
    CHECK(cmp->type->kind == C_POINTER && cmp->type->element->kind == C_FUNCTION);
    CHECK_EQ(cmp->type->element->params.count, 2);
    if (cmp->type->element->params.count == 2) {
        CHECK_STR(cmp->type->element->params.data[0].name, "a");
        CHECK_STR(cmp->type->element->params.data[1].name, "b");
    }

    // Log's va_list, a char * on Windows and a struct __va_list_tag * in
    // the type of a Linux function pointer, is C_VA_LIST on both.
    const Bind_Decl *log = bindings_test_decl(&b, DECL_TYPEDEF, "Log");
    const C_Type *log_function = log->type->element;
    CHECK(log_function && log_function->kind == C_FUNCTION && log_function->params.count == 3);
    if (log_function && log_function->params.count == 3) {
        CHECK(log_function->params.data[2].type->kind == C_VA_LIST);
        CHECK_STR(log_function->params.data[2].name, "");
    }

    const Bind_Decl *set_cb = bindings_test_decl(&b, DECL_FUNCTION, "set_cb");
    const C_Type *cb = bindings_test_param(set_cb, 0);
    CHECK(cb && cb->kind == C_POINTER && cb->element->kind == C_FUNCTION && cb->element->params.count == 2);
    if (cb && cb->element->params.count == 2) {
        CHECK_STR(cb->element->params.data[0].name, "level");
        CHECK_STR(cb->element->params.data[1].name, "text");
    }

    const Bind_Decl *no_proto = bindings_test_decl(&b, DECL_FUNCTION, "no_proto");
    CHECK(no_proto->type->params.count == 0 && !no_proto->type->variadic);

    const C_Type *ld = bindings_test_decl(&b, DECL_FUNCTION, "ld")->type->result;
    CHECK(ld->kind == C_UNSUPPORTED);
    CHECK_STR(ld->spelling, "long double");

    // Another convention: the function says so; the function pointer is a
    // type Rig hasn't got.
    CHECK(!bindings_test_decl(&b, DECL_FUNCTION, "other")->c_calling_convention);
    const C_Type *other_cb = bindings_test_decl(&b, DECL_TYPEDEF, "OtherCb")->type;
    CHECK(other_cb && other_cb->kind == C_POINTER && other_cb->element->kind == C_UNSUPPORTED);

    // Static or inline in any declaration: neither is exported.
    const char *not_exported[] = {"inline_only", "static_only", "redecl"};
    for (const char *name : not_exported) CHECK(bindings_test_decl(&b, DECL_FUNCTION, name)->is_static_or_inline);
    // Declared again, with a prototype or with names: the last declaration
    // says what C's composite type is, and names the parameters.
    const Bind_Decl *redecl = bindings_test_decl(&b, DECL_FUNCTION, "redecl");
    CHECK_EQ(redecl->type->params.count, 1);
    if (redecl->type->params.count == 1) CHECK_STR(redecl->type->params.data[0].name, "x");
    const Bind_Decl *later_proto = bindings_test_decl(&b, DECL_FUNCTION, "later_proto");
    CHECK(later_proto->type && later_proto->type->params.count == 2);
    if (later_proto->type && later_proto->type->params.count == 2) {
        CHECK(bindings_test_int(bindings_test_param(later_proto, 0), 4, true, false));
        CHECK(bindings_test_param(later_proto, 1)->kind == C_FLOAT && bindings_test_param(later_proto, 1)->size == 8);
        CHECK_STR(later_proto->type->params.data[1].name, "y");
    }
    const Bind_Decl *later_named = bindings_test_decl(&b, DECL_FUNCTION, "later_named");
    CHECK_EQ(later_named->type->params.count, 2);
    if (later_named->type->params.count == 2) {
        CHECK_STR(later_named->type->params.data[0].name, "x");
        CHECK_STR(later_named->type->params.data[1].name, "y");
    }
    const C_Type *later_size = bindings_test_decl(&b, DECL_VARIABLE, "later_size")->type;
    CHECK(later_size && later_size->kind == C_ARRAY && later_size->count == 3);
    arena_free(&a);
}

// The macro of `name`, and its value's kind: failing the test when it
// isn't a constant.
static const Bind_Decl *bindings_test_macro(const Bindings *b, const char *name, C_Value_Kind kind) {
    const Bind_Decl *m = bindings_test_decl(b, DECL_MACRO, name);
    if (m->skip_reason.count) fprintf(stderr, "  %s: " STR_FMT "\n", name, STR_ARG(m->skip_reason));
    CHECK_STR(m->skip_reason, "");
    CHECK_EQ(m->value.kind, kind);
    return m;
}

// Macros (spec 10.10): integers, signed and unsigned, at their value;
// floats, a float's at a float's precision; strings, a control byte kept
// and a zero byte refused; compound literals, nested and through a
// function-like macro, typed by what they're written with, a typedef or a
// tag, with float fields; expressions and macros naming macros and enum
// members; a macro defined twice, its last definition deciding what it is;
// the macros that aren't constants, each with its reason; and the macros
// after one whose brackets don't close, which clang's recovery from it
// would swallow.
TEST(read_macros) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "macros",
                          "typedef struct Pair_s { int a; } Pair_t;\n"
                          "typedef struct Vec { int x, y; } Vec;\n"
                          "typedef struct Rect { Vec min, max; } Rect;\n"
                          "typedef struct Color { unsigned char r, g, b, a; } Color;\n"
                          "typedef struct Row { int v[3]; } Row;\n"
                          "enum Member { MEMBER_A, MEMBER_B };\n"
                          "int some_function(int x);\n"
                          "#define ANSWER 42\n"
                          "#define HEXVAL 0xFFu\n"
                          "#define NEGV (-3)\n"
                          "#define BIGV 0xFFFFFFFFFFFFFFFFull\n"
                          "#define RATIO 0.5\n"
                          "#define PI 3.14159265358979323846f\n"
                          "#define THIRD (1.0f / 3)\n"
                          "#define NAME \"rules\"\n"
                          "#define CTRL \"a\\x01\"\n"
                          "#define ZERO \"a\\0b\"\n"
                          "#define WIDE L\"ab\"\n"
                          "#define PAIR (Pair_t){ 3 }\n"
                          "#define NESTED (Rect){ {1, 2}, {3, 4} }\n"
                          "#define CLITERAL(type) (type)\n"
                          "#define CLIT CLITERAL(Color){ 1, 2, 3, 4 }\n"
                          "#define ROW (Row){ { 4, 5, 6 } }\n"
                          "#define DESIG (Vec){ .y = 1 }\n"
                          "#define ELIDED (Rect){ 1, 2, 3, 4 }\n"
                          "#define WRAPS (Color){ -1, 0, 0, 0 }\n"
                          "#define ARRAY (int[]){ 1, 2 }\n"
                          "#define EXPR (ANSWER * 2)\n"
                          "#define ALIAS ANSWER\n"
                          "#define ENUMV MEMBER_B\n"
                          "#define TYPEISH int\n"
                          "#define FNNAME some_function\n"
                          "#define PTR ((void *)0)\n"
                          "#define LD 1.0L\n"
                          "#define EMPTY\n"
                          "#define FL(x) (x)\n"
                          "typedef struct Bits { unsigned a:3; unsigned b:5; int y; } Bits;\n"
                          "#define BITLIT (Bits){ 9, 1, 2 }\n"
                          "#define COMMA 1, 2\n"
                          "#define NEGHEX -0x80000000\n"
                          "#define FILE_M __FILE__\n"
                          "#define LINE_M __LINE__\n"
                          "#define DATE_M __DATE__\n"
                          "#define TIME_M __TIME__\n"
                          "#define COUNT_M __COUNTER__\n"
                          "#define VIA_LINE (LINE_M + 1)\n"
                          "#define TWICE 1\n"
                          "#undef TWICE\n"
                          "int after_twice(void);\n"
                          "#define TWICE 2\n"
                          "#define BLINE __builtin_LINE()\n"
                          "#define BCOL __builtin_COLUMN()\n"
                          "#define BFILE __builtin_FILE()\n"
                          "#define FILE_NAME_M __FILE_NAME__\n"
                          "#define BASE_FILE_M __BASE_FILE__\n"
                          "#define TIMESTAMP_M __TIMESTAMP__\n"
                          "#define LEVEL_M __INCLUDE_LEVEL__\n"
                          "#define LATE\n"
                          "#undef LATE\n"
                          "#define LATE 5\n"
                          "#define LATE_FN 5\n"
                          "#undef LATE_FN\n"
                          "#define LATE_FN(a) a\n"
                          "typedef union U { int i; float f; } U;\n"
                          "typedef struct WithPtr { int *p; } WithPtr;\n"
                          "typedef struct WithBool { int a; _Bool b; } WithBool;\n"
                          "typedef struct WithEnum { enum Member m; } WithEnum;\n"
                          "typedef struct V2 { float x, y; } V2;\n"
                          "#define ULIT (U){ 1 }\n"
                          "#define PTRLIT (WithPtr){ 0 }\n"
                          "#define BOOLLIT (WithBool){ 1, 1 }\n"
                          "#define ENUMLIT (WithEnum){ 1 }\n"
                          "#define V2LIT (V2){ 1, 2.5 }\n"
                          "#define TAGLIT (struct Vec){ 1, 2 }\n"
                          "#define LP (\n"
                          "#define AFTER_LP 1\n"
                          "#define LB {\n"
                          "#define AFTER_LB 2\n"
                          "#define RB }\n"
                          "#define AFTER_RB 3\n"
                          "#define ROW1 (Row){ { 7 } }\n"
                          "typedef struct Vecs { Vec v[2]; } Vecs;\n"
                          "#define VECS1 (Vecs){ { { 1, 2 } } }\n",
                          &b);
    CHECK_EQ(bindings_test_macro(&b, "ANSWER", VALUE_INT)->value.i, 42);
    CHECK_EQ(bindings_test_decl(&b, DECL_MACRO, "ANSWER")->line, 8);
    // In source order, after the declarations before them.
    CHECK(bindings_test_find(&b, DECL_MACRO, "ANSWER") > bindings_test_find(&b, DECL_FUNCTION, "some_function"));
    CHECK_EQ(bindings_test_macro(&b, "HEXVAL", VALUE_UNSIGNED)->value.u, 255);
    CHECK_EQ(bindings_test_macro(&b, "NEGV", VALUE_INT)->value.i, -3);
    CHECK(bindings_test_macro(&b, "BIGV", VALUE_UNSIGNED)->value.u == 18446744073709551615ull);
    CHECK(bindings_test_macro(&b, "RATIO", VALUE_FLOAT64)->value.f == 0.5);
    CHECK(bindings_test_macro(&b, "PI", VALUE_FLOAT32)->value.f == (f64)3.14159265358979323846f);
    CHECK(bindings_test_macro(&b, "PI", VALUE_FLOAT32)->value.f == 3.1415927410125732);
    CHECK(bindings_test_macro(&b, "THIRD", VALUE_FLOAT32)->value.f == (f64)(1.0f / 3));
    CHECK_STR(bindings_test_macro(&b, "NAME", VALUE_STRING)->value.s, "rules");
    CHECK_STR(bindings_test_macro(&b, "CTRL", VALUE_STRING)->value.s, "a\x01");
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "ZERO")->skip_reason, "a string Rig's literals can't write");
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "WIDE")->skip_reason, "a string Rig's literals can't write");

    // (Pair_t){ 3 }: a literal of the typedef it's written with, one value.
    const C_Value *pair = &bindings_test_macro(&b, "PAIR", VALUE_LITERAL)->value;
    CHECK_EQ(pair->type_decl, bindings_test_find(&b, DECL_TYPEDEF, "Pair_t"));
    CHECK_EQ(pair->elements.count, 1);
    if (pair->elements.count == 1) {
        CHECK_EQ(pair->elements.data[0].kind, VALUE_INT);
        CHECK_EQ(pair->elements.data[0].i, 3);
    }
    // Nested: each field's {...} a literal of the field's type.
    const C_Value *nested = &bindings_test_macro(&b, "NESTED", VALUE_LITERAL)->value;
    CHECK_EQ(nested->type_decl, bindings_test_find(&b, DECL_TYPEDEF, "Rect"));
    CHECK_EQ(nested->elements.count, 2);
    if (nested->elements.count == 2) {
        const C_Value *max = &nested->elements.data[1];
        CHECK_EQ(max->kind, VALUE_LITERAL);
        CHECK_EQ(max->type_decl, bindings_test_find(&b, DECL_TYPEDEF, "Vec"));
        CHECK_EQ(max->elements.count, 2);
        if (max->elements.count == 2) {
            CHECK_EQ(max->elements.data[0].i, 3);
            CHECK_EQ(max->elements.data[1].i, 4);
        }
    }
    // Through CLITERAL(type) (type), as raylib's colours are.
    const C_Value *clit = &bindings_test_macro(&b, "CLIT", VALUE_LITERAL)->value;
    CHECK_EQ(clit->type_decl, bindings_test_find(&b, DECL_TYPEDEF, "Color"));
    CHECK_EQ(clit->elements.count, 4);
    // Each value as C converts it for its field, an unsigned char's
    // unsigned.
    if (clit->elements.count == 4) {
        CHECK_EQ(clit->elements.data[3].kind, VALUE_UNSIGNED);
        CHECK_EQ(clit->elements.data[3].u, 4);
    }
    // -1 for an unsigned char is 255, C's value.
    const C_Value *wraps = &bindings_test_macro(&b, "WRAPS", VALUE_LITERAL)->value;
    CHECK_EQ(wraps->elements.count, 4);
    if (wraps->elements.count == 4) CHECK_EQ(wraps->elements.data[0].u, 255);
    // An array field's {...}: a literal with no type of its own.
    const C_Value *row = &bindings_test_macro(&b, "ROW", VALUE_LITERAL)->value;
    CHECK_EQ(row->elements.count, 1);
    if (row->elements.count == 1) {
        CHECK_EQ(row->elements.data[0].kind, VALUE_LITERAL);
        CHECK_EQ(row->elements.data[0].type_decl, -1);
        CHECK_EQ(row->elements.data[0].elements.count, 3);
    }
    // Float fields, each a float's value.
    const C_Value *v2 = &bindings_test_macro(&b, "V2LIT", VALUE_LITERAL)->value;
    CHECK_EQ(v2->elements.count, 2);
    if (v2->elements.count == 2) {
        CHECK(v2->elements.data[0].kind == VALUE_FLOAT32 && v2->elements.data[0].f == 1.0);
        CHECK(v2->elements.data[1].kind == VALUE_FLOAT32 && v2->elements.data[1].f == 2.5);
    }
    // Written with the struct's tag: a literal of the struct itself.
    const C_Value *tag_literal = &bindings_test_macro(&b, "TAGLIT", VALUE_LITERAL)->value;
    CHECK_EQ(tag_literal->type_decl, bindings_test_find(&b, DECL_STRUCT, "Vec"));
    CHECK_EQ(tag_literal->elements.count, 2);
    // A designator, a brace left out, a struct with bit-fields (C stores
    // 1 of the 9 in its 3 bits), a union, fields that are a pointer, a
    // _Bool or an enum, which Rig writes otherwise than as C's numbers, and
    // an array, of numbers or of structs, given fewer elements than it has,
    // which C makes zero and Rig's array literal must give.
    const char *cant_hold[] = {"DESIG",   "ELIDED",  "BITLIT", "ULIT", "PTRLIT",
                               "BOOLLIT", "ENUMLIT", "ROW1",   "VECS1"};
    for (const char *name : cant_hold) {
        const Bind_Decl *m = bindings_test_decl(&b, DECL_MACRO, name);
        CHECK_STR(m->skip_reason, "a compound literal Rig's constants can't hold");
    }

    CHECK_EQ(bindings_test_macro(&b, "EXPR", VALUE_INT)->value.i, 84);
    CHECK_EQ(bindings_test_macro(&b, "ALIAS", VALUE_INT)->value.i, 42);
    CHECK_EQ(bindings_test_macro(&b, "ENUMV", VALUE_INT)->value.i, 1);
    // -0x80000000: C's 0x80000000 is an unsigned int, and so is its
    // negation.
    CHECK_EQ(bindings_test_macro(&b, "NEGHEX", VALUE_UNSIGNED)->value.u, 2147483648ull);
    // A type, a function, a pointer, an array's literal, which C
    // initializes no array with, a comma's two values, whose line doesn't
    // compile, the predefined macros and the builtin functions whose value
    // is where or when they're expanded, through another macro too, and
    // brackets that don't close.
    const char *not_constant[] = {"TYPEISH",     "FNNAME",      "PTR",         "ARRAY",   "COMMA",    "FILE_M",
                                  "LINE_M",      "DATE_M",      "TIME_M",      "COUNT_M", "VIA_LINE", "BLINE",
                                  "BCOL",        "BFILE",       "FILE_NAME_M", "BASE_FILE_M", "TIMESTAMP_M",
                                  "LEVEL_M",     "LP",          "LB",          "RB"};
    for (const char *name : not_constant) {
        const Bind_Decl *m = bindings_test_decl(&b, DECL_MACRO, name);
        CHECK_STR(m->skip_reason, "a macro that isn't a constant");
    }
    // The macros after an unclosed bracket, which clang's recovery from
    // that line swallows, are read again without it.
    CHECK_EQ(bindings_test_macro(&b, "AFTER_LP", VALUE_INT)->value.i, 1);
    CHECK_EQ(bindings_test_macro(&b, "AFTER_LB", VALUE_INT)->value.i, 2);
    CHECK_EQ(bindings_test_macro(&b, "AFTER_RB", VALUE_INT)->value.i, 3);
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "LD")->skip_reason, "'long double', which Rig has no type for");
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "EMPTY")->skip_reason, "an empty macro");
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "FL")->skip_reason, "a function-like macro");
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "CLITERAL")->skip_reason, "a function-like macro");

    // TWICE, defined, #undef'd and defined again after a declaration: one
    // macro, where first defined, with the value it has at the end.
    s64 twices = 0;
    for (s64 i = 0; i < b.decls.count; i++) twices += string_eq(b.decls.data[i].c_name, str("TWICE"));
    CHECK_EQ(twices, 1);
    CHECK_EQ(bindings_test_macro(&b, "TWICE", VALUE_INT)->value.i, 2);
    CHECK_EQ(bindings_test_decl(&b, DECL_MACRO, "TWICE")->line, 47);
    CHECK(bindings_test_find(&b, DECL_MACRO, "TWICE") < bindings_test_find(&b, DECL_FUNCTION, "after_twice"));
    // Its last definition decides what it is: empty, then 5, is 5; 5, then
    // function-like, is function-like.
    CHECK_EQ(bindings_test_macro(&b, "LATE", VALUE_INT)->value.i, 5);
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "LATE_FN")->skip_reason, "a function-like macro");
    arena_free(&a);
}

// More errors in the macro pass than clang's limit, 20, before a constant:
// clang goes on to its line.
TEST(read_macros_past_error_limit) {
    Arena a = arena_make();
    String text = {};
    for (s32 k = 1; k <= 25; k++) text = string_printf(&a, STR_FMT "#define T%d int\n", STR_ARG(text), k);
    text = string_printf(&a, STR_FMT "#define AFTER 5\n", STR_ARG(text));
    Bindings b = {};
    bindings_test_read_ok(&a, "error_limit", string_cstr(&a, text), &b);
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "T25")->skip_reason, "a macro that isn't a constant");
    CHECK_EQ(bindings_test_macro(&b, "AFTER", VALUE_INT)->value.i, 5);
    arena_free(&a);
}

// The user's -Wfatal-errors makes no fatal error of the macro pass's, which
// would hide the errors of the lines after it: COMMA's line, which doesn't
// compile, isn't taken for its first value, and AFTER is still read.
TEST(read_macros_with_fatal_errors) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "fatal_errors",
                          "#define TYPEISH int\n#define COMMA 1, 2\n#define AFTER 3\nint f(void);\n", &b,
                          "-Wfatal-errors");
    CHECK_STR(bindings_test_decl(&b, DECL_MACRO, "COMMA")->skip_reason, "a macro that isn't a constant");
    CHECK_EQ(bindings_test_macro(&b, "AFTER", VALUE_INT)->value.i, 3);
    arena_free(&a);
}

// The words after -- reach clang, in the header's reading and in the macro
// pass: WIDTH, which the header requires, gives AREA its value.
TEST(read_with_arguments) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "arguments",
                          "#ifndef WIDTH\n"
                          "#error no WIDTH\n"
                          "#endif\n"
                          "#define AREA (WIDTH * 2)\n"
                          "int f(void);\n",
                          &b, "-DWIDTH=3");
    CHECK_EQ(bindings_test_macro(&b, "AREA", VALUE_INT)->value.i, 6);
    arena_free(&a);
}

// The user's -Werror makes no error of the macro pass's own lines, each an
// unused variable: the macros keep their values.
TEST(read_macros_with_werror) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "werror", "#define A 1\n#define B 2.5\nint f(void);\n", &b, "-Wall", "-Werror");
    CHECK_EQ(bindings_test_macro(&b, "A", VALUE_INT)->value.i, 1);
    CHECK(bindings_test_macro(&b, "B", VALUE_FLOAT64)->value.f == 2.5);
    arena_free(&a);
}

// Whether the target passes records as System V does comes from clang's
// target, not the host: the host's own without --target, Linux's and
// Windows' with one, MinGW's and Cygwin's, whose triples clang normalises
// to -windows-gnu and -windows-cygnus, and UEFI's, which passes them as
// Windows' C does.
TEST(read_target_system_v) {
    Arena a = arena_make();
    Bindings b = {};
    const char *header = "struct S { int x; };\n";
    bindings_test_read_ok(&a, "target_host", header, &b);
    CHECK(b.system_v == (!HOST_IS_WINDOWS && !HOST_IS_MACOS));
    CHECK(b.aapcs64 == HOST_IS_MACOS);
    bindings_test_read_ok(&a, "target_macos", header, &b, "-nostdlibinc", "--target=arm64-apple-macos14.0");
    CHECK(!b.system_v);
    CHECK(b.aapcs64);
    bindings_test_read_ok(&a, "target_linux_arm64", header, &b, "-nostdlibinc", "--target=aarch64-linux-gnu");
    CHECK(!b.system_v);
    CHECK(b.aapcs64);
    bindings_test_read_ok(&a, "target_linux", header, &b, "-nostdlibinc", "--target=x86_64-pc-linux-gnu");
    CHECK(b.system_v);
    CHECK(!b.aapcs64);
    bindings_test_read_ok(&a, "target_windows", header, &b, "-nostdlibinc", "--target=x86_64-pc-windows-msvc");
    CHECK(!b.system_v);
    CHECK(!b.aapcs64);
    bindings_test_read_ok(&a, "target_mingw", header, &b, "-nostdlibinc", "--target=x86_64-w64-mingw32");
    CHECK(!b.system_v);
    bindings_test_read_ok(&a, "target_cygwin", header, &b, "-nostdlibinc", "--target=x86_64-pc-cygwin");
    CHECK(!b.system_v);
    bindings_test_read_ok(&a, "target_uefi", header, &b, "-nostdlibinc", "--target=x86_64-unknown-uefi");
    CHECK(!b.system_v);
    arena_free(&a);
}

// A system header's types are read only as a bound declaration needs
// them, after the header's own: FILE, only pointed at, its typedef and an
// incomplete record (bound as struct {}); struct tm, held by value, whole.
// The system header's functions aren't read. A compound literal of a system
// header's struct isn't a constant Rig's can hold, through a typedef of the
// header's too. Skipped without the platform's C headers.
TEST(read_system_types) {
    if (!bindings_test_c_headers()) return;
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "system",
                          "#include <stdio.h>\n"
                          "#include <time.h>\n"
                          "void f(FILE *file);\n"
                          "struct Clock { struct tm when; };\n"
                          "typedef struct tm Tm;\n"
                          "#define EPOCH (Tm){ 0 }\n"
                          "#define TM_LIT (struct tm){ 0 }\n",
                          &b);
    s32 f = bindings_test_find(&b, DECL_FUNCTION, "f");
    s32 clock = bindings_test_find(&b, DECL_STRUCT, "Clock");
    CHECK(f == 0 && clock == 1);
    CHECK_EQ(bindings_test_find(&b, DECL_MACRO, "TM_LIT"), 4);
    for (s64 i = 5; i < b.decls.count; i++) CHECK(b.decls.data[i].from_system);
    s32 file = bindings_test_find(&b, DECL_TYPEDEF, "FILE");
    CHECK(file > clock);
    if (file >= 0) {
        CHECK(b.decls.data[file].from_system);
        const Bind_Decl *record = bindings_test_named(&b, b.decls.data[file].type);
        CHECK(record->kind == DECL_STRUCT && record->from_system);
        CHECK_EQ(record->size, -2);
        CHECK_EQ(record->fields.count, 0);
    }
    const Bind_Decl *tm = bindings_test_named(&b, bindings_test_field(bindings_test_decl(&b, DECL_STRUCT, "Clock"),
                                                                      "when").type);
    CHECK(tm->from_system && tm->size > 0 && tm->fields.count >= 9);
    CHECK_STR(tm->c_name, "tm");
    CHECK_EQ(bindings_test_find(&b, DECL_FUNCTION, "printf"), -1);
    const char *system_literals[] = {"EPOCH", "TM_LIT"};
    for (const char *name : system_literals) {
        CHECK_STR(bindings_test_decl(&b, DECL_MACRO, name)->skip_reason,
                  "a compound literal Rig's constants can't hold");
    }
    arena_free(&a);
}

// A system header's function the header declares again is the header's:
// bound, where the header declares it, with its names. Skipped without the
// platform's C headers.
TEST(read_system_function_redeclared) {
    if (!bindings_test_c_headers()) return;
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "redeclared",
                          "#include <stdio.h>\n"
                          "int puts(const char *s);\n",
                          &b);
    const Bind_Decl *puts_decl = bindings_test_decl(&b, DECL_FUNCTION, "puts");
    CHECK(!puts_decl->from_system);
    CHECK(bindings_test_ends_with(puts_decl->file, "redeclared.h"));
    CHECK_EQ(puts_decl->line, 2);
    CHECK(puts_decl->type && puts_decl->type->params.count == 1);
    if (puts_decl->type && puts_decl->type->params.count == 1) CHECK_STR(puts_decl->type->params.data[0].name, "s");
    arena_free(&a);
}

// A system header's record needed whole only after the third pass's sweep
// has passed it is read by another sweep: Inner, made pointed at by f, is
// needed whole by Outer, which S's field makes after it; sys_t's record,
// pointed at through its typedef by g, by T's field.
TEST(read_system_record_needed_late) {
    Arena a = arena_make();
    String sys = path_join(&a, bindings_test_directory(&a), str("sys"));
    CHECK(os_make_directories(sys));
    CHECK(os_write_file(path_join(&a, sys, str("sys_nested.h")),
                        str("struct Inner { int x; };\nstruct Outer { struct Inner in; };\n"
                            "typedef struct { int a; } sys_t;\n")));
    Bindings b = {};
    bindings_test_read_ok(&a, "late",
                          "#include <sys_nested.h>\n"
                          "void f(struct Inner *p);\n"
                          "struct S { struct Outer o; };\n"
                          "void g(sys_t *p);\n"
                          "struct T { sys_t s; };\n",
                          &b, string_cstr(&a, string_printf(&a, "-isystem" STR_FMT, STR_ARG(sys))));
    const Bind_Decl *inner = bindings_test_decl(&b, DECL_STRUCT, "Inner");
    CHECK(inner->from_system);
    CHECK_EQ(inner->size, 4);
    CHECK_EQ(inner->fields.count, 1);
    if (inner->fields.count == 1) CHECK_STR(inner->fields.data[0].name, "x");
    CHECK_EQ(bindings_test_decl(&b, DECL_STRUCT, "Outer")->size, 4);
    const Bind_Decl *sys_t = bindings_test_named(&b, bindings_test_decl(&b, DECL_TYPEDEF, "sys_t")->type);
    CHECK(sys_t->from_system);
    CHECK_EQ(sys_t->size, 4);
    CHECK_EQ(sys_t->fields.count, 1);
    if (sys_t->fields.count == 1) CHECK_STR(sys_t->fields.data[0].name, "a");
    arena_free(&a);
}

// clang's errors, as it prints them, end the reading, and the message
// names the header as given; its warnings aren't among them. A command line
// clang refuses before reading anything has no errors, and a message of
// its own.
TEST(read_clang_error) {
    Arena a = arena_make();
    Bindings b = {};
    String clang_errors = {}, error = {};
    CHECK(!bindings_test_read(&a, "error",
                              "#warning a warning, which rig bindings doesn't print\n"
                              "#include \"missing.h\"\n"
                              "int f(void);\n",
                              &b, &clang_errors, &error));
    CHECK(clang_errors.count > 0 && clang_errors.data[clang_errors.count - 1] == '\n');
    CHECK(bindings_test_contains(clang_errors, "'missing.h' file not found"));
    CHECK(!bindings_test_contains(clang_errors, "warning"));
    String header = path_join(&a, bindings_test_directory(&a), str("error.h"));
    String expected =
        string_printf(&a, "clang couldn't read " STR_FMT " (above); no bindings were written", STR_ARG(header));
    CHECK_STR(error, string_cstr(&a, expected));

    CHECK(!bindings_test_read(&a, "refused", "int f(void);\n", &b, &clang_errors, &error, "-o"));
    CHECK_STR(clang_errors, "");
    header = path_join(&a, bindings_test_directory(&a), str("refused.h"));
    expected = string_printf(&a, "clang couldn't read " STR_FMT " with the arguments after --; no bindings were written",
                             STR_ARG(header));
    CHECK_STR(error, string_cstr(&a, expected));
    arena_free(&a);
}

// clang's own headers beside rig are enough for a header that includes
// only them, with no system header at all (-nostdlibinc), on both systems.
TEST(read_resource_headers_only) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "resource",
                          "#include <stdarg.h>\n"
                          "#include <stdbool.h>\n"
                          "#include <stddef.h>\n"
                          "bool ok_flag(bool flag);\n"
                          "int ok(bool flag, const char *format, ...);\n",
                          &b, "-nostdlibinc");
    const Bind_Decl *flag = bindings_test_decl(&b, DECL_FUNCTION, "ok_flag");
    CHECK(bindings_test_param(flag, 0) && bindings_test_param(flag, 0)->kind == C_BOOL);
    CHECK(flag->type->result->kind == C_BOOL);
    const Bind_Decl *ok = bindings_test_decl(&b, DECL_FUNCTION, "ok");
    CHECK(ok->type->variadic && ok->type->params.count == 2);
    arena_free(&a);
}

// Declarations and macros in the translation unit's order, an included
// header's in its #include's place, though libclang gives every macro, and
// every macro's expansion and #include, before the declarations; each
// declaration with its own file. A warning doesn't fail the reading.
TEST(read_source_order) {
    Arena a = arena_make();
    CHECK(os_write_file(path_join(&a, bindings_test_directory(&a), str("order_inner.h")),
                        str("#define INNER 2\nint inner(void);\n")));
    Bindings b = {};
    bindings_test_read_ok(&a, "order",
                          "#warning a warning, which rig bindings doesn't print\n"
                          "int zero(void);\n"
                          "#define FIRST 1\n"
                          "int before(void);\n"
                          "#define API\n"
                          "API int second(void);\n"
                          "#define MID 2\n"
                          "#include \"order_inner.h\"\n"
                          "#define LAST 3\n"
                          "int after(int x[MID]);\n",
                          &b);
    const char *order[] = {"zero", "FIRST", "before", "API", "second", "MID", "INNER", "inner", "LAST", "after"};
    CHECK_EQ(b.decls.count, 10);
    for (s64 i = 0; i < 10 && i < b.decls.count; i++) CHECK_STR(b.decls.data[i].c_name, order[i]);
    CHECK(bindings_test_ends_with(bindings_test_decl(&b, DECL_FUNCTION, "inner")->file, "order_inner.h"));
    CHECK(bindings_test_ends_with(bindings_test_decl(&b, DECL_FUNCTION, "before")->file, "order.h"));
    arena_free(&a);
}

// A function's symbol, as clang names it for the linker, for a Linux target
// and macOS's, on any host: an asm label's name, without the \1 clang marks
// it with; none for a function exported by its C name; and an overloadable
// function's, which clang mangles, each overload's, said mangled. macOS's C
// symbols start with a '_' that #foreign's string leaves out, and an asm
// label is the whole symbol, so one without it names a function Rig can't
// call, whatever its C name.
TEST(read_function_symbols) {
    struct Expected {
        const char *name, *linux_symbol, *macos_symbol;
        bool macos_unprefixed;
    };
    const Expected functions[] = {
        {"foo", "foo_v2", "", true},
        {"plain", "", "", false},
        {"same", "same", "", true},
        {"_lead", "", "", false},
        {"under", "_under_v2", "under_v2", false},
        {"bare", "_", "", true},
        {"renamed", "renamed_real", "", true},
    };
    const bool targets[] = {false, true};
    for (bool macos : targets) {
        Arena a = arena_make();
        Bindings b = {};
        bindings_test_read_ok(&a, "symbols",
                              "int foo(int x) __asm__(\"foo_v2\");\n"
                              "int plain(int x);\n"
                              "int same(void) __asm__(\"same\");\n"
                              "int _lead(int x);\n"
                              "int under(void) __asm__(\"_under_v2\");\n"
                              "int bare(void) __asm__(\"_\");\n"
                              "#pragma redefine_extname renamed renamed_real\n"
                              "int renamed(int x);\n"
                              "int __attribute__((overloadable)) over(int x);\n"
                              "int __attribute__((overloadable)) over(float x);\n",
                              &b, "-nostdlibinc",
                              macos ? "--target=arm64-apple-macos14.0" : "--target=x86_64-pc-linux-gnu");
        CHECK(b.symbol_prefix == macos);
        for (const Expected &e : functions) {
            const Bind_Decl *d = bindings_test_decl(&b, DECL_FUNCTION, e.name);
            CHECK_STR(d->symbol, macos ? e.macos_symbol : e.linux_symbol);
            CHECK(!d->mangled);
            CHECK(d->label_unprefixed == (macos && e.macos_unprefixed));
        }
        s32 overloads = 0;
        for (s64 i = 0; i < b.decls.count; i++) {
            const Bind_Decl *d = &b.decls.data[i];
            if (d->kind != DECL_FUNCTION || !string_eq(d->c_name, str("over"))) continue;
            overloads++;
            CHECK(d->mangled);
            CHECK(!d->label_unprefixed);
            CHECK_STR(d->symbol, "");
        }
        CHECK_EQ(overloads, 2);
        arena_free(&a);
    }
}

// A header found by quotes or through -I is the header's own whole, though
// it says #pragma clang system_header or #pragma GCC system_header, which
// makes clang treat the rest of it as a system header's: its declarations
// and macros are read, and bound, after the pragma too.
TEST(read_pragma_system_header) {
    Arena a = arena_make();
    String dir = bindings_test_directory(&a);
    CHECK(os_write_file(path_join(&a, dir, str("pragma_clang.h")),
                        str("int before_pragma(void);\n"
                            "#pragma clang system_header\n"
                            "int inner(void);\n"
                            "#define INNER 3\n"
                            "typedef struct In { int x; } In;\n")));
    CHECK(os_write_file(path_join(&a, dir, str("pragma_gcc.h")),
                        str("#pragma GCC system_header\nint gcc_inner(void);\n")));
    Bindings b = {};
    bindings_test_read_ok(&a, "pragma",
                          "#include \"pragma_clang.h\"\n"
                          "#include \"pragma_gcc.h\"\n"
                          "int top(In in);\n",
                          &b);
    const char *order[] = {"before_pragma", "inner", "INNER", "In", "In", "gcc_inner", "top"};
    CHECK_EQ(b.decls.count, 7);
    for (s64 i = 0; i < 7 && i < b.decls.count; i++) {
        CHECK_STR(b.decls.data[i].c_name, order[i]);
        CHECK(!b.decls.data[i].from_system);
    }
    CHECK_EQ(bindings_test_decl(&b, DECL_MACRO, "INNER")->value.i, 3);
    arena_free(&a);
}

// An enum of an integer type Rig has none for, C23's enum E : __int128,
// has that type as its integer, C_UNSUPPORTED, with C's spelling.
TEST(read_enum_unknown_integer) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_test_read_ok(&a, "enum_int128", "enum E : __int128 { A = 1 };\nvoid f(enum E e);\n", &b, "-std=c23");
    const Bind_Decl *e = bindings_test_decl(&b, DECL_ENUM, "E");
    CHECK(e->integer && e->integer->kind == C_UNSUPPORTED);
    if (e->integer) CHECK_STR(e->integer->spelling, "__int128");
    arena_free(&a);
}

// A skip reason's spelling of a type: each record with no name's place cut
// to its file's last name, whatever path clang was given, one with a ')'
// in it included; a spelling with none as it is.
TEST(reason_spelling_places) {
    Arena a = arena_make();
    Clang_Reader r = {};
    r.a = &a;
    const char *dir = HOST_IS_WINDOWS ? "C:\\Program Files (x86)\\inc\\" : "/opt/inc (x86)/";
    String spelling = string_printf(&a,
                                    "_Atomic(struct S::(unnamed at %st.h:1:20)) (*)(union (anonymous union at "
                                    "../u.h:3:4))",
                                    dir);
    CHECK_STR(clang_reason_spelling(&r, spelling),
              "_Atomic(struct S::(unnamed at t.h:1:20)) (*)(union (anonymous union at u.h:3:4))");
    CHECK_STR(clang_reason_spelling(&r, str("long double")), "long double");
    arena_free(&a);
}
