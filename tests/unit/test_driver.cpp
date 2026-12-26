// test_driver.cpp: rig build's names for what it writes (issue #12), the
// program's directory it makes (make_executable_directory: on Windows, a
// root isn't asked for), how it chooses a program's libraries static or
// dynamic (choose_linking, spec 7.6), copies them next to the program
// (copy_libraries) and, on Windows, makes their import libraries
// (link_windows.cpp's make_import_library), and how it refuses a file it
// would write over another (program_writes, written_clash, spec 7.9, 10.1).
// The rest of rig build is tested end to end, by bin/run-tests. unit.cpp
// includes this after test_library.cpp, whose DLLs, import libraries and ELF
// files made byte by byte these tests write as a library's files.

#include "test.h"

#ifdef _WIN32
#include <io.h>  // _chmod, for copy_libraries_onto_itself; _dup and _dup2, for test_line_said
#else
#include <unistd.h>  // dup and dup2, for test_line_said; symlink and link, for written_clash_*
#endif
#include <sys/stat.h>  // chmod, _S_IREAD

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

#ifdef _WIN32
// A program written at a root, rig build -o C:\prog, has its directory
// there already, and make_executable_directory must not ask for it:
// CreateDirectoryW refuses a drive's root, or a share's, with "Access is
// denied", not ERROR_ALREADY_EXISTS. The roots are the current drive's, by
// its letter, by "\", and by \\?\, and its administrative share's on this
// computer when there is one (\\localhost\C$\), which is \\server\share\.
// Nothing is made: each is there.
TEST(executable_directory_at_a_root_is_not_made) {
    Arena a = arena_make();
    String current = os_current_directory(&a);
    if (current.count >= 3 && current.data[1] == ':') {
        String root = string_slice(current, 0, 3);
        CHECK(make_executable_directory(string_printf(&a, STR_FMT "prog.exe", STR_ARG(root))));
        CHECK(make_executable_directory(string_printf(&a, "\\\\?\\" STR_FMT "prog.exe", STR_ARG(root))));
        CHECK(make_executable_directory(str("\\prog.exe")));
        String share = string_printf(&a, "\\\\localhost\\%c$\\", current.data[0]);
        if (os_file_kind(share) == FILE_KIND_DIRECTORY) {
            CHECK(make_executable_directory(string_printf(&a, STR_FMT "prog.exe", STR_ARG(share))));
        }
    }
    arena_free(&a);
}
#endif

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
static Ast_File *driver_test_program(Arena *a, String dir, const char *text, Diagnostics *d,
                                     System system = SYSTEM_NONE) {
    String path = string_printf(a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    *d = {};
    Load_Options options = {};
    options.system = system;
    Ast_File *tree = load_program(a, d, path, str(text), &options);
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

// choose_linking of `tree` by `host`'s rules with the words `dynamic`,
// whose list it frees: the libraries chosen (chosen_text), or, when it
// says false, the diagnostics it added (messages, taken off d again) or
// else "error: " and its *error, each shown by driver_test_shown.
static String choose_words(Arena *a, String dir, Ast_File *tree, Diagnostics *d, const Library_Host *host,
                           Dynamic_Words dynamic) {
    Array<Link_Library> libraries = {};
    String error = {};
    s64 before = d->messages.count;
    bool ok = choose_linking(a, tree, d, host, dynamic, &libraries, &error);
    array_free(&dynamic.words);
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

// choose_words with rig build's --dynamic words `dynamic`, which it frees.
static String choose(Arena *a, String dir, Ast_File *tree, Diagnostics *d, const Library_Host *host,
                     Array<String> dynamic) {
    return choose_words(a, dir, tree, d, host, {dynamic, false, {}});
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
    driver_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, nullptr));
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
    driver_test_write(&a, dir, "lib/libfast.so", make_test_elf(&a, nullptr));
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
    // The program and a module sharing the name: the program isn't a
    // module, so the message says scopes.
    diag_free(&d);
    driver_test_write(&a, dir, "lib/shared.lib", static_lib_bytes());
    tree = driver_test_program(&a, dir,
                               "#import \"a\";\n"
                               "shared :: #library \"lib/shared\";\n"
                               "main :: () {}\n",
                               &d);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, words({"shared"})),
              "error: --dynamic shared names libraries of two scopes, the program and a; write --dynamic "
              "program.shared or --dynamic a.shared");
    array_free(&windows.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

// A workspace's Build_Options.dynamic names, `list`, of the workspace
// `workspace`, as workspace_steps gives them to choose_linking.
static Dynamic_Words ws(Array<String> list, const char *workspace) {
    return {list, true, str(workspace)};
}

TEST(choose_linking_workspace_words) {
    // A workspace's dynamic names are judged as --dynamic's words are, and
    // each mistake is said in --dynamic's words, but for the name, shown
    // as the build option holds it, and the suggested names, with the
    // workspace named first, the mistake being its build program's.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_workspace_words");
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
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"rayblib"}), "game")),
              "error: workspace 'game': dynamic 'rayblib' names no library of the program");
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"shared"}), "game")),
              "error: workspace 'game': dynamic 'shared' names libraries of two modules, a and b; write 'a.shared' or "
              "'b.shared'");
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"greet"}), "game")),
              "error: workspace 'game': dynamic 'greet': greet has no dynamic library (looked for D/lib/greet.dll)");
    // The same word twice is no mistake, as with --dynamic.
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"a.shared", "a.shared"}), "game")),
              "D/lib/greet.lib static\n"
              "D/modules/a/lib/shared.dll dynamic as shared.dll\n"
              "D/modules/b/lib/shared.lib static\n");
    // A clash of the copies the words choose is said as with --dynamic, but
    // with the workspace named first, as one build program's workspaces may
    // each have one.
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"a.shared", "b.shared"}), "game")),
              "error: workspace 'game': two libraries would be copied beside the program as 'shared.dll': "
              "D/modules/a/lib/shared.dll and D/modules/b/lib/shared.dll");
    // A workspace named "", a name as any other.
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"rayblib"}), "")),
              "error: workspace '': dynamic 'rayblib' names no library of the program");
    // A name and a workspace's name holding a zero byte, each said whole,
    // the zero written \0 (load_shown_name). On choose_linking's own
    // *error: driver_test_shown would turn the \ into /.
    Array<String> list = {};
    array_add(&list, String{(const u8 *)"ray\0blib", 8});
    Array<Link_Library> libraries = {};
    String error = {};
    CHECK(!choose_linking(&a, tree, &d, &windows, {list, true, String{(const u8 *)"g\0", 2}}, &libraries, &error));
    CHECK_STR(error, "workspace 'g\\0': dynamic 'ray\\0blib' names no library of the program");
    CHECK_EQ(libraries.count, 0);
    array_free(&list);
    // The program and a module sharing the name: scopes, as with --dynamic.
    diag_free(&d);
    driver_test_write(&a, dir, "lib/shared.lib", static_lib_bytes());
    tree = driver_test_program(&a, dir,
                               "#import \"a\";\n"
                               "shared :: #library \"lib/shared\";\n"
                               "main :: () {}\n",
                               &d);
    CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"shared"}), "game")),
              "error: workspace 'game': dynamic 'shared' names libraries of two scopes, the program and a; write "
              "'program.shared' or 'a.shared'");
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
    // main file's, the one in its taken #if branch where the branch is,
    // between the two around it, then module m's two, then the one of a
    // file the main file loads after its imports. One file two modules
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
    driver_test_write(&a, dir, "part.rig", str("part :: #library \"lib/part\";\n"));
    const char *names[] = {"lib/first",         "lib/branch", "lib/last", "modules/m/lib/one",
                           "modules/m/lib/two", "shared/dup", "lib/part"};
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
                                         "#if true { branch :: #library \"lib/branch\"; }\n"
                                         "last :: #library \"lib/last\";\n"
                                         "#load \"part.rig\";\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "D/lib/first.lib static\n"
              "D/lib/branch.lib static\n"
              "D/lib/last.lib static\n"
              "D/modules/m/lib/one.lib static\n"
              "D/modules/m/lib/two.lib static\n"
              "D/shared/dup.lib static\n"
              "D/lib/part.lib static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
              "D/lib/libfirst.a static\n"
              "D/lib/libbranch.a static\n"
              "D/lib/liblast.a static\n"
              "D/modules/m/lib/libone.a static\n"
              "D/modules/m/lib/libtwo.a static\n"
              "D/shared/libdup.a static\n"
              "D/lib/libpart.a static\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_same_dynamic_file) {
    // One dynamic file two modules declare, by two paths, is linked and
    // copied once, not taken for two libraries copied as one name.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_same_dynamic_file");
    String absolute = replaced(&a, path_absolute(&a, os_current_directory(&a), dir, HOST_IS_WINDOWS), str("\\"), "/");
    driver_test_write(&a, dir, "modules/m/module.rig",
                      string_printf(&a, "#scope_module\ndup :: #library \"" STR_FMT "/shared/dup\";\n",
                                    STR_ARG(absolute)));
    driver_test_write(&a, dir, "modules/n/module.rig", str("#scope_module\ndup :: #library \"../../shared/dup\";\n"));
    driver_test_write(&a, dir, "shared/dup.dll", test_dll(&a));
    driver_test_write(&a, dir, "shared/libdup.so", make_test_elf(&a, nullptr));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "#import \"m\";\n#import \"n\";\nmain :: () {}\n", &d);
    Library_Host windows = driver_test_host(&a, dir, true), linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/shared/dup.dll dynamic as dup.dll\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/shared/libdup.so dynamic as libdup.so\n");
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
                          make_test_elf(&a, nullptr));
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

// A program under .build/tests/driver/NAME importing modules a and b,
// which each declare a library, lib/A_NAME and lib/B_NAME, with a DLL and
// a .so of their own, the .so with no SONAME, and its choose_linking by
// Windows' rules (`windows`) or Linux's.
static String choose_two_names(Arena *a, const char *name, const char *a_name, const char *b_name, bool windows) {
    String dir = driver_test_directory(a, name);
    const char *modules[] = {"a", "b"};
    const char *names[] = {a_name, b_name};
    for (s64 i = 0; i < 2; i++) {
        driver_test_write(a, dir, string_cstr(a, string_printf(a, "modules/%s/module.rig", modules[i])),
                          string_printf(a, "#scope_module\ngreet :: #library \"lib/%s\";\n", names[i]));
        driver_test_write(a, dir, string_cstr(a, string_printf(a, "modules/%s/lib/%s.dll", modules[i], names[i])),
                          test_dll(a));
        driver_test_write(a, dir, string_cstr(a, string_printf(a, "modules/%s/lib/lib%s.so", modules[i], names[i])),
                          make_test_elf(a, nullptr));
    }
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(a, dir, "#import \"a\";\n#import \"b\";\nmain :: () {}\n", &d);
    Library_Host host = driver_test_host(a, dir, windows);
    String chosen = choose(a, dir, tree, &d, &host, {});
    array_free(&host.linux_directories);
    diag_free(&d);
    return chosen;
}

TEST(choose_linking_copy_clash_case) {
    // Under Windows' rules, where a name's case doesn't matter, two DLLs
    // whose names differ in case alone would be copied as one file; under
    // Linux', two such .so files are two names.
    Arena a = arena_make();
    CHECK_STR(choose_two_names(&a, "choose_linking_copy_clash_case", "Greet", "greet", true),
              "error: two libraries would be copied beside the program as 'greet.dll': "
              "D/modules/a/lib/Greet.dll and D/modules/b/lib/greet.dll");
    CHECK_STR(choose_two_names(&a, "choose_linking_copy_clash_case", "Greet", "greet", false),
              "D/modules/a/lib/libGreet.so dynamic as libGreet.so\n"
              "D/modules/b/lib/libgreet.so dynamic as libgreet.so\n");
    // A DLL name that isn't ASCII is refused before it could clash
    // (choose_linking_dll_name_not_ascii).
    arena_free(&a);
}

TEST(choose_linking_not_elf) {
    // Under Linux's rules a #library's libBASE.so that isn't ELF, a linker
    // script, is no dynamic file: without a static file, or as
    // #library,dynamic, the library isn't found, the message saying why;
    // with one, it links statically, and --dynamic can't make it dynamic.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_not_elf");
    driver_test_write(&a, dir, "lib/libgreet.so", str("INPUT(libreal.so.1)\n"));
    driver_test_write(&a, dir, "lib/libfast.so", str("INPUT(libreal.so.1)\n"));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "greet :: #library \"lib/greet\";\n"
                                         "fast :: #library,dynamic \"lib/fast\";\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
              "1:19: there's no library 'D/lib/greet': D/lib/libgreet.so isn't an ELF shared library, and "
              "D/lib/libgreet.a isn't there\n"
              "2:26: there's no dynamic library 'D/lib/fast': D/lib/libfast.so isn't an ELF shared library; "
              "#library,dynamic links only a dynamic one\n");
    diag_free(&d);
    driver_test_write(&a, dir, "lib/libgreet.a", static_lib_bytes());
    tree = driver_test_program(&a, dir, "greet :: #library \"lib/greet\";\nmain :: () {}\n", &d);
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/lib/libgreet.a static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, words({"all"})), "D/lib/libgreet.a static\n");
    CHECK_STR(choose(&a, dir, tree, &d, &linux, words({"greet"})),
              "error: --dynamic greet: greet has no dynamic library (D/lib/libgreet.so isn't an ELF shared "
              "library)");
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_macos_install_name) {
    // Under macOS's rules a #library's dylib is copied beside the program
    // and found there by the program's rpath, @executable_path: so its
    // install name must be @rpath/FILE, FILE its own name. Any other is said
    // at its string, with how to set it.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_macos_install_name");
    Diagnostics d = {};
    Library_Host macos = driver_test_host(&a, dir, false);
    macos.macos = true;
    driver_test_write(&a, dir, "lib/libgreet.dylib", make_test_macho(&a, "@rpath/libgreet.dylib"));
    Ast_File *tree = driver_test_program(&a, dir, "greet :: #library \"lib/greet\";\nmain :: () {}\n", &d);
    CHECK_STR(choose(&a, dir, tree, &d, &macos, {}), "D/lib/libgreet.dylib dynamic as libgreet.dylib\n");
    const char *names[] = {"/usr/local/lib/libgreet.dylib", "@rpath/libother.dylib", "libgreet.dylib",
                           "@executable_path/libgreet.dylib"};
    for (const char *name : names) {
        driver_test_write(&a, dir, "lib/libgreet.dylib", make_test_macho(&a, name));
        CHECK_STR(choose(&a, dir, tree, &d, &macos, {}),
                  string_cstr(&a, string_printf(&a,
                                                "1:19: D/lib/libgreet.dylib has the install name '%s', not "
                                                "@rpath/libgreet.dylib; set it with install_name_tool -id\n",
                                                name)));
    }
    array_free(&macos.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_macos_system_library_without_the_sdk) {
    // Under macOS's rules a system library is the SDK's stub: with no SDK,
    // as without Apple's Command Line Tools, the #system_library is said at
    // its string with why there's none, not as one looked for and missing.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_macos_system_library_without_the_sdk");
    Diagnostics d = {};
    Library_Host macos = driver_test_host(&a, dir, false);
    macos.macos = true;
    macos.sdk_error = macos_sdk_message(&a, str("xcrun: error: invalid active developer path"));
    Ast_File *tree = driver_test_program(&a, dir, "z :: #system_library \"z\";\nmain :: () {}\n", &d);
    CHECK_STR(choose(&a, dir, tree, &d, &macos, {}),
              "1:22: there's no system library 'z': rig needs Apple's Command Line Tools to link on macOS; "
              "install them with xcode-select --install (xcrun said: xcrun: error: invalid active developer "
              "path)\n");
    array_free(&macos.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_macos_framework) {
    // A #system_framework is linked by the SDK's stub, dynamic and never
    // copied, as a system library is; one that isn't there, or with no SDK,
    // is said at its string.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_macos_framework");
    Diagnostics d = {};
    Library_Host macos = driver_test_host(&a, dir, false);
    macos.macos = true;
    macos.sdk = path_join(&a, dir, str("sdk"));
    driver_test_write(&a, dir, "sdk/System/Library/Frameworks/Cocoa.framework/Cocoa.tbd", str("--- !tapi-tbd\n"));
    Ast_File *tree = driver_test_program(
        &a, dir, "cocoa :: #system_framework \"Cocoa\";\nmain :: () {}\n", &d, SYSTEM_MACOS);
    CHECK_STR(choose(&a, dir, tree, &d, &macos, {}),
              "D/sdk/System/Library/Frameworks/Cocoa.framework/Cocoa.tbd dynamic system\n");
    tree = driver_test_program(&a, dir, "coco :: #system_framework \"Coco\";\nmain :: () {}\n", &d, SYSTEM_MACOS);
    CHECK_STR(choose(&a, dir, tree, &d, &macos, {}),
              "1:27: there's no system framework 'Coco' (looked for "
              "D/sdk/System/Library/Frameworks/Coco.framework/Coco.tbd)\n");
    macos.sdk = {};
    macos.sdk_error = macos_sdk_message(&a, str("xcrun: error: invalid active developer path"));
    CHECK_STR(choose(&a, dir, tree, &d, &macos, {}),
              "1:27: there's no system framework 'Coco': rig needs Apple's Command Line Tools to link on macOS; "
              "install them with xcode-select --install (xcrun said: xcrun: error: invalid active developer "
              "path)\n");
    array_free(&macos.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_soname_not_a_file_name) {
    // Under Linux's rules a .so whose SONAME isn't a file's name is said at
    // its string: a copy by that name would be written elsewhere, outside
    // the program's directory with "..", or not at all, and the program,
    // which asks the loader for its SONAME, wouldn't find it.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_soname_not_a_file_name");
    Diagnostics d = {};
    driver_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, nullptr));
    Ast_File *tree = driver_test_program(&a, dir, "greet :: #library \"lib/greet\";\nmain :: () {}\n", &d);
    Library_Host linux = driver_test_host(&a, dir, false);
    const char *sonames[] = {"../escaped.so", "sub/libgreet.so", "/", "", ".", ".."};
    for (const char *soname : sonames) {
        driver_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, soname));
        CHECK_STR(choose(&a, dir, tree, &d, &linux, {}),
                  string_cstr(&a, string_printf(&a,
                                                "1:19: D/lib/libgreet.so has the SONAME '%s', which isn't a file's "
                                                "name\n",
                                                soname)));
    }
    // Each library whose SONAME isn't a file's name is said, not only the
    // first, and a good one between them is no matter.
    driver_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, "../escaped.so"));
    driver_test_write(&a, dir, "lib/libfine.so", make_test_elf(&a, nullptr));
    driver_test_write(&a, dir, "lib/libfast.so", make_test_elf(&a, "sub/libfast.so"));
    diag_free(&d);
    Ast_File *three = driver_test_program(&a, dir,
                                          "greet :: #library \"lib/greet\";\n"
                                          "fine :: #library \"lib/fine\";\n"
                                          "fast :: #library \"lib/fast\";\n"
                                          "main :: () {}\n",
                                          &d);
    CHECK_STR(choose(&a, dir, three, &d, &linux, {}),
              "1:19: D/lib/libgreet.so has the SONAME '../escaped.so', which isn't a file's name\n"
              "3:18: D/lib/libfast.so has the SONAME 'sub/libfast.so', which isn't a file's name\n");
    // Under Windows' rules no .so is read.
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    Library_Host windows = driver_test_host(&a, dir, true);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/lib/greet.dll dynamic as greet.dll\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_dll_name_not_ascii) {
    // Under Windows' rules a dynamic library whose DLL's name isn't ASCII
    // is said at its string, a system library's too: the loader reads the
    // names a program imports in the ANSI code page, and wouldn't find it.
    // Linked statically, its name doesn't matter.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_dll_name_not_ascii");
    driver_test_write(&a, dir, "lib/\xC3\xA4rger.dll", test_dll(&a));
    driver_test_write(&a, dir, "sys/\xC3\xA4rger.dll", test_dll(&a));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir, "aerger :: #library \"lib/\xC3\xA4rger\";\nmain :: () {}\n", &d);
    Library_Host windows = driver_test_host(&a, dir, true);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "1:20: D/lib/\xC3\xA4rger.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII "
              "names only\n");
    driver_test_write(&a, dir, "lib/\xC3\xA4rger.lib", static_lib_bytes());
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}), "D/lib/\xC3\xA4rger.lib static\n");
    diag_free(&d);
    tree = driver_test_program(&a, dir, "s :: #system_library \"\xC3\xA4rger\";\nmain :: () {}\n", &d);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "1:22: D/sys/\xC3\xA4rger.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII "
              "names only\n");
    // Each such DLL is said, not only the first.
    driver_test_write(&a, dir, "lib/\xC3\xB6l.dll", test_dll(&a));
    diag_free(&d);
    tree = driver_test_program(&a, dir,
                               "aerger :: #library,dynamic \"lib/\xC3\xA4rger\";\n"
                               "oel :: #library \"lib/\xC3\xB6l\";\n"
                               "main :: () {}\n",
                               &d);
    CHECK_STR(choose(&a, dir, tree, &d, &windows, {}),
              "1:28: D/lib/\xC3\xA4rger.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII "
              "names only\n"
              "2:17: D/lib/\xC3\xB6l.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII "
              "names only\n");
    // Under Linux's rules a .so's name is bytes, which the loader takes as
    // they are.
    driver_test_write(&a, dir, "lib/lib\xC3\xA4rger.so", make_test_elf(&a, nullptr));
    diag_free(&d);
    tree = driver_test_program(&a, dir, "aerger :: #library,dynamic \"lib/\xC3\xA4rger\";\nmain :: () {}\n", &d);
    Library_Host linux = driver_test_host(&a, dir, false);
    CHECK_STR(choose(&a, dir, tree, &d, &linux, {}), "D/lib/lib\xC3\xA4rger.so dynamic as lib\xC3\xA4rger.so\n");
    array_free(&windows.linux_directories);
    array_free(&linux.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(choose_linking_branches_not_taken) {
    // A --dynamic word naming a library declared only in a branch not
    // taken, at any depth, is taken: one in an #if nested in such a branch,
    // one in an else #if after it, and a module's, by MODULE.NAME, which
    // names that module's alone.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "choose_linking_branches_not_taken");
    driver_test_write(&a, dir, "modules/m/module.rig",
                      str("#if false { other :: #system_library \"nosuch\"; }\n"));
    driver_test_write(&a, dir, "modules/n/module.rig", str("n_value :: 1;\n"));
    Diagnostics d = {};
    Ast_File *tree = driver_test_program(&a, dir,
                                         "#import \"m\";\n"
                                         "#import \"n\";\n"
                                         "#if false {\n"
                                         "    #if true { nested :: #system_library \"nosuch\"; }\n"
                                         "} else #if false {\n"
                                         "    chained :: #system_library \"nosuch\";\n"
                                         "} else #if true {\n"
                                         "} else {\n"
                                         "    last :: #system_library \"nosuch\";\n"
                                         "}\n"
                                         "main :: () {}\n",
                                         &d);
    Library_Host host = driver_test_host(&a, dir, HOST_IS_WINDOWS);
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"nested", "chained", "last", "program.nested"})), "");
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"other", "m.other"})), "");
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"n.other"})),
              "error: --dynamic n.other names no library of the program");
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"program.other"})),
              "error: --dynamic program.other names no library of the program");
    CHECK_STR(choose(&a, dir, tree, &d, &host, words({"m.nested"})),
              "error: --dynamic m.nested names no library of the program");
    array_free(&host.linux_directories);
    diag_free(&d);
    arena_free(&a);
}

TEST(copy_libraries_fails) {
    // A library that can't be copied next to the program, there being a
    // directory of its name there, says so; nothing is written.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "copy_libraries_fails");
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    CHECK(os_make_directories(string_printf(&a, STR_FMT "/out/greet.dll", STR_ARG(dir))));
    Array<Link_Library> libraries = {};
    Link_Library l = {};
    l.file = string_printf(&a, STR_FMT "/lib/greet.dll", STR_ARG(dir));
    l.dynamic = true;
    l.copy_as = str("greet.dll");
    array_add(&libraries, l);
    String error = {};
    CHECK(!copy_libraries(&a, libraries, string_printf(&a, STR_FMT "/out/main", STR_ARG(dir)), &error));
    CHECK(starts_with(driver_test_shown(&a, dir, error), "cannot copy 'D/lib/greet.dll' to 'D/out/greet.dll': "));
    CHECK(os_file_kind(string_printf(&a, STR_FMT "/out/greet.dll", STR_ARG(dir))) == FILE_KIND_DIRECTORY);
    array_free(&libraries);
    arena_free(&a);
}

TEST(copy_libraries_onto_itself) {
    // A copy onto the library's own file, the program built into its
    // directory, is skipped: the file, made read-only here, isn't written,
    // which would fail.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "copy_libraries_onto_itself");
    driver_test_write(&a, dir, "lib/greet.dll", str("greet's bytes"));
    String file = string_printf(&a, STR_FMT "/lib/greet.dll", STR_ARG(dir));
#ifdef _WIN32
    CHECK(_chmod(string_cstr(&a, file), _S_IREAD) == 0);
#else
    CHECK(chmod(string_cstr(&a, file), 0444) == 0);
#endif
    Array<Link_Library> libraries = {};
    Link_Library l = {};
    l.file = path_absolute(&a, os_current_directory(&a), file, HOST_IS_WINDOWS);
    l.dynamic = true;
    l.copy_as = str("greet.dll");
    array_add(&libraries, l);
    String error = {};
    CHECK(copy_libraries(&a, libraries, string_printf(&a, STR_FMT "/lib/main", STR_ARG(dir)), &error));
    CHECK_STR(error, "");
    String bytes = {};
    CHECK(os_read_file(&a, file, &bytes));
    CHECK_STR(bytes, "greet's bytes");
    array_free(&libraries);
    arena_free(&a);
}

#ifndef _WIN32
TEST(copy_libraries_replaces_a_copy) {
    // On Linux a copy an earlier build left next to the program is replaced
    // by a new file, never rewritten in place: a program still running from
    // that build has the old one mapped. Nothing else is left beside it.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "copy_libraries_replaces_a_copy");
    driver_test_write(&a, dir, "lib/libgreet.so", str("the first build's"));
    CHECK(os_make_directories(string_printf(&a, STR_FMT "/out", STR_ARG(dir))));
    String copy = string_printf(&a, STR_FMT "/out/libgreet.so", STR_ARG(dir));
    Array<Link_Library> libraries = {};
    Link_Library l = {};
    l.file = string_printf(&a, STR_FMT "/lib/libgreet.so", STR_ARG(dir));
    l.dynamic = true;
    l.copy_as = str("libgreet.so");
    array_add(&libraries, l);
    String executable = string_printf(&a, STR_FMT "/out/main", STR_ARG(dir));
    String error = {};
    CHECK(copy_libraries(&a, libraries, executable, &error));
    u64 before[3] = {}, after[3] = {};
    CHECK(os_file_id(copy, before));
    driver_test_write(&a, dir, "lib/libgreet.so", str("the second build's"));
    CHECK(copy_libraries(&a, libraries, executable, &error));
    CHECK_STR(error, "");
    CHECK(os_file_id(copy, after));
    CHECK(memcmp(before, after, sizeof before) != 0);
    String bytes = {};
    CHECK(os_read_file(&a, copy, &bytes));
    CHECK_STR(bytes, "the second build's");
    Array<String> names = {};
    CHECK(os_list_directory(&a, string_printf(&a, STR_FMT "/out", STR_ARG(dir)), &names));
    CHECK_EQ(names.count, 1);
    array_free(&names);
    array_free(&libraries);
    arena_free(&a);
}
#endif

// ---------------------------------------------------------------------------
// The files a program writes (program_writes) and whether they would
// replace each other's (written_clash): an earlier workspace's, or the
// program's own and the files it links (spec 7.9, 10.1).

// One entry of program_writes' list, its path, and a copy's file, under the
// test's directory (driver_test_shown), with its kind's name: "program
// D/out/game.exe", "library copy D/out/shared.dll of D/lib/shared.dll".
static String written_text(Arena *a, String dir, Written_File f) {
    String text = string_printf(a, "%s " STR_FMT, written_kind_name(f.kind), STR_ARG(f.path));
    if (f.file.count) text = string_printf(a, STR_FMT " of " STR_FMT, STR_ARG(text), STR_ARG(f.file));
    CHECK_STR(f.workspace, "");
    return driver_test_shown(a, dir, text);
}

TEST(program_writes_lists_program_pdb_and_copies) {
    // The program, its PDB on Windows, and each library's copy beside it,
    // in that order, then its object: a static library and a system one
    // have no copy, and a library whose copy would be its own file, the
    // program built into its directory, isn't copied.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "program_writes");
    driver_test_write(&a, dir, "lib/shared.dll", str("shared's bytes"));
    Array<Link_Library> libraries = {};
    Link_Library l = {};
    l.file = string_printf(&a, STR_FMT "/lib/s.lib", STR_ARG(dir));
    array_add(&libraries, l);
    l = {};
    l.file = str("C:/Windows/System32/user32.dll");
    l.dynamic = true;
    l.system = true;
    array_add(&libraries, l);
    l = {};
    l.file = string_printf(&a, STR_FMT "/lib/shared.dll", STR_ARG(dir));
    l.dynamic = true;
    l.copy_as = str("shared.dll");
    array_add(&libraries, l);
    String executable = string_printf(&a, STR_FMT "/out/game.exe", STR_ARG(dir));
    String object = string_printf(&a, STR_FMT "/.build/game.obj", STR_ARG(dir));
    Array<Written_File> list = program_writes(&a, executable, object, libraries, TARGET_WINDOWS_X64);
    CHECK_EQ(list.count, 4);
    if (list.count == 4) {
        CHECK(list[0].kind == WRITTEN_PROGRAM);
        CHECK_STR(written_text(&a, dir, list[0]), "program D/out/game.exe");
        CHECK(list[1].kind == WRITTEN_PDB);
        CHECK_STR(written_text(&a, dir, list[1]), "PDB D/out/game.pdb");
        CHECK(list[2].kind == WRITTEN_COPY);
        CHECK_STR(written_text(&a, dir, list[2]), "library copy D/out/shared.dll of D/lib/shared.dll");
        CHECK(list[3].kind == WRITTEN_OBJECT);
        CHECK_STR(written_text(&a, dir, list[3]), "object D/.build/game.obj");
    }
    array_free(&list);
    // Linux writes no PDB.
    list = program_writes(&a, executable, object, libraries, TARGET_LINUX_X64);
    CHECK_EQ(list.count, 3);
    if (list.count == 3) {
        CHECK(list[0].kind == WRITTEN_PROGRAM);
        CHECK_STR(written_text(&a, dir, list[0]), "program D/out/game.exe");
        CHECK(list[1].kind == WRITTEN_COPY);
        CHECK_STR(written_text(&a, dir, list[1]), "library copy D/out/shared.dll of D/lib/shared.dll");
        CHECK(list[2].kind == WRITTEN_OBJECT);
        CHECK_STR(written_text(&a, dir, list[2]), "object D/.build/game.obj");
    }
    array_free(&list);
    // macOS writes a .dSYM beside the program, listed where Windows' PDB is.
    list = program_writes(&a, string_printf(&a, STR_FMT "/out/game", STR_ARG(dir)), object, libraries,
                          TARGET_MACOS_ARM64);
    CHECK_EQ(list.count, 4);
    if (list.count == 4) {
        CHECK(list[0].kind == WRITTEN_PROGRAM);
        CHECK_STR(written_text(&a, dir, list[0]), "program D/out/game");
        CHECK(list[1].kind == WRITTEN_DSYM);
        CHECK_STR(written_text(&a, dir, list[1]), "dSYM D/out/game.dSYM");
        CHECK(list[2].kind == WRITTEN_COPY);
        CHECK(list[3].kind == WRITTEN_OBJECT);
    }
    array_free(&list);
    // The PDB is named as the linker names it (link_pdb_path): .exe in any
    // case gives way to .pdb.
    list = program_writes(&a, string_printf(&a, STR_FMT "/out/GAME.EXE", STR_ARG(dir)), object, libraries,
                          TARGET_WINDOWS_X64);
    CHECK_EQ(list.count, 4);
    if (list.count == 4) CHECK_STR(written_text(&a, dir, list[1]), "PDB D/out/GAME.pdb");
    array_free(&list);
    // Built into the library's directory: its copy would be its own file.
    list = program_writes(&a, string_printf(&a, STR_FMT "/lib/game.exe", STR_ARG(dir)), object, libraries,
                          TARGET_WINDOWS_X64);
    CHECK_EQ(list.count, 3);
    if (list.count == 3) {
        CHECK_STR(written_text(&a, dir, list[0]), "program D/lib/game.exe");
        CHECK_STR(written_text(&a, dir, list[1]), "PDB D/lib/game.pdb");
        CHECK_STR(written_text(&a, dir, list[2]), "object D/.build/game.obj");
    }
    array_free(&list);
    array_free(&libraries);
    arena_free(&a);
}

// A file of a list written_clash takes: its kind, its path under the
// test's directory, and a copy's library file there too (null for the
// others).
struct Written_Test {
    Written_Kind kind;
    const char *path;
    const char *file;
};

// The list of `files`, each path "D/" then the one given, D being `dir`,
// all of them written by the workspace `workspace` ({} for a program's own
// files, not yet kept).
template<s64 N>
static Array<Written_File> written(Arena *a, String dir, String workspace, const Written_Test (&files)[N]) {
    Array<Written_File> list = {};
    for (s64 i = 0; i < N; i++) {
        Written_File f = {};
        f.kind = files[i].kind;
        f.path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), files[i].path);
        if (files[i].file) f.file = string_printf(a, STR_FMT "/%s", STR_ARG(dir), files[i].file);
        f.workspace = workspace;
        array_add(&list, f);
    }
    return list;
}

// written_clash of `own`, which it frees, against `earlier` and `linked`:
// its *error (driver_test_shown), or "none" when it finds no clash.
static String clash(Arena *a, String dir, Array<Written_File> earlier, Array<Written_File> own,
                    Array<String> linked) {
    String error = {};
    bool clashed = written_clash(a, earlier, own, linked, &error);
    array_free(&own);
    if (!clashed) {
        CHECK_STR(error, "");
        return str("none");
    }
    return driver_test_shown(a, dir, error);
}

#ifdef __APPLE__
TEST(written_clash_folds_names_by_their_own_volume) {
    // /dev is case-sensitive on every Mac, whatever volume rig runs from
    // (by default one that ignores case): QQ and qq there are two files, so
    // a program and a library's copy written at them don't clash.
    Arena a = arena_make();
    String dir = str("/dev");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "QQ", nullptr}, {WRITTEN_COPY, "qq", "lib/a.dll"}}), {}),
              "none");
    arena_free(&a);
}
#endif

TEST(written_clash_says_a_dsym) {
    // A .dSYM is said as a PDB is: a later workspace's program over an
    // earlier one's, and a library's copy over the program's own.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "written_clash_says_a_dsym");
    Array<Written_File> earlier =
        written(&a, dir, str("one"), {{WRITTEN_PROGRAM, "p", nullptr}, {WRITTEN_DSYM, "p.dSYM", nullptr}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "p.dSYM", nullptr}}), {}),
              "its program 'D/p.dSYM' would replace the dSYM of workspace 'one'");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "q", nullptr},
                             {WRITTEN_DSYM, "q.dSYM", nullptr},
                             {WRITTEN_COPY, "q.dSYM", "lib/q.dSYM"}}),
                    {}),
              "the library copy 'D/q.dSYM' would replace the program's dSYM");
    array_free(&earlier);
    arena_free(&a);
}

TEST(written_clash_says_each_pair) {
    // Each kind of file over each kind an earlier workspace wrote, said
    // with both kinds; copy over copy of a different file in #270's words,
    // and of the same file no clash. The paths don't exist, so they are
    // compared by where they would be written (written_place).
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "written_clash_says_each_pair");
    Array<Written_File> earlier = written(
        &a, dir, str("one"),
        {{WRITTEN_PROGRAM, "p.exe", nullptr}, {WRITTEN_PDB, "p.pdb", nullptr}, {WRITTEN_COPY, "c.dll", "lib/a.dll"}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "p.exe", nullptr}}), {}),
              "its program 'D/p.exe' would replace the program of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "./x/../p.pdb", nullptr}}), {}),
              "its program 'D/./x/../p.pdb' would replace the PDB of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "c.dll", nullptr}}), {}),
              "its program 'D/c.dll' would replace the library copy of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q.exe", nullptr}, {WRITTEN_PDB, "p.exe", nullptr}}), {}),
              "its PDB 'D/p.exe' would replace the program of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q.exe", nullptr}, {WRITTEN_COPY, "p.pdb", "lib/b.dll"}}),
                    {}),
              "its library copy 'D/p.pdb' would replace the PDB of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q.exe", nullptr}, {WRITTEN_COPY, "c.dll", "lib/b.dll"}}),
                    {}),
              "two libraries would be copied as 'D/c.dll': D/lib/a.dll, by workspace 'one', and D/lib/b.dll");
    // The same library copied there again is no mistake, as in #270.
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q.exe", nullptr}, {WRITTEN_COPY, "c.dll", "lib/a.dll"}}),
                    {}),
              "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q.exe", nullptr}, {WRITTEN_PDB, "q.pdb", nullptr}}), {}),
              "none");
    // The program's own files: a copy over its program, or over its PDB,
    // whatever was written before.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "c.dll", nullptr}, {WRITTEN_COPY, "c.dll", "lib/a.dll"}}),
                    {}),
              "the library copy 'D/c.dll' would replace the program");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "q.exe", nullptr},
                             {WRITTEN_PDB, "q.pdb", nullptr},
                             {WRITTEN_COPY, "q.pdb", "lib/a.dll"}}),
                    {}),
              "the library copy 'D/q.pdb' would replace the program's PDB");
    // Only the first clash is said: a program and its PDB over another
    // program and its PDB name the program.
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "p.exe", nullptr}, {WRITTEN_PDB, "p.pdb", nullptr}}), {}),
              "its program 'D/p.exe' would replace the program of workspace 'one'");
    // And its own files come before the earlier ones: a program whose copy
    // would replace it, both over workspace one's copy, is said by its copy.
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "c.dll", nullptr}, {WRITTEN_COPY, "c.dll", "lib/a.dll"}}),
                    {}),
              "the library copy 'D/c.dll' would replace the program");
    array_free(&earlier);
    // Paths whose directories aren't there yet differ in case: on Windows,
    // and on a macOS volume that ignores case, one file all the same
    // (os_fold_case), on Linux two.
    earlier = written(&a, dir, str("one"), {{WRITTEN_PROGRAM, "p.exe", nullptr}});
    if (os_folds_case(dir)) {
        CHECK_STR(clash(&a, dir, {},
                        written(&a, dir, {},
                                {{WRITTEN_PROGRAM, "new/Q.EXE", nullptr}, {WRITTEN_COPY, "new/q.exe", "lib/a.dll"}}),
                        {}),
                  "the library copy 'D/new/q.exe' would replace the program");
        CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "P.EXE", nullptr}}), {}),
                  "its program 'D/P.EXE' would replace the program of workspace 'one'");
    } else {
        CHECK_STR(clash(&a, dir, {},
                        written(&a, dir, {},
                                {{WRITTEN_PROGRAM, "new/Q.EXE", nullptr}, {WRITTEN_COPY, "new/q.exe", "lib/a.dll"}}),
                        {}),
                  "none");
        CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "P.EXE", nullptr}}), {}), "none");
    }
    array_free(&earlier);
    // A workspace's name with a zero byte is said whole (load_shown_name).
    // On written_clash's own *error: driver_test_shown would turn the \
    // into /.
    earlier = written(&a, dir, String{(const u8 *)"o\0", 2}, {{WRITTEN_PROGRAM, "p.exe", nullptr}});
    Array<Written_File> mine = written(&a, dir, {}, {{WRITTEN_PROGRAM, "p.exe", nullptr}});
    String error = {};
    CHECK(written_clash(&a, earlier, mine, {}, &error));
    CHECK_STR(error, string_cstr(&a, string_printf(&a, "its program '" STR_FMT "/p.exe' would replace the program of "
                                                      "workspace 'o\\0'",
                                                   STR_ARG(dir))));
    array_free(&mine);
    array_free(&earlier);
    arena_free(&a);
}

TEST(written_clash_compares_files) {
    // One file is one however its path is written; distinct files are
    // distinct. D/out/x is there, as an earlier workspace's program is
    // once it has built, and D/out/sub isn't, so on Linux, where the
    // system walks each name, D/out/sub/../x has no file id, and only
    // where it would be written (written_place) knows it as D/out/x.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "written_clash_compares_files");
    driver_test_write(&a, dir, "out/x", str("one's program"));
    driver_test_write(&a, dir, "lib/k.obj", str("an object"));
    Array<Written_File> earlier = written(&a, dir, str("one"), {{WRITTEN_PROGRAM, "out/x", nullptr}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/sub/../x", nullptr}}), {}),
              "its program 'D/out/sub/../x' would replace the program of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "./out/x", nullptr}}), {}),
              "its program 'D/./out/x' would replace the program of workspace 'one'");
#ifdef _WIN32
    // A name's case doesn't matter on Windows, and \ is /.
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "OUT\\X", nullptr}}), {}),
              "its program 'D/OUT/X' would replace the program of workspace 'one'");
#else
    if (os_folds_case(dir)) {
        // Nor on a volume that ignores case, as macOS's does by default.
        CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "OUT/X", nullptr}}), {}),
                  "its program 'D/OUT/X' would replace the program of workspace 'one'");
    } else {
        // On Linux it does: another file.
        CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "OUT/X", nullptr}}), {}), "none");
    }
#endif
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/x2", nullptr}}), {}), "none");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "x", nullptr}}), {}), "none");
    // A hard link to D/out/x, as a #run might make one, is another name of
    // its file, which no path's text knows: only the file ids do. The
    // linker puts the program there as a new file, renamed over the name,
    // leaving D/out/x as it was, but the object is written into the file
    // itself, and so, on Windows, is a library copy (written_through).
    String hard = string_printf(&a, STR_FMT "/out/hard", STR_ARG(dir));
    String target = string_printf(&a, STR_FMT "/out/x", STR_ARG(dir));
#ifdef _WIN32
    CHECK(CreateHardLinkA(string_cstr(&a, hard), string_cstr(&a, target), nullptr));
#else
    CHECK(link(string_cstr(&a, target), string_cstr(&a, hard)) == 0);
#endif
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/hard", nullptr}}), {}), "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_PDB, "out/hard", nullptr}}), {}),
              "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "out/hard", nullptr}}),
                    {}),
              "its object 'D/out/hard' would replace the program of workspace 'one'");
#ifdef _WIN32
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/hard", "lib/a.dll"}}),
                    {}),
              "its library copy 'D/out/hard' would replace the program of workspace 'one'");
#else
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/hard", "lib/a.so"}}),
                    {}),
              "none");
#endif
    // So too for a file it links: the linker has read it before the
    // program is renamed over its other name, which leaves it as it was,
    // while the object, written first, would be in it.
    Array<String> hard_linked = {};
    array_add(&hard_linked, target);
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/hard", nullptr}}), hard_linked),
              "none");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "out/hard", nullptr}}),
                    hard_linked),
              "the program's object would be written to 'D/out/hard', which is a file it links");
    array_free(&hard_linked);
    // On Linux, whose absolute paths keep their ".", a "." after a
    // directory that isn't there yet is that directory: D/out/new/./q is
    // D/out/new/q, and D/out/new/./../x is D/out/x.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "out/new/./q", nullptr}, {WRITTEN_COPY, "out/new/q", "lib/a.so"}}),
                    {}),
              "the library copy 'D/out/new/q' would replace the program");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/new/./../x", nullptr}}), {}),
              "its program 'D/out/new/./../x' would replace the program of workspace 'one'");
    // A program over a file it links, however that is written.
    Array<String> linked = {};
    array_add(&linked, string_printf(&a, STR_FMT "/lib/./k.obj", STR_ARG(dir)));
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "lib/k.obj", nullptr}}), linked),
              "the program would be written to 'D/lib/k.obj', which is a file it links");
    // A file it links comes before its own copies: a program over a file
    // it links, with a copy over the program too, is said by the file.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "lib/k.obj", nullptr}, {WRITTEN_COPY, "lib/k.obj", "lib/b.dll"}}),
                    linked),
              "the program would be written to 'D/lib/k.obj', which is a file it links");
    // Its object over a file it links, rig build's own in .build named as
    // a --link file: after the program's, which is said first.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "lib/k.obj", nullptr}}),
                    linked),
              "the program's object would be written to 'D/lib/k.obj', which is a file it links");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "lib/k.obj", nullptr}, {WRITTEN_OBJECT, "lib/k.obj", nullptr}}),
                    linked),
              "the program would be written to 'D/lib/k.obj', which is a file it links");
    linked[0] = string_printf(&a, STR_FMT "/out/x", STR_ARG(dir));
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "lib/k.obj", nullptr}}), linked), "none");
    array_free(&linked);
    // Its object over an earlier workspace's program, one whose output
    // name is in .build; but over its own program, PDB or copies, which
    // are written after it and replace only rig's scratch file, none.
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "out/x", nullptr}}), {}),
              "its object 'D/out/x' would replace the program of workspace 'one'");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "q", nullptr},
                             {WRITTEN_PDB, "q.pdb", nullptr},
                             {WRITTEN_COPY, "c.dll", "lib/a.dll"},
                             {WRITTEN_OBJECT, "q", nullptr},
                             {WRITTEN_OBJECT, "q.pdb", nullptr},
                             {WRITTEN_OBJECT, "c.dll", nullptr}}),
                    {}),
              "none");
    // Nothing earlier and nothing linked: an ordinary program's first
    // build.
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/x", nullptr}}), {}), "none");
    array_free(&earlier);
    arena_free(&a);
}

#ifndef _WIN32
TEST(written_clash_follows_links) {
    // A path through a link reaches the link's target, its part that isn't
    // there yet too. With alias a link to out, alias/new/../x has no file
    // id while alias/new isn't made, though make_executable_directory makes
    // it, which is out/new, before the linker writes alias/new/../x, which
    // is out/x. And on Linux .. after a link is its target's parent, not
    // the link's: with inner a link to out/in, inner/../y is out/y, not y,
    // and inner/../../y is y.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "written_clash_follows_links");
    driver_test_write(&a, dir, "out/x", str("one's program"));
    driver_test_write(&a, dir, "out/in/z", str("a file"));
    CHECK(symlink("out", string_cstr(&a, string_printf(&a, STR_FMT "/alias", STR_ARG(dir)))) == 0);
    CHECK(symlink("out/in", string_cstr(&a, string_printf(&a, STR_FMT "/inner", STR_ARG(dir)))) == 0);
    Array<Written_File> earlier =
        written(&a, dir, str("one"), {{WRITTEN_PROGRAM, "out/x", nullptr}, {WRITTEN_PDB, "y", nullptr}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "alias/new/../x", nullptr}}), {}),
              "its program 'D/alias/new/../x' would replace the program of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "inner/../y", nullptr}}), {}), "none");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "inner/../../y", nullptr}}), {}),
              "its program 'D/inner/../../y' would replace the PDB of workspace 'one'");
    // After a "..", the names that follow can be there, a link too: with
    // new not there, new/../alias/x is alias/x, which is out/x.
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "new/../alias/x", nullptr}}), {}),
              "its program 'D/new/../alias/x' would replace the program of workspace 'one'");
    // A program's own files, neither there yet, one through the link.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "out/new/q", nullptr}, {WRITTEN_COPY, "alias/new/q", "lib/a.so"}}),
                    {}),
              "the library copy 'D/alias/new/q' would replace the program");
    array_free(&earlier);
    arena_free(&a);
}
#endif

// A symbolic link at `relative` under dir, leading to `target`, a name in
// the same directory. False when the system won't make one: Windows makes
// them only with the privilege, or in developer mode.
static bool driver_test_link(Arena *a, String dir, const char *relative, const char *target) {
    String path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), relative);
#ifdef _WIN32
    return CreateSymbolicLinkA(string_cstr(a, path), target, SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
#else
    bool made = symlink(target, string_cstr(a, path)) == 0;
    CHECK(made);
    return made;
#endif
}

TEST(written_clash_replaces_a_link) {
    // A link at the last name of a path a program writes, out/latest to
    // out/x say, is replaced by a file renamed over it, as the linkers
    // write the program and its PDB, and rig a library copy on Linux:
    // what the link leads to is left as it was, and that's no clash. A
    // file written through the link, the object, and a library copy on
    // Windows (written_through), would be written into what it leads to.
    // Without the privilege to make a link on Windows, there's nothing to
    // check there.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "written_clash_replaces_a_link");
    driver_test_write(&a, dir, "out/x", str("one's program"));
    driver_test_write(&a, dir, "out/game.exe", str("an earlier build's program"));
    driver_test_write(&a, dir, "out/game.pdb", str("an earlier build's PDB"));
    driver_test_write(&a, dir, "lib/k.obj", str("an object"));
    bool links = driver_test_link(&a, dir, "out/latest", "x") && driver_test_link(&a, dir, "out/dangling", "nowhere") &&
                 driver_test_link(&a, dir, "lib/alias.obj", "k.obj") &&
                 driver_test_link(&a, dir, "out/s1.dll", "game.exe") &&
                 driver_test_link(&a, dir, "out/s2.dll", "game.pdb");
    if (!links) {
        arena_free(&a);
        return;
    }
    // An earlier workspace's program at out/x, and a link to it,
    // out/latest, where a later one writes.
    Array<Written_File> earlier = written(&a, dir, str("one"), {{WRITTEN_PROGRAM, "out/x", nullptr}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/latest", nullptr}}), {}), "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_PDB, "out/latest", nullptr}}), {}),
              "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "out/latest", nullptr}}),
                    {}),
              "its object 'D/out/latest' would replace the program of workspace 'one'");
#ifdef _WIN32
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/latest", "lib/a.dll"}}),
                    {}),
              "its library copy 'D/out/latest' would replace the program of workspace 'one'");
#else
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/latest", "lib/a.so"}}),
                    {}),
              "none");
#endif
    // A program at out/latest spelled through a directory that isn't made
    // yet replaces the link too: on Linux out/new/../latest can't be looked
    // at before out/new is made, but its last name is still the link.
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/new/../latest", nullptr}}), {}),
              "none");
    array_free(&earlier);
    // An earlier workspace's library copy written through a link at its
    // name, as on Windows, out/s1.dll to out/game.exe: its program loads
    // the copy by that name, and its bytes are in out/game.exe. A file
    // over either is a clash, though a program at out/s1.dll replaces
    // only the link. A copy of the same library there is none, as ever,
    // and one written elsewhere, through out/latest to out/x, is none.
    earlier = written(&a, dir, str("one"), {{WRITTEN_COPY, "out/s1.dll", "lib/s1.dll"}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/s1.dll", nullptr}}), {}),
              "its program 'D/out/s1.dll' would replace the library copy of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/new/../s1.dll", nullptr}}), {}),
              "its program 'D/out/new/../s1.dll' would replace the library copy of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_PDB, "out/s1.dll", nullptr}}), {}),
              "its PDB 'D/out/s1.dll' would replace the library copy of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/game.exe", nullptr}}), {}),
              "its program 'D/out/game.exe' would replace the library copy of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "out/s1.dll", nullptr}}),
                    {}),
              "its object 'D/out/s1.dll' would replace the library copy of workspace 'one'");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/s1.dll", "lib/b.dll"}}),
                    {}),
              "two libraries would be copied as 'D/out/s1.dll': D/lib/s1.dll, by workspace 'one', and D/lib/b.dll");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/s1.dll", "lib/s1.dll"}}),
                    {}),
              "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/latest", "lib/a.dll"}}),
                    {}),
              "none");
    array_free(&earlier);
    // An earlier program, and a later file at a link to it: a program
    // replaces the link alone, an object writes into the program, and so,
    // on Windows, does a library copy.
    earlier = written(&a, dir, str("one"), {{WRITTEN_PROGRAM, "out/game.exe", nullptr}});
    CHECK_STR(clash(&a, dir, earlier, written(&a, dir, {}, {{WRITTEN_PROGRAM, "out/s1.dll", nullptr}}), {}), "none");
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "out/s1.dll", nullptr}}),
                    {}),
              "its object 'D/out/s1.dll' would replace the program of workspace 'one'");
#ifdef _WIN32
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/s1.dll", "lib/a.dll"}}),
                    {}),
              "its library copy 'D/out/s1.dll' would replace the program of workspace 'one'");
#else
    CHECK_STR(clash(&a, dir, earlier,
                    written(&a, dir, {}, {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_COPY, "out/s1.dll", "lib/a.so"}}),
                    {}),
              "none");
#endif
    array_free(&earlier);
    // A link that leads nowhere is replaced too, and its target is another
    // name: a program written at out/dangling and a copy at out/nowhere are
    // two files.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "out/dangling", nullptr}, {WRITTEN_COPY, "out/nowhere", "lib/a.so"}}),
                    {}),
              "none");
    // A file it links through a link is the file the link leads to, which
    // the linker reads: the program over that file destroys it, while the
    // program over the link itself replaces the link alone, though it is
    // the --link file's very name. The object, written through, reaches
    // the file either way.
    Array<String> linked = {};
    array_add(&linked, string_printf(&a, STR_FMT "/lib/alias.obj", STR_ARG(dir)));
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "lib/k.obj", nullptr}}), linked),
              "the program would be written to 'D/lib/k.obj', which is a file it links");
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "lib/alias.obj", nullptr}}), linked),
              "none");
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "lib/new/../alias.obj", nullptr}}), linked),
              "none");
    linked[0] = string_printf(&a, STR_FMT "/lib/k.obj", STR_ARG(dir));
    CHECK_STR(clash(&a, dir, {}, written(&a, dir, {}, {{WRITTEN_PROGRAM, "lib/alias.obj", nullptr}}), linked),
              "none");
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "q", nullptr}, {WRITTEN_OBJECT, "lib/alias.obj", nullptr}}),
                    linked),
              "the program's object would be written to 'D/lib/alias.obj', which is a file it links");
    array_free(&linked);
    // The program's own files. A copy at a link to where the program, or
    // its PDB, will be: on Windows written through it, into the program
    // the linker has just put there; on Linux it replaces the link.
    Array<Written_File> own = written(&a, dir, {},
                                      {{WRITTEN_PROGRAM, "out/game.exe", nullptr},
                                       {WRITTEN_PDB, "out/game.pdb", nullptr},
                                       {WRITTEN_COPY, "out/s1.dll", "lib/s1.dll"}});
#ifdef _WIN32
    CHECK_STR(clash(&a, dir, {}, own, {}), "the library copy 'D/out/s1.dll' would replace the program");
#else
    CHECK_STR(clash(&a, dir, {}, own, {}), "none");
#endif
    own = written(&a, dir, {},
                  {{WRITTEN_PROGRAM, "out/game.exe", nullptr},
                   {WRITTEN_PDB, "out/game.pdb", nullptr},
                   {WRITTEN_COPY, "out/s2.dll", "lib/s2.dll"}});
#ifdef _WIN32
    CHECK_STR(clash(&a, dir, {}, own, {}), "the library copy 'D/out/s2.dll' would replace the program's PDB");
#else
    CHECK_STR(clash(&a, dir, {}, own, {}), "none");
#endif
    // A program written at a link, and a copy at that name: the copy
    // comes after the link is gone, so over the program on either system.
    CHECK_STR(clash(&a, dir, {},
                    written(&a, dir, {},
                            {{WRITTEN_PROGRAM, "out/latest", nullptr}, {WRITTEN_COPY, "out/latest", "lib/a.so"}}),
                    {}),
              "the library copy 'D/out/latest' would replace the program");
    arena_free(&a);
}

#ifdef _WIN32
// ---------------------------------------------------------------------------
// Windows' import libraries (link_windows.cpp's make_import_library and
// link_executable), made with the lld-link.exe beside bin/unit-tests.exe,
// where build.bat puts it beside rig.exe.

// make_import_library of `dll` as the program's library 3, in dir/imports,
// with the lld-link at `lld_link`: true or false, and its .lib or error
// (driver_test_shown) in *shown.
static bool import_library_of(Arena *a, String dir, String lld_link, String dll, String *shown) {
    String imports = string_printf(a, STR_FMT "/imports", STR_ARG(dir));
    CHECK(os_make_directories(imports));
    String library = {}, error = {};
    bool ok = make_import_library(a, lld_link, dll, 3, imports, &library, &error);
    *shown = driver_test_shown(a, dir, ok ? library : error);
    return ok;
}

TEST(import_library_made_once) {
    // The import library is imports/K-STEM.lib, made from K-STEM.def; a
    // .def whose text is the one on disk, with its .lib there, isn't made
    // again, and a DLL whose exports changed makes both again. The .def
    // names the DLL by its file's name, greet.dll, the one it's copied next
    // to the program as, not by the name inside it, test.dll.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "import_library_made_once");
    String lld_link = path_join(&a, os_executable_directory(&a), str("lld-link.exe"));
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    String dll = string_printf(&a, STR_FMT "/lib/greet.dll", STR_ARG(dir));
    String library = string_printf(&a, STR_FMT "/imports/3-greet.lib", STR_ARG(dir));
    String definition = string_printf(&a, STR_FMT "/imports/3-greet.def", STR_ARG(dir));
    String shown = {}, bytes = {};
    CHECK(import_library_of(&a, dir, lld_link, dll, &shown));
    CHECK_STR(shown, "D/imports/3-greet.lib");
    CHECK(os_read_file(&a, library, &bytes) && starts_with(bytes, "!<arch>\n"));
    CHECK(os_read_file(&a, definition, &bytes));
    CHECK_STR(bytes, "LIBRARY \"greet.dll\"\nEXPORTS\n    \"?f@@YAXXZ\"\n    \"greet_counter\" DATA\n    \"greet_heap\"\n"
                     "    \"greet_twice\"\n");

    // Made already: what's there is taken.
    CHECK(os_write_file(library, str("made before")));
    CHECK(import_library_of(&a, dir, lld_link, dll, &shown));
    CHECK(os_read_file(&a, library, &bytes));
    CHECK_STR(bytes, "made before");

    // Another DLL's exports: made again.
    const char *const names[] = {"greet_more"};
    const Test_Export kinds[] = {TEST_EXPORT_CODE};
    driver_test_write(&a, dir, "lib/greet.dll", make_test_dll(&a, names, kinds, 1));
    CHECK(import_library_of(&a, dir, lld_link, dll, &shown));
    CHECK(os_read_file(&a, library, &bytes) && starts_with(bytes, "!<arch>\n"));
    CHECK(os_read_file(&a, definition, &bytes) && contains(bytes, "greet_more") && !contains(bytes, "greet_twice"));
    arena_free(&a);
}

TEST(import_library_failed_leaves_none) {
    // An import library lld-link failed to make leaves no .lib, the last
    // one removed first, so the next build doesn't take it for a good one;
    // in a directory whose name isn't ASCII too.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "import_library_jos\xC3\xA9");
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    driver_test_write(&a, dir, "imports/3-greet.lib", str("an old import library"));
    driver_test_write(&a, dir, "imports/3-greet.def", str("an old DLL's names"));
    String dll = string_printf(&a, STR_FMT "/lib/greet.dll", STR_ARG(dir));
    String shown = {};
    CHECK(!import_library_of(&a, dir, string_printf(&a, STR_FMT "/no-lld-link.exe", STR_ARG(dir)), dll, &shown));
    CHECK(starts_with(shown, "couldn't run D/no-lld-link.exe: "));
    CHECK(!os_file_exists(string_printf(&a, STR_FMT "/imports/3-greet.lib", STR_ARG(dir))));
    // The next build makes it, though the .def written before lld-link
    // failed has the text it would write.
    String lld_link = path_join(&a, os_executable_directory(&a), str("lld-link.exe"));
    String bytes = {};
    CHECK(import_library_of(&a, dir, lld_link, dll, &shown));
    CHECK_STR(shown, "D/imports/3-greet.lib");
    CHECK(os_read_file(&a, string_printf(&a, STR_FMT "/imports/3-greet.lib", STR_ARG(dir)), &bytes) &&
          starts_with(bytes, "!<arch>\n"));
    arena_free(&a);
}

TEST(import_library_of_no_dll) {
    // A file that isn't a DLL is rig's own error, naming it, from
    // make_import_library and so from link_executable.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "import_library_of_no_dll");
    String lld_link = path_join(&a, os_executable_directory(&a), str("lld-link.exe"));
    driver_test_write(&a, dir, "lib/bad.dll", str("not a dll at all"));
    String dll = path_absolute(&a, os_current_directory(&a), string_printf(&a, STR_FMT "/lib/bad.dll", STR_ARG(dir)),
                               HOST_IS_WINDOWS);
    String shown = {};
    CHECK(!import_library_of(&a, dir, lld_link, dll, &shown));
    CHECK_STR(shown, "rig: error: 'D/lib/bad.dll' isn't a 64-bit Windows DLL");
    Array<Link_Library> libraries = {};
    Link_Library l = {};
    l.file = dll;
    l.dynamic = true;
    l.copy_as = str("bad.dll");
    array_add(&libraries, l);
    String error = {};
    String output = string_printf(&a, STR_FMT "/main.exe", STR_ARG(dir));
    CHECK(!link_executable(&a, TARGET_WINDOWS_X64, {}, libraries, dir, output, &error));
    CHECK_STR(driver_test_shown(&a, dir, error), "rig: error: 'D/lib/bad.dll' isn't a 64-bit Windows DLL");
    array_free(&libraries);
    arena_free(&a);
}

TEST(link_executable_makes_import_libraries_in_objects_imports) {
    // link_executable makes a DLL's import library in the objects'
    // directory's imports, as K-STEM.lib from K-STEM.def, K being the
    // library's place on the link line: 1 here, after a static library.
    // Nothing is made beside the DLL, where a greet.lib of the user's may
    // be. The link itself fails, having no object to link, after that.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "link_executable_imports");
    driver_test_write(&a, dir, "lib/first.lib", static_lib_bytes());
    driver_test_write(&a, dir, "lib/greet.dll", test_dll(&a));
    Array<Link_Library> libraries = {};
    Link_Library first = {};
    first.file = string_printf(&a, STR_FMT "/lib/first.lib", STR_ARG(dir));
    array_add(&libraries, first);
    Link_Library greet = {};
    greet.file = string_printf(&a, STR_FMT "/lib/greet.dll", STR_ARG(dir));
    greet.dynamic = true;
    greet.copy_as = str("greet.dll");
    array_add(&libraries, greet);
    String objects = string_printf(&a, STR_FMT "/objects", STR_ARG(dir));
    CHECK(os_make_directories(objects));
    String error = {};
    CHECK(!link_executable(&a, TARGET_WINDOWS_X64, {}, libraries, objects,
                           string_printf(&a, STR_FMT "/main.exe", STR_ARG(dir)), &error));
    String bytes = {};
    CHECK(os_read_file(&a, string_printf(&a, STR_FMT "/objects/imports/1-greet.lib", STR_ARG(dir)), &bytes) &&
          starts_with(bytes, "!<arch>\n"));
    CHECK(os_read_file(&a, string_printf(&a, STR_FMT "/objects/imports/1-greet.def", STR_ARG(dir)), &bytes) &&
          starts_with(bytes, "LIBRARY \"greet.dll\"\n"));
    Array<String> names = {};
    CHECK(os_list_directory(&a, string_printf(&a, STR_FMT "/objects/imports", STR_ARG(dir)), &names));
    CHECK_EQ(names.count, 2);
    array_free(&names);
    CHECK(os_list_directory(&a, string_printf(&a, STR_FMT "/lib", STR_ARG(dir)), &names));
    CHECK_EQ(names.count, 2);
    array_free(&names);
    array_free(&libraries);
    arena_free(&a);
}
#endif

static int usage_calls;
static void count_usage() { usage_calls++; }

// A line that rig test refuses before it reads anything: its usage, or, for
// -o and --quiet, which a test has no use for, its own message; status 2.
static int test_line_status(const char **words, s64 count) {
    Arena a = arena_make();
    Array<String> line = {};
    for (s64 i = 0; i < count; i++) array_add(&line, str(words[i]));
    usage_calls = 0;
    int status = command_test(&a, line, count_usage);
    array_free(&line);
    arena_free(&a);
    return status;
}

#define TEST_LINE_STATUS(...) ([]() { const char *words[] = {__VA_ARGS__}; return test_line_status(words, sizeof words / sizeof *words); }())

// What test_line_status(words) writes to stderr, read back from a file that
// stands in for it while it runs, so none of it reaches bin/unit-tests' own
// output; its status in *status.
static String test_line_said(Arena *a, const char **words, s64 count, int *status) {
    String dir = driver_test_directory(a, "rig_test_line");
    String path = string_printf(a, STR_FMT "/stderr.txt", STR_ARG(dir));
    fflush(stderr);
#ifdef _WIN32
    int saved = _dup(_fileno(stderr));
    FILE *file = fopen(string_cstr(a, path), "wb");
    CHECK(saved >= 0 && file);
    _dup2(_fileno(file), _fileno(stderr));
    *status = test_line_status(words, count);
    fflush(stderr);
    _dup2(saved, _fileno(stderr));
    _close(saved);
#else
    int saved = dup(fileno(stderr));
    FILE *file = fopen(string_cstr(a, path), "wb");
    CHECK(saved >= 0 && file);
    dup2(fileno(file), fileno(stderr));
    *status = test_line_status(words, count);
    fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);
#endif
    fclose(file);
    String text = {};
    CHECK(os_read_file(a, path, &text));
    return text;
}

TEST(rig_test_usage) {
    // No target, a second filter, --no-bounds-checks twice, --link or
    // --dynamic with no name, rig check's --stdin-for, and any other word
    // that starts with '-': no target or filter, but an option rig test
    // doesn't have.
    CHECK(test_line_status(nullptr, 0) == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "min", "max") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "--no-bounds-checks", "--no-bounds-checks") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "--link") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "--dynamic", "") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "--stdin-for", "a.rig") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("--stdin") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "--verbose") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("main.rig", "add", "-v") == 2 && usage_calls == 1);
    CHECK(TEST_LINE_STATUS("-", "main.rig") == 2 && usage_calls == 1);
    // -o and --quiet are said, not the usage.
    Arena a = arena_make();
    int status = 0;
    const char *output[] = {"main.rig", "-o", "out"};
    CHECK_STR(test_line_said(&a, output, 3, &status), "rig: error: rig test takes no -o\n");
    CHECK(status == 2 && usage_calls == 0);
    const char *quiet[] = {"--quiet", "main.rig"};
    CHECK_STR(test_line_said(&a, quiet, 2, &status), "rig: error: rig test takes no --quiet\n");
    CHECK(status == 2 && usage_calls == 0);
    arena_free(&a);
}

TEST(a_linked_program_that_outgrew_its_system) {
    // What only the linked program tells (spec 9.4). A Windows program's
    // header says its size in memory, a C object's variables included:
    // 0x77000000 bytes is the most Windows starts. Elsewhere the linker
    // says what can't be reached, and it's taken for the program's own
    // variables only when they're most of it.
    Arena a = arena_make();
    String dir = driver_test_directory(&a, "outgrown");
    u8 image[0x200] = {'M', 'Z'};
    image[0x3c] = 0x80;
    memcpy(image + 0x80, "PE", 2);
    const u32 sizes[] = {0x10000, 0x77000000, 0x77001000, 0xfffff000};
    Ir_Module m = {};
    for (s64 i = 0; i < 4; i++) {
        memcpy(image + 0x80 + 80, &sizes[i], 4);
        driver_test_write(&a, dir, "p.exe", String{image, sizeof image});
        String path = string_printf(&a, STR_FMT "/p.exe", STR_ARG(dir));
        CHECK_EQ(windows_image_size(path), sizes[i]);
        CHECK_EQ(outgrown(&a, &m, TARGET_WINDOWS_X64, path, true, {}), i >= 2);
        CHECK(!outgrown(&a, &m, TARGET_LINUX_X64, path, true, {}));
    }
    driver_test_write(&a, dir, "short.exe", str("MZ"));
    CHECK_EQ(windows_image_size(string_printf(&a, STR_FMT "/short.exe", STR_ARG(dir))), 0);
    CHECK_EQ(windows_image_size(string_printf(&a, STR_FMT "/none.exe", STR_ARG(dir))), 0);

    String unreached = str("ld.lld: error: a.o:(function main): relocation R_X86_64_PC32 out of range: 2147526838");
    Ir_Global g = {};
    g.size = 1000;
    array_add(&m.globals, g);
    CHECK(!outgrown(&a, &m, TARGET_LINUX_X64, {}, false, unreached));
    m.globals[0].size = 2000000000;
    CHECK(outgrown(&a, &m, TARGET_LINUX_X64, {}, false, unreached));
    CHECK(!outgrown(&a, &m, TARGET_LINUX_X64, {}, false, str("ld.lld: error: undefined symbol: gone")));
    CHECK(!outgrown(&a, &m, TARGET_LINUX_X64, {}, false, str("ld.lld: error: cannot open out of range/a.o: none")));
    array_free(&m.globals);
    arena_free(&a);
}
