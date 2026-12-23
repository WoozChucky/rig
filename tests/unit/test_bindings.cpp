// test_bindings.cpp: rig bindings (spec 10.10, bindings.h): its command
// line, parsed alone, Preload's names, which --library's may not be, and
// libclang, loaded at run time from beside the running program (bin/,
// where build.bat and build.sh copy it) or refused with the system's
// reason, or as another version's, when it can't be used; then the
// translation of the C model to Rig, on models made by hand: names, skips,
// types and the file's text; the options file, read
// (bindings_read_options) and applied to hand-made models
// (bindings_apply_options); and the layout check (bindings_check_quiet):
// the text checked as Rig, the options file's types against their C
// types' sizes and kinds, and each struct's size, alignment and offsets
// against clang's. The files the tests write are under
// .build/tests/bindings_unit/.

#include "test.h"

// The words of a command line after "bindings", in a new array:
// bindings_test_words({"h.h", "-o", "o.rig"}).
template<s64 N>
static Array<String> bindings_test_words(const char *const (&list)[N]) {
    Array<String> out = {};
    for (s64 i = 0; i < N; i++) array_add(&out, str(list[i]));
    return out;
}

// bindings_parse_command of `list`, the array freed: whether it parsed, and
// the command in *command (its strings the words' own or the arena's).
template<s64 N>
static bool bindings_test_parse(Arena *a, const char *const (&list)[N], Bindings_Command *command) {
    Array<String> words = bindings_test_words(list);
    *command = {};
    bool ok = bindings_parse_command(a, words, command);
    array_free(&words);
    return ok;
}

// The clang arguments of `command`, each in [brackets], so a mismatch shows
// which.
static String bindings_test_clang_args(Arena *a, const Bindings_Command *command) {
    String all = string_printf(a, "");
    for (s64 i = 0; i < command->clang_args.count; i++) {
        all = string_printf(a, STR_FMT "[" STR_FMT "]", STR_ARG(all), STR_ARG(command->clang_args.data[i]));
    }
    return all;
}

// .build/tests/bindings_unit, made if needed, as an absolute path in the
// host's form, for the tests' files.
static String bindings_test_directory(Arena *a) {
    String relative = str(".build/tests/bindings_unit");
    CHECK(os_make_directories(relative));
    return path_absolute(a, os_current_directory(a), relative, HOST_IS_WINDOWS);
}

// The command line in any order: one header, -o, --library and an optional
// --options, then everything after the first -- for clang, verbatim and in
// order, words that are rig's options (-o) included. Every malformed form
// that spec 10.10 lists is false: the caller prints the usage, status 2.
TEST(bindings_command_line) {
    Arena a = arena_make();
    Bindings_Command c = {};
    CHECK(bindings_test_parse(&a, {"raylib.h", "-o", "raylib.rig", "--library", "raylib"}, &c));
    CHECK_STR(c.header, "raylib.h");
    CHECK_STR(c.output, "raylib.rig");
    CHECK_STR(c.library, "raylib");
    CHECK_STR(c.options, "");
    CHECK_EQ(c.clang_args.count, 0);

    // Any order, --options among them, and an empty clang list after --.
    CHECK(bindings_test_parse(&a, {"--library", "raylib", "--options", "o.txt", "-o", "raylib.rig", "raylib.h", "--"},
                              &c));
    CHECK_STR(c.header, "raylib.h");
    CHECK_STR(c.output, "raylib.rig");
    CHECK_STR(c.library, "raylib");
    CHECK_STR(c.options, "o.txt");
    CHECK_EQ(c.clang_args.count, 0);

    // After the first --, every word is clang's: a second --, -o and words
    // with spaces in them too.
    CHECK(bindings_test_parse(
        &a, {"raylib.h", "-o", "raylib.rig", "--library", "raylib", "--", "-DX", "-I", "a b", "-o", "x", "--"}, &c));
    CHECK_STR(c.output, "raylib.rig");
    CHECK_STR(bindings_test_clang_args(&a, &c), "[-DX][-I][a b][-o][x][--]");

    // The word after -o, --library or --options is its value, whatever it
    // is, as rig build's -o takes its name.
    CHECK(bindings_test_parse(&a, {"h.h", "-o", "--library", "--library", "-o"}, &c));
    CHECK_STR(c.output, "--library");
    CHECK_STR(c.library, "-o");

    // Malformed: no header, two headers, -o or --library missing,
    // repeated, without a value or with an empty one, --options repeated
    // or without a value, an unknown option before --.
    CHECK(!bindings_test_parse(&a, {"-o", "o.rig", "--library", "x"}, &c));
    CHECK(!bindings_test_parse(&a, {"a.h", "b.h", "-o", "o.rig", "--library", "x"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "--library", "x"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "-o", "p.rig", "--library", "x"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", "x", "--library", "y"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "--library", "x", "-o"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "", "--library", "x"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", ""}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", "x", "--options"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", "x", "--options", ""}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", "x", "--options", "a", "--options", "b"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", "x", "-DX"}, &c));
    CHECK(!bindings_test_parse(&a, {"h.h", "-o", "o.rig", "--library", "x", "-"}, &c));
    // The header is a word before --: one after it is clang's.
    CHECK(!bindings_test_parse(&a, {"-o", "o.rig", "--library", "x", "--", "h.h"}, &c));
    CHECK(!bindings_test_parse(&a, {"-o", "o.rig", "--", "--library", "x", "h.h"}, &c));
    arena_free(&a);
}

// libclang beside bin/unit-tests, where the build put it, loads, and every
// function of the table is found: clang_getClangVersion names the pinned
// release's version.
TEST(clang_api_loads) {
    Arena a = arena_make();
    Clang_Api api = {};
    String error = {};
    String path = libclang_path(&a);
    CHECK_STR(path_last_name(path, HOST_IS_WINDOWS), LIBCLANG_FILE);
    CHECK(clang_api_load(&a, path, &api, &error));
    CHECK_STR(error, "");
    if (api.clang_getClangVersion) {
        CXString version = api.clang_getClangVersion();
        const char *text = api.clang_getCString(version);
        CHECK(text && starts_with(text, "clang version " LLVM_VERSION_STRING));
        api.clang_disposeString(version);
    }
    // clang's own headers are beside it too, in clang/include.
    String resource_dir = clang_resource_dir(&a);
    CHECK_STR(path_last_name(resource_dir, HOST_IS_WINDOWS), "clang");
    CHECK(os_file_exists(path_join(&a, path_join(&a, resource_dir, str("include")), str("stdarg.h"))));
    arena_free(&a);
}

// A libclang that can't be loaded is said with the system's reason, which
// os_load_library gives, and how to get it back: a file that isn't there,
// and one that isn't a library (a text file named as libclang is). A
// library that is one but lacks a function of the table isn't the libclang
// rig bindings needs, and the first function it lacks is named.
TEST(clang_api_missing) {
    Arena a = arena_make();
    String dir = bindings_test_directory(&a);
    const char *script = HOST_IS_WINDOWS ? "build.bat" : "build.sh";

    String missing = path_join(&a, dir, str("missing-" LIBCLANG_FILE));
    os_remove_tree(missing);
    void *library = nullptr;
    String reason = {};
    CHECK(!os_load_library(&a, missing, &library, &reason));
    Clang_Api api = {};
    String error = {};
    CHECK(!clang_api_load(&a, missing, &api, &error));
    String expected = string_printf(&a,
                                    "rig bindings needs libclang, and " STR_FMT " can't be loaded: " STR_FMT
                                    "; rebuild Rig with %s, which puts it beside rig, or install Rig again",
                                    STR_ARG(missing), STR_ARG(reason), script);
    CHECK_STR(error, string_cstr(&a, expected));

    String text = path_join(&a, dir, str(LIBCLANG_FILE));
    CHECK(os_write_file(text, str("not a library\n")));
    CHECK(!os_load_library(&a, text, &library, &reason));
    CHECK(reason.count > 0);
    api = {};
    CHECK(!clang_api_load(&a, text, &api, &error));
    expected = string_printf(&a,
                             "rig bindings needs libclang, and " STR_FMT " can't be loaded: " STR_FMT
                             "; rebuild Rig with %s, which puts it beside rig, or install Rig again",
                             STR_ARG(text), STR_ARG(reason), script);
    CHECK_STR(error, string_cstr(&a, expected));

    // A library of the system's, which has none of clang's functions.
    String other = HOST_IS_WINDOWS ? path_join(&a, os_system_directory(&a), str("kernel32.dll"))
                   : HOST_IS_MACOS ? str("/usr/lib/libSystem.B.dylib")
                                   : str("libm.so.6");
    api = {};
    CHECK(!clang_api_load(&a, other, &api, &error));
    expected = string_printf(&a, STR_FMT " isn't the libclang %d rig bindings needs: it has no clang_getClangVersion",
                             STR_ARG(other), LLVM_VERSION_MAJOR);
    CHECK_STR(error, string_cstr(&a, expected));

    // A library with the table's first function alone, as test_interp.cpp
    // builds its libraries: the second, clang_getCString, is the one named,
    // so every function of the table is looked for, each by its own name.
    String partial = path_join(&a, dir, str("first-only"));
    os_remove_tree(partial);
    CHECK(os_make_directories(path_join(&a, partial, str("lib"))));
    CHECK(interp_test_build_library(&a, partial, "RIG_TEST_EXPORT int clang_getClangVersion(void) { return 0; }\n"));
    String first_only = interp_test_library_file(&a, partial, true);
    api = {};
    error = {};
    CHECK(!clang_api_load(&a, first_only, &api, &error));
    expected = string_printf(&a, STR_FMT " isn't the libclang %d rig bindings needs: it has no clang_getCString",
                             STR_ARG(first_only), LLVM_VERSION_MAJOR);
    CHECK_STR(error, string_cstr(&a, expected));
    CHECK(!api.clang_getClangVersion);  // the table is emptied, not left half filled
    arena_free(&a);
}

// A libclang is the one rig bindings needs when clang_getClangVersion's
// "clang version " is followed by the pinned LLVM's major version and a
// '.', a vendor's words before it or not; any other major version, or a
// text without one, is said, the text as it is.
TEST(clang_version_checked) {
    Arena a = arena_make();
    const char *major = BINDINGS_STRINGIZE(LLVM_VERSION_MAJOR);
    String path = str("/opt/rig/libclang.so");
    const char *fine[] = {"clang version %s.1.5 (https://github.com/llvm/llvm-project abc)",
                          "Ubuntu clang version %s.1.0 (1ubuntu1)", "clang version %s.0.0git"};
    for (const char *format : fine) {
        CHECK_STR(clang_version_problem(&a, path, string_printf(&a, format, major)), "");
    }
    const char *refused[] = {"Ubuntu clang version 21.1.8 (1ubuntu1)", "clang version %s1.1.0", "clang version 2.3",
                             "clang version %s", "LLVM %s.1.5"};
    for (const char *format : refused) {
        String version = string_printf(&a, format, major);
        String expected = string_printf(
            &a, "/opt/rig/libclang.so isn't the libclang %s rig bindings needs: it is " STR_FMT, major,
            STR_ARG(version));
        CHECK_STR(clang_version_problem(&a, path, version), string_cstr(&a, expected));
    }
    arena_free(&a);
}

// Preload's public names, read from beside bin/unit-tests as rig reads
// them: its structs, constants, globals and procedures, its __ helpers
// among them, each once.
TEST(preload_public_names_read) {
    Arena a = arena_make();
    Array<String> names = preload_public_names(&a);
    const char *expected[] = {"Allocator", "Any", "Context", "HEAP_ALLOCATOR", "Resizable_Array", "Type_Info",
                              "__malloc", "default_context"};
    for (const char *name : expected) {
        bool found = false;
        for (s64 i = 0; i < names.count; i++) found = found || string_eq(names[i], str(name));
        if (!found) fprintf(stderr, "  no %s among Preload's names\n", name);
        CHECK(found);
    }
    for (s64 i = 1; i < names.count; i++) CHECK(!string_eq(names[i - 1], names[i]));
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Translation to Rig (bindings_name, bindings_rig_type, bindings_text), on
// models made by hand, as bindings_read_header would make them from a
// header, without libclang: each test asserts the exact text.

static C_Type *bindings_model_type(Arena *a, C_Kind kind) {
    C_Type *t = arena_new<C_Type>(a);
    t->kind = kind;
    t->decl = -1;
    return t;
}

static C_Type *bindings_model_int(Arena *a, s32 size, bool is_signed, bool is_char = false) {
    C_Type *t = bindings_model_type(a, C_INT);
    t->size = size;
    t->is_signed = is_signed;
    t->is_char = is_char;
    return t;
}

static C_Type *bindings_model_float(Arena *a, s32 size) {
    C_Type *t = bindings_model_type(a, C_FLOAT);
    t->size = size;
    return t;
}

static C_Type *bindings_model_bool(Arena *a) {
    C_Type *t = bindings_model_type(a, C_BOOL);
    t->size = 1;
    return t;
}

// Plain char, signed on both systems.
static C_Type *bindings_model_char(Arena *a) {
    return bindings_model_int(a, 1, true, true);
}

static C_Type *bindings_model_pointer(Arena *a, C_Type *element) {
    C_Type *t = bindings_model_type(a, C_POINTER);
    t->element = element;
    return t;
}

static C_Type *bindings_model_array(Arena *a, C_Type *element, s64 count) {
    C_Type *t = bindings_model_type(a, C_ARRAY);
    t->element = element;
    t->count = count;
    return t;
}

static C_Type *bindings_model_named(Arena *a, s32 decl) {
    C_Type *t = bindings_model_type(a, C_NAMED);
    t->decl = decl;
    return t;
}

static C_Type *bindings_model_unsupported(Arena *a, const char *spelling) {
    C_Type *t = bindings_model_type(a, C_UNSUPPORTED);
    t->spelling = str(spelling);
    return t;
}

// A parameter of a hand-made C_FUNCTION: its C name, "" for none, and type.
struct Model_Param {
    const char *name;
    C_Type *type;
};

// A C_FUNCTION returning `result` (void when null), taking nothing or
// `params`, variadic when said.
static C_Type *bindings_model_function(Arena *a, C_Type *result, bool variadic) {
    C_Type *f = bindings_model_type(a, C_FUNCTION);
    f->result = result ? result : bindings_model_type(a, C_VOID);
    f->variadic = variadic;
    return f;
}
template<s64 N>
static C_Type *bindings_model_function(Arena *a, C_Type *result, bool variadic, const Model_Param (&params)[N]) {
    C_Type *f = bindings_model_function(a, result, variadic);
    for (s64 i = 0; i < N; i++) {
        C_Param p = {};
        p.name = str(params[i].name);
        p.type = params[i].type;
        array_add(&f->params, p);
    }
    return f;
}

// A new declaration of `kind` named `name` ("" for none), at the end of
// the model, as the reader makes one: a struct, union or enum a tag, a
// record incomplete until given a size, a function of C's calling
// convention. Returns its index.
static s32 bindings_model_decl(Bindings *b, Decl_Kind kind, const char *name) {
    Bind_Decl d = {};
    d.kind = kind;
    d.c_name = str(name);
    d.parent = -1;
    d.is_tag = kind == DECL_STRUCT || kind == DECL_UNION || kind == DECL_ENUM;
    d.size = d.align = -2;
    d.c_calling_convention = true;
    d.file = str("h.h");
    d.line = (s32)b->decls.count + 1;
    if (!b->header_name.count) b->header_name = str("h.h");
    array_add(&b->decls, d);
    return (s32)(b->decls.count - 1);
}

static s32 bindings_model_record(Bindings *b, Decl_Kind kind, const char *name, s64 size, s64 align) {
    s32 i = bindings_model_decl(b, kind, name);
    b->decls[i].size = size;
    b->decls[i].align = align;
    return i;
}

// A model type's size in bytes, as clang gives a field's: an integer's,
// _Bool's or float's own, a pointer's 8, an array's count times its
// element's, a typedef's type's, an enum's integer's, a struct's or union's
// (negative for one the model leaves incomplete); anything else's 0.
static s64 bindings_model_size(const Bindings *b, const C_Type *t) {
    while (t && t->kind == C_NAMED) {
        const Bind_Decl *d = &b->decls.data[t->decl];
        if (d->kind == DECL_STRUCT || d->kind == DECL_UNION) return d->size;
        t = d->kind == DECL_ENUM ? d->integer : d->type;
    }
    if (!t) return 0;
    switch (t->kind) {
    case C_BOOL:
    case C_INT:
    case C_FLOAT:
        return t->size;
    case C_POINTER:
        return 8;
    case C_ARRAY:
        return t->count * bindings_model_size(b, t->element);
    default:
        return 0;
    }
}

// A field of `record`, at `offset_bits`, a bit-field when `bit_width` isn't
// -1, of `size` bytes in C, or, for -1, its type's (bindings_model_size).
static void bindings_model_field(Bindings *b, s32 record, const char *name, C_Type *type, s64 offset_bits,
                                 s32 bit_width = -1, s64 size = -1) {
    C_Field f = {};
    f.name = str(name);
    f.type = type;
    f.offset_bits = offset_bits;
    f.bit_width = bit_width;
    f.size = size == -1 ? bindings_model_size(b, type) : size;
    array_add(&b->decls[record].fields, f);
}

static s32 bindings_model_typedef(Bindings *b, const char *name, C_Type *type) {
    s32 i = bindings_model_decl(b, DECL_TYPEDEF, name);
    b->decls[i].type = type;
    return i;
}

static s32 bindings_model_function_decl(Bindings *b, const char *name, C_Type *type) {
    s32 i = bindings_model_decl(b, DECL_FUNCTION, name);
    b->decls[i].type = type;
    return i;
}

// An enum of `integer`, its members named by `names`, each with its value
// read both ways, as clang gives them: the value cut to the integer type's
// width (a _Bool's one bit), then sign-extended, whatever its signedness,
// and zero-extended, so 200 in an unsigned char is -56 and 200, and
// 0x80000000 in an unsigned int -2147483648 and 2147483648.
template<s64 N>
static s32 bindings_model_enum(Bindings *b, const char *name, C_Type *integer, const char *const (&names)[N],
                               const s64 (&values)[N]) {
    s32 i = bindings_model_decl(b, DECL_ENUM, name);
    b->decls[i].integer = integer;
    s64 bits = integer->kind == C_BOOL ? 1 : integer->size * 8;
    u64 mask = bits < 64 ? (1ull << bits) - 1 : ~0ull;
    for (s64 k = 0; k < N; k++) {
        C_Enum_Member m = {};
        m.name = str(names[k]);
        m.unsigned_value = (u64)values[k] & mask;
        bool negative = bits < 64 && (m.unsigned_value >> (bits - 1)) & 1;
        m.value = (s64)(negative ? m.unsigned_value | ~mask : m.unsigned_value);
        array_add(&b->decls[i].members, m);
    }
    return i;
}

static s32 bindings_model_macro(Bindings *b, const char *name, C_Value_Kind kind) {
    s32 i = bindings_model_decl(b, DECL_MACRO, name);
    b->decls[i].value.kind = kind;
    b->decls[i].value.type_decl = -1;
    return i;
}

// The model named with --library `library`: a failure fails the test, its
// message printed.
static void bindings_model_name(Arena *a, Bindings *b, const char *library = "lib") {
    String error = {};
    bool named = bindings_name(a, b, str(library), preload_public_names(a), &error);
    if (!named) fprintf(stderr, "  " STR_FMT "\n", STR_ARG(error));
    CHECK(named);
}

// The model's text, written with --library lib, no options and no clang
// arguments.
static String bindings_model_text(Arena *a, const Bindings *b) {
    Bindings_Header h = {};
    h.library = str("lib");
    h.version = str("1.2.3");
    return bindings_text(a, b, &h);
}

// The model's text after its header comment and the blank line after it.
static String bindings_model_body(Arena *a, const Bindings *b) {
    String text = bindings_model_text(a, b);
    for (s64 i = 0; i + 1 < text.count; i++) {
        if (text.data[i] == '\n' && text.data[i + 1] == '\n') return string_slice(text, i + 2, text.count - i - 2);
    }
    return {};
}

// The lines of the header comment's skipped list, each "NAME: reason\n".
static String bindings_model_skipped(Arena *a, const Bindings *b) {
    String text = bindings_model_text(a, b);
    String marker = str("// skipped:\n");
    String out = string_printf(a, "%s", "");
    s64 at = -1;
    for (s64 i = 0; i + marker.count <= text.count && at < 0; i++) {
        if (string_eq(string_slice(text, i, marker.count), marker)) at = i + marker.count;
    }
    while (at >= 0 && at + 5 <= text.count && string_eq(string_slice(text, at, 5), str("//   "))) {
        s64 end = at;
        while (end < text.count && text.data[end] != '\n') end++;
        out = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(out), STR_ARG(string_slice(text, at + 5, end - at - 5)));
        at = end + 1;
    }
    return out;
}

// Spec 10.10's numbers; plain char as s8 alone (u8 when it's unsigned) and
// u8 as text; pointers and arrays of them; function pointers with their
// parameters' names and without, a pointer to one, an array of them, and
// one returning one; a header's aliases of function pointers, with names
// and without, and a variadic function; and a typedef of void, which is
// void.
TEST(rig_types) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    struct Case {
        C_Type *type;
        const char *rig;
    };
    Case cases[] = {
        {bindings_model_bool(&a), "bool"},
        {bindings_model_int(&a, 1, true), "s8"},
        {bindings_model_int(&a, 1, false), "u8"},
        {bindings_model_int(&a, 2, true), "s16"},
        {bindings_model_int(&a, 2, false), "u16"},
        {int_type, "s32"},
        {bindings_model_int(&a, 4, false), "u32"},
        {bindings_model_int(&a, 8, true), "s64"},
        {bindings_model_int(&a, 8, false), "u64"},
        {bindings_model_float(&a, 4), "float32"},
        {bindings_model_float(&a, 8), "float64"},
        {bindings_model_char(&a), "s8"},
        {bindings_model_pointer(&a, bindings_model_char(&a)), "*u8"},
        // Plain char under -funsigned-char.
        {bindings_model_int(&a, 1, false, true), "u8"},
        {bindings_model_pointer(&a, bindings_model_int(&a, 1, false, true)), "*u8"},
        {bindings_model_array(&a, bindings_model_char(&a), 8), "[8]u8"},
        {bindings_model_pointer(&a, bindings_model_pointer(&a, bindings_model_char(&a))), "**u8"},
        {bindings_model_pointer(&a, bindings_model_pointer(&a, bindings_model_type(&a, C_VOID))), "**void"},
        {bindings_model_array(&a, bindings_model_array(&a, int_type, 3), 2), "[2][3]s32"},
        {bindings_model_pointer(&a, bindings_model_array(&a, int_type, 4)), "*[4]s32"},
        {bindings_model_array(&a, int_type, 0), "[0]s32"},
    };
    for (const Case &c : cases) CHECK_STR(bindings_rig_type(&a, &b, c.type, false), c.rig);

    // Function pointers: their parameters' Rig names, which bindings_name
    // gives, written when every one has one.
    C_Type *text = bindings_model_pointer(&a, bindings_model_char(&a));
    C_Type *named = bindings_model_function(&a, bindings_model_bool(&a), false, {{"level", int_type}, {"text", text}});
    named->params[0].rig_name = str("level");
    named->params[1].rig_name = str("text");
    CHECK_STR(bindings_rig_type(&a, &b, bindings_model_pointer(&a, named), false),
              "(level: s32, text: *u8) -> bool #c_call");
    C_Type *unnamed = bindings_model_function(&a, nullptr, false, {{"", int_type}, {"", text}});
    CHECK_STR(bindings_rig_type(&a, &b, bindings_model_pointer(&a, unnamed), false), "(s32, *u8) #c_call");
    C_Type *int_to_int = bindings_model_function(&a, int_type, false, {{"", int_type}});
    CHECK_STR(bindings_rig_type(&a, &b, bindings_model_pointer(&a, bindings_model_pointer(&a, int_to_int)), false),
              "*((s32) -> s32 #c_call)");
    CHECK_STR(bindings_rig_type(&a, &b, bindings_model_array(&a, bindings_model_pointer(&a, int_to_int), 2), false),
              "[2]((s32) -> s32 #c_call)");
    C_Type *returns = bindings_model_function(&a, bindings_model_pointer(&a, int_to_int), false, {{"", int_type}});
    CHECK_STR(bindings_rig_type(&a, &b, bindings_model_pointer(&a, returns), false),
              "(s32) -> ((s32) -> s32 #c_call) #c_call");

    // A header's: a typedef of a function pointer whose parameters are all
    // named is written with them, one with an unnamed parameter is #type,
    // and so is one of a pointer to one or an array of them, whatever their
    // names; a variadic function takes .. last.
    Bindings h = {};
    s32 callback = bindings_model_typedef(
        &h, "Callback",
        bindings_model_pointer(&a, bindings_model_function(&a, bindings_model_bool(&a), false,
                                                           {{"level", int_type}, {"text", text}})));
    bindings_model_typedef(&h, "Bare",
                           bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false,
                                                                              {{"", int_type}, {"text", text}})));
    bindings_model_typedef(
        &h, "PP",
        bindings_model_pointer(&a, bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false, {{"", int_type}}))));
    bindings_model_typedef(
        &h, "Hooks",
        bindings_model_array(&a, bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false, {{"x", int_type}})),
                             2));
    bindings_model_function_decl(&h, "ok", bindings_model_function(&a, int_type, true,
                                                                   {{"flag", bindings_model_bool(&a)}, {"format", text}}));
    bindings_model_function_decl(
        &h, "set",
        bindings_model_function(&a, nullptr, false,
                                {{"cb", bindings_model_named(&a, callback)}, {"c", bindings_model_char(&a)}}));
    bindings_model_name(&a, &h);
    CHECK_STR(bindings_model_body(&a, &h), "Callback :: (level: s32, text: *u8) -> bool #c_call;\n"
                                           "Bare :: #type (s32, *u8) #c_call;\n"
                                           "PP :: #type *((s32) #c_call);\n"
                                           "Hooks :: #type [2]((x: s32) #c_call);\n"
                                           "ok :: (flag: bool, format: *u8, ..) -> s32 #foreign lib;\n"
                                           "set :: (cb: Callback, c: s8) #foreign lib;\n");

    // typedef void GLvoid; is void itself, as a typedef of it is: left out,
    // a pointer to it *void, a function or a function pointer returning it
    // returning nothing.
    Bindings v = {};
    s32 gl_void = bindings_model_typedef(&v, "GLvoid", bindings_model_type(&a, C_VOID));
    s32 my_void = bindings_model_typedef(&v, "MyVoid", bindings_model_named(&a, gl_void));
    C_Type *gl_void_pointer = bindings_model_pointer(&a, bindings_model_named(&a, gl_void));
    bindings_model_function_decl(
        &v, "p", bindings_model_function(&a, gl_void_pointer, false, {{"x", gl_void_pointer}}));
    bindings_model_function_decl(&v, "q",
                                 bindings_model_function(&a, bindings_model_named(&a, gl_void), false, {{"", int_type}}));
    C_Type *returns_void = bindings_model_function(&a, bindings_model_named(&a, my_void), false, {{"n", int_type}});
    bindings_model_function_decl(&v, "r",
                                 bindings_model_function(&a, bindings_model_named(&a, my_void), false,
                                                         {{"cb", bindings_model_pointer(&a, returns_void)}}));
    bindings_model_name(&a, &v);
    CHECK_STR(bindings_model_body(&a, &v), "p :: (x: *void) -> *void #foreign lib;\n"
                                           "q :: (arg1: s32) #foreign lib;\n"
                                           "r :: (cb: (n: s32) #c_call) #foreign lib;\n");
    CHECK_STR(bindings_model_skipped(&a, &v), "");
    arena_free(&a);
}

// Spec 10.10's enums: a type from their values, not from clang's 32-bit
// integer type, which differs between the systems: s32 when they all fit in
// int, u32 when one doesn't; any other size its type's own, a _Bool's u8.
// Each member is also an untyped constant, right after the enum; an enum
// with no name is its constants alone.
TEST(enum_type_rule) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_model_enum(&b, "A", bindings_model_int(&a, 4, false), {"A_X", "A_Y"}, {0, 5});
    bindings_model_enum(&b, "B", bindings_model_int(&a, 4, false), {"B_BIG"}, {0x80000000ll});
    bindings_model_enum(&b, "C", bindings_model_int(&a, 1, false), {"C_A", "C_B"}, {1, 200});
    bindings_model_enum(&b, "D", bindings_model_int(&a, 4, true), {"D_NEG"}, {-1});
    bindings_model_enum(&b, "E", bindings_model_int(&a, 8, true), {"E_WIDE"}, {-5000000000ll});
    // A _Bool's: its byte, true 1. Windows' int for a value from 0x80000000
    // up: wrapped, and it fits.
    bindings_model_enum(&b, "F", bindings_model_bool(&a), {"F_NO", "F_YES"}, {0, 1});
    bindings_model_enum(&b, "W", bindings_model_int(&a, 4, true), {"W_BIG", "W_ONE"}, {0x80000000ll, 1});
    bindings_model_enum(&b, "", bindings_model_int(&a, 4, false), {"LONELY"}, {7});
    s32 empty = bindings_model_decl(&b, DECL_ENUM, "Empty");
    b.decls[empty].integer = bindings_model_int(&a, 4, true);
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b), "A :: enum s32 {\n"
                                           "    A_X :: 0;\n"
                                           "    A_Y :: 5;\n"
                                           "}\n"
                                           "\n"
                                           "A_X :: 0;\n"
                                           "A_Y :: 5;\n"
                                           "\n"
                                           "B :: enum u32 {\n"
                                           "    B_BIG :: 2147483648;\n"
                                           "}\n"
                                           "\n"
                                           "B_BIG :: 2147483648;\n"
                                           "\n"
                                           "C :: enum u8 {\n"
                                           "    C_A :: 1;\n"
                                           "    C_B :: 200;\n"
                                           "}\n"
                                           "\n"
                                           "C_A :: 1;\n"
                                           "C_B :: 200;\n"
                                           "\n"
                                           "D :: enum s32 {\n"
                                           "    D_NEG :: -1;\n"
                                           "}\n"
                                           "\n"
                                           "D_NEG :: -1;\n"
                                           "\n"
                                           "E :: enum s64 {\n"
                                           "    E_WIDE :: -5000000000;\n"
                                           "}\n"
                                           "\n"
                                           "E_WIDE :: -5000000000;\n"
                                           "\n"
                                           "F :: enum u8 {\n"
                                           "    F_NO :: 0;\n"
                                           "    F_YES :: 1;\n"
                                           "}\n"
                                           "\n"
                                           "F_NO :: 0;\n"
                                           "F_YES :: 1;\n"
                                           "\n"
                                           "W :: enum s32 {\n"
                                           "    W_BIG :: -2147483648;\n"
                                           "    W_ONE :: 1;\n"
                                           "}\n"
                                           "\n"
                                           "W_BIG :: -2147483648;\n"
                                           "W_ONE :: 1;\n"
                                           "LONELY :: 7;\n"
                                           "Empty :: enum s32 {}\n");
    arena_free(&a);
}

// Spec 10.10's names: one Rig keeps for itself gets a trailing _, once at
// the top level, as many as make it unique among a struct's fields or a
// procedure's parameters, an unnamed parameter's argN among them; a
// procedure so renamed keeps its C name as its #foreign string; a typedef
// named as Rig's own type of its number is left out, its uses that type,
// and one naming another type is renamed.
TEST(names_reserved) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    bindings_model_function_decl(&b, "context",
                                 bindings_model_function(&a, int_type, false, {{"cast", int_type}, {"", int_type}}));
    s32 fields = bindings_model_record(&b, DECL_STRUCT, "Fields", 12, 4);
    bindings_model_field(&b, fields, "context", int_type, 0);
    bindings_model_field(&b, fields, "context_", int_type, 32);
    bindings_model_field(&b, fields, "string", int_type, 64);
    bindings_model_typedef(&b, "string", int_type);
    bindings_model_typedef(&b, "u8", int_type);
    bindings_model_decl(&b, DECL_STRUCT, "Any");
    bindings_model_decl(&b, DECL_STRUCT, "Context");
    s32 os = bindings_model_macro(&b, "OS", VALUE_INT);
    b.decls[os].value.i = 1;
    bindings_model_function_decl(&b, "array_add", bindings_model_function(&a, nullptr, false));
    s32 size_of = bindings_model_macro(&b, "size_of", VALUE_INT);
    b.decls[size_of].value.i = 2;
    bindings_model_function_decl(&b, "type_info",
                                 bindings_model_function(&a, nullptr, false, {{"arg2", int_type}, {"", int_type}}));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b),
              "context_ :: (cast_: s32, arg2: s32) -> s32 #foreign lib \"context\";\n"
              "\n"
              "Fields :: struct {\n"
              "    context__: s32;\n"
              "    context_: s32;\n"
              "    string_: s32;\n"
              "}\n"
              "\n"
              "string_ :: s32;\n"
              "u8_ :: s32;\n"
              "Any_ :: struct {}\n"
              "Context_ :: struct {}\n"
              "OS_ :: 1;\n"
              "array_add_ :: () #foreign lib \"array_add\";\n"
              "size_of_ :: 2;\n"
              "type_info_ :: (arg2: s32, arg2_: s32) #foreign lib \"type_info\";\n");
    CHECK(rig_name_reserved(str("cast"), nullptr));
    CHECK(rig_name_reserved(str("float"), nullptr));
    CHECK(rig_name_reserved(str("Operating_System"), nullptr));
    CHECK(rig_name_reserved(str("type_info"), nullptr));
    CHECK(!rig_name_reserved(str("Vector2"), nullptr));

    // typedef unsigned char u8; is u8 itself: left out, its uses u8.
    Bindings own = {};
    s32 u8_typedef = bindings_model_typedef(&own, "u8", bindings_model_int(&a, 1, false));
    bindings_model_function_decl(&own, "f", bindings_model_function(&a, nullptr, false,
                                                                    {{"x", bindings_model_named(&a, u8_typedef)}}));
    bindings_model_name(&a, &own);
    CHECK_STR(bindings_model_body(&a, &own), "f :: (x: u8) #foreign lib;\n");
    CHECK_STR(bindings_model_skipped(&a, &own), "");

    // typedef struct context context; whose tag a declaration uses: the
    // typedef names its own record, context_, and is left out, as it is
    // when the name is Rig's to keep; so does typedef enum string string;.
    // An enum's member main is main_, in the enum and as its constant, as
    // a struct main is main_.
    Bindings tag = {};
    s32 context = bindings_model_record(&tag, DECL_STRUCT, "context", 4, 4);
    bindings_model_field(&tag, context, "a", int_type, 0);
    bindings_model_function_decl(&tag, "ctx_free",
                                 bindings_model_function(&a, nullptr, false,
                                                         {{"c", bindings_model_pointer(&a, bindings_model_named(&a, context))}}));
    s32 context_typedef = bindings_model_typedef(&tag, "context", bindings_model_named(&a, context));
    bindings_model_function_decl(
        &tag, "ctx_use",
        bindings_model_function(&a, nullptr, false,
                                {{"c", bindings_model_pointer(&a, bindings_model_named(&a, context_typedef))}}));
    s32 big_context = bindings_model_decl(&tag, DECL_STRUCT, "Context");
    bindings_model_function_decl(
        &tag, "f", bindings_model_function(&a, nullptr, false,
                                           {{"c", bindings_model_pointer(&a, bindings_model_named(&a, big_context))}}));
    bindings_model_typedef(&tag, "Context", bindings_model_named(&a, big_context));
    s32 string_enum = bindings_model_enum(&tag, "string", int_type, {"S_A"}, {0});
    bindings_model_typedef(&tag, "string", bindings_model_named(&a, string_enum));
    bindings_model_function_decl(&tag, "g",
                                 bindings_model_function(&a, nullptr, false, {{"s", bindings_model_named(&a, string_enum)}}));
    bindings_model_enum(&tag, "Entry", int_type, {"main", "other"}, {0, 1});
    bindings_model_name(&a, &tag);
    CHECK_STR(bindings_model_body(&a, &tag), "context_ :: struct {\n"
                                             "    a: s32;\n"
                                             "}\n"
                                             "\n"
                                             "ctx_free :: (c: *context_) #foreign lib;\n"
                                             "ctx_use :: (c: *context_) #foreign lib;\n"
                                             "Context_ :: struct {}\n"
                                             "f :: (c: *Context_) #foreign lib;\n"
                                             "\n"
                                             "string_ :: enum s32 {\n"
                                             "    S_A :: 0;\n"
                                             "}\n"
                                             "\n"
                                             "S_A :: 0;\n"
                                             "g :: (s: string_) #foreign lib;\n"
                                             "\n"
                                             "Entry :: enum s32 {\n"
                                             "    main_ :: 0;\n"
                                             "    other :: 1;\n"
                                             "}\n"
                                             "\n"
                                             "main_ :: 0;\n"
                                             "other :: 1;\n");
    CHECK_STR(bindings_model_skipped(&a, &tag), "");
    Bindings main_struct = {};
    bindings_model_decl(&main_struct, DECL_STRUCT, "main");
    bindings_model_name(&a, &main_struct);
    CHECK_STR(bindings_model_body(&a, &main_struct), "main_ :: struct {}\n");
    arena_free(&a);
}

// Names that collide (spec 10.10): a tag and a function of one name; a
// reserved name renamed onto one the header has; --library's name declared
// by the header.
TEST(names_collide) {
    Arena a = arena_make();
    C_Type *int_type = bindings_model_int(&a, 4, true);
    Bindings b = {};
    s32 stat = bindings_model_record(&b, DECL_STRUCT, "stat", 4, 4);
    bindings_model_field(&b, stat, "st_size", int_type, 0);
    bindings_model_function_decl(
        &b, "stat",
        bindings_model_function(&a, int_type, false,
                                {{"path", bindings_model_pointer(&a, bindings_model_char(&a))},
                                 {"buf", bindings_model_pointer(&a, bindings_model_named(&a, stat))}}));
    String error = {};
    CHECK(!bindings_name(&a, &b, str("lib"), preload_public_names(&a), &error));
    CHECK_STR(error, "h.h's 'stat' (a struct) and 'stat' (a function) would both be 'stat' in Rig; rename one with "
                     "the options file, as in rename struct stat stat_t");

    Bindings c = {};
    bindings_model_function_decl(&c, "context", bindings_model_function(&a, nullptr, false));
    bindings_model_function_decl(&c, "context_", bindings_model_function(&a, nullptr, false));
    error = {};
    CHECK(!bindings_name(&a, &c, str("lib"), preload_public_names(&a), &error));
    CHECK_STR(error, "h.h's 'context' (a function) and 'context_' (a function) would both be 'context_' in Rig; "
                     "rename one with the options file, as in rename context context_t");

    // A member first and a struct of its name after: the rename said is
    // the struct's, by its tag, since one without a tag would rename both.
    Bindings m = {};
    bindings_model_enum(&m, "Kind", int_type, {"Color", "Other"}, {1, 2});
    s32 color = bindings_model_record(&m, DECL_STRUCT, "Color", 4, 4);
    bindings_model_field(&m, color, "r", int_type, 0);
    error = {};
    CHECK(!bindings_name(&a, &m, str("lib"), preload_public_names(&a), &error));
    CHECK_STR(error, "h.h's 'Color' (an enum member) and 'Color' (a struct) would both be 'Color' in Rig; rename one "
                     "with the options file, as in rename struct Color Color_t");

    // A macro defined as a member's own name (#define PROTO_IP PROTO_IP),
    // its value the member's, is left out, said nowhere, signed or not; one
    // of another value is the header's own and collides.
    Bindings same = {};
    bindings_model_enum(&same, "Proto", int_type, {"PROTO_IP", "PROTO_TCP"}, {0, 6});
    s32 ip = bindings_model_macro(&same, "PROTO_IP", VALUE_INT);
    same.decls[ip].value.i = 0;
    bindings_model_enum(&same, "Big", bindings_model_int(&a, 4, false), {"BIG"}, {0xFFFFFFFF});
    s32 big = bindings_model_macro(&same, "BIG", VALUE_UNSIGNED);
    same.decls[big].value.u = 0xFFFFFFFF;
    bindings_model_name(&a, &same);
    CHECK_STR(bindings_model_body(&a, &same), "Proto :: enum s32 {\n"
                                              "    PROTO_IP :: 0;\n"
                                              "    PROTO_TCP :: 6;\n"
                                              "}\n"
                                              "\n"
                                              "PROTO_IP :: 0;\n"
                                              "PROTO_TCP :: 6;\n"
                                              "\n"
                                              "Big :: enum u32 {\n"
                                              "    BIG :: 4294967295;\n"
                                              "}\n"
                                              "\n"
                                              "BIG :: 4294967295;\n");
    CHECK_STR(bindings_model_skipped(&a, &same), "");
    Bindings other = {};
    bindings_model_enum(&other, "Proto", int_type, {"PROTO_IP"}, {0});
    s32 two = bindings_model_macro(&other, "PROTO_IP", VALUE_INT);
    other.decls[two].value.i = 2;
    error = {};
    CHECK(!bindings_name(&a, &other, str("lib"), preload_public_names(&a), &error));
    CHECK_STR(error, "h.h's 'PROTO_IP' (an enum member) and 'PROTO_IP' (a macro) would both be 'PROTO_IP' in Rig; "
                     "rename one with the options file, as in rename PROTO_IP PROTO_IP_t");

    Bindings v = {};
    s32 vector2 = bindings_model_record(&v, DECL_STRUCT, "Vector2", 8, 4);
    bindings_model_field(&v, vector2, "x", bindings_model_float(&a, 4), 0);
    bindings_model_field(&v, vector2, "y", bindings_model_float(&a, 4), 32);
    error = {};
    CHECK(!bindings_name(&a, &v, str("Vector2"), preload_public_names(&a), &error));
    CHECK_STR(error, "--library Vector2 names h.h's 'Vector2' too; choose another library name");
    arena_free(&a);
}

// Spec 10.10's structs: one named by one typedef only takes its name; one
// whose tag a declaration names keeps it, the typedef an alias; a record
// named only by a field is named after its struct and the field, written
// right after it; anonymous members are written in their record; an
// incomplete union is struct {}.
TEST(record_naming) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    s32 pair = bindings_model_record(&b, DECL_STRUCT, "Pair_s", 4, 4);
    bindings_model_field(&b, pair, "a", int_type, 0);
    s32 pair_t = bindings_model_typedef(&b, "Pair_t", bindings_model_named(&a, pair));
    s32 kept = bindings_model_record(&b, DECL_STRUCT, "Kept_s", 4, 4);
    bindings_model_field(&b, kept, "a", int_type, 0);
    bindings_model_typedef(&b, "Kept_t", bindings_model_named(&a, kept));
    bindings_model_function_decl(
        &b, "use_kept",
        bindings_model_function(&a, nullptr, false, {{"k", bindings_model_pointer(&a, bindings_model_named(&a, kept))}}));
    s32 anon = bindings_model_record(&b, DECL_STRUCT, "Anon", 16, 4);
    s32 either = bindings_model_record(&b, DECL_UNION, "", 4, 4);
    b.decls[either].anonymous_member = true;
    bindings_model_field(&b, either, "i", int_type, 0);
    bindings_model_field(&b, either, "f", bindings_model_float(&a, 4), 0);
    s32 halves = bindings_model_record(&b, DECL_STRUCT, "", 4, 2);
    b.decls[halves].anonymous_member = true;
    bindings_model_field(&b, halves, "lo", bindings_model_int(&a, 2, true), 0);
    bindings_model_field(&b, halves, "hi", bindings_model_int(&a, 2, true), 16);
    s32 pos = bindings_model_record(&b, DECL_STRUCT, "", 4, 4);
    b.decls[pos].parent = anon;
    b.decls[pos].parent_field = str("pos");
    bindings_model_field(&b, pos, "x", int_type, 0);
    bindings_model_field(&b, anon, "kind", int_type, 0);
    bindings_model_field(&b, anon, "", bindings_model_named(&a, either), 32);
    bindings_model_field(&b, anon, "", bindings_model_named(&a, halves), 64);
    bindings_model_field(&b, anon, "pos", bindings_model_named(&a, pos), 96);
    bindings_model_typedef(&b, "Anon", bindings_model_named(&a, anon));
    s32 u = bindings_model_decl(&b, DECL_UNION, "U");
    bindings_model_function_decl(
        &b, "use",
        bindings_model_function(&a, nullptr, false,
                                {{"p", bindings_model_pointer(&a, bindings_model_named(&a, pair_t))},
                                 {"u", bindings_model_pointer(&a, bindings_model_named(&a, u))}}));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b), "Pair_t :: struct {\n"
                                           "    a: s32;\n"
                                           "}\n"
                                           "\n"
                                           "Kept_s :: struct {\n"
                                           "    a: s32;\n"
                                           "}\n"
                                           "\n"
                                           "Kept_t :: Kept_s;\n"
                                           "use_kept :: (k: *Kept_s) #foreign lib;\n"
                                           "\n"
                                           "Anon :: struct {\n"
                                           "    kind: s32;\n"
                                           "    union {\n"
                                           "        i: s32;\n"
                                           "        f: float32;\n"
                                           "    };\n"
                                           "    struct {\n"
                                           "        lo: s16;\n"
                                           "        hi: s16;\n"
                                           "    };\n"
                                           "    pos: Anon_pos;\n"
                                           "}\n"
                                           "\n"
                                           "Anon_pos :: struct {\n"
                                           "    x: s32;\n"
                                           "}\n"
                                           "\n"
                                           "U :: struct {}\n"
                                           "use :: (p: *Pair_t, u: *U) #foreign lib;\n");
    CHECK_STR(bindings_model_skipped(&a, &b), "");
    arena_free(&a);
}

// Runs of unnamed bit-fields in C's layouts (clang's for Linux, but
// Only64Ms, Windows'), which the run rule lays out as C aligns them (spec
// 10.10): System V's C doesn't align a struct by its unnamed bit-fields,
// nor Microsoft's a union by any of its bit-fields, so Only64, ThenShort's
// run and EitherByte's are no wider than the record's alignment; AfterInt's
// unnamed long long : 64, which would straddle its unit after x, is at byte
// 8, and ZeroWidth's and ZeroEnd's int : 0 at byte 4, so each run starts
// where the field before it ends and keeps C's padding; ShortGap's long
// long : 64, at byte 8, so its run from s's end, byte 2, is [7]u16, where
// its u32 from byte 8 would not fit; ZeroThenInt's int : 0 leaves none that
// x's own alignment doesn't, nor EndZero's that its struct's doesn't, nor
// ZeroThenFour's that its struct Four's doesn't, nor ZeroThenFloat's,
// ZeroThenPointer's long long : 0, ZeroThenTypedef's or ZeroThenEnum's that
// its float's, pointer's, typedef's int's or enum's alignment doesn't,
// while LongZero's, before a char array that C puts at byte 12, keeps the 3
// bytes after c, though the struct is aligned to 8. HeldLow's anonymous
// member, aligned to 1 in C but 8 by HeldLow, kept its long long : 64 in a
// [1]u64 before #283: a run in an anonymous member that C aligns less than
// the struct holding it is the one kind of binding written before then that
// the rule changes, by its cap, as here, or by where it starts, as for
// HeldGap's, [1]u64 before, and HeldZero's, which had no field; its layout
// the same, as the holder aligns the member.
static void bindings_model_unnamed_runs(Arena *a, Bindings *b) {
    C_Type *char_type = bindings_model_char(a), *int_type = bindings_model_int(a, 4, true);
    C_Type *short_type = bindings_model_int(a, 2, true), *long_type = bindings_model_int(a, 8, true);
    s32 only = bindings_model_record(b, DECL_STRUCT, "Only64", 8, 1);
    bindings_model_field(b, only, "", long_type, 0, 64);
    s32 only_ms = bindings_model_record(b, DECL_STRUCT, "Only64Ms", 8, 8);
    bindings_model_field(b, only_ms, "", long_type, 0, 64);
    s32 then_short = bindings_model_record(b, DECL_STRUCT, "ThenShort", 16, 2);
    bindings_model_field(b, then_short, "", long_type, 0, 64);
    bindings_model_field(b, then_short, "on", short_type, 64, 16);
    bindings_model_field(b, then_short, "", short_type, 80, 16);
    bindings_model_field(b, then_short, "", int_type, 96, 32);
    s32 after_int = bindings_model_record(b, DECL_STRUCT, "AfterInt", 16, 4);
    bindings_model_field(b, after_int, "x", int_type, 0);
    bindings_model_field(b, after_int, "", long_type, 64, 64);
    s32 zero_width = bindings_model_record(b, DECL_STRUCT, "ZeroWidth", 5, 1);
    bindings_model_field(b, zero_width, "c", char_type, 0);
    bindings_model_field(b, zero_width, "", int_type, 32, 0);
    bindings_model_field(b, zero_width, "d", char_type, 32);
    s32 zero_end = bindings_model_record(b, DECL_STRUCT, "ZeroEnd", 4, 1);
    bindings_model_field(b, zero_end, "c", char_type, 0);
    bindings_model_field(b, zero_end, "", int_type, 32, 0);
    s32 zero_then_int = bindings_model_record(b, DECL_STRUCT, "ZeroThenInt", 8, 4);
    bindings_model_field(b, zero_then_int, "c", char_type, 0);
    bindings_model_field(b, zero_then_int, "", int_type, 32, 0);
    bindings_model_field(b, zero_then_int, "x", int_type, 32);
    s32 short_gap = bindings_model_record(b, DECL_STRUCT, "ShortGap", 20, 4);
    bindings_model_field(b, short_gap, "s", short_type, 0);
    bindings_model_field(b, short_gap, "", long_type, 64, 64);
    bindings_model_field(b, short_gap, "y", int_type, 128);
    s32 end_zero = bindings_model_record(b, DECL_STRUCT, "EndZero", 8, 4);
    bindings_model_field(b, end_zero, "x", int_type, 0);
    bindings_model_field(b, end_zero, "c", char_type, 32);
    bindings_model_field(b, end_zero, "", int_type, 64, 0);
    s32 four = bindings_model_record(b, DECL_STRUCT, "Four", 4, 4);
    bindings_model_field(b, four, "i", int_type, 0);
    s32 zero_then_four = bindings_model_record(b, DECL_STRUCT, "ZeroThenFour", 8, 4);
    bindings_model_field(b, zero_then_four, "c", char_type, 0);
    bindings_model_field(b, zero_then_four, "", int_type, 32, 0);
    bindings_model_field(b, zero_then_four, "t", bindings_model_named(a, four), 32);
    s32 long_zero = bindings_model_record(b, DECL_STRUCT, "LongZero", 16, 8);
    bindings_model_field(b, long_zero, "y", long_type, 0);
    bindings_model_field(b, long_zero, "c", char_type, 64);
    bindings_model_field(b, long_zero, "", int_type, 96, 0);
    bindings_model_field(b, long_zero, "d", bindings_model_array(a, char_type, 2), 96);
    s32 zint = bindings_model_typedef(b, "zint", int_type);
    s32 mode = bindings_model_enum(b, "Mode", bindings_model_int(a, 4, false), {"MODE_A"}, {0});
    s32 zero_then_float = bindings_model_record(b, DECL_STRUCT, "ZeroThenFloat", 8, 4);
    bindings_model_field(b, zero_then_float, "c", char_type, 0);
    bindings_model_field(b, zero_then_float, "", int_type, 32, 0);
    bindings_model_field(b, zero_then_float, "f", bindings_model_float(a, 4), 32);
    s32 zero_then_pointer = bindings_model_record(b, DECL_STRUCT, "ZeroThenPointer", 16, 8);
    bindings_model_field(b, zero_then_pointer, "c", char_type, 0);
    bindings_model_field(b, zero_then_pointer, "", long_type, 64, 0);
    bindings_model_field(b, zero_then_pointer, "p", bindings_model_pointer(a, bindings_model_type(a, C_VOID)), 64);
    s32 zero_then_typedef = bindings_model_record(b, DECL_STRUCT, "ZeroThenTypedef", 8, 4);
    bindings_model_field(b, zero_then_typedef, "c", char_type, 0);
    bindings_model_field(b, zero_then_typedef, "", int_type, 32, 0);
    bindings_model_field(b, zero_then_typedef, "t", bindings_model_named(a, zint), 32);
    s32 zero_then_enum = bindings_model_record(b, DECL_STRUCT, "ZeroThenEnum", 8, 4);
    bindings_model_field(b, zero_then_enum, "c", char_type, 0);
    bindings_model_field(b, zero_then_enum, "", int_type, 32, 0);
    bindings_model_field(b, zero_then_enum, "m", bindings_model_named(a, mode), 32);
    s32 either_byte = bindings_model_record(b, DECL_UNION, "EitherByte", 8, 1);
    bindings_model_field(b, either_byte, "", long_type, 0, 64);
    bindings_model_field(b, either_byte, "c", char_type, 0);
    s32 held_low = bindings_model_record(b, DECL_STRUCT, "HeldLow", 16, 8);
    s32 low = bindings_model_record(b, DECL_STRUCT, "", 8, 1);
    b->decls[low].anonymous_member = true;
    bindings_model_field(b, low, "", long_type, 0, 64);
    bindings_model_field(b, held_low, "d", bindings_model_float(a, 8), 0);
    bindings_model_field(b, held_low, "", bindings_model_named(a, low), 64);
    s32 held_gap = bindings_model_record(b, DECL_STRUCT, "HeldGap", 24, 8);
    s32 gap = bindings_model_record(b, DECL_STRUCT, "", 16, 4);
    b->decls[gap].anonymous_member = true;
    bindings_model_field(b, gap, "x", int_type, 0);
    bindings_model_field(b, gap, "", long_type, 64, 64);
    bindings_model_field(b, held_gap, "y", long_type, 0);
    bindings_model_field(b, held_gap, "", bindings_model_named(a, gap), 64);
    s32 held_zero = bindings_model_record(b, DECL_STRUCT, "HeldZero", 8, 4);
    s32 zero = bindings_model_record(b, DECL_STRUCT, "", 4, 1);
    b->decls[zero].anonymous_member = true;
    bindings_model_field(b, zero, "c", char_type, 0);
    bindings_model_field(b, zero, "", int_type, 32, 0);
    bindings_model_field(b, held_zero, "y", int_type, 0);
    bindings_model_field(b, held_zero, "", bindings_model_named(a, zero), 32);
}

// Runs whose later bit-field's type is wider than the first's, in C's
// layouts (clang's for Linux, but those named Ms, Windows'), whose elements
// the widest of their bit-fields' types bounds (spec 10.10): CharInt's
// unsigned char a : 1 and int b : 3 share an int on Linux, [1]u32, where
// Microsoft's C puts b in an int of its own at byte 4, [2]u32; ShortLongMs'
// unnamed long long : 64 makes it [2]u64 on Windows. A : 0's type counts
// too, since Microsoft's C ends a unit of it there, which aligns the
// struct: CharZeroIntMs' int : 0 after a char a : 1 makes its run [1]u32,
// and CharZeroLongMs' and ZeroLongMs' long long : 0, before a char b or a
// char b : 1 at byte 8, [1]u64 and [2]u64, where a's char would make them
// [4]u8, [8]u8 and [16]u8, aligned to 1. IntCharInt's run was [4]u8 before
// #283, bounded by a's char: its layout is the same, only the element a
// program indexes is wider.
static void bindings_model_widest_runs(Arena *a, Bindings *b) {
    C_Type *byte_type = bindings_model_int(a, 1, false), *int_type = bindings_model_int(a, 4, true);
    C_Type *short_type = bindings_model_int(a, 2, true), *long_type = bindings_model_int(a, 8, true);
    C_Type *char_type = bindings_model_char(a);
    s32 char_int = bindings_model_record(b, DECL_STRUCT, "CharInt", 4, 4);
    bindings_model_field(b, char_int, "a", byte_type, 0, 1);
    bindings_model_field(b, char_int, "b", int_type, 1, 3);
    s32 char_int_ms = bindings_model_record(b, DECL_STRUCT, "CharIntMs", 8, 4);
    bindings_model_field(b, char_int_ms, "a", byte_type, 0, 1);
    bindings_model_field(b, char_int_ms, "b", int_type, 32, 3);
    s32 short_long_ms = bindings_model_record(b, DECL_STRUCT, "ShortLongMs", 16, 8);
    bindings_model_field(b, short_long_ms, "on", short_type, 0, 16);
    bindings_model_field(b, short_long_ms, "", long_type, 64, 64);
    s32 char_zero_int_ms = bindings_model_record(b, DECL_STRUCT, "CharZeroIntMs", 8, 4);
    bindings_model_field(b, char_zero_int_ms, "a", byte_type, 0, 1);
    bindings_model_field(b, char_zero_int_ms, "", int_type, 32, 0);
    bindings_model_field(b, char_zero_int_ms, "b", char_type, 32);
    s32 char_zero_long_ms = bindings_model_record(b, DECL_STRUCT, "CharZeroLongMs", 16, 8);
    bindings_model_field(b, char_zero_long_ms, "a", byte_type, 0, 1);
    bindings_model_field(b, char_zero_long_ms, "", long_type, 64, 0);
    bindings_model_field(b, char_zero_long_ms, "b", char_type, 64);
    s32 zero_long_ms = bindings_model_record(b, DECL_STRUCT, "ZeroLongMs", 16, 8);
    bindings_model_field(b, zero_long_ms, "a", byte_type, 0, 1);
    bindings_model_field(b, zero_long_ms, "", long_type, 64, 0);
    bindings_model_field(b, zero_long_ms, "b", byte_type, 64, 1);
    s32 int_char_int = bindings_model_record(b, DECL_STRUCT, "IntCharInt", 8, 4);
    bindings_model_field(b, int_char_int, "x", int_type, 0);
    bindings_model_field(b, int_char_int, "a", byte_type, 32, 1);
    bindings_model_field(b, int_char_int, "b", int_type, 33, 3);
}

// A new anonymous member struct { short s; char a : 2; int b : 20; }, as
// clang lays it out, 8 bytes aligned to 4: its type, to hold it by.
static C_Type *bindings_model_short_char_int(Arena *a, Bindings *b) {
    s32 member = bindings_model_record(b, DECL_STRUCT, "", 8, 4);
    b->decls[member].anonymous_member = true;
    bindings_model_field(b, member, "s", bindings_model_int(a, 2, true), 0);
    bindings_model_field(b, member, "a", bindings_model_char(a), 16, 2);
    bindings_model_field(b, member, "b", bindings_model_int(a, 4, true), 32, 20);
    return bindings_model_named(a, member);
}

// Runs that no one field lays out as C does, in C's layouts (clang's, the
// same on Linux and Windows, but InsideUnit's, Linux's), which are split
// where a bit-field's storage unit starts past the units before it (spec
// 10.10): ShortThenInt's char a : 2 is in the char at byte 2 and its int b :
// 20 in the int at byte 4, which aligns the struct to 4, where one run
// from byte 2 could be no wider than u16; ThreeUnits' three bit-fields are
// each in a unit of its own type, at bytes 1, 2 and 4. ZeroInSplit's int :
// 0, between a and b, has no unit of its own and stays in a's piece, whose
// element its int's size bounds, as for a run that isn't split. NoSplit's
// x already aligns it to 4, so its run stays one, [3]u16, and so does
// InsideUnit's, whose c is in a's int, which aligns it. An anonymous member
// is split only when the struct holding it would be refused without it:
// HeldNoSplit's x puts its member at byte 4 in Rig too, so the member, the
// same as ShortThenInt, keeps its one run, and so does HeldTail's, whose z
// leaves 3 bytes of padding at its end that Rig keeps too, rounding a
// struct's size up to its alignment; while HeldSplit's member would be at
// byte 2 after t, and so is split. The struct or union holding it is found
// through anonymous members, and a union puts each field at 0: HeldDeep's
// member, inside another after t, is split, while HeldDeepAligned's x and
// HeldDeepInner's, in the member between, put it at byte 4 in Rig too.
// UnionHeld would be aligned to 2 in Rig, its member split, while
// UnionAligned's i aligns it to 4, the member at 0, and HeldInUnion's union,
// so aligned, is at byte 4 after t: neither member is split. AnonAligned's
// run, after an anonymous member struct { int x; } and s, isn't split
// either: the member aligns it to 4, its record's alignment in C.
static void bindings_model_split_runs(Arena *a, Bindings *b) {
    C_Type *char_type = bindings_model_char(a), *short_type = bindings_model_int(a, 2, true);
    C_Type *int_type = bindings_model_int(a, 4, true);
    s32 short_then_int = bindings_model_record(b, DECL_STRUCT, "ShortThenInt", 8, 4);
    bindings_model_field(b, short_then_int, "s", short_type, 0);
    bindings_model_field(b, short_then_int, "a", char_type, 16, 2);
    bindings_model_field(b, short_then_int, "b", int_type, 32, 20);
    s32 three_units = bindings_model_record(b, DECL_STRUCT, "ThreeUnits", 8, 4);
    bindings_model_field(b, three_units, "c", char_type, 0);
    bindings_model_field(b, three_units, "a", char_type, 8, 3);
    bindings_model_field(b, three_units, "b", short_type, 16, 12);
    bindings_model_field(b, three_units, "d", int_type, 32, 20);
    s32 zero_in_split = bindings_model_record(b, DECL_STRUCT, "ZeroInSplit", 8, 4);
    bindings_model_field(b, zero_in_split, "s", short_type, 0);
    bindings_model_field(b, zero_in_split, "a", char_type, 16, 2);
    bindings_model_field(b, zero_in_split, "", int_type, 32, 0);
    bindings_model_field(b, zero_in_split, "b", int_type, 32, 20);
    s32 no_split = bindings_model_record(b, DECL_STRUCT, "NoSplit", 12, 4);
    bindings_model_field(b, no_split, "x", int_type, 0);
    bindings_model_field(b, no_split, "s", short_type, 32);
    bindings_model_field(b, no_split, "a", char_type, 48, 2);
    bindings_model_field(b, no_split, "b", int_type, 64, 20);
    s32 inside_unit = bindings_model_record(b, DECL_STRUCT, "InsideUnit", 4, 4);
    bindings_model_field(b, inside_unit, "a", int_type, 0, 20);
    bindings_model_field(b, inside_unit, "c", char_type, 24, 8);
    s32 held_no_split = bindings_model_record(b, DECL_STRUCT, "HeldNoSplit", 12, 4);
    s32 aligned = bindings_model_record(b, DECL_STRUCT, "", 8, 4);
    b->decls[aligned].anonymous_member = true;
    bindings_model_field(b, aligned, "s", short_type, 0);
    bindings_model_field(b, aligned, "a", char_type, 16, 2);
    bindings_model_field(b, aligned, "b", int_type, 32, 20);
    bindings_model_field(b, held_no_split, "x", int_type, 0);
    bindings_model_field(b, held_no_split, "", bindings_model_named(a, aligned), 32);
    s32 held_tail = bindings_model_record(b, DECL_STRUCT, "HeldTail", 16, 4);
    bindings_model_field(b, held_tail, "x", int_type, 0);
    bindings_model_field(b, held_tail, "", bindings_model_short_char_int(a, b), 32);
    bindings_model_field(b, held_tail, "z", char_type, 96);
    s32 held_split = bindings_model_record(b, DECL_STRUCT, "HeldSplit", 12, 4);
    s32 moved = bindings_model_record(b, DECL_STRUCT, "", 8, 4);
    b->decls[moved].anonymous_member = true;
    bindings_model_field(b, moved, "s", short_type, 0);
    bindings_model_field(b, moved, "a", char_type, 16, 2);
    bindings_model_field(b, moved, "b", int_type, 32, 20);
    bindings_model_field(b, held_split, "t", short_type, 0);
    bindings_model_field(b, held_split, "", bindings_model_named(a, moved), 32);
    s32 held_deep = bindings_model_record(b, DECL_STRUCT, "HeldDeep", 12, 4);
    s32 deep_between = bindings_model_record(b, DECL_STRUCT, "", 8, 4);
    b->decls[deep_between].anonymous_member = true;
    bindings_model_field(b, deep_between, "", bindings_model_short_char_int(a, b), 0);
    bindings_model_field(b, held_deep, "t", short_type, 0);
    bindings_model_field(b, held_deep, "", bindings_model_named(a, deep_between), 32);
    s32 held_deep_aligned = bindings_model_record(b, DECL_STRUCT, "HeldDeepAligned", 12, 4);
    s32 aligned_between = bindings_model_record(b, DECL_STRUCT, "", 8, 4);
    b->decls[aligned_between].anonymous_member = true;
    bindings_model_field(b, aligned_between, "", bindings_model_short_char_int(a, b), 0);
    bindings_model_field(b, held_deep_aligned, "x", int_type, 0);
    bindings_model_field(b, held_deep_aligned, "", bindings_model_named(a, aligned_between), 32);
    s32 held_deep_inner = bindings_model_record(b, DECL_STRUCT, "HeldDeepInner", 16, 4);
    s32 inner_between = bindings_model_record(b, DECL_STRUCT, "", 12, 4);
    b->decls[inner_between].anonymous_member = true;
    bindings_model_field(b, inner_between, "x", int_type, 0);
    bindings_model_field(b, inner_between, "", bindings_model_short_char_int(a, b), 32);
    bindings_model_field(b, held_deep_inner, "t", short_type, 0);
    bindings_model_field(b, held_deep_inner, "", bindings_model_named(a, inner_between), 32);
    s32 union_held = bindings_model_record(b, DECL_UNION, "UnionHeld", 8, 4);
    bindings_model_field(b, union_held, "t", short_type, 0);
    bindings_model_field(b, union_held, "", bindings_model_short_char_int(a, b), 0);
    s32 union_aligned = bindings_model_record(b, DECL_UNION, "UnionAligned", 8, 4);
    bindings_model_field(b, union_aligned, "", bindings_model_short_char_int(a, b), 0);
    bindings_model_field(b, union_aligned, "i", int_type, 0);
    s32 held_in_union = bindings_model_record(b, DECL_STRUCT, "HeldInUnion", 12, 4);
    s32 either = bindings_model_record(b, DECL_UNION, "", 8, 4);
    b->decls[either].anonymous_member = true;
    bindings_model_field(b, either, "", bindings_model_short_char_int(a, b), 0);
    bindings_model_field(b, either, "i", int_type, 0);
    bindings_model_field(b, held_in_union, "t", short_type, 0);
    bindings_model_field(b, held_in_union, "", bindings_model_named(a, either), 32);
    s32 anon_aligned = bindings_model_record(b, DECL_STRUCT, "AnonAligned", 12, 4);
    s32 int_member = bindings_model_record(b, DECL_STRUCT, "", 4, 4);
    b->decls[int_member].anonymous_member = true;
    bindings_model_field(b, int_member, "x", int_type, 0);
    bindings_model_field(b, anon_aligned, "", bindings_model_named(a, int_member), 0);
    bindings_model_field(b, anon_aligned, "s", short_type, 32);
    bindings_model_field(b, anon_aligned, "a", char_type, 48, 2);
    bindings_model_field(b, anon_aligned, "b", int_type, 64, 20);
}

// Spec 10.10's bit-fields: each run of them one field of their bytes,
// _bitfields_N, of the widest unsigned integer the widest of its
// bit-fields' types and the record's alignment in C allow that divides
// where the run starts and how long it is, after a comment naming them; in
// a union, each its own run; bindings_model_unnamed_runs' runs of unnamed
// bit-fields, bindings_model_widest_runs' runs whose later bit-field is the
// widest, and bindings_model_split_runs' runs split into one field per C
// storage unit, each after its own comment.
TEST(bitfield_runs) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true), *unsigned_type = bindings_model_int(&a, 4, false);
    s32 bits = bindings_model_record(&b, DECL_STRUCT, "Bits", 16, 4);
    bindings_model_field(&b, bits, "x", int_type, 0);
    bindings_model_field(&b, bits, "a", unsigned_type, 32, 3);
    bindings_model_field(&b, bits, "b", unsigned_type, 35, 5);
    bindings_model_field(&b, bits, "y", int_type, 64);
    bindings_model_field(&b, bits, "z", bindings_model_int(&a, 1, false), 96, 1);
    s32 gap = bindings_model_record(&b, DECL_STRUCT, "Gap", 8, 4);
    bindings_model_field(&b, gap, "a", int_type, 0);
    bindings_model_field(&b, gap, "", int_type, 32, 4);
    bindings_model_field(&b, gap, "b", int_type, 36, 2);
    bindings_model_field(&b, gap, "c", int_type, 38, 2);
    s32 either = bindings_model_record(&b, DECL_UNION, "Either", 4, 4);
    bindings_model_field(&b, either, "flags", unsigned_type, 0, 3);
    bindings_model_field(&b, either, "i", int_type, 0);
    // A run starting at byte 2 and keeping 4: u32 would fit its length,
    // but not where it starts, so it's [2]u16.
    s32 mid = bindings_model_record(&b, DECL_STRUCT, "Mid", 8, 2);
    bindings_model_field(&b, mid, "s", bindings_model_int(&a, 2, true), 0);
    bindings_model_field(&b, mid, "m", unsigned_type, 16, 3);
    bindings_model_field(&b, mid, "t", bindings_model_int(&a, 2, true), 48);
    // int : 0; keeps no byte: its comment alone.
    s32 zero = bindings_model_record(&b, DECL_STRUCT, "Zero", 8, 4);
    bindings_model_field(&b, zero, "a", int_type, 0);
    bindings_model_field(&b, zero, "", int_type, 32, 0);
    bindings_model_field(&b, zero, "b", int_type, 32);
    bindings_model_unnamed_runs(&a, &b);
    bindings_model_widest_runs(&a, &b);
    bindings_model_split_runs(&a, &b);
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b),
              "Bits :: struct {\n"
              "    x: s32;\n"
              "    // bit-fields a (3 bits) and b (5 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "    y: s32;\n"
              "    // bit-field z (1 bit), which Rig doesn't have\n"
              "    _bitfields_1: [4]u8;\n"
              "}\n"
              "\n"
              "Gap :: struct {\n"
              "    a: s32;\n"
              "    // bit-fields an unnamed one (4 bits), b (2 bits) and c (2 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "}\n"
              "\n"
              "Either :: union {\n"
              "    // bit-field flags (3 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "    i: s32;\n"
              "}\n"
              "\n"
              "Mid :: struct {\n"
              "    s: s16;\n"
              "    // bit-field m (3 bits), which Rig doesn't have\n"
              "    _bitfields_0: [2]u16;\n"
              "    t: s16;\n"
              "}\n"
              "\n"
              "Zero :: struct {\n"
              "    a: s32;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    b: s32;\n"
              "}\n"
              "\n"
              "Only64 :: struct {\n"
              "    // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "    _bitfields_0: [8]u8;\n"
              "}\n"
              "\n"
              "Only64Ms :: struct {\n"
              "    // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u64;\n"
              "}\n"
              "\n"
              "ThenShort :: struct {\n"
              "    // bit-fields an unnamed one (64 bits), on (16 bits), an unnamed one (16 bits) and an unnamed one (32 "
              "bits), which Rig doesn't have\n"
              "    _bitfields_0: [8]u16;\n"
              "}\n"
              "\n"
              "AfterInt :: struct {\n"
              "    x: s32;\n"
              "    // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u32;\n"
              "}\n"
              "\n"
              "ZeroWidth :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u8;\n"
              "    d: s8;\n"
              "}\n"
              "\n"
              "ZeroEnd :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u8;\n"
              "}\n"
              "\n"
              "ZeroThenInt :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    x: s32;\n"
              "}\n"
              "\n"
              "ShortGap :: struct {\n"
              "    s: s16;\n"
              "    // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "    _bitfields_0: [7]u16;\n"
              "    y: s32;\n"
              "}\n"
              "\n"
              "EndZero :: struct {\n"
              "    x: s32;\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "}\n"
              "\n"
              "Four :: struct {\n"
              "    i: s32;\n"
              "}\n"
              "\n"
              "ZeroThenFour :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    t: Four;\n"
              "}\n"
              "\n"
              "LongZero :: struct {\n"
              "    y: s64;\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u8;\n"
              "    d: [2]u8;\n"
              "}\n"
              "\n"
              "zint :: s32;\n"
              "\n"
              "Mode :: enum s32 {\n"
              "    MODE_A :: 0;\n"
              "}\n"
              "\n"
              "MODE_A :: 0;\n"
              "\n"
              "ZeroThenFloat :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    f: float32;\n"
              "}\n"
              "\n"
              "ZeroThenPointer :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    p: *void;\n"
              "}\n"
              "\n"
              "ZeroThenTypedef :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    t: zint;\n"
              "}\n"
              "\n"
              "ZeroThenEnum :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    m: Mode;\n"
              "}\n"
              "\n"
              "EitherByte :: union {\n"
              "    // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "    _bitfields_0: [8]u8;\n"
              "    c: s8;\n"
              "}\n"
              "\n"
              "HeldLow :: struct {\n"
              "    d: float64;\n"
              "    struct {\n"
              "        // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "        _bitfields_0: [8]u8;\n"
              "    };\n"
              "}\n"
              "\n"
              "HeldGap :: struct {\n"
              "    y: s64;\n"
              "    struct {\n"
              "        x: s32;\n"
              "        // an unnamed bit-field (64 bits), which Rig doesn't have\n"
              "        _bitfields_0: [3]u32;\n"
              "    };\n"
              "}\n"
              "\n"
              "HeldZero :: struct {\n"
              "    y: s32;\n"
              "    struct {\n"
              "        c: s8;\n"
              "        // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "        _bitfields_0: [3]u8;\n"
              "    };\n"
              "}\n"
              "\n"
              "CharInt :: struct {\n"
              "    // bit-fields a (1 bit) and b (3 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "}\n"
              "\n"
              "CharIntMs :: struct {\n"
              "    // bit-fields a (1 bit) and b (3 bits), which Rig doesn't have\n"
              "    _bitfields_0: [2]u32;\n"
              "}\n"
              "\n"
              "ShortLongMs :: struct {\n"
              "    // bit-fields on (16 bits) and an unnamed one (64 bits), which Rig doesn't have\n"
              "    _bitfields_0: [2]u64;\n"
              "}\n"
              "\n"
              "CharZeroIntMs :: struct {\n"
              "    // bit-fields a (1 bit) and an unnamed one (0 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "    b: s8;\n"
              "}\n"
              "\n"
              "CharZeroLongMs :: struct {\n"
              "    // bit-fields a (1 bit) and an unnamed one (0 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u64;\n"
              "    b: s8;\n"
              "}\n"
              "\n"
              "ZeroLongMs :: struct {\n"
              "    // bit-fields a (1 bit), an unnamed one (0 bits) and b (1 bit), which Rig doesn't have\n"
              "    _bitfields_0: [2]u64;\n"
              "}\n"
              "\n"
              "IntCharInt :: struct {\n"
              "    x: s32;\n"
              "    // bit-fields a (1 bit) and b (3 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "}\n"
              "\n"
              "ShortThenInt :: struct {\n"
              "    s: s16;\n"
              "    // bit-field a (2 bits), which Rig doesn't have\n"
              "    _bitfields_0: [2]u8;\n"
              "    // bit-field b (20 bits), which Rig doesn't have\n"
              "    _bitfields_1: [1]u32;\n"
              "}\n"
              "\n"
              "ThreeUnits :: struct {\n"
              "    c: s8;\n"
              "    // bit-field a (3 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u8;\n"
              "    // bit-field b (12 bits), which Rig doesn't have\n"
              "    _bitfields_1: [1]u16;\n"
              "    // bit-field d (20 bits), which Rig doesn't have\n"
              "    _bitfields_2: [1]u32;\n"
              "}\n"
              "\n"
              "ZeroInSplit :: struct {\n"
              "    s: s16;\n"
              "    // bit-fields a (2 bits) and an unnamed one (0 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u16;\n"
              "    // bit-field b (20 bits), which Rig doesn't have\n"
              "    _bitfields_1: [1]u32;\n"
              "}\n"
              "\n"
              "NoSplit :: struct {\n"
              "    x: s32;\n"
              "    s: s16;\n"
              "    // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u16;\n"
              "}\n"
              "\n"
              "InsideUnit :: struct {\n"
              "    // bit-fields a (20 bits) and c (8 bits), which Rig doesn't have\n"
              "    _bitfields_0: [1]u32;\n"
              "}\n"
              "\n"
              "HeldNoSplit :: struct {\n"
              "    x: s32;\n"
              "    struct {\n"
              "        s: s16;\n"
              "        // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "        _bitfields_0: [3]u16;\n"
              "    };\n"
              "}\n"
              "\n"
              "HeldTail :: struct {\n"
              "    x: s32;\n"
              "    struct {\n"
              "        s: s16;\n"
              "        // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "        _bitfields_0: [3]u16;\n"
              "    };\n"
              "    z: s8;\n"
              "}\n"
              "\n"
              "HeldSplit :: struct {\n"
              "    t: s16;\n"
              "    struct {\n"
              "        s: s16;\n"
              "        // bit-field a (2 bits), which Rig doesn't have\n"
              "        _bitfields_0: [2]u8;\n"
              "        // bit-field b (20 bits), which Rig doesn't have\n"
              "        _bitfields_1: [1]u32;\n"
              "    };\n"
              "}\n"
              "\n"
              "HeldDeep :: struct {\n"
              "    t: s16;\n"
              "    struct {\n"
              "        struct {\n"
              "            s: s16;\n"
              "            // bit-field a (2 bits), which Rig doesn't have\n"
              "            _bitfields_0: [2]u8;\n"
              "            // bit-field b (20 bits), which Rig doesn't have\n"
              "            _bitfields_1: [1]u32;\n"
              "        };\n"
              "    };\n"
              "}\n"
              "\n"
              "HeldDeepAligned :: struct {\n"
              "    x: s32;\n"
              "    struct {\n"
              "        struct {\n"
              "            s: s16;\n"
              "            // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "            _bitfields_0: [3]u16;\n"
              "        };\n"
              "    };\n"
              "}\n"
              "\n"
              "HeldDeepInner :: struct {\n"
              "    t: s16;\n"
              "    struct {\n"
              "        x: s32;\n"
              "        struct {\n"
              "            s: s16;\n"
              "            // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "            _bitfields_0: [3]u16;\n"
              "        };\n"
              "    };\n"
              "}\n"
              "\n"
              "UnionHeld :: union {\n"
              "    t: s16;\n"
              "    struct {\n"
              "        s: s16;\n"
              "        // bit-field a (2 bits), which Rig doesn't have\n"
              "        _bitfields_0: [2]u8;\n"
              "        // bit-field b (20 bits), which Rig doesn't have\n"
              "        _bitfields_1: [1]u32;\n"
              "    };\n"
              "}\n"
              "\n"
              "UnionAligned :: union {\n"
              "    struct {\n"
              "        s: s16;\n"
              "        // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "        _bitfields_0: [3]u16;\n"
              "    };\n"
              "    i: s32;\n"
              "}\n"
              "\n"
              "HeldInUnion :: struct {\n"
              "    t: s16;\n"
              "    union {\n"
              "        struct {\n"
              "            s: s16;\n"
              "            // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "            _bitfields_0: [3]u16;\n"
              "        };\n"
              "        i: s32;\n"
              "    };\n"
              "}\n"
              "\n"
              "AnonAligned :: struct {\n"
              "    struct {\n"
              "        x: s32;\n"
              "    };\n"
              "    s: s16;\n"
              "    // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u16;\n"
              "}\n");
    arena_free(&a);
}

// Spec 10.10's skips: what Rig can't bind is skipped, said in the header
// comment, in the header's order, with its reason, and so is what uses it.
TEST(skips) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    C_Type *text = bindings_model_pointer(&a, bindings_model_char(&a));
    C_Type *va_list_type = bindings_model_type(&a, C_VA_LIST);
    bindings_model_function_decl(&b, "vlog",
                                 bindings_model_function(&a, nullptr, false, {{"fmt", text}, {"args", va_list_type}}));
    bindings_model_function_decl(&b, "get_va", bindings_model_function(&a, va_list_type, false));
    s32 log = bindings_model_typedef(
        &b, "Log",
        bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false,
                                                           {{"", int_type}, {"", text}, {"", va_list_type}})));
    bindings_model_function_decl(&b, "set_log",
                                 bindings_model_function(&a, nullptr, false, {{"cb", bindings_model_named(&a, log)}}));
    s32 helper = bindings_model_function_decl(
        &b, "helper", bindings_model_function(&a, int_type, false, {{"x", int_type}}));
    b.decls[helper].is_static_or_inline = true;
    bindings_model_function_decl(&b, "main", bindings_model_function(&a, int_type, false));
    bindings_model_function_decl(&b, "__rig_x", bindings_model_function(&a, nullptr, false));
    s32 other = bindings_model_function_decl(
        &b, "other", bindings_model_function(&a, nullptr, false, {{"x", int_type}}));
    b.decls[other].c_calling_convention = false;
    bindings_model_function_decl(&b, "only_dots", bindings_model_function(&a, nullptr, true));
    s32 global = bindings_model_decl(&b, DECL_VARIABLE, "global_count");
    b.decls[global].type = int_type;
    bindings_model_function_decl(&b, "ld",
                                 bindings_model_function(&a, bindings_model_unsupported(&a, "long double"), false));
    s32 empty = bindings_model_macro(&b, "EMPTY", VALUE_INT);
    b.decls[empty].skip_reason = str("an empty macro");
    s32 ctrl = bindings_model_macro(&b, "CTRL", VALUE_STRING);
    b.decls[ctrl].value.s = str("a\x01");
    s32 huge = bindings_model_macro(&b, "HUGE", VALUE_FLOAT64);
    b.decls[huge].value.f = __builtin_inf();
    s32 not_a_number = bindings_model_macro(&b, "NOT_A_NUMBER", VALUE_FLOAT64);
    b.decls[not_a_number].value.f = __builtin_nan("");
    bindings_model_typedef(
        &b, "VarCb", bindings_model_pointer(&a, bindings_model_function(&a, nullptr, true, {{"n", int_type}})));
    s32 pfoo = bindings_model_typedef(&b, "PFOO", nullptr);
    s32 unnamed = bindings_model_record(&b, DECL_STRUCT, "", 4, 4);
    b.decls[unnamed].parent = pfoo;
    bindings_model_field(&b, unnamed, "z", int_type, 0);
    b.decls[pfoo].type = bindings_model_pointer(&a, bindings_model_named(&a, unnamed));
    s32 has_ld = bindings_model_record(&b, DECL_STRUCT, "HasLd", 16, 16);
    bindings_model_field(&b, has_ld, "x", bindings_model_unsupported(&a, "long double"), 0);
    bindings_model_function_decl(
        &b, "use_has_ld",
        bindings_model_function(&a, nullptr, false, {{"p", bindings_model_pointer(&a, bindings_model_named(&a, has_ld))}}));
    // A compound literal of it, LD_ZERO (HasLd){ 0 }.
    s32 ld_zero = bindings_model_macro(&b, "LD_ZERO", VALUE_LITERAL);
    b.decls[ld_zero].value.type_decl = has_ld;
    C_Value zero = {};
    zero.kind = VALUE_INT;
    array_add(&b.decls[ld_zero].value.elements, zero);
    bindings_model_function_decl(
        &b, "fine", bindings_model_function(&a, nullptr, false, {{"c", bindings_model_char(&a)}}));
    // A va_list as a field, and in a field's function pointer, which the
    // struct neither takes nor returns; a name that isn't Rig's, a
    // function's, a field's, a member's, an enum with no name's (shown by
    // its first member), whose type a parameter still has; an array's
    // typedef of a struct with no name, and a function taking one (its
    // parameter a pointer, as C passes an array), and an array of pointers
    // to one; a function taking a function pointer that returns a va_list.
    s32 has_va = bindings_model_record(&b, DECL_STRUCT, "HasVa", 8, 8);
    bindings_model_field(&b, has_va, "args", va_list_type, 0);
    s32 va_maker = bindings_model_record(&b, DECL_STRUCT, "VaMaker", 8, 8);
    bindings_model_field(&b, va_maker, "make",
                         bindings_model_pointer(&a, bindings_model_function(&a, va_list_type, false)), 0);
    s32 va_taker = bindings_model_record(&b, DECL_STRUCT, "VaTaker", 8, 8);
    bindings_model_field(
        &b, va_taker, "cb",
        bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false, {{"", int_type}, {"", va_list_type}})), 0);
    bindings_model_function_decl(&b, "a$b",bindings_model_function(&a, nullptr, false, {{"x", int_type}}));
    s32 bad_field = bindings_model_record(&b, DECL_STRUCT, "BadField", 4, 4);
    bindings_model_field(&b, bad_field, "x$y", int_type, 0);
    bindings_model_enum(&b, "BadEnum", int_type, {"OK", "caf\xc3\xa9"}, {0, 1});
    s32 anonymous = bindings_model_enum(&b, "", int_type, {"ANON_OK", "ANON$"}, {0, 1});
    bindings_model_function_decl(&b, "takes_anon",
                                 bindings_model_function(&a, nullptr, false, {{"e", bindings_model_named(&a, anonymous)}}));
    s32 arr = bindings_model_typedef(&b, "ARR", nullptr);
    s32 element = bindings_model_record(&b, DECL_STRUCT, "", 4, 4);
    b.decls[element].parent = arr;
    bindings_model_field(&b, element, "q", int_type, 0);
    b.decls[arr].type = bindings_model_array(&a, bindings_model_named(&a, element), 2);
    bindings_model_function_decl(
        &b, "use_arr",
        bindings_model_function(&a, nullptr, false, {{"a", bindings_model_pointer(&a, bindings_model_named(&a, element))}}));
    s32 parr = bindings_model_typedef(&b, "PARR", nullptr);
    s32 pointed = bindings_model_record(&b, DECL_STRUCT, "", 4, 4);
    b.decls[pointed].parent = parr;
    bindings_model_field(&b, pointed, "w", int_type, 0);
    b.decls[parr].type = bindings_model_array(&a, bindings_model_pointer(&a, bindings_model_named(&a, pointed)), 2);
    bindings_model_function_decl(
        &b, "takes_make",
        bindings_model_function(&a, nullptr, false,
                                {{"make", bindings_model_pointer(&a, bindings_model_function(&a, va_list_type, false))}}));
    // A system header's FILE, which only a skipped function uses: not
    // written.
    s32 file = bindings_model_decl(&b, DECL_STRUCT, "FILE");
    b.decls[file].from_system = true;
    bindings_model_function_decl(
        &b, "log_to",
        bindings_model_function(&a, nullptr, false,
                                {{"f", bindings_model_pointer(&a, bindings_model_named(&a, file))},
                                 {"cb", bindings_model_named(&a, log)}}));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b),
              "vlog: it takes a va_list\n"
              "get_va: it returns a va_list\n"
              "Log: it takes a va_list\n"
              "set_log: it uses 'Log', which is skipped\n"
              "helper: an inline function, which the library doesn't export\n"
              "main: 'main' is where a Rig program starts\n"
              "__rig_x: names starting with __rig_ are the compiler's own\n"
              "other: its calling convention isn't C's\n"
              "only_dots: it takes only C's '...', and Rig needs a parameter before it\n"
              "global_count: a variable; Rig binds C's functions, not its variables\n"
              "ld: 'long double', which Rig has no type for\n"
              "EMPTY: an empty macro\n"
              "CTRL: a string Rig's literals can't write\n"
              "HUGE: a float Rig can't write\n"
              "NOT_A_NUMBER: a float Rig can't write\n"
              "VarCb: a pointer to a variadic function, which a #c_call procedure type can't be\n"
              "PFOO: a pointer to a struct with no name\n"
              "HasLd: 'long double', which Rig has no type for\n"
              "use_has_ld: it uses 'HasLd', which is skipped\n"
              "LD_ZERO: it uses 'HasLd', which is skipped\n"
              "HasVa: 'va_list', which Rig has no type for\n"
              "VaMaker: 'va_list', which Rig has no type for\n"
              "VaTaker: 'va_list', which Rig has no type for\n"
              "a$b: 'a$b' isn't a Rig name\n"
              "BadField: its field 'x$y' isn't a Rig name\n"
              "BadEnum: its member 'caf\xc3\xa9' isn't a Rig name\n"
              "enum { ANON_OK, ... }: its member 'ANON$' isn't a Rig name\n"
              "ARR: an array of a struct with no name\n"
              "use_arr: it uses a struct with no name\n"
              "PARR: an array of pointers to a struct with no name\n"
              "takes_make: it takes a va_list\n"
              "log_to: it uses 'Log', which is skipped\n");
    CHECK_STR(bindings_model_body(&a, &b), "fine :: (c: s8) #foreign lib;\n"
                                           "takes_anon :: (e: s32) #foreign lib;\n");
    arena_free(&a);
}

// A struct or union the header declares but doesn't define (struct Inc;)
// has no size C could pass it by value with: a function taking or
// returning one, itself or through a typedef, or taking a function pointer
// that does, is skipped with that reason, which says what it passes by the
// name it's shown by. One taking a pointer to it is bound.
TEST(skips_undefined_by_value) {
    Arena a = arena_make();
    Bindings b = {};
    s32 inc = bindings_model_decl(&b, DECL_STRUCT, "Inc");
    s32 inc_t = bindings_model_typedef(&b, "IncT", bindings_model_named(&a, inc));
    s32 opaque = bindings_model_decl(&b, DECL_UNION, "Opaque");
    C_Type *inc_type = bindings_model_named(&a, inc);
    bindings_model_function_decl(&b, "by_value", bindings_model_function(&a, nullptr, false, {{"s", inc_type}}));
    bindings_model_function_decl(&b, "by_result", bindings_model_function(&a, inc_type, false));
    bindings_model_function_decl(
        &b, "by_typedef", bindings_model_function(&a, nullptr, false, {{"t", bindings_model_named(&a, inc_t)}}));
    bindings_model_function_decl(
        &b, "by_union", bindings_model_function(&a, nullptr, false, {{"u", bindings_model_named(&a, opaque)}}));
    bindings_model_function_decl(
        &b, "by_callback",
        bindings_model_function(
            &a, nullptr, false,
            {{"cb", bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false, {{"", inc_type}}))}}));
    bindings_model_function_decl(
        &b, "by_maker",
        bindings_model_function(&a, nullptr, false,
                                {{"make", bindings_model_pointer(&a, bindings_model_function(&a, inc_type, false))}}));
    bindings_model_function_decl(
        &b, "by_pointer", bindings_model_function(&a, nullptr, false, {{"p", bindings_model_pointer(&a, inc_type)}}));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b),
              "by_value: it passes 'Inc', a struct the header doesn't define, by value\n"
              "by_result: it passes 'Inc', a struct the header doesn't define, by value\n"
              "by_typedef: it passes 'Inc', a struct the header doesn't define, by value\n"
              "by_union: it passes 'Opaque', a union the header doesn't define, by value\n"
              "by_callback: it passes 'Inc', a struct the header doesn't define, by value\n"
              "by_maker: it passes 'Inc', a struct the header doesn't define, by value\n");
    arena_free(&a);
}

// An empty struct or union, struct E {};, which GNU C makes of size 0 and
// Windows' C of 4 bytes with no field, and Rig writes as a struct of size 0
// either way, can't be passed by value either, nor one of size 0 with a
// field of size 0 (GNU C's int a[0];): a function or function pointer
// passing one is skipped, the rest written, the struct itself among them.
// One taking a pointer to it is bound.
TEST(skips_empty_by_value) {
    Arena a = arena_make();
    Bindings b = {};
    s32 empty = bindings_model_record(&b, DECL_STRUCT, "E", 0, 1);
    s32 none = bindings_model_record(&b, DECL_UNION, "U", 0, 1);
    s32 windows = bindings_model_record(&b, DECL_STRUCT, "W", 4, 4);
    s32 zero = bindings_model_record(&b, DECL_STRUCT, "Z", 0, 4);
    C_Type *int_type = bindings_model_int(&a, 4, true);
    bindings_model_field(&b, zero, "a", bindings_model_array(&a, int_type, 0), 0);
    C_Type *empty_type = bindings_model_named(&a, empty);
    bindings_model_function_decl(&b, "byval",
                                 bindings_model_function(&a, nullptr, false, {{"e", empty_type}, {"x", int_type}}));
    bindings_model_function_decl(&b, "make", bindings_model_function(&a, bindings_model_named(&a, none), false));
    bindings_model_function_decl(
        &b, "call",
        bindings_model_function(
            &a, nullptr, false,
            {{"cb", bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false, {{"", empty_type}}))}}));
    bindings_model_function_decl(
        &b, "by_windows", bindings_model_function(&a, nullptr, false, {{"w", bindings_model_named(&a, windows)}}));
    bindings_model_function_decl(
        &b, "by_zero", bindings_model_function(&a, nullptr, false, {{"z", bindings_model_named(&a, zero)}}));
    bindings_model_function_decl(
        &b, "by_pointer", bindings_model_function(&a, nullptr, false, {{"p", bindings_model_pointer(&a, empty_type)}}));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b),
              "byval: it passes 'E', an empty struct, by value\n"
              "make: it passes 'U', an empty union, by value\n"
              "call: it passes 'E', an empty struct, by value\n"
              "by_windows: it passes 'W', an empty struct, by value\n"
              "by_zero: it passes 'Z', an empty struct, by value\n");
    CHECK_STR(bindings_model_body(&a, &b), "E :: struct {}\n"
                                           "U :: union {}\n"
                                           "W :: struct {}\n"
                                           "\n"
                                           "Z :: struct {\n"
                                           "    a: [0]s32;\n"
                                           "}\n"
                                           "\n"
                                           "by_pointer :: (p: *E) #foreign lib;\n");
    arena_free(&a);
}

// The model of skips_unnamed_bitfields_by_value, its target's calling
// convention System V or not: structs and unions of up to 16 bytes, and two
// over, with unnamed bit-fields, in Linux's layouts (an unnamed bit-field
// doesn't align its record there), and functions passing each by value, in
// the order the test lists them.
static void bindings_model_unnamed_by_value(Arena *a, Bindings *b, bool system_v) {
    *b = {};
    b->system_v = system_v;
    C_Type *int_type = bindings_model_int(a, 4, true);
    C_Type *long_type = bindings_model_int(a, 8, true);
    C_Type *float_type = bindings_model_float(a, 4);
    C_Type *double_type = bindings_model_float(a, 8);
    // C passes f in a float register, and not the bit-field's bytes.
    s32 float_u = bindings_model_record(b, DECL_STRUCT, "FloatU", 8, 4);
    bindings_model_field(b, float_u, "f", float_type, 0);
    bindings_model_field(b, float_u, "", int_type, 32, 32);
    // The first eightbyte holds nothing to C; the second a double.
    s32 lead_u = bindings_model_record(b, DECL_STRUCT, "LeadU", 16, 8);
    bindings_model_field(b, lead_u, "", long_type, 0, 64);
    bindings_model_field(b, lead_u, "d", double_type, 64);
    s32 float_or = bindings_model_record(b, DECL_UNION, "FloatOr", 4, 4);
    bindings_model_field(b, float_or, "f", float_type, 0);
    bindings_model_field(b, float_or, "", int_type, 0, 32);
    // Held by value, and as an array's element: C sees the same float.
    C_Type *float_u_type = bindings_model_named(a, float_u);
    s32 holder = bindings_model_record(b, DECL_STRUCT, "FloatHolder", 8, 4);
    bindings_model_field(b, holder, "inner", float_u_type, 0);
    s32 arr = bindings_model_record(b, DECL_STRUCT, "FloatArr", 8, 4);
    bindings_model_field(b, arr, "items", bindings_model_array(a, float_u_type, 1), 0);
    // A named bit-field shares the eightbyte, so C passes it as an integer
    // too.
    s32 named = bindings_model_record(b, DECL_STRUCT, "Named", 8, 4);
    bindings_model_field(b, named, "f", float_type, 0);
    bindings_model_field(b, named, "", int_type, 32, 16);
    bindings_model_field(b, named, "on", int_type, 48, 16);
    // x shares the bit-field's eightbyte, and d has its own.
    s32 split = bindings_model_record(b, DECL_STRUCT, "Split", 16, 8);
    bindings_model_field(b, split, "x", int_type, 0);
    bindings_model_field(b, split, "", int_type, 32, 32);
    bindings_model_field(b, split, "d", double_type, 64);
    // Over 16 bytes: in memory, for C and Rig alike.
    s32 wide = bindings_model_record(b, DECL_STRUCT, "Wide", 24, 8);
    bindings_model_field(b, wide, "a", double_type, 0);
    bindings_model_field(b, wide, "b", double_type, 64);
    bindings_model_field(b, wide, "", int_type, 128, 32);
    // Over 16 bytes too, though f and the bit-field share the first
    // eightbyte, which would differ in one of up to 16.
    s32 wide_lead = bindings_model_record(b, DECL_STRUCT, "WideLead", 24, 8);
    bindings_model_field(b, wide_lead, "f", float_type, 0);
    bindings_model_field(b, wide_lead, "", int_type, 32, 32);
    bindings_model_field(b, wide_lead, "a", double_type, 64);
    bindings_model_field(b, wide_lead, "b", double_type, 128);
    // Only unnamed bit-fields: the empty struct's reason, as before.
    s32 b3 = bindings_model_record(b, DECL_STRUCT, "B3", 1, 1);
    bindings_model_field(b, b3, "", int_type, 0, 3);
    // An enum, and an int through a typedef, share the bit-field's
    // eightbyte, so C passes it as an integer, as Rig does.
    const char *const e_names[] = {"E_A"};
    const s64 e_values[] = {0};
    s32 e = bindings_model_enum(b, "E", bindings_model_int(a, 4, false), e_names, e_values);
    s32 enum_u = bindings_model_record(b, DECL_STRUCT, "EnumU", 8, 4);
    bindings_model_field(b, enum_u, "e", bindings_model_named(a, e), 0);
    bindings_model_field(b, enum_u, "", int_type, 32, 32);
    s32 myint = bindings_model_typedef(b, "myint", int_type);
    s32 td_u = bindings_model_record(b, DECL_STRUCT, "TdU", 8, 4);
    bindings_model_field(b, td_u, "t", bindings_model_named(a, myint), 0);
    bindings_model_field(b, td_u, "", int_type, 32, 32);
    // A _Bool shares the bit-field's and f's eightbyte, so C passes it as
    // an integer, as Rig does.
    s32 bool_u = bindings_model_record(b, DECL_STRUCT, "BoolU", 8, 4);
    bindings_model_field(b, bool_u, "b", bindings_model_bool(a), 0);
    bindings_model_field(b, bool_u, "", int_type, 8, 24);
    bindings_model_field(b, bool_u, "f", float_type, 32);
    // An anonymous member's float, beside the bit-field, is FloatU's.
    s32 anon_u = bindings_model_record(b, DECL_STRUCT, "AnonU", 8, 4);
    s32 anon_u_member = bindings_model_record(b, DECL_STRUCT, "", 4, 4);
    b->decls[anon_u_member].anonymous_member = true;
    bindings_model_field(b, anon_u_member, "f", float_type, 0);
    bindings_model_field(b, anon_u, "", bindings_model_named(a, anon_u_member), 0);
    bindings_model_field(b, anon_u, "", int_type, 32, 32);
    // A FloatU after an integer's eightbyte: held, as an array's element,
    // as a union's second element and in an anonymous member, each walked
    // at its own offset, so its second eightbyte differs.
    s32 long_float_u = bindings_model_record(b, DECL_STRUCT, "LongFloatU", 16, 8);
    bindings_model_field(b, long_float_u, "x", long_type, 0);
    bindings_model_field(b, long_float_u, "u", float_u_type, 64);
    s32 ints_arr = bindings_model_record(b, DECL_STRUCT, "IntsArr", 16, 4);
    bindings_model_field(b, ints_arr, "x", int_type, 0);
    bindings_model_field(b, ints_arr, "y", int_type, 32);
    bindings_model_field(b, ints_arr, "items", bindings_model_array(a, float_u_type, 1), 64);
    s32 long_or_pair = bindings_model_record(b, DECL_UNION, "LongOrPair", 16, 8);
    bindings_model_field(b, long_or_pair, "x", long_type, 0);
    bindings_model_field(b, long_or_pair, "items", bindings_model_array(a, float_u_type, 2), 0);
    s32 anon_after = bindings_model_record(b, DECL_STRUCT, "AnonAfter", 16, 8);
    s32 anon_after_member = bindings_model_record(b, DECL_STRUCT, "", 8, 4);
    b->decls[anon_after_member].anonymous_member = true;
    bindings_model_field(b, anon_after_member, "f", float_type, 0);
    bindings_model_field(b, anon_after_member, "", int_type, 32, 32);
    bindings_model_field(b, anon_after, "x", long_type, 0);
    bindings_model_field(b, anon_after, "", bindings_model_named(a, anon_after_member), 64);
    // Held after a double, an int, or a named bit-field, at its own
    // offset, shares the second eightbyte with the run, as in Split and
    // Named.
    s32 int_u = bindings_model_record(b, DECL_STRUCT, "IntU", 8, 4);
    bindings_model_field(b, int_u, "i", int_type, 0);
    bindings_model_field(b, int_u, "", int_type, 32, 32);
    s32 held_int = bindings_model_record(b, DECL_STRUCT, "HeldInt", 16, 8);
    bindings_model_field(b, held_int, "d", double_type, 0);
    bindings_model_field(b, held_int, "u", bindings_model_named(a, int_u), 64);
    s32 held_named = bindings_model_record(b, DECL_STRUCT, "HeldNamed", 16, 8);
    bindings_model_field(b, held_named, "d", double_type, 0);
    bindings_model_field(b, held_named, "n", bindings_model_named(a, named), 64);
    // Split runs (bindings_model_split_runs) cover the bytes one run would:
    // FloatThenLong's first eightbyte holds f and its unnamed char : 2's
    // piece, nothing of an integer's to C, while ShortThenInt's s shares
    // its eightbyte with both pieces.
    s32 float_then_long = bindings_model_record(b, DECL_STRUCT, "FloatThenLong", 16, 8);
    bindings_model_field(b, float_then_long, "f", float_type, 0);
    bindings_model_field(b, float_then_long, "", bindings_model_char(a), 32, 2);
    bindings_model_field(b, float_then_long, "b", long_type, 64, 60);
    s32 short_then_int = bindings_model_record(b, DECL_STRUCT, "ShortThenInt", 8, 4);
    bindings_model_field(b, short_then_int, "s", bindings_model_int(a, 2, true), 0);
    bindings_model_field(b, short_then_int, "a", bindings_model_char(a), 16, 2);
    bindings_model_field(b, short_then_int, "b", int_type, 32, 20);
    // Runs of : 0 bit-fields alone: FZ's int : 0 keeps no byte, so f and g
    // share the first eightbyte alone, while FZL's long long : 0 moves g to
    // byte 8, its run keeping bytes 4 to 8 from where f ends, an eightbyte
    // that holds only f to C.
    s32 fz = bindings_model_record(b, DECL_STRUCT, "FZ", 8, 4);
    bindings_model_field(b, fz, "f", float_type, 0);
    bindings_model_field(b, fz, "", int_type, 32, 0);
    bindings_model_field(b, fz, "g", float_type, 32);
    s32 fzl = bindings_model_record(b, DECL_STRUCT, "FZL", 12, 4);
    bindings_model_field(b, fzl, "f", float_type, 0);
    bindings_model_field(b, fzl, "", long_type, 64, 0);
    bindings_model_field(b, fzl, "g", float_type, 64);
    bindings_model_function_decl(
        b, "take_float_u", bindings_model_function(a, nullptr, false, {{"v", float_u_type}, {"x", int_type}}));
    bindings_model_function_decl(
        b, "take_lead_u", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, lead_u)}}));
    bindings_model_function_decl(
        b, "take_float_or", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, float_or)}}));
    bindings_model_function_decl(
        b, "take_holder", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, holder)}}));
    bindings_model_function_decl(
        b, "take_arr", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, arr)}}));
    bindings_model_function_decl(b, "make_float_u", bindings_model_function(a, float_u_type, false));
    bindings_model_function_decl(
        b, "call_float",
        bindings_model_function(
            a, nullptr, false,
            {{"cb", bindings_model_pointer(a, bindings_model_function(a, nullptr, false, {{"", float_u_type}}))}}));
    bindings_model_function_decl(
        b, "take_named", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, named)}}));
    bindings_model_function_decl(
        b, "take_split", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, split)}}));
    bindings_model_function_decl(
        b, "take_wide", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, wide)}}));
    bindings_model_function_decl(
        b, "take_wide_lead", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, wide_lead)}}));
    bindings_model_function_decl(
        b, "take_b3", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, b3)}}));
    bindings_model_function_decl(
        b, "take_enum_u", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, enum_u)}}));
    bindings_model_function_decl(
        b, "take_td_u", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, td_u)}}));
    bindings_model_function_decl(
        b, "take_bool_u", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, bool_u)}}));
    bindings_model_function_decl(
        b, "take_anon_u", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, anon_u)}}));
    bindings_model_function_decl(
        b, "take_long_float_u",
        bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, long_float_u)}}));
    bindings_model_function_decl(
        b, "take_ints_arr", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, ints_arr)}}));
    bindings_model_function_decl(
        b, "take_long_or_pair",
        bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, long_or_pair)}}));
    bindings_model_function_decl(
        b, "take_anon_after",
        bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, anon_after)}}));
    bindings_model_function_decl(
        b, "take_held_int", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, held_int)}}));
    bindings_model_function_decl(
        b, "take_held_named", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, held_named)}}));
    bindings_model_function_decl(
        b, "by_pointer", bindings_model_function(a, nullptr, false, {{"p", bindings_model_pointer(a, float_u_type)}}));
    bindings_model_function_decl(
        b, "take_ftl",
        bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, float_then_long)}}));
    bindings_model_function_decl(
        b, "take_sti", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, short_then_int)}}));
    bindings_model_function_decl(
        b, "take_fz", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, fz)}}));
    bindings_model_function_decl(
        b, "take_fzl", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, fzl)}}));
    // Only unnamed bit-fields, over 16 bytes: in memory for System V's C,
    // as Rig passes them, and as nothing for arm64's.
    s32 b160 = bindings_model_record(b, DECL_STRUCT, "B160", 20, 1);
    for (s64 i = 0; i < 5; i++) bindings_model_field(b, b160, "", int_type, i * 32, 32);
    bindings_model_function_decl(
        b, "take_b160", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, b160)}}));
    // A union of a float and a struct of only unnamed bit-fields, itself and
    // held beside a float: floats alone to arm64's C too, in float
    // registers, unless the struct is the larger, OrMore.
    s32 none32 = bindings_model_record(b, DECL_STRUCT, "None32", 4, 1);
    bindings_model_field(b, none32, "", int_type, 0, 32);
    s32 none64 = bindings_model_record(b, DECL_STRUCT, "None64", 8, 1);
    bindings_model_field(b, none64, "", long_type, 0, 64);
    s32 or_none = bindings_model_record(b, DECL_UNION, "OrNone", 4, 4);
    bindings_model_field(b, or_none, "f", float_type, 0);
    bindings_model_field(b, or_none, "b", bindings_model_named(a, none32), 0);
    s32 held_or = bindings_model_record(b, DECL_STRUCT, "HeldOr", 8, 4);
    bindings_model_field(b, held_or, "u", bindings_model_named(a, or_none), 0);
    bindings_model_field(b, held_or, "g", float_type, 32);
    s32 or_more = bindings_model_record(b, DECL_UNION, "OrMore", 8, 4);
    bindings_model_field(b, or_more, "f", float_type, 0);
    bindings_model_field(b, or_more, "b", bindings_model_named(a, none64), 0);
    bindings_model_function_decl(
        b, "take_or_none", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, or_none)}}));
    bindings_model_function_decl(
        b, "take_held_or", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, held_or)}}));
    bindings_model_function_decl(
        b, "take_or_more", bindings_model_function(a, nullptr, false, {{"v", bindings_model_named(a, or_more)}}));
}

// System V's C passes a struct or union of up to 16 bytes by its
// eightbytes' classes, ignoring unnamed bit-fields, where Rig counts a run
// of bit-fields' bytes as an integer's: an eightbyte that holds only floats,
// or nothing, beside unnamed bit-fields goes in a float register, or not at
// all, in C, and in an integer one in Rig. With a System V target, a
// function passing such a record by value, as a parameter or its result,
// inside a function pointer, held by another, as an array's element or in
// an anonymous member, at any offset, is skipped; one where an integer, a
// _Bool, an enum, a typedef's int or a named bit-field shares the
// eightbyte, or of over 16 bytes, is bound, as is one taking a pointer. A
// struct of unnamed bit-fields alone keeps the empty struct's reason. A
// struct whose run is split is skipped exactly when one run would make it
// so: by FloatThenLong's first eightbyte, not ShortThenInt's. A run of : 0
// bit-fields alone counts by the bytes it keeps: none for FZ, whose
// function is bound, and from where f ends for FZL, whose isn't. With
// Windows' target, whose C passes by size alone, nothing is skipped. With
// arm64's, whose C passes a run's bytes as an integer's, as Rig does, only
// what holds nothing but unnamed bit-fields is, of any size, and what holds
// floats alone beside such a struct, which that C ignores.
TEST(skips_unnamed_bitfields_by_value) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_model_unnamed_by_value(&a, &b, true);
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b),
              "take_float_u: it passes 'FloatU', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_lead_u: it passes 'LeadU', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_float_or: it passes 'FloatOr', which System V's C passes without its unnamed bit-fields, by "
              "value\n"
              "take_holder: it passes 'FloatHolder', which System V's C passes without its unnamed bit-fields, by "
              "value\n"
              "take_arr: it passes 'FloatArr', which System V's C passes without its unnamed bit-fields, by value\n"
              "make_float_u: it passes 'FloatU', which System V's C passes without its unnamed bit-fields, by value\n"
              "call_float: it passes 'FloatU', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_b3: it passes 'B3', an empty struct, by value\n"
              "take_anon_u: it passes 'AnonU', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_long_float_u: it passes 'LongFloatU', which System V's C passes without its unnamed bit-fields, "
              "by value\n"
              "take_ints_arr: it passes 'IntsArr', which System V's C passes without its unnamed bit-fields, by "
              "value\n"
              "take_long_or_pair: it passes 'LongOrPair', which System V's C passes without its unnamed bit-fields, "
              "by value\n"
              "take_anon_after: it passes 'AnonAfter', which System V's C passes without its unnamed bit-fields, by "
              "value\n"
              "take_ftl: it passes 'FloatThenLong', which System V's C passes without its unnamed bit-fields, by "
              "value\n"
              "take_fzl: it passes 'FZL', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_or_none: it passes 'OrNone', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_held_or: it passes 'HeldOr', which System V's C passes without its unnamed bit-fields, by value\n"
              "take_or_more: it passes 'OrMore', which System V's C passes without its unnamed bit-fields, by "
              "value\n");
    Bindings windows = {};
    bindings_model_unnamed_by_value(&a, &windows, false);
    bindings_model_name(&a, &windows);
    CHECK_STR(bindings_model_skipped(&a, &windows), "");
    Bindings arm64 = {};
    bindings_model_unnamed_by_value(&a, &arm64, false);
    arm64.aapcs64 = true;
    bindings_model_name(&a, &arm64);
    CHECK_STR(bindings_model_skipped(&a, &arm64),
              "take_b3: it passes 'B3', an empty struct, by value\n"
              "take_b160: it passes 'B160', an empty struct, by value\n"
              "take_or_none: it passes 'OrNone', which arm64's C passes without its unnamed bit-fields, by value\n"
              "take_held_or: it passes 'HeldOr', which arm64's C passes without its unnamed bit-fields, by value\n");
    arena_free(&a);
}

// An enum of an integer type Rig has none for, C23's enum E : __int128, is
// skipped with that type's reason, and so is what uses it by value: by its
// name when it has one; an enum with no name, which is written as its type,
// by its type's own reason. What uses only a pointer to one with a name is
// skipped too, as for any skipped declaration.
TEST(skips_enum_unknown_integer) {
    Arena a = arena_make();
    Bindings b = {};
    // Of 16 bytes, as clang gives __int128's size.
    C_Type *int128 = bindings_model_unsupported(&a, "__int128");
    C_Type *uint128 = bindings_model_unsupported(&a, "unsigned __int128");
    int128->size = uint128->size = 16;
    s32 wide = bindings_model_enum(&b, "Wide", int128, {"WIDE_A"}, {1});
    s32 lone = bindings_model_enum(&b, "", uint128, {"LONE_A"}, {2});
    bindings_model_function_decl(&b, "f",
                                 bindings_model_function(&a, nullptr, false, {{"e", bindings_model_named(&a, wide)}}));
    bindings_model_function_decl(&b, "g", bindings_model_function(&a, bindings_model_named(&a, wide), false));
    bindings_model_function_decl(&b, "h",
                                 bindings_model_function(&a, nullptr, false, {{"e", bindings_model_named(&a, lone)}}));
    s32 s = bindings_model_record(&b, DECL_STRUCT, "S", 16, 16);
    bindings_model_field(&b, s, "l", bindings_model_named(&a, lone), 0);
    bindings_model_function_decl(&b, "ok", bindings_model_function(&a, nullptr, false,
                                                                   {{"x", bindings_model_int(&a, 4, true)}}));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b),
              "Wide: '__int128', which Rig has no type for\n"
              "enum { LONE_A }: 'unsigned __int128', which Rig has no type for\n"
              "f: it uses 'Wide', which is skipped\n"
              "g: it uses 'Wide', which is skipped\n"
              "h: 'unsigned __int128', which Rig has no type for\n"
              "S: 'unsigned __int128', which Rig has no type for\n");
    CHECK_STR(bindings_model_body(&a, &b), "ok :: (x: s32) #foreign lib;\n");
    arena_free(&a);
}

// A function's symbol, the name the library exports it by: one an asm
// label gives, int f(int) __asm__("f_v2");, is its #foreign string, and so
// is one Rig renames, its own name then; an overloadable function, whose
// name is mangled, is skipped, and so is one whose asm label Rig's literals
// can't write, or lacks the '_' of macOS's C symbols. A symbol that is its
// Rig name isn't written again.
TEST(function_symbols) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    s32 labelled = bindings_model_function_decl(&b, "foo", bindings_model_function(&a, int_type, false));
    b.decls[labelled].symbol = str("foo_v2");
    s32 kept = bindings_model_function_decl(&b, "context", bindings_model_function(&a, nullptr, false));
    b.decls[kept].symbol = str("ctx@\"v\\1");
    s32 same = bindings_model_function_decl(&b, "same", bindings_model_function(&a, nullptr, false));
    b.decls[same].symbol = str("same");
    s32 over = bindings_model_function_decl(&b, "over", bindings_model_function(&a, nullptr, false));
    b.decls[over].mangled = true;
    s32 control = bindings_model_function_decl(&b, "control", bindings_model_function(&a, nullptr, false));
    b.decls[control].symbol = str("a\x01" "b");
    s32 unprefixed = bindings_model_function_decl(&b, "unprefixed", bindings_model_function(&a, nullptr, false));
    b.decls[unprefixed].label_unprefixed = true;
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b),
              "over: an overloadable function, which the library exports by a mangled name\n"
              "control: its asm label is a string Rig's literals can't write\n"
              "unprefixed: its asm label doesn't start with '_', as every C symbol Rig calls on macOS does\n");
    CHECK_STR(bindings_model_body(&a, &b), "foo :: () -> s32 #foreign lib \"foo_v2\";\n"
                                           "context_ :: () #foreign lib \"ctx@\\\"v\\\\1\";\n"
                                           "same :: () #foreign lib;\n");
    arena_free(&a);
}

// A macro's float (spec 10.10): the shortest text that reads back as the
// same float32 or float64, a float literal always.
TEST(float_text) {
    Arena a = arena_make();
    CHECK_STR(bindings_float_text(&a, 3.1415927410125732, true), "3.1415927");
    CHECK_STR(bindings_float_text(&a, 3.1415927410125732, false), "3.1415927410125732");
    CHECK_STR(bindings_float_text(&a, 0.5, false), "0.5");
    CHECK_STR(bindings_float_text(&a, 0.5, true), "0.5");
    CHECK_STR(bindings_float_text(&a, 1e-05, false), "1e-05");
    CHECK_STR(bindings_float_text(&a, 100.0, false), "100.0");
    CHECK_STR(bindings_float_text(&a, 1e+20, false), "1e+20");
    CHECK_STR(bindings_float_text(&a, -2.0, true), "-2.0");
    CHECK_STR(bindings_float_text(&a, (f64)(1.0f / 3), true), "0.33333334");
    CHECK_STR(bindings_float_text(&a, 0.017453292519943295, false), "0.017453292519943295");
    arena_free(&a);
}

// A macro's string (spec 10.10): Rig's escapes, other bytes as they are,
// and a control byte Rig's literals can't write refused.
TEST(string_text) {
    Arena a = arena_make();
    String text = {};
    CHECK(bindings_string_text(&a, str("a\"b\\c\n\t\r"), &text));
    CHECK_STR(text, "\"a\\\"b\\\\c\\n\\t\\r\"");
    CHECK(bindings_string_text(&a, str("caf\xc3\xa9 \x7f"), &text));
    CHECK_STR(text, "\"caf\xc3\xa9 \x7f\"");
    CHECK(bindings_string_text(&a, str(""), &text));
    CHECK_STR(text, "\"\"");
    CHECK(!bindings_string_text(&a, str("a\x01"), &text));
    CHECK(!bindings_string_text(&a, str("\x1b[0m"), &text));
    arena_free(&a);
}

// The header comment (spec 10.10): the version, the library, the options
// file's name, the clang arguments (an empty one, and one holding a space,
// a quote or a control byte, in quotes, the byte as \xHH), and the skipped
// list; none and nothing when so.
TEST(header_comment) {
    Arena a = arena_make();
    Bindings b = {};
    b.header_name = str("raylib.h");
    s32 empty = bindings_model_macro(&b, "RAYLIB_H", VALUE_INT);
    b.decls[empty].skip_reason = str("an empty macro");
    s32 answer = bindings_model_macro(&b, "ANSWER", VALUE_INT);
    b.decls[answer].value.i = 42;
    bindings_model_name(&a, &b, "raylib");
    Bindings_Header h = {};
    h.library = str("raylib");
    h.options_name = str("raylib.options");
    h.version = str("1.2.3");
    array_add(&h.clang_args, str("-nostdlibinc"));
    array_add(&h.clang_args, str("-DNAME=\"a b\""));
    array_add(&h.clang_args, str("-DX=\"y\""));
    array_add(&h.clang_args, str(""));
    array_add(&h.clang_args, str("-DA=\tb"));
    array_add(&h.clang_args, str("-DA=x\x7fy"));      // DEL is a control byte too
    array_add(&h.clang_args, str("-IC:\\My Dir\\"));  // a \ in quotes is \\, so the quote ends it
    array_add(&h.clang_args, str("-IC:\\inc"));       // and out of them stays as it is
    CHECK_STR(bindings_text(&a, &b, &h),
              "// Bindings of raylib.h for Rig, made by rig bindings 1.2.3: make them again rather than edit them.\n"
              "// library: raylib\n"
              "// options: raylib.options\n"
              "// clang arguments: -nostdlibinc \"-DNAME=\\\"a b\\\"\" \"-DX=\\\"y\\\"\" \"\" \"-DA=\\x09b\" "
              "\"-DA=x\\x7fy\" \"-IC:\\\\My Dir\\\\\" -IC:\\inc\n"
              "//\n"
              "// skipped:\n"
              "//   RAYLIB_H: an empty macro\n"
              "\n"
              "ANSWER :: 42;\n");
    array_free(&h.clang_args);

    Bindings none = {};
    none.header_name = str("empty.h");
    bindings_model_name(&a, &none, "e");
    Bindings_Header plain = {};
    plain.library = str("e");
    plain.version = str("1.2.3");
    CHECK_STR(bindings_text(&a, &none, &plain),
              "// Bindings of empty.h for Rig, made by rig bindings 1.2.3: make them again rather than edit them.\n"
              "// library: e\n"
              "// options: none\n"
              "// clang arguments: none\n"
              "//\n"
              "// skipped: nothing\n");
    arena_free(&a);
}

// Macros' constants (spec 10.10): integers, signed and unsigned, floats at
// their precision, strings, and compound literals typed by their struct
// (through its typedef too), a nested one .{} for a struct field and .[]
// for an array's.
TEST(macro_constants) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    s32 vec = bindings_model_record(&b, DECL_STRUCT, "Vec", 8, 4);
    bindings_model_field(&b, vec, "x", bindings_model_float(&a, 4), 0);
    bindings_model_field(&b, vec, "y", bindings_model_float(&a, 4), 32);
    s32 vec_typedef = bindings_model_typedef(&b, "Vec", bindings_model_named(&a, vec));
    s32 row = bindings_model_record(&b, DECL_STRUCT, "Row", 20, 4);
    bindings_model_field(&b, row, "v", bindings_model_array(&a, int_type, 3), 0);
    bindings_model_field(&b, row, "at", bindings_model_named(&a, vec_typedef), 96);
    struct Number {
        const char *name;
        C_Value_Kind kind;
        s64 i;
        u64 u;
        f64 f;
    };
    Number numbers[] = {
        {"NEGV", VALUE_INT, -3, 0, 0},
        {"BIGV", VALUE_UNSIGNED, 0, 18446744073709551615ull, 0},
        {"PI", VALUE_FLOAT32, 0, 0, 3.1415927410125732},
        {"RATIO", VALUE_FLOAT64, 0, 0, 0.5},
    };
    for (const Number &n : numbers) {
        s32 m = bindings_model_macro(&b, n.name, n.kind);
        b.decls[m].value.i = n.i;
        b.decls[m].value.u = n.u;
        b.decls[m].value.f = n.f;
    }
    s32 name = bindings_model_macro(&b, "NAME", VALUE_STRING);
    b.decls[name].value.s = str("ru\"les");
    // ROW: (Row){ { 4, 5, 6 }, { 1.5f, 2.0f } }.
    s32 literal = bindings_model_macro(&b, "ROW", VALUE_LITERAL);
    C_Value array = {}, inner = {}, number = {};
    array.kind = VALUE_LITERAL;
    array.type_decl = -1;
    number.kind = VALUE_INT;
    for (s64 k = 4; k <= 6; k++) {
        number.i = k;
        array_add(&array.elements, number);
    }
    inner.kind = VALUE_LITERAL;
    inner.type_decl = vec_typedef;
    number.kind = VALUE_FLOAT32;
    number.f = 1.5;
    array_add(&inner.elements, number);
    number.f = 2.0;
    array_add(&inner.elements, number);
    b.decls[literal].value.type_decl = row;
    array_add(&b.decls[literal].value.elements, array);
    array_add(&b.decls[literal].value.elements, inner);
    // ORIGIN: (Vec){ 0 }, written with the typedef.
    s32 origin = bindings_model_macro(&b, "ORIGIN", VALUE_LITERAL);
    b.decls[origin].value.type_decl = vec_typedef;
    number.f = 0;
    array_add(&b.decls[origin].value.elements, number);
    array_add(&b.decls[origin].value.elements, number);
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b), "Vec :: struct {\n"
                                           "    x: float32;\n"
                                           "    y: float32;\n"
                                           "}\n"
                                           "\n"
                                           "Row :: struct {\n"
                                           "    v: [3]s32;\n"
                                           "    at: Vec;\n"
                                           "}\n"
                                           "\n"
                                           "NEGV :: -3;\n"
                                           "BIGV :: 18446744073709551615;\n"
                                           "PI :: 3.1415927;\n"
                                           "RATIO :: 0.5;\n"
                                           "NAME :: \"ru\\\"les\";\n"
                                           "ROW :: Row.{.[4, 5, 6], .{1.5, 2.0}};\n"
                                           "ORIGIN :: Vec.{0.0, 0.0};\n");
    arena_free(&a);
}

// The same model gives the same bytes every time, and the file ends with
// one line break.
TEST(deterministic) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    s32 s = bindings_model_record(&b, DECL_STRUCT, "S", 8, 4);
    bindings_model_field(&b, s, "a", int_type, 0);
    bindings_model_field(&b, s, "b", int_type, 32);
    bindings_model_function_decl(&b, "f",
                                 bindings_model_function(&a, int_type, false, {{"s", bindings_model_named(&a, s)}}));
    s32 m = bindings_model_macro(&b, "M", VALUE_INT);
    b.decls[m].value.i = 1;
    bindings_model_name(&a, &b);
    String first = bindings_model_text(&a, &b);
    String second = bindings_model_text(&a, &b);
    CHECK(string_eq(first, second));
    CHECK(first.count > 1 && first.data[first.count - 1] == '\n' && first.data[first.count - 2] != '\n');
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// The options file (bindings_read_options, bindings_apply_options, spec
// 10.10 and Appendix A.5): its lines read, and applied to models made by
// hand.

// The options of `text`, read as the file dir/my.options: whether they
// were, the lines in *options (a heap array the caller frees), the mistake
// in *error.
static bool bindings_test_options(Arena *a, const char *text, Array<Bindings_Option> *options, String *error) {
    *options = {};
    *error = {};
    return bindings_read_options(a, str("dir/my.options"), str(text), preload_public_names(a), options, error);
}

// Every form of the options file's grammar (spec A.5), read as rig.lock's
// lines are: a UTF-8 byte-order mark first, comments, an indented one too,
// and blank lines skipped, words split at spaces and tabs, CRLF line
// breaks, and a last line with none. A line with a tag and one without for
// the same name are for two targets, so both are read; so are a type
// line's procedure type, its ',' and ':' inside its parentheses, and C
// names that are Rig keywords.
TEST(options_read) {
    Arena a = arena_make();
    Array<Bindings_Option> options = {};
    String error = {};
    CHECK(bindings_test_options(&a,
                                "\xEF\xBB\xBF# raylib's options\r\n"
                                "\r\n"
                                "skip TraceLog\r\n"
                                "skip\tstruct  rAudioBuffer\n"
                                " \t \n"
                                "type IsKeyDown.key KeyboardKey\n"
                                "  type GetColor.return Color\n"
                                "type Camera.up *Vector3\n"
                                "type SetKeys.arg2 [4]u8\n"
                                "type SetCallback.cb (level:s32,text:*u8)->bool#c_call\n"
                                "rename CloseWindow close_window\r\n"
                                "rename union U Either\n"
                                "   # rename enum E Mode\n"
                                "rename enum E Mode\n"
                                "skip stat\n"
                                "skip context\n"
                                "type context.cast u32\n"
                                "skip struct stat",
                                &options, &error));
    CHECK_STR(error, "");
    struct Expected {
        Option_Kind kind;
        s32 line;
        const char *tag, *name, *member, *value;
    };
    const Expected expected[] = {
        {OPTION_SKIP, 3, "", "TraceLog", "", ""},
        {OPTION_SKIP, 4, "struct", "rAudioBuffer", "", ""},
        {OPTION_TYPE, 6, "", "IsKeyDown", "key", "KeyboardKey"},
        {OPTION_TYPE, 7, "", "GetColor", "return", "Color"},
        {OPTION_TYPE, 8, "", "Camera", "up", "*Vector3"},
        {OPTION_TYPE, 9, "", "SetKeys", "arg2", "[4]u8"},
        {OPTION_TYPE, 10, "", "SetCallback", "cb", "(level:s32,text:*u8)->bool#c_call"},
        {OPTION_RENAME, 11, "", "CloseWindow", "", "close_window"},
        {OPTION_RENAME, 12, "union", "U", "", "Either"},
        {OPTION_RENAME, 14, "enum", "E", "", "Mode"},
        {OPTION_SKIP, 15, "", "stat", "", ""},
        {OPTION_SKIP, 16, "", "context", "", ""},
        {OPTION_TYPE, 17, "", "context", "cast", "u32"},
        {OPTION_SKIP, 18, "struct", "stat", "", ""},
    };
    CHECK_EQ(options.count, (s64)(sizeof expected / sizeof expected[0]));
    for (s64 i = 0; i < options.count && i < (s64)(sizeof expected / sizeof expected[0]); i++) {
        const Bindings_Option *o = &options[i];
        CHECK(o->kind == expected[i].kind);
        CHECK_EQ(o->line, expected[i].line);
        CHECK_STR(o->tag, expected[i].tag);
        CHECK_STR(o->name, expected[i].name);
        CHECK_STR(o->member, expected[i].member);
        CHECK_STR(o->value, expected[i].value);
    }
    array_free(&options);

    // A file of nothing but comments and blank lines, or empty, has none.
    CHECK(bindings_test_options(&a, "# nothing\n\n", &options, &error));
    CHECK_EQ(options.count, 0);
    CHECK(bindings_test_options(&a, "", &options, &error));
    CHECK_EQ(options.count, 0);
    arena_free(&a);
}

// Each of the options file's own mistakes (spec 10.10), with its line, the
// file named as given: an unknown option, a line of the wrong words, a type
// that isn't one or could reach past its place, a '-' or '>' outside ->, a
// Rig name that isn't one or that Rig keeps for itself, and a second line
// for one target.
TEST(options_errors) {
    Arena a = arena_make();
    struct Case {
        const char *text, *error;
    };
    const Case cases[] = {
        {"skp TraceLog\n", "dir/my.options:1: unknown option 'skp'; the options are skip, type and rename"},
        {"Skip TraceLog\n", "dir/my.options:1: unknown option 'Skip'; the options are skip, type and rename"},
        {"\n# a comment\nskip\n", "dir/my.options:3: 'skip' takes one C name, as in skip TraceLog"},
        {"skip a b\n", "dir/my.options:1: 'skip' takes one C name, as in skip TraceLog"},
        {"skip struct\n", "dir/my.options:1: 'skip' takes one C name, as in skip TraceLog"},
        {"skip class Foo\n", "dir/my.options:1: 'skip' takes one C name, as in skip TraceLog"},
        {"skip 3d\n", "dir/my.options:1: 'skip' takes one C name, as in skip TraceLog"},
        {"skip struct a b\n", "dir/my.options:1: 'skip' takes one C name, as in skip TraceLog"},
        {"type f.x\n",
         "dir/my.options:1: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey"},
        {"type f u8\n",
         "dir/my.options:1: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey"},
        {"type .x u8\n",
         "dir/my.options:1: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey"},
        {"type f. u8\n",
         "dir/my.options:1: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey"},
        {"type f.x.y u8\n",
         "dir/my.options:1: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey"},
        {"type f.x u8 s8\n",
         "dir/my.options:1: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey"},
        {"type f.x s32;\n", "dir/my.options:1: 's32;' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x s32,y:s32\n", "dir/my.options:1: 's32,y:s32' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x s32)\n", "dir/my.options:1: 's32)' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x (s32\n", "dir/my.options:1: '(s32' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x [2)s32\n", "dir/my.options:1: '[2)s32' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x {}\n", "dir/my.options:1: '{}' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x [#run(g())]u8\n", "dir/my.options:1: '[#run(g())]u8' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x s32//\n", "dir/my.options:1: 's32//' isn't one Rig type, as in *Color or [4]u8"},
        // -> only as a pair: a '-' or a '>' alone isn't part of a type.
        {"type f.x -s32\n", "dir/my.options:1: '-s32' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x s32>\n", "dir/my.options:1: 's32>' isn't one Rig type, as in *Color or [4]u8"},
        {"type f.x ()-\n", "dir/my.options:1: '()-' isn't one Rig type, as in *Color or [4]u8"},
        {"rename a\n",
         "dir/my.options:1: 'rename' takes a C name and a Rig name, as in rename CloseWindow close_window"},
        {"rename a b c\n",
         "dir/my.options:1: 'rename' takes a C name and a Rig name, as in rename CloseWindow close_window"},
        {"rename struct a\n",
         "dir/my.options:1: 'rename' takes a C name and a Rig name, as in rename CloseWindow close_window"},
        {"rename a close-window\n", "dir/my.options:1: 'close-window' isn't a Rig name"},
        {"rename a context\n", "dir/my.options:1: 'context' is a Rig keyword; a name needs another"},
        {"rename struct a cast\n", "dir/my.options:1: 'cast' is a Rig keyword; a name needs another"},
        {"rename a u8\n", "dir/my.options:1: 'u8' is Rig's own type; a name needs another"},
        {"rename a OS\n", "dir/my.options:1: 'OS' is predeclared in Rig; a name needs another"},
        {"rename a size_of\n", "dir/my.options:1: 'size_of' is predeclared in Rig; a name needs another"},
        {"rename a Any\n", "dir/my.options:1: 'Any' is declared by Preload; a name needs another"},
        {"rename a main\n", "dir/my.options:1: 'main' is where a Rig program starts; a name needs another"},
        {"rename a __rig_a\n",
         "dir/my.options:1: '__rig_a' starts with __rig_, as the compiler's own names do; a name needs another"},
        {"skip TraceLog\nskip TraceLog\n", "dir/my.options:2: 'TraceLog' is skipped on line 1 already"},
        {"skip X\n\nrename X Y\n", "dir/my.options:3: 'X' is skipped on line 1 already"},
        {"rename X Y\nskip X\n", "dir/my.options:2: 'X' is renamed on line 1 already"},
        {"rename struct X Y\nrename struct X Z\n", "dir/my.options:2: 'struct X' is renamed on line 1 already"},
        {"type f.x u8\ntype f.x s8\n", "dir/my.options:2: 'f.x' is given a type on line 1 already"},
    };
    for (const Case &c : cases) {
        Array<Bindings_Option> options = {};
        String error = {};
        CHECK(!bindings_test_options(&a, c.text, &options, &error));
        CHECK_STR(error, c.error);
        array_free(&options);
    }
    arena_free(&a);
}

// The model options_apply applies its options to, as a header would give
// it:
//   typedef struct Vector2 { float x, y; } Vector2;
//   typedef struct Pair_s { int a, b; } Pair_t;
//   struct Hidden { int h; };
//   typedef enum { KEY_NULL = 0, KEY_A = 65 } KeyboardKey;
//   typedef struct Camera { Vector2 position; int mode; } Camera;
//   typedef void (*Log)(int level, va_list args);
//   void TraceLog(int level, const char *text, ...);
//   void SetLog(Log log);
//   int IsKeyDown(int key);
//   int GetKeyPressed(void);
//   void SetKeys(int, int);
//   void CloseWindow(void);
//   Vector2 GetMousePosition(void);
//   int UsePair(Pair_t pair);
//   void UseHidden(struct Hidden *hidden);
//   struct stat { long long st_size; };
//   int stat(const char *path, struct stat *buf);
//   #define RL_VERSION "6.2"
static void bindings_options_model(Arena *a, Bindings *b) {
    C_Type *int_type = bindings_model_int(a, 4, true), *float_type = bindings_model_float(a, 4);
    s32 vector2 = bindings_model_record(b, DECL_STRUCT, "Vector2", 8, 4);
    bindings_model_field(b, vector2, "x", float_type, 0);
    bindings_model_field(b, vector2, "y", float_type, 32);
    s32 vector2_t = bindings_model_typedef(b, "Vector2", bindings_model_named(a, vector2));
    s32 pair = bindings_model_record(b, DECL_STRUCT, "Pair_s", 8, 4);
    bindings_model_field(b, pair, "a", int_type, 0);
    bindings_model_field(b, pair, "b", int_type, 32);
    s32 pair_t = bindings_model_typedef(b, "Pair_t", bindings_model_named(a, pair));
    s32 hidden = bindings_model_record(b, DECL_STRUCT, "Hidden", 4, 4);
    bindings_model_field(b, hidden, "h", int_type, 0);
    s32 keys = bindings_model_enum(b, "", bindings_model_int(a, 4, false), {"KEY_NULL", "KEY_A"}, {0, 65});
    bindings_model_typedef(b, "KeyboardKey", bindings_model_named(a, keys));
    s32 camera = bindings_model_record(b, DECL_STRUCT, "Camera", 12, 4);
    bindings_model_field(b, camera, "position", bindings_model_named(a, vector2_t), 0);
    bindings_model_field(b, camera, "mode", int_type, 64);
    bindings_model_typedef(b, "Camera", bindings_model_named(a, camera));
    s32 log = bindings_model_typedef(
        b, "Log",
        bindings_model_pointer(a, bindings_model_function(a, nullptr, false,
                                                          {{"level", int_type},
                                                           {"args", bindings_model_type(a, C_VA_LIST)}})));
    bindings_model_function_decl(
        b, "TraceLog",
        bindings_model_function(a, nullptr, true,
                                {{"level", int_type}, {"text", bindings_model_pointer(a, bindings_model_char(a))}}));
    bindings_model_function_decl(b, "SetLog",
                                 bindings_model_function(a, nullptr, false, {{"log", bindings_model_named(a, log)}}));
    bindings_model_function_decl(b, "IsKeyDown", bindings_model_function(a, int_type, false, {{"key", int_type}}));
    bindings_model_function_decl(b, "GetKeyPressed", bindings_model_function(a, int_type, false));
    bindings_model_function_decl(b, "SetKeys",
                                 bindings_model_function(a, nullptr, false, {{"", int_type}, {"", int_type}}));
    bindings_model_function_decl(b, "CloseWindow", bindings_model_function(a, nullptr, false));
    bindings_model_function_decl(b, "GetMousePosition",
                                 bindings_model_function(a, bindings_model_named(a, vector2_t), false));
    bindings_model_function_decl(
        b, "UsePair", bindings_model_function(a, int_type, false, {{"pair", bindings_model_named(a, pair_t)}}));
    bindings_model_function_decl(
        b, "UseHidden",
        bindings_model_function(a, nullptr, false,
                                {{"hidden", bindings_model_pointer(a, bindings_model_named(a, hidden))}}));
    s32 stat = bindings_model_record(b, DECL_STRUCT, "stat", 8, 8);
    bindings_model_field(b, stat, "st_size", bindings_model_int(a, 8, true), 0);
    bindings_model_function_decl(
        b, "stat",
        bindings_model_function(a, int_type, false,
                                {{"path", bindings_model_pointer(a, bindings_model_char(a))},
                                 {"buf", bindings_model_pointer(a, bindings_model_named(a, stat))}}));
    s32 version = bindings_model_macro(b, "RL_VERSION", VALUE_STRING);
    b->decls[version].value.s = str("6.2");
    // The C spellings and sizes the reader gives, which the layout check
    // compares the options' types with: the parameters, results and fields
    // options_apply gives one.
    for (s64 i = 0; i < b->decls.count; i++) {
        Bind_Decl *d = &b->decls[i];
        for (s64 k = 0; d->kind == DECL_FUNCTION && k < d->type->params.count; k++) {
            C_Param *p = &d->type->params[k];
            bool pointer = p->type->kind == C_POINTER || p->type->kind == C_NAMED;  // Log is a pointer
            p->spelling = str(pointer ? "Log" : "int");
            p->size = pointer ? 8 : 4;
        }
        d->result_spelling = str("int");
        d->result_size = 4;
        for (s64 k = 0; k < d->fields.count; k++) {
            d->fields[k].spelling = str("int");
            d->fields[k].size = 4;
        }
    }
}

// Each kind of option applied, then named and written: a skip of a
// function, of a struct by its tag, and of a struct written under its
// typedef's name by that name, each listed with its file's name and line,
// and what uses them skipped in turn; a type for a named parameter, an
// unnamed one (argN), a result, a struct's field, and a parameter whose C
// type is skipped, which its type binds; a rename of a function, which keeps
// its C name for #foreign, of a struct and its typedef, which its uses
// follow, of a macro and of an enum's member, in the enum and as its
// constant; and a rename with a tag beside one without for one name, each
// for its own declaration. Then, on models of their own: a line with a tag
// beside one of the other kind without; a type line taking away its C
// type's reason to be skipped, its skip's and its need of a system header's
// type; C names that are Rig keywords; renames and skips through typedefs;
// and a procedure type given to a result, and a type to a renamed function.
TEST(options_apply) {
    Arena a = arena_make();
    Bindings b = {};
    bindings_options_model(&a, &b);
    Array<Bindings_Option> options = {};
    String error = {};
    CHECK(bindings_test_options(&a,
                                "skip TraceLog\n"
                                "skip struct Hidden\n"
                                "skip Pair_t\n"
                                "type IsKeyDown.key KeyboardKey\n"
                                "type GetKeyPressed.return KeyboardKey\n"
                                "type SetKeys.arg2 KeyboardKey\n"
                                "type Camera.mode KeyboardKey\n"
                                "type SetLog.log *void\n"
                                "rename CloseWindow close_window\n"
                                "rename Vector2 Vec2\n"
                                "rename RL_VERSION RAYLIB_VERSION_TEXT\n"
                                "rename KEY_A KEY_LETTER_A\n"
                                "rename struct stat stat_t\n"
                                "rename stat file_stat\n",
                                &options, &error));
    CHECK(bindings_apply_options(&a, &b, str("dir/my.options"), options, &error));
    CHECK_STR(error, "");
    CHECK_STR(b.options_shown, "dir/my.options");
    CHECK_EQ(b.options.count, options.count);
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b), "Pair_t: skipped by my.options:3\n"
                                              "Hidden: skipped by my.options:2\n"
                                              "Log: it takes a va_list\n"
                                              "TraceLog: skipped by my.options:1\n"
                                              "UsePair: it uses 'Pair_t', which is skipped\n"
                                              "UseHidden: it uses 'Hidden', which is skipped\n");
    CHECK_STR(bindings_model_body(&a, &b), "Vec2 :: struct {\n"
                                           "    x: float32;\n"
                                           "    y: float32;\n"
                                           "}\n"
                                           "\n"
                                           "KeyboardKey :: enum s32 {\n"
                                           "    KEY_NULL :: 0;\n"
                                           "    KEY_LETTER_A :: 65;\n"
                                           "}\n"
                                           "\n"
                                           "KEY_NULL :: 0;\n"
                                           "KEY_LETTER_A :: 65;\n"
                                           "\n"
                                           "Camera :: struct {\n"
                                           "    position: Vec2;\n"
                                           "    mode: KeyboardKey;\n"
                                           "}\n"
                                           "\n"
                                           "SetLog :: (log: *void) #foreign lib;\n"
                                           "IsKeyDown :: (key: KeyboardKey) -> s32 #foreign lib;\n"
                                           "GetKeyPressed :: () -> KeyboardKey #foreign lib;\n"
                                           "SetKeys :: (arg1: s32, arg2: KeyboardKey) #foreign lib;\n"
                                           "close_window :: () #foreign lib \"CloseWindow\";\n"
                                           "GetMousePosition :: () -> Vec2 #foreign lib;\n"
                                           "\n"
                                           "stat_t :: struct {\n"
                                           "    st_size: s64;\n"
                                           "}\n"
                                           "\n"
                                           "file_stat :: (path: *u8, buf: *stat_t) -> s32 #foreign lib \"stat\";\n"
                                           "RAYLIB_VERSION_TEXT :: \"6.2\";\n");
    // The text checks as Rig, with C's layouts.
    String diagnostics = {};
    CHECK(bindings_check_quiet(&a, &b, path_join(&a, bindings_test_directory(&a), str("options.rig")), str("lib"),
                               bindings_model_text(&a, &b), &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "");
    array_free(&options);

    // A typedef skipped that would be left out, as Rig's own type of its
    // name or naming void, is listed instead, and what uses it is skipped.
    Bindings own = {};
    s32 u8_t = bindings_model_typedef(&own, "u8", bindings_model_int(&a, 1, false));
    s32 glvoid = bindings_model_typedef(&own, "GLvoid", bindings_model_type(&a, C_VOID));
    bindings_model_function_decl(&own, "put",
                                 bindings_model_function(&a, nullptr, false, {{"c", bindings_model_named(&a, u8_t)}}));
    bindings_model_function_decl(&own, "flush", bindings_model_function(&a, bindings_model_named(&a, glvoid), false));
    CHECK(bindings_test_options(&a, "skip u8\nskip GLvoid\n", &options, &error));
    CHECK(bindings_apply_options(&a, &own, str("my.options"), options, &error));
    bindings_model_name(&a, &own);
    CHECK_STR(bindings_model_skipped(&a, &own), "u8: skipped by my.options:1\n"
                                                "GLvoid: skipped by my.options:2\n"
                                                "put: it uses 'u8', which is skipped\n"
                                                "flush: it uses 'GLvoid', which is skipped\n");
    array_free(&options);

    // A line with a tag takes the place of one without a tag of the other
    // kind, whatever their order: a skip of a function and its struct's
    // rename, or a rename of both and the struct's skip. On Windows the
    // options file's path has a \, which its name is after.
    //   struct stat { long long st_size; };
    //   int stat(const char *path);
    struct Tagged {
        const char *text, *skipped, *body;
    };
    const Tagged tagged[] = {
        {"skip stat\nrename struct stat stat_t\n", "stat: skipped by my.options:1\n",
         "stat_t :: struct {\n    st_size: s64;\n}\n"},
        {"rename struct stat stat_t\nskip stat\n", "stat: skipped by my.options:2\n",
         "stat_t :: struct {\n    st_size: s64;\n}\n"},
        {"rename stat file_stat\nskip struct stat\n", "stat: skipped by my.options:2\n",
         "file_stat :: (path: *u8) -> s32 #foreign lib \"stat\";\n"},
        {"skip struct stat\nrename stat file_stat\n", "stat: skipped by my.options:1\n",
         "file_stat :: (path: *u8) -> s32 #foreign lib \"stat\";\n"},
    };
    for (const Tagged &c : tagged) {
        Bindings two = {};
        s32 st = bindings_model_record(&two, DECL_STRUCT, "stat", 8, 8);
        bindings_model_field(&two, st, "st_size", bindings_model_int(&a, 8, true), 0);
        bindings_model_function_decl(
            &two, "stat",
            bindings_model_function(&a, bindings_model_int(&a, 4, true), false,
                                    {{"path", bindings_model_pointer(&a, bindings_model_char(&a))}}));
        CHECK(bindings_test_options(&a, c.text, &options, &error));
        CHECK(bindings_apply_options(&a, &two, str(HOST_IS_WINDOWS ? "dir\\my.options" : "dir/my.options"), options,
                                     &error));
        bindings_model_name(&a, &two);
        CHECK_STR(bindings_model_skipped(&a, &two), c.skipped);
        CHECK_STR(bindings_model_body(&a, &two), c.body);
        array_free(&options);
    }

    // A parameter, a result and a field given a type have none of their C
    // types' reasons to be skipped: a va_list, and long double.
    //   struct F { int n; long double big; };
    //   void vlog(const char *fmt, va_list args);
    //   long double ld(void);
    Bindings reasons = {};
    C_Type *long_double = bindings_model_unsupported(&a, "long double");
    s32 big = bindings_model_record(&reasons, DECL_STRUCT, "F", 32, 16);
    bindings_model_field(&reasons, big, "n", bindings_model_int(&a, 4, true), 0);
    bindings_model_field(&reasons, big, "big", long_double, 128);
    bindings_model_function_decl(&reasons, "vlog",
                                 bindings_model_function(&a, nullptr, false,
                                                         {{"fmt", bindings_model_pointer(&a, bindings_model_char(&a))},
                                                          {"args", bindings_model_type(&a, C_VA_LIST)}}));
    bindings_model_function_decl(&reasons, "ld", bindings_model_function(&a, long_double, false));
    CHECK(bindings_test_options(&a, "type vlog.args *void\ntype ld.return float64\ntype F.big float64\n", &options,
                                &error));
    CHECK(bindings_apply_options(&a, &reasons, str("my.options"), options, &error));
    bindings_model_name(&a, &reasons);
    CHECK_STR(bindings_model_skipped(&a, &reasons), "");
    CHECK_STR(bindings_model_body(&a, &reasons), "F :: struct {\n"
                                                 "    n: s32;\n"
                                                 "    big: float64;\n"
                                                 "}\n"
                                                 "\n"
                                                 "vlog :: (fmt: *u8, args: *void) #foreign lib;\n"
                                                 "ld :: () -> float64 #foreign lib;\n");
    array_free(&options);

    // Nor of a skip of what their C types name, a skipped typedef; nor do
    // they need a system header's type, which nothing else needs, so it
    // isn't written.
    //   typedef void (*Log)(int level, va_list args);
    //   struct H { Log cb; FILE *fp; };
    //   Log get_log(void);
    //   void use_file(FILE *fp);
    //   FILE, a system header's struct
    Bindings uses = {};
    s32 log = bindings_model_typedef(
        &uses, "Log",
        bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false,
                                                           {{"level", bindings_model_int(&a, 4, true)},
                                                            {"args", bindings_model_type(&a, C_VA_LIST)}})));
    s32 holder = bindings_model_record(&uses, DECL_STRUCT, "H", 16, 8);
    s32 file = bindings_model_record(&uses, DECL_STRUCT, "FILE", 8, 8);
    uses.decls[file].from_system = true;
    bindings_model_field(&uses, file, "handle", bindings_model_pointer(&a, bindings_model_type(&a, C_VOID)), 0);
    bindings_model_field(&uses, holder, "cb", bindings_model_named(&a, log), 0);
    bindings_model_field(&uses, holder, "fp", bindings_model_pointer(&a, bindings_model_named(&a, file)), 64);
    bindings_model_function_decl(&uses, "get_log", bindings_model_function(&a, bindings_model_named(&a, log), false));
    bindings_model_function_decl(
        &uses, "use_file",
        bindings_model_function(&a, nullptr, false, {{"fp", bindings_model_pointer(&a, bindings_model_named(&a, file))}}));
    CHECK(bindings_test_options(&a, "type H.cb *void\ntype H.fp *void\ntype get_log.return *void\ntype use_file.fp *void\n",
                                &options, &error));
    CHECK(bindings_apply_options(&a, &uses, str("my.options"), options, &error));
    bindings_model_name(&a, &uses);
    CHECK_STR(bindings_model_skipped(&a, &uses), "Log: it takes a va_list\n");
    CHECK_STR(bindings_model_body(&a, &uses), "H :: struct {\n"
                                              "    cb: *void;\n"
                                              "    fp: *void;\n"
                                              "}\n"
                                              "\n"
                                              "get_log :: () -> *void #foreign lib;\n"
                                              "use_file :: (fp: *void) #foreign lib;\n");
    array_free(&options);

    // A C name that is a Rig keyword is the options file's target by its C
    // name, which Rig writes with a trailing _.
    //   struct S { int context; };
    //   void context(int cast);
    //   void defer(void);
    //   void cast(void);
    Bindings keywords = {};
    s32 s = bindings_model_record(&keywords, DECL_STRUCT, "S", 4, 4);
    bindings_model_field(&keywords, s, "context", bindings_model_int(&a, 4, true), 0);
    bindings_model_function_decl(&keywords, "context",
                                 bindings_model_function(&a, nullptr, false, {{"cast", bindings_model_int(&a, 4, true)}}));
    bindings_model_function_decl(&keywords, "defer", bindings_model_function(&a, nullptr, false));
    bindings_model_function_decl(&keywords, "cast", bindings_model_function(&a, nullptr, false));
    CHECK(bindings_test_options(&a, "type S.context u32\ntype context.cast u32\nskip defer\nrename cast to_type\n",
                                &options, &error));
    CHECK(bindings_apply_options(&a, &keywords, str("my.options"), options, &error));
    CHECK_STR(error, "");
    bindings_model_name(&a, &keywords);
    CHECK_STR(bindings_model_skipped(&a, &keywords), "defer: skipped by my.options:3\n");
    CHECK_STR(bindings_model_body(&a, &keywords), "S :: struct {\n"
                                                  "    context_: u32;\n"
                                                  "}\n"
                                                  "\n"
                                                  "context_ :: (cast_: u32) #foreign lib \"context\";\n"
                                                  "to_type :: () #foreign lib \"cast\";\n");
    array_free(&options);

    // A struct written under its typedef's name takes the typedef's rename,
    // or its own; renamed both ways, to two names, it is written under its
    // own, and the typedef as an alias of it. A typedef of a struct's own
    // name, which keeps its tag for a use of it, is left out when both are
    // renamed, as it is when neither is, and listed once when both are
    // skipped.
    //   typedef struct Pair_s { int a, b; } Pair_t;
    //   int UsePair(Pair_t pair);
    //   struct X { int x; };
    //   typedef struct X X;
    //   void useX(struct X *x);
    //   void useX2(X *x);
    struct Renamed {
        const char *text, *skipped, *body;
    };
    const char *xs = "Y :: struct {\n"
                     "    x: s32;\n"
                     "}\n"
                     "\n"
                     "useX :: (x: *Y) #foreign lib;\n"
                     "useX2 :: (x: *Y) #foreign lib;\n";
    const Renamed renamed[] = {
        {"rename Pair_t P\nrename X Y\n", "",
         string_cstr(&a, string_printf(&a,
                                       "P :: struct {\n"
                                       "    a: s32;\n"
                                       "    b: s32;\n"
                                       "}\n"
                                       "\n"
                                       "UsePair :: (pair: P) -> s32 #foreign lib;\n"
                                       "\n%s",
                                       xs))},
        {"rename struct Pair_s Q\nrename X Y\n", "",
         string_cstr(&a, string_printf(&a,
                                       "Q :: struct {\n"
                                       "    a: s32;\n"
                                       "    b: s32;\n"
                                       "}\n"
                                       "\n"
                                       "UsePair :: (pair: Q) -> s32 #foreign lib;\n"
                                       "\n%s",
                                       xs))},
        {"rename Pair_t P\nrename struct Pair_s Q\nrename X Y\n", "",
         string_cstr(&a, string_printf(&a,
                                       "Q :: struct {\n"
                                       "    a: s32;\n"
                                       "    b: s32;\n"
                                       "}\n"
                                       "\n"
                                       "P :: Q;\n"
                                       "UsePair :: (pair: P) -> s32 #foreign lib;\n"
                                       "\n%s",
                                       xs))},
        {"skip X\nskip Pair_t\n",
         "Pair_t: skipped by my.options:2\n"
         "UsePair: it uses 'Pair_t', which is skipped\n"
         "X: skipped by my.options:1\n"
         "useX: it uses 'X', which is skipped\n"
         "useX2: it uses 'X', which is skipped\n",
         ""},
    };
    for (const Renamed &c : renamed) {
        Bindings pairs = {};
        C_Type *int_type = bindings_model_int(&a, 4, true);
        s32 pair = bindings_model_record(&pairs, DECL_STRUCT, "Pair_s", 8, 4);
        bindings_model_field(&pairs, pair, "a", int_type, 0);
        bindings_model_field(&pairs, pair, "b", int_type, 32);
        s32 pair_t = bindings_model_typedef(&pairs, "Pair_t", bindings_model_named(&a, pair));
        bindings_model_function_decl(
            &pairs, "UsePair",
            bindings_model_function(&a, int_type, false, {{"pair", bindings_model_named(&a, pair_t)}}));
        s32 x = bindings_model_record(&pairs, DECL_STRUCT, "X", 4, 4);
        bindings_model_field(&pairs, x, "x", int_type, 0);
        s32 x_t = bindings_model_typedef(&pairs, "X", bindings_model_named(&a, x));
        bindings_model_function_decl(
            &pairs, "useX",
            bindings_model_function(&a, nullptr, false, {{"x", bindings_model_pointer(&a, bindings_model_named(&a, x))}}));
        bindings_model_function_decl(
            &pairs, "useX2",
            bindings_model_function(&a, nullptr, false,
                                    {{"x", bindings_model_pointer(&a, bindings_model_named(&a, x_t))}}));
        CHECK(bindings_test_options(&a, c.text, &options, &error));
        CHECK(bindings_apply_options(&a, &pairs, str("my.options"), options, &error));
        bindings_model_name(&a, &pairs);
        CHECK_STR(bindings_model_skipped(&a, &pairs), c.skipped);
        CHECK_STR(bindings_model_body(&a, &pairs), c.body);
        array_free(&options);
    }

    // A typedef skipped whose struct, not skipped, is renamed to the
    // typedef's name is listed, and what uses it is skipped: the struct's
    // skip doesn't cover it.
    //   struct A { int x; };
    //   typedef struct A B;
    //   void useA(struct A *a);
    //   void useB(B *b);
    const char *onto[] = {"rename struct A B\nskip B\n", "rename A B\nskip B\n"};
    for (const char *text : onto) {
        Bindings ab = {};
        s32 rec = bindings_model_record(&ab, DECL_STRUCT, "A", 4, 4);
        bindings_model_field(&ab, rec, "x", bindings_model_int(&a, 4, true), 0);
        s32 alias = bindings_model_typedef(&ab, "B", bindings_model_named(&a, rec));
        bindings_model_function_decl(
            &ab, "useA",
            bindings_model_function(&a, nullptr, false, {{"a", bindings_model_pointer(&a, bindings_model_named(&a, rec))}}));
        bindings_model_function_decl(
            &ab, "useB",
            bindings_model_function(&a, nullptr, false,
                                    {{"b", bindings_model_pointer(&a, bindings_model_named(&a, alias))}}));
        CHECK(bindings_test_options(&a, text, &options, &error));
        CHECK(bindings_apply_options(&a, &ab, str("my.options"), options, &error));
        bindings_model_name(&a, &ab);
        CHECK_STR(bindings_model_skipped(&a, &ab), "B: skipped by my.options:2\n"
                                                   "useB: it uses 'B', which is skipped\n");
        CHECK_STR(bindings_model_body(&a, &ab), "B :: struct {\n"
                                                "    x: s32;\n"
                                                "}\n"
                                                "\n"
                                                "useA :: (a: *B) #foreign lib;\n");
        array_free(&options);
    }

    // A result given a procedure type is written in parentheses, as C's
    // is; and a renamed function given a type is checked by its Rig name.
    //   int (*get_cb(void))(int x);
    //   int IsKeyDown(int key);
    Bindings results = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    s32 get_cb = bindings_model_function_decl(
        &results, "get_cb",
        bindings_model_function(
            &a, bindings_model_pointer(&a, bindings_model_function(&a, int_type, false, {{"x", int_type}})), false));
    results.decls[get_cb].result_spelling = str("int (*)(int)");
    results.decls[get_cb].result_size = 8;
    s32 key_down = bindings_model_function_decl(
        &results, "IsKeyDown", bindings_model_function(&a, int_type, false, {{"key", int_type}}));
    results.decls[key_down].type->params[0].spelling = str("int");
    results.decls[key_down].type->params[0].size = 4;
    results.decls[key_down].result_spelling = str("int");
    results.decls[key_down].result_size = 4;
    CHECK(bindings_test_options(&a,
                                "type get_cb.return (x:s32)->s32#c_call\n"
                                "rename IsKeyDown is_key_down\n"
                                "type IsKeyDown.key u32\n",
                                &options, &error));
    CHECK(bindings_apply_options(&a, &results, str("my.options"), options, &error));
    bindings_model_name(&a, &results);
    CHECK_STR(bindings_model_body(&a, &results), "get_cb :: () -> ((x:s32)->s32#c_call) #foreign lib;\n"
                                                 "is_key_down :: (key: u32) -> s32 #foreign lib \"IsKeyDown\";\n");
    CHECK(bindings_check_quiet(&a, &results, path_join(&a, bindings_test_directory(&a), str("options_results.rig")),
                               str("lib"), bindings_model_text(&a, &results), &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "");
    array_free(&options);
    arena_free(&a);
}

// The model options_apply_errors applies options to:
//   int f(int x);
//   void v(void);
//   typedef struct S { int a; } T;
//   struct Bits { unsigned a : 3; };
//   enum E { KEY_A = 65 };
//   #define M 1
//   union U { int i; };
//   typedef void V;
static void bindings_options_errors_model(Arena *a, Bindings *b) {
    C_Type *int_type = bindings_model_int(a, 4, true);
    bindings_model_function_decl(b, "f", bindings_model_function(a, int_type, false, {{"x", int_type}}));
    bindings_model_function_decl(b, "v", bindings_model_function(a, nullptr, false));
    s32 s = bindings_model_record(b, DECL_STRUCT, "S", 4, 4);
    bindings_model_field(b, s, "a", int_type, 0);
    bindings_model_typedef(b, "T", bindings_model_named(a, s));
    s32 bits = bindings_model_record(b, DECL_STRUCT, "Bits", 4, 4);
    bindings_model_field(b, bits, "a", bindings_model_int(a, 4, false), 0, 3);
    bindings_model_enum(b, "E", bindings_model_int(a, 4, false), {"KEY_A"}, {65});
    bindings_model_macro(b, "M", VALUE_INT);
    s32 u = bindings_model_record(b, DECL_UNION, "U", 4, 4);
    bindings_model_field(b, u, "i", int_type, 0);
    bindings_model_typedef(b, "V", bindings_model_type(a, C_VOID));
}

// The options file's mistakes found once the header is read (spec 10.10),
// each with its line, the file named as given: a name the header doesn't
// declare, with a tag or without; a declaration of another kind than the
// tag says; an enum's member, which skip can't leave out alone; a
// parameter or a field it hasn't, an unnamed parameter's argN for a named
// one; a type for what isn't a function, a struct or a union, for a result
// of void, and for a bit-field; a field two names reach, given two types;
// and a rename of a typedef that names void, which Rig writes as void
// itself.
TEST(options_apply_errors) {
    Arena a = arena_make();
    struct Case {
        const char *text, *error;
    };
    const Case cases[] = {
        {"skip Missing\n", "dir/my.options:1: h.h declares no 'Missing'"},
        {"\n# a comment\nrename Missing X\n", "dir/my.options:3: h.h declares no 'Missing'"},
        {"skip struct Missing\n", "dir/my.options:1: h.h declares no 'struct Missing'"},
        {"skip struct f\n", "dir/my.options:1: 'f' is a function, not a struct"},
        {"skip union S\n", "dir/my.options:1: 'S' is a struct, not a union"},
        {"rename enum U X\n", "dir/my.options:1: 'U' is a union, not an enum"},
        {"rename struct T X\n", "dir/my.options:1: 'T' is a typedef, not a struct"},
        {"skip struct KEY_A\n", "dir/my.options:1: 'KEY_A' is an enum member, not a struct"},
        {"skip KEY_A\n",
         "dir/my.options:1: 'KEY_A' is an enum member, which skip can't leave out alone; skip its enum"},
        {"type f.y u8\n", "dir/my.options:1: 'f' has no parameter 'y'"},
        {"type f.arg1 u8\n", "dir/my.options:1: 'f' has no parameter 'arg1'"},
        {"type S.b u8\n", "dir/my.options:1: 'S' has no field 'b'"},
        {"type T.b u8\n", "dir/my.options:1: 'T' has no field 'b'"},
        {"type S.return u8\n", "dir/my.options:1: 'S' is a struct, not a function"},
        {"type M.x u8\n", "dir/my.options:1: 'M' is a macro, not a function, a struct or a union"},
        {"type E.x u8\n", "dir/my.options:1: 'E' is an enum, not a function, a struct or a union"},
        {"type KEY_A.x u8\n", "dir/my.options:1: 'KEY_A' is an enum member, not a function, a struct or a union"},
        {"type Missing.x u8\n", "dir/my.options:1: h.h declares no 'Missing'"},
        {"type v.return u8\n", "dir/my.options:1: 'v' returns void, which 'type' can't change"},
        {"type Bits.a u8\n", "dir/my.options:1: 'Bits.a' is a bit-field, which has no field of its own in Rig"},
        {"type S.a s32\ntype T.a s32\n", "dir/my.options:2: 'T.a' is given a type on line 1 already"},
        {"skip f\nskip Missing\n", "dir/my.options:2: h.h declares no 'Missing'"},
        {"rename V W\n", "dir/my.options:1: 'V' names void, which Rig writes as itself, so it can't be renamed"},
    };
    for (const Case &c : cases) {
        Bindings b = {};
        bindings_options_errors_model(&a, &b);
        Array<Bindings_Option> options = {};
        String error = {};
        CHECK(bindings_test_options(&a, c.text, &options, &error));
        CHECK(!bindings_apply_options(&a, &b, str("dir/my.options"), options, &error));
        CHECK_STR(error, c.error);
        array_free(&options);
    }
    // What the model has is found: a union's field, a struct's through its
    // typedef, an unnamed parameter's argN, and a parameter C names argN
    // before an unnamed one, a result, an enum's member renamed, a struct
    // and a function of one name parted by the tag; and each written as its
    // line says.
    Bindings b = {};
    bindings_options_errors_model(&a, &b);
    bindings_model_function_decl(&b, "g",
                                 bindings_model_function(&a, nullptr, false, {{"", bindings_model_int(&a, 4, true)}}));
    bindings_model_function_decl(&b, "h",
                                 bindings_model_function(&a, nullptr, false,
                                                         {{"", bindings_model_int(&a, 4, true)},
                                                          {"arg1", bindings_model_int(&a, 4, true)}}));
    Array<Bindings_Option> options = {};
    String error = {};
    CHECK(bindings_test_options(&a,
                                "type U.i u32\ntype T.a u32\ntype g.arg1 u32\ntype f.return u32\n"
                                "rename KEY_A key_a\nskip struct Bits\nrename E Letters\ntype h.arg1 u32\n",
                                &options, &error));
    CHECK(bindings_apply_options(&a, &b, str("dir/my.options"), options, &error));
    CHECK_STR(error, "");
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_skipped(&a, &b), "Bits: skipped by my.options:6\n");
    CHECK_STR(bindings_model_body(&a, &b), "f :: (x: s32) -> u32 #foreign lib;\n"
                                           "v :: () #foreign lib;\n"
                                           "\n"
                                           "T :: struct {\n"
                                           "    a: u32;\n"
                                           "}\n"
                                           "\n"
                                           "Letters :: enum s32 {\n"
                                           "    key_a :: 65;\n"
                                           "}\n"
                                           "\n"
                                           "key_a :: 65;\n"
                                           "M :: 0;\n"
                                           "\n"
                                           "U :: union {\n"
                                           "    i: u32;\n"
                                           "}\n"
                                           "\n"
                                           "g :: (arg1: u32) #foreign lib;\n"
                                           "h :: (arg1_: s32, arg1: u32) #foreign lib;\n");
    array_free(&options);
    arena_free(&a);
}

// Collisions the options file makes, each said by the rename's line, which
// is the one to change: a rename onto a name the header has, a function's
// or an enum member's, and onto --library's name, a struct's under its
// typedef's name by its tag's rename among them.
//   void CloseWindow(void);
//   int IsKeyDown(int key);
//   enum { KEY_NULL, KEY_A = 65 };
//   int KEY_B(void);
//   typedef struct Pair_s { int a, b; } Pair_t;
TEST(options_collide) {
    Arena a = arena_make();
    struct Case {
        const char *text, *library, *error;
    };
    const Case cases[] = {
        {"rename CloseWindow IsKeyDown\n", "lib",
         "h.h's 'CloseWindow' (a function) and 'IsKeyDown' (a function) would both be 'IsKeyDown' in Rig; change the "
         "rename on dir/my.options:1"},
        {"# a comment\nrename IsKeyDown CloseWindow\n", "lib",
         "h.h's 'CloseWindow' (a function) and 'IsKeyDown' (a function) would both be 'CloseWindow' in Rig; change "
         "the rename on dir/my.options:2"},
        {"rename KEY_A KEY_B\n", "lib",
         "h.h's 'KEY_A' (an enum member) and 'KEY_B' (a function) would both be 'KEY_B' in Rig; change the rename on "
         "dir/my.options:1"},
        {"rename IsKeyDown lib\n", "lib",
         "dir/my.options:1: 'IsKeyDown' is renamed to 'lib', --library's name; choose another name"},
        {"rename KEY_A lib\n", "lib", "dir/my.options:1: 'KEY_A' is renamed to 'lib', --library's name; choose another name"},
        {"rename struct Pair_s lib\n", "lib",
         "dir/my.options:1: 'struct Pair_s' is renamed to 'lib', --library's name; choose another name"},
        {"rename Pair_t lib\n", "lib", "dir/my.options:1: 'Pair_t' is renamed to 'lib', --library's name; choose another name"},
        // A name of C's, which no rename gives, is --library's to change.
        {"rename CloseWindow close_window\n", "IsKeyDown",
         "--library IsKeyDown names h.h's 'IsKeyDown' too; choose another library name"},
    };
    for (const Case &c : cases) {
        Bindings b = {};
        C_Type *int_type = bindings_model_int(&a, 4, true);
        bindings_model_function_decl(&b, "CloseWindow", bindings_model_function(&a, nullptr, false));
        bindings_model_function_decl(
            &b, "IsKeyDown", bindings_model_function(&a, int_type, false, {{"key", int_type}}));
        bindings_model_enum(&b, "", bindings_model_int(&a, 4, false), {"KEY_NULL", "KEY_A"}, {0, 65});
        bindings_model_function_decl(&b, "KEY_B", bindings_model_function(&a, int_type, false));
        s32 pair = bindings_model_record(&b, DECL_STRUCT, "Pair_s", 8, 4);
        bindings_model_field(&b, pair, "a", int_type, 0);
        bindings_model_field(&b, pair, "b", int_type, 32);
        bindings_model_typedef(&b, "Pair_t", bindings_model_named(&a, pair));
        Array<Bindings_Option> options = {};
        String error = {};
        CHECK(bindings_test_options(&a, c.text, &options, &error));
        CHECK(bindings_apply_options(&a, &b, str("dir/my.options"), options, &error));
        CHECK(!bindings_name(&a, &b, str(c.library), preload_public_names(&a), &error));
        CHECK_STR(error, c.error);
        array_free(&options);
    }
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// The layout check (bindings_check, spec 10.10): the text checked as Rig,
// then every written struct's and union's size, alignment and fields'
// offsets compared with clang's, on models made by hand whose clang numbers
// are given, as the reader would give them.

// The model's text checked as the bindings written to
// .build/tests/bindings_unit/check.rig (or to `name` there), with --library
// lib: whether it passed, the diagnostics it would print in *diagnostics,
// and what the command would say after them in *error.
static bool bindings_model_check(Arena *a, const Bindings *b, String *diagnostics, String *error, String text = {},
                                 const char *name = "check.rig") {
    String output = path_join(a, bindings_test_directory(a), str(name));
    if (!text.count) text = bindings_model_text(a, b);
    *diagnostics = {};
    *error = {};
    return bindings_check_quiet(a, b, output, str("lib"), text, diagnostics, error);
}

// raylib's Color, Vector2, Vector3 and Camera3D, a struct with anonymous
// members and one named after its field, the bit-fields of bitfield_runs,
// a run in an anonymous member that isn't at the struct's start, runs that
// start where the field before them ends, bindings_model_unnamed_runs'
// runs of unnamed bit-fields, bindings_model_widest_runs' runs whose later
// bit-field is the widest, bindings_model_split_runs' runs, split and not,
// and an incomplete struct, which only a pointer names: all are laid out by
// Rig as clang lays them out, and the check says nothing.
TEST(check_accepts) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true), *unsigned_type = bindings_model_int(&a, 4, false);
    C_Type *float_type = bindings_model_float(&a, 4), *byte_type = bindings_model_int(&a, 1, false);
    s32 color = bindings_model_record(&b, DECL_STRUCT, "Color", 4, 1);
    const char *channels[] = {"r", "g", "b", "a"};
    for (s32 k = 0; k < 4; k++) bindings_model_field(&b, color, channels[k], byte_type, k * 8);
    bindings_model_typedef(&b, "Color", bindings_model_named(&a, color));
    s32 vector2 = bindings_model_record(&b, DECL_STRUCT, "Vector2", 8, 4);
    bindings_model_field(&b, vector2, "x", float_type, 0);
    bindings_model_field(&b, vector2, "y", float_type, 32);
    bindings_model_typedef(&b, "Vector2", bindings_model_named(&a, vector2));
    s32 vector3 = bindings_model_record(&b, DECL_STRUCT, "Vector3", 12, 4);
    bindings_model_field(&b, vector3, "x", float_type, 0);
    bindings_model_field(&b, vector3, "y", float_type, 32);
    bindings_model_field(&b, vector3, "z", float_type, 64);
    s32 vector3_t = bindings_model_typedef(&b, "Vector3", bindings_model_named(&a, vector3));
    s32 camera = bindings_model_record(&b, DECL_STRUCT, "Camera3D", 44, 4);
    bindings_model_field(&b, camera, "position", bindings_model_named(&a, vector3_t), 0);
    bindings_model_field(&b, camera, "target", bindings_model_named(&a, vector3_t), 96);
    bindings_model_field(&b, camera, "up", bindings_model_named(&a, vector3_t), 192);
    bindings_model_field(&b, camera, "fovy", float_type, 288);
    bindings_model_field(&b, camera, "projection", int_type, 320);
    bindings_model_typedef(&b, "Camera3D", bindings_model_named(&a, camera));
    // struct Anon { int kind; union { int i; float f; }; struct { short lo,
    // hi; }; struct { int x; } pos; double d; }: its fields' offsets in their
    // anonymous members are from the member's start, as clang gives them.
    s32 anon = bindings_model_record(&b, DECL_STRUCT, "Anon", 24, 8);
    s32 either = bindings_model_record(&b, DECL_UNION, "", 4, 4);
    b.decls[either].anonymous_member = true;
    bindings_model_field(&b, either, "i", int_type, 0);
    bindings_model_field(&b, either, "f", float_type, 0);
    s32 halves = bindings_model_record(&b, DECL_STRUCT, "", 4, 2);
    b.decls[halves].anonymous_member = true;
    bindings_model_field(&b, halves, "lo", bindings_model_int(&a, 2, true), 0);
    bindings_model_field(&b, halves, "hi", bindings_model_int(&a, 2, true), 16);
    s32 pos = bindings_model_record(&b, DECL_STRUCT, "", 4, 4);
    b.decls[pos].parent = anon;
    b.decls[pos].parent_field = str("pos");
    bindings_model_field(&b, pos, "x", int_type, 0);
    bindings_model_field(&b, anon, "kind", int_type, 0);
    bindings_model_field(&b, anon, "", bindings_model_named(&a, either), 32);
    bindings_model_field(&b, anon, "", bindings_model_named(&a, halves), 64);
    bindings_model_field(&b, anon, "pos", bindings_model_named(&a, pos), 96);
    bindings_model_field(&b, anon, "d", bindings_model_float(&a, 8), 128);
    // bitfield_runs' Bits, whose runs are checked where they start.
    s32 bits = bindings_model_record(&b, DECL_STRUCT, "Bits", 16, 4);
    bindings_model_field(&b, bits, "x", int_type, 0);
    bindings_model_field(&b, bits, "a", unsigned_type, 32, 3);
    bindings_model_field(&b, bits, "b", unsigned_type, 35, 5);
    bindings_model_field(&b, bits, "y", int_type, 64);
    bindings_model_field(&b, bits, "z", byte_type, 96, 1);
    // struct Nest { int k; struct { int x; unsigned a : 3; }; }: the run's
    // start, byte 4 of its member, is byte 8 of Nest, in C as in Rig.
    s32 nest = bindings_model_record(&b, DECL_STRUCT, "Nest", 12, 4);
    s32 nested = bindings_model_record(&b, DECL_STRUCT, "", 8, 4);
    b.decls[nested].anonymous_member = true;
    bindings_model_field(&b, nested, "x", int_type, 0);
    bindings_model_field(&b, nested, "a", unsigned_type, 32, 3);
    bindings_model_field(&b, nest, "k", int_type, 0);
    bindings_model_field(&b, nest, "", bindings_model_named(&a, nested), 32);
    // struct Late { char c; unsigned a : 3; int d; } with a at byte 3, and
    // struct Blank { char c; int : 3; int b : 2; int d; } with its run at
    // byte 3, as no compiler lays them out: each run starts where c ends,
    // byte 1, since Rig would put it there anyway, so Rig's [3]u8 holds the
    // padding before it, and C's run, at Rig's offset.
    s32 late = bindings_model_record(&b, DECL_STRUCT, "Late", 8, 4);
    bindings_model_field(&b, late, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, late, "a", unsigned_type, 24, 3);
    bindings_model_field(&b, late, "d", int_type, 32);
    s32 blank = bindings_model_record(&b, DECL_STRUCT, "Blank", 8, 4);
    bindings_model_field(&b, blank, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, blank, "", int_type, 24, 3);
    bindings_model_field(&b, blank, "b", int_type, 27, 2);
    bindings_model_field(&b, blank, "d", int_type, 32);
    bindings_model_unnamed_runs(&a, &b);
    bindings_model_widest_runs(&a, &b);
    bindings_model_split_runs(&a, &b);
    s32 handle = bindings_model_decl(&b, DECL_STRUCT, "Handle");
    bindings_model_function_decl(
        &b, "use",
        bindings_model_function(&a, nullptr, false,
                                {{"h", bindings_model_pointer(&a, bindings_model_named(&a, handle))},
                                 {"anon", bindings_model_named(&a, anon)},
                                 {"bits", bindings_model_named(&a, bits)},
                                 {"nest", bindings_model_named(&a, nest)}}));
    bindings_model_name(&a, &b);
    String diagnostics = {}, error = {};
    CHECK(bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "");
    arena_free(&a);
}

// A struct that clang lays out in 5 bytes (#pragma pack(1)'s char and
// int) but Rig in 8: the size is said, and not the offset after it, since
// only a struct's first difference is; and every struct is checked, each
// that differs said on a line of its own. One named by its typedef alone,
// struct Pair_s's Pair_t, is said, and skipped, by the typedef's name.
TEST(check_size) {
    Arena a = arena_make();
    Bindings b = {};
    s32 packed = bindings_model_record(&b, DECL_STRUCT, "Packed", 5, 1);
    bindings_model_field(&b, packed, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, packed, "i", bindings_model_int(&a, 4, true), 8);
    s32 fine = bindings_model_record(&b, DECL_STRUCT, "Fine", 4, 4);
    bindings_model_field(&b, fine, "i", bindings_model_int(&a, 4, true), 0);
    // A byte in C, two in Rig: "1 byte", not "1 bytes".
    s32 one = bindings_model_record(&b, DECL_STRUCT, "One", 1, 1);
    bindings_model_field(&b, one, "s", bindings_model_int(&a, 2, true), 0);
    s32 pair = bindings_model_record(&b, DECL_STRUCT, "Pair_s", 5, 1);
    bindings_model_field(&b, pair, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, pair, "i", bindings_model_int(&a, 4, true), 8);
    bindings_model_typedef(&b, "Pair_t", bindings_model_named(&a, pair));
    bindings_model_name(&a, &b);
    String diagnostics = {}, error = {};
    CHECK(!bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "h.h's 'Packed' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Packed\n"
                     "h.h's 'One' is 1 byte in C but 2 in Rig; skip it with the options file, as in skip One\n"
                     "h.h's 'Pair_t' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Pair_t");
    arena_free(&a);
}

// A field clang puts elsewhere than Rig, the struct's size and alignment
// alike (a field aligned to 4 that takes the padding Rig puts after the
// next one): its C name and both offsets, in bytes. In a record named after
// its field, the skip that leaves it out is its outer struct's; a field in
// an anonymous member is at its member's offset and its own. A run of
// bit-fields that C starts at byte 3, after a field of 3 bytes in C that
// Rig writes as a char, where Rig puts its [1]u8 at byte 1, is named by its
// first bit-field, or by its Rig name when that one has none. Names Rig
// keeps for itself are C's in the message, as the options file takes them:
// struct Context, Rig's Context_, with a field context, context_, and a
// record named after that field, Context__inner, whose skip is Context.
TEST(check_offset) {
    Arena a = arena_make();
    Bindings b = {};
    s32 moved = bindings_model_record(&b, DECL_STRUCT, "Moved", 12, 4);
    bindings_model_field(&b, moved, "a", bindings_model_char(&a), 0);
    bindings_model_field(&b, moved, "b", bindings_model_int(&a, 2, true), 32);
    bindings_model_field(&b, moved, "c", bindings_model_char(&a), 48);
    bindings_model_field(&b, moved, "d", bindings_model_int(&a, 4, true), 64);
    s32 outer = bindings_model_record(&b, DECL_STRUCT, "Outer", 12, 4);
    s32 inner = bindings_model_record(&b, DECL_STRUCT, "", 12, 4);
    b.decls[inner].parent = outer;
    b.decls[inner].parent_field = str("inner");
    bindings_model_field(&b, inner, "a", bindings_model_char(&a), 0);
    bindings_model_field(&b, inner, "b", bindings_model_int(&a, 2, true), 32);
    bindings_model_field(&b, inner, "c", bindings_model_char(&a), 48);
    bindings_model_field(&b, inner, "d", bindings_model_int(&a, 4, true), 64);
    bindings_model_field(&b, outer, "inner", bindings_model_named(&a, inner), 0);
    s32 holder = bindings_model_record(&b, DECL_STRUCT, "Holder", 12, 4);
    s32 member = bindings_model_record(&b, DECL_STRUCT, "", 8, 4);
    b.decls[member].anonymous_member = true;
    bindings_model_field(&b, member, "x", bindings_model_int(&a, 4, true), 0);
    bindings_model_field(&b, member, "y", bindings_model_int(&a, 4, true), 0);
    bindings_model_field(&b, holder, "k", bindings_model_int(&a, 4, true), 0);
    bindings_model_field(&b, holder, "", bindings_model_named(&a, member), 32);
    // Late's and Blank's c, of 3 bytes in C, as no char is, end where their
    // run starts, so the run isn't moved to where c ends in Rig.
    s32 late = bindings_model_record(&b, DECL_STRUCT, "Late", 8, 4);
    bindings_model_field(&b, late, "c", bindings_model_char(&a), 0, -1, 3);
    bindings_model_field(&b, late, "a", bindings_model_int(&a, 4, false), 24, 3);
    bindings_model_field(&b, late, "d", bindings_model_int(&a, 4, true), 32);
    s32 blank = bindings_model_record(&b, DECL_STRUCT, "Blank", 8, 4);
    bindings_model_field(&b, blank, "c", bindings_model_char(&a), 0, -1, 3);
    bindings_model_field(&b, blank, "", bindings_model_int(&a, 4, true), 24, 3);
    bindings_model_field(&b, blank, "b", bindings_model_int(&a, 4, true), 27, 2);
    bindings_model_field(&b, blank, "d", bindings_model_int(&a, 4, true), 32);
    s32 context = bindings_model_record(&b, DECL_STRUCT, "Context", 24, 4);
    s32 context_inner = bindings_model_record(&b, DECL_STRUCT, "", 12, 4);
    b.decls[context_inner].parent = context;
    b.decls[context_inner].parent_field = str("inner");
    bindings_model_field(&b, context_inner, "a", bindings_model_char(&a), 0);
    bindings_model_field(&b, context_inner, "b", bindings_model_int(&a, 2, true), 32);
    bindings_model_field(&b, context_inner, "c", bindings_model_char(&a), 48);
    bindings_model_field(&b, context_inner, "d", bindings_model_int(&a, 4, true), 64);
    bindings_model_field(&b, context, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, context, "context", bindings_model_int(&a, 2, true), 32);
    bindings_model_field(&b, context, "d", bindings_model_char(&a), 48);
    bindings_model_field(&b, context, "e", bindings_model_int(&a, 4, true), 64);
    bindings_model_field(&b, context, "inner", bindings_model_named(&a, context_inner), 96);
    bindings_model_name(&a, &b);
    String diagnostics = {}, error = {};
    CHECK(!bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "h.h's 'Moved' puts 'b' at byte 4 in C but 2 in Rig; skip it with the options file, as in skip "
                     "Moved\n"
                     "h.h's 'Outer_inner' puts 'b' at byte 4 in C but 2 in Rig; skip it with the options file, as in "
                     "skip Outer\n"
                     "h.h's 'Holder' puts 'y' at byte 4 in C but 8 in Rig; skip it with the options file, as in skip "
                     "Holder\n"
                     "h.h's 'Late' puts 'a' at byte 3 in C but 1 in Rig; skip it with the options file, as in skip "
                     "Late\n"
                     "h.h's 'Blank' puts '_bitfields_0' at byte 3 in C but 1 in Rig; skip it with the options file, "
                     "as in skip Blank\n"
                     "h.h's 'Context' puts 'context' at byte 4 in C but 2 in Rig; skip it with the options file, as "
                     "in skip Context\n"
                     "h.h's 'Context__inner' puts 'b' at byte 4 in C but 2 in Rig; skip it with the options file, as "
                     "in skip Context");
    arena_free(&a);
}

// A struct clang aligns otherwise than Rig, its size and fields alike (a
// struct of two ints aligned to 8): both alignments; and a bit-field
// sharing its int's storage with a char before it, whose run Rig keeps in
// bytes, so the struct is aligned to 1 in Rig; a union, checked as a
// struct is, that #pragma pack(1) aligns to 1 in C; and an unnamed long
// long : 64 that aligned(16) aligns to 16 in C, whose run of [2]u64 (its
// 16 bytes) is no wider than its type, so Rig aligns it to 8. Splitting a
// run doesn't hide a bit-field's storage shared with the field before it:
// SharedLater's int b : 12 is in the int at byte 0, which s starts, on
// Linux, a unit that starts before a's char at byte 2 ends, so nothing is
// cut, and the run from byte 2 is a [1]u16, aligned to 2. Nor does it cut
// through a bit-field that packing lets run on past its unit: #pragma
// pack(4)'s struct { short s; char a : 2; long long c : 60; long long d :
// 4; }, PackFour on Linux and PackFourMs on Windows, has c past byte 8,
// where d's unit starts; #pragma pack(2)'s struct { char c; char a : 6;
// char b : 6; short d : 4; }, PackTwo, has b in byte 2, d's unit, on
// Linux; and #pragma pack(1)'s struct __attribute__((aligned(4))) { short
// s; char a : 2; int b : 20; int c : 20; }, PackOne and PackOneMs, has b
// past c's unit at byte 4. Each stays one run, aligned to 2 or 1. Nor
// does it hold a unit that a field after it starts inside: Trailing,
// struct { short s; char a : 2; int b : 20; char z; } on Linux, has z at
// byte 7, in b's int, so b's piece is a [3]u8, aligned to 1.
TEST(check_align) {
    Arena a = arena_make();
    Bindings b = {};
    s32 wide = bindings_model_record(&b, DECL_STRUCT, "Wide", 8, 8);
    bindings_model_field(&b, wide, "x", bindings_model_int(&a, 4, true), 0);
    bindings_model_field(&b, wide, "y", bindings_model_int(&a, 4, true), 32);
    s32 shared = bindings_model_record(&b, DECL_STRUCT, "Shared", 4, 4);
    bindings_model_field(&b, shared, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, shared, "a", bindings_model_int(&a, 4, false), 8, 3);
    s32 either = bindings_model_record(&b, DECL_UNION, "U", 4, 1);
    bindings_model_field(&b, either, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, either, "i", bindings_model_int(&a, 4, true), 0);
    s32 over = bindings_model_record(&b, DECL_STRUCT, "Over", 16, 16);
    bindings_model_field(&b, over, "", bindings_model_int(&a, 8, true), 0, 64);
    s32 shared_later = bindings_model_record(&b, DECL_STRUCT, "SharedLater", 4, 4);
    bindings_model_field(&b, shared_later, "s", bindings_model_int(&a, 2, true), 0);
    bindings_model_field(&b, shared_later, "a", bindings_model_char(&a), 16, 2);
    bindings_model_field(&b, shared_later, "b", bindings_model_int(&a, 4, true), 18, 12);
    C_Type *short_type = bindings_model_int(&a, 2, true), *long_type = bindings_model_int(&a, 8, true);
    s32 pack_four = bindings_model_record(&b, DECL_STRUCT, "PackFour", 12, 4);
    bindings_model_field(&b, pack_four, "s", short_type, 0);
    bindings_model_field(&b, pack_four, "a", bindings_model_char(&a), 16, 2);
    bindings_model_field(&b, pack_four, "c", long_type, 18, 60);
    bindings_model_field(&b, pack_four, "d", long_type, 78, 4);
    s32 pack_four_ms = bindings_model_record(&b, DECL_STRUCT, "PackFourMs", 12, 4);
    bindings_model_field(&b, pack_four_ms, "s", short_type, 0);
    bindings_model_field(&b, pack_four_ms, "a", bindings_model_char(&a), 16, 2);
    bindings_model_field(&b, pack_four_ms, "c", long_type, 32, 60);
    bindings_model_field(&b, pack_four_ms, "d", long_type, 92, 4);
    s32 pack_two = bindings_model_record(&b, DECL_STRUCT, "PackTwo", 4, 2);
    bindings_model_field(&b, pack_two, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, pack_two, "a", bindings_model_char(&a), 8, 6);
    bindings_model_field(&b, pack_two, "b", bindings_model_char(&a), 14, 6);
    bindings_model_field(&b, pack_two, "d", short_type, 20, 4);
    s32 pack_one = bindings_model_record(&b, DECL_STRUCT, "PackOne", 8, 4);
    bindings_model_field(&b, pack_one, "s", short_type, 0);
    bindings_model_field(&b, pack_one, "a", bindings_model_char(&a), 16, 2);
    bindings_model_field(&b, pack_one, "b", bindings_model_int(&a, 4, true), 18, 20);
    bindings_model_field(&b, pack_one, "c", bindings_model_int(&a, 4, true), 38, 20);
    s32 pack_one_ms = bindings_model_record(&b, DECL_STRUCT, "PackOneMs", 12, 4);
    bindings_model_field(&b, pack_one_ms, "s", short_type, 0);
    bindings_model_field(&b, pack_one_ms, "a", bindings_model_char(&a), 16, 2);
    bindings_model_field(&b, pack_one_ms, "b", bindings_model_int(&a, 4, true), 24, 20);
    bindings_model_field(&b, pack_one_ms, "c", bindings_model_int(&a, 4, true), 56, 20);
    s32 trailing = bindings_model_record(&b, DECL_STRUCT, "Trailing", 8, 4);
    bindings_model_field(&b, trailing, "s", short_type, 0);
    bindings_model_field(&b, trailing, "a", bindings_model_char(&a), 16, 2);
    bindings_model_field(&b, trailing, "b", bindings_model_int(&a, 4, true), 32, 20);
    bindings_model_field(&b, trailing, "z", bindings_model_char(&a), 56);
    bindings_model_name(&a, &b);
    String diagnostics = {}, error = {};
    CHECK(!bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "h.h's 'Wide' is aligned to 8 bytes in C but 4 in Rig; skip it with the options file, as in skip "
                     "Wide\n"
                     "h.h's 'Shared' is aligned to 4 bytes in C but 1 in Rig; skip it with the options file, as in "
                     "skip Shared\n"
                     "h.h's 'U' is aligned to 1 byte in C but 4 in Rig; skip it with the options file, as in skip U\n"
                     "h.h's 'Over' is aligned to 16 bytes in C but 8 in Rig; skip it with the options file, as in "
                     "skip Over\n"
                     "h.h's 'SharedLater' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as "
                     "in skip SharedLater\n"
                     "h.h's 'PackFour' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as in "
                     "skip PackFour\n"
                     "h.h's 'PackFourMs' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as "
                     "in skip PackFourMs\n"
                     "h.h's 'PackTwo' is aligned to 2 bytes in C but 1 in Rig; skip it with the options file, as in "
                     "skip PackTwo\n"
                     "h.h's 'PackOne' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as in "
                     "skip PackOne\n"
                     "h.h's 'PackOneMs' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as "
                     "in skip PackOneMs\n"
                     "h.h's 'Trailing' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as in "
                     "skip Trailing");
    arena_free(&a);
}

// A text Rig refuses, a field typed with a name nothing declares: its
// diagnostics, as rig prints them, at their places in the output's name,
// then the message; no layout is compared.
TEST(check_diagnostics) {
    Arena a = arena_make();
    Bindings b = {};
    s32 s = bindings_model_record(&b, DECL_STRUCT, "S", 4, 4);
    bindings_model_field(&b, s, "x", bindings_model_int(&a, 4, true), 0);
    bindings_model_name(&a, &b);
    String text = str("S :: struct {\n    x: Missing;\n}\n");
    String diagnostics = {}, error = {};
    CHECK(!bindings_model_check(&a, &b, &diagnostics, &error, text));
    String output = path_join(&a, bindings_test_directory(&a), str("check.rig"));
    CHECK_STR(diagnostics, string_cstr(&a, string_printf(&a, STR_FMT ":2:8: error: unknown type 'Missing'\n"
                                                              "        x: Missing;\n"
                                                              "           ^\n",
                                                         STR_ARG(output))));
    CHECK_STR(error, "the bindings of h.h don't check as Rig (above); skip or rename those declarations with the "
                     "options file");
    arena_free(&a);
}

// The options file's types, each compared with its C type's size and
// kind: a parameter's, a result's, a variadic function's parameter's, a
// field's, and one in an anonymous member, each one of another size said
// with its line, the C type as C spells it, in the header's order, and the
// layouts not compared then (S's is 8 bytes in C, 4 in Rig, but only its
// field is said); one of C's size but of another kind, which C passes
// otherwise, said too: a float for an int, an integer for a float, an
// integer for a struct, a float for a pointer, a struct for an int. A type
// of C's size and kind, an enum's or an unsigned integer's for an int, a
// float64 for a double, a pointer for a pointer or a function pointer, a
// struct for a struct or a field's array, passes, and with only those the
// check is clean; a parameter or result of a C type with no size is said
// so, a flexible array member isn't, and the article before a size is
// English's.
TEST(check_type_option) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *int_type = bindings_model_int(&a, 4, true);
    C_Type *float_type = bindings_model_float(&a, 4);
    C_Type *void_pointer = bindings_model_pointer(&a, bindings_model_type(&a, C_VOID));
    bindings_model_enum(&b, "Key", bindings_model_int(&a, 4, false), {"KEY_A"}, {65});
    s32 f = bindings_model_function_decl(&b, "f", bindings_model_function(&a, nullptr, false, {{"x", int_type}}));
    s32 g = bindings_model_function_decl(&b, "g", bindings_model_function(&a, int_type, false));
    s32 h = bindings_model_function_decl(&b, "h", bindings_model_function(&a, nullptr, false, {{"k", int_type}}));
    // A variadic one, which has no procedure type in Rig, its parameters'
    // types its own.
    s32 vf = bindings_model_function_decl(&b, "vf", bindings_model_function(&a, nullptr, true, {{"n", int_type}}));
    s32 s = bindings_model_record(&b, DECL_STRUCT, "S", 8, 8);
    bindings_model_field(&b, s, "d", bindings_model_float(&a, 8), 0);
    s32 anon = bindings_model_record(&b, DECL_STRUCT, "A", 8, 4);
    s32 either = bindings_model_record(&b, DECL_UNION, "", 4, 4);
    b.decls[either].anonymous_member = true;
    bindings_model_field(&b, either, "i", int_type, 0);
    bindings_model_field(&b, either, "f", float_type, 0);
    bindings_model_field(&b, anon, "k", int_type, 0);
    bindings_model_field(&b, anon, "", bindings_model_named(&a, either), 32);
    s32 p2 = bindings_model_record(&b, DECL_STRUCT, "P2", 8, 4);
    bindings_model_field(&b, p2, "x", float_type, 0);
    bindings_model_field(&b, p2, "y", float_type, 32);
    s32 four = bindings_model_record(&b, DECL_STRUCT, "Four", 4, 4);
    bindings_model_field(&b, four, "i", int_type, 0);
    s32 tw = bindings_model_function_decl(&b, "tw", bindings_model_function(&a, nullptr, false, {{"x", int_type}}));
    s32 hv = bindings_model_function_decl(&b, "hv", bindings_model_function(&a, float_type, false));
    s32 px = bindings_model_function_decl(
        &b, "px", bindings_model_function(&a, nullptr, false, {{"p", bindings_model_named(&a, p2)}}));
    s32 pq = bindings_model_function_decl(&b, "pq", bindings_model_function(&a, nullptr, false, {{"q", void_pointer}}));
    s32 ws = bindings_model_function_decl(&b, "ws", bindings_model_function(&a, nullptr, false, {{"x", int_type}}));
    // C's spellings and sizes, as the reader gives them.
    const s32 takes_int[] = {f, h, vf, tw, ws};
    for (s32 i : takes_int) {
        b.decls[i].type->params[0].spelling = str("int");
        b.decls[i].type->params[0].size = 4;
    }
    b.decls[g].result_spelling = str("int");
    b.decls[g].result_size = 4;
    b.decls[hv].result_spelling = str("float");
    b.decls[hv].result_size = 4;
    b.decls[px].type->params[0].spelling = str("P2");
    b.decls[px].type->params[0].size = 8;
    b.decls[pq].type->params[0].spelling = str("void *");
    b.decls[pq].type->params[0].size = 8;
    b.decls[s].fields[0].spelling = str("double");
    b.decls[s].fields[0].size = 8;
    b.decls[either].fields[0].spelling = str("int");
    b.decls[either].fields[0].size = 4;
    b.decls[either].fields[1].spelling = str("float");
    b.decls[either].fields[1].size = 4;
    Array<Bindings_Option> options = {};
    String error = {};
    CHECK(bindings_read_options(&a, str("o.txt"),
                                str("type f.x u8\ntype g.return s64\ntype h.k Key\ntype S.d s32\n"
                                    "type A.i u8\ntype A.f s32\ntype vf.n s16\ntype tw.x float32\n"
                                    "type hv.return s32\ntype px.p u64\ntype pq.q float64\ntype ws.x Four\n"),
                                preload_public_names(&a), &options, &error));
    CHECK(bindings_apply_options(&a, &b, str("o.txt"), options, &error));
    bindings_model_name(&a, &b);
    String diagnostics = {};
    CHECK(!bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "o.txt:1: 'f.x' is a 4-byte 'int' in C, but 'u8' is 1 byte\n"
                     "o.txt:2: 'g.return' is a 4-byte 'int' in C, but 's64' is 8 bytes\n"
                     "o.txt:7: 'vf.n' is a 4-byte 'int' in C, but 's16' is 2 bytes\n"
                     "o.txt:4: 'S.d' is an 8-byte 'double' in C, but 's32' is 4 bytes\n"
                     "o.txt:5: 'A.i' is a 4-byte 'int' in C, but 'u8' is 1 byte\n"
                     "o.txt:6: 'A.f' is a 4-byte 'float' in C, but 's32' is an integer\n"
                     "o.txt:8: 'tw.x' is a 4-byte 'int' in C, but 'float32' is a float\n"
                     "o.txt:9: 'hv.return' is a 4-byte 'float' in C, but 's32' is an integer\n"
                     "o.txt:10: 'px.p' is an 8-byte 'P2' in C, but 'u64' is an integer\n"
                     "o.txt:11: 'pq.q' is an 8-byte 'void *' in C, but 'float64' is a float\n"
                     "o.txt:12: 'ws.x' is a 4-byte 'int' in C, but 'Four' is a struct");
    array_free(&options);

    // Only the types of C's sizes and kinds, a struct's of its fields' too:
    // clean.
    Bindings fine = {};
    bindings_model_enum(&fine, "Key", bindings_model_int(&a, 4, false), {"KEY_A"}, {65});
    s32 k = bindings_model_function_decl(&fine, "h", bindings_model_function(&a, nullptr, false, {{"k", int_type}}));
    fine.decls[k].type->params[0].spelling = str("int");
    fine.decls[k].type->params[0].size = 4;
    s32 q = bindings_model_record(&fine, DECL_STRUCT, "Q", 4, 4);
    bindings_model_field(&fine, q, "i", int_type, 0);
    fine.decls[q].fields[0].size = 4;
    s32 r = bindings_model_record(&fine, DECL_STRUCT, "R", 16, 8);
    bindings_model_field(&fine, r, "i", int_type, 0);
    bindings_model_field(&fine, r, "bytes", bindings_model_array(&a, bindings_model_char(&a), 4), 32);
    bindings_model_field(&fine, r, "d", bindings_model_float(&a, 8), 64);
    const char *const r_spellings[] = {"int", "char[4]", "double"};
    const s64 r_sizes[] = {4, 4, 8};
    for (s64 i = 0; i < 3; i++) {
        fine.decls[r].fields[i].spelling = str(r_spellings[i]);
        fine.decls[r].fields[i].size = r_sizes[i];
    }
    C_Type *callback = bindings_model_pointer(&a, bindings_model_function(&a, nullptr, false, {{"n", int_type}}));
    s32 fp = bindings_model_function_decl(
        &fine, "fp",
        bindings_model_function(&a, nullptr, false,
                                {{"p", void_pointer}, {"cb", callback}, {"v", bindings_model_named(&a, q)}}));
    const char *const fp_spellings[] = {"void *", "void (*)(int)", "struct Q"};
    const s64 fp_sizes[] = {8, 8, 4};
    for (s64 i = 0; i < 3; i++) {
        fine.decls[fp].type->params[i].spelling = str(fp_spellings[i]);
        fine.decls[fp].type->params[i].size = fp_sizes[i];
    }
    CHECK(bindings_read_options(&a, str("o.txt"),
                                str("type h.k Key\ntype R.i u32\ntype R.bytes [4]s8\ntype R.d float64\n"
                                    "type fp.p *u8\ntype fp.cb *void\ntype fp.v Q\n"),
                                preload_public_names(&a), &options, &error));
    CHECK(bindings_apply_options(&a, &fine, str("o.txt"), options, &error));
    bindings_model_name(&a, &fine);
    CHECK(bindings_model_check(&a, &fine, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "");
    array_free(&options);

    // A parameter and a result of a struct C declares but doesn't define,
    // passed by value, have no size in C (the reader's -2, clang's
    // CXTypeLayoutError_Incomplete): each is said so, and its function's
    // skip given. A flexible array member has none either, and isn't said.
    // Sizes of 11, 18 and 11000 bytes read "an", 110 "a".
    Bindings sizes = {};
    s32 inc = bindings_model_decl(&sizes, DECL_STRUCT, "Inc");
    s32 fs = bindings_model_function_decl(
        &sizes, "f", bindings_model_function(&a, nullptr, false, {{"s", bindings_model_named(&a, inc)}}));
    s32 gs = bindings_model_function_decl(
        &sizes, "g", bindings_model_function(&a, bindings_model_named(&a, inc), false));
    sizes.decls[fs].type->params[0].spelling = str("struct Inc");
    sizes.decls[fs].type->params[0].size = -2;
    sizes.decls[gs].result_spelling = str("struct Inc");
    sizes.decls[gs].result_size = -2;
    s32 flex = bindings_model_record(&sizes, DECL_STRUCT, "Flex", 4, 4);
    bindings_model_field(&sizes, flex, "n", int_type, 0);
    bindings_model_field(&sizes, flex, "data", bindings_model_array(&a, int_type, 0), 32);
    sizes.decls[flex].fields[1].spelling = str("int[]");
    sizes.decls[flex].fields[1].size = -2;
    s32 odd = bindings_model_record(&sizes, DECL_STRUCT, "Odd", 11139, 1);
    const s64 lengths[] = {11, 18, 110, 11000};
    const char *const odd_names[] = {"a", "b", "c", "d"};
    s64 at = 0;
    for (s64 k = 0; k < 4; k++) {
        bindings_model_field(&sizes, odd, odd_names[k], bindings_model_array(&a, bindings_model_char(&a), lengths[k]),
                             at * 8);
        sizes.decls[odd].fields[k].spelling = string_printf(&a, "char[%lld]", (long long)lengths[k]);
        sizes.decls[odd].fields[k].size = lengths[k];
        at += lengths[k];
    }
    CHECK(bindings_read_options(&a, str("o.txt"),
                                str("type f.s *void\ntype g.return *void\ntype Flex.data [0]s32\n"
                                    "type Odd.a u8\ntype Odd.b u8\ntype Odd.c u8\ntype Odd.d u8\n"),
                                preload_public_names(&a), &options, &error));
    CHECK(bindings_apply_options(&a, &sizes, str("o.txt"), options, &error));
    bindings_model_name(&a, &sizes);
    CHECK(!bindings_model_check(&a, &sizes, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "o.txt:1: 'f.s' is 'struct Inc' in C, which has no size; skip it with the options file, as "
                     "in skip f\n"
                     "o.txt:2: 'g.return' is 'struct Inc' in C, which has no size; skip it with the options file, "
                     "as in skip g\n"
                     "o.txt:4: 'Odd.a' is an 11-byte 'char[11]' in C, but 'u8' is 1 byte\n"
                     "o.txt:5: 'Odd.b' is an 18-byte 'char[18]' in C, but 'u8' is 1 byte\n"
                     "o.txt:6: 'Odd.c' is a 110-byte 'char[110]' in C, but 'u8' is 1 byte\n"
                     "o.txt:7: 'Odd.d' is an 11000-byte 'char[11000]' in C, but 'u8' is 1 byte");
    array_free(&options);
    arena_free(&a);
}

// A field of a type Rig has none for, _Complex float, that the options file
// gives a type, [2]float32, is laid out, in deciding where a run of
// bit-fields starts and whether it is split, as clang gives it, 8 bytes
// aligned to 4, as the type line's type is, not as one of 0 bytes aligned
// to 1 (spec 10.10), in Linux's layouts: Rig's struct with one field for
// each run is as C's then, so nothing is split or moved that one field for
// each run lays out. S's z aligns it to 4, so its run stays one, [3]u16, as
// T's, which x aligns too; G's int : 0 leaves no padding that z's
// alignment doesn't, so its run keeps no byte; and all three check.
TEST(split_runs_clang_facts) {
    Arena a = arena_make();
    Bindings b = {};
    b.system_v = true;
    C_Type *char_type = bindings_model_char(&a), *short_type = bindings_model_int(&a, 2, true);
    C_Type *int_type = bindings_model_int(&a, 4, true);
    C_Type *complex_type = bindings_model_unsupported(&a, "_Complex float");
    s32 s = bindings_model_record(&b, DECL_STRUCT, "S", 16, 4);
    bindings_model_field(&b, s, "z", complex_type, 0, -1, 8);
    bindings_model_field(&b, s, "s", short_type, 64);
    bindings_model_field(&b, s, "a", char_type, 80, 2);
    bindings_model_field(&b, s, "b", int_type, 96, 20);
    s32 t = bindings_model_record(&b, DECL_STRUCT, "T", 20, 4);
    bindings_model_field(&b, t, "z", complex_type, 0, -1, 8);
    bindings_model_field(&b, t, "x", int_type, 64);
    bindings_model_field(&b, t, "s", short_type, 96);
    bindings_model_field(&b, t, "a", char_type, 112, 2);
    bindings_model_field(&b, t, "b", int_type, 128, 20);
    s32 g = bindings_model_record(&b, DECL_STRUCT, "G", 12, 4);
    bindings_model_field(&b, g, "c", char_type, 0);
    bindings_model_field(&b, g, "", int_type, 32, 0);
    bindings_model_field(&b, g, "z", complex_type, 32, -1, 8);
    const s32 records[] = {s, t, g};
    for (s32 i : records) {
        for (s64 k = 0; k < b.decls[i].fields.count; k++) {
            C_Field *f = &b.decls[i].fields[k];
            if (f->type != complex_type) continue;
            f->spelling = str("_Complex float");
            f->align = 4;
        }
    }
    Array<Bindings_Option> options = {};
    String error = {};
    CHECK(bindings_read_options(&a, str("o.txt"), str("type S.z [2]float32\ntype T.z [2]float32\ntype G.z [2]float32\n"),
                                preload_public_names(&a), &options, &error));
    CHECK(bindings_apply_options(&a, &b, str("o.txt"), options, &error));
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b),
              "S :: struct {\n"
              "    z: [2]float32;\n"
              "    s: s16;\n"
              "    // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u16;\n"
              "}\n"
              "\n"
              "T :: struct {\n"
              "    z: [2]float32;\n"
              "    x: s32;\n"
              "    s: s16;\n"
              "    // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u16;\n"
              "}\n"
              "\n"
              "G :: struct {\n"
              "    c: s8;\n"
              "    // an unnamed bit-field (0 bits), which Rig doesn't have\n"
              "    z: [2]float32;\n"
              "}\n");
    String diagnostics = {};
    CHECK(bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "");
    array_free(&options);
    arena_free(&a);
}

// A field of a typedef with an aligned attribute, which Rig writes as the
// typedef's type, ll4 :: s64; and a8 :: s32;, counts, in deciding whether a
// run of bit-fields is split, at the alignment of the type Rig writes, not
// at the one clang gives the typedef (spec 10.10), in Windows' layouts: Y3
// and Y4, whose y aligns them to 8 in Rig as in C, keep one run each,
// [3]u32 and [3]u16, though clang aligns ll4 to 4; X, whose x Rig aligns
// to 4 where clang does a8 to 8, would be aligned to 4 with one run, and is
// split, a's [4]u8 and b's [1]u64. AY3, Y3 with y in an anonymous member,
// which Linux's C aligns to 4, as clang does ll4, counts that member at
// the alignment Rig gives it, y's 8, so its run stays one too. All four
// check.
TEST(split_runs_rig_alignment) {
    Arena a = arena_make();
    Bindings b = {};
    C_Type *char_type = bindings_model_char(&a), *short_type = bindings_model_int(&a, 2, true);
    C_Type *int_type = bindings_model_int(&a, 4, true), *long_type = bindings_model_int(&a, 8, true);
    C_Type *ll4 = bindings_model_named(&a, bindings_model_typedef(&b, "ll4", long_type));
    C_Type *a8 = bindings_model_named(&a, bindings_model_typedef(&b, "a8", int_type));
    s32 y3 = bindings_model_record(&b, DECL_STRUCT, "Y3", 24, 8);
    bindings_model_field(&b, y3, "y", ll4, 0);
    bindings_model_field(&b, y3, "i", int_type, 64);
    bindings_model_field(&b, y3, "a", char_type, 96, 2);
    bindings_model_field(&b, y3, "b", long_type, 128, 60);
    s32 y4 = bindings_model_record(&b, DECL_STRUCT, "Y4", 16, 8);
    bindings_model_field(&b, y4, "y", ll4, 0);
    bindings_model_field(&b, y4, "s", short_type, 64);
    bindings_model_field(&b, y4, "a", char_type, 80, 2);
    bindings_model_field(&b, y4, "b", int_type, 96, 20);
    s32 x = bindings_model_record(&b, DECL_STRUCT, "X", 16, 8);
    bindings_model_field(&b, x, "x", a8, 0);
    bindings_model_field(&b, x, "a", char_type, 32, 2);
    bindings_model_field(&b, x, "b", long_type, 64, 40);
    s32 ay3 = bindings_model_record(&b, DECL_STRUCT, "AY3", 24, 8);
    s32 held = bindings_model_record(&b, DECL_STRUCT, "", 8, 4);
    b.decls[held].anonymous_member = true;
    bindings_model_field(&b, held, "y", ll4, 0);
    bindings_model_field(&b, ay3, "", bindings_model_named(&a, held), 0);
    bindings_model_field(&b, ay3, "i", int_type, 64);
    bindings_model_field(&b, ay3, "a", char_type, 96, 2);
    bindings_model_field(&b, ay3, "b", long_type, 128, 60);
    // clang's alignments of the typedefs, which a field keeps.
    b.decls[y3].fields[0].align = 4;
    b.decls[y4].fields[0].align = 4;
    b.decls[x].fields[0].align = 8;
    b.decls[held].fields[0].align = 4;
    bindings_model_name(&a, &b);
    CHECK_STR(bindings_model_body(&a, &b),
              "ll4 :: s64;\n"
              "a8 :: s32;\n"
              "\n"
              "Y3 :: struct {\n"
              "    y: ll4;\n"
              "    i: s32;\n"
              "    // bit-fields a (2 bits) and b (60 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u32;\n"
              "}\n"
              "\n"
              "Y4 :: struct {\n"
              "    y: ll4;\n"
              "    s: s16;\n"
              "    // bit-fields a (2 bits) and b (20 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u16;\n"
              "}\n"
              "\n"
              "X :: struct {\n"
              "    x: a8;\n"
              "    // bit-field a (2 bits), which Rig doesn't have\n"
              "    _bitfields_0: [4]u8;\n"
              "    // bit-field b (40 bits), which Rig doesn't have\n"
              "    _bitfields_1: [1]u64;\n"
              "}\n"
              "\n"
              "AY3 :: struct {\n"
              "    struct {\n"
              "        y: ll4;\n"
              "    };\n"
              "    i: s32;\n"
              "    // bit-fields a (2 bits) and b (60 bits), which Rig doesn't have\n"
              "    _bitfields_0: [3]u32;\n"
              "}\n");
    String diagnostics = {}, error = {};
    CHECK(bindings_model_check(&a, &b, &diagnostics, &error));
    CHECK_STR(diagnostics, "");
    CHECK_STR(error, "");
    arena_free(&a);
}

// A type line can't bind a parameter or a result of a struct that System
// V's C passes without its unnamed bit-fields (spec 10.10), in Linux's
// layouts: FloatU, struct { float f; int : 32; }, goes in a float register,
// and B3, struct { int : 3; }, as nothing, where Rig would pass FloatInt,
// of FloatU's size and kinds, in an integer register, and Byte, of B3's,
// in one too; the kind check refuses a Rig type with a float over the
// bit-field's bytes, and one without them is too small. For a System V
// target each is said, with its function's skip; for a Windows one, whose
// C passes a struct by its size, as Rig does, they bind; and for arm64's,
// whose C passes FloatU in an integer register too, only B3's is said, and
// that of OrNone, union { float f; struct { int : 32; } b; }, which it
// passes in a float register.
TEST(check_type_option_system_v) {
    enum Target { SYSTEM_V, WINDOWS, ARM64 };
    const Target targets[] = {SYSTEM_V, WINDOWS, ARM64};
    for (Target target : targets) {
        Arena a = arena_make();
        Bindings b = {};
        b.system_v = target == SYSTEM_V;
        b.aapcs64 = target == ARM64;
        C_Type *int_type = bindings_model_int(&a, 4, true), *float_type = bindings_model_float(&a, 4);
        s32 float_u = bindings_model_record(&b, DECL_STRUCT, "FloatU", 8, 4);
        bindings_model_field(&b, float_u, "f", float_type, 0);
        bindings_model_field(&b, float_u, "", int_type, 32, 32);
        s32 float_int = bindings_model_record(&b, DECL_STRUCT, "FloatInt", 8, 4);
        bindings_model_field(&b, float_int, "f", float_type, 0);
        bindings_model_field(&b, float_int, "pad", bindings_model_int(&a, 4, false), 32);
        s32 b3 = bindings_model_record(&b, DECL_STRUCT, "B3", 1, 1);
        bindings_model_field(&b, b3, "", int_type, 0, 3);
        s32 byte = bindings_model_record(&b, DECL_STRUCT, "Byte", 1, 1);
        bindings_model_field(&b, byte, "b", bindings_model_int(&a, 1, false), 0);
        s32 take = bindings_model_function_decl(
            &b, "take_float_u",
            bindings_model_function(&a, int_type, false, {{"v", bindings_model_named(&a, float_u)}}));
        s32 make = bindings_model_function_decl(
            &b, "make_float_u", bindings_model_function(&a, bindings_model_named(&a, float_u), false));
        s32 take_b3 = bindings_model_function_decl(
            &b, "take_b3",
            bindings_model_function(&a, int_type, false, {{"v", bindings_model_named(&a, b3)}, {"x", int_type}}));
        s32 none32 = bindings_model_record(&b, DECL_STRUCT, "None32", 4, 1);
        bindings_model_field(&b, none32, "", int_type, 0, 32);
        s32 or_none = bindings_model_record(&b, DECL_UNION, "OrNone", 4, 4);
        bindings_model_field(&b, or_none, "f", float_type, 0);
        bindings_model_field(&b, or_none, "b", bindings_model_named(&a, none32), 0);
        s32 pad = bindings_model_record(&b, DECL_STRUCT, "Pad", 4, 1);
        bindings_model_field(&b, pad, "b", bindings_model_array(&a, bindings_model_int(&a, 1, false), 4), 0);
        s32 or_pad = bindings_model_record(&b, DECL_UNION, "OrPad", 4, 4);
        bindings_model_field(&b, or_pad, "f", float_type, 0);
        bindings_model_field(&b, or_pad, "b", bindings_model_named(&a, pad), 0);
        s32 take_or = bindings_model_function_decl(
            &b, "take_or_none",
            bindings_model_function(&a, int_type, false, {{"v", bindings_model_named(&a, or_none)}}));
        b.decls[take_or].type->params[0].spelling = str("union OrNone");
        b.decls[take_or].type->params[0].size = 4;
        b.decls[take].type->params[0].spelling = str("struct FloatU");
        b.decls[take].type->params[0].size = 8;
        b.decls[make].result_spelling = str("struct FloatU");
        b.decls[make].result_size = 8;
        b.decls[take_b3].type->params[0].spelling = str("struct B3");
        b.decls[take_b3].type->params[0].size = 1;
        Array<Bindings_Option> options = {};
        String error = {};
        CHECK(bindings_read_options(&a, str("o.txt"),
                                    str("type take_float_u.v FloatInt\ntype make_float_u.return FloatInt\n"
                                        "type take_b3.v Byte\ntype take_or_none.v OrPad\n"),
                                    preload_public_names(&a), &options, &error));
        CHECK(bindings_apply_options(&a, &b, str("o.txt"), options, &error));
        bindings_model_name(&a, &b);
        String diagnostics = {};
        CHECK(bindings_model_check(&a, &b, &diagnostics, &error) == (target == WINDOWS));
        CHECK_STR(diagnostics, "");
        CHECK_STR(error, target == SYSTEM_V
                                  ? "o.txt:1: 'take_float_u.v' is 'struct FloatU' in C, which System V's C passes "
                                    "without its unnamed bit-fields; skip it with the options file, as in skip "
                                    "take_float_u\n"
                                    "o.txt:2: 'make_float_u.return' is 'struct FloatU' in C, which System V's C "
                                    "passes without its unnamed bit-fields; skip it with the options file, as in "
                                    "skip make_float_u\n"
                                    "o.txt:3: 'take_b3.v' is 'struct B3' in C, which System V's C passes without "
                                    "its unnamed bit-fields; skip it with the options file, as in skip take_b3\n"
                                    "o.txt:4: 'take_or_none.v' is 'union OrNone' in C, which System V's C passes "
                                    "without its unnamed bit-fields; skip it with the options file, as in skip "
                                    "take_or_none"
                         : target == ARM64
                                  ? "o.txt:3: 'take_b3.v' is 'struct B3' in C, which arm64's C passes without its "
                                    "unnamed bit-fields; skip it with the options file, as in skip take_b3\n"
                                    "o.txt:4: 'take_or_none.v' is 'union OrNone' in C, which arm64's C passes "
                                    "without its unnamed bit-fields; skip it with the options file, as in skip "
                                    "take_or_none"
                                  : "");
        array_free(&options);
        arena_free(&a);
    }
}

// Wherever the output is, and whatever its name, the check sees its text
// and nothing else: an output named as the check's own main file would be
// (in another case too, which Windows' names fold), or with a " in its
// name, or on Linux a \, a line feed or a carriage return, which the main
// file's #load escapes, checks clean; and so does one beside a rig.lock
// that isn't one, which the check never reads. No file of those names is
// made.
TEST(check_output_place) {
    Arena a = arena_make();
    Bindings b = {};
    s32 p = bindings_model_record(&b, DECL_STRUCT, "P", 8, 4);
    bindings_model_field(&b, p, "c", bindings_model_char(&a), 0);
    bindings_model_field(&b, p, "i", bindings_model_int(&a, 4, true), 32);
    s32 q = bindings_model_record(&b, DECL_STRUCT, "Q", 1, 1);
    bindings_model_field(&b, q, "c", bindings_model_char(&a), 0);
    bindings_model_name(&a, &b);
    const char *names[] = {"__rig_bindings_check.rig",
                           "__RIG_BINDINGS_CHECK.rig",
                           "my\"bindings.rig",
                           HOST_IS_WINDOWS ? "plain.rig" : "back\\slash.rig",
                           HOST_IS_WINDOWS ? "plain.rig" : "line\nfeed.rig",
                           HOST_IS_WINDOWS ? "plain.rig" : "carriage\rreturn.rig",
                           "locked/check.rig"};
    String locked = path_join(&a, bindings_test_directory(&a), str("locked"));
    CHECK(os_make_directories(locked));
    CHECK(os_write_file(path_join(&a, locked, str("rig.lock")), str("bogus line\n")));
    for (const char *name : names) {
        // The directory is the last run's too: what it left is removed
        // first, so a file there now is this check's. (Windows refuses a
        // name with a ", which so can't be there.)
        String output = path_join(&a, bindings_test_directory(&a), str(name));
        String main_file = load_path(&a, output, str("__rig_bindings_check.rig"), HOST_IS_WINDOWS);
        os_remove_tree(output);
        os_remove_tree(main_file);
        CHECK(!os_file_exists(output) && !os_file_exists(main_file));
        String diagnostics = {}, error = {};
        bool ok = bindings_model_check(&a, &b, &diagnostics, &error, {}, name);
        if (!ok) fprintf(stderr, "  %s\n", name);
        CHECK(ok);
        CHECK_STR(diagnostics, "");
        CHECK_STR(error, "");
        CHECK(!os_file_exists(output));
        CHECK(!os_file_exists(main_file));
    }
    arena_free(&a);
}
