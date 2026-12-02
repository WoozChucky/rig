// test_driver.cpp: rig build's names for what it writes (issue #12), and
// how it chooses a program's libraries static or dynamic (choose_linking,
// spec 7.6). The rest of rig build is tested end to end, by bin/run-tests.
// unit.cpp includes this after test_library.cpp, whose DLLs, import
// libraries and ELF files made byte by byte these tests write as a
// library's files.

#include "test.h"

TEST(program_name_is_the_file_name_without_rig) {
    CHECK_STR(program_name(str("tests/run/hello.rig")), "hello");
    CHECK_STR(program_name(str("C:\\code\\my.game.rig")), "my.game");
    CHECK_STR(program_name(str("hello")), "hello");
    CHECK_STR(program_name(str("dir.rig/x.rig")), "x");
    // .RIG is .rig too: on Windows, where H2.RIG and h2.rig are the same
    // file, it would otherwise make H2.RIG.exe.
    CHECK_STR(program_name(str("H2.RIG")), "H2");
    CHECK_STR(program_name(str("a.Rig")), "a");
    CHECK_STR(program_name(str(".rig")), ".rig");
}

TEST(executable_path_defaults_and_gets_exe_on_windows) {
    Arena a = arena_make();
    CHECK_STR(executable_path(&a, {}, str("hello"), TARGET_WINDOWS_X64), "hello.exe");
    CHECK_STR(executable_path(&a, {}, str("hello"), TARGET_LINUX_X64), "hello");
    // -o without an extension gets .exe on Windows, so it can be run by
    // typing its name.
    CHECK_STR(executable_path(&a, str("out/game"), str("hello"), TARGET_WINDOWS_X64), "out/game.exe");
    CHECK_STR(executable_path(&a, str("my.dir\\game"), str("hello"), TARGET_WINDOWS_X64), "my.dir\\game.exe");
    CHECK_STR(executable_path(&a, str("game.exe"), str("hello"), TARGET_WINDOWS_X64), "game.exe");
    CHECK_STR(executable_path(&a, str("game.bin"), str("hello"), TARGET_WINDOWS_X64), "game.bin");
    CHECK_STR(executable_path(&a, str("out/game"), str("hello"), TARGET_LINUX_X64), "out/game");
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Choosing a program's libraries (choose_linking). Each test checks a
// program written under .build/tests/driver/NAME, with its libraries'
// files, by either host's rules (Library_Host), on either host.

// .build/tests/driver/NAME, emptied of what an earlier run left, with a
// modules directory, for a program's project.
static String driver_test_directory(Arena *a, const char *name) {
    String dir = string_printf(a, ".build/tests/driver/%s", name);
    os_remove_tree(dir);
    CHECK(os_make_directories(string_printf(a, STR_FMT "/modules", STR_ARG(dir))));
    return dir;
}

// Writes `bytes` to `relative` under `dir`, making its directories.
static void driver_test_write(Arena *a, String dir, const char *relative, String bytes) {
    String path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), relative);
    s64 end = path.count;
    while (end > 0 && path.data[end - 1] != '/') end--;
    CHECK(os_make_directories(string_slice(path, 0, end - 1)));
    CHECK(os_write_file(path, bytes));
}

// dir/main.rig holding `text`, loaded with its project's modules and
// checked, which must find no error; its diagnostics in *d, where
// choose_linking adds its own.
static Ast_File *driver_test_program(Arena *a, String dir, const char *text, Diagnostics *d) {
    String path = string_printf(a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    *d = {};
    Ast_File *tree = load_program(a, d, path, str(text));
    CHECK_STR(tree->load_failure, "");
    check(tree, a, d);
    CHECK_STR(messages(a, d), "");
    return tree;
}

// `text` with the test's directory, absolute or as written, as D, and each
// '\' as '/', so one expectation serves both hosts.
static String driver_test_shown(Arena *a, String dir, String text) {
    String absolute = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    text = replaced(a, text, absolute, "D");
    text = replaced(a, text, dir, "D");
    return replaced(a, text, str("\\"), "/");
}

// The libraries choose_linking chose, a line each: FILE, static or dynamic,
// system when it is, and "as NAME" when it's copied (driver_test_shown).
static String chosen_text(Arena *a, String dir, Array<Link_Library> libraries) {
    String text = string_printf(a, "");
    for (s64 i = 0; i < libraries.count; i++) {
        Link_Library *l = &libraries[i];
        text = string_printf(a, STR_FMT STR_FMT " %s%s", STR_ARG(text), STR_ARG(l->file),
                             l->dynamic ? "dynamic" : "static", l->system ? " system" : "");
        if (l->copy_as.count) text = string_printf(a, STR_FMT " as " STR_FMT, STR_ARG(text), STR_ARG(l->copy_as));
        text = string_printf(a, STR_FMT "\n", STR_ARG(text));
    }
    return driver_test_shown(a, dir, text);
}

// A Library_Host of Windows' rules (`windows`) or Linux's, whose system
// libraries are in dir/sys (Windows) or dir/a and dir/b (Linux), absolute.
// The caller frees linux_directories.
static Library_Host driver_test_host(Arena *a, String dir, bool windows) {
    String absolute = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    Library_Host host = {};
    host.windows = windows;
    host.system_directory = path_join(a, absolute, str("sys"));
    array_add(&host.linux_directories, path_join(a, absolute, str("a")));
    array_add(&host.linux_directories, path_join(a, absolute, str("b")));
    return host;
}

// The words of a --dynamic list, in a new array: words({"a", "b"}).
template<s64 N>
static Array<String> words(const char *const (&list)[N]) {
    Array<String> out = {};
    for (s64 i = 0; i < N; i++) array_add(&out, str(list[i]));
    return out;
}

// choose_linking of `tree` by `host`'s rules with the --dynamic words
// `dynamic`, which it frees: the libraries chosen (chosen_text), or, when
// it says false, the diagnostics it added (messages, taken off d again) or
// else "error: " and its *error, each shown by driver_test_shown.
static String choose(Arena *a, String dir, Ast_File *tree, Diagnostics *d, const Library_Host *host,
                     Array<String> dynamic) {
    Array<Link_Library> libraries = {};
    String error = {};
    s64 before = d->messages.count;
    bool ok = choose_linking(a, tree, d, host, dynamic, &libraries, &error);
    array_free(&dynamic);
    String text = {};
    if (ok) {
        CHECK_EQ(d->messages.count, before);
        CHECK_STR(error, "");
        text = chosen_text(a, dir, libraries);
    } else if (d->messages.count > before) {
        CHECK_STR(error, "");
        CHECK_EQ(libraries.count, 0);
        text = driver_test_shown(a, dir, messages(a, d));
        d->messages.count = before;
    } else {
        CHECK_EQ(libraries.count, 0);
        text = driver_test_shown(a, dir, string_printf(a, "error: " STR_FMT, STR_ARG(error)));
    }
    array_free(&libraries);
    return text;
}

// A static library's bytes by Windows' rules or Linux's: an archive with
// no member, which no import library is.
static String static_lib_bytes() {
    return str("!<arch>\n");
}

TEST(choose_linking_static_first) {
    // A library with both files links statically; --dynamic NAME makes it
    // dynamic, copied next to the program by its file's name.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_static_first");
    driver_test_write(&a, dir, "lib/greet.lib", static_lib_bytes());
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    driver_test_write(&a, dir, "lib/libgreet.a", static_lib_bytes());
    driver_test_write(&a, dir, "lib/libgreet.so", str("not an ELF file"));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "greet :: #library \"lib/greet\";\nmain :: () {}\n", &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/lib/greet.lib static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"greet"})), "D/lib/greet.dll dynamic as greet.dll\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/lib/libgreet.a static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, words({"greet"})), "D/lib/libgreet.so dynamic as libgreet.so\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_dynamic_only) {
    // A library with only its dynamic file links dynamically, with no
    // --dynamic. On Linux it's copied as its SONAME, when it has one, the
    // name the program asks the loader for.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_dynamic_only");
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    driver_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, "libgreet.so.3"));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "greet :: #library \"lib/greet\";\nmain :: () {}\n", &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/lib/greet.dll dynamic as greet.dll\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/lib/libgreet.so dynamic as libgreet.so.3\n");
    // Without a SONAME, by its file's name.
    driver_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, nullptr));
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/lib/libgreet.so dynamic as libgreet.so\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_directive_dynamic) {
    // #library,dynamic links dynamically when there's a static file too,
    // and with only a static file it isn't found, said at its string.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_directive_dynamic");
    driver_test_write(&a, dir, "lib/fast.lib", static_lib_bytes());
    driver_test_write(&a, dir, "lib/fast.dll", test_dll(&a));
    driver_test_write(&a, dir, "lib/libfast.a", static_lib_bytes());
    driver_test_write(&a, dir, "lib/libfast.so", str("not an ELF file"));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "fast :: #library,dynamic \"lib/fast\";\nmain :: () {}\n", &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/lib/fast.dll dynamic as fast.dll\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/lib/libfast.so dynamic as libfast.so\n");
    CHECK(os_remove_tree(string_printf(&a, STR_FMT "/lib/fast.dll", STR_ARG(dir))));
    CHECK(os_remove_tree(string_printf(&a, STR_FMT "/lib/libfast.so", STR_ARG(dir))));
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "1:26: there's no dynamic library 'D/lib/fast' (looked for D/lib/fast.dll); #library,dynamic links "
              "only a dynamic one\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
              "1:26: there's no dynamic library 'D/lib/fast' (looked for D/lib/libfast.so); #library,dynamic links "
              "only a dynamic one\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_all) {
    // --dynamic all makes every library with a dynamic file dynamic; one
    // with only a static file stays static, and that's no mistake.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_all");
    driver_test_write(&a, dir, "lib/greet.lib", static_lib_bytes());
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    driver_test_write(&a, dir, "lib/solo.lib", static_lib_bytes());
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "greet :: #library \"lib/greet\";\n"
                                         "solo :: #library \"lib/solo\";\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host windows = driver_test_host(&a, dir, true);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"all"})),
              "D/lib/greet.dll dynamic as greet.dll\n"
              "D/lib/solo.lib static\n");
    // The same word twice, or all beside a name, is no mistake either.
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"greet", "all", "greet"})),
              "D/lib/greet.dll dynamic as greet.dll\n"
              "D/lib/solo.lib static\n");
    array_free(&windows.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_mistakes) {
    // Each --dynamic mistake, said alone: a name of no library, one two
    // modules share (MODULE.NAME then says which), a module that doesn't
    // declare it, and a library with no dynamic file. `program` is the
    // program's own scope.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_mistakes");
    const char *modules[] = {"a", "b"};
    for (const char *m : modules) {
        driver_test_write(&a, dir, string_cstr(&a, string_printf(&a, "modules/%s/module.rig", m)),
                          str("#scope_module\nshared :: #library \"lib/shared\";\n"));
        driver_test_write(&a, dir, string_cstr(&a, string_printf(&a, "modules/%s/lib/shared.lib", m)),
                          static_lib_bytes());
        driver_test_write(&a, dir, string_cstr(&a, string_printf(&a, "modules/%s/lib/shared.dll", m)), test_dll(&a));
    }
    driver_test_write(&a, dir, "lib/greet.lib", static_lib_bytes());
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "#import \"a\";\n"
                                         "#import \"b\";\n"
                                         "greet :: #library \"lib/greet\";\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host windows = driver_test_host(&a, dir, true);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"rayblib"})),
              "error: --dynamic rayblib names no library of the program");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"shared"})),
              "error: --dynamic shared names libraries of two modules, a and b; write --dynamic a.shared or "
              "--dynamic b.shared");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"a.shared"})),
              "D/lib/greet.lib static\n"
              "D/modules/a/lib/shared.dll dynamic as shared.dll\n"
              "D/modules/b/lib/shared.lib static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"program.greet"})),
              "error: --dynamic program.greet: greet has no dynamic library (looked for D/lib/greet.dll)");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"greet"})),
              "error: --dynamic greet: greet has no dynamic library (looked for D/lib/greet.dll)");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"nosuch.greet"})),
              "error: --dynamic nosuch.greet names no library of the program");
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"a.greet"})),
              "error: --dynamic a.greet names no library of the program");
    // The first mistake is said, a word before it taken.
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"a.shared", "rayblib", "shared"})),
              "error: --dynamic rayblib names no library of the program");
    array_free(&windows.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_other_system) {
    // A name declared only in an #if branch for another system is taken,
    // changing nothing, so one command line serves both; a name declared
    // nowhere is still a mistake. A system library is always dynamic, and
    // never copied.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_other_system");
    driver_test_write(&a, dir, "sys/user32.dll", test_dll(&a));
    driver_test_write(&a, dir, "b/libz.so.1", make_test_elf(&a, "libz.so.1"));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "#if OS == .WINDOWS { w :: #system_library \"user32\"; } "
                                         "else { l :: #system_library \"z\"; }\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host host = driver_test_host(&a, dir, HOST_IS_WINDOWS);
    const char *chosen = HOST_IS_WINDOWS ? "D/sys/user32.dll dynamic system\n" : "D/b/libz.so.1 dynamic system\n";
    CHECK_STR(choose(&a, dir, tree, &d, &host, {}), chosen);
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"w"})), chosen);
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"l"})), chosen);
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"program.w", "program.l"})), chosen);
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"x"})), "error: --dynamic x names no library of the program");
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"m.w"})),
              "error: --dynamic m.w names no library of the program");
    array_free(&host.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_import_library) {
    // Windows' rules: a .lib that is the DLL's import library makes the
    // library the DLL's, linked dynamically and copied; with no DLL beside
    // it, it isn't found.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_import_library");
    driver_test_write(&a, dir, "lib/greet.lib", test_import_library(&a));
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "greet :: #library \"lib/greet\";\nmain :: () {}\n", &d);
    Library_Host windows = driver_test_host(&a, dir, true);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/lib/greet.dll dynamic as greet.dll\n");
    CHECK(os_remove_tree(string_printf(&a, STR_FMT "/lib/greet.dll", STR_ARG(dir))));
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "1:19: there's no library 'D/lib/greet': D/lib/greet.lib is an import library, and D/lib/greet.dll "
              "isn't there\n");
    array_free(&windows.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_order) {
    // The libraries in the order declared, file by file in load order: the
    // main file's, then module m's two, then the one in a taken #if branch
    // of a file the main file loads after its imports. One file two modules
    // declare, by two paths, is linked once, where the first declares it.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_order");
    String absolute = replaced(&a, path_absolute(&a, os_current_directory(&a), dir, HOST_IS_WINDOWS), str("\\"), "/");
    driver_test_write(&a, dir, "modules/m/module.rig",
                      string_printf(&a,
                                    "one :: #library \"lib/one\";\n"
                                    "two :: #library \"lib/two\";\n"
                                    "#scope_module\n"
                                    "dup :: #library \"" STR_FMT "/shared/dup\";\n",
                                    STR_ARG(absolute)));
    driver_test_write(&a, dir, "modules/n/module.rig", str("#scope_module\ndup :: #library \"../../shared/dup\";\n"));
    driver_test_write(&a, dir, "part.rig", str("#if true { branch :: #library \"lib/branch\"; }\n"));
    const char *names[] = {"lib/first", "modules/m/lib/one", "modules/m/lib/two", "shared/dup", "lib/branch"};
    for (const char *name : names) {
        String path = str(name);
        s64 slash = path.count;
        while (path.data[slash - 1] != '/') slash--;
        String linux_name = string_printf(&a, STR_FMT "lib" STR_FMT ".a", STR_ARG(string_slice(path, 0, slash)),
                                          STR_ARG(string_slice(path, slash, path.count - slash)));
        driver_test_write(&a, dir, string_cstr(&a, string_printf(&a, "%s.lib", name)), static_lib_bytes());
        driver_test_write(&a, dir, string_cstr(&a, linux_name), static_lib_bytes());
    }
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "#import \"m\";\n"
                                         "#import \"n\";\n"
                                         "first :: #library \"lib/first\";\n"
                                         "#load \"part.rig\";\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "D/lib/first.lib static\n"
              "D/modules/m/lib/one.lib static\n"
              "D/modules/m/lib/two.lib static\n"
              "D/shared/dup.lib static\n"
              "D/lib/branch.lib static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
              "D/lib/libfirst.a static\n"
              "D/modules/m/lib/libone.a static\n"
              "D/modules/m/lib/libtwo.a static\n"
              "D/shared/libdup.a static\n"
              "D/lib/libbranch.a static\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_not_found) {
    // A library with neither file, and a system library that isn't there,
    // are each said at the string, naming what was looked for; a --dynamic
    // word isn't judged then.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_not_found");
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "greet :: #library \"lib/greet\";\n"
                                         "gl :: #system_library \"nosuch\";\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"rayblib"})),
              "1:19: there's no library 'D/lib/greet' (looked for D/lib/greet.lib and D/lib/greet.dll)\n"
              "2:23: there's no system library 'nosuch' (looked for D/sys/nosuch.dll)\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
              "1:19: there's no library 'D/lib/greet' (looked for D/lib/libgreet.a and D/lib/libgreet.so)\n"
              "2:23: there's no system library 'nosuch' (looked for libnosuch.so and libnosuch.so.N in D/a and "
              "D/b)\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_copy_clash) {
    // Two different files that would be copied next to the program as one
    // name are a mistake, before anything is linked.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_copy_clash");
    const char *modules[] = {"a", "b"};
    for (const char *m : modules) {
        driver_test_write(&a, dir, string_cstr(&a, string_printf(&a, "modules/%s/module.rig", m)),
                          str("#scope_module\ngreet :: #library \"lib/greet\";\n"));
        driver_test_write(&a, dir, string_cstr(&a, string_printf(&a, "modules/%s/lib/libgreet.so", m)),
                          string_printf(&a, "module %s's", m));
    }
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "#import \"a\";\n#import \"b\";\nmain :: () {}\n", &d);
    Library_Host linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
              "error: two libraries would be copied beside the program as 'libgreet.so': "
              "D/modules/a/lib/libgreet.so and D/modules/b/lib/libgreet.so");
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}
