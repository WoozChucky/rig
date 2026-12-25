// test_load.cpp: the loader (issue #112): which files a program's #loads
// read, in what order, each once, what's reported when one can't be, and a
// file given with its text in place of what's on disk (rig check
// --stdin-for), and any number of them (rig lsp-check's overlays, issue
// #310), with the files the #loads of #if branches not taken name
// (not_taken_loads); then #import's modules, build programs, and a
// workspace's further files (issue #116); then top-level #if (issue #147):
// what the loader decides, the files a taken branch reads, load order, and
// --stdin-for of a file only a branch not taken loads; then Preload, which
// every program imports (issue #151), and which the tests before leave out
// (no_preload_options), but import_finds_basic_with_rigs_own_places, which
// loads with rig's own places and finds Preload as file 1; then a program's
// project, its rig.lock, where its modules are found, and the scope each
// file is in (issue #252); then the lock's dependency lines, and a locked
// module found in the cache (issue #253).
// Each test writes its files under .build/tests/load/NAME/, NAME the
// test's (or the test's with a suffix, when it needs a second directory),
// and loads them from there. Uses test_os.cpp's SEPARATOR, reason,
// Saved_Variable, variable_save, variable_set and variable_restore.

#include "test.h"

#ifndef _WIN32
#include <sys/stat.h>  // chmod
#include <unistd.h>    // symlink, unlink, geteuid
#endif

// Makes .build/tests/load/NAME, and returns its path.
static String load_test_directory(Arena *a, const char *name) {
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    os_make_directory(str(".build/tests/load"));
    String dir = string_printf(a, ".build/tests/load/%s", name);
    CHECK(os_make_directory(dir));
    return dir;
}

// dir/name, as a C string for CHECK_STR.
static const char *in_directory(Arena *a, String dir, const char *name) {
    return string_cstr(a, string_printf(a, STR_FMT "/%s", STR_ARG(dir), name));
}

// Writes `text` into dir/name; the directories on the way must exist.
static void write_source(Arena *a, String dir, const char *name, const char *text) {
    CHECK(os_write_file(str(in_directory(a, dir, name)), str(text)));
}

// Options that leave Preload out (Load_Options.no_preload), which the tests
// of the loader's other rules give: they count the files a program reads
// and name them by index, and those with places of their own have no
// Preload there. The tests of Preload, at the end, keep it, as does
// import_finds_basic_with_rigs_own_places.
static Load_Options no_preload_options() {
    Load_Options options = {};
    options.no_preload = true;
    return options;
}

// load_program on dir/main.rig, read from the file as rig build reads it.
static Ast_File *load_main(Arena *a, Diagnostics *d, String dir) {
    String path = str(in_directory(a, dir, "main.rig"));
    String text = {};
    CHECK(os_read_file(a, path, &text));
    Load_Options options = no_preload_options();
    return load_program(a, d, path, text, &options);
}

// `relative`, a path from the directory rig runs in with '/' between its
// names, made absolute by hand, as the debug information names the file:
// the directory, then the names, each after the host's separator.
static const char *in_current_directory(Arena *a, String relative) {
    String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(os_current_directory(a)), STR_ARG(relative));
    char *out = arena_new_array<char>(a, path.count + 1);
    for (s64 i = 0; i < path.count; i++) out[i] = path.data[i] == '/' ? SEPARATOR : (char)path.data[i];
    out[path.count] = 0;
    return out;
}

// dir/name's absolute path (in_current_directory) as a #load's string
// writes it: each '\', Windows' separator, written "\\".
static const char *absolute_in_a_string(Arena *a, String dir, const char *name) {
    const char *absolute = in_current_directory(a, str(in_directory(a, dir, name)));
    s64 n = (s64)strlen(absolute);
    char *escaped = arena_new_array<char>(a, 2 * n + 1);
    s64 k = 0;
    for (s64 i = 0; i < n; i++) {
        if (absolute[i] == '\\') escaped[k++] = '\\';
        escaped[k++] = absolute[i];
    }
    escaped[k] = 0;
    return escaped;
}

// The paths of d's files, in their order, one per line.
static String file_paths(Arena *a, Diagnostics *d) {
    String all = string_printf(a, "");
    for (s64 i = 0; i < d->files.count; i++) {
        all = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(all), STR_ARG(d->files[i].path));
    }
    return all;
}

// Checks that m is "cannot read 'PATH': MESSAGE", at file:line:col. Only
// up to MESSAGE: the system's reason differs between systems.
static void check_cannot_read(Arena *a, Diagnostic *m, s32 file, s32 line, s32 col, String path) {
    CHECK_EQ(m->pos.file, file);
    CHECK_EQ(m->pos.line, line);
    CHECK_EQ(m->pos.col, col);
    String start = string_printf(a, "cannot read '" STR_FMT "': ", STR_ARG(path));
    CHECK(m->message.count > start.count);
    if (m->message.count > start.count) {
        CHECK_STR(string_slice(m->message, 0, start.count), string_cstr(a, start));
    }
}

// Checks that m is "cannot read 'PATH': MESSAGE", MESSAGE the system's
// reason for `error` (an errno on Linux, a GetLastError() code on Windows).
static void check_cannot_read_because(Arena *a, Diagnostic *m, String path, u32 error) {
    String expected = string_printf(a, "cannot read '" STR_FMT "': %s", STR_ARG(path), reason(a, error));
    CHECK_STR(m->message, string_cstr(a, expected));
}

TEST(load_one_file) {
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_one_file");
    write_source(&a, dir, "main.rig", "#load \"b.rig\";\nmain :: () { helper(); }\n");
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        // Named from the loading file's directory, and located, as the main
        // file is, for the debug information: from the directory rig runs
        // in.
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "b.rig"));
        const char *names[2] = {"main.rig", "b.rig"};
        const char *directory = string_cstr(&a, os_current_directory(&a));
        for (s64 i = 0; i < 2; i++) {
            CHECK_STR(d.files[i].directory, directory);
            CHECK_STR(d.files[i].absolute_path, in_current_directory(&a, str(in_directory(&a, dir, names[i]))));
        }
    }
    // One tree with both files' procedures, the main file's first.
    CHECK(tree != nullptr);
    if (tree) {
        CHECK_EQ(tree->procs.count, 2);
        if (tree->procs.count == 2) {
            CHECK_STR(tree->procs[0]->name, "main");
            CHECK_EQ(tree->procs[0]->pos.file, 0);
            CHECK_STR(tree->procs[1]->name, "helper");
            CHECK_EQ(tree->procs[1]->pos.file, 1);
        }
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_relative_to_the_loading_file) {
    // sub/b.rig's #load "c.rig" is sub/c.rig: paths are relative to the
    // file holding the #load, not to the main file or the current directory.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_relative_to_the_loading_file");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "main.rig", "#load \"sub/b.rig\";\n");
    write_source(&a, dir, "sub/b.rig", "#load \"c.rig\";\n");
    write_source(&a, dir, "sub/c.rig", "c :: () {}\n");
    load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) CHECK_STR(d.files[2].path, in_directory(&a, dir, "sub/c.rig"));
    diag_free(&d);
    arena_free(&a);
}

#ifdef _WIN32
TEST(load_with_backslashes) {
    // On Windows '\' is a separator, as '/' is: main.rig's #load "sub\b.rig"
    // is b.rig in sub, and b.rig's #load "c.rig" is c.rig next to it. The
    // directory, .build/tests/..., ends in '/', so the joined paths are
    // written with '/' (load_path): sub/b.rig and sub/c.rig. An absolute
    // path, C:\..., stays as it is: the same c.rig, loaded once.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_with_backslashes");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    const char *absolute = absolute_in_a_string(&a, dir, "sub/c.rig");
    write_source(&a, dir, "main.rig", "#load \"sub\\\\b.rig\";\n");
    write_source(&a, dir, "sub/b.rig",
                 string_cstr(&a, string_printf(&a, "#load \"c.rig\";\n#load \"%s\";\n", absolute)));
    write_source(&a, dir, "sub/c.rig", "c :: () {}\n");
    load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "sub/b.rig"));
        CHECK_STR(d.files[2].path, in_directory(&a, dir, "sub/c.rig"));
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_from_a_verbatim_main_path) {
    // A main file named with Windows' \\?\ prefix has its #loads resolved
    // all the same: '/' made '\', '.' and '..' taken out, as the system
    // won't under that prefix. main.rig's #load "sub/b.rig" is
    // \\?\...\sub\b.rig, whose #load "./c.rig" is \\?\...\sub\c.rig, and
    // whose #load "../main.rig" is the main file, loaded once.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_from_a_verbatim_main_path");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "main.rig", "#load \"sub/b.rig\";\nmain :: () {}\n");
    write_source(&a, dir, "sub/b.rig", "#load \"../main.rig\";\n#load \"./c.rig\";\nb :: () {}\n");
    write_source(&a, dir, "sub/c.rig", "c :: () {}\n");
    String verbatim = string_printf(&a, "\\\\?\\%s", in_current_directory(&a, str(in_directory(&a, dir, "main.rig"))));
    String text = {};
    CHECK(os_read_file(&a, verbatim, &text));
    Load_Options options = no_preload_options();
    Ast_File *tree = load_program(&a, &d, verbatim, text, &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        const char *names[3] = {"main.rig", "sub/b.rig", "sub/c.rig"};
        for (s64 i = 0; i < 3; i++) {
            const char *absolute = in_current_directory(&a, str(in_directory(&a, dir, names[i])));
            CHECK_STR(d.files[i].path, string_cstr(&a, string_printf(&a, "\\\\?\\%s", absolute)));
        }
    }
    CHECK(tree != nullptr);
    if (tree) CHECK_EQ(tree->procs.count, 3);
    diag_free(&d);
    arena_free(&a);
}
#else
TEST(load_backslash_is_part_of_a_name) {
    // On Linux '\' is no separator, but a character of a name, as any other:
    // main.rig's #load "a\\b.rig" is the one file a\b.rig, next to it, whose
    // #load "c.rig" is c.rig next to it too, not a\c.rig. Nor does a '\'
    // first make a path absolute: its #load "\\x.rig" is \x.rig, next to it.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_backslash_is_part_of_a_name");
    write_source(&a, dir, "main.rig", "#load \"a\\\\b.rig\";\n");
    write_source(&a, dir, "a\\b.rig", "#load \"c.rig\";\n#load \"\\\\x.rig\";\n");
    write_source(&a, dir, "c.rig", "c :: () {}\n");
    write_source(&a, dir, "\\x.rig", "x :: () {}\n");
    load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 4);
    if (d.files.count == 4) {
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "a\\b.rig"));
        CHECK_STR(d.files[2].path, in_directory(&a, dir, "c.rig"));
        CHECK_STR(d.files[3].path, in_directory(&a, dir, "\\x.rig"));
    }
    diag_free(&d);
    arena_free(&a);
}
#endif

TEST(load_once_by_identity) {
    // One file named several ways is loaded once, so its declarations
    // aren't declared twice: by the system's file id, not by the path's
    // text. On Windows its name in another case is it too, and on Linux a
    // symbolic link to it. A link's name is one only the id can know it by:
    // on Windows, where every other name here comes to b.rig's path once
    // made absolute and its case folded, that's a hard link's, hard.rig.
    // It's named as its first #load names it.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_once_by_identity");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
#ifdef _WIN32
    const char *hard = in_directory(&a, dir, "hard.rig");
    DeleteFileA(hard);
    CHECK(CreateHardLinkA(hard, in_directory(&a, dir, "b.rig"), nullptr));
    write_source(&a, dir, "main.rig",
                 "#load \"b.rig\";\n#load \"./b.rig\";\n#load \"sub/../b.rig\";\n#load \"B.RIG\";\n"
                 "#load \"hard.rig\";\n");
#else
    String link = str(in_directory(&a, dir, "link.rig"));
    unlink(string_cstr(&a, link));
    CHECK(symlink("b.rig", string_cstr(&a, link)) == 0);
    write_source(&a, dir, "main.rig",
                 "#load \"b.rig\";\n#load \"./b.rig\";\n#load \"sub/../b.rig\";\n#load \"link.rig\";\n");
#endif
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, in_directory(&a, dir, "b.rig"));
    CHECK(tree != nullptr);
    if (tree) CHECK_EQ(tree->procs.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_by_absolute_path) {
    // An absolute path stays as it is, on every system: b.rig, by the path
    // from main.rig's directory and then by its absolute path, is one file,
    // loaded once and named as the first #load names it.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_by_absolute_path");
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
    write_source(&a, dir, "main.rig",
                 string_cstr(&a, string_printf(&a, "#load \"b.rig\";\n#load \"%s\";\n",
                                               absolute_in_a_string(&a, dir, "b.rig"))));
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, in_directory(&a, dir, "b.rig"));
    CHECK(tree != nullptr);
    if (tree) CHECK_EQ(tree->procs.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_cycle_back_to_main) {
    // b.rig loading the main file back loads nothing more: the main file's
    // id was taken before its loads were followed.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_cycle_back_to_main");
    write_source(&a, dir, "main.rig", "#load \"b.rig\";\nmain :: () {}\n");
    write_source(&a, dir, "b.rig", "#load \"main.rig\";\nhelper :: () {}\n");
    load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_order_is_breadth_first) {
    // The main file, then the files it loads in the order of their #loads,
    // then the files those load, level by level: c.rig, loaded by the main
    // file, comes before d.rig, loaded by b.rig; and d.rig before e.rig, as
    // b.rig comes before c.rig, and both before f.rig, loaded by d.rig. A
    // stack of files to read would give main, b, c, e, d, f, and a walk
    // that went down into b.rig's loads before c.rig's main, b, c, d, f, e,
    // even with each file numbered as its #load is met. The files are parsed
    // in that order too, so their declarations come in it.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_order_is_breadth_first");
    write_source(&a, dir, "main.rig", "#load \"b.rig\";\n#load \"c.rig\";\nmain :: () {}\n");
    write_source(&a, dir, "b.rig", "#load \"d.rig\";\nb :: () {}\n");
    write_source(&a, dir, "c.rig", "#load \"e.rig\";\nc :: () {}\n");
    write_source(&a, dir, "d.rig", "#load \"f.rig\";\nd :: () {}\n");
    write_source(&a, dir, "e.rig", "e :: () {}\n");
    write_source(&a, dir, "f.rig", "f :: () {}\n");
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d), "");
    const char *names[] = {"main", "b", "c", "d", "e", "f"};
    String expected = string_printf(&a, "");
    for (s64 i = 0; i < 6; i++) {
        expected = string_printf(&a, STR_FMT STR_FMT "/%s.rig\n", STR_ARG(expected), STR_ARG(dir), names[i]);
    }
    CHECK_STR(file_paths(&a, &d), string_cstr(&a, expected));
    CHECK(tree != nullptr);
    if (tree) {
        CHECK_EQ(tree->procs.count, 6);
        for (s64 i = 0; i < 6 && i < tree->procs.count; i++) CHECK_STR(tree->procs[i]->name, names[i]);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_missing_file) {
    // At the #load's string, in the file holding it, with the system's
    // reason. Once: the later #loads name the same file, known by its path,
    // as it has no id, written with a '.', a '..' or a doubled separator.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_missing_file");
    write_source(&a, dir, "main.rig",
                 "#load \"nope.rig\";\nmain :: () {}\n#load \"./nope.rig\";\n#load \"sub/../nope.rig\";\n"
                 "#load \".//nope.rig\";\n");
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        String path = str(in_directory(&a, dir, "nope.rig"));
        check_cannot_read(&a, &d.messages[0], 0, 1, 7, path);
#ifdef _WIN32
        check_cannot_read_because(&a, &d.messages[0], path, ERROR_FILE_NOT_FOUND);
#else
        check_cannot_read_because(&a, &d.messages[0], path, ENOENT);
#endif
    }
    // The tree is still there, so the checker can check the rest.
    CHECK(tree != nullptr);
    if (tree) CHECK_EQ(tree->procs.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_missing_file_by_absolute_path) {
    // A missing file's path is made absolute, from the directory rig runs
    // in, before it's compared: nope.rig by the path from main.rig's
    // directory and by its absolute path is one file, reported once. On
    // Windows '\' is '/' too, in .\nope.rig and sub\..\nope.rig.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_missing_file_by_absolute_path");
    const char *absolute = absolute_in_a_string(&a, dir, "nope.rig");
#ifdef _WIN32
    const char *more = "#load \".\\\\nope.rig\";\n#load \"sub\\\\..\\\\nope.rig\";\n";
#else
    const char *more = "";
#endif
    write_source(&a, dir, "main.rig",
                 string_cstr(&a, string_printf(&a, "#load \"nope.rig\";\n#load \"%s\";\n%s", absolute, more)));
    load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) check_cannot_read(&a, &d.messages[0], 0, 1, 7, str(in_directory(&a, dir, "nope.rig")));
    diag_free(&d);
    arena_free(&a);
}

TEST(load_missing_file_in_another_case) {
    // A missing file, known by its path, is one file under names that differ
    // in case alone on Windows, where a name's case doesn't matter, whatever
    // the letters: NOPE.RIG is nope.rig, and Ä.rig is ä.rig, as on a macOS
    // volume that ignores case. On Linux, where it does, they're four files,
    // each reported.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_missing_file_in_another_case");
    write_source(&a, dir, "main.rig",
                 "#load \"nope.rig\";\n#load \"NOPE.RIG\";\n#load \"\xC3\x84.rig\";\n#load \"\xC3\xA4.rig\";\n");
    load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 1);
    if (os_folds_case(dir)) {
        CHECK_EQ(d.messages.count, 2);
        if (d.messages.count == 2) {
            check_cannot_read(&a, &d.messages[0], 0, 1, 7, str(in_directory(&a, dir, "nope.rig")));
            check_cannot_read(&a, &d.messages[1], 0, 3, 7, str(in_directory(&a, dir, "\xC3\x84.rig")));
        }
    } else {
        CHECK_EQ(d.messages.count, 4);
        if (d.messages.count == 4) {
            check_cannot_read(&a, &d.messages[0], 0, 1, 7, str(in_directory(&a, dir, "nope.rig")));
            check_cannot_read(&a, &d.messages[1], 0, 2, 7, str(in_directory(&a, dir, "NOPE.RIG")));
            check_cannot_read(&a, &d.messages[2], 0, 3, 7, str(in_directory(&a, dir, "\xC3\x84.rig")));
            check_cannot_read(&a, &d.messages[3], 0, 4, 7, str(in_directory(&a, dir, "\xC3\xA4.rig")));
        }
    }
    diag_free(&d);
    arena_free(&a);
}

#ifndef _WIN32
TEST(load_missing_file_through_a_link) {
    // A file that isn't there has no id, so it's known by its path alone: a
    // link to it, gone.rig, is another file, reported again.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_missing_file_through_a_link");
    String link = str(in_directory(&a, dir, "gone.rig"));
    unlink(string_cstr(&a, link));
    CHECK(symlink("nope.rig", string_cstr(&a, link)) == 0);
    write_source(&a, dir, "main.rig", "#load \"nope.rig\";\n#load \"gone.rig\";\n");
    load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(d.messages.count, 2);
    if (d.messages.count == 2) {
        check_cannot_read(&a, &d.messages[0], 0, 1, 7, str(in_directory(&a, dir, "nope.rig")));
        check_cannot_read(&a, &d.messages[1], 0, 2, 7, link);
    }
    diag_free(&d);
    arena_free(&a);
}
#endif

TEST(load_a_directory) {
    // d.rig is a directory: a .rig file by its name, with an id as any file
    // has, but it can't be read. Reported once, however it's named.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_a_directory");
    CHECK(os_make_directory(str(in_directory(&a, dir, "d.rig"))));
    write_source(&a, dir, "main.rig", "#load \"d.rig\";\n#load \"./d.rig\";\n");
    load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        // With the reason reading it gave, not "access denied", nor another
        // call's.
        String path = str(in_directory(&a, dir, "d.rig"));
        check_cannot_read(&a, &d.messages[0], 0, 1, 7, path);
#ifdef _WIN32
        check_cannot_read_because(&a, &d.messages[0], path, ERROR_DIRECTORY_NOT_SUPPORTED);
#else
        check_cannot_read_because(&a, &d.messages[0], path, EISDIR);
#endif
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_not_a_rig_file) {
    // b.txt is there, and would parse, but it isn't a .rig file, so it isn't
    // read.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_not_a_rig_file");
    write_source(&a, dir, "main.rig", "#load \"b.txt\";\nmain :: () {}\n");
    write_source(&a, dir, "b.txt", "helper :: () {}\n");
    load_main(&a, &d, dir);
    String expected = string_printf(&a, "1:7: '" STR_FMT "/b.txt' isn't a .rig file\n", STR_ARG(dir));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_error_in_a_loaded_file) {
    // A #load in sub/b.rig that can't be read is reported in sub/b.rig, at
    // its string, and names the path found from sub/b.rig's directory.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_error_in_a_loaded_file");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "main.rig", "#load \"sub/b.rig\";\n");
    write_source(&a, dir, "sub/b.rig", "helper :: () {}\n#load \"nope.rig\";\n");
    load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 2);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        check_cannot_read(&a, &d.messages[0], 1, 2, 7, str(in_directory(&a, dir, "sub/nope.rig")));
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_goes_on_after_an_error) {
    // A #load that fails stops nothing: the main file's next #load is still
    // followed, and b.rig, loaded after the failure, is read and parsed.
    // b.rig's own failing #loads, one of each kind, are reported in it, at
    // their strings, and its #load after them is followed: c.rig is loaded.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_goes_on_after_an_error");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "main.rig", "#load \"nope.rig\";\n#load \"b.rig\";\n");
    write_source(&a, dir, "b.rig",
                 "#load \"sub/x.txt\";\n#load \"\";\n#load \"x\\0.rig\";\n#load \"c.rig\";\nhelper :: () {}\n");
    write_source(&a, dir, "c.rig", "c :: () {}\n");
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 3);
    CHECK(tree != nullptr);
    if (tree) {
        CHECK_EQ(tree->procs.count, 2);
        if (tree->procs.count == 2) {
            CHECK_STR(tree->procs[0]->name, "helper");
            CHECK_STR(tree->procs[1]->name, "c");
        }
    }
    CHECK_EQ(d.messages.count, 4);
    if (d.messages.count == 4) {
        check_cannot_read(&a, &d.messages[0], 0, 1, 7, str(in_directory(&a, dir, "nope.rig")));
        Diagnostic *m = &d.messages[1];
        CHECK_EQ(m->pos.file, 1);
        CHECK_EQ(m->pos.line, 1);
        CHECK_EQ(m->pos.col, 7);
        String expected = string_printf(&a, "'" STR_FMT "/sub/x.txt' isn't a .rig file", STR_ARG(dir));
        CHECK_STR(m->message, string_cstr(&a, expected));
        m = &d.messages[2];
        CHECK_EQ(m->pos.file, 1);
        CHECK_EQ(m->pos.line, 2);
        CHECK_EQ(m->pos.col, 7);
        CHECK_STR(m->message, "a #load path can't be empty");
        m = &d.messages[3];
        CHECK_EQ(m->pos.file, 1);
        CHECK_EQ(m->pos.line, 3);
        CHECK_EQ(m->pos.col, 7);
        CHECK_STR(m->message, "a #load path can't contain a zero byte");
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_goes_on_after_a_syntax_error) {
    // A file that doesn't lex or parse cleanly is still followed, as the
    // tree holds every file's declarations, broken ones included (load.h):
    // main.rig's literal 0x has no digits, and b.rig's x has no value, but
    // b.rig is loaded, its #load after the error is followed, and c.rig,
    // whose turn comes after b.rig's errors, is parsed as any file is.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_goes_on_after_a_syntax_error");
    write_source(&a, dir, "main.rig", "#load \"b.rig\";\nmain :: () { n := 0x; }\n");
    write_source(&a, dir, "b.rig", "x :: ;\n#load \"c.rig\";\nhelper :: () {}\n");
    write_source(&a, dir, "c.rig", "c :: () {}\n");
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 3);
    CHECK(tree != nullptr);
    if (tree) {
        // b.rig's broken x too.
        CHECK_EQ(tree->procs.count, 4);
        if (tree->procs.count == 4) {
            CHECK_STR(tree->procs[0]->name, "main");
            CHECK_STR(tree->procs[1]->name, "x");
            CHECK_STR(tree->procs[2]->name, "helper");
            CHECK_STR(tree->procs[3]->name, "c");
        }
    }
    // One error in the main file, at its 0x, and one in b.rig, at x's
    // missing value; none in c.rig.
    diag_sort(&d);
    CHECK_STR(messages(&a, &d), "2:19: number literal '0x' has no digits\n"
                                "1:6: expected an expression, found ';'\n");
    if (d.messages.count == 2) {
        CHECK_EQ(d.messages[0].pos.file, 0);
        CHECK_EQ(d.messages[1].pos.file, 1);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_lexes_each_file_on_its_own) {
    // Each file is lexed on its own (spec 2.1): b.rig, saved by an editor
    // that starts a file with a UTF-8 byte-order mark, has it skipped as the
    // main file's is, so its bytes aren't taken for non-ASCII text. Its
    // block comment never closed ends with it, an error at the comment's
    // start, and doesn't run into c.rig, whose c is declared as usual.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_lexes_each_file_on_its_own");
    write_source(&a, dir, "main.rig", "#load \"b.rig\";\n#load \"c.rig\";\n");
    write_source(&a, dir, "b.rig", "\xEF\xBB\xBFhelper :: () {}\n/* never closed");
    write_source(&a, dir, "c.rig", "c :: () {}\n");
    Ast_File *tree = load_main(&a, &d, dir);
    CHECK_EQ(d.files.count, 3);
    CHECK_STR(messages(&a, &d), "2:1: unterminated block comment\n");
    if (d.messages.count == 1) CHECK_EQ(d.messages[0].pos.file, 1);
    CHECK(tree != nullptr);
    if (tree) {
        // helper, at column 1 as the mark counts no column; the broken
        // declaration the comment's error token makes, in b.rig; then c, in
        // c.rig.
        CHECK_EQ(tree->procs.count, 3);
        if (tree->procs.count == 3) {
            CHECK_STR(tree->procs[0]->name, "helper");
            CHECK_EQ(tree->procs[0]->pos.col, 1);
            CHECK(tree->procs[1]->is_broken);
            CHECK_EQ(tree->procs[1]->pos.file, 1);
            CHECK_STR(tree->procs[2]->name, "c");
            CHECK_EQ(tree->procs[2]->pos.file, 2);
        }
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_empty_or_zero_byte_path) {
    // A string can hold a zero byte (\0), but a path can't: the system would
    // take the path as ending there, so "b.rig\0junk.rig", a .rig file by its
    // bytes, would read b.rig. Neither it nor an empty path names a file, so
    // each is reported, at its string, and nothing is read.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_empty_or_zero_byte_path");
    write_source(&a, dir, "main.rig", "#load \"b.rig\\0junk.rig\";\n#load \"b.rig\\0\";\n#load \"\";\n");
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
    load_main(&a, &d, dir);
    CHECK_STR(messages(&a, &d),
              "1:7: a #load path can't contain a zero byte\n"
              "2:7: a #load path can't contain a zero byte\n"
              "3:7: a #load path can't be empty\n");
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_failure_loses_a_file) {
    // Every kind of #load that fails leaves the program without a file, and
    // the tree says so (Ast_File.lost_a_file): a file that can't be read, a
    // directory, a file that isn't a .rig file, an empty path and one with a
    // zero byte; a #load with no string, its quotes forgotten or never
    // closed, which names no file the parser could keep; and one in a body,
    // among a struct's fields, after a signature or where a ';' should be,
    // which only the top level can have, reported, in column 1 or not, or
    // passed over with a statement skipped after another error (`x := 1 2
    // #load "b.rig";`); one passed over after stray tokens, on the way to a
    // declaration later on its line (`* #load "b.rig"; main :: ...`); and
    // one passed over with a type given up at an #if among its fields, in
    // the #if's branch or after it.
    // So does a loaded file's #load that fails, and a failure stays recorded
    // when a file parsed later has none. A file loaded twice, the main file
    // loaded back, a syntax error in a loaded file, a #load missing only its
    // ';', one in column 1 at the end of a body or a struct never closed
    // (read again at the top level), or one starting the line where the
    // recovery resumes after an error (after a stray call, a constant's
    // extra value, a load's stray token or a signature with no body) loses
    // nothing.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_failure_loses_a_file");
    CHECK(os_make_directory(str(in_directory(&a, dir, "d.rig"))));
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
    write_source(&a, dir, "b.txt", "helper :: () {}\n");
    write_source(&a, dir, "broken.rig", "x :: ;\n");
    write_source(&a, dir, "c.rig", "#load \"nope.rig\";\n");
    write_source(&a, dir, "e.rig", "#load nope.rig;\n");
    struct Case {
        const char *text;
        bool lost;
    };
    Case cases[] = {
        {"#load \"nope.rig\";\n", true},
        {"#load \"d.rig\";\n", true},
        {"#load \"b.txt\";\n", true},
        {"#load \"\";\n", true},
        {"#load \"b.rig\\0\";\n", true},
        {"#load b.rig;\n", true},
        {"#load \"b.rig;\n", true},
        {"#load \"c.rig\";\n", true},
        {"#load \"e.rig\";\n", true},
        {"main :: () { #load \"b.rig\"; }\n", true},
        {"V :: struct {\n    #load \"b.rig\";\n}\n", true},
        {"S :: struct {\n    x: int;\n#if A {\n    #load \"b.rig\";\n}\n}\n", true},
        {"S :: struct {\n    x: int;\n    #if A {\n        #load \"b.rig\";\n    }\n}\n", true},
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n#load \"b.rig\";\n}\n", true},
        {"f :: () #load \"b.rig\"; {}\n", true},
        {"main :: () {\n    x := 1 #load \"b.rig\";\n}\n", true},
        {"main :: () {\n    x := 1 2 #load \"b.rig\";\n}\n", true},
        {"N :: 1 #load \"b.rig\";\n", true},
        {"main :: () {\n    x := ;\n#load \"b.rig\";\n}\n", true},
        {"main :: () {\n    x := ;\n    #load \"b.rig\";\n}\n", true},
        {"* #load \"b.rig\"; main :: () {}\n", true},
        {"#load \"nope.rig\";\n#load \"b.rig\";\n", true},
        {"main :: () { #load \"b.txt\"; }\n#load \"b.rig\";\n", true},
        {"#load \"c.rig\";\n#load \"b.rig\";\n", true},
        {"#load \"b.rig\";\n#load \"./b.rig\";\n#load \"main.rig\";\n", false},
        {"#load \"broken.rig\";\n", false},
        {"#load \"b.rig\"\n", false},
        {"main :: () {\n#load \"b.rig\";\n", false},
        {"S :: struct {\n    x: int;\n#load \"b.rig\";\n", false},
        {"foo(1)\n#load \"b.rig\";\n", false},
        {"N :: 1 2\n#load \"b.rig\";\n", false},
        {"#load \"b.rig\" x;\n#load \"./b.rig\";\n", false},
        {"f :: ()\n#load \"b.rig\";\n", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Diagnostics d = {};
        Load_Options options = no_preload_options();
        String path = str(in_directory(&a, dir, "main.rig"));
        Ast_File *tree = load_program(&a, &d, path, str(cases[i].text), &options);
        // Which case failed, as a '1 != 0' alone doesn't say.
        if (tree->lost_a_file != cases[i].lost) fprintf(stderr, "  case %lld: %s", (long long)i, cases[i].text);
        CHECK_EQ(tree->lost_a_file, cases[i].lost);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(load_with_stdin_path) {
    // rig check --stdin: the text comes from elsewhere, and its path names
    // a file that needn't exist, but its #loads are found from that path's
    // directory all the same. b.rig loading the main file back loads
    // nothing, as when it exists: with no id to know it by, it's known by
    // its path, ./absent.rig as absent.rig, and on Windows ABSENT.RIG too.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_with_stdin_path");
#ifdef _WIN32
    write_source(&a, dir, "b.rig",
                 "#load \"absent.rig\";\n#load \"./absent.rig\";\n#load \"ABSENT.RIG\";\nhelper :: () {}\n");
#else
    write_source(&a, dir, "b.rig", "#load \"absent.rig\";\n#load \"./absent.rig\";\nhelper :: () {}\n");
#endif
    String path = str(in_directory(&a, dir, "absent.rig"));
    CHECK(!os_file_exists(path));
    Load_Options options = no_preload_options();
    load_program(&a, &d, path, str("#load \"b.rig\";\nmain :: () { helper(); }\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK_STR(d.files[0].path, in_directory(&a, dir, "absent.rig"));
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "b.rig"));
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_same_file_by_identity) {
    // load_same_file knows a file as the loader does: a.rig, there, by its
    // id, however it's named; gone.rig, not there, by its path made
    // absolute, with '.' and '..' taken out by the text alone, so sub needn't
    // exist. On Windows a name's case doesn't matter, with an id or without,
    // and '\' separates; on Linux A.RIG isn't there, so it has no id, and
    // isn't a.rig, which has one. Two files known the same way, b.rig and
    // a.rig by their ids, other.rig and gone.rig by their paths, are two.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_same_file_by_identity");
    write_source(&a, dir, "a.rig", "a :: () {}\n");
    write_source(&a, dir, "b.rig", "b :: () {}\n");
    CHECK(!os_file_exists(str(in_directory(&a, dir, "gone.rig"))));
    CHECK(!os_file_exists(str(in_directory(&a, dir, "other.rig"))));
    String a_rig = str(in_directory(&a, dir, "a.rig"));
    String gone = str(in_directory(&a, dir, "gone.rig"));
    CHECK(load_same_file(a_rig, a_rig));
    CHECK(load_same_file(a_rig, str(in_directory(&a, dir, "./a.rig"))));
    CHECK(load_same_file(gone, str(in_directory(&a, dir, "sub/../gone.rig"))));
    CHECK(!load_same_file(a_rig, gone));
    CHECK(!load_same_file(a_rig, str(in_directory(&a, dir, "b.rig"))));
    CHECK(!load_same_file(gone, str(in_directory(&a, dir, "other.rig"))));
    // nosub isn't there either. A path with an id never names the same file
    // as one without, even when the two made absolute are one path.
    CHECK(!os_file_exists(str(in_directory(&a, dir, "nosub"))));
    String through_nosub = str(in_directory(&a, dir, "nosub/../a.rig"));
#ifdef _WIN32
    CHECK(load_same_file(string_printf(&a, STR_FMT "\\A.RIG", STR_ARG(dir)), a_rig));
    CHECK(load_same_file(str(in_directory(&a, dir, "GONE.RIG")), gone));
    // The system takes nosub/.. out by the text alone, so that path reaches
    // a.rig and has its id.
    CHECK(load_same_file(through_nosub, a_rig));
#else
    // On a volume that ignores case, macOS's by default, A.RIG is a.rig,
    // by its id, and GONE.RIG is gone.rig, by its folded path.
    if (os_folds_case(dir)) {
        CHECK(load_same_file(str(in_directory(&a, dir, "A.RIG")), a_rig));
        CHECK(load_same_file(str(in_directory(&a, dir, "GONE.RIG")), gone));
    } else {
        CHECK(!load_same_file(str(in_directory(&a, dir, "A.RIG")), a_rig));
    }
    // The system resolves nosub/.. through nosub, so that path has no id
    // while a.rig has one: they aren't one file.
    CHECK(!load_same_file(through_nosub, a_rig));
#endif
    arena_free(&a);
}

// load_program on dir/main.rig, read from the file, with `file`'s text
// `text` in place of what's on disk (rig check --stdin-for), `file` a path
// from the directory the tests run in. *reached says whether the program
// reached it.
static Ast_File *load_main_with_stdin_for(Arena *a, Diagnostics *d, String dir, String file, const char *text,
                                          bool *reached) {
    String path = str(in_directory(a, dir, "main.rig"));
    String main_text = {};
    CHECK(os_read_file(a, path, &main_text));
    Load_Options options = no_preload_options();
    options.stdin_for = file;
    options.stdin_text = str(text);
    options.stdin_for_reached = reached;
    return load_program(a, d, path, main_text, &options);
}

// What the --stdin-for and overlay tests below give for h.rig, and what's
// on disk when it is there: a text with a procedure main.rig calls, and
// one without.
static const char *const STDIN_H = "greet :: () {}\n";
static const char *const DISK_H = "nothing :: () {}\n";

// Checks that dir/main.rig's program, loading dir/h.rig, took h.rig's text
// from stdin_text, or from an overlay: reached (an overlay's caller passes
// true, as it has no reach to say), with no messages, h.rig named by its
// #load, and main's and greet's procedures, h.rig's on disk not read.
static void check_h_from_stdin(Arena *a, Diagnostics *d, String dir, Ast_File *tree, bool reached) {
    CHECK(reached);
    CHECK_STR(messages(a, d), "");
    CHECK_EQ(d->files.count, 2);
    if (d->files.count == 2) {
        CHECK_STR(d->files[1].path, in_directory(a, dir, "h.rig"));
        CHECK_STR(d->files[1].text, STDIN_H);
    }
    CHECK(tree != nullptr);
    if (tree) {
        CHECK(!tree->lost_a_file);
        CHECK_EQ(tree->procs.count, 2);
        if (tree->procs.count == 2) {
            CHECK_STR(tree->procs[0]->name, "main");
            CHECK_STR(tree->procs[1]->name, "greet");
        }
    }
}

TEST(load_stdin_for_a_file_on_disk) {
    // h.rig is there, but its text is the one given: it's what an editor
    // holds, not yet saved.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_stdin_for_a_file_on_disk");
    write_source(&a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
    write_source(&a, dir, "h.rig", DISK_H);
    bool reached = false;
    Ast_File *tree = load_main_with_stdin_for(&a, &d, dir, str(in_directory(&a, dir, "h.rig")), STDIN_H, &reached);
    check_h_from_stdin(&a, &d, dir, tree, reached);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_stdin_for_a_missing_file) {
    // h.rig isn't there, as a file an editor has made and not yet saved:
    // its text is the one given, with no "cannot read", and no file lost.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_stdin_for_a_missing_file");
    write_source(&a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
    CHECK(!os_file_exists(str(in_directory(&a, dir, "h.rig"))));
    bool reached = false;
    Ast_File *tree = load_main_with_stdin_for(&a, &d, dir, str(in_directory(&a, dir, "h.rig")), STDIN_H, &reached);
    check_h_from_stdin(&a, &d, dir, tree, reached);
    diag_free(&d);
    arena_free(&a);
}

// load_stdin_for_another_spelling's cases, in `dir`, with h.rig on disk
// (`on_disk`) or not.
static void check_another_spelling(Arena *a, String dir, bool on_disk) {
    // sub is there in both: on Linux the system resolves sub/.. through sub,
    // so without it sub/../h.rig has no id while the #load's h.rig, on disk,
    // has one, and they'd be two files.
    CHECK(os_make_directory(str(in_directory(a, dir, "sub"))));
    write_source(a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
    if (on_disk) write_source(a, dir, "h.rig", DISK_H);
    CHECK(os_file_exists(str(in_directory(a, dir, "h.rig"))) == on_disk);
    const char *spellings[] = {"./h.rig", "sub/../h.rig"};
    for (s64 i = 0; i < (s64)(sizeof spellings / sizeof spellings[0]); i++) {
        Diagnostics d = {};
        bool reached = false;
        String file = str(in_directory(a, dir, spellings[i]));
        Ast_File *tree = load_main_with_stdin_for(a, &d, dir, file, STDIN_H, &reached);
        check_h_from_stdin(a, &d, dir, tree, reached);
        diag_free(&d);
    }
    Diagnostics d = {};
    bool reached = false;
#ifdef _WIN32
    // '\' separates, and a name's case doesn't matter.
    String upper = string_printf(a, STR_FMT "\\H.RIG", STR_ARG(dir));
    Ast_File *tree = load_main_with_stdin_for(a, &d, dir, upper, STDIN_H, &reached);
    check_h_from_stdin(a, &d, dir, tree, reached);
#else
    if (os_folds_case(dir)) {
        // On a volume that ignores case, macOS's by default, H.RIG is h.rig.
        Ast_File *tree = load_main_with_stdin_for(a, &d, dir, str(in_directory(a, dir, "H.RIG")), STDIN_H, &reached);
        check_h_from_stdin(a, &d, dir, tree, reached);
        diag_free(&d);
        return;
    }
    // A name's case matters: H.RIG isn't h.rig, which is read from the disk,
    // or isn't there to be read.
    load_main_with_stdin_for(a, &d, dir, str(in_directory(a, dir, "H.RIG")), STDIN_H, &reached);
    CHECK(!reached);
    if (on_disk) {
        CHECK_STR(messages(a, &d), "");
        CHECK_EQ(d.files.count, 2);
        if (d.files.count == 2) CHECK_STR(d.files[1].text, DISK_H);
    } else {
        CHECK_EQ(d.files.count, 1);
        CHECK_EQ(d.messages.count, 1);
        if (d.messages.count == 1) check_cannot_read(a, &d.messages[0], 0, 1, 7, str(in_directory(a, dir, "h.rig")));
    }
#endif
    diag_free(&d);
}

TEST(load_stdin_for_another_spelling) {
    // The file given is the #load's file however it's named, there or not,
    // and it keeps the name its #load gives it. Two directories, one with
    // h.rig and one without, as a directory stays from one run to the next.
    Arena a = arena_make();
    check_another_spelling(&a, load_test_directory(&a, "load_stdin_for_another_spelling"), true);
    check_another_spelling(&a, load_test_directory(&a, "load_stdin_for_another_spelling_missing"), false);
    arena_free(&a);
}

TEST(load_stdin_for_a_link) {
    // The file given is the #load's file by its id, not by its path: named
    // through a link to it, a hard link on Windows and a symbolic one on
    // Linux, a name only the id can know it by, it's the file the #load
    // names all the same. Both ways round: given as link.rig with the #load
    // naming h.rig, and as h.rig with the #load naming link.rig. Either way
    // it keeps the name its #load gives it.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_stdin_for_a_link");
    write_source(&a, dir, "h.rig", DISK_H);
    String h = str(in_directory(&a, dir, "h.rig"));
    String link = str(in_directory(&a, dir, "link.rig"));
#ifdef _WIN32
    DeleteFileA(string_cstr(&a, link));
    CHECK(CreateHardLinkA(string_cstr(&a, link), string_cstr(&a, h), nullptr));
#else
    unlink(string_cstr(&a, link));
    CHECK(symlink("h.rig", string_cstr(&a, link)) == 0);
#endif
    CHECK(load_same_file(link, h));
    {
        write_source(&a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
        Diagnostics d = {};
        bool reached = false;
        Ast_File *tree = load_main_with_stdin_for(&a, &d, dir, link, STDIN_H, &reached);
        check_h_from_stdin(&a, &d, dir, tree, reached);
        diag_free(&d);
    }
    {
        write_source(&a, dir, "main.rig", "#load \"link.rig\";\nmain :: () { greet(); }\n");
        Diagnostics d = {};
        bool reached = false;
        load_main_with_stdin_for(&a, &d, dir, h, STDIN_H, &reached);
        CHECK(reached);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, 2);
        if (d.files.count == 2) {
            CHECK_STR(d.files[1].path, in_directory(&a, dir, "link.rig"));
            CHECK_STR(d.files[1].text, STDIN_H);
        }
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(load_stdin_for_loads_from_its_directory) {
    // sub/h.rig, not on disk, is loaded by main.rig and by b.rig, and its
    // text is taken once, at its first #load. Its own #loads are found from
    // sub, where it is: c.rig is sub/c.rig, ../main.rig the main file and
    // h.rig itself, which load nothing more.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_stdin_for_loads_from_its_directory");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "main.rig", "#load \"sub/h.rig\";\n#load \"b.rig\";\nmain :: () { helper(); }\n");
    write_source(&a, dir, "b.rig", "#load \"sub/h.rig\";\nb :: () {}\n");
    write_source(&a, dir, "sub/c.rig", "c :: () {}\n");
    CHECK(!os_file_exists(str(in_directory(&a, dir, "sub/h.rig"))));
    bool reached = false;
    load_main_with_stdin_for(&a, &d, dir, str(in_directory(&a, dir, "sub/h.rig")),
                             "#load \"c.rig\";\n#load \"../main.rig\";\n#load \"h.rig\";\nhelper :: () { c(); }\n",
                             &reached);
    CHECK(reached);
    CHECK_STR(messages(&a, &d), "");
    const char *names[] = {"main.rig", "sub/h.rig", "b.rig", "sub/c.rig"};
    String expected = string_printf(&a, "");
    for (s64 i = 0; i < 4; i++) {
        expected = string_printf(&a, STR_FMT STR_FMT "/%s\n", STR_ARG(expected), STR_ARG(dir), names[i]);
    }
    CHECK_STR(file_paths(&a, &d), string_cstr(&a, expected));
    diag_free(&d);
    arena_free(&a);
}

// load_stdin_for_never_reached's case, in `dir`, with h.rig on disk
// (`on_disk`) or not.
static void check_never_reached(Arena *a, String dir, bool on_disk) {
    Diagnostics d = {};
    write_source(a, dir, "main.rig", "#load \"b.rig\";\nmain :: () {}\n");
    write_source(a, dir, "b.rig", "b :: () {}\n");
    if (on_disk) write_source(a, dir, "h.rig", DISK_H);
    CHECK(os_file_exists(str(in_directory(a, dir, "h.rig"))) == on_disk);
    bool reached = true;
    load_main_with_stdin_for(a, &d, dir, str(in_directory(a, dir, "h.rig")), STDIN_H, &reached);
    CHECK(!reached);
    CHECK_STR(messages(a, &d), "");
    String expected = string_printf(a, STR_FMT "/main.rig\n" STR_FMT "/b.rig\n", STR_ARG(dir), STR_ARG(dir));
    CHECK_STR(file_paths(a, &d), string_cstr(a, expected));
    if (d.files.count == 2) {
        CHECK_STR(d.files[0].text, "#load \"b.rig\";\nmain :: () {}\n");
        CHECK_STR(d.files[1].text, "b :: () {}\n");
    }
    diag_free(&d);
}

TEST(load_stdin_for_never_reached) {
    // main.rig loads b.rig alone, so h.rig is never reached: it says so,
    // and the program is as it would be without it. Two directories, one
    // without h.rig and one with it, where h.rig, main.rig and b.rig are
    // all known by their ids, and main.rig and b.rig keep their own texts.
    Arena a = arena_make();
    check_never_reached(&a, load_test_directory(&a, "load_stdin_for_never_reached"), false);
    check_never_reached(&a, load_test_directory(&a, "load_stdin_for_never_reached_on_disk"), true);
    arena_free(&a);
}

TEST(load_stdin_for_the_main_file) {
    // The file given can be the main file, however it's named: its text is
    // the one given, its #loads followed, and it keeps the path given for
    // the main file.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_stdin_for_the_main_file");
    write_source(&a, dir, "main.rig", "main :: () {}\n");
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
    const char *typed = "#load \"b.rig\";\nmain :: () { helper(); }\n";
    bool reached = false;
    load_main_with_stdin_for(&a, &d, dir, str(in_directory(&a, dir, "./main.rig")), typed, &reached);
    CHECK(reached);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK_STR(d.files[0].path, in_directory(&a, dir, "main.rig"));
        CHECK_STR(d.files[0].text, typed);
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "b.rig"));
        // b.rig, known by its id as main.rig is, keeps its own text.
        CHECK_STR(d.files[1].text, "helper :: () {}\n");
    }
    diag_free(&d);
    arena_free(&a);
}

// load_program on dir/main.rig, read from the file, with `options` (Preload
// left out unless they say otherwise) and the texts of `count` files in
// place of what's on disk (Load_Options.overlay_paths, rig lsp-check):
// texts[i] is dir/names[i]'s.
static Ast_File *load_main_with_overlays(Arena *a, Diagnostics *d, String dir, const char *const *names,
                                         const char *const *texts, s64 count,
                                         Load_Options options = no_preload_options()) {
    String path = str(in_directory(a, dir, "main.rig"));
    String main_text = {};
    CHECK(os_read_file(a, path, &main_text));
    for (s64 i = 0; i < count; i++) {
        array_add(&options.overlay_paths, str(in_directory(a, dir, names[i])));
        array_add(&options.overlay_texts, str(texts[i]));
    }
    Ast_File *tree = load_program(a, d, path, main_text, &options);
    array_free(&options.overlay_paths);
    array_free(&options.overlay_texts);
    return tree;
}

TEST(load_overlay_two_files) {
    // An editor's two unsaved files: h.rig, whose text on disk is another,
    // and g.rig, which isn't on disk yet. Both texts are the ones given,
    // with no "cannot read", no file lost, and each file named by its #load.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_two_files");
    write_source(&a, dir, "main.rig", "#load \"h.rig\";\n#load \"g.rig\";\nmain :: () { greet(); wave(); }\n");
    write_source(&a, dir, "h.rig", DISK_H);
    CHECK(!os_file_exists(str(in_directory(&a, dir, "g.rig"))));
    const char *names[] = {"h.rig", "g.rig"};
    const char *texts[] = {STDIN_H, "wave :: () {}\n"};
    Ast_File *tree = load_main_with_overlays(&a, &d, dir, names, texts, 2);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "h.rig"));
        CHECK_STR(d.files[1].text, STDIN_H);
        CHECK_STR(d.files[2].path, in_directory(&a, dir, "g.rig"));
        CHECK_STR(d.files[2].text, "wave :: () {}\n");
    }
    CHECK(!tree->lost_a_file);
    CHECK_EQ(tree->procs.count, 3);
    if (tree->procs.count == 3) {
        CHECK_STR(tree->procs[0]->name, "main");
        CHECK_STR(tree->procs[1]->name, "greet");
        CHECK_STR(tree->procs[2]->name, "wave");
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_overlay_unreached_is_ignored) {
    // An editor gives every file it has open, other programs' too: one the
    // program never reaches is read nowhere, and nothing says so.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_unreached_is_ignored");
    write_source(&a, dir, "main.rig", "main :: () {}\n");
    const char *names[] = {"other.rig"};
    const char *texts[] = {"#load \"nope.rig\";\nother :: () {}\n"};
    Ast_File *tree = load_main_with_overlays(&a, &d, dir, names, texts, 1);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(tree->procs.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_overlay_another_spelling) {
    // The file given is the #load's file however it's named, there or not,
    // and it keeps the name its #load gives it, as the --stdin-for file
    // does (load_stdin_for_another_spelling). sub is there in both
    // directories, as check_another_spelling says why.
    Arena a = arena_make();
    const char *dirs[] = {"load_overlay_another_spelling", "load_overlay_another_spelling_missing"};
    for (s64 i = 0; i < 2; i++) {
        bool on_disk = i == 0;
        String dir = load_test_directory(&a, dirs[i]);
        CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
        write_source(&a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
        if (on_disk) write_source(&a, dir, "h.rig", DISK_H);
        CHECK(os_file_exists(str(in_directory(&a, dir, "h.rig"))) == on_disk);
        Diagnostics d = {};
        const char *names[] = {"sub/../h.rig"};
        const char *texts[] = {STDIN_H};
        Ast_File *tree = load_main_with_overlays(&a, &d, dir, names, texts, 1);
        check_h_from_stdin(&a, &d, dir, tree, true);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(load_overlay_with_stdin_for) {
    // --stdin-for's file and the files given beside it, each with its own
    // text, and the --stdin-for file reached. Given both ways, h.rig has
    // --stdin-for's text, which comes first.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_with_stdin_for");
    write_source(&a, dir, "main.rig", "#load \"h.rig\";\n#load \"g.rig\";\nmain :: () { greet(); wave(); }\n");
    write_source(&a, dir, "h.rig", DISK_H);
    write_source(&a, dir, "g.rig", "still :: () {}\n");
    bool reached = false;
    Load_Options options = no_preload_options();
    options.stdin_for = str(in_directory(&a, dir, "h.rig"));
    options.stdin_text = str(STDIN_H);
    options.stdin_for_reached = &reached;
    const char *names[] = {"h.rig", "g.rig"};
    const char *texts[] = {"overlaid :: () {}\n", "wave :: () {}\n"};
    load_main_with_overlays(&a, &d, dir, names, texts, 2, options);
    CHECK(reached);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        CHECK_STR(d.files[1].text, STDIN_H);
        CHECK_STR(d.files[2].text, "wave :: () {}\n");
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_overlay_of_the_main_file) {
    // The main file can be given too, however it's named: its text is the
    // one given, in place of the text the caller read, and its #loads are
    // followed, as for --stdin-for (load_stdin_for_the_main_file).
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_of_the_main_file");
    write_source(&a, dir, "main.rig", "main :: () {}\n");
    write_source(&a, dir, "b.rig", "helper :: () {}\n");
    const char *names[] = {"./main.rig"};
    const char *texts[] = {"#load \"b.rig\";\nmain :: () { helper(); }\n"};
    load_main_with_overlays(&a, &d, dir, names, texts, 1);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK_STR(d.files[0].path, in_directory(&a, dir, "main.rig"));
        CHECK_STR(d.files[0].text, texts[0]);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(load_overlay_given_twice) {
    // An editor with two spellings of one file open gives it twice: the
    // first text is the file's, the second ignored.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_given_twice");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
    write_source(&a, dir, "h.rig", DISK_H);
    const char *names[] = {"sub/../h.rig", "h.rig"};
    const char *texts[] = {STDIN_H, "overlaid :: () {}\n"};
    Ast_File *tree = load_main_with_overlays(&a, &d, dir, names, texts, 2);
    check_h_from_stdin(&a, &d, dir, tree, true);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_overlay_leaves_stdin_for_unreached) {
    // A file given beside --stdin-for's, reached, says nothing of whether
    // the program reached the --stdin-for file: it didn't, and rig check
    // says so (stdin_for_reached).
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_leaves_stdin_for_unreached");
    write_source(&a, dir, "main.rig", "#load \"h.rig\";\nmain :: () { greet(); }\n");
    write_source(&a, dir, "h.rig", DISK_H);
    bool reached = true;
    Load_Options options = no_preload_options();
    options.stdin_for = str(in_directory(&a, dir, "x.rig"));
    options.stdin_text = str("X :: 1;\n");
    options.stdin_for_reached = &reached;
    const char *names[] = {"h.rig"};
    const char *texts[] = {STDIN_H};
    load_main_with_overlays(&a, &d, dir, names, texts, 1, options);
    CHECK(!reached);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].text, STDIN_H);
    diag_free(&d);
    arena_free(&a);
}

// load_program on dir/main.rig, read from the file, in editor mode as rig
// lsp-check loads, with `options`: the files it gives not_taken_loads, one
// to a line.
static String not_taken_loads_of(Arena *a, Diagnostics *d, String dir, Load_Options options) {
    Array<String> not_taken = {};
    options.editor = true;
    options.not_taken_loads = &not_taken;
    String path = str(in_directory(a, dir, "main.rig"));
    String text = {};
    CHECK(os_read_file(a, path, &text));
    load_program(a, d, path, text, &options);
    String got = string_printf(a, "");
    for (s64 k = 0; k < not_taken.count; k++) {
        got = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(got), STR_ARG(not_taken[k]));
    }
    array_free(&not_taken);
    return got;
}

// The absolute paths of dir's `count` files `names`, one to a line, as
// not_taken_loads_of gives them.
static const char *absolute_lines(Arena *a, String dir, const char *const *names, s64 count) {
    String lines = string_printf(a, "");
    for (s64 k = 0; k < count; k++) {
        lines = string_printf(a, STR_FMT "%s\n", STR_ARG(lines),
                              in_current_directory(a, str(in_directory(a, dir, names[k]))));
    }
    return string_cstr(a, lines);
}

TEST(load_not_taken_loads_recorded) {
    // In editor mode, as rig lsp-check loads, the files the #loads of the
    // branches not taken name, in the order the walk meets them, at any
    // depth, resolved as the loader would follow them and made absolute,
    // for either system: never read (nope.rig isn't there, and only the
    // taken branches' files are), never said, an #import's module not
    // among them, though Basic is found in rig's own places.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_not_taken_loads_recorded");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "w.rig", "W :: 1;\n");
    write_source(&a, dir, "l.rig", "L :: 1;\n");
    write_source(&a, dir, "n.rig", "N :: 1;\n");
    write_source(&a, dir, "main.rig",
                 "#if OS == .WINDOWS { #load \"w.rig\"; } else { #load \"l.rig\"; "
                 "#if true { #load \"sub/../n.rig\"; } }\n"
                 "#if false { #import \"Basic\"; #load \"nope.rig\"; }\nmain :: () {}\n");
    CHECK(!os_file_exists(str(in_directory(&a, dir, "nope.rig"))));
    System systems[] = {SYSTEM_WINDOWS, SYSTEM_LINUX};
    for (s64 i = 0; i < 2; i++) {
        Diagnostics d = {};
        Load_Options options = no_preload_options();
        options.system = systems[i];
        String got = not_taken_loads_of(&a, &d, dir, options);
        bool windows = systems[i] == SYSTEM_WINDOWS;
        const char *on_windows[] = {"l.rig", "n.rig", "nope.rig"};
        const char *on_linux[] = {"w.rig", "nope.rig"};
        CHECK_STR(got, windows ? absolute_lines(&a, dir, on_windows, 3) : absolute_lines(&a, dir, on_linux, 2));
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, windows ? 2 : 3);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(load_not_taken_loads_of_a_failed_chain) {
    // A chain whose condition has an error takes no branch: the files the
    // #loads of every one of its branches name are recorded, none read, and
    // the condition's error is the only thing said.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_not_taken_loads_of_a_failed_chain");
    write_source(&a, dir, "main.rig",
                 "#if nosuch { #load \"u.rig\"; } else { #load \"v.rig\"; }\nmain :: () {}\n");
    Diagnostics d = {};
    String got = not_taken_loads_of(&a, &d, dir, no_preload_options());
    const char *names[] = {"u.rig", "v.rig"};
    CHECK_STR(got, absolute_lines(&a, dir, names, 2));
    CHECK_STR(messages(&a, &d), "1:5: unknown identifier 'nosuch'\n");
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(load_not_taken_loads_with_stdin_for) {
    // With --stdin-for too, an #import in a branch not taken is resolved,
    // to compare its module.rig with the --stdin-for file, but a module is
    // still no file of the program's own: only x.rig is recorded.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_not_taken_loads_with_stdin_for");
    write_source(&a, dir, "main.rig", "#if false { #import \"Basic\"; #load \"x.rig\"; }\nmain :: () {}\n");
    Diagnostics d = {};
    bool not_taken = false;
    Load_Options options = no_preload_options();
    options.stdin_for = str(in_directory(&a, dir, "x.rig"));
    options.stdin_text = str("X :: 1;\n");
    options.stdin_for_not_taken = &not_taken;
    String got = not_taken_loads_of(&a, &d, dir, options);
    const char *names[] = {"x.rig"};
    CHECK_STR(got, absolute_lines(&a, dir, names, 1));
    CHECK(not_taken);
    CHECK_STR(messages(&a, &d), "");
    diag_free(&d);
    arena_free(&a);
}

// What load_on_small_stack loads, and what it finds.
struct Small_Stack_Load {
    Arena *a;
    Diagnostics *d;
    String dir;
    Ast_File *tree;
    u64 stack_size;  // the stack it ran on, as the system reports it
};

static void load_on_small_stack(void *data) {
    Small_Stack_Load *load = (Small_Stack_Load *)data;
    load->stack_size = os_stack_size();
    load->tree = load_main(load->a, load->d, load->dir);
}

TEST(load_long_chain) {
    // 5000 files, each loading the next, loaded on a 64 KB stack. One
    // file's lexing and parsing fit in it, but 5000 nested calls don't, as
    // a loader that called itself for each file loaded would make: each
    // call's frame holds at least its return address, the registers it
    // saves and its locals, 64 bytes and more, so 5000 of them take more
    // than 312 KB, and the stack would overflow. glibc can hand a new thread
    // a stack an ended one left, but only one at most four times the size
    // asked for, 256 KB, so whatever the stack is, it's checked to be too
    // small for them. The files are a queue, walked in a loop, so a chain
    // of any length takes no more stack than one file. (The queue's order
    // is load_order_is_breadth_first's.) Their text never changes, so a file
    // an earlier run left is kept: writing 5000 files takes seconds on
    // Windows, reading them back far less.
    const int COUNT = 5000;
    const u64 SMALL_STACK = 64 * 1024;
    const u64 SMALLEST_FRAME = 64;
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_long_chain");
    for (int i = 0; i < COUNT; i++) {
        const char *name = i == 0 ? "main.rig" : string_cstr(&a, string_printf(&a, "f%d.rig", i));
        String text = i == 0          ? str("#load \"f1.rig\";\nmain :: () {}\n")
                      : i + 1 < COUNT ? string_printf(&a, "#load \"f%d.rig\";\nf%d :: () {}\n", i + 1, i)
                                      : string_printf(&a, "f%d :: () {}\n", i);
        String there = {};
        if (os_read_file(&a, str(in_directory(&a, dir, name)), &there) && string_eq(there, text)) continue;
        write_source(&a, dir, name, string_cstr(&a, text));
    }
    Small_Stack_Load load = {&a, &d, dir, nullptr, 0};
    CHECK(os_run_on_stack(SMALL_STACK, load_on_small_stack, &load));
    CHECK(load.stack_size > 0 && load.stack_size < (u64)COUNT * SMALLEST_FRAME);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, COUNT);
    CHECK(load.tree != nullptr);
    if (load.tree) CHECK_EQ(load.tree->procs.count, COUNT);
    diag_free(&d);
    arena_free(&a);
}

// Issue #116: #import (spec 2.14). #import "NAME" loads the module NAME's
// module.rig from the first of two places that has it (load.h). Each test
// makes its own two places, first/ and second/ under its directory, and
// passes them to the loader in place of rig's own (Load_Options.modules).

// Makes dir/first and dir/second, and returns them as the places #import
// looks in, in that order, each absolute, as module_places makes rig's.
static Module_Places test_places(Arena *a, String dir) {
    String directory = os_current_directory(a);
    Module_Places places = {};
    const char *names[2] = {"first", "second"};
    for (s64 i = 0; i < 2; i++) {
        String place = str(in_directory(a, dir, names[i]));
        CHECK(os_make_directory(place));
        places.places[i] = path_absolute(a, directory, place, HOST_IS_WINDOWS);
    }
    return places;
}

// Writes `text` into the module NAME's module.rig in `place`, making the
// module's directory.
static void write_module(Arena *a, String place, const char *name, const char *text) {
    String module = string_printf(a, STR_FMT "%c%s", STR_ARG(place), SEPARATOR, name);
    CHECK(os_make_directory(module));
    CHECK(os_write_file(string_printf(a, STR_FMT "%cmodule.rig", STR_ARG(module), SEPARATOR), str(text)));
}

// The path of the file NAME of the module MODULE in `place`, as the loader
// names it: the place, then each name after the host's separator.
static const char *module_file(Arena *a, String place, const char *module, const char *name) {
    return string_cstr(a, string_printf(a, STR_FMT "%c%s%c%s", STR_ARG(place), SEPARATOR, module, SEPARATOR, name));
}

// load_program on dir/main.rig, holding `text`, with `places` as the
// places #import looks in. Preload is left out, unless `preload`: then
// it's imported as rig imports it, from those places.
static Ast_File *load_main_importing(Arena *a, Diagnostics *d, String dir, const char *text,
                                     const Module_Places *places, bool preload = false) {
    write_source(a, dir, "main.rig", text);
    Load_Options options = preload ? Load_Options{} : no_preload_options();
    options.modules = places;
    return load_program(a, d, str(in_directory(a, dir, "main.rig")), str(text), &options);
}

TEST(load_failure_loses_a_scopes_file) {
    // The scope that lacks declarations of its own says so too
    // (Ast_Scope.lost_a_file): the program's, or a module's, whose #load
    // failed, or was no #load the loader could follow, or was skipped with a
    // broken statement, header or declaration, or stray tokens, or whose
    // #if's condition failed, was given up or has a branch never closed, or
    // whose block comment is never closed; each of two that name one
    // unreadable file, but only the later of two that load one file. A
    // failed #import, or one the parser lost, leaves its scope whole, the
    // module's names being its own.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_failure_loses_a_scopes_file");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Whole", "whole :: () {}\n");
    write_module(&a, places.places[0], "Lacks", "#load \"gone.rig\";\n");
    write_module(&a, places.places[0], "Undecided", "#if nope { x :: 1; }\n");
    write_module(&a, places.places[0], "Comment", "x :: 1;\n/* y :: 1;\n");
    write_module(&a, places.places[0], "Shares", "#load \"shared.rig\";\n");
    write_source(&a, dir, "first/Shares/shared.rig", "shared :: 1;\n");
    struct Case {
        const char *text;
        bool lost;     // the program's scope
        bool module;   // its first module's
    };
    Case cases[] = {
        {"#import \"Whole\";\n", false, false},
        {"#import \"Whole\";\n#import;\n", false, false},
        {"#import \"Whole\";\nJ :: #import;\n", false, false},
        {"#import \"Whole\";\nf :: () { #import \"Nope\"; }\n", false, false},
        {"#import \"Whole\";\n#load;\n", true, false},
        {"#import \"Whole\";\nf :: () { #load \"gone.rig\"; }\n", true, false},
        {"#import \"Whole\";\n#if x :: 1 { y :: 2; }\n", true, false},
        {"#import \"Whole\";\n#if true {\n    A :: 1;\nelse {\n    B :: 2;\n}\n", true, false},
        {"#import \"Whole\";\nf :: () { if x y #load \"a.rig\"; { } }\n", true, false},
        {"#import \"Whole\";\nf :: () { x = = #load \"a.rig\"; }\n", true, false},
        {"#import \"Whole\";\nx y #load \"gone.rig\";\n", true, false},
        {"#import \"Whole\";\nf :: () { }\n} ) #load \"gone.rig\"; x :: 1;\n", true, false},
        {"#import \"Whole\";\n#load;\nf :: () {\nA :: 5;\nB :: 6;\ng :: () { }\n", true, false},
        {"#import \"Whole\";\nf :: () { x = = #import \"Nope\"; }\n", false, false},
        {"#import \"Whole\";\n#import \"Nope\";\n", false, false},
        {"#import \"Whole\";\n#load \"gone.rig\";\n", true, false},
        {"#import \"Whole\";\n#if nope { x :: 1; }\n", true, false},
        {"#import \"Whole\";\n/* x\n", true, false},
        {"#import \"Lacks\";\n", false, true},
        {"#import \"Undecided\";\n", false, true},
        {"#import \"Comment\";\n", false, true},
        {"#import \"Lacks\";\n#load \"first/Lacks/gone.rig\";\n", true, true},
        {"#import \"Shares\";\n#load \"first/Shares/shared.rig\";\n", false, true},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Diagnostics d = {};
        Ast_File *tree = load_main_importing(&a, &d, dir, cases[i].text, &places);
        bool lost = tree->scopes[0].lost_a_file, module = tree->scopes[1].lost_a_file;
        if (lost != cases[i].lost || module != cases[i].module) {
            fprintf(stderr, "  case %lld: %s", (long long)i, cases[i].text);
        }
        CHECK_EQ(lost, cases[i].lost);
        CHECK_EQ(module, cases[i].module);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(import_finds_a_module_in_the_first_place_that_has_it) {
    // Alpha is in both places, and the first one's is read; Beta only in
    // the second. Each is named by its absolute path.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "import_finds_a_module_in_the_first_place_that_has_it");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Alpha", "alpha :: () {}\n");
    write_module(&a, places.places[1], "Alpha", "not_this_alpha :: () {}\n");
    write_module(&a, places.places[1], "Beta", "beta :: () {}\n");
    Ast_File *tree =
        load_main_importing(&a, &d, dir, "#import \"Alpha\";\n#import \"Beta\";\nmain :: () {}\n", &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        CHECK_STR(d.files[1].path, module_file(&a, places.places[0], "Alpha", "module.rig"));
        CHECK_STR(d.files[2].path, module_file(&a, places.places[1], "Beta", "module.rig"));
    }
    CHECK_EQ(tree->procs.count, 3);
    if (tree->procs.count == 3) {
        CHECK_STR(tree->procs[1]->name, "alpha");
        CHECK_STR(tree->procs[2]->name, "beta");
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(import_skips_a_place_whose_module_has_no_module_rig) {
    // A place's entry named NAME is the module only if its module.rig is
    // there: first/Gamma, empty, is passed over for second/Gamma's; and
    // first/Delta, which holds another file, is no module, so with no Delta
    // in second/ there's none.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "import_skips_a_place_whose_module_has_no_module_rig");
    Module_Places places = test_places(&a, dir);
    CHECK(os_make_directory(string_printf(&a, STR_FMT "%cGamma", STR_ARG(places.places[0]), SEPARATOR)));
    write_module(&a, places.places[1], "Gamma", "gamma :: () {}\n");
    load_main_importing(&a, &d, dir, "#import \"Gamma\";\nmain :: () { gamma(); }\n", &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, module_file(&a, places.places[1], "Gamma", "module.rig"));
    diag_free(&d);

    d = {};
    CHECK(os_make_directory(string_printf(&a, STR_FMT "%cDelta", STR_ARG(places.places[0]), SEPARATOR)));
    CHECK(os_write_file(str(module_file(&a, places.places[0], "Delta", "notes.txt")), str("not a module\n")));
    load_main_importing(&a, &d, dir, "#import \"Delta\";\nmain :: () {}\n", &places);
    String expected = string_printf(&a, "1:9: there's no module 'Delta' (looked in %s, " STR_FMT " and " STR_FMT ")\n",
                                    in_current_directory(&a, str(in_directory(&a, dir, "modules"))),
                                    STR_ARG(places.places[0]), STR_ARG(places.places[1]));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(import_takes_letters_digits_and_underscores) {
    // After its first letter, a module's name may have digits and '_'.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "import_takes_letters_digits_and_underscores");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "My_Mod2", "my_mod :: () {}\n");
    load_main_importing(&a, &d, dir, "#import \"My_Mod2\";\nmain :: () { my_mod(); }\n", &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, module_file(&a, places.places[0], "My_Mod2", "module.rig"));
    diag_free(&d);
    arena_free(&a);
}

TEST(import_loads_a_module_once) {
    // A module imported twice, and loaded by its path too, is one file,
    // read once, named as whichever reached it first named it: by its
    // absolute path when the #import came first, by the #load's path when
    // the #load did.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "import_loads_a_module_once");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Alpha", "alpha :: () {}\n");

    Diagnostics d = {};
    load_main_importing(&a, &d, dir, "#import \"Alpha\";\n#import \"Alpha\";\n#load \"first/Alpha/module.rig\";\n",
                        &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, module_file(&a, places.places[0], "Alpha", "module.rig"));
    diag_free(&d);

    d = {};
    load_main_importing(&a, &d, dir, "#load \"first/Alpha/module.rig\";\n#import \"Alpha\";\n", &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, in_directory(&a, dir, "first/Alpha/module.rig"));
    diag_free(&d);
    arena_free(&a);
}

TEST(import_module_loads_relative_to_itself) {
    // A module's own #loads are relative to its module.rig, as any file's
    // are, so its parts are named by absolute paths too.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "import_module_loads_relative_to_itself");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Alpha", "#load \"part.rig\";\nalpha :: () {}\n");
    CHECK(os_write_file(str(module_file(&a, places.places[0], "Alpha", "part.rig")), str("part :: () {}\n")));
    load_main_importing(&a, &d, dir, "#import \"Alpha\";\nmain :: () { alpha(); part(); }\n", &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) CHECK_STR(d.files[2].path, module_file(&a, places.places[0], "Alpha", "part.rig"));
    diag_free(&d);
    arena_free(&a);
}

// The messages for dir/main.rig holding `text`, loaded with `places` and
// then checked, as rig build checks it; and whether the tree records that
// the program lacks a file.
static String import_messages(Arena *a, String dir, const char *text, const Module_Places *places, bool *lost) {
    Diagnostics d = {};
    Ast_File *tree = load_main_importing(a, &d, dir, text, places);
    *lost = tree->lost_a_file;
    Compile_Time *world = compile_time_new(&d);
    check(tree, a, &d, world);
    compile_time_free(world);
    diag_sort(&d);
    String result = messages(a, &d);
    diag_free(&d);
    return result;
}

TEST(import_reports_names_and_missing_modules) {
    // A module that's in neither place, nor in the project's modules/ (the
    // main file's directory's, as it has no rig.lock), names all three; a
    // name that isn't a module's (letters, digits and '_', a letter first)
    // is looked for nowhere. Either way the program lacks a file, so the
    // checker says nothing of main, which the module may have declared.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "import_reports_names_and_missing_modules");
    Module_Places places = test_places(&a, dir);
    bool lost = false;
    String expected = string_printf(&a, "1:9: there's no module 'Nope' (looked in %s, " STR_FMT " and " STR_FMT ")\n",
                                    in_current_directory(&a, str(in_directory(&a, dir, "modules"))),
                                    STR_ARG(places.places[0]), STR_ARG(places.places[1]));
    CHECK_STR(import_messages(&a, dir, "#import \"Nope\";\n", &places, &lost), string_cstr(&a, expected));
    CHECK(lost);
    // A name starting with '_' isn't one, nor one with a letter that isn't
    // ASCII (here Ä, in UTF-8).
    const char *names[] = {"../x", "", "a/b", "9lives", "_x", "\xC3\x84"};
    for (const char *name : names) {
        String text = string_printf(&a, "#import \"%s\";\n", name);
        expected = string_printf(&a, "1:9: '%s' isn't a module's name\n", name);
        lost = false;
        CHECK_STR(import_messages(&a, dir, string_cstr(&a, text), &places, &lost), string_cstr(&a, expected));
        CHECK(lost);
    }
    // A zero byte is no letter, digit or '_' either. The message shows it
    // as the string wrote it, since the message would end at the byte.
    lost = false;
    CHECK_STR(import_messages(&a, dir, "#import \"Alpha\\0\";\n", &places, &lost),
              "1:9: 'Alpha\\0' isn't a module's name\n");
    CHECK(lost);
    // Nor is program, what messages call the program's own scope: a
    // module of that name would write its types as the program's.
    lost = false;
    CHECK_STR(import_messages(&a, dir, "#import \"program\";\n", &places, &lost),
              "1:9: 'program' isn't a module's name: it names the program's own scope\n");
    CHECK(lost);
    arena_free(&a);
}

TEST(import_is_case_sensitive) {
    // The name is compared with the place's entries as they're written, so
    // alpha doesn't find Alpha, on Windows too, where the file system
    // would open it.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "import_is_case_sensitive");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Alpha", "alpha :: () {}\n");
    load_main_importing(&a, &d, dir, "#import \"alpha\";\nmain :: () {}\n", &places);
    String expected = string_printf(&a, "1:9: there's no module 'alpha' (looked in %s, " STR_FMT " and " STR_FMT ")\n",
                                    in_current_directory(&a, str(in_directory(&a, dir, "modules"))),
                                    STR_ARG(places.places[0]), STR_ARG(places.places[1]));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(module_places_are_beside_rig_and_above_it) {
    // modules beside the executable, a release archive's, then modules in
    // the directory above it, the repository's: bin/unit-tests is in bin/,
    // beside the repository's modules/, which holds Basic.
    Arena a = arena_make();
    Module_Places places = module_places(&a);
    String exe_dir = os_executable_directory(&a);
    CHECK_STR(places.places[0], string_cstr(&a, path_absolute(&a, exe_dir, str("modules"), HOST_IS_WINDOWS)));
    CHECK_STR(places.places[1], string_cstr(&a, path_absolute(&a, exe_dir, str("../modules"), HOST_IS_WINDOWS)));
    String second = places.places[1];
    CHECK(second.count > 7 && string_eq(string_slice(second, second.count - 7, 7), str("modules")));
    CHECK(os_file_exists(str(module_file(&a, second, "Basic", "module.rig"))));
    arena_free(&a);
}

TEST(files_inside_the_places_are_modules) {
    // A file inside either place is a module's (Source_File.in_module),
    // which may declare #compiler procedures (spec 7.9), whether an #import
    // reached it or a #load by a relative path; the main file, outside
    // them, isn't, nor is a file in firstly/, beside first/, whose path
    // starts with the place's text but isn't inside it.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "files_inside_the_places_are_modules");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Alpha", "alpha :: () {}\n");
    write_module(&a, places.places[1], "Beta", "beta :: () {}\n");
    CHECK(os_write_file(str(module_file(&a, places.places[0], "Alpha", "other.rig")), str("other :: () {}\n")));
    CHECK(os_make_directory(str(in_directory(&a, dir, "firstly"))));
    write_source(&a, dir, "firstly/x.rig", "x :: () {}\n");
    load_main_importing(&a, &d, dir,
                        "#import \"Alpha\";\n#import \"Beta\";\n#load \"first/Alpha/other.rig\";\n"
                        "#load \"firstly/x.rig\";\nmain :: () {}\n",
                        &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 5);
    if (d.files.count == 5) {
        CHECK(!d.files[0].in_module);
        CHECK(d.files[1].in_module);
        CHECK_STR(d.files[2].path, module_file(&a, places.places[1], "Beta", "module.rig"));
        CHECK(d.files[2].in_module);
        CHECK_STR(d.files[3].path, in_directory(&a, dir, "first/Alpha/other.rig"));
        CHECK(d.files[3].in_module);
        CHECK_STR(d.files[4].path, in_directory(&a, dir, "firstly/x.rig"));
        CHECK(!d.files[4].in_module);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(a_main_file_inside_a_place_is_a_modules) {
    // The main file is a module's when it's inside a place, as rig check
    // modules/Compiler/module.rig checks the module's own file.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "a_main_file_inside_a_place_is_a_modules");
    Module_Places places = test_places(&a, dir);
    const char *text = "alpha :: () {}\n";
    write_module(&a, places.places[0], "Alpha", text);
    Load_Options options = no_preload_options();
    options.modules = &places;
    load_program(&a, &d, str(in_directory(&a, dir, "first/Alpha/module.rig")), str(text), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 1);
    if (d.files.count == 1) CHECK(d.files[0].in_module);
    diag_free(&d);
    arena_free(&a);
}

#ifdef _WIN32
// `s` with its ASCII letters upper-cased, in the arena.
static String upper_cased(Arena *a, String s) {
    u8 *data = arena_new_array<u8>(a, s.count);
    for (s64 i = 0; i < s.count; i++) {
        u8 c = s.data[i];
        data[i] = c >= 'a' && c <= 'z' ? (u8)(c - 'a' + 'A') : c;
    }
    return {data, s.count};
}

TEST(places_in_another_case_hold_the_same_files_on_windows) {
    // On Windows, where a name's case doesn't matter, a file is inside a
    // place whatever the case either is written in: the directory rig runs
    // in, which a file's absolute path starts with, may be written in
    // another case than rig's own directory, which the places start with.
    // Here the places are upper-cased, and the files named from the
    // directory as it is: the main file inside first/, and the file it
    // loads, are modules'; firstly/x.rig still isn't.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "places_in_another_case_hold_the_same_files_on_windows");
    Module_Places places = test_places(&a, dir);
    const char *text = "#load \"other.rig\";\n#load \"../../firstly/x.rig\";\nalpha :: () {}\n";
    write_module(&a, places.places[0], "Alpha", text);
    CHECK(os_write_file(str(module_file(&a, places.places[0], "Alpha", "other.rig")), str("other :: () {}\n")));
    CHECK(os_make_directory(str(in_directory(&a, dir, "firstly"))));
    write_source(&a, dir, "firstly/x.rig", "x :: () {}\n");
    Module_Places upper = {};
    for (s64 i = 0; i < 2; i++) upper.places[i] = upper_cased(&a, places.places[i]);
    Load_Options options = no_preload_options();
    options.modules = &upper;
    load_program(&a, &d, str(in_directory(&a, dir, "first/Alpha/module.rig")), str(text), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        CHECK(d.files[0].in_module);
        CHECK(d.files[1].in_module);
        CHECK(!d.files[2].in_module);
    }
    diag_free(&d);
    arena_free(&a);
}
#endif

TEST(import_finds_basic_with_rigs_own_places) {
    // With no places given, the loader looks in rig's own: the running
    // program's, bin/unit-tests's, which find the repository's Preload and
    // Basic. Preload, which every program imports, is file 1, read right
    // after the main file (issue #151), so Basic is file 2.
    Arena a = arena_make();
    Diagnostics d = {};
    const char *text = "#import \"Basic\";\nmain :: () {}\n";
    load_program(&a, &d, str("main.rig"), str(text));
    CHECK_STR(messages(&a, &d), "");
    Module_Places places = module_places(&a);
    String preload = module_lookup(&a, &places, str("Preload"));
    String basic = module_lookup(&a, &places, str("Basic"));
    CHECK(preload.count > 0);
    CHECK(basic.count > 0);
    CHECK(d.files.count > 2);
    if (d.files.count > 2) {
        CHECK_STR(d.files[1].path, string_cstr(&a, preload));
        CHECK_STR(d.files[2].path, string_cstr(&a, basic));
    }
    diag_free(&d);
    arena_free(&a);
}

// Issue #116: build programs (spec 7.9). A program that reaches the Compiler
// module's module.rig, by #import or by #load, and declares no procedure
// called main is a build program (ast_is_build_program): the loader records
// that it reached the module, and where (Ast_File.reaches_compiler,
// compiler_pos).

// One program of the_compiler_module_makes_a_build_program: its main file's
// text, and what the loader must record of it.
struct Build_Program_Case {
    const char *text;
    bool reaches_compiler;
    Position compiler_pos;  // where the module was first named, when it's reached
    bool is_build_program;
};

TEST(the_compiler_module_makes_a_build_program) {
    // The places hold a Compiler module, a comment alone, and a Basic one.
    // The Compiler module's file is found by its identity, however it's
    // reached: imported, imported by a file the main file loads (at that
    // #import, in file 1), or loaded by its path; named again, it's still
    // at the #import or #load that named it first. A main, even a broken
    // one, makes the program an ordinary one; a global called main is no
    // procedure, and doesn't, nor does a module's main, with_main's, which
    // is no program's (spec 7.4). A program that never reaches the module
    // is never a build program.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "the_compiler_module_makes_a_build_program");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Compiler", "// The Compiler module, for the tests.\n");
    write_module(&a, places.places[0], "Basic", "basic :: () {}\n");
    write_module(&a, places.places[0], "with_main", "main :: () {}\n");
    write_source(&a, dir, "helper.rig", "#import \"Compiler\";\n");
    const Build_Program_Case cases[] = {
        {"#import \"Compiler\";\n", true, {0, 1, 1}, true},
        {"#import \"Compiler\";\nmain :: () {}\n", true, {0, 1, 1}, false},
        {"#import \"Compiler\";\nmain := 1;\n", true, {0, 1, 1}, true},
        {"#import \"Compiler\";\n#import \"with_main\";\n", true, {0, 1, 1}, true},
        {"#import \"Compiler\";\nmain :: () {\n", true, {0, 1, 1}, false},
        {"#load \"helper.rig\";\n", true, {1, 1, 1}, true},
        {"#load \"first/Compiler/module.rig\";\n", true, {0, 1, 1}, true},
        {"#import \"Compiler\";\n#load \"first/Compiler/module.rig\";\n#import \"Compiler\";\n", true, {0, 1, 1},
         true},
        {"#import \"Basic\";\n", false, {}, false},
    };
    for (const Build_Program_Case &c : cases) {
        Diagnostics d = {};
        Ast_File *tree = load_main_importing(&a, &d, dir, c.text, &places);
        CHECK_EQ(tree->reaches_compiler, c.reaches_compiler);
        if (c.reaches_compiler) {
            CHECK_EQ(tree->compiler_pos.file, c.compiler_pos.file);
            CHECK_EQ(tree->compiler_pos.line, c.compiler_pos.line);
            CHECK_EQ(tree->compiler_pos.col, c.compiler_pos.col);
        }
        CHECK_EQ(ast_is_build_program(tree), c.is_build_program);
        diag_free(&d);
    }

    // The module's own file as the main file, as rig check
    // modules/Compiler/module.rig checks it: it reaches itself, at its 1:1.
    Diagnostics d = {};
    Load_Options options = no_preload_options();
    options.modules = &places;
    String text = str("// The Compiler module, for the tests.\n");
    String module = str(module_file(&a, places.places[0], "Compiler", "module.rig"));
    Ast_File *tree = load_program(&a, &d, module, text, &options);
    CHECK(tree->reaches_compiler);
    CHECK_EQ(tree->compiler_pos.file, 0);
    CHECK_EQ(tree->compiler_pos.line, 1);
    CHECK_EQ(tree->compiler_pos.col, 1);
    CHECK(ast_is_build_program(tree));
    diag_free(&d);
    arena_free(&a);
}

TEST(build_programs_need_no_main) {
    // The checker wants main in an ordinary program only: a build program
    // is never an executable, nor is one that imports a module declaring a
    // main of its own, an ordinary procedure (spec 7.4). Without the
    // import, the same program is an ordinary one, and needs main.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "build_programs_need_no_main");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Compiler", "// The Compiler module, for the tests.\n");
    write_module(&a, places.places[0], "with_main", "main :: () {}\n");
    bool lost = false;
    CHECK_STR(import_messages(&a, dir, "#import \"Compiler\";\n", &places, &lost), "");
    CHECK_STR(import_messages(&a, dir, "#import \"Compiler\";\n#import \"with_main\";\n", &places, &lost), "");
    CHECK_STR(import_messages(&a, dir, "x := 1;\n", &places, &lost), "1:1: a procedure called 'main' is needed\n");
    arena_free(&a);
}

// Issue #116: a workspace's further files (spec 7.9), given to the loader
// with their texts (Load_Options.more_files).

TEST(more_files_load_after_the_main_file) {
    // The further files come right after the main file, before the file it
    // #loads, in the order given, as if it #loaded each first: main.rig's
    // c.rig comes after a.rig and b.rig, and so do their declarations. They
    // are known by their identity as any file is, so b.rig's #load of
    // main.rig loads nothing, and main.rig is read once.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "more_files_load_after_the_main_file");
    write_source(&a, dir, "main.rig", "#load \"c.rig\";\nmain :: () {}\n");
    write_source(&a, dir, "a.rig", "a :: () {}\n");
    write_source(&a, dir, "b.rig", "#load \"main.rig\";\nb :: () {}\n");
    write_source(&a, dir, "c.rig", "c :: () {}\n");
    String path = str(in_directory(&a, dir, "main.rig"));
    String text = {};
    CHECK(os_read_file(&a, path, &text));
    Load_Options options = no_preload_options();
    const char *more[] = {"a.rig", "b.rig"};
    for (const char *name : more) {
        String file = str(in_directory(&a, dir, name));
        String file_text = {};
        CHECK(os_read_file(&a, file, &file_text));
        array_add(&options.more_files, file);
        array_add(&options.more_texts, file_text);
    }
    Ast_File *tree = load_program(&a, &d, path, text, &options);
    CHECK_STR(messages(&a, &d), "");
    const char *names[] = {"main", "a", "b", "c"};
    String expected = string_printf(&a, "");
    for (s64 i = 0; i < 4; i++) {
        expected = string_printf(&a, STR_FMT STR_FMT "/%s.rig\n", STR_ARG(expected), STR_ARG(dir), names[i]);
    }
    CHECK_STR(file_paths(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(tree->procs.count, 4);
    for (s64 i = 0; i < 4 && i < tree->procs.count; i++) CHECK_STR(tree->procs[i]->name, names[i]);
    array_free(&options.more_files);
    array_free(&options.more_texts);
    diag_free(&d);
    arena_free(&a);
}

TEST(more_files_are_each_loaded_once) {
    // A further file is known by its identity as any file is, so each is
    // added once: the main file given again, a.rig given twice under two
    // spellings, and c.rig, which main.rig #loads, given too. c.rig comes
    // after b.rig then, in the order given, and main.rig's #load of it, and
    // its own #load of a.rig, load nothing. A declaration read twice would
    // be declared twice.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "more_files_are_each_loaded_once");
    write_source(&a, dir, "main.rig", "#load \"c.rig\";\nmain :: () {}\n");
    write_source(&a, dir, "a.rig", "a :: () {}\n");
    write_source(&a, dir, "b.rig", "b :: () {}\n");
    write_source(&a, dir, "c.rig", "#load \"a.rig\";\nc :: () {}\n");
    String path = str(in_directory(&a, dir, "main.rig"));
    String text = {};
    CHECK(os_read_file(&a, path, &text));
    Load_Options options = no_preload_options();
    const char *more[] = {"main.rig", "a.rig", "./a.rig", "b.rig", "c.rig", "a.rig"};
    for (const char *name : more) {
        String file = str(in_directory(&a, dir, name));
        String file_text = {};
        CHECK(os_read_file(&a, file, &file_text));
        array_add(&options.more_files, file);
        array_add(&options.more_texts, file_text);
    }
    Ast_File *tree = load_program(&a, &d, path, text, &options);
    CHECK_STR(messages(&a, &d), "");
    const char *names[] = {"main", "a", "b", "c"};
    String expected = string_printf(&a, "");
    for (s64 i = 0; i < 4; i++) {
        expected = string_printf(&a, STR_FMT STR_FMT "/%s.rig\n", STR_ARG(expected), STR_ARG(dir), names[i]);
    }
    CHECK_STR(file_paths(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(tree->procs.count, 4);
    for (s64 i = 0; i < 4 && i < tree->procs.count; i++) CHECK_STR(tree->procs[i]->name, names[i]);
    CHECK(!tree->reaches_compiler);
    array_free(&options.more_files);
    array_free(&options.more_texts);
    diag_free(&d);
    arena_free(&a);
}

TEST(a_further_file_can_be_the_compiler_module) {
    // A further file that is the Compiler module's module.rig reaches it,
    // at its own 1:1, as the main file does when it's that file: with no
    // main, the program is a build program. It's a module's file, and the
    // main file isn't.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "a_further_file_can_be_the_compiler_module");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Compiler", "// The Compiler module, for the tests.\n");
    write_source(&a, dir, "main.rig", "x := 1;\n");
    String path = str(in_directory(&a, dir, "main.rig"));
    String text = {};
    CHECK(os_read_file(&a, path, &text));
    Load_Options options = no_preload_options();
    options.modules = &places;
    String module = str(module_file(&a, places.places[0], "Compiler", "module.rig"));
    String module_text = {};
    CHECK(os_read_file(&a, module, &module_text));
    array_add(&options.more_files, module);
    array_add(&options.more_texts, module_text);
    Ast_File *tree = load_program(&a, &d, path, text, &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK(!d.files[0].in_module);
        CHECK(d.files[1].in_module);
    }
    CHECK(tree->reaches_compiler);
    CHECK_EQ(tree->compiler_pos.file, 1);
    CHECK_EQ(tree->compiler_pos.line, 1);
    CHECK_EQ(tree->compiler_pos.col, 1);
    CHECK(ast_is_build_program(tree));
    array_free(&options.more_files);
    array_free(&options.more_texts);
    diag_free(&d);
    arena_free(&a);
}

// Issue #147: top-level #if (spec 4.9). The loader decides each top-level
// #if once the files outside every #if are read, in load order: a taken
// branch's declarations join the tree, its #loads and #imports are read
// then, and each file gets its place in load order (Ast_File.order,
// Source_File.order), which can differ from the order the files were read
// in. Each test names the system it decides for (Load_Options.system), or
// none, the host's, when the conditions don't ask.

// load_program on dir/main.rig, its text `text`, never written (the loader
// takes the main file's text), with OS `system` (Load_Options.system). The
// files it loads are dir's.
static Ast_File *load_text(Arena *a, Diagnostics *d, String dir, const char *text, System system) {
    Load_Options options = no_preload_options();
    options.system = system;
    return load_program(a, d, str(in_directory(a, dir, "main.rig")), str(text), &options);
}

TEST(if_decides_between_loading_and_checking) {
    // Each system takes its own branch, whatever the host: only the taken
    // branch's procedure joins the tree, and the #if is decided.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_decides_between_loading_and_checking");
    const char *text = "#if OS == .WINDOWS { w :: () {} } else { l :: () {} }\n";
    const System systems[2] = {SYSTEM_WINDOWS, SYSTEM_LINUX};
    const char *names[2] = {"w", "l"};
    for (s64 i = 0; i < 2; i++) {
        Diagnostics d = {};
        Ast_File *tree = load_text(&a, &d, dir, text, systems[i]);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(tree->system, systems[i]);
        CHECK_EQ(tree->procs.count, 1);
        if (tree->procs.count == 1) CHECK_STR(tree->procs[0]->name, names[i]);
        CHECK_EQ(tree->ifs.count, 1);
        if (tree->ifs.count == 1) CHECK(tree->ifs[0]->decided && !tree->ifs[0]->failed);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(if_branch_loads_its_files) {
    // The taken branch's #load reads its file; the one in the branch not
    // taken reads nothing, so a file that isn't there is no error. In the
    // taken branch it's "cannot read" at its string, as anywhere, and the
    // program lacks it.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_branch_loads_its_files");
    write_source(&a, dir, "a.rig", "A :: 1;\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#if true { #load \"a.rig\"; } else { #load \"nope.rig\"; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    String expected = string_printf(&a, STR_FMT "\n" STR_FMT "\n", STR_ARG(str(in_directory(&a, dir, "main.rig"))),
                                    STR_ARG(str(in_directory(&a, dir, "a.rig"))));
    CHECK_STR(file_paths(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(tree->globals.count, 1);
    diag_free(&d);

    d = {};
    tree = load_text(&a, &d, dir, "#if true { #load \"nope.rig\"; }\n", SYSTEM_NONE);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        check_cannot_read(&a, &d.messages[0], 0, 1, 18, str(in_directory(&a, dir, "nope.rig")));
    }
    CHECK(tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(if_branch_load_order) {
    // main's top-level #loads are read first (a, c), then a's (d), and only
    // then the #if is decided, which reads b: the reading order is main, a,
    // c, d, b. The load order is the one the program would have with the
    // taken branch's #load written where the #if is: main, a, b, c, d. The
    // top-level runs and the errors follow it, the branch's own #run among
    // main's, before main's other.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_branch_load_order");
    write_source(&a, dir, "a.rig", "#load \"d.rig\";\n#run {}\nxa : int = \"s\";\n");
    write_source(&a, dir, "b.rig", "#run {}\nxb : int = \"s\";\n");
    write_source(&a, dir, "c.rig", "#run {}\nxc : int = \"s\";\n");
    write_source(&a, dir, "d.rig", "#run {}\nxd : int = \"s\";\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir,
                               "#load \"a.rig\";\n#if true { #run {} #load \"b.rig\"; }\n#load \"c.rig\";\n#run {}\n"
                               "xm : int = \"s\";\nmain :: () {}\n",
                               SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    const char *read[5] = {"main.rig", "a.rig", "c.rig", "d.rig", "b.rig"};
    const s32 order[5] = {0, 1, 3, 4, 2};
    CHECK_EQ(d.files.count, 5);
    CHECK_EQ(tree->order.count, 5);
    if (d.files.count == 5 && tree->order.count == 5) {
        for (s64 i = 0; i < 5; i++) {
            CHECK_STR(d.files[i].path, in_directory(&a, dir, read[i]));
            CHECK_EQ(d.files[i].order, order[i]);
            CHECK_EQ(tree->order[i], order[i]);
        }
    }
    // By index, main, a, b, c, d are 0, 1, 4, 2, 3.
    const s32 in_load_order[5] = {0, 1, 4, 2, 3};
    const s32 runs_in_load_order[6] = {0, 0, 1, 4, 2, 3};
    CHECK_EQ(tree->runs.count, 6);
    if (tree->runs.count == 6) {
        for (s64 i = 0; i < 6; i++) CHECK_EQ(tree->runs[i]->pos.file, runs_in_load_order[i]);
        CHECK_EQ(tree->runs[0]->pos.line, 2);
        CHECK_EQ(tree->runs[1]->pos.line, 4);
    }
    CHECK(!check(tree, &a, &d));
    diag_sort(&d);
    CHECK_EQ(d.messages.count, 5);
    if (d.messages.count == 5) {
        for (s64 i = 0; i < 5; i++) CHECK_EQ(d.messages[i].pos.file, in_load_order[i]);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(if_branch_load_of_a_file_loaded_elsewhere) {
    // b is read once, as a's #load reaches it first in the reading order,
    // but its place in load order is at the taken branch's #load, which
    // comes before main's #load of a. Its name is still the one a's #load,
    // read first, spells it with.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_branch_load_of_a_file_loaded_elsewhere");
    write_source(&a, dir, "a.rig", "#load \"./b.rig\";\nA :: 1;\n");
    write_source(&a, dir, "b.rig", "B :: 2;\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#if true { #load \"b.rig\"; }\n#load \"a.rig\";\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 3);
    CHECK_EQ(tree->order.count, 3);
    if (d.files.count == 3 && tree->order.count == 3) {
        CHECK_STR(d.files[1].path, in_directory(&a, dir, "a.rig"));
        CHECK_STR(d.files[2].path, in_directory(&a, dir, "./b.rig"));
        CHECK_EQ(d.files[1].order, 2);
        CHECK_EQ(d.files[2].order, 1);
        CHECK_EQ(tree->order[1], 2);
        CHECK_EQ(tree->order[2], 1);
    }
    // B, b's, before A, a's.
    CHECK_EQ(tree->globals.count, 2);
    if (tree->globals.count == 2) {
        CHECK_STR(((Ast_Const *)tree->globals[0])->name, "B");
        CHECK_STR(((Ast_Const *)tree->globals[1])->name, "A");
    }
    diag_free(&d);

    // A file that can't be read is reported at its #load read first, the
    // one outside every #if, though the branch's comes first in load order.
    d = {};
    tree = load_text(&a, &d, dir, "#if true { #load \"nope.rig\"; }\n#load \"./nope.rig\";\n", SYSTEM_NONE);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        check_cannot_read(&a, &d.messages[0], 0, 2, 7, str(in_directory(&a, dir, "./nope.rig")));
    }
    CHECK(tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(if_branch_load_of_a_file_two_taken_branches_reach) {
    // The spec's case: main loads a in one taken branch and ./d in a later
    // one, and a loads d. Deciding the first #if reads a and, at once, d
    // through a's #load, before the second #if is decided: d is named as a
    // spells it, though main's #load comes first in load order.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_branch_load_of_a_file_two_taken_branches_reach");
    write_source(&a, dir, "a.rig", "#load \"d.rig\";\nA :: 1;\n");
    write_source(&a, dir, "d.rig", "D :: 2;\n");
    Diagnostics d = {};
    Ast_File *tree =
        load_text(&a, &d, dir, "#if true { #load \"a.rig\"; }\n#if true { #load \"./d.rig\"; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    const char *paths[3] = {"main.rig", "a.rig", "d.rig"};
    CHECK_EQ(d.files.count, 3);
    if (d.files.count == 3) {
        for (s32 i = 0; i < 3; i++) CHECK_STR(d.files[i].path, in_directory(&a, dir, paths[i]));
    }
    CHECK_EQ(tree->globals.count, 2);
    diag_free(&d);

    // And when it can't be read, it's reported at a's #load, read first.
    write_source(&a, dir, "b.rig", "#load \"nope.rig\";\n");
    d = {};
    tree = load_text(&a, &d, dir, "#if true { #load \"b.rig\"; }\n#if true { #load \"./nope.rig\"; }\n", SYSTEM_NONE);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        check_cannot_read(&a, &d.messages[0], 1, 1, 7, str(in_directory(&a, dir, "nope.rig")));
    }
    CHECK(tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(if_branch_load_is_relative_to_its_file) {
    // A taken branch's #load, as any, names its file from the directory of
    // the file holding the #if: sub/a.rig's "b.rig" is sub/b.rig, and b's
    // own #load "c.rig" is sub/c.rig, placed after b. There's no b.rig
    // beside main.rig.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_branch_load_is_relative_to_its_file");
    os_make_directory(str(in_directory(&a, dir, "sub")));
    write_source(&a, dir, "sub/a.rig", "#if true { #load \"b.rig\"; }\nA :: 1;\n");
    write_source(&a, dir, "sub/b.rig", "#load \"c.rig\";\nB :: 2;\n");
    write_source(&a, dir, "sub/c.rig", "C :: 3;\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#load \"sub/a.rig\";\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    const char *paths[4] = {"main.rig", "sub/a.rig", "sub/b.rig", "sub/c.rig"};
    CHECK_EQ(d.files.count, 4);
    if (d.files.count == 4) {
        for (s32 i = 0; i < 4; i++) {
            CHECK_STR(d.files[i].path, in_directory(&a, dir, paths[i]));
            CHECK_EQ(d.files[i].order, i);
        }
    }
    const char *names[3] = {"A", "B", "C"};
    CHECK_EQ(tree->globals.count, 3);
    if (tree->globals.count == 3) {
        for (s64 i = 0; i < 3; i++) CHECK_STR(((Ast_Const *)tree->globals[i])->name, names[i]);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(if_in_a_branch_loaded_file_is_decided) {
    // A file a taken branch loads has top-level #ifs of its own, decided in
    // their turn.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_in_a_branch_loaded_file_is_decided");
    write_source(&a, dir, "a.rig", "#if true { A :: 1; } else { B :: 2; }\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#if true { #load \"a.rig\"; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(tree->globals.count, 1);
    if (tree->globals.count == 1) CHECK_STR(((Ast_Const *)tree->globals[0])->name, "A");
    CHECK_EQ(tree->ifs.count, 2);
    for (s64 i = 0; i < tree->ifs.count; i++) CHECK(tree->ifs[i]->decided);
    diag_free(&d);
    arena_free(&a);
}

TEST(if_nested_in_a_taken_branch) {
    // An #if in a taken branch is decided there; in a branch not taken it
    // never is.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_nested_in_a_taken_branch");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir,
                               "#if true { #if false { X :: 1; } else { Y :: 2; } }\n"
                               "#if false { #if true { Z :: 3; } }\n",
                               SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(tree->globals.count, 1);
    if (tree->globals.count == 1) CHECK_STR(((Ast_Const *)tree->globals[0])->name, "Y");
    CHECK_EQ(tree->ifs.count, 2);
    if (tree->ifs.count == 2) {
        Ast_If_Directive *nested = (Ast_If_Directive *)tree->ifs[0]->then_block->statements[0];
        CHECK(nested->decided);
        CHECK(nested->taken == nested->else_part);
        Ast_If_Directive *never = (Ast_If_Directive *)tree->ifs[1]->then_block->statements[0];
        CHECK(!never->decided);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(if_nested_in_a_taken_branch_loads_its_files) {
    // A nested #if's taken branch loads its files as its holder's does: from
    // the directory of the file holding the outer #if (sub/b.rig, with no
    // b.rig beside main.rig), and in source order among the outer branch's
    // other statements, so b, whose #load comes first, is read and placed
    // before c.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_nested_in_a_taken_branch_loads_its_files");
    os_make_directory(str(in_directory(&a, dir, "sub")));
    write_source(&a, dir, "sub/x.rig", "#if true { #if true { #load \"b.rig\"; } #load \"c.rig\"; }\n");
    write_source(&a, dir, "sub/b.rig", "B :: 1;\n");
    write_source(&a, dir, "sub/c.rig", "C :: 2;\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#load \"sub/x.rig\";\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    const char *paths[4] = {"main.rig", "sub/x.rig", "sub/b.rig", "sub/c.rig"};
    CHECK_EQ(d.files.count, 4);
    if (d.files.count == 4) {
        for (s32 i = 0; i < 4; i++) {
            CHECK_STR(d.files[i].path, in_directory(&a, dir, paths[i]));
            CHECK_EQ(d.files[i].order, i);
        }
    }
    const char *names[2] = {"B", "C"};
    CHECK_EQ(tree->globals.count, 2);
    if (tree->globals.count == 2) {
        for (s64 i = 0; i < 2; i++) CHECK_STR(((Ast_Const *)tree->globals[i])->name, names[i]);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(if_failed_condition_loses_like_a_failed_load) {
    // A condition with an error takes neither branch: the program lacks
    // what they may have declared, as after a failed #load.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_failed_condition_loses_like_a_failed_load");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#if 1 {}\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "1:5: the condition of '#if' must be a bool, not 'int'\n");
    CHECK(tree->lost_a_file);
    CHECK(tree->ifs[0]->failed);
    diag_free(&d);
    // A nested #if's failed condition loses its branches the same way.
    d = {};
    tree = load_text(&a, &d, dir, "#if true { #if 1 {} }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "1:16: the condition of '#if' must be a bool, not 'int'\n");
    CHECK(tree->lost_a_file);
    diag_free(&d);
    d = {};
    tree = load_text(&a, &d, dir, "#if true {}\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(if_condition_sees_constants_of_every_file) {
    // The base a condition may use is every file read outside every #if,
    // the files main loads included.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_sees_constants_of_every_file");
    write_source(&a, dir, "a.rig", "LEVEL :: 2;\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#load \"a.rig\";\n#if LEVEL > 1 { A :: 1; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(tree->globals.count, 2);
    if (tree->globals.count == 2) CHECK_STR(((Ast_Const *)tree->globals[0])->name, "A");
    diag_free(&d);
    arena_free(&a);
}

TEST(if_condition_cant_see_constants_of_a_file_a_branch_loads) {
    // The other way (spec 4.9): a file only a taken branch's #load reads
    // isn't in the base, its declarations counted as declared in that
    // branch, so no later top-level condition can use them, main's or its
    // own, each told the name is loaded by the branch's #load. Each such
    // #if takes neither branch.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_cant_see_constants_of_a_file_a_branch_loads");
    write_source(&a, dir, "a.rig", "LEVEL :: 2;\n#if LEVEL > 1 { B :: 1; }\n");
    Diagnostics d = {};
    const char *text = "#if true { #load \"a.rig\"; }\n#if LEVEL > 1 { A :: 1; }\n";
    Ast_File *tree = load_text(&a, &d, dir, text, SYSTEM_NONE);
    const char *message = "2:5: 'LEVEL' is loaded by a #load in a top-level #if, so it can't decide another "
                          "top-level #if\n";
    CHECK_STR(messages(&a, &d), string_cstr(&a, string_printf(&a, "%s%s", message, message)));
    if (d.messages.count == 2) {
        CHECK_EQ(d.messages[0].pos.file, 0);
        CHECK_EQ(d.messages[1].pos.file, 1);
    }
    CHECK(tree->lost_a_file);
    CHECK_EQ(tree->ifs.count, 3);
    if (tree->ifs.count == 3) {
        CHECK(tree->ifs[0]->taken && !tree->ifs[0]->failed);
        CHECK(tree->ifs[1]->failed && !tree->ifs[1]->taken);
        CHECK(tree->ifs[2]->failed && !tree->ifs[2]->taken);
    }
    // LEVEL alone: neither A nor B.
    CHECK_EQ(tree->globals.count, 1);
    if (tree->globals.count == 1) CHECK_STR(((Ast_Const *)tree->globals[0])->name, "LEVEL");
    diag_free(&d);
    arena_free(&a);
}

TEST(if_condition_cant_see_a_named_import_of_a_file_a_branch_loads) {
    // The same for a named import (spec 2.14), a declaration too: J, of
    // the file a taken branch loads, can't decide main's #if. A taken
    // branch's own named import is declared there, and is said so.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_cant_see_a_named_import_of_a_file_a_branch_loads");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/m", STR_ARG(dir))));
    write_source(&a, dir, "modules/m/module.rig", "LEVEL :: 2;\n");
    write_source(&a, dir, "a.rig", "J :: #import \"m\";\n");
    Diagnostics d = {};
    Ast_File *tree =
        load_text(&a, &d, dir, "#if true { #load \"a.rig\"; }\n#if J.LEVEL > 1 { A :: 1; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d),
              "2:5: 'J' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n");
    CHECK(tree->lost_a_file);
    diag_free(&d);
    d = {};
    load_text(&a, &d, dir, "#if true { J :: #import \"m\"; }\n#if J.LEVEL > 1 { A :: 1; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d),
              "2:5: 'J' is declared in a top-level #if, so it can't decide another top-level #if\n");
    diag_free(&d);
    arena_free(&a);
}

TEST(if_condition_cant_see_a_module_a_branch_imports) {
    // A module a taken branch imports, by an #import or by a #load of its
    // module.rig, isn't in the base either (spec 4.9): its names, its
    // module.rig's and those of the files it loads, can't decide main's
    // #if, which is told the name is imported by the branch's #import.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_cant_see_a_module_a_branch_imports");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/cfg", STR_ARG(dir))));
    write_source(&a, dir, "modules/cfg/module.rig", "#load \"deep.rig\";\nLEVEL :: 2;\n");
    write_source(&a, dir, "modules/cfg/deep.rig", "DEPTH :: 3;\n");
    const char *texts[2] = {"#if true { #import \"cfg\"; }\n#if LEVEL > DEPTH { A :: 1; }\n",
                            "#if true { #load \"modules/cfg/module.rig\"; }\n#if LEVEL > DEPTH { A :: 1; }\n"};
    for (const char *text : texts) {
        Diagnostics d = {};
        Ast_File *tree = load_text(&a, &d, dir, text, SYSTEM_NONE);
        CHECK_STR(messages(&a, &d),
                  "2:5: 'LEVEL' is imported by an #import in a top-level #if, so it can't decide another top-level "
                  "#if\n"
                  "2:13: 'DEPTH' is imported by an #import in a top-level #if, so it can't decide another top-level "
                  "#if\n");
        CHECK(tree->lost_a_file);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(if_condition_cant_see_a_name_in_an_if_of_a_file_a_branch_reads) {
    // A name written in a taken branch of a top-level #if of its own, in a
    // file a taken branch reads, is told by that branch's directive too
    // (spec 4.9): loaded by its #load, or imported by its #import. u.rig,
    // which main loads outside any #if, decides its #if after w.rig's and
    // cfg's are decided. main's own later #if is decided before them, so
    // there WL is still in a branch not decided, and is declared in it.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_cant_see_a_name_in_an_if_of_a_file_a_branch_reads");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/cfg", STR_ARG(dir))));
    write_source(&a, dir, "modules/cfg/module.rig", "#if true { WL :: 3; }\n");
    write_source(&a, dir, "w.rig", "#if true { WL :: 3; }\n");
    write_source(&a, dir, "u.rig", "#if WL > 1 { UA :: 1; }\n");
    const char *loaded = "is loaded by a #load";
    const char *imported = "is imported by an #import";
    const char *declared = "is declared";
    struct Case {
        const char *text;
        const char *how;
        bool in_u;  // the message is u.rig's, at its line 1, not main's, at its line 2
    };
    const Case cases[] = {
        {"#if true { #load \"w.rig\"; }\n#load \"u.rig\";\n", loaded, true},
        {"#if true { #import \"cfg\"; }\n#load \"u.rig\";\n", imported, true},
        {"#if true { #load \"w.rig\"; }\n#if WL > 1 { A :: 1; }\n", declared, false},
    };
    for (const Case &k : cases) {
        Diagnostics d = {};
        Ast_File *tree = load_text(&a, &d, dir, k.text, SYSTEM_NONE);
        String expected =
            string_printf(&a, "%d:5: 'WL' %s in a top-level #if, so it can't decide another top-level #if\n",
                          k.in_u ? 1 : 2, k.how);
        CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
        if (d.messages.count == 1) {
            CHECK_STR(d.files[d.messages[0].pos.file].path, in_directory(&a, dir, k.in_u ? "u.rig" : "main.rig"));
        }
        CHECK(tree->lost_a_file);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(if_condition_sees_what_joined_since_the_last_unknown_name) {
    // The names the branches declare are indexed at the first name a
    // condition misses, X here, before OWN joins the top level and before
    // w.rig is read, with a constant, a procedure, a named import and an #if
    // of its own. The later misses find them all the same.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_sees_what_joined_since_the_last_unknown_name");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/m", STR_ARG(dir))));
    write_source(&a, dir, "modules/m/module.rig", "LEVEL :: 2;\n");
    write_source(&a, dir, "w.rig",
                 "LATE :: true;\n"
                 "PROC :: () {}\n"
                 "MODULE :: #import \"m\";\n"
                 "#if false { LATER :: 1; }\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir,
                               "#if X { }\n"
                               "#if true { OWN :: true; #load \"w.rig\"; }\n"
                               "#if OWN { }\n"
                               "#if LATE { }\n"
                               "#if PROC { }\n"
                               "#if MODULE.LEVEL > 1 { }\n"
                               "#if LATER { }\n",
                               SYSTEM_NONE);
    CHECK_STR(messages(&a, &d),
              "1:5: unknown identifier 'X'\n"
              "3:5: 'OWN' is declared in a top-level #if, so it can't decide another top-level #if\n"
              "4:5: 'LATE' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n"
              "5:5: 'PROC' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n"
              "6:5: 'MODULE' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n"
              "7:5: 'LATER' is declared in a top-level #if, so it can't decide another top-level #if\n");
    CHECK(tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(if_condition_name_declared_twice_in_branches) {
    // The name is declared more than once. H, in a branch of each file: main
    // doesn't see h1.rig's and h3.rig's, their #scope_file's, so h2.rig's is
    // the one that counts, and without it H is unknown. N, at the top level
    // through one branch: main sees both, and the message is that of the
    // first procedure to join, if there is none that of the first constant,
    // then a named import's, though it joined before them, and only then that
    // of one still in a branch.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_name_declared_twice_in_branches");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/m", STR_ARG(dir))));
    write_source(&a, dir, "modules/m/module.rig", "N :: 1;\n");
    write_source(&a, dir, "n.rig", "N :: 1;\n");
    write_source(&a, dir, "p.rig", "N :: () {}\n");
    write_source(&a, dir, "i.rig", "N :: #import \"m\";\n");
    write_source(&a, dir, "h1.rig", "#scope_file\n#if true { H :: 1; }\n");
    write_source(&a, dir, "h2.rig", "#if false { H :: 1; }\n");
    write_source(&a, dir, "h3.rig", "#scope_file\n#if true { H :: 1; }\n");
    struct Case {
        const char *text;
        const char *message;
    };
    const Case cases[] = {
        {"#load \"h1.rig\";\n#load \"h2.rig\";\n#if H > 0 { }\n",
         "3:5: 'H' is declared in a top-level #if, so it can't decide another top-level #if\n"},
        {"#load \"h1.rig\";\n#load \"h2.rig\";\n#load \"h3.rig\";\n#if H > 0 { }\n",
         "4:5: 'H' is declared in a top-level #if, so it can't decide another top-level #if\n"},
        {"#load \"h1.rig\";\n#if H > 0 { }\n", "2:5: unknown identifier 'H'\n"},
        {"#if true { #import \"m\"; #load \"p.rig\"; }\n#if N { }\n",
         "2:5: 'N' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n"},
        {"#if true { N :: () {} #load \"p.rig\"; }\n#if N { }\n",
         "2:5: 'N' is declared in a top-level #if, so it can't decide another top-level #if\n"},
        {"#if true { #import \"m\"; #load \"n.rig\"; }\n#if N { }\n",
         "2:5: 'N' is imported by an #import in a top-level #if, so it can't decide another top-level #if\n"},
        {"#if true { N :: #import \"m\"; #load \"n.rig\"; }\n#if N { }\n",
         "2:5: 'N' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n"},
        {"#if true { #load \"i.rig\"; }\n#if false { N :: 1; }\n#if N { }\n",
         "3:5: 'N' is loaded by a #load in a top-level #if, so it can't decide another top-level #if\n"},
    };
    for (const Case &k : cases) {
        Diagnostics d = {};
        Ast_File *tree = load_text(&a, &d, dir, k.text, SYSTEM_NONE);
        CHECK_STR(messages(&a, &d), k.message);
        CHECK(tree->lost_a_file);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(if_condition_name_of_a_module_read_before_the_branches) {
    // k imports m outside any #if, so m's names, a constant, a procedure and
    // a named import, are none that a branch declares, though main sees them
    // only through its branch's #import: they're unknown to its #ifs.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_name_of_a_module_read_before_the_branches");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/k", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/m", STR_ARG(dir))));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules/n", STR_ARG(dir))));
    write_source(&a, dir, "modules/k/module.rig", "#import \"m\";\n");
    write_source(&a, dir, "modules/m/module.rig", "CONST :: true;\nPROC :: () {}\nMODULE :: #import \"n\";\n");
    write_source(&a, dir, "modules/n/module.rig", "LEVEL :: 2;\n");
    const char *names[] = {"CONST", "PROC", "MODULE"};
    for (const char *name : names) {
        String text = string_printf(&a, "#import \"k\";\n#if true { #import \"m\"; }\n#if %s { }\n", name);
        Diagnostics d = {};
        Ast_File *tree = load_text(&a, &d, dir, string_cstr(&a, text), SYSTEM_NONE);
        CHECK_STR(messages(&a, &d), string_cstr(&a, string_printf(&a, "3:5: unknown identifier '%s'\n", name)));
        CHECK(tree->lost_a_file);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(if_condition_cant_see_a_file_not_read_yet) {
    // A file a later taken branch loads isn't read when an earlier #if is
    // decided, so a name only it declares is unknown there, and that #if
    // takes neither branch. The later #if is taken all the same.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_condition_cant_see_a_file_not_read_yet");
    write_source(&a, dir, "a.rig", "X :: 1;\n");
    Diagnostics d = {};
    Ast_File *tree = load_text(&a, &d, dir, "#if X == 1 { A :: 1; }\n#if true { #load \"a.rig\"; }\n", SYSTEM_NONE);
    CHECK_STR(messages(&a, &d), "1:5: unknown identifier 'X'\n");
    CHECK(tree->lost_a_file);
    CHECK_EQ(tree->ifs.count, 2);
    if (tree->ifs.count == 2) {
        CHECK(tree->ifs[0]->failed && !tree->ifs[0]->taken);
        CHECK(tree->ifs[1]->taken && !tree->ifs[1]->failed);
    }
    // X alone: not A.
    CHECK_EQ(tree->globals.count, 1);
    if (tree->globals.count == 1) CHECK_STR(((Ast_Const *)tree->globals[0])->name, "X");
    diag_free(&d);
    arena_free(&a);
}

TEST(if_decides_build_programs) {
    // A program is a build program, or not, by its taken branches only: an
    // #import "Compiler" in a branch not taken isn't read, and a main there
    // isn't declared.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "if_decides_build_programs");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Compiler", "// The Compiler module, for the tests.\n");
    const Build_Program_Case cases[] = {
        {"#if false { #import \"Compiler\"; }\n", false, {}, false},
        {"#if true { #import \"Compiler\"; }\n", true, {0, 1, 12}, true},
        {"#import \"Compiler\";\n#if false { main :: () {} }\n", true, {0, 1, 1}, true},
        {"#import \"Compiler\";\n#if true { main :: () {} }\n", true, {0, 1, 1}, false},
    };
    for (const Build_Program_Case &c : cases) {
        Diagnostics d = {};
        Load_Options options = no_preload_options();
        options.modules = &places;
        Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str(c.text), &options);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(tree->reaches_compiler, c.reaches_compiler);
        if (c.reaches_compiler) {
            CHECK_EQ(tree->compiler_pos.file, c.compiler_pos.file);
            CHECK_EQ(tree->compiler_pos.line, c.compiler_pos.line);
            CHECK_EQ(tree->compiler_pos.col, c.compiler_pos.col);
        }
        CHECK_EQ(ast_is_build_program(tree), c.is_build_program);
        diag_free(&d);
    }
    arena_free(&a);
}

// Issue #147: rig check --stdin-for of a file that only a branch not taken
// loads (load.h). The loader resolves each #load and #import of a branch
// not taken, without reading it or saying anything, and tells whether one
// names the --stdin-for file (Load_Options.stdin_for_not_taken); one in a
// branch of a chain whose condition had an error, at any depth, is
// undecided instead (stdin_for_undecided): the driver then checks the
// program, so the condition's error is said.
struct Not_Taken_Case {
    const char *text;  // main.rig's
    System system;
    bool reached, not_taken, undecided;
    s64 errors;  // the messages the loader and the decider say: a failed condition's
};

// A Not_Taken_Case's outcome as text, the case's own text first, so that a
// failure names the case.
static String not_taken_result(Arena *a, const char *text, bool reached, bool not_taken, bool undecided, s64 errors) {
    return string_printf(a, "%sreached %d, not taken %d, undecided %d, %d errors", text, reached, not_taken, undecided,
                         (int)errors);
}

TEST(stdin_for_loaded_only_in_a_branch_not_taken) {
    // dir/l.rig is the --stdin-for file, never on disk; w.rig, x.rig and
    // sub/a.rig are, x.rig loads l.rig, and sub/a.rig's #if names l.rig from
    // sub. Each case's load of l.rig is in a branch not taken (on that
    // system), in a failed chain, or outside every #if; a branch not taken may
    // spell it another way, since a file is known by its identity. The bad
    // loads of a branch not taken are resolved saying nothing.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "stdin_for_loaded_only_in_a_branch_not_taken");
    CHECK(os_make_directory(str(in_directory(&a, dir, "sub"))));
    write_source(&a, dir, "w.rig", "W :: 1;\n");
    write_source(&a, dir, "x.rig", "#load \"l.rig\";\n");
    write_source(&a, dir, "sub/a.rig", "#if false { #load \"../l.rig\"; }\n");
    CHECK(!os_file_exists(str(in_directory(&a, dir, "l.rig"))));
    const char *by_os = "#if OS == .WINDOWS { #load \"w.rig\"; } else { #load \"l.rig\"; }\n";
    const Not_Taken_Case cases[] = {
        {by_os, SYSTEM_WINDOWS, false, true, false, 0},
        {by_os, SYSTEM_LINUX, true, false, false, 0},
        // A nested branch not taken inside a taken one; every branch of an
        // #if inside a branch not taken, never decided; the arms after the
        // taken one.
        {"#if true { #if false { #load \"l.rig\"; } }\n", SYSTEM_NONE, false, true, false, 0},
        {"#if false { #if true { #load \"l.rig\"; } }\n", SYSTEM_NONE, false, true, false, 0},
        {"#if true { } else #if true { #load \"l.rig\"; }\n", SYSTEM_NONE, false, true, false, 0},
        // Another spelling, and a file whose #if names l.rig from sub.
        {"#if false { #load \"./sub/../l.rig\"; }\n", SYSTEM_NONE, false, true, false, 0},
        {"#load \"sub/a.rig\";\n", SYSTEM_NONE, false, true, false, 0},
        // Another file, and loads that name no file, said nowhere.
        {"#if false { #load \"x.rig\"; #load \"\"; #load \"l.txt\"; #import \"../l\"; #import \"Nope\"; }\n",
         SYSTEM_NONE, false, false, false, 0},
        // A file a branch not taken loads isn't read, so l.rig, which x.rig
        // loads, is two steps away: the program doesn't load it, and it's
        // checked alone (spec 10.1).
        {"#if false { #load \"x.rig\"; }\n", SYSTEM_NONE, false, false, false, 0},
        // A failed chain's branches, every one of them, an arm whose own
        // condition was false before the failed one included, and the
        // branches of an #if nested in one, are undecided, not "not taken".
        {"#if 1 { #load \"l.rig\"; } else { #load \"l.rig\"; }\n", SYSTEM_NONE, false, false, true, 1},
        {"#if false { } else #if 1 { #load \"l.rig\"; }\n", SYSTEM_NONE, false, false, true, 1},
        {"#if false { #load \"l.rig\"; } else #if 1 { }\n", SYSTEM_NONE, false, false, true, 1},
        {"#if 1 { #if true { } else { #load \"l.rig\"; } }\n", SYSTEM_NONE, false, false, true, 1},
        // Named both in a failed chain and in a branch not taken: both, and
        // the driver takes undecided first. Loaded outside every #if too:
        // reached.
        {"#if false { #load \"l.rig\"; }\n#if 1 { #load \"l.rig\"; }\n", SYSTEM_NONE, false, true, true, 1},
        {"#if false { #load \"l.rig\"; }\n#load \"l.rig\";\n", SYSTEM_NONE, true, true, false, 0},
    };
    for (const Not_Taken_Case &c : cases) {
        Diagnostics d = {};
        bool reached = !c.reached, not_taken = !c.not_taken, undecided = !c.undecided;
        Load_Options options = no_preload_options();
        options.system = c.system;
        options.stdin_for = str(in_directory(&a, dir, "l.rig"));
        options.stdin_text = str("L :: 2;\n");
        options.stdin_for_reached = &reached;
        options.stdin_for_not_taken = &not_taken;
        options.stdin_for_undecided = &undecided;
        load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str(c.text), &options);
        String got = not_taken_result(&a, c.text, reached, not_taken, undecided, d.messages.count);
        String expected = not_taken_result(&a, c.text, c.reached, c.not_taken, c.undecided, c.errors);
        CHECK_STR(got, string_cstr(&a, expected));
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(stdin_for_in_branches_nested_a_thousand_levels) {
    // MAX_DEPTH top-level #ifs, each in the one before's branch, the
    // outermost false: every branch inside is walked, never decided,
    // recursing once per level (note_not_taken), down to the innermost
    // one's #load of the --stdin-for file.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "stdin_for_in_branches_nested_a_thousand_levels");
    const char *text = nested_source(&a, "#if false {", "#if true {", MAX_DEPTH - 1, "#load \"l.rig\";", "}", "}\n");
    Diagnostics d = {};
    bool reached = true, not_taken = false, undecided = true;
    Load_Options options = no_preload_options();
    options.stdin_for = str(in_directory(&a, dir, "l.rig"));
    options.stdin_text = str("L :: 2;\n");
    options.stdin_for_reached = &reached;
    options.stdin_for_not_taken = &not_taken;
    options.stdin_for_undecided = &undecided;
    load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str(text), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!reached);
    CHECK(not_taken);
    CHECK(!undecided);
    diag_free(&d);
    arena_free(&a);
}

TEST(stdin_for_in_a_chain_of_10000_arms) {
    // Every arm of a long else #if chain but the taken one, the last, is
    // walked along a loop (note_branches), not recursing per arm, down to
    // the one before the last, which loads the --stdin-for file.
    const s64 ARMS = 10000;
    Arena a = arena_make();
    String dir = load_test_directory(&a, "stdin_for_in_a_chain_of_10000_arms");
    char *text = (char *)arena_alloc(&a, (u64)(ARMS * 64 + 4096), 1);
    char *at = text;
    at += test_sprintf(at, "N :: %lld;\n", (long long)(ARMS - 1));
    for (s64 i = 0; i < ARMS; i++) {
        at += test_sprintf(at, "%s#if N == %lld { %s }\n", i ? "else " : "", (long long)i,
                      i == ARMS - 2 ? "#load \"l.rig\";" : "");
    }
    Diagnostics d = {};
    bool reached = true, not_taken = false, undecided = true;
    Load_Options options = no_preload_options();
    options.stdin_for = str(in_directory(&a, dir, "l.rig"));
    options.stdin_text = str("L :: 2;\n");
    options.stdin_for_reached = &reached;
    options.stdin_for_not_taken = &not_taken;
    options.stdin_for_undecided = &undecided;
    load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str(text), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!reached);
    CHECK(not_taken);
    CHECK(!undecided);
    diag_free(&d);
    arena_free(&a);
}

TEST(stdin_for_imported_only_in_a_branch_not_taken) {
    // An #import in a branch not taken is resolved as one outside it would
    // be (module_lookup), unread: --stdin-for its module.rig is the file
    // only a branch not taken loads.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "stdin_for_imported_only_in_a_branch_not_taken");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Mod", "M :: 1;\n");
    Diagnostics d = {};
    bool reached = true, not_taken = false, undecided = true;
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.stdin_for = str(module_file(&a, places.places[0], "Mod", "module.rig"));
    options.stdin_text = str("M :: 2;\n");
    options.stdin_for_reached = &reached;
    options.stdin_for_not_taken = &not_taken;
    options.stdin_for_undecided = &undecided;
    load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str("#if false { #import \"Mod\"; }\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!reached);
    CHECK(not_taken);
    CHECK(!undecided);
    diag_free(&d);
    arena_free(&a);
}

// Issue #151: Preload (spec 2.13, 2.14). Every program imports the module
// Preload without an #import: the loader reads its module.rig right after
// the main file, so it's file 1, and places it first in load order, before
// the main file, so its declarations win a clash. Each test makes its own
// places (test_places) and writes a Preload there, unless it says
// otherwise; the tests above leave Preload out (Load_Options.no_preload),
// but import_finds_basic_with_rigs_own_places, which loads with rig's own
// places and finds Preload as file 1.

// Places for a test of Preload, made under dir, with a Preload holding
// `text` in the first; none when text is null.
static Module_Places preload_places(Arena *a, String dir, const char *text) {
    Module_Places places = test_places(a, dir);
    if (text) write_module(a, places.places[0], "Preload", text);
    return places;
}

TEST(preload_comes_first_in_load_order) {
    // The main file is file 0, Preload file 1, then the files the main file
    // loads and imports, in the order they're met: the reading order. In
    // load order Preload comes first, then the main file and the rest, so
    // its global comes before the main file's, and its top-level #run runs
    // before the main file's.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_comes_first_in_load_order");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n#run {}\n");
    write_source(&a, dir, "b.rig", "b :: () {}\n");
    write_module(&a, places.places[0], "Alpha", "alpha :: () {}\n");
    Ast_File *tree = load_main_importing(
        &a, &d, dir, "mained :: 0;\n#run {}\n#load \"b.rig\";\n#import \"Alpha\";\nmain :: () {}\n", &places, true);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(tree->load_failure.count, 0);
    const char *read[4] = {
        in_directory(&a, dir, "main.rig"),
        module_file(&a, places.places[0], "Preload", "module.rig"),
        in_directory(&a, dir, "b.rig"),
        module_file(&a, places.places[0], "Alpha", "module.rig"),
    };
    const s32 order[4] = {1, 0, 2, 3};
    CHECK_EQ(d.files.count, 4);
    CHECK_EQ(tree->order.count, 4);
    if (d.files.count == 4 && tree->order.count == 4) {
        for (s64 i = 0; i < 4; i++) {
            CHECK_STR(d.files[i].path, read[i]);
            CHECK_EQ(d.files[i].order, order[i]);
            CHECK_EQ(tree->order[i], order[i]);
        }
        CHECK(d.files[1].in_module);
    }
    CHECK_EQ(tree->globals.count, 2);
    if (tree->globals.count == 2) {
        CHECK_STR(((Ast_Const *)tree->globals[0])->name, "preloaded");
        CHECK_EQ(tree->globals[0]->pos.file, 1);
        CHECK_STR(((Ast_Const *)tree->globals[1])->name, "mained");
        CHECK_EQ(tree->globals[1]->pos.file, 0);
    }
    CHECK_EQ(tree->runs.count, 2);
    if (tree->runs.count == 2) {
        CHECK_EQ(tree->runs[0]->pos.file, 1);
        CHECK_EQ(tree->runs[1]->pos.file, 0);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(preload_wins_a_clash) {
    // A name the program declares that Preload declares too is Preload's,
    // which comes first in load order: the error is at the program's
    // declaration, naming Preload's.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_wins_a_clash");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n");
    Ast_File *tree = load_main_importing(&a, &d, dir, "preloaded :: 2;\nmain :: () {}\n", &places, true);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!check(tree, &a, &d));
    String expected = string_printf(&a, "1:1: 'preloaded' is already declared at %s:1:1\n",
                                    module_file(&a, places.places[0], "Preload", "module.rig"));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) CHECK_EQ(d.messages[0].pos.file, 0);
    diag_free(&d);
    arena_free(&a);
}

TEST(the_decider_sees_preloads_public_names) {
    // Preload's public names are every file's, without an #import (spec
    // 2.14): its shown, declared in a top-level #if, is one a condition
    // can't name. Its #scope_module hid is Preload's alone, an unknown
    // identifier in the program. Each alone, as a failed #if hides the
    // unknown names after it.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "the_decider_sees_preloads_public_names");
    Module_Places places = preload_places(&a, dir,
                                          "#if OS == .WINDOWS { shown :: 1; } else { shown :: 2; }\n"
                                          "#scope_module\n"
                                          "#if OS == .WINDOWS { hid :: 1; } else { hid :: 2; }\n");
    const char *texts[2] = {"#if shown > 0 { X :: 1; }\nmain :: () {}\n", "#if hid > 0 { Y :: 1; }\nmain :: () {}\n"};
    const char *said[2] = {"1:5: 'shown' is declared in a top-level #if, so it can't decide another top-level #if\n",
                           "1:5: unknown identifier 'hid'\n"};
    for (s64 i = 0; i < 2; i++) {
        Diagnostics d = {};
        Ast_File *tree = load_main_importing(&a, &d, dir, texts[i], &places, true);
        check(tree, &a, &d);
        diag_sort(&d);
        CHECK_STR(messages(&a, &d), said[i]);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(preload_wins_a_clash_with_the_files_it_loads) {
    // The files Preload reaches, by a #load or by a taken #if's, come before
    // the main file in load order too: Preload's walk ends before the main
    // file is placed. So a name the main file declares that one of them
    // declares is theirs, the error at the main file's declaration. Read,
    // they're files 2 and 3, after the main file and Preload; in load order,
    // Preload, its two files, then the main file.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_wins_a_clash_with_the_files_it_loads");
    Module_Places places =
        preload_places(&a, dir, "#load \"more.rig\";\n#if true { #load \"branch.rig\"; }\npreloaded :: 1;\n");
    String more = str(module_file(&a, places.places[0], "Preload", "more.rig"));
    String branch = str(module_file(&a, places.places[0], "Preload", "branch.rig"));
    CHECK(os_write_file(more, str("loaded :: 1;\n")));
    CHECK(os_write_file(branch, str("branched :: 1;\n")));
    Ast_File *tree = load_main_importing(&a, &d, dir, "loaded :: 2;\nbranched :: 2;\nmain :: () {}\n", &places, true);
    CHECK_STR(messages(&a, &d), "");
    const s32 order[4] = {3, 0, 1, 2};
    CHECK_EQ(d.files.count, 4);
    if (d.files.count == 4) {
        CHECK_STR(d.files[2].path, string_cstr(&a, more));
        CHECK_STR(d.files[3].path, string_cstr(&a, branch));
        for (s64 i = 0; i < 4; i++) CHECK_EQ(d.files[i].order, order[i]);
    }
    CHECK(!check(tree, &a, &d));
    String expected = string_printf(&a,
                                    "1:1: 'loaded' is already declared at " STR_FMT ":1:1\n"
                                    "2:1: 'branched' is already declared at " STR_FMT ":1:1\n",
                                    STR_ARG(more), STR_ARG(branch));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 2);
    for (s64 i = 0; i < d.messages.count; i++) CHECK_EQ(d.messages[i].pos.file, 0);
    diag_free(&d);
    arena_free(&a);
}

// The procedure the call `call`, a direct one, calls: what the checker
// found its callee to be.
static Ast_Proc *called(Ast *call) {
    RIG_ASSERT(call->kind == AST_CALL);
    return ((Ast_Call *)call)->proc;
}

TEST(the_program_keeps_its_names_against_a_module) {
    // Issue #252, spec 4.6, replacing #230's rule: a name both the program
    // and a module declare is no error, whichever comes first in load
    // order: the main file's widget comes before Alpha's, deep.rig's gadget
    // (main.rig #loads near.rig, which #loads it) after. The program's own
    // takes precedence in the program's files, main's calls finding them,
    // and Alpha's own use_both still calls Alpha's.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "the_program_keeps_its_names_against_a_module");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Alpha",
                 "widget :: (x: int) -> int { return x; }\n"
                 "gadget :: (x: int) -> int { return x; }\n"
                 "use_both :: () -> int { return widget(1) + gadget(2); }\n");
    write_source(&a, dir, "near.rig", "#load \"deep.rig\";\n");
    write_source(&a, dir, "deep.rig", "gadget :: (x: int) -> int { return x; }\n");
    Ast_File *tree = load_main_importing(&a, &d, dir,
                                         "widget :: (x: int) -> int { return x; }\n"
                                         "#import \"Alpha\";\n"
                                         "#load \"near.rig\";\n"
                                         "main :: () { w := widget(3); g := gadget(4); n := use_both(); }\n",
                                         &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK(check(tree, &a, &d));
    CHECK_STR(messages(&a, &d), "");
    s32 alpha = tree->scopes.count > 1 ? tree->scopes[1].module_file : -1;
    Ast_Proc *main_proc = nullptr;
    Ast_Proc *use_both = nullptr;
    for (s64 i = 0; i < tree->procs.count; i++) {
        if (string_eq(tree->procs[i]->name, str("main"))) main_proc = tree->procs[i];
        if (string_eq(tree->procs[i]->name, str("use_both"))) use_both = tree->procs[i];
    }
    // A body of another shape is a failure too, not a test of nothing.
    CHECK(main_proc && use_both);
    if (main_proc && use_both) {
        CHECK_EQ(main_proc->body->statements.count, 3);
        CHECK_EQ(use_both->body->statements.count, 1);
    }
    if (main_proc && use_both && main_proc->body->statements.count == 3 && use_both->body->statements.count == 1) {
        Ast_Proc *widget = called(((Ast_Var *)main_proc->body->statements[0])->value);
        Ast_Proc *gadget = called(((Ast_Var *)main_proc->body->statements[1])->value);
        CHECK(widget && widget->pos.file == 0);
        CHECK(gadget && string_eq(d.files[gadget->pos.file].path, str(in_directory(&a, dir, "deep.rig"))));
        // return widget(1) + gadget(2);
        Ast_Return *ret = (Ast_Return *)use_both->body->statements[0];
        Ast_Binary *sum = (Ast_Binary *)ret->values[0];
        CHECK(called(sum->left)->pos.file == alpha);
        CHECK(called(sum->right)->pos.file == alpha);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(a_module_keeps_an_operator_against_the_program) {
    // Issue #230, spec 7.13: an operator both the program and a module
    // declare is said at the program's, naming the module's, which serves
    // on, so the module's code means what it says, operators being in no
    // scope, though the main file's come first in load order: the same
    // types (+), the module's #symmetric serving the program's (*), and the
    // program's #symmetric serving the module's (&), each message said from
    // the program's side. Vecs's own uses of the three choose its own,
    // quietly, and the program's are refused, the module's not.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "a_module_keeps_an_operator_against_the_program");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Vecs",
                 "V :: struct { x: int; }\n"
                 "operator + :: (a: V, b: V) -> V { return V.{a.x + b.x}; }\n"
                 "operator * :: (a: V, b: int) -> V #symmetric { return V.{a.x * b}; }\n"
                 "operator & :: (a: V, b: int) -> V { return V.{a.x & b}; }\n"
                 "twice :: (v: V) -> V { return v + v; }\n"
                 "scaled :: (v: V) -> V { return 2 * v; }\n"
                 "masked :: (v: V) -> V { return v & 1; }\n");
    Ast_File *tree = load_main_importing(&a, &d, dir,
                                         "#import \"Vecs\";\n"
                                         "operator + :: (a: V, b: V) -> V { return V.{a.x * b.x}; }\n"
                                         "operator * :: (a: int, b: V) -> V { return V.{a * b.x}; }\n"
                                         "operator & :: (a: int, b: V) -> V #symmetric { return V.{a & b.x}; }\n"
                                         "main :: () { w := masked(scaled(twice(V.{3}))); }\n",
                                         &places);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!check(tree, &a, &d));
    diag_sort(&d);
    const char *vecs = module_file(&a, places.places[0], "Vecs", "module.rig");
    String expected = string_printf(
        &a,
        "2:1: 'operator+(V, V)' is already declared at %s:2:1\n"
        "3:1: 'operator*(int, V)' is already served by 'operator*(V, int)', #symmetric, at %s:3:1\n"
        "4:1: 'operator&(int, V)' is #symmetric, so it serves 'operator&(V, int)', already declared at %s:4:1\n",
        vecs, vecs, vecs);
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 3);
    for (s64 i = 0; i < d.messages.count; i++) CHECK_EQ(d.messages[i].pos.file, 0);
    s64 operators = 0;
    for (s64 i = 0; i < tree->procs.count; i++) {
        Ast_Proc *proc = tree->procs[i];
        if (proc->op == TOKEN_EOF) continue;
        operators++;
        CHECK_EQ(proc->refused, !d.files[proc->pos.file].in_module);
    }
    CHECK_EQ(operators, 6);
    diag_free(&d);
    arena_free(&a);
}

TEST(preload_and_the_main_file_load_an_unreadable_file) {
    // A file that both Preload and the main file load, there but unreadable
    // (a directory), is reported once, at its first #load in reading order,
    // not load order: Preload comes first in load order, but its module.rig
    // is read after the main file, whose #load is met first.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_and_the_main_file_load_an_unreadable_file");
    Module_Places places = preload_places(&a, dir, "#load \"x.rig\";\npreloaded :: 1;\n");
    String x = str(module_file(&a, places.places[0], "Preload", "x.rig"));
    CHECK(os_make_directory(x));
    String text = string_printf(&a, "#load \"%s\";\nmain :: () {}\n",
                                absolute_in_a_string(&a, dir, "first/Preload/x.rig"));
    load_main_importing(&a, &d, dir, string_cstr(&a, text), &places, true);
    CHECK_EQ(d.files.count, 2);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) check_cannot_read(&a, &d.messages[0], 0, 1, 7, x);
    diag_free(&d);
    arena_free(&a);
}

TEST(preload_imported_or_loaded_again_reads_nothing_more) {
    // Preload is a module as any other: an #import of it, or a #load of its
    // module.rig by its path, finds the file read already.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_imported_or_loaded_again_reads_nothing_more");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n");
    String text = string_printf(&a, "#import \"Preload\";\n#load \"%s\";\nmain :: () {}\n",
                                absolute_in_a_string(&a, dir, "first/Preload/module.rig"));
    Ast_File *tree = load_main_importing(&a, &d, dir, string_cstr(&a, text), &places, true);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    CHECK_EQ(tree->loads.count, 2);
    for (s64 k = 0; k < tree->loads.count; k++) CHECK_EQ(tree->loads[k]->file, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(preload_before_a_workspaces_further_files) {
    // A workspace's further files come after Preload, in reading order and
    // in load order: main, Preload, x.rig are read, and Preload, main, x.rig
    // their load order. Preload's module.rig and the main file among them
    // add nothing.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_before_a_workspaces_further_files");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n");
    write_source(&a, dir, "main.rig", "main :: () {}\n");
    write_source(&a, dir, "x.rig", "x :: () {}\n");
    String path = str(in_directory(&a, dir, "main.rig"));
    String preload = str(module_file(&a, places.places[0], "Preload", "module.rig"));
    Load_Options options = {};
    options.modules = &places;
    String more[3] = {str(in_directory(&a, dir, "x.rig")), preload, path};
    for (s64 i = 0; i < 3; i++) {
        String file_text = {};
        CHECK(os_read_file(&a, more[i], &file_text));
        array_add(&options.more_files, more[i]);
        array_add(&options.more_texts, file_text);
    }
    Ast_File *tree = load_program(&a, &d, path, str("main :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    const char *read[3] = {string_cstr(&a, path), string_cstr(&a, preload), in_directory(&a, dir, "x.rig")};
    const s32 order[3] = {1, 0, 2};
    CHECK_EQ(d.files.count, 3);
    CHECK_EQ(tree->order.count, 3);
    if (d.files.count == 3 && tree->order.count == 3) {
        for (s64 i = 0; i < 3; i++) {
            CHECK_STR(d.files[i].path, read[i]);
            CHECK_EQ(d.files[i].order, order[i]);
            CHECK_EQ(tree->order[i], order[i]);
        }
    }
    array_free(&options.more_files);
    array_free(&options.more_texts);
    diag_free(&d);
    arena_free(&a);
}

TEST(preload_as_the_main_file) {
    // rig check modules/Preload/module.rig checks Preload's own file, which
    // is then the program's Preload too: read once, a module's. It's known
    // by its identity, so a relative path names it as the absolute path the
    // loader finds does.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_as_the_main_file");
    const char *text = "preloaded :: 1;\n";
    Module_Places places = preload_places(&a, dir, text);
    Load_Options options = {};
    options.modules = &places;
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "first/Preload/module.rig")), str(text), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(tree->load_failure.count, 0);
    CHECK_EQ(d.files.count, 1);
    if (d.files.count == 1) CHECK(d.files[0].in_module);
    diag_free(&d);
    arena_free(&a);
}

TEST(preload_given_with_its_text) {
    // rig check --stdin-for Preload's module.rig, as an editor checks it
    // unsaved, by a relative path: its text is the one given, which every
    // program reaches, and it's named by its absolute path, as on disk, not
    // by the relative one it was given by.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "preload_given_with_its_text");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n");
    write_source(&a, dir, "main.rig", "main :: () { given(); }\n");
    bool reached = false;
    Load_Options options = {};
    options.modules = &places;
    options.stdin_for = str(in_directory(&a, dir, "first/Preload/module.rig"));
    options.stdin_text = str("given :: () {}\n");
    options.stdin_for_reached = &reached;
    Ast_File *tree =
        load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str("main :: () { given(); }\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(reached);
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK_STR(d.files[1].text, "given :: () {}\n");
        CHECK_STR(d.files[1].path, module_file(&a, places.places[0], "Preload", "module.rig"));
    }
    CHECK(check(tree, &a, &d));
    CHECK_STR(messages(&a, &d), "");
    diag_free(&d);
    arena_free(&a);
}

TEST(load_overlay_preload) {
    // Preload's module.rig given among an editor's unsaved files, by a
    // relative path, as preload_given_with_its_text gives it with
    // --stdin-for: its text is the one given, with one more procedure,
    // which main calls, and it's named by its absolute path.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "load_overlay_preload");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n");
    const char *given = "preloaded :: 1;\ngiven :: () {}\n";
    Load_Options options = {};
    options.modules = &places;
    array_add(&options.overlay_paths, str(in_directory(&a, dir, "first/Preload/module.rig")));
    array_add(&options.overlay_texts, str(given));
    Ast_File *tree =
        load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str("main :: () { given(); }\n"), &options);
    array_free(&options.overlay_paths);
    array_free(&options.overlay_texts);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK_STR(d.files[1].text, given);
        CHECK_STR(d.files[1].path, module_file(&a, places.places[0], "Preload", "module.rig"));
    }
    CHECK(check(tree, &a, &d));
    CHECK_STR(messages(&a, &d), "");
    diag_free(&d);
    arena_free(&a);
}

TEST(missing_preload_stops_the_loading) {
    // Places with no Preload: the loading stops before anything is parsed,
    // the tree saying why (Ast_File.load_failure), and nothing reported, so
    // the main file's syntax error and its #load of a file that isn't there
    // aren't said; and with only the main file registered, a workspace's
    // further file not added. The --stdin-for answers are still set, as at
    // the end of any loading: the main file, given with its text, was
    // reached, and neither left in a branch not taken nor undecided (each
    // flag starts as the opposite, to show it was set).
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "missing_preload_stops_the_loading");
    Module_Places places = preload_places(&a, dir, nullptr);
    const char *text = "#load \"nope.rig\";\nmain :: () { x }\n";
    write_source(&a, dir, "main.rig", text);
    write_source(&a, dir, "x.rig", "x :: () {}\n");
    String path = str(in_directory(&a, dir, "main.rig"));
    bool reached = false, not_taken = true, undecided = true;
    Load_Options options = {};
    options.modules = &places;
    array_add(&options.more_files, str(in_directory(&a, dir, "x.rig")));
    array_add(&options.more_texts, str("x :: () {}\n"));
    options.stdin_for = path;
    options.stdin_text = str(text);
    options.stdin_for_reached = &reached;
    options.stdin_for_not_taken = &not_taken;
    options.stdin_for_undecided = &undecided;
    Ast_File *tree = load_program(&a, &d, path, str(text), &options);
    String expected = string_printf(&a, "there's no module 'Preload' (looked in " STR_FMT " and " STR_FMT ")",
                                    STR_ARG(places.places[0]), STR_ARG(places.places[1]));
    CHECK_STR(tree->load_failure, string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 0);
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(tree->procs.count, 0);
    CHECK_EQ(tree->loads.count, 0);
    CHECK(reached);
    CHECK(!not_taken);
    CHECK(!undecided);
    array_free(&options.more_files);
    array_free(&options.more_texts);
    diag_free(&d);
    arena_free(&a);
}

TEST(unreadable_preload_stops_the_loading) {
    // A Preload module.rig that is there but can't be read, a directory:
    // the loading stops, the tree saying why, in the main file's words.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "unreadable_preload_stops_the_loading");
    Module_Places places = preload_places(&a, dir, nullptr);
    CHECK(os_make_directory(str(in_directory(&a, dir, "first/Preload"))));
    CHECK(os_make_directory(str(in_directory(&a, dir, "first/Preload/module.rig"))));
    Ast_File *tree = load_main_importing(&a, &d, dir, "main :: () {}\n", &places, true);
    String start = string_printf(&a, "cannot read '%s': ", module_file(&a, places.places[0], "Preload", "module.rig"));
    CHECK(tree->load_failure.count > start.count);
    if (tree->load_failure.count > start.count) {
        CHECK_STR(string_slice(tree->load_failure, 0, start.count), string_cstr(&a, start));
    }
    CHECK_EQ(d.messages.count, 0);
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(no_preload_loads_without_it) {
    // Load_Options.no_preload leaves Preload out: places with none are no
    // failure, and the program is its main file alone.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "no_preload_loads_without_it");
    Module_Places places = preload_places(&a, dir, nullptr);
    write_source(&a, dir, "main.rig", "main :: () {}\n");
    Load_Options options = {};
    options.modules = &places;
    options.no_preload = true;
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "main.rig")), str("main :: () {}\n"), &options);
    CHECK_EQ(tree->load_failure.count, 0);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

// Issue #252: a program's project (spec 10.1), the directory of the nearest
// rig.lock above its main file, or its own directory; the lock's first
// lines; where #import finds a module, the project's places first
// (module_find); and the scope each file is in (Ast_File.scopes,
// file_scope, Ast_Load.imports).

// dir/name made absolute, with the host's separators, as Project and
// module_find name directories and files.
static const char *absolute_in(Arena *a, String dir, const char *name) {
    return in_current_directory(a, str(in_directory(a, dir, name)));
}

// Makes each of the `count` directories `names` under dir, in order, so a
// directory's parent comes before it.
static void make_directories(Arena *a, String dir, const char *const *names, s64 count) {
    for (s64 i = 0; i < count; i++) CHECK(os_make_directory(str(in_directory(a, dir, names[i]))));
}

// make_directories with the names written in place: MAKE_DIRECTORIES(&a,
// dir, "p", "p/a").
#define MAKE_DIRECTORIES(a, dir, ...)                                                   \
    do {                                                                                \
        const char *const names_[] = {__VA_ARGS__};                                     \
        make_directories((a), (dir), names_, (s64)(sizeof names_ / sizeof names_[0])); \
    } while (0)

TEST(project_is_the_nearest_lock) {
    // p/rig.lock is two directories above p/a/b/main.rig, whose project is
    // p, the lock read, however the main file's path is spelled: with ".."
    // and ".", or absolute.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "project_is_the_nearest_lock");
    MAKE_DIRECTORIES(&a, dir, "p", "p/a", "p/a/b");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\n");
    write_source(&a, dir, "p/a/b/main.rig", "main :: () {}\n");
    const char *paths[] = {
        in_directory(&a, dir, "p/a/b/main.rig"),
        in_directory(&a, dir, "p/a/./b/../b/main.rig"),
        absolute_in(&a, dir, "p/a/b/main.rig"),
    };
    for (const char *path : paths) {
        Project project = {};
        String why = {};
        CHECK(project_find(&a, str(path), &project, &why));
        CHECK_STR(why, "");
        CHECK_STR(project.directory, absolute_in(&a, dir, "p"));
        CHECK_STR(project.lock_path, absolute_in(&a, dir, "p/rig.lock"));
        CHECK_EQ(project.own_module.count, 0);
    }
    arena_free(&a);
}

TEST(project_without_a_lock_is_the_files_directory) {
    // No lock above q/x/main.rig, which isn't there, nor is q/x/y: its
    // project is its own directory, with no lock. A directory named
    // rig.lock is no lock. The walk ends at the root, which a file there
    // has for its project (no rig.lock is at the root of the system that
    // runs the tests).
    Arena a = arena_make();
    String dir = load_test_directory(&a, "project_without_a_lock_is_the_files_directory");
    MAKE_DIRECTORIES(&a, dir, "q", "q/x", "q/x/rig.lock");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "q/x/main.rig")), &project, &why));
    CHECK_STR(why, "");
    CHECK_STR(project.directory, absolute_in(&a, dir, "q/x"));
    CHECK_EQ(project.lock_path.count, 0);
    CHECK_EQ(project.own_module.count, 0);

    project = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "q/x/y/main.rig")), &project, &why));
    CHECK_STR(project.directory, absolute_in(&a, dir, "q/x/y"));

    String root = path_absolute(&a, os_current_directory(&a), str("/"), HOST_IS_WINDOWS);
    project = {};
    CHECK(project_find(&a, string_printf(&a, STR_FMT "no-such-file.rig", STR_ARG(root)), &project, &why));
    CHECK_STR(project.directory, string_cstr(&a, root));
    CHECK_EQ(project.lock_path.count, 0);
    arena_free(&a);
}

// A checksum as a lock writes one: sha256- and 64 lowercase hex digits,
// here 32 times the two of `pair`.
#define LOCK_SUM(pair)                                                                                     \
    "sha256-" pair pair pair pair pair pair pair pair pair pair pair pair pair pair pair pair pair pair pair \
        pair pair pair pair pair pair pair pair pair pair pair pair pair

TEST(project_lock_module_line) {
    // Comments and blank lines before the format, then the module line,
    // then a dependency's. A lock with \r\n line breaks and tabs between its
    // words reads the same.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "project_lock_module_line");
    MAKE_DIRECTORIES(&a, dir, "p");
    write_source(&a, dir, "p/rig.lock", "# c\n\nrig.lock 1\nmodule shapes\njson https://x v1 " LOCK_SUM("0f") "\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_STR(why, "");
    CHECK_STR(project.own_module, "shapes");
    CHECK_EQ(project.dependencies.count, 1);

    project = {};
    CHECK(project_read_lock(&a, str("LOCK"), str("  # c\r\n\t\r\nrig.lock\t1\r\n  module \t shapes  \r\n"), &project,
                            &why));
    CHECK_STR(project.own_module, "shapes");
    // A dependency's line right after the format: the lock names no module
    // of its own.
    project = {};
    CHECK(project_read_lock(&a, str("LOCK"), str("rig.lock 1\njson https://x v1 " LOCK_SUM("0f") "\n"), &project,
                            &why));
    CHECK_EQ(project.own_module.count, 0);

    // A UTF-8 byte order mark before it all, which some Windows editors
    // write, is skipped, as before a source file's text.
    project = {};
    write_source(&a, dir, "p/rig.lock", "\xEF\xBB\xBFrig.lock 1\nmodule shapes\n");
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_STR(why, "");
    CHECK_STR(project.own_module, "shapes");
    arena_free(&a);
}

// One lock of project_lock_mistakes: its text, and what's said of it.
struct Lock_Case {
    const char *text;
    const char *why;
};

TEST(project_lock_mistakes) {
    // Each lock that isn't right says why, at its line, LOCK being the path
    // it was read from; and a project whose lock isn't right stops the
    // loading before anything is parsed, the tree saying why with the
    // lock's absolute path, nothing reported in d.
    Arena a = arena_make();
    const Lock_Case cases[] = {
        {"", "LOCK:1: expected 'rig.lock 1', the lock file's format"},
        {"# only a comment\n\n", "LOCK:1: expected 'rig.lock 1', the lock file's format"},
        {"rig.lock 2", "LOCK:1: rig.lock format 2 isn't one this rig reads; it reads 1"},
        {"\n# format\nrig.lock 01\n", "LOCK:3: rig.lock format 01 isn't one this rig reads; it reads 1"},
        {"rig.lock\n", "LOCK:1: expected 'rig.lock 1', the lock file's format"},
        {"rig.lock 1 2\n", "LOCK:1: expected 'rig.lock 1', the lock file's format"},
        {"module shapes\nrig.lock 1\n", "LOCK:1: expected 'rig.lock 1', the lock file's format"},
        {"rig.lock 1\nmodule", "LOCK:2: expected 'module NAME'"},
        {"rig.lock 1\nmodule a b\n", "LOCK:2: expected 'module NAME'"},
        {"rig.lock 1\nmodule x-y", "LOCK:2: 'x-y' isn't a module's name"},
        {"rig.lock 1\n\nmodule 9lives\n", "LOCK:3: '9lives' isn't a module's name"},
        {"rig.lock 1\nmodule program\n", "LOCK:2: 'program' isn't a module's name: it names the program's own scope"},
        {"rig.lock 1\nmodule Preload\n",
         "LOCK:2: 'Preload' isn't a name for the project's own module: Preload is always rig's"},
    };
    for (const Lock_Case &c : cases) {
        Project project = {};
        String why = {};
        CHECK(!project_read_lock(&a, str("LOCK"), str(c.text), &project, &why));
        CHECK_STR(why, c.why);
    }

    String dir = load_test_directory(&a, "project_lock_mistakes");
    write_source(&a, dir, "rig.lock", "rig.lock 2\n");
    Diagnostics d = {};
    String path = str(in_directory(&a, dir, "main.rig"));
    Ast_File *tree = load_program(&a, &d, path, str("#load \"nope.rig\";\nmain :: () { x }\n"));
    String expected = string_printf(&a, "%s:1: rig.lock format 2 isn't one this rig reads; it reads 1",
                                    absolute_in(&a, dir, "rig.lock"));
    CHECK_STR(tree->load_failure, string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 0);
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(tree->procs.count, 0);
    diag_free(&d);
    arena_free(&a);
}

// Issue #253: the lock's dependency lines (spec 10.9), NAME URL TAG
// CHECKSUM, then `via` and the names that need it, which project_read_lock
// reads into Project.dependencies; and module_find's third place, the
// cache's tree of a locked module.

// Checks that `dependency` has these fields; `via` the names, comma
// separated, "" for none.
static void check_dependency(Arena *a, const Lock_Dependency &dependency, const char *name, const char *url,
                             const char *tag, const char *checksum, const char *via, s64 line) {
    CHECK_STR(dependency.name, name);
    CHECK_STR(dependency.url, url);
    CHECK_STR(dependency.tag, tag);
    CHECK_STR(dependency.checksum, checksum);
    String names = string_printf(a, "");
    for (s64 i = 0; i < dependency.via.count; i++) {
        names = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(names), i ? "," : "", STR_ARG(dependency.via.data[i]));
    }
    CHECK_STR(names, via);
    CHECK_EQ(dependency.line, line);
}

TEST(lock_dependency_lines) {
    // Two dependencies after the module line, each with its fields as
    // written and its line; the second needed by json and app2 (via), which
    // the lock needn't name: a via name that names no direct line is read,
    // and grants nothing (spec 2.14, module_find_via_rules).
    Arena a = arena_make();
    const char *json = "https://github.com/WoozChucky/rig-json";
    Project project = {};
    String why = {};
    CHECK(project_read_lock(&a, str("LOCK"),
                            str("rig.lock 1\nmodule app\n"
                                "json https://github.com/WoozChucky/rig-json v0.1.0 " LOCK_SUM("0f") "\n"
                                "utf8 file://../mirror/rig-utf8 release/1.2 " LOCK_SUM("a5") " via json,app2\n"),
                            &project, &why));
    CHECK_STR(why, "");
    CHECK_STR(project.own_module, "app");
    CHECK_EQ(project.dependencies.count, 2);
    if (project.dependencies.count == 2) {
        check_dependency(&a, project.dependencies.data[0], "json", json, "v0.1.0", LOCK_SUM("0f"), "", 3);
        check_dependency(&a, project.dependencies.data[1], "utf8", "file://../mirror/rig-utf8", "release/1.2",
                         LOCK_SUM("a5"), "json,app2", 4);
    }

    // The same, with a byte order mark, \r\n line breaks, runs of tabs and
    // spaces between the words, trailing spaces, and a comment and a blank
    // line between the dependencies; and out of order, as a hand edit or a
    // merge may leave them, read as they are (rig get writes them sorted).
    project = {};
    CHECK(project_read_lock(&a, str("LOCK"),
                            str("\xEF\xBB\xBFrig.lock 1\r\n"
                                "utf8\t file://../mirror/rig-utf8  release/1.2\t\t" LOCK_SUM("a5")
                                "  via  json,app2 \r\n"
                                "# json, below\r\n\r\n"
                                "json  https://github.com/WoozChucky/rig-json  v0.1.0  " LOCK_SUM("0f") "\r\n"),
                            &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.own_module.count, 0);
    CHECK_EQ(project.dependencies.count, 2);
    if (project.dependencies.count == 2) {
        check_dependency(&a, project.dependencies.data[0], "utf8", "file://../mirror/rig-utf8", "release/1.2",
                         LOCK_SUM("a5"), "json,app2", 2);
        check_dependency(&a, project.dependencies.data[1], "json", json, "v0.1.0", LOCK_SUM("0f"), "", 5);
    }

    // A library may be named module, as rig get names one fetched from a
    // URL ending in rig-module: a line of four words, or six with via, its
    // second a URL, is a dependency's whatever its first word, so right
    // after the format it's no module line, and after another dependency
    // it's no misplaced one.
    project = {};
    CHECK(project_read_lock(&a, str("LOCK"), str("rig.lock 1\nmodule file://m/rig-module v1 " LOCK_SUM("0f") "\n"),
                            &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.own_module.count, 0);
    CHECK_EQ(project.dependencies.count, 1);
    if (project.dependencies.count == 1) {
        check_dependency(&a, project.dependencies.data[0], "module", "file://m/rig-module", "v1", LOCK_SUM("0f"), "",
                         2);
    }
    project = {};
    CHECK(project_read_lock(&a, str("LOCK"),
                            str("rig.lock 1\nmodule app\njson https://x v1 " LOCK_SUM("0f") "\n"
                                "module https://x/rig-module v1 " LOCK_SUM("a5") " via json\n"),
                            &project, &why));
    CHECK_STR(why, "");
    CHECK_STR(project.own_module, "app");
    CHECK_EQ(project.dependencies.count, 2);
    if (project.dependencies.count == 2) {
        check_dependency(&a, project.dependencies.data[1], "module", "https://x/rig-module", "v1", LOCK_SUM("a5"),
                         "json", 4);
    }

    // A lock with no dependency lines has none.
    project = {};
    CHECK(project_read_lock(&a, str("LOCK"), str("rig.lock 1\nmodule app\n"), &project, &why));
    CHECK_EQ(project.dependencies.count, 0);
    arena_free(&a);
}

TEST(lock_gitea_marker) {
    // Issue #254: `gitea` after a line's URL marks a Gitea or Forgejo
    // server's (spec 10.9). A line has it when its third word is gitea and
    // its fifth a checksum; otherwise its third word is its tag, so a tag
    // named gitea still reads.
    Arena a = arena_make();
    Project project = {};
    String why = {};
    CHECK(project_read_lock(&a, str("LOCK"),
                            str("rig.lock 1\n"
                                "x https://h/o/r gitea v1 " LOCK_SUM("0f") "\n"
                                "y https://h/o/y gitea " LOCK_SUM("a5") "\n"
                                "z https://h/o/z gitea v1 " LOCK_SUM("5a") " via x\n"
                                "w https://h/o/w v1 " LOCK_SUM("f0") "\n"),
                            &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.dependencies.count, 4);
    if (project.dependencies.count == 4) {
        check_dependency(&a, project.dependencies.data[0], "x", "https://h/o/r", "v1", LOCK_SUM("0f"), "", 2);
        CHECK(project.dependencies.data[0].gitea);
        check_dependency(&a, project.dependencies.data[1], "y", "https://h/o/y", "gitea", LOCK_SUM("a5"), "", 3);
        CHECK(!project.dependencies.data[1].gitea);
        check_dependency(&a, project.dependencies.data[2], "z", "https://h/o/z", "v1", LOCK_SUM("5a"), "x", 4);
        CHECK(project.dependencies.data[2].gitea);
        CHECK(!project.dependencies.data[3].gitea);
    }
    // A library named module, with the marker, is a dependency's line
    // right after the format line too.
    project = {};
    CHECK(project_read_lock(&a, str("LOCK"), str("rig.lock 1\nmodule https://h/o/m gitea v1 " LOCK_SUM("0f") "\n"),
                            &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.own_module.count, 0);
    CHECK_EQ(project.dependencies.count, 1);

    // The marker is a Gitea server's, never a directory's.
    const Lock_Case cases[] = {
        {"rig.lock 1\nx file://m gitea v1 " LOCK_SUM("0f") "\n",
         "LOCK:2: 'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one"},
        // A tag named gitea, then a word that isn't via: too many words.
        {"rig.lock 1\nx https://h/o/r gitea " LOCK_SUM("0f") " extra\n",
         "LOCK:2: expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json "
         "v0.1.0 sha256-\xE2\x80\xA6'"},
        // The marker and via with no list, or a word too many.
        {"rig.lock 1\nx https://h/o/r gitea v1 " LOCK_SUM("0f") " via\n",
         "LOCK:2: expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json "
         "v0.1.0 sha256-\xE2\x80\xA6'"},
        {"rig.lock 1\nx https://h/o/r gitea v1 " LOCK_SUM("0f") " via y z\n",
         "LOCK:2: expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json "
         "v0.1.0 sha256-\xE2\x80\xA6'"},
    };
    for (const Lock_Case &c : cases) {
        project = {};
        CHECK(!project_read_lock(&a, str("LOCK"), str(c.text), &project, &why));
        CHECK_STR(why, c.why);
    }
    arena_free(&a);
}

TEST(lock_tags) {
    // A tag follows git's rules for a ref's name (spec 10.9), and may hold
    // '/'.
    const char *good[] = {"v0.1.0", "release/1.0", "1", "v1.0-rc.1", "a.b", "a@b", "x.lockfile", "\xC3\xA9t\xC3\xA9"};
    for (const char *tag : good) CHECK(lock_tag_is_valid(str(tag)));
    const char *bad[] = {
        "", "a..b", "..", "@", "a@{b", "/a", "a/", "a//b", "a/.b", ".a", "a.lock", "a/b.lock/c", "v1.", "a/b.",
        "a~b", "a^b", "a:b", "a?b", "a*b", "a[b", "a\\b", "a\x01" "b", "a\x7f" "b", "a b",
    };
    for (const char *tag : bad) {
        if (lock_tag_is_valid(str(tag))) test_fail(__FILE__, __LINE__, tag);
    }
}

TEST(project_lock_dependency_mistakes) {
    // Each dependency line that isn't right says why, at its line; and a
    // module line anywhere but right after the format is one too.
    Arena a = arena_make();
    const char *expected = "expected a dependency, NAME URL TAG CHECKSUM, as in 'json "
                           "https://github.com/WoozChucky/rig-json v0.1.0 sha256-\xE2\x80\xA6'";
#define SUM " " LOCK_SUM("0f")
    struct Dependency_Case {
        const char *line;  // after "rig.lock 1\nmodule shapes\n", so at line 3
        const char *why;   // after "LOCK:3: "
    };
    const Dependency_Case cases[] = {
        {"json a", expected},
        {"json https://x v1", expected},
        {"json https://x v1" SUM " via", expected},
        {"json https://x v1" SUM " from json", expected},
        {"json https://x v1" SUM " via a b", expected},
        {"json https://x v1" SUM " by a", expected},
        {"x-y https://x v1" SUM, "'x-y' isn't a module's name"},
        {"9lives https://x v1" SUM, "'9lives' isn't a module's name"},
        {"program https://x v1" SUM, "'program' isn't a module's name: it names the program's own scope"},
        {"json https://x v1" SUM " via a,x-y", "'x-y' isn't a module's name"},
        {"json https://x v1" SUM " via a,", "via's list 'a,' has an empty name; its names are joined by ','"},
        {"json https://x v1" SUM " via a,,b", "via's list 'a,,b' has an empty name; its names are joined by ','"},
        {"json https://x v1" SUM " via ,a", "via's list ',a' has an empty name; its names are joined by ','"},
        {"json https://x\xff v1" SUM, "the line's URL isn't UTF-8"},
        {"json file://\xc3 v1" SUM, "the line's URL isn't UTF-8"},
        {"json https://x v\xff" SUM, "the line's tag isn't UTF-8"},
        {"Preload https://x v1" SUM, "'Preload' is always rig's, so no dependency can be named so"},
        {"shapes https://x v1" SUM, "'shapes' is the project's own module, so no dependency can be named so"},
        {"json ftp://x v1" SUM, "'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs"},
        {"json http://x v1" SUM, "'http://x' isn't a URL rig fetches from; it takes https:// and file:// URLs"},
        {"json https://x a..b" SUM, "'a..b' isn't a tag's name"},
        {"json https://x v1 sha256-AB",
         "'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"},
        {"json https://x v1 sha256-0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F",
         "'sha256-0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F0F' isn't a checksum; a checksum is "
         "sha256- and 64 lowercase hex digits"},
        {"json https://x v1 md5-0f0f",
         "'md5-0f0f' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"},
        {"json https://x v1 sha256-000000000000000000000000000000000000000000000000000000000000000g",
         "'sha256-000000000000000000000000000000000000000000000000000000000000000g' isn't a checksum; a checksum is "
         "sha256- and 64 lowercase hex digits"},
        {"json https://x v1" SUM "0",
         "'" LOCK_SUM("0f") "0' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"},
        {"module other", "a module line comes right after 'rig.lock 1'"},
    };
#undef SUM
    for (const Dependency_Case &c : cases) {
        String text = string_printf(&a, "rig.lock 1\nmodule shapes\n%s\n", c.line);
        Project project = {};
        String why = {};
        CHECK(!project_read_lock(&a, str("LOCK"), text, &project, &why));
        CHECK_STR(why, string_cstr(&a, string_printf(&a, "LOCK:3: %s", c.why)));
    }

    // Those #252's test had, which were #253's then, and a name twice: at
    // the second, naming the first's line. A line starting with module is
    // a module line unless it has a dependency's shape and its second word
    // starts as a URL does: then it's read as a dependency named module,
    // which may be wrong as any other. A module line with a comment after
    // it, which a lock has no place for, is a module line still.
    const Lock_Case locks[] = {
        {"rig.lock 1\njson a\nmodule x-y\n", "LOCK:2: expected a dependency, NAME URL TAG CHECKSUM, as in 'json "
                                             "https://github.com/WoozChucky/rig-json v0.1.0 sha256-\xE2\x80\xA6'"},
        {"rig.lock 1\njson https://x v1 " LOCK_SUM("0f") "\nmodule shapes\n",
         "LOCK:3: a module line comes right after 'rig.lock 1'"},
        {"rig.lock 1\nmodule a\nmodule b\n", "LOCK:3: a module line comes right after 'rig.lock 1'"},
        {"rig.lock 1\nmodule a\nmodule b c\n", "LOCK:3: a module line comes right after 'rig.lock 1'"},
        {"rig.lock 1\nmodule a b\n", "LOCK:2: expected 'module NAME'"},
        {"rig.lock 1\nmodule a b c\n", "LOCK:2: expected 'module NAME'"},
        {"rig.lock 1\nmodule shapes # mine\n", "LOCK:2: expected 'module NAME'"},
        {"rig.lock 1\nmodule file://m v1 sha256-AB\n",
         "LOCK:2: 'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits"},
        {"rig.lock 1\nmodule https://x v1 " LOCK_SUM("0f") " from json\n", "LOCK:2: expected 'module NAME'"},
        {"rig.lock 1\nmodule module\nmodule https://x v1 " LOCK_SUM("0f") "\n",
         "LOCK:3: 'module' is the project's own module, so no dependency can be named so"},
        {"rig.lock 1\njson https://x v1 " LOCK_SUM("0f") "\n# again\n\njson file://m v2 " LOCK_SUM("a5") "\n",
         "LOCK:5: 'json' is in rig.lock twice; it's first at line 2"},
        // Two names of other case alone, refused on every host, Linux's
        // too, whose names' case counts: Windows would hold rig vendor's
        // two copies as one directory.
        {"rig.lock 1\nlib_2 https://x v1 " LOCK_SUM("0f") "\nLib_2 https://y v1 " LOCK_SUM("a5") "\n",
         "LOCK:3: 'Lib_2' differs from 'lib_2', at line 2, only in case; names in a lock must differ in more, as "
         "Windows holds modules/Lib_2 and modules/lib_2 as one"},
        // One library under two names: its URL and tag another line's, or
        // its files, their checksum another line's.
        {"rig.lock 1\njson file://x v1 " LOCK_SUM("0f") "\nj2 file://x v1 " LOCK_SUM("a5") "\n",
         "LOCK:3: 'j2' is file://x at v1, which is 'json' at line 2; a library has one name in a project"},
        {"rig.lock 1\njson file://x v1 " LOCK_SUM("0f") "\ng2 file://y v1 " LOCK_SUM("0f") "\n",
         "LOCK:3: 'g2' has the files of 'json', at line 2, its checksum the same; a library has one name in a "
         "project"},
    };
    for (const Lock_Case &c : locks) {
        Project project = {};
        String why = {};
        CHECK(!project_read_lock(&a, str("LOCK"), str(c.text), &project, &why));
        CHECK_STR(why, c.why);
    }
    arena_free(&a);
}

TEST(project_lock_that_cannot_be_read) {
    // A lock that is there but can't be read (on Linux, with no permission
    // to; on Windows, held open by another program that shares nothing) is
    // the project's still, the walk ending there, and says so, with the
    // lock's absolute path and the system's reason, at no line. On Linux
    // root reads it all the same, so the check is skipped then.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "project_lock_that_cannot_be_read");
    MAKE_DIRECTORIES(&a, dir, "p");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\n");
    const char *lock = in_directory(&a, dir, "p/rig.lock");
#ifdef _WIN32
    HANDLE holder = CreateFileW(to_wide(&a, str(lock)), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(holder != INVALID_HANDLE_VALUE);
    bool unreadable = holder != INVALID_HANDLE_VALUE;
#else
    CHECK(chmod(lock, 0) == 0);
    bool unreadable = geteuid() != 0;
#endif
    if (unreadable) {
        Project project = {};
        String why = {};
        CHECK(!project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
        String reason = os_error_message(&a);  // the failed read's, still the last error
        String expected =
            string_printf(&a, "cannot read '%s': " STR_FMT, absolute_in(&a, dir, "p/rig.lock"), STR_ARG(reason));
        CHECK_STR(why, string_cstr(&a, expected));
        CHECK_STR(project.directory, absolute_in(&a, dir, "p"));
        CHECK_STR(project.lock_path, absolute_in(&a, dir, "p/rig.lock"));
    }
#ifdef _WIN32
    if (holder != INVALID_HANDLE_VALUE) CloseHandle(holder);
#else
    // Readable again, so .build can be cleaned.
    CHECK(chmod(lock, 0644) == 0);
#endif
    arena_free(&a);
}

TEST(module_find_order) {
    // The project's own module first, then its modules/, then the places:
    // own is PROJECT/module.rig though modules/own is there too, util the
    // project's though place 1 has one, Basic place 1's. Nope is nowhere,
    // and the places looked are each named once.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_order");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "util", "not_this_util :: 1;\n");
    write_module(&a, places.places[0], "Basic", "basic :: 1;\n");
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/util", "p/modules/own");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\nmodule own\n");
    write_source(&a, dir, "p/module.rig", "own :: 1;\n");
    write_source(&a, dir, "p/modules/util/module.rig", "util :: 1;\n");
    write_source(&a, dir, "p/modules/own/module.rig", "not_this_own :: 1;\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    Array<String> looked = {};
    CHECK_STR(module_find(&a, &project, &places, str("own"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "p/module.rig"));
    looked.count = 0;
    CHECK_STR(module_find(&a, &project, &places, str("util"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "p/modules/util/module.rig"));
    looked.count = 0;
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), IMPORTER_PROGRAM, &looked, &why),
              module_file(&a, places.places[0], "Basic", "module.rig"));
    looked.count = 0;
    CHECK_EQ(module_find(&a, &project, &places, str("Nope"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_EQ(looked.count, 3);
    if (looked.count == 3) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "p/modules"));
        CHECK_STR(looked[1], string_cstr(&a, places.places[0]));
        CHECK_STR(looked[2], string_cstr(&a, places.places[1]));
    }

    // A project whose lock names a module whose module.rig isn't there:
    // that file comes first in the places looked, and a place the project's
    // modules/ is the same as is named once.
    MAKE_DIRECTORIES(&a, dir, "r");
    write_source(&a, dir, "r/rig.lock", "rig.lock 1\nmodule gone\n");
    Project other = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "r/main.rig")), &other, &why));
    looked.count = 0;
    CHECK_EQ(module_find(&a, &other, &places, str("gone"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_EQ(looked.count, 4);
    if (looked.count == 4) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "r/module.rig"));
        CHECK_STR(looked[1], absolute_in(&a, dir, "r/modules"));
    }
    Module_Places same = {};
    same.places[0] = places.places[0];
    same.places[1] = str(absolute_in(&a, dir, "r/modules"));
    looked.count = 0;
    CHECK_EQ(module_find(&a, &other, &same, str("Nope"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_EQ(looked.count, 2);
    if (looked.count == 2) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "r/modules"));
        CHECK_STR(looked[1], string_cstr(&a, places.places[0]));
    }
#ifdef _WIN32
    // On Windows a place spelled in another case is the same directory, so
    // it's named once too.
    String upper = string_copy(&a, same.places[1]);
    for (s64 i = 0; i < upper.count; i++) {
        if (upper.data[i] >= 'a' && upper.data[i] <= 'z') ((u8 *)upper.data)[i] = (u8)(upper.data[i] - 'a' + 'A');
    }
    same.places[1] = upper;
    looked.count = 0;
    CHECK_EQ(module_find(&a, &other, &same, str("Nope"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_EQ(looked.count, 2);
#endif
    array_free(&looked);

    // Preload is the places' own, even with the project's modules/Preload
    // there.
    write_module(&a, places.places[0], "Preload", "preloaded :: 1;\n");
    MAKE_DIRECTORIES(&a, dir, "p/modules/Preload");
    write_source(&a, dir, "p/modules/Preload/module.rig", "not_this_preload :: 1;\n");
    Diagnostics d = {};
    Load_Options options = {};
    options.modules = &places;
    load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")), str("main :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, module_file(&a, places.places[0], "Preload", "module.rig"));
    diag_free(&d);

    // A lock may not name the project's own module Preload, which would be
    // no module, Preload being the places' still, and a #load of its
    // module.rig no #import: the lock is refused (spec 10.1).
    MAKE_DIRECTORIES(&a, dir, "s");
    write_source(&a, dir, "s/rig.lock", "rig.lock 1\nmodule Preload\n");
    write_source(&a, dir, "s/module.rig", "not_this_preload :: 1;\n");
    Project named = {};
    CHECK(!project_find(&a, str(in_directory(&a, dir, "s/main.rig")), &named, &why));
    String refused = string_printf(&a, "%s:2: 'Preload' isn't a name for the project's own module: Preload is "
                                       "always rig's",
                                   absolute_in(&a, dir, "s/rig.lock"));
    CHECK_STR(why, string_cstr(&a, refused));
    arena_free(&a);
}

TEST(module_find_through_lock) {
    // The lock's dependencies are the third place, after the project's
    // modules/ and before rig's (spec 2.14): each locked module is
    // CACHE/CHECKSUM/module.rig, trusted by its directory's name. util is
    // the project's modules/ one though the lock names it too; Basic the
    // cache's, before rig's own; gone isn't in the cache; bare's tree has no
    // module.rig; plain's tree's name is a file, which rig fetch refuses as
    // no directory too. Nope is nowhere, and the lock is among the places
    // looked.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_through_lock");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Basic", "not_this_basic :: 1;\n");
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/util", "cache", "cache/" LOCK_SUM("aa"),
                     "cache/" LOCK_SUM("bb"), "cache/" LOCK_SUM("dd"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "util  https://x/util   v1  " LOCK_SUM("aa") "\n"
                 "Basic file://m/basic   v1  " LOCK_SUM("bb") "\n"
                 "gone  https://x/gone   v1  " LOCK_SUM("cc") "\n"
                 "bare  https://x/bare   v1  " LOCK_SUM("dd") "\n"
                 "plain https://x/plain  v1  " LOCK_SUM("ee") "\n");
    write_source(&a, dir, "p/modules/util/module.rig", "util :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("ee"), "not a tree\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/module.rig", "not_this_util :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig", "basic :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("dd") "/other.rig", "other :: 1;\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_EQ(project.dependencies.count, 5);
    project.cache = str(absolute_in(&a, dir, "cache"));
    Array<String> looked = {};
    CHECK_STR(module_find(&a, &project, &places, str("util"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "p/modules/util/module.rig"));
    CHECK_STR(why, "");
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(module_find(&a, &project, &places, str("gone"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'gone' (v1) isn't in the cache; run rig fetch");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("bare"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    String bare = string_printf(&a, "'bare' (v1) has no module.rig in the cache, at %s",
                                absolute_in(&a, dir, "cache/" LOCK_SUM("dd")));
    CHECK_STR(why, string_cstr(&a, bare));
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("plain"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    String plain = string_printf(&a, "'plain' (v1) isn't a directory in the cache, at %s; delete it and run rig fetch",
                                 absolute_in(&a, dir, "cache/" LOCK_SUM("ee")));
    CHECK_STR(why, string_cstr(&a, plain));
    why = {};
    looked.count = 0;
    CHECK_EQ(module_find(&a, &project, &places, str("Nope"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "");
    CHECK_EQ(looked.count, 4);
    if (looked.count == 4) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "p/modules"));
        CHECK_STR(looked[1], absolute_in(&a, dir, "p/rig.lock"));
        CHECK_STR(looked[2], string_cstr(&a, places.places[0]));
        CHECK_STR(looked[3], string_cstr(&a, places.places[1]));
    }

    // With no cache directory, a locked module says why, but util, which
    // the project's modules/ has, is found there first, and Nope is still
    // in no place.
    project.cache = {};
    project.cache_failure = str("there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set");
    CHECK_EQ(module_find(&a, &project, &places, str("Basic"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'Basic' (v1) is in rig.lock, but there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't "
                   "set");
    why = {};
    CHECK_STR(module_find(&a, &project, &places, str("util"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "p/modules/util/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(module_find(&a, &project, &places, str("Nope"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "");
    array_free(&looked);

    // Loaded as rig loads it, with Load_Options.cache for the cache: Basic
    // is the cache's file, named by its absolute path, and no file of rig's
    // own modules, so it may declare no #compiler procedure; the project
    // found has the cache. gone is said at the #import's string.
    Diagnostics d = {};
    Project found = {};
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = str(absolute_in(&a, dir, "cache"));
    options.project_found = &found;
    load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")), str("#import \"Basic\";\nmain :: () {}\n"),
                 &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK_STR(d.files[1].path, absolute_in(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig"));
        CHECK(!d.files[1].in_module);
    }
    CHECK_STR(found.cache, absolute_in(&a, dir, "cache"));
    CHECK_EQ(found.cache_failure.count, 0);
    CHECK_EQ(found.dependencies.count, 5);
    diag_free(&d);

    d = {};
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                                  str("#import \"gone\";\nmain :: () {}\n"), &options);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        CHECK_STR(d.messages[0].message, "'gone' (v1) isn't in the cache; run rig fetch");
        CHECK_EQ(d.messages[0].pos.line, 1);
        CHECK_EQ(d.messages[0].pos.col, 9);
    }
    CHECK(tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(module_find_for_a_library) {
    // A library's #imports look at the lock's names alone, the project's
    // modules/NAME first (its copy kept there), then the cache, and at
    // rig's places for any other name (spec 2.14): never at the project's
    // own module or the rest of its modules/. From json: util, which only
    // the project's modules/ has, is nowhere, the lock and the places
    // looked; app, the project's own module, is nowhere too; Basic is the
    // places', not the project's modules/Basic; json is its copy in
    // modules/; util2 the cache's.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_for_a_library");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Basic", "basic :: 1;\n");
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/util", "p/modules/Basic", "p/modules/json",
                     "p/modules/utf8", "cache", "cache/" LOCK_SUM("aa"), "cache/" LOCK_SUM("bb"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "module app\n"
                 "json   https://x/json   v1  " LOCK_SUM("aa") "\n"
                 "utf8   https://x/utf8   v1  " LOCK_SUM("cc") "  via json\n"
                 "util2  https://x/util2  v1  " LOCK_SUM("bb") "\n");
    write_source(&a, dir, "p/module.rig", "app :: 1;\n");
    write_source(&a, dir, "p/modules/util/module.rig", "util :: 1;\n");
    write_source(&a, dir, "p/modules/Basic/module.rig", "not_rigs_basic :: 1;\n");
    write_source(&a, dir, "p/modules/utf8/module.rig", "utf8_length :: 1;\n");
    // utf8's copy is rig vendor's, its marker says: a via line's copy is
    // the line's only then (module_find_invisible_via_lines has one
    // without).
    write_source(&a, dir, "p/modules/utf8/.rig-vendor",
                 "# made by rig vendor; utf8 https://x/utf8 v1 " LOCK_SUM("cc") "\n");
    write_source(&a, dir, "p/modules/json/module.rig",
                 "#import \"Basic\";\n#import \"util2\";\n#import \"util\";\n#import \"app\";\n"
                 "#load \"../util/module.rig\";\n#load \"../utf8/module.rig\";\n");
    write_source(&a, dir, "p/modules/json/rig.lock",
                 "rig.lock 1\nmodule json\nutf8 https://x/utf8 v1 " LOCK_SUM("cc") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/module.rig", "not_this_json :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig", "util2 :: 1;\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    project.cache = str(absolute_in(&a, dir, "cache"));
    const s64 json = 0;
    Array<String> looked = {};
    CHECK_EQ(module_find(&a, &project, &places, str("util"), json, &looked, &why).count, 0);
    CHECK_STR(why, "");
    CHECK_EQ(looked.count, 3);
    if (looked.count == 3) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "p/rig.lock"));
        CHECK_STR(looked[1], string_cstr(&a, places.places[0]));
        CHECK_STR(looked[2], string_cstr(&a, places.places[1]));
    }
    looked.count = 0;
    CHECK_EQ(module_find(&a, &project, &places, str("app"), json, &looked, &why).count, 0);
    CHECK_STR(why, "");
    looked.count = 0;
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), json, &looked, &why),
              module_file(&a, places.places[0], "Basic", "module.rig"));
    CHECK_STR(module_find(&a, &project, &places, str("json"), json, &looked, &why),
              absolute_in(&a, dir, "p/modules/json/module.rig"));
    CHECK_STR(module_find(&a, &project, &places, str("util2"), json, &looked, &why),
              absolute_in(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig"));
    CHECK_STR(why, "");
    // The program's side, for contrast, finds the project's own.
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "p/modules/Basic/module.rig"));
    CHECK_STR(module_find(&a, &project, &places, str("util"), IMPORTER_PROGRAM, &looked, &why),
              absolute_in(&a, dir, "p/modules/util/module.rig"));
    array_free(&looked);

    // Loaded as rig loads it: the program's Basic is the project's, and
    // json's, its copy in modules/, is the places', two scopes of one name;
    // json's #import "util" and #import "app" find nothing, said in json's
    // file. json's #loads of module.rig files are asked from json's side,
    // as its #imports are: the project's modules/util/module.rig, no module
    // from there, is a plain #load, its file in json's scope, while utf8's
    // copy, which json may import, is an #import of utf8.
    Diagnostics d = {};
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = str(absolute_in(&a, dir, "cache"));
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                                  str("#import \"Basic\";\n#import \"json\";\nmain :: () {}\n"), &options);
    String not_util =
        string_printf(&a, "3:9: there's no module 'util' (looked in %s, " STR_FMT " and " STR_FMT ")\n"
                          "4:9: there's no module 'app' (looked in %s, " STR_FMT " and " STR_FMT ")\n",
                      absolute_in(&a, dir, "p/rig.lock"), STR_ARG(places.places[0]), STR_ARG(places.places[1]),
                      absolute_in(&a, dir, "p/rig.lock"), STR_ARG(places.places[0]), STR_ARG(places.places[1]));
    CHECK_STR(messages(&a, &d), string_cstr(&a, not_util));
    if (d.messages.count) {
        CHECK_STR(d.files[d.messages[0].pos.file].path, absolute_in(&a, dir, "p/modules/json/module.rig"));
    }
    s64 basics = 0;
    for (s64 i = 0; i < tree->scopes.count; i++) basics += string_eq(tree->scopes[i].name, str("Basic"));
    CHECK_EQ(basics, 2);
    String project_basic = str(absolute_in(&a, dir, "p/modules/Basic/module.rig"));
    String rigs_basic = str(module_file(&a, places.places[0], "Basic", "module.rig"));
    bool has_project_basic = false, has_rigs_basic = false;
    for (s64 i = 0; i < d.files.count; i++) {
        has_project_basic = has_project_basic || string_eq(d.files[i].path, project_basic);
        has_rigs_basic = has_rigs_basic || string_eq(d.files[i].path, rigs_basic);
    }
    CHECK(has_project_basic);
    CHECK(has_rigs_basic);
    // The two are named as json's #loads write them, from json's directory,
    // in its separator: absolute, a module's, so '\' on Windows.
    String util_scope = {}, utf8_scope = {};
    for (s64 i = 0; i < d.files.count; i++) {
        String scope = tree->scopes[ast_scope_of(tree, (s32)i)].name;
        const char *path = string_cstr(&a, d.files[i].path);
        if (ends_with(path, HOST_IS_WINDOWS ? "..\\util\\module.rig" : "../util/module.rig")) util_scope = scope;
        if (ends_with(path, HOST_IS_WINDOWS ? "..\\utf8\\module.rig" : "../utf8/module.rig")) utf8_scope = scope;
    }
    CHECK_STR(util_scope, "json");
    CHECK_STR(utf8_scope, "utf8");
    for (s64 i = 0; i < tree->scopes.count; i++) CHECK(!string_eq(tree->scopes[i].name, str("util")));
    diag_free(&d);

    // The program's #load of utf8's copy is refused, as its #import would
    // be, at the #load's string: the file is utf8's, which only json may
    // import, so it joins no scope.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                        str("#load \"modules/utf8/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "1:7: 'utf8' is json's dependency, not this program's; rig get https://x/utf8@v1 to "
                                "use it directly\n");
    CHECK(tree->lost_a_file && tree->scopes[0].lost_a_file);
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(module_find_via_rules) {
    // Who may import a lock's via line (spec 2.14): the libraries whose own
    // rig.lock has it as a direct line, never the program's side; the
    // line's via itself grants nothing. json's own lock has pair, tea and
    // utf8, and bytes via utf8, which json may not import, as in its own
    // project; utf8's has bytes; chess's, in its copy in modules/, has odd,
    // pair and trio; bytes has none; bad's isn't one rig reads. The check
    // comes before the tree is looked for, so the program's #import "utf8"
    // is refused though modules/utf8, rig vendor's copy, is there (its
    // marker says so), and a line whose tree isn't in the cache says who may
    // import it all the same. odd's via names no line, as a stale hand edit
    // leaves it: the lock still reads, and chess, whose lock names odd, may
    // import it.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_via_rules");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/utf8", "p/modules/chess", "p/other", "p/other/utf8",
                     "cache", "cache/" LOCK_SUM("11"), "cache/" LOCK_SUM("33"), "cache/" LOCK_SUM("55"),
                     "cache/" LOCK_SUM("aa"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "bad    https://x/bad          v1      " LOCK_SUM("aa") "\n"
                 "bytes  https://x/bytes        v1.0.0  " LOCK_SUM("11") "  via json\n"
                 "chess  https://x/chess        v1      " LOCK_SUM("22") "\n"
                 "json   https://x/json         v0.1.0  " LOCK_SUM("33") "\n"
                 "odd    https://x/odd          v1      " LOCK_SUM("44") "  via gone\n"
                 "pair   https://x/pair         v1      " LOCK_SUM("55") "  via json,chess\n"
                 "utf8   https://x/utf8         v1.2.0  " LOCK_SUM("66") "  via json\n"
                 "tea    https://h/o/tea  gitea v1      " LOCK_SUM("77") "  via json\n"
                 "trio   https://x/trio         v1      " LOCK_SUM("88") "  via json,chess,gone\n");
    write_source(&a, dir, "p/modules/utf8/module.rig", "utf8_length :: 1;\n");
    write_source(&a, dir, "p/modules/utf8/.rig-vendor",
                 "# made by rig vendor; utf8 https://x/utf8 v1.2.0 " LOCK_SUM("66") "\n");
    write_source(&a, dir, "p/modules/utf8/rig.lock",
                 "rig.lock 1\nmodule utf8\nbytes https://x/bytes v1.0.0 " LOCK_SUM("11") "\n");
    write_source(&a, dir, "p/modules/chess/module.rig", "#load \"../utf8/module.rig\";\n");
    write_source(&a, dir, "p/modules/chess/rig.lock",
                 "rig.lock 1\nmodule chess\n"
                 "odd   https://x/odd   v1  " LOCK_SUM("44") "\n"
                 "pair  https://x/pair  v1  " LOCK_SUM("55") "\n"
                 "trio  https://x/trio  v1  " LOCK_SUM("88") "\n");
    write_source(&a, dir, "p/other/utf8/module.rig", "other_utf8 :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("11") "/module.rig", "bytes :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("33") "/module.rig", "json :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("33") "/rig.lock",
                 "rig.lock 1\nmodule json\n"
                 "bytes  https://x/bytes        v1.0.0  " LOCK_SUM("11") "  via utf8\n"
                 "pair   https://x/pair         v1      " LOCK_SUM("55") "\n"
                 "tea    https://h/o/tea  gitea v1      " LOCK_SUM("77") "\n"
                 "utf8   https://x/utf8         v1.2.0  " LOCK_SUM("66") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("55") "/module.rig", "pair :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/rig.lock", "rig.lock 2\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.dependencies.count, 9);
    project.cache = str(absolute_in(&a, dir, "cache"));
    const s64 bad = 0, bytes = 1, chess = 2, json = 3, odd = 4, pair = 5, utf8 = 6, tea = 7, trio = 8;
    Array<String> looked = {};

    // From the program: refused, with the line's URL and tag to get it.
    CHECK_EQ(module_find(&a, &project, &places, str("utf8"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'utf8' is json's dependency, not this program's; rig get https://x/utf8@v1.2.0 to use it directly");
    // From json, whose lock names it: its copy in modules/, which a library
    // tries first too.
    why = {};
    CHECK_STR(module_find(&a, &project, &places, str("utf8"), json, &looked, &why),
              absolute_in(&a, dir, "p/modules/utf8/module.rig"));
    CHECK_STR(why, "");
    // From utf8, whose lock names bytes; json's has bytes only via utf8, so
    // json may not, as in its own project.
    CHECK_STR(module_find(&a, &project, &places, str("bytes"), utf8, &looked, &why),
              absolute_in(&a, dir, "cache/" LOCK_SUM("11") "/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(module_find(&a, &project, &places, str("bytes"), json, &looked, &why).count, 0);
    CHECK_STR(why, "'bytes' is json's dependency, not json's");
    // From chess, whose lock doesn't name utf8.
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("utf8"), chess, &looked, &why).count, 0);
    CHECK_STR(why, "'utf8' is json's dependency, not chess's");
    // Two names, in via's order, unsorted as a hand edit leaves them; json
    // and chess may import it, each lock naming it, but utf8, under json
    // too, may not, as its lock doesn't.
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("pair"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'pair' is json's and chess's dependency, not this program's; rig get https://x/pair@v1 to use it "
                   "directly");
    why = {};
    const s64 pair_importers[] = {json, chess};
    for (s64 importer : pair_importers) {
        CHECK_STR(module_find(&a, &project, &places, str("pair"), importer, &looked, &why),
                  absolute_in(&a, dir, "cache/" LOCK_SUM("55") "/module.rig"));
        CHECK_STR(why, "");
    }
    CHECK_EQ(module_find(&a, &project, &places, str("pair"), utf8, &looked, &why).count, 0);
    CHECK_STR(why, "'pair' is json's and chess's dependency, not utf8's");
    // Three names; a gitea line is got with --gitea.
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("trio"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'trio' is json's, chess's and gone's dependency, not this program's; rig get https://x/trio@v1 to "
                   "use it directly");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("tea"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'tea' is json's dependency, not this program's; rig get --gitea https://h/o/tea@v1 to use it "
                   "directly");
    // trio's via names json, but json's lock doesn't: refused. chess's
    // does: its tree isn't in the cache, which is what's said.
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("trio"), json, &looked, &why).count, 0);
    CHECK_STR(why, "'trio' is json's, chess's and gone's dependency, not json's");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("trio"), chess, &looked, &why).count, 0);
    CHECK_STR(why, "'trio' (v1) isn't in the cache; run rig fetch");
    // A direct line may be imported by anyone.
    why = {};
    CHECK_STR(module_find(&a, &project, &places, str("json"), chess, &looked, &why),
              absolute_in(&a, dir, "cache/" LOCK_SUM("33") "/module.rig"));
    CHECK_STR(why, "");
    // odd, via a name no line has: chess, whose lock names it, may import
    // it, and so may odd itself; the program and every other library may
    // not.
    CHECK_EQ(module_find(&a, &project, &places, str("odd"), chess, &looked, &why).count, 0);
    CHECK_STR(why, "'odd' (v1) isn't in the cache; run rig fetch");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("odd"), odd, &looked, &why).count, 0);
    CHECK_STR(why, "'odd' (v1) isn't in the cache; run rig fetch");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("odd"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'odd' is gone's dependency, not this program's; rig get https://x/odd@v1 to use it directly");
    const s64 odd_refused[] = {bytes, json, pair, utf8, tea, trio};
    for (s64 importer : odd_refused) {
        why = {};
        CHECK_EQ(module_find(&a, &project, &places, str("odd"), importer, &looked, &why).count, 0);
        String refused = string_printf(&a, "'odd' is gone's dependency, not " STR_FMT "'s",
                                       STR_ARG(project.dependencies[importer].name));
        CHECK_STR(why, string_cstr(&a, refused));
    }
    // bad's lock isn't one rig reads: it grants nothing, and says so.
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("pair"), bad, &looked, &why).count, 0);
    String unread = string_printf(&a, "%s:1: rig.lock format 2 isn't one this rig reads; it reads 1",
                                  absolute_in(&a, dir, "cache/" LOCK_SUM("aa") "/rig.lock"));
    CHECK_STR(why, string_cstr(&a, unread));
    // lock_import_allowed itself.
    why = {};
    CHECK(!lock_import_allowed(&a, &project, json, &project.dependencies[trio], &why));
    CHECK_STR(why, "'trio' is json's, chess's and gone's dependency, not json's");
    why = {};
    CHECK(lock_import_allowed(&a, &project, chess, &project.dependencies[trio], &why));
    CHECK(lock_import_allowed(&a, &project, IMPORTER_PROGRAM, &project.dependencies[json], &why));
    CHECK_STR(why, "");
    array_free(&looked);

    // A #load of a via library's module.rig is refused as its #import
    // would be, whatever path names the file: bytes's tree in the cache,
    // whose directory is no module's name, from the program.
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = project.cache;
    Diagnostics d = {};
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                                  str("#load \"../cache/" LOCK_SUM("11") "/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "1:7: 'bytes' is json's dependency, not this program's; rig get https://x/bytes@v1.0.0 "
                                "to use it directly\n");
    CHECK(tree->lost_a_file);
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
#ifdef _WIN32
    // utf8's copy, named in another case, is the same file.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                        str("#load \"modules/UTF8/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "1:7: 'utf8' is json's dependency, not this program's; rig get https://x/utf8@v1.2.0 "
                                "to use it directly\n");
    CHECK(tree->lost_a_file);
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
#endif
    // From a library, chess's copy in modules/, whose lock doesn't name
    // utf8: its #load of utf8's copy says so in chess's words, at the
    // #load's string in chess's file, and utf8's file joins no scope.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")), str("#import \"chess\";\nmain :: () {}\n"),
                        &options);
    CHECK_STR(messages(&a, &d), "1:7: 'utf8' is json's dependency, not chess's\n");
    if (d.messages.count) {
        CHECK_STR(d.files[d.messages[0].pos.file].path, absolute_in(&a, dir, "p/modules/chess/module.rig"));
    }
    CHECK(tree->lost_a_file);
    CHECK_EQ(d.files.count, 2);
    diag_free(&d);
    // Another module.rig in a directory named utf8 is no copy of utf8's:
    // a plain #load, its file the program's, and no scope is utf8's.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                        str("#load \"other/utf8/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) {
        CHECK(ends_with(string_cstr(&a, d.files[1].path), "p/other/utf8/module.rig"));
        CHECK_EQ(ast_scope_of(tree, 1), 0);
    }
    for (s64 i = 0; i < tree->scopes.count; i++) CHECK(!string_eq(tree->scopes[i].name, str("utf8")));
    diag_free(&d);
    arena_free(&a);
}

TEST(module_find_a_via_library_imports_itself) {
    // A via library may import itself, its own project's own module, though
    // its own lock never has a line of its name (spec 2.14): selfie's
    // words.rig imports selfie, and loadself's #loads its module.rig back.
    // loadself has no rig.lock at all. Both are via outer, whose lock names
    // them; the program may import neither.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_a_via_library_imports_itself");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "cache", "cache/" LOCK_SUM("11"), "cache/" LOCK_SUM("22"),
                     "cache/" LOCK_SUM("33"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "loadself  https://x/loadself  v1  " LOCK_SUM("33") "  via outer\n"
                 "outer     https://x/outer     v1  " LOCK_SUM("11") "\n"
                 "selfie    https://x/selfie    v1  " LOCK_SUM("22") "  via outer\n");
    write_source(&a, dir, "cache/" LOCK_SUM("11") "/module.rig", "#import \"selfie\";\n#import \"loadself\";\n");
    write_source(&a, dir, "cache/" LOCK_SUM("11") "/rig.lock",
                 "rig.lock 1\nmodule outer\n"
                 "loadself  https://x/loadself  v1  " LOCK_SUM("33") "\n"
                 "selfie    https://x/selfie    v1  " LOCK_SUM("22") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("22") "/module.rig", "#load \"words.rig\";\nselfie :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("22") "/words.rig", "#import \"selfie\";\nselfie_word :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("22") "/rig.lock", "rig.lock 1\nmodule selfie\n");
    write_source(&a, dir, "cache/" LOCK_SUM("33") "/module.rig", "#load \"words.rig\";\nloadself :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("33") "/words.rig", "#load \"module.rig\";\nloadself_word :: 1;\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.dependencies.count, 3);
    project.cache = str(absolute_in(&a, dir, "cache"));
    const s64 loadself = 0, selfie = 2;
    Array<String> looked = {};
    CHECK_STR(module_find(&a, &project, &places, str("selfie"), selfie, &looked, &why),
              absolute_in(&a, dir, "cache/" LOCK_SUM("22") "/module.rig"));
    CHECK_STR(why, "");
    CHECK_STR(module_find(&a, &project, &places, str("loadself"), loadself, &looked, &why),
              absolute_in(&a, dir, "cache/" LOCK_SUM("33") "/module.rig"));
    CHECK_STR(why, "");
    CHECK(lock_import_allowed(&a, &project, selfie, &project.dependencies[selfie], &why));
    CHECK(!lock_import_allowed(&a, &project, selfie, &project.dependencies[loadself], &why));
    CHECK_STR(why, "'loadself' is outer's dependency, not selfie's");
    array_free(&looked);

    // The whole build: selfie's #import of itself, and loadself's #load of
    // its own module.rig, each its own scope's.
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = project.cache;
    Diagnostics d = {};
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                                  str("#import \"outer\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    CHECK_EQ(d.files.count, 6);
    diag_free(&d);
    arena_free(&a);
}

TEST(module_find_invisible_via_lines) {
    // A via line is invisible to the importers that may not import it
    // (spec 2.14): their #import looks on as if the lock hadn't the line,
    // and is refused only when that finds nothing. lib's own lock has a
    // library it calls Basic, a line via lib: lib finds it, while the
    // program and other, another library, find rig's Basic; and so does
    // zip, lib's own dependency, via lib as Basic is, whose own lock names
    // no Basic. json's utf8 is json's: the program finds its own
    // modules/utf8, which holds no marker, while json finds its utf8 in the
    // cache. zip is nowhere else, so the program and other are refused; its
    // copy in modules/, rig vendor's by its marker, is the line's library,
    // not the program's own.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_invisible_via_lines");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Basic", "#import \"helper\";\nrigs_basic :: 1;\n");
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/utf8", "p/modules/zip", "p/modules/helper", "cache",
                     "cache/" LOCK_SUM("aa"), "cache/" LOCK_SUM("bb"), "cache/" LOCK_SUM("cc"),
                     "cache/" LOCK_SUM("dd"), "cache/" LOCK_SUM("ee"), "cache/" LOCK_SUM("ff"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "Basic  https://x/mybasic  v1  " LOCK_SUM("bb") "  via lib\n"
                 "json   https://x/json     v1  " LOCK_SUM("dd") "\n"
                 "lib    https://x/lib      v1  " LOCK_SUM("aa") "\n"
                 "other  https://x/other    v1  " LOCK_SUM("cc") "\n"
                 "utf8   https://x/utf8     v1  " LOCK_SUM("ee") "  via json\n"
                 "zip    https://x/zip      v1  " LOCK_SUM("ff") "  via lib\n");
    write_source(&a, dir, "p/modules/utf8/module.rig", "programs_utf8 :: 1;\n");
    write_source(&a, dir, "p/modules/zip/module.rig", "#import \"Basic\";\nzip :: 1;\n");
    write_source(&a, dir, "p/modules/zip/.rig-vendor",
                 "# made by rig vendor; zip https://x/zip v1 " LOCK_SUM("ff") "\n");
    write_source(&a, dir, "p/modules/helper/module.rig", "helper :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/module.rig", "#import \"Basic\";\n#import \"zip\";\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/rig.lock",
                 "rig.lock 1\nmodule lib\n"
                 "Basic  https://x/mybasic  v1  " LOCK_SUM("bb") "\n"
                 "zip    https://x/zip      v1  " LOCK_SUM("ff") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig", "libs_basic :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("cc") "/module.rig", "#import \"Basic\";\n");
    write_source(&a, dir, "cache/" LOCK_SUM("dd") "/module.rig", "#import \"utf8\";\n");
    write_source(&a, dir, "cache/" LOCK_SUM("dd") "/rig.lock",
                 "rig.lock 1\nmodule json\nutf8 https://x/utf8 v1 " LOCK_SUM("ee") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("ee") "/module.rig", "jsons_utf8 :: 1;\n");
    write_source(&a, dir, "cache/" LOCK_SUM("ff") "/module.rig", "#import \"Basic\";\nzip :: 1;\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_STR(why, "");
    CHECK_EQ(project.dependencies.count, 6);
    project.cache = str(absolute_in(&a, dir, "cache"));
    const s64 basic = 0, json = 1, lib = 2, other = 3, utf8 = 4, zip = 5;
    String rigs_basic = str(module_file(&a, places.places[0], "Basic", "module.rig"));
    Array<String> looked = {};
    s64 side = 0;

    // Basic: rig's for the program, for other and for zip, each on the
    // program's side; lib's own, its line's, for lib.
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), IMPORTER_PROGRAM, &looked, &why, &side),
              string_cstr(&a, rigs_basic));
    CHECK_STR(why, "");
    CHECK_EQ(side, IMPORTER_PROGRAM);
    side = 0;
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), other, &looked, &why, &side),
              string_cstr(&a, rigs_basic));
    CHECK_STR(why, "");
    CHECK_EQ(side, IMPORTER_PROGRAM);
    side = 0;
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), zip, &looked, &why, &side),
              string_cstr(&a, rigs_basic));
    CHECK_STR(why, "");
    CHECK_EQ(side, IMPORTER_PROGRAM);
    CHECK_STR(module_find(&a, &project, &places, str("Basic"), lib, &looked, &why, &side),
              absolute_in(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(side, basic);

    // utf8: the program's own for the program, json's in the cache for
    // json, though modules/utf8 is there: without the marker it's no copy
    // of the line's.
    side = 0;
    CHECK_STR(module_find(&a, &project, &places, str("utf8"), IMPORTER_PROGRAM, &looked, &why, &side),
              absolute_in(&a, dir, "p/modules/utf8/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(side, IMPORTER_PROGRAM);
    CHECK_STR(module_find(&a, &project, &places, str("utf8"), json, &looked, &why, &side),
              absolute_in(&a, dir, "cache/" LOCK_SUM("ee") "/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(side, utf8);
    // From other, nothing else has a utf8: every place looked, then the
    // line's refusal.
    looked.count = 0;
    CHECK_EQ(module_find(&a, &project, &places, str("utf8"), other, &looked, &why).count, 0);
    CHECK_STR(why, "'utf8' is json's dependency, not other's");
    CHECK_EQ(looked.count, 3);
    if (looked.count == 3) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "p/rig.lock"));
        CHECK_STR(looked[1], string_cstr(&a, places.places[0]));
        CHECK_STR(looked[2], string_cstr(&a, places.places[1]));
    }

    // zip: its copy in modules/ is rig vendor's, so the program passes it
    // over, finds nothing else, and is refused; lib finds the copy.
    why = {};
    looked.count = 0;
    CHECK_EQ(module_find(&a, &project, &places, str("zip"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'zip' is lib's dependency, not this program's; rig get https://x/zip@v1 to use it directly");
    CHECK_EQ(looked.count, 4);
    if (looked.count == 4) {
        CHECK_STR(looked[0], absolute_in(&a, dir, "p/modules"));
        CHECK_STR(looked[1], absolute_in(&a, dir, "p/rig.lock"));
    }
    why = {};
    CHECK_STR(module_find(&a, &project, &places, str("zip"), lib, &looked, &why, &side),
              absolute_in(&a, dir, "p/modules/zip/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(side, zip);
    array_free(&looked);

    // Loaded as rig loads it: no message, two scopes named Basic and two
    // named utf8. Rig's Basic is on the program's side, whoever reached it
    // first, so its #import "helper" finds the project's modules/helper,
    // as the program's side does: had its side been the name's, lib's
    // Basic line's, it would look at the lock and rig's places alone, and
    // find none.
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = project.cache;
    Diagnostics d = {};
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                                  str("#import \"other\";\n#import \"lib\";\n#import \"Basic\";\n#import \"json\";\n"
                                      "#import \"utf8\";\nmain :: () {}\n"),
                                  &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    s64 basics = 0, utf8s = 0, helpers = 0;
    for (s64 i = 0; i < tree->scopes.count; i++) {
        basics += string_eq(tree->scopes[i].name, str("Basic"));
        utf8s += string_eq(tree->scopes[i].name, str("utf8"));
        helpers += string_eq(tree->scopes[i].name, str("helper"));
    }
    CHECK_EQ(basics, 2);
    CHECK_EQ(utf8s, 2);
    CHECK_EQ(helpers, 1);
    diag_free(&d);

    // The program's #load of its own modules/utf8/module.rig is an #import
    // of its own utf8, no refusal: the file isn't json's utf8's copy.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                        str("#load \"modules/utf8/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->lost_a_file);
    utf8s = 0;
    for (s64 i = 0; i < tree->scopes.count; i++) utf8s += string_eq(tree->scopes[i].name, str("utf8"));
    CHECK_EQ(utf8s, 1);
    diag_free(&d);
    // Its #load of zip's copy, rig vendor's, is refused, as its #import is.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                        str("#load \"modules/zip/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d),
              "1:7: 'zip' is lib's dependency, not this program's; rig get https://x/zip@v1 to use it directly\n");
    CHECK(tree->lost_a_file);
    diag_free(&d);
    arena_free(&a);
}

TEST(module_find_stale_vendored_copy) {
    // A copy rig vendor made whose marker isn't of the lock's line any more
    // (spec 10.9), as rig get leaves it when it moves the line, is refused
    // where it would be the line's, from the program's side and from a
    // library's, naming both tags, or both trees at one tag, and the
    // lookup ends there; so is one whose marker isn't one of the line's,
    // or can't be read, and a #load of a stale copy's module.rig. A copy of
    // the line's tree, whatever its URL, is the line's. A via line's stale
    // copy is no matter to the program, which may not import the line:
    // it's passed over, and the via refusal said.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "module_find_stale_vendored_copy");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/greet", "p/modules/utf8", "p/modules/tea", "p/modules/odd",
                     "p/modules/zed", "p/modules/zed/.rig-vendor", "cache", "cache/" LOCK_SUM("bb"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "greet  https://x/greet  v0.2.0  " LOCK_SUM("aa") "\n"
                 "json   https://x/json   v1      " LOCK_SUM("bb") "\n"
                 "odd    https://x/odd    v1      " LOCK_SUM("ee") "\n"
                 "tea    https://x/tea    v1      " LOCK_SUM("dd") "\n"
                 "utf8   https://x/utf8   v2      " LOCK_SUM("cc") "  via json\n"
                 "zed    https://x/zed    v1      " LOCK_SUM("ff") "\n");
    const char *modules[] = {"greet", "utf8", "tea", "odd", "zed"};
    for (const char *name : modules) {
        write_source(&a, dir, string_cstr(&a, string_printf(&a, "p/modules/%s/module.rig", name)), "x :: 1;\n");
    }
    write_source(&a, dir, "p/modules/greet/.rig-vendor",
                 "# made by rig vendor; greet https://x/greet v0.1.0 " LOCK_SUM("11") "\n");
    write_source(&a, dir, "p/modules/utf8/.rig-vendor",
                 "# made by rig vendor; utf8 https://x/utf8 v2 " LOCK_SUM("99") "\n");
    write_source(&a, dir, "p/modules/tea/.rig-vendor", "# made by rig vendor\n");
    write_source(&a, dir, "p/modules/odd/.rig-vendor",
                 "# made by rig vendor; odd https://mirror/odd v1 " LOCK_SUM("ee") "\r\n");
    write_source(&a, dir, "cache/" LOCK_SUM("bb") "/module.rig", "#import \"greet\";\n");
    write_source(&a, dir, "cache/" LOCK_SUM("bb") "/rig.lock",
                 "rig.lock 1\nmodule json\nutf8 https://x/utf8 v2 " LOCK_SUM("cc") "\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/main.rig")), &project, &why));
    CHECK_STR(why, "");
    project.cache = str(absolute_in(&a, dir, "cache"));
    const s64 json = 1, odd = 2;
    Array<String> looked = {};
    s64 side = 0;

    const char *greet_stale = "modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0";
    CHECK_EQ(module_find(&a, &project, &places, str("greet"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, greet_stale);
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("greet"), json, &looked, &why).count, 0);
    CHECK_STR(why, greet_stale);
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("utf8"), json, &looked, &why).count, 0);
    CHECK_STR(why, "modules/utf8 is rig vendor's copy of utf8 v2 at " LOCK_SUM("99") "; run rig vendor to copy v2 at "
                   LOCK_SUM("cc"));
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("utf8"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "'utf8' is json's dependency, not this program's; rig get https://x/utf8@v2 to use it directly");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("tea"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    CHECK_STR(why, "modules/tea's .rig-vendor isn't rig vendor's marker of tea; move modules/tea away, then run rig "
                   "vendor");
    why = {};
    CHECK_EQ(module_find(&a, &project, &places, str("zed"), IMPORTER_PROGRAM, &looked, &why).count, 0);
    String cannot = string_printf(&a, "cannot read '%s': ", absolute_in(&a, dir, "p/modules/zed/.rig-vendor"));
    CHECK(why.count > cannot.count && memcmp(why.data, cannot.data, (size_t)cannot.count) == 0);
    why = {};
    CHECK_STR(module_find(&a, &project, &places, str("odd"), IMPORTER_PROGRAM, &looked, &why, &side),
              absolute_in(&a, dir, "p/modules/odd/module.rig"));
    CHECK_STR(why, "");
    CHECK_EQ(side, odd);
    array_free(&looked);

    // Said at the #import, the program's and json's, in json's file in the
    // cache.
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = project.cache;
    Diagnostics d = {};
    Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                                  str("#import \"json\";\n#import \"greet\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), string_cstr(&a, string_printf(&a, "2:9: %s\n1:9: %s\n", greet_stale, greet_stale)));
    CHECK(tree->lost_a_file);
    diag_free(&d);
    // And at a #load of the stale copy's module.rig, which is the #import's
    // file: refused as the #import is, so the old files aren't built.
    d = {};
    tree = load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")),
                        str("#load \"modules/greet/module.rig\";\nmain :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), string_cstr(&a, string_printf(&a, "1:7: %s\n", greet_stale)));
    CHECK(tree->lost_a_file);
    CHECK_EQ(d.files.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(lock_without_a_cache_directory) {
    // With no Load_Options.cache and an environment that names no cache
    // (RIG_CACHE and the host's variables unset, put back after), a project
    // whose lock has a dependency is found with the reason, and a program
    // that imports none of the lock's libraries loads all the same (spec
    // 10.9); an #import of one says why, at its string. A lock with no
    // dependencies doesn't look for a cache at all.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "lock_without_a_cache_directory");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "q");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\njson https://x/rig-json v0.1.0 " LOCK_SUM("0f") "\n");
    write_source(&a, dir, "q/rig.lock", "rig.lock 1\nmodule own\n");
#ifdef _WIN32
    const char *names[] = {"RIG_CACHE", "LOCALAPPDATA"};
    const char *none = "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set";
#else
    const char *names[] = {"RIG_CACHE", "XDG_CACHE_HOME", "HOME"};
    const char *none = "there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set";
#endif
    const s64 count = sizeof(names) / sizeof(names[0]);
    Saved_Variable saved[3] = {};
    for (s64 i = 0; i < count; i++) {
        saved[i] = variable_save(&a, names[i]);
        variable_set(&a, names[i], nullptr);
    }

    Diagnostics d = {};
    Project found = {};
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.project_found = &found;
    load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")), str("main :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(found.cache.count, 0);
    CHECK_STR(found.cache_failure, none);
    diag_free(&d);

    d = {};
    found = {};
    load_program(&a, &d, str(in_directory(&a, dir, "p/main.rig")), str("#import \"json\";\nmain :: () {}\n"),
                 &options);
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) {
        CHECK_STR(d.messages[0].message,
                  string_cstr(&a, string_printf(&a, "'json' (v0.1.0) is in rig.lock, but %s", none)));
        CHECK_EQ(d.messages[0].pos.line, 1);
        CHECK_EQ(d.messages[0].pos.col, 9);
    }
    diag_free(&d);

    d = {};
    found = {};
    load_program(&a, &d, str(in_directory(&a, dir, "q/main.rig")), str("main :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(found.cache.count, 0);
    CHECK_EQ(found.cache_failure.count, 0);
    diag_free(&d);

    for (s64 i = 0; i < count; i++) variable_restore(&a, saved[i]);
    arena_free(&a);
}

// The load of `tree` in file `file` whose string is `path`; null when none.
static Ast_Load *load_in(Ast_File *tree, s32 file, const char *path) {
    for (s64 k = 0; k < tree->loads.count; k++) {
        Ast_Load *load = tree->loads[k];
        if (load->pos.file == file && string_eq(load->path, str(path))) return load;
    }
    return nullptr;
}

TEST(scopes_of_files) {
    // The program's scope, then Preload's, reached right after the main
    // file, then m's, its module.rig's and the files it loads, its own
    // directory's and another's: each file is in the scope of the load that
    // first read it, a module.rig in its module's. Read in this order: main,
    // Preload, b, m's module.rig, c, d. The main file's #import "Preload"
    // reads nothing more, and imports Preload's scope.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "scopes_of_files");
    Module_Places places = preload_places(&a, dir, "preloaded :: 1;\n");
    write_module(&a, places.places[0], "m", "#load \"c.rig\";\n#load \"../shared/d.rig\";\nm :: 1;\n");
    CHECK(os_write_file(str(module_file(&a, places.places[0], "m", "c.rig")), str("c :: 1;\n")));
    CHECK(os_make_directory(string_printf(&a, STR_FMT "%cshared", STR_ARG(places.places[0]), SEPARATOR)));
    CHECK(os_write_file(str(module_file(&a, places.places[0], "shared", "d.rig")), str("d :: 1;\n")));
    write_source(&a, dir, "b.rig", "b :: 1;\n");
    Ast_File *tree =
        load_main_importing(&a, &d, dir, "#load \"b.rig\";\n#import \"m\";\n#import \"Preload\";\nmain :: () {}\n",
                            &places, true);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 6);
    CHECK_EQ(tree->scopes.count, 3);
    if (tree->scopes.count == 3) {
        const char *names[3] = {"program", "Preload", "m"};
        const s32 module_files[3] = {-1, 1, 3};
        for (s64 i = 0; i < 3; i++) {
            CHECK_STR(tree->scopes[i].name, names[i]);
            CHECK_EQ(tree->scopes[i].module_file, module_files[i]);
        }
    }
    CHECK_EQ(tree->preload_scope, 1);
    const s32 scopes[6] = {0, 1, 0, 2, 2, 2};
    CHECK_EQ(tree->file_scope.count, 6);
    for (s64 f = 0; f < 6 && f < tree->file_scope.count; f++) CHECK_EQ(tree->file_scope[f], scopes[f]);
    Ast_Load *b = load_in(tree, 0, "b.rig"), *m = load_in(tree, 0, "m"), *preload = load_in(tree, 0, "Preload");
    Ast_Load *c = load_in(tree, 3, "c.rig"), *shared = load_in(tree, 3, "../shared/d.rig");
    CHECK(b && m && preload && c && shared);
    if (b && m && preload && c && shared) {
        CHECK_EQ(b->imports, -1);
        CHECK_EQ(m->imports, 2);
        CHECK_EQ(preload->file, 1);
        CHECK_EQ(preload->imports, 1);
        CHECK_EQ(c->imports, -1);
        CHECK_EQ(shared->imports, -1);
    }
    diag_free(&d);

    // A main file that is Preload's module.rig is the program's, and
    // Preload's scope is then the program's: one scope, one file.
    d = {};
    Load_Options options = {};
    options.modules = &places;
    const char *preload_main = module_file(&a, places.places[0], "Preload", "module.rig");
    Ast_File *preload_tree = load_program(&a, &d, str(preload_main), str("preloaded :: 1;\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 1);
    CHECK_EQ(preload_tree->scopes.count, 1);
    CHECK_EQ(preload_tree->preload_scope, 0);
    CHECK_EQ(preload_tree->file_scope.count, 1);
    if (preload_tree->file_scope.count == 1) CHECK_EQ(preload_tree->file_scope[0], 0);
    diag_free(&d);

    // A tree no loader made has no scopes, and no Preload's.
    Token_List *list = src("x :: 1;\n");
    Ast_File *parsed = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(parsed->scopes.count, 0);
    CHECK_EQ(parsed->preload_scope, -1);
    token_list_free(list);
    arena_free(&a);
}

TEST(load_of_a_module_file_is_an_import) {
    // A #load of the project's module m's module.rig, beside an #import of
    // m, before it or after: one file, read once, and both import m's scope.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_of_a_module_file_is_an_import");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "modules", "modules/m");
    write_source(&a, dir, "modules/m/module.rig", "m :: 1;\n");
    const char *texts[] = {
        "#load \"modules/m/module.rig\";\n#import \"m\";\nmain :: () {}\n",
        "#import \"m\";\n#load \"modules/m/module.rig\";\nmain :: () {}\n",
#ifdef _WIN32
        // On Windows the file's name in another case is the same file.
        "#load \"modules/m/MODULE.RIG\";\n#import \"m\";\nmain :: () {}\n",
#endif
    };
    for (const char *text : texts) {
        Diagnostics d = {};
        Ast_File *tree = load_main_importing(&a, &d, dir, text, &places);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, 2);
        CHECK_EQ(tree->scopes.count, 2);
        if (tree->scopes.count == 2) {
            CHECK_STR(tree->scopes[1].name, "m");
            CHECK_EQ(tree->scopes[1].module_file, 1);
        }
        CHECK_EQ(tree->preload_scope, -1);
        CHECK_EQ(tree->loads.count, 2);
        for (s64 k = 0; k < tree->loads.count; k++) {
            CHECK_EQ(tree->loads[k]->file, 1);
            CHECK_EQ(tree->loads[k]->imports, 1);
        }
        if (tree->file_scope.count == 2) CHECK_EQ(tree->file_scope[1], 1);
        diag_free(&d);
    }

    // The project's own module's module.rig, p/module.rig, whose
    // directory's name isn't the module's: a #load of it from a file in
    // p/tests is an #import of `own` too, in either order.
    MAKE_DIRECTORIES(&a, dir, "p", "p/tests");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\nmodule own\n");
    write_source(&a, dir, "p/module.rig", "own :: 1;\n");
    const char *own_texts[] = {
        "#load \"../module.rig\";\n#import \"own\";\nmain :: () {}\n",
        "#import \"own\";\n#load \"../module.rig\";\nmain :: () {}\n",
    };
    for (const char *text : own_texts) {
        Diagnostics d = {};
        Load_Options options = no_preload_options();
        options.modules = &places;
        Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "p/tests/main.rig")), str(text), &options);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, 2);
        CHECK_EQ(tree->scopes.count, 2);
        if (tree->scopes.count == 2) {
            CHECK_STR(tree->scopes[1].name, "own");
            CHECK_EQ(tree->scopes[1].module_file, 1);
        }
        CHECK_EQ(tree->loads.count, 2);
        for (s64 k = 0; k < tree->loads.count; k++) {
            CHECK_EQ(tree->loads[k]->file, 1);
            CHECK_EQ(tree->loads[k]->imports, 1);
        }
        diag_free(&d);
    }

    // A module.rig that isn't the one #import finds for its directory's
    // name, a place's Basic, which the project's modules/Basic shadows, is
    // a plain #load's: its file is the program's, and no scope is made.
    write_module(&a, places.places[0], "Basic", "not_the_project_basic :: 1;\n");
    MAKE_DIRECTORIES(&a, dir, "modules/Basic");
    write_source(&a, dir, "modules/Basic/module.rig", "basic :: 1;\n");
    {
        Diagnostics d = {};
        String text = string_printf(&a, "#load \"%s\";\nmain :: () {}\n",
                                    absolute_in_a_string(&a, dir, "first/Basic/module.rig"));
        Ast_File *tree = load_main_importing(&a, &d, dir, string_cstr(&a, text), &places);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, 2);
        CHECK_EQ(tree->scopes.count, 1);
        CHECK_EQ(tree->loads.count, 1);
        if (tree->loads.count == 1) {
            CHECK_EQ(tree->loads[0]->file, 1);
            CHECK_EQ(tree->loads[0]->imports, -1);
        }
        if (tree->file_scope.count == 2) CHECK_EQ(tree->file_scope[1], 0);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(load_of_a_module_file_by_another_name) {
    // A #load that names m's module.rig under another directory's name (on
    // Windows in another case, on Linux through a link) isn't an #import of
    // m: it's a plain #load, whose file is then the program's. Beside an
    // #import of m, either order is then the one error, at the later
    // load's string, which fails: the file is m's or the program's, never
    // both.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "load_of_a_module_file_by_another_name");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "modules", "modules/m");
    write_source(&a, dir, "modules/m/module.rig", "m :: 1;\n");
#ifdef _WIN32
    const char *other = "modules/M/module.rig";
    const char *other_absolute = absolute_in(&a, dir, "modules/M/module.rig");
#else
    String link = str(in_directory(&a, dir, "link"));
    unlink(string_cstr(&a, link));
    CHECK(symlink("modules/m", string_cstr(&a, link)) == 0);
    const char *other = "link/module.rig";
    const char *other_absolute = absolute_in(&a, dir, "link/module.rig");
#endif
    const char *real_absolute = absolute_in(&a, dir, "modules/m/module.rig");
    for (s64 order = 0; order < 2; order++) {
        Diagnostics d = {};
        String text = order == 0 ? string_printf(&a, "#load \"%s\";\n#import \"m\";\nmain :: () {}\n", other)
                                 : string_printf(&a, "#import \"m\";\n#load \"%s\";\nmain :: () {}\n", other);
        Ast_File *tree = load_main_importing(&a, &d, dir, string_cstr(&a, text), &places);
        String expected =
            order == 0 ? string_printf(&a,
                                       "2:9: '%s' is loaded by both the program and m; a file belongs to one module\n",
                                       other_absolute)
                       : string_printf(&a,
                                       "2:7: '%s' is loaded by both m and the program; a file belongs to one module\n",
                                       real_absolute);
        CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
        CHECK(tree->lost_a_file);
        CHECK_EQ(d.files.count, 2);
        CHECK_EQ(tree->scopes.count, order == 0 ? 1 : 2);
        CHECK_EQ(tree->loads.count, 2);
        if (tree->loads.count == 2) {
            CHECK_EQ(tree->loads[0]->file, 1);
            CHECK_EQ(tree->loads[0]->imports, order == 0 ? -1 : 1);
            CHECK_EQ(tree->loads[1]->file, -1);
            CHECK_EQ(tree->loads[1]->imports, -1);
        }
        if (tree->file_scope.count == 2) CHECK_EQ(tree->file_scope[1], order == 0 ? 0 : 1);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(file_loaded_from_two_scopes) {
    // shared.rig is the program's, read at the main file's #load, before m's
    // module.rig is parsed, whose #load of it is then the one error, at its
    // string, naming the file by its absolute path; that load fails, and the
    // program lacks a file, so checking says nothing more.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "file_loaded_from_two_scopes");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "modules", "modules/m");
    write_source(&a, dir, "modules/m/module.rig", "#load \"../../shared.rig\";\nm :: () { shared(); }\n");
    write_source(&a, dir, "shared.rig", "shared :: () {}\n");
    Ast_File *tree = load_main_importing(&a, &d, dir,
                                         "#import \"m\";\n#load \"shared.rig\";\nmain :: () { shared(); m(); }\n",
                                         &places);
    String expected = string_printf(
        &a, "1:7: '%s' is loaded by both the program and m; a file belongs to one module\n",
        absolute_in(&a, dir, "shared.rig"));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) CHECK_EQ(d.messages[0].pos.file, 1);
    CHECK(tree->lost_a_file);
    Ast_Load *load = load_in(tree, 1, "../../shared.rig");
    CHECK(load != nullptr);
    if (load) {
        CHECK_EQ(load->file, -1);
        CHECK_EQ(load->imports, -1);
    }
    check(tree, &a, &d);
    CHECK_EQ(d.messages.count, 1);
    diag_free(&d);
    arena_free(&a);
}

TEST(file_loaded_by_two_modules) {
    // The main file imports a and b, whose module.rigs each #load the
    // place's shared.rig: a's reads it first, so it's a's, and b's #load of
    // it is the one error, at its string, naming both modules; that load
    // fails.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = load_test_directory(&a, "file_loaded_by_two_modules");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "a", "#load \"../shared.rig\";\na :: 1;\n");
    write_module(&a, places.places[0], "b", "#load \"../shared.rig\";\nb :: 1;\n");
    String shared = string_printf(&a, STR_FMT "%cshared.rig", STR_ARG(places.places[0]), SEPARATOR);
    CHECK(os_write_file(shared, str("shared :: 1;\n")));
    Ast_File *tree = load_main_importing(&a, &d, dir, "#import \"a\";\n#import \"b\";\nmain :: () {}\n", &places);
    String expected = string_printf(
        &a, "1:7: '" STR_FMT "' is loaded by both a and b; a file belongs to one module\n", STR_ARG(shared));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.messages.count, 1);
    if (d.messages.count == 1) CHECK_EQ(d.messages[0].pos.file, 2);
    CHECK(tree->lost_a_file);
    Ast_Load *load = load_in(tree, 2, "../shared.rig");
    CHECK(load != nullptr);
    if (load) {
        CHECK_EQ(load->file, -1);
        CHECK_EQ(load->imports, -1);
    }
    diag_free(&d);
    arena_free(&a);
}

TEST(own_file_that_is_a_modules_imports_the_programs_scope) {
    // The main file, and a workspace's further file, are the program's even
    // when one is a module's module.rig: an #import of that module then
    // imports the program's scope, the one file, read once, and no scope of
    // the module's is made. Here m's module.rig is the main file, and x.rig,
    // which it loads, imports m.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "own_file_that_is_a_modules_imports_the_programs_scope");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "m", "#load \"x.rig\";\nm :: 1;\n");
    CHECK(os_write_file(str(module_file(&a, places.places[0], "m", "x.rig")), str("#import \"m\";\nx :: 1;\n")));
    Load_Options options = no_preload_options();
    options.modules = &places;
    {
        Diagnostics d = {};
        const char *main_file = module_file(&a, places.places[0], "m", "module.rig");
        Ast_File *tree = load_program(&a, &d, str(main_file), str("#load \"x.rig\";\nm :: 1;\n"), &options);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, 2);
        CHECK_EQ(tree->scopes.count, 1);
        CHECK_EQ(tree->file_scope.count, 2);
        for (s64 f = 0; f < tree->file_scope.count; f++) CHECK_EQ(tree->file_scope[f], 0);
        Ast_Load *import = load_in(tree, 1, "m");
        CHECK(import != nullptr);
        if (import) {
            CHECK_EQ(import->file, 0);
            CHECK_EQ(import->imports, 0);
        }
        diag_free(&d);
    }

    // Here n's module.rig is a further file, and the main file imports n.
    {
        Diagnostics d = {};
        write_module(&a, places.places[0], "n", "n :: 1;\n");
        const char *further = module_file(&a, places.places[0], "n", "module.rig");
        array_add(&options.more_files, str(further));
        array_add(&options.more_texts, str("n :: 1;\n"));
        write_source(&a, dir, "main.rig", "#import \"n\";\nmain :: () {}\n");
        Ast_File *tree = load_program(&a, &d, str(in_directory(&a, dir, "main.rig")),
                                      str("#import \"n\";\nmain :: () {}\n"), &options);
        CHECK_STR(messages(&a, &d), "");
        CHECK_EQ(d.files.count, 2);
        CHECK_EQ(tree->scopes.count, 1);
        if (tree->file_scope.count == 2) CHECK_EQ(tree->file_scope[1], 0);
        Ast_Load *import = load_in(tree, 0, "n");
        CHECK(import != nullptr);
        if (import) {
            CHECK_EQ(import->file, 1);
            CHECK_EQ(import->imports, 0);
        }
        array_free(&options.more_files);
        array_free(&options.more_texts);
        diag_free(&d);
    }
    arena_free(&a);
}

TEST(workspace_uses_the_given_project) {
    // A workspace's program is given its build program's project, p, so
    // p/q/main.rig's #import "util" finds p/modules/util, though p/q has a
    // lock of its own, which isn't read, and modules of its own. The project
    // used is the one given.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "workspace_uses_the_given_project");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/util", "p/q", "p/q/modules", "p/q/modules/util");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\n");
    write_source(&a, dir, "p/modules/util/module.rig", "util :: 1;\n");
    write_source(&a, dir, "p/q/rig.lock", "rig.lock 1\nmodule util\n");
    write_source(&a, dir, "p/q/module.rig", "not_this_util :: 1;\n");
    write_source(&a, dir, "p/q/modules/util/module.rig", "not_this_util :: 1;\n");
    Project project = {};
    String why = {};
    CHECK(project_find(&a, str(in_directory(&a, dir, "p/build.rig")), &project, &why));
    Diagnostics d = {};
    Project found = {};
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.project = &project;
    options.project_found = &found;
    load_program(&a, &d, str(in_directory(&a, dir, "p/q/main.rig")), str("#import \"util\";\nmain :: () {}\n"),
                 &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, absolute_in(&a, dir, "p/modules/util/module.rig"));
    CHECK_STR(found.directory, absolute_in(&a, dir, "p"));
    CHECK_STR(found.lock_path, absolute_in(&a, dir, "p/rig.lock"));
    diag_free(&d);

    // Without it, the program's own: p/q, with its own module util.
    d = {};
    found = {};
    options.project = nullptr;
    load_program(&a, &d, str(in_directory(&a, dir, "p/q/main.rig")), str("#import \"util\";\nmain :: () {}\n"),
                 &options);
    CHECK_STR(messages(&a, &d), "");
    if (d.files.count == 2) CHECK_STR(d.files[1].path, absolute_in(&a, dir, "p/q/module.rig"));
    CHECK_STR(found.directory, absolute_in(&a, dir, "p/q"));
    CHECK_STR(found.own_module, "util");
    diag_free(&d);
    arena_free(&a);
}

TEST(workspace_keeps_the_lock) {
    // A build program's project, whose lock has a dependency, found with its
    // cache, is given to a workspace whose main file is elsewhere, with no
    // cache of its own given: its #import "json" is the build program's
    // cache's, and its project is the one given, the cache and the lock's
    // dependencies, their via lists too, with it. json is a direct line,
    // which the program may import; utf8's via is there to be copied.
    Arena a = arena_make();
    String dir = load_test_directory(&a, "workspace_keeps_the_lock");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "w", "cache", "cache/" LOCK_SUM("0f"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\njson https://x/rig-json v0.1.0 " LOCK_SUM("0f") "\nutf8 https://x/rig-utf8 v1.2.0 "
                 LOCK_SUM("0e") " via a,b\n");
    write_source(&a, dir, "cache/" LOCK_SUM("0f") "/module.rig", "json :: 1;\n");
    Diagnostics d = {};
    Project build = {};
    Load_Options options = no_preload_options();
    options.modules = &places;
    options.cache = str(absolute_in(&a, dir, "cache"));
    options.project_found = &build;
    load_program(&a, &d, str(in_directory(&a, dir, "p/build.rig")), str("main :: () {}\n"), &options);
    CHECK_STR(messages(&a, &d), "");
    CHECK_STR(build.cache, absolute_in(&a, dir, "cache"));
    diag_free(&d);

    d = {};
    Project found = {};
    Load_Options workspace = no_preload_options();
    workspace.modules = &places;
    workspace.project = &build;
    workspace.project_found = &found;
    load_program(&a, &d, str(in_directory(&a, dir, "w/main.rig")), str("#import \"json\";\nmain :: () {}\n"),
                 &workspace);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(d.files.count, 2);
    if (d.files.count == 2) CHECK_STR(d.files[1].path, absolute_in(&a, dir, "cache/" LOCK_SUM("0f") "/module.rig"));
    CHECK_STR(found.directory, absolute_in(&a, dir, "p"));
    CHECK_STR(found.cache, absolute_in(&a, dir, "cache"));
    CHECK_EQ(found.dependencies.count, 2);
    if (found.dependencies.count == 2) {
        check_dependency(&a, found.dependencies.data[0], "json", "https://x/rig-json", "v0.1.0", LOCK_SUM("0f"), "",
                         2);
        check_dependency(&a, found.dependencies.data[1], "utf8", "https://x/rig-utf8", "v1.2.0", LOCK_SUM("0e"),
                         "a,b", 3);
    }
    diag_free(&d);
    arena_free(&a);
}
