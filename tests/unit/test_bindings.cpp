// test_bindings.cpp: rig bindings (spec 10.10, bindings.h): its command
// line, parsed alone, Preload's names, which --library's may not be, and
// libclang, loaded at run time from beside the running program (bin/,
// where build.bat and build.sh copy it) or refused with the system's
// reason when it can't be. The files the tests write are under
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
// of Decision 3 is false: the caller prints the usage, status 2.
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
    String other = HOST_IS_WINDOWS ? path_join(&a, os_system_directory(&a), str("kernel32.dll")) : str("libm.so.6");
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
