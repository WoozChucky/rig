// test_lsp_programs.cpp: the programs of rig lsp's workspace
// (src/lsp_programs.h, issue #311). Each case writes a workspace under
// .build/tests/lsp/NAME (no rig.lock is above it in Rig's repository),
// scans it as the server does, and holds its programs, a line each, to
// what they must be: a library project, as rig-json is; each mode, and
// main where it counts and where it doesn't; a file loaded in an #if
// branch; a project's modules/, a vendored copy among them, with no lock
// and made later; directories starting with '.', rig's module places and
// the cache; the order; two projects in one folder; a cycle of #loads,
// through a project's own module and the main setting's file too; the
// main setting; the own module's import finding modules/NAME; imports
// looked up from the main file's project, from a loaded file in a
// subdirectory and from a module's other files; a link to a directory; the
// programs as files change, are made and deleted, and a rig.lock changes;
// the open documents the scan doesn't hold; the programs a file belongs
// to; the exclude setting and its globs, a folder's covering its contents
// and the directories they leave out not walked. Then the server's own:
// the programs in its log as the scan comes in, as a document opens and
// closes, a watched file changes and the settings and folders do, with no
// folder, and while a scan runs; a scan of a big tree stopped by the exit,
// the input's end and a folder change; folders created, renamed and
// deleted.

#include "test.h"

#include "../../src/lsp.h"

// The folder .build/tests/lsp/NAME, emptied, made again, and absolute.
static String programs_folder(Arena *a, const char *name) {
    String relative = string_printf(a, ".build/tests/lsp/%s", name);
    CHECK(os_remove_tree(relative));
    CHECK(os_make_directories(relative));
    return path_absolute(a, os_current_directory(a), relative, HOST_IS_WINDOWS);
}

// FOLDER/RELATIVE ('/' between names), with the host's separators.
static String programs_path(Arena *a, String folder, const char *relative) {
    return path_absolute(a, folder, str(relative), HOST_IS_WINDOWS);
}

// Writes FOLDER/RELATIVE, the directories on the way made.
static void programs_write(Arena *a, String folder, const char *relative, const char *text) {
    String path = programs_path(a, folder, relative);
    CHECK(os_make_directories(path_directory(path, HOST_IS_WINDOWS)));
    CHECK(os_write_file(path, str(text)));
}

// Writes each of `files`, pairs of a relative path and its text.
static void programs_write_all(Arena *a, String folder, const char *const *files, s64 count) {
    for (s64 i = 0; i + 1 < count; i += 2) programs_write(a, folder, files[i], files[i + 1]);
}

// x before y, byte by byte, a shorter one first when it's the other's
// start: -1, 0 or 1.
static int programs_compare(String x, String y) {
    s64 n = x.count < y.count ? x.count : y.count;
    int c = n ? memcmp(x.data, y.data, (size_t)n) : 0;
    if (c) return c < 0 ? -1 : 1;
    return x.count < y.count ? -1 : x.count > y.count ? 1 : 0;
}

// `path` relative to `folder`, '/' between names; a path outside it whole.
static String programs_relative(Arena *a, String folder, String path) {
    if (path.count <= folder.count + 1 || memcmp(path.data, folder.data, (size_t)folder.count) != 0) return path;
    String rest = string_copy(a, string_slice(path, folder.count + 1, path.count - folder.count - 1));
    for (s64 i = 0; i < rest.count; i++) {
        if (rest.data[i] == '\\') ((u8 *)rest.data)[i] = '/';
    }
    return rest;
}

// The workspace's programs, a line each: `MODE MAIN: FILE, FILE`, the
// paths relative to `folder`, the files sorted. A file is named by its
// scanned path (a key is folded: upper case on Windows), the main file of
// a program the scan doesn't hold by its own.
static String programs_dump(Arena *a, Lsp_Workspace *w, String folder) {
    String dump = string_printf(a, "");
    for (s64 i = 0; i < w->programs.count; i++) {
        Lsp_Program *p = &w->programs[i];
        Array<String> names = {};
        for (s64 k = 0; k < p->files.count; k++) {
            Scanned_File **f = table_get(&w->files, p->files[k]);
            String path = f && *f ? (*f)->path : string_eq(p->files[k], p->key) ? p->main : p->files[k];
            String name = programs_relative(a, folder, path);
            // Into its place among those before it.
            array_add(&names, name);
            for (s64 j = names.count - 1; j > 0 && programs_compare(names[j - 1], names[j]) > 0; j--) {
                String t = names[j - 1];
                names[j - 1] = names[j];
                names[j] = t;
            }
        }
        dump = string_printf(a, STR_FMT "%s " STR_FMT ":", STR_ARG(dump), program_mode_name(p->mode),
                             STR_ARG(programs_relative(a, folder, p->main)));
        for (s64 k = 0; k < names.count; k++) {
            dump = string_printf(a, STR_FMT "%s " STR_FMT, STR_ARG(dump), k ? "," : "", STR_ARG(names[k]));
        }
        dump = string_printf(a, STR_FMT "\n", STR_ARG(dump));
        array_free(&names);
    }
    return dump;
}

// The ids, space-separated.
static String programs_ids(Arena *a, Array<s64> ids) {
    String text = string_printf(a, "");
    for (s64 i = 0; i < ids.count; i++) {
        text = string_printf(a, STR_FMT "%s%lld", STR_ARG(text), i ? " " : "", (long long)ids[i]);
    }
    return text;
}

// A workspace under test: one folder, and the settings and open documents
// it's given, kept here for the workspace's views.
struct Programs_Test {
    Arena a;
    String folder;
    Array<String> folders;
    Array<String> mains;
    Array<String> exclude;
    Array<String> open;
    Lsp_Workspace w;
    Array<s64> added, removed;
};

// Makes `t` for the folder `name`, emptied, which the caller then fills.
static void programs_begin(Programs_Test *t, const char *name) {
    *t = {};
    t->a = arena_make();
    t->folder = programs_folder(&t->a, name);
    array_add(&t->folders, t->folder);
    workspace_make(&t->w);
}

// Scans the folder, as the scan thread does, and works the programs out:
// their dump.
static String programs_scan(Programs_Test *t) {
    t->w.folders = t->folders;
    t->w.mains = t->mains;
    t->w.exclude = t->exclude;
    Scan_Result r = {};
    scan_folders(t->folders, t->exclude, &t->w.places, t->w.cache, t->w.max_files, nullptr, &r);
    CHECK(!r.capped);
    workspace_take_scan(&t->w, &r);
    CHECK_EQ(r.files.count, 0);
    CHECK(!r.projects);
    t->added.count = 0;
    t->removed.count = 0;
    workspace_programs(&t->w, t->open, &t->added, &t->removed);
    return programs_dump(&t->a, &t->w, t->folder);
}

// Works the programs out again, after a change: their dump. *changed is
// what workspace_programs said.
static String programs_again(Programs_Test *t, bool *changed) {
    t->w.mains = t->mains;
    t->added.count = 0;
    t->removed.count = 0;
    *changed = workspace_programs(&t->w, t->open, &t->added, &t->removed);
    return programs_dump(&t->a, &t->w, t->folder);
}

static void programs_end(Programs_Test *t) {
    workspace_free(&t->w);
    array_free(&t->folders);
    array_free(&t->mains);
    array_free(&t->exclude);
    array_free(&t->open);
    array_free(&t->added);
    array_free(&t->removed);
    arena_free(&t->a);
}

// rig-json's shape: a project whose own module is json, with a test
// program that imports it and loads the files of #test procedures.
static const char *const LIBRARY_PROJECT[] = {
    "rig.lock", "rig.lock 1\nmodule json\n",
    "module.rig", "#load \"src/parse.rig\";\n",
    "src/parse.rig", "parse :: () {}\n",
    "tests/main.rig", "#import \"json\";\n#load \"parse_tests.rig\";\n",
    "tests/parse_tests.rig", "test_parse :: (t: *int) #test {}\n",
};

TEST(programs_of_a_library_project) {
    Programs_Test t = {};
    programs_begin(&t, "programs_of_a_library_project");
    programs_write_all(&t.a, t.folder, LIBRARY_PROJECT, sizeof(LIBRARY_PROJECT) / sizeof(LIBRARY_PROJECT[0]));
    CHECK_STR(programs_scan(&t), "test tests/main.rig: module.rig, src/parse.rig, tests/main.rig, tests/parse_tests.rig\n"
                                 "module module.rig: module.rig, src/parse.rig\n");
    CHECK_STR(programs_ids(&t.a, t.added), "1 2");
    CHECK_EQ(t.removed.count, 0);
    // Each main file's key is its path folded.
    if (t.w.programs.count == 2) {
        CHECK_STR(t.w.programs[0].main, string_cstr(&t.a, programs_path(&t.a, t.folder, "tests/main.rig")));
        CHECK_STR(t.w.programs[0].key, string_cstr(&t.a, os_fold_case(&t.a, t.w.programs[0].main)));
    }
    programs_end(&t);
}

// scan_text's flags for the file `relative` of `folder`, as written there.
static Scanned_File programs_scan_file(Arena *a, String folder, Lsp_Projects *projects, const char *relative) {
    String path = programs_path(a, folder, relative);
    String text = {};
    CHECK(os_read_file(a, path, &text));
    Scanned_File f = {};
    scan_text(&f, path, text, projects);
    CHECK_STR(f.path, string_cstr(a, path));
    CHECK_STR(f.key, string_cstr(a, os_fold_case(a, path)));
    return f;
}

TEST(programs_modes) {
    Programs_Test t = {};
    programs_begin(&t, "programs_modes");
    const char *const files[] = {
        "a.rig", "main :: () {}\n",
        "b.rig", "#import \"Compiler\";\nbuild :: () {}\n",
        "c.rig", "#load \"c_main.rig\";\n#import \"Compiler\";\n",
        "c_main.rig", "main :: () {}\n",
        "d.rig", "#if OS == .WINDOWS {\n    main :: () {}\n} else {\n    main :: () {}\n}\n",
        "e.rig", "f :: () {\n    main :: () {}\n}\n",
        "g.rig", "// main :: () {}\nx := \"main :: ()\";\n",
        "h.rig", "/* /* */ main :: () {} */\n",
        "t.rig", "#load \"t_tests.rig\";\n",
        "t_tests.rig", "x :: () #test {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program a.rig: a.rig\n"
                                 "build b.rig: b.rig\n"
                                 "program c.rig: c.rig, c_main.rig\n"
                                 "program d.rig: d.rig\n"
                                 "program e.rig: e.rig\n"
                                 "program g.rig: g.rig\n"
                                 "program h.rig: h.rig\n"
                                 "test t.rig: t.rig, t_tests.rig\n");

    // What each file says of itself.
    Lsp_Projects *projects = lsp_projects_make();
    struct {
        const char *name;
        bool main, tests, compiler;
    } flags[] = {
        {"a.rig", true, false, false},  {"b.rig", false, false, true},       {"c.rig", false, false, true},
        {"c_main.rig", true, false, false}, {"d.rig", true, false, false},   {"e.rig", false, false, false},
        {"g.rig", false, false, false}, {"h.rig", false, false, false},      {"t.rig", false, false, false},
        {"t_tests.rig", false, true, false},
    };
    for (auto &expected : flags) {
        Scanned_File f = programs_scan_file(&t.a, t.folder, projects, expected.name);
        if (f.declares_main != expected.main || f.has_tests != expected.tests ||
            f.imports_compiler != expected.compiler) {
            fprintf(stderr, "  %s: main %d, tests %d, compiler %d\n", expected.name, f.declares_main, f.has_tests,
                    f.imports_compiler);
            test_fail(__FILE__, __LINE__, "programs_modes' flags");
        }
        scanned_file_free(&f);
    }

    // What a file reaches: c.rig's #load, absolute, and its import's name,
    // which a project of its own could have a module of.
    Scanned_File c = programs_scan_file(&t.a, t.folder, projects, "c.rig");
    CHECK_EQ(c.loads.count, 1);
    if (c.loads.count == 1) CHECK_STR(c.loads[0], string_cstr(&t.a, programs_path(&t.a, t.folder, "c_main.rig")));
    CHECK_EQ(c.imports.count, 1);
    if (c.imports.count == 1) CHECK_STR(c.imports[0], "Compiler");
    CHECK_STR(c.project, string_cstr(&t.a, t.folder));
    CHECK(!c.project_module);
    CHECK(!c.modules_module);
    scanned_file_free(&c);
    lsp_projects_free(projects);
    programs_end(&t);
}

TEST(programs_main_in_branches) {
    // main in an #if's branch at the top level counts, after else #if and
    // in an #if inside such a branch too; in a branch inside a procedure,
    // or in a struct, it doesn't, nor main without its ::. An #if's
    // branches, closed, leave the top level as it was.
    Lsp_Projects *projects = lsp_projects_make();
    Arena a = arena_make();
    String folder = programs_folder(&a, "programs_main_in_branches");
    struct {
        const char *text;
        bool main;
    } cases[] = {
        {"#if A {\n} else #if B {\n    main :: () {}\n}\n", true},
        {"#if A { #if B { main :: () {} } }\n", true},
        {"f :: () {\n    #if A { main :: () {} }\n}\n", false},
        {"S :: struct { main :: 1; }\n", false},
        {"main := 1;\n", false},
        {"#if A { f :: () {} } else { g :: () { main :: () {} } }\n", false},
        {"f :: () {}\n#if A {} else {}\nmain :: () {}\n", true},
    };
    for (auto &c : cases) {
        String path = programs_path(&a, folder, "x.rig");
        Scanned_File f = {};
        scan_text(&f, path, str(c.text), projects);
        if (f.declares_main != c.main) {
            fprintf(stderr, "  %s: declares_main %d\n", c.text, f.declares_main);
            test_fail(__FILE__, __LINE__, "programs_main_in_branches");
        }
        scanned_file_free(&f);
    }
    lsp_projects_free(projects);
    arena_free(&a);
}

TEST(programs_loaded_in_a_branch) {
    Programs_Test t = {};
    programs_begin(&t, "programs_loaded_in_a_branch");
    const char *const files[] = {
        "main.rig", "#if OS == .LINUX { #load \"linux.rig\"; }\nmain :: () {}\n",
        "linux.rig", "x :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: linux.rig, main.rig\n");
    programs_end(&t);
}

TEST(programs_of_modules) {
    Programs_Test t = {};
    programs_begin(&t, "programs_of_modules");
    const char *const files[] = {
        "rig.lock", "rig.lock 1\n",
        "main.rig", "#import \"shapes\";\nmain :: () {}\n",
        "modules/shapes/module.rig", "#load \"circle.rig\";\n",
        "modules/shapes/circle.rig", "circle :: () {}\n",
        "modules/unused/module.rig", "u :: 1;\n",
        "modules/json/.rig-vendor", "",
        "modules/json/module.rig", "j :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig, modules/shapes/circle.rig, modules/shapes/module.rig\n"
                                 "module modules/unused/module.rig: modules/unused/module.rig\n");
    // The vendored copy is no file of the project's, and a library's; its
    // text, scanned again as for an open document, stays out.
    String vendored = programs_path(&t.a, t.folder, "modules/json/module.rig");
    CHECK(!table_get(&t.w.files, os_fold_case(&t.a, vendored)));
    CHECK(workspace_is_library(&t.w, vendored));
    CHECK(!workspace_is_library(&t.w, programs_path(&t.a, t.folder, "modules/unused/module.rig")));
    workspace_rescan_file(&t.w, vendored, str("j :: 1;\n"), true);
    CHECK(!table_get(&t.w.files, os_fold_case(&t.a, vendored)));
    bool changed = true;
    CHECK_STR(programs_again(&t, &changed),
              "program main.rig: main.rig, modules/shapes/circle.rig, modules/shapes/module.rig\n"
              "module modules/unused/module.rig: modules/unused/module.rig\n");
    CHECK(!changed);
    programs_end(&t);
}

TEST(programs_of_modules_without_a_lock) {
    // No rig.lock: a module.rig in modules/NAME/ is a module of a program
    // in the directory above modules/, so its imports are looked for in
    // that directory's modules/, as the compiler looks for them from the
    // main file's.
    Programs_Test t = {};
    programs_begin(&t, "programs_of_modules_without_a_lock");
    const char *const files[] = {
        "main.rig", "#import \"paint\";\nmain :: () {}\n",
        "modules/paint/module.rig", "#import \"measure\";\n",
        "modules/measure/module.rig", "m :: 1;\n",
        "modules/unused/module.rig", "u :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t),
              "program main.rig: main.rig, modules/measure/module.rig, modules/paint/module.rig\n"
              "module modules/unused/module.rig: modules/unused/module.rig\n");
    programs_end(&t);
}

TEST(programs_imports_from_the_main_files_project) {
    // Every import of a program is looked for from its main file's project,
    // as the compiler looks for it, whichever of its files it's in: with no
    // rig.lock, a file in a directory below the main file's imports from
    // the main file's modules/, as do a module's other files.
    Programs_Test t = {};
    programs_begin(&t, "programs_imports_from_the_main_files_project");
    const char *const files[] = {
        "main.rig", "#import \"paint\";\n#load \"src/x.rig\";\nmain :: () {}\n",
        "src/x.rig", "#import \"greet\";\nhello :: () {}\n",
        "modules/greet/module.rig", "hi :: () {}\n",
        "modules/paint/module.rig", "#load \"draw.rig\";\n",
        "modules/paint/draw.rig", "#import \"measure\";\n",
        "modules/measure/module.rig", "m :: 1;\n",
        "modules/unused/module.rig", "#load \"more.rig\";\n",
        "modules/unused/more.rig", "#import \"greet\";\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t),
              "program main.rig: main.rig, modules/greet/module.rig, modules/measure/module.rig, "
              "modules/paint/draw.rig, modules/paint/module.rig, src/x.rig\n"
              "module modules/unused/module.rig: modules/greet/module.rig, modules/unused/module.rig, "
              "modules/unused/more.rig\n");
    programs_end(&t);

    // A file of another project that the main file loads imports from the
    // main file's project too: sub's own modules/greet is no module of the
    // program's, but a module of sub's of its own.
    programs_begin(&t, "programs_imports_from_the_main_files_project_not_its_own");
    const char *const nested[] = {
        "main.rig", "#load \"sub/x.rig\";\nmain :: () {}\n",
        "modules/greet/module.rig", "hi :: () {}\n",
        "sub/rig.lock", "rig.lock 1\n",
        "sub/x.rig", "#import \"greet\";\n",
        "sub/modules/greet/module.rig", "other :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, nested, sizeof(nested) / sizeof(nested[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig, modules/greet/module.rig, sub/x.rig\n"
                                 "module sub/modules/greet/module.rig: sub/modules/greet/module.rig\n");
    programs_end(&t);
}

TEST(programs_imports_of_a_module_with_a_lock) {
    // A module with a rig.lock of its own is still a file of its
    // importer's program, whose project its #imports are looked for in, as
    // the compiler looks for them: main.rig's Foo finds the top modules/Bar,
    // which is no module of its own then; Foo's own lock makes it a project
    // of its own whose own module it is, checked as a module, whose Bar is
    // its own modules/Bar.
    Programs_Test t = {};
    programs_begin(&t, "programs_imports_of_a_module_with_a_lock");
    const char *const files[] = {
        "main.rig", "#import \"Foo\";\nmain :: () {}\n",
        "modules/Foo/rig.lock", "rig.lock 1\nmodule Foo\n",
        "modules/Foo/module.rig", "#import \"Bar\";\n",
        "modules/Bar/module.rig", "b :: 1;\n",
        "modules/Foo/modules/Bar/module.rig", "c :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig, modules/Bar/module.rig, modules/Foo/module.rig\n"
                                 "module modules/Foo/module.rig: modules/Foo/module.rig, "
                                 "modules/Foo/modules/Bar/module.rig\n");
    programs_end(&t);

    // With no modules/Bar of Foo's own, and a lock above main.rig too.
    programs_begin(&t, "programs_imports_of_a_module_with_a_lock_sibling");
    const char *const sibling[] = {
        "rig.lock", "rig.lock 1\n",
        "main.rig", "#import \"Foo\";\nmain :: () {}\n",
        "modules/Foo/rig.lock", "rig.lock 1\nmodule Foo\n",
        "modules/Foo/module.rig", "#import \"Bar\";\n",
        "modules/Bar/module.rig", "b :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, sibling, sizeof(sibling) / sizeof(sibling[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig, modules/Bar/module.rig, modules/Foo/module.rig\n"
                                 "module modules/Foo/module.rig: modules/Foo/module.rig\n");
    programs_end(&t);
}

TEST(programs_imports_of_a_library_copy) {
    // modules/Json, with no vendor marker, is the copy of the lock's direct
    // line Json: the library's, whose #imports are looked for on the
    // library's side, as the compiler looks for them, which sees no
    // module Other there (only the names its own lock gives, and rig's
    // places). So modules/Other is no file of main.rig's program, and a
    // module of its own.
    Programs_Test t = {};
    programs_begin(&t, "programs_imports_of_a_library_copy");
    const char *const files[] = {
        "rig.lock", ("rig.lock 1\nJson https://example.com/json v1.0.0 "
                     "sha256-0000000000000000000000000000000000000000000000000000000000000000\n"),
        "main.rig", "#import \"Json\";\nmain :: () {}\n",
        "modules/Json/module.rig", "#import \"Other\";\n",
        "modules/Other/module.rig", "o :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig, modules/Json/module.rig\n"
                                 "module modules/Other/module.rig: modules/Other/module.rig\n");
    programs_end(&t);
}

TEST(programs_own_module_excluded) {
    // The project's own module is PROJECT/module.rig whenever it's there,
    // as the compiler finds it, the exclude setting leaving it out or not:
    // an import of its name never falls back to modules/NAME then, which
    // is a module of its own.
    Programs_Test t = {};
    programs_begin(&t, "programs_own_module_excluded");
    const char *const files[] = {
        "rig.lock", "rig.lock 1\nmodule App\n",
        "module.rig", "a :: 1;\n",
        "main.rig", "#import \"App\";\nmain :: () {}\n",
        "modules/App/module.rig", "b :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    array_add(&t.exclude, str("module.rig"));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n"
                                 "module modules/App/module.rig: modules/App/module.rig\n");
    programs_end(&t);
}

TEST(programs_import_of_program) {
    // `program` is no module's name, as the compiler has it (it names the
    // program's own scope): #import "program" reaches nothing, so
    // modules/program is a module of its own.
    Programs_Test t = {};
    programs_begin(&t, "programs_import_of_program");
    const char *const files[] = {
        "main.rig", "#import \"program\";\nmain :: () {}\n",
        "modules/program/module.rig", "p :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n"
                                 "module modules/program/module.rig: modules/program/module.rig\n");
    programs_end(&t);
}

TEST(programs_keep_the_scanned_spelling) {
    // On Windows, a file's text scanned again under a path in another case
    // (an open document's URI) is the same file, and keeps the spelling the
    // scan found it by: its program's main file is named so still.
    if (!HOST_IS_WINDOWS) return;
    Programs_Test t = {};
    programs_begin(&t, "programs_keep_the_scanned_spelling");
    programs_write(&t.a, t.folder, "Main.rig", "main :: () {}\n");
    CHECK_STR(programs_scan(&t), "program Main.rig: Main.rig\n");
    String shouted = string_printf(&t.a, STR_FMT "\\MAIN.RIG", STR_ARG(t.folder));
    workspace_rescan_file(&t.w, shouted, str("main :: () {}\n"), true);
    bool changed = true;
    CHECK_STR(programs_again(&t, &changed), "program Main.rig: Main.rig\n");
    CHECK(!changed);
    programs_end(&t);
}

TEST(programs_of_modules_made_later) {
    // An import reaches a module made after its file was scanned, once the
    // module is; and only a module whose directory is named as the import
    // names it, byte for byte, as the compiler finds it, on Windows too.
    Programs_Test t = {};
    programs_begin(&t, "programs_of_modules_made_later");
    const char *const files[] = {
        "rig.lock", "rig.lock 1\n",
        "main.rig", "#import \"shapes\";\nmain :: () {}\n",
        "other.rig", "#import \"Paint\";\nmain :: () {}\n",
        "modules/paint/module.rig", "p :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n"
                                 "module modules/paint/module.rig: modules/paint/module.rig\n"
                                 "program other.rig: other.rig\n");
    String shapes = programs_path(&t.a, t.folder, "modules/shapes/module.rig");
    programs_write(&t.a, t.folder, "modules/shapes/module.rig", "s :: 1;\n");
    workspace_rescan_file(&t.w, shapes, str("s :: 1;\n"), true);
    bool changed = false;
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig, modules/shapes/module.rig\n"
                                            "module modules/paint/module.rig: modules/paint/module.rig\n"
                                            "program other.rig: other.rig\n");
    CHECK(changed);
    // Deleted, and made again.
    CHECK(os_remove_tree(path_directory(shapes, HOST_IS_WINDOWS)));
    workspace_rescan_file(&t.w, shapes, {}, false);
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig\n"
                                            "module modules/paint/module.rig: modules/paint/module.rig\n"
                                            "program other.rig: other.rig\n");
    programs_write(&t.a, t.folder, "modules/shapes/module.rig", "s :: 1;\n");
    workspace_rescan_file(&t.w, shapes, str("s :: 1;\n"), true);
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig, modules/shapes/module.rig\n"
                                            "module modules/paint/module.rig: modules/paint/module.rig\n"
                                            "program other.rig: other.rig\n");
    programs_end(&t);
}

TEST(programs_skip_dot_directories) {
    Programs_Test t = {};
    programs_begin(&t, "programs_skip_dot_directories");
    const char *const files[] = {
        ".build/x.rig", "main :: () {}\n",
        ".git/y.rig", "main :: () {}\n",
        "main.rig", "main :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n");
    // A file there, scanned again as for an open document, stays out.
    String hidden = programs_path(&t.a, t.folder, ".build/x.rig");
    workspace_rescan_file(&t.w, hidden, str("main :: () {}\n"), true);
    CHECK(!table_get(&t.w.files, os_fold_case(&t.a, hidden)));
    bool changed = true;
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig\n");
    CHECK(!changed);
    programs_end(&t);
}

TEST(programs_skip_places) {
    // Rig's module places and the cache, when a folder holds them, are
    // libraries': the scan leaves them out, and so does a file's rescan.
    Programs_Test t = {};
    programs_begin(&t, "programs_skip_places");
    const char *const files[] = {
        "lib/x/module.rig", "x :: 1;\n",
        "cache/y.rig", "main :: () {}\n",
        "main.rig", "main :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    t.w.places.places[0] = programs_path(&t.a, t.folder, "lib");
    t.w.cache = programs_path(&t.a, t.folder, "cache");
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n");
    const char *const skipped[] = {"lib/x/module.rig", "cache/y.rig"};
    for (const char *relative : skipped) {
        String path = programs_path(&t.a, t.folder, relative);
        workspace_rescan_file(&t.w, path, str("main :: () {}\n"), true);
        CHECK(!table_get(&t.w.files, os_fold_case(&t.a, path)));
    }
    bool changed = true;
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig\n");
    CHECK(!changed);
    programs_end(&t);
}

TEST(programs_order) {
    // By path: byte by byte, whatever the case, on every system.
    Programs_Test t = {};
    programs_begin(&t, "programs_order");
    const char *const files[] = {
        "a.rig", "main :: () {}\n",
        "B.rig", "main :: () {}\n",
        "_x.rig", "main :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program B.rig: B.rig\n"
                                 "program _x.rig: _x.rig\n"
                                 "program a.rig: a.rig\n");
    programs_end(&t);

    // By folder first, in the workspace's order; the open documents in the
    // order they were opened.
    programs_begin(&t, "programs_order_of_folders");
    t.folders.count = 0;
    array_add(&t.folders, programs_path(&t.a, t.folder, "b"));
    array_add(&t.folders, programs_path(&t.a, t.folder, "a"));
    programs_write(&t.a, t.folder, "b/z.rig", "main :: () {}\n");
    programs_write(&t.a, t.folder, "a/a.rig", "main :: () {}\n");
    array_add(&t.open, programs_path(&t.a, t.folder, "loose/z.rig"));
    array_add(&t.open, programs_path(&t.a, t.folder, "loose/a.rig"));
    CHECK_STR(programs_scan(&t), "program b/z.rig: b/z.rig\n"
                                 "program a/a.rig: a/a.rig\n"
                                 "program loose/z.rig: loose/z.rig\n"
                                 "program loose/a.rig: loose/a.rig\n");
    programs_end(&t);
}

TEST(programs_of_two_projects) {
    Programs_Test t = {};
    programs_begin(&t, "programs_of_two_projects");
    const char *const files[] = {
        "a/rig.lock", "rig.lock 1\nmodule a\n",
        "a/module.rig", "a :: 1;\n",
        "a/main.rig", "#import \"a\";\nmain :: () {}\n",
        "b/main.rig", "main :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program a/main.rig: a/main.rig, a/module.rig\n"
                                 "program b/main.rig: b/main.rig\n"
                                 "module a/module.rig: a/module.rig\n");
    programs_end(&t);
}

TEST(programs_cycle) {
    Programs_Test t = {};
    programs_begin(&t, "programs_cycle");
    const char *const files[] = {
        "x.rig", "#load \"y.rig\";\n",
        "y.rig", "#load \"x.rig\";\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program x.rig: x.rig, y.rig\n"
                                 "program y.rig: x.rig, y.rig\n");
    programs_end(&t);

    // A cycle through the project's own module: the module's program holds
    // its files, which are no programs of their own.
    programs_begin(&t, "programs_cycle_of_a_module");
    const char *const module[] = {
        "rig.lock", "rig.lock 1\nmodule json\n",
        "module.rig", "#load \"a.rig\";\n",
        "a.rig", "#import \"json\";\n",
    };
    programs_write_all(&t.a, t.folder, module, sizeof(module) / sizeof(module[0]));
    CHECK_STR(programs_scan(&t), "module module.rig: a.rig, module.rig\n");
    programs_end(&t);

    // A module only a cycle's file imports is that cycle's programs' file,
    // no program of its own.
    programs_begin(&t, "programs_cycle_imports");
    const char *const imports[] = {
        "a.rig", "#load \"b.rig\";\n#import \"Foo\";\n",
        "b.rig", "#load \"a.rig\";\n",
        "modules/Foo/module.rig", "f :: 1;\n",
    };
    programs_write_all(&t.a, t.folder, imports, sizeof(imports) / sizeof(imports[0]));
    CHECK_STR(programs_scan(&t), "program a.rig: a.rig, b.rig, modules/Foo/module.rig\n"
                                 "program b.rig: a.rig, b.rig, modules/Foo/module.rig\n");
    programs_end(&t);

    // A cycle through the main setting's file: its program holds the
    // cycle, whose other files are no programs of their own.
    programs_begin(&t, "programs_cycle_of_the_main_setting");
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    array_add(&t.mains, programs_path(&t.a, t.folder, "x.rig"));
    CHECK_STR(programs_scan(&t), "program x.rig: x.rig, y.rig\n");
    programs_end(&t);
}

TEST(programs_own_module_in_modules) {
    // An import of the project's own module name, with no module.rig
    // beside the lock, finds modules/NAME/module.rig, as the compiler looks
    // there next (module_find); once module.rig is there, it's that.
    Programs_Test t = {};
    programs_begin(&t, "programs_own_module_in_modules");
    const char *const files[] = {
        "rig.lock", "rig.lock 1\nmodule json\n",
        "modules/json/module.rig", "j :: 1;\n",
        "tests/main.rig", "#import \"json\";\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    CHECK_STR(programs_scan(&t), "program tests/main.rig: modules/json/module.rig, tests/main.rig\n");
    Array<s64> ids = {};
    workspace_programs_of(&t.w, programs_path(&t.a, t.folder, "modules/json/module.rig"), &ids);
    CHECK_STR(programs_ids(&t.a, ids), "1");
    array_free(&ids);
    programs_write(&t.a, t.folder, "module.rig", "m :: 1;\n");
    workspace_rescan_file(&t.w, programs_path(&t.a, t.folder, "module.rig"), str("m :: 1;\n"), true);
    bool changed = false;
    CHECK_STR(programs_again(&t, &changed), "module modules/json/module.rig: modules/json/module.rig\n"
                                            "program tests/main.rig: module.rig, tests/main.rig\n"
                                            "module module.rig: module.rig\n");
    CHECK(changed);
    programs_end(&t);
}

TEST(programs_under_a_link) {
    // The walk never enters a link to a directory (on Windows a junction),
    // so a file under one is no file of the workspace's, its rescan
    // (an open document's, a watched file's) included.
    Programs_Test t = {};
    programs_begin(&t, "programs_under_a_link");
    String target = programs_folder(&t.a, "programs_under_a_link_target");
    programs_write(&t.a, target, "x.rig", "main :: () {}\n");
    programs_write(&t.a, t.folder, "main.rig", "main :: () {}\n");
    CHECK(make_directory_link(&t.a, programs_path(&t.a, t.folder, "lib"), target));
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n");
    String linked = programs_path(&t.a, t.folder, "lib/x.rig");
    CHECK(os_file_exists(linked));
    CHECK(!workspace_takes(&t.w, linked));
    CHECK(workspace_takes(&t.w, programs_path(&t.a, t.folder, "main.rig")));
    workspace_rescan_file(&t.w, linked, str("main :: () {}\n"), true);
    CHECK(!table_get(&t.w.files, os_fold_case(&t.a, linked)));
    bool changed = true;
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig\n");
    CHECK(!changed);
    programs_end(&t);
}

TEST(programs_main_setting) {
    Programs_Test t = {};
    programs_begin(&t, "programs_main_setting");
    const char *const files[] = {
        "src/main.rig", "#load \"world.rig\";\n",
        "src/world.rig", "greet :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    array_add(&t.mains, programs_path(&t.a, t.folder, "src/world.rig"));
    CHECK_STR(programs_scan(&t), "program src/main.rig: src/main.rig, src/world.rig\n"
                                 "program src/world.rig: src/world.rig\n");
    // A main file listed already keeps its place, as a program; one that
    // isn't there is still a program.
    t.mains.count = 0;
    array_add(&t.mains, programs_path(&t.a, t.folder, "src/nowhere.rig"));
    array_add(&t.mains, programs_path(&t.a, t.folder, "src/main.rig"));
    bool changed = false;
    CHECK_STR(programs_again(&t, &changed), "program src/main.rig: src/main.rig, src/world.rig\n"
                                            "program src/nowhere.rig: src/nowhere.rig\n");
    CHECK(changed);
    programs_end(&t);

    // A test program the main setting names is a program, in its place.
    programs_begin(&t, "programs_main_setting_of_a_test");
    programs_write_all(&t.a, t.folder, LIBRARY_PROJECT, sizeof(LIBRARY_PROJECT) / sizeof(LIBRARY_PROJECT[0]));
    array_add(&t.mains, programs_path(&t.a, t.folder, "tests/main.rig"));
    CHECK_STR(programs_scan(&t), "program tests/main.rig: module.rig, src/parse.rig, tests/main.rig, "
                                 "tests/parse_tests.rig\n"
                                 "module module.rig: module.rig, src/parse.rig\n");
    programs_end(&t);
}

TEST(programs_follow_changes) {
    Programs_Test t = {};
    programs_begin(&t, "programs_follow_changes");
    programs_write_all(&t.a, t.folder, LIBRARY_PROJECT, sizeof(LIBRARY_PROJECT) / sizeof(LIBRARY_PROJECT[0]));
    CHECK_STR(programs_scan(&t), "test tests/main.rig: module.rig, src/parse.rig, tests/main.rig, tests/parse_tests.rig\n"
                                 "module module.rig: module.rig, src/parse.rig\n");
    CHECK_STR(programs_ids(&t.a, t.added), "1 2");
    // Nothing changed: nothing said.
    bool changed = true;
    programs_again(&t, &changed);
    CHECK(!changed);
    CHECK_EQ(t.added.count + t.removed.count, 0);

    // A new file, first by its path.
    String extra = programs_path(&t.a, t.folder, "tests/extra.rig");
    programs_write(&t.a, t.folder, "tests/extra.rig", "main :: () {}\n");
    workspace_rescan_file(&t.w, extra, str("main :: () {}\n"), true);
    CHECK_STR(programs_again(&t, &changed), "program tests/extra.rig: tests/extra.rig\n"
                                            "test tests/main.rig: module.rig, src/parse.rig, tests/main.rig, "
                                            "tests/parse_tests.rig\n"
                                            "module module.rig: module.rig, src/parse.rig\n");
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.added), "3");
    CHECK_STR(programs_ids(&t.a, t.removed), "");

    // tests/main.rig's #load gone: it's a program now, with a new id, and
    // parse_tests.rig a test program of its own.
    programs_write(&t.a, t.folder, "tests/main.rig", "#import \"json\";\n");
    workspace_rescan_file(&t.w, programs_path(&t.a, t.folder, "tests/main.rig"), str("#import \"json\";\n"), true);
    CHECK_STR(programs_again(&t, &changed), "program tests/extra.rig: tests/extra.rig\n"
                                            "program tests/main.rig: module.rig, src/parse.rig, tests/main.rig\n"
                                            "test tests/parse_tests.rig: tests/parse_tests.rig\n"
                                            "module module.rig: module.rig, src/parse.rig\n");
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.added), "4 5");
    CHECK_STR(programs_ids(&t.a, t.removed), "1");

    // tests/extra.rig deleted.
    CHECK(os_remove_tree(extra));
    workspace_rescan_file(&t.w, extra, {}, false);
    CHECK_STR(programs_again(&t, &changed), "program tests/main.rig: module.rig, src/parse.rig, tests/main.rig\n"
                                            "test tests/parse_tests.rig: tests/parse_tests.rig\n"
                                            "module module.rig: module.rig, src/parse.rig\n");
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.added), "");
    CHECK_STR(programs_ids(&t.a, t.removed), "3");

    // The lock without its module line: json is no module of the project
    // any more, so tests/main.rig's import reaches none of its files, and
    // module.rig is a root like any other.
    programs_write(&t.a, t.folder, "rig.lock", "rig.lock 1\n");
    workspace_lock_changed(&t.w, programs_path(&t.a, t.folder, "rig.lock"));
    CHECK_STR(programs_again(&t, &changed), "program module.rig: module.rig, src/parse.rig\n"
                                            "program tests/main.rig: tests/main.rig\n"
                                            "test tests/parse_tests.rig: tests/parse_tests.rig\n");
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.added), "6");
    CHECK_STR(programs_ids(&t.a, t.removed), "2");

    // tests/main.rig loads parse_tests.rig again: its program keeps its id,
    // and parse_tests.rig's goes.
    programs_write(&t.a, t.folder, "tests/main.rig", "#load \"parse_tests.rig\";\nmain :: () {}\n");
    workspace_rescan_file(&t.w, programs_path(&t.a, t.folder, "tests/main.rig"),
                          str("#load \"parse_tests.rig\";\nmain :: () {}\n"), true);
    CHECK_STR(programs_again(&t, &changed), "program module.rig: module.rig, src/parse.rig\n"
                                            "program tests/main.rig: tests/main.rig, tests/parse_tests.rig\n");
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.added), "");
    CHECK_STR(programs_ids(&t.a, t.removed), "5");

    // A program whose files alone change, none coming or going, keeps its
    // id, and the change is said: parse_tests.rig loads src/parse.rig.
    const char *parse_tests = "#load \"../src/parse.rig\";\ntest_parse :: (t: *int) #test {}\n";
    programs_write(&t.a, t.folder, "tests/parse_tests.rig", parse_tests);
    workspace_rescan_file(&t.w, programs_path(&t.a, t.folder, "tests/parse_tests.rig"), str(parse_tests), true);
    CHECK_STR(programs_again(&t, &changed), "program module.rig: module.rig, src/parse.rig\n"
                                            "program tests/main.rig: src/parse.rig, tests/main.rig, "
                                            "tests/parse_tests.rig\n");
    CHECK(changed);
    CHECK_EQ(t.added.count + t.removed.count, 0);
    programs_end(&t);
}

TEST(programs_of_open_documents) {
    Programs_Test t = {};
    programs_begin(&t, "programs_of_open_documents");
    programs_write_all(&t.a, t.folder, LIBRARY_PROJECT, sizeof(LIBRARY_PROJECT) / sizeof(LIBRARY_PROJECT[0]));
    programs_scan(&t);
    // A document under no folder is a program of its own, last; one of
    // Basic, rig's own module, is a library's, never checked alone; a
    // document the scan holds adds nothing, and nor does one that isn't a
    // .rig file, as a rig.lock or notes a client syncs too.
    String loose = path_absolute(&t.a, os_current_directory(&t.a), str(".build/tests/lsp/elsewhere/loose.rig"),
                                 HOST_IS_WINDOWS);
    array_add(&t.open, path_absolute(&t.a, os_current_directory(&t.a), str(".build/tests/lsp/elsewhere/notes.txt"),
                                     HOST_IS_WINDOWS));
    array_add(&t.open, programs_path(&t.a, t.folder, "rig.lock"));
    String basic = path_join(&t.a, path_join(&t.a, t.w.places.places[1], str("Basic")), str("module.rig"));
    CHECK(os_file_exists(basic));
    CHECK(workspace_is_library(&t.w, basic));
    CHECK(!workspace_is_library(&t.w, loose));
    array_add(&t.open, loose);
    array_add(&t.open, basic);
    array_add(&t.open, programs_path(&t.a, t.folder, "src/parse.rig"));
    // The loose document's text, scanned again as the server does for an
    // open document, stays out of the scanned files.
    workspace_rescan_file(&t.w, loose, str("#load \"../programs_of_open_documents/src/parse.rig\";\n"), true);
    CHECK(!table_get(&t.w.files, os_fold_case(&t.a, loose)));
    bool changed = false;
    CHECK_STR(programs_again(&t, &changed),
              string_cstr(&t.a, string_printf(&t.a,
                                              "test tests/main.rig: module.rig, src/parse.rig, tests/main.rig, "
                                              "tests/parse_tests.rig\n"
                                              "module module.rig: module.rig, src/parse.rig\n"
                                              "program " STR_FMT ": " STR_FMT "\n",
                                              STR_ARG(loose), STR_ARG(loose))));
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.added), "3");
    // Closed, it's gone.
    t.open.count = 0;
    programs_again(&t, &changed);
    CHECK(changed);
    CHECK_STR(programs_ids(&t.a, t.removed), "3");
    CHECK_EQ(t.w.programs.count, 2);
    programs_end(&t);
}

TEST(programs_of_a_file) {
    Programs_Test t = {};
    programs_begin(&t, "programs_of_a_file");
    programs_write_all(&t.a, t.folder, LIBRARY_PROJECT, sizeof(LIBRARY_PROJECT) / sizeof(LIBRARY_PROJECT[0]));
    programs_scan(&t);
    Array<s64> ids = {};
    workspace_programs_of(&t.w, programs_path(&t.a, t.folder, "src/parse.rig"), &ids);
    CHECK_STR(programs_ids(&t.a, ids), "1 2");
    ids.count = 0;
    workspace_programs_of(&t.w, programs_path(&t.a, t.folder, "tests/parse_tests.rig"), &ids);
    CHECK_STR(programs_ids(&t.a, ids), "1");
    ids.count = 0;
    workspace_programs_of(&t.w, programs_path(&t.a, t.folder, "nowhere.rig"), &ids);
    CHECK_EQ(ids.count, 0);
    // On Windows a path in another case is the same file.
    if (HOST_IS_WINDOWS) {
        ids.count = 0;
        workspace_programs_of(&t.w, programs_path(&t.a, t.folder, "SRC/PARSE.RIG"), &ids);
        CHECK_STR(programs_ids(&t.a, ids), "1 2");
    }
    array_free(&ids);
    programs_end(&t);
}

// Whether `glob` matches `relative`, with `windows`' rules.
static bool glob(const char *glob, const char *relative, bool windows) {
    return lsp_glob_match(str(glob), str(relative), windows);
}

TEST(lsp_globs) {
    for (int windows = 0; windows < 2; windows++) {
        // * within one name.
        CHECK(glob("tests/*.rig", "tests/a.rig", windows));
        CHECK(!glob("tests/*.rig", "tests/x/a.rig", windows));
        CHECK(!glob("*.rig", "x/a.rig", windows));
        CHECK(glob("*", "a.rig", windows));
        CHECK(glob("a*b*.rig", "axxbyy.rig", windows));
        CHECK(!glob("a*b*.rig", "axxyy.rig", windows));
        // ** across names, none included.
        CHECK(glob("tests/**", "tests/a.rig", windows));
        CHECK(glob("tests/**", "tests/x/y/a.rig", windows));
        CHECK(!glob("tests/**", "src/a.rig", windows));
        CHECK(glob("**/gen.rig", "gen.rig", windows));
        CHECK(glob("**/gen.rig", "a/b/gen.rig", windows));
        CHECK(!glob("**/gen.rig", "a/b/gen.rigs", windows));
        CHECK(glob("a/**/b.rig", "a/b.rig", windows));
        CHECK(glob("a/**/b.rig", "a/x/y/b.rig", windows));
        CHECK(!glob("a/**/b.rig", "x/a/b.rig", windows));
        CHECK(glob("**", "a/b/c.rig", windows));
        // ? one character: é is two bytes and one character.
        CHECK(glob("t?.rig", "t1.rig", windows));
        CHECK(!glob("t?.rig", "t12.rig", windows));
        CHECK(!glob("t?.rig", "t.rig", windows));
        CHECK(glob("t?.rig", "t\xC3\xA9.rig", windows));
        // A byte that isn't part of valid UTF-8 is one character: one no
        // character starts with, and a lead byte cut short.
        CHECK(glob("t?.rig", "t\xF8.rig", windows));
        CHECK(glob("t?.rig", "t\xC3.rig", windows));
        // Anything else is itself; empty names are dropped.
        CHECK(glob("a.rig", "a.rig", windows));
        CHECK(!glob("a.rig", "b.rig", windows));
        CHECK(glob("tests//a.rig", "tests/a.rig", windows));
        // On Windows \ separates too, and the case doesn't count; on Linux
        // \ is a name's own and the case counts.
        CHECK_EQ(glob("tests\\**", "tests/a.rig", windows), windows);
        CHECK_EQ(glob("tests/**", "TESTS/A.RIG", windows), windows);
        CHECK_EQ(glob("tests\\**", "TESTS/A.RIG", windows), windows);
        CHECK_EQ(glob("tests/*.rig", "tests\\a.rig", windows), windows);
    }
    // The host's.
    CHECK_EQ(lsp_glob_match(str("tests\\**"), str("TESTS/A.RIG"), HOST_IS_WINDOWS), HOST_IS_WINDOWS);
    // On Windows the case of every letter doesn't count, as its names'
    // doesn't (os_fold_case): ÉTUDES is études there.
    CHECK_EQ(lsp_glob_match(str("\xC3\x89TUDES/**"), str("\xC3\xA9tudes/x.rig"), HOST_IS_WINDOWS), HOST_IS_WINDOWS);
    CHECK_EQ(lsp_glob_match(str("\xC3\xA9tudes/*"), str("\xC3\x89TUDES/X.RIG"), HOST_IS_WINDOWS), HOST_IS_WINDOWS);
}

TEST(programs_exclude) {
    Programs_Test t = {};
    programs_begin(&t, "programs_exclude");
    programs_write_all(&t.a, t.folder, LIBRARY_PROJECT, sizeof(LIBRARY_PROJECT) / sizeof(LIBRARY_PROJECT[0]));
    array_add(&t.exclude, str("tests/**"));
    CHECK_STR(programs_scan(&t), "module module.rig: module.rig, src/parse.rig\n");
    // An excluded file is checked alone while it's open, as a program,
    // whatever it holds.
    String parse_tests = programs_path(&t.a, t.folder, "tests/parse_tests.rig");
    array_add(&t.open, parse_tests);
    // Its text, scanned again as the server does for an open document,
    // stays out.
    workspace_rescan_file(&t.w, parse_tests, str("test_parse :: (t: *int) #test {}\n"), true);
    bool changed = false;
    CHECK_STR(programs_again(&t, &changed), "module module.rig: module.rig, src/parse.rig\n"
                                            "program tests/parse_tests.rig: tests/parse_tests.rig\n");
    CHECK(changed);
    t.open.count = 0;
    CHECK_STR(programs_again(&t, &changed), "module module.rig: module.rig, src/parse.rig\n");
    CHECK(changed);
    programs_end(&t);
}

TEST(programs_exclude_folders) {
    // A glob that matches a directory leaves out everything in it, as
    // .gitignore and VS Code's files.exclude do, and the walk doesn't enter
    // it: examples, **/node_modules, and tests/**, which matches tests
    // itself (** takes no name).
    Programs_Test t = {};
    programs_begin(&t, "programs_exclude_folders");
    const char *const files[] = {
        "main.rig", "main :: () {}\n",
        "examples/a.rig", "main :: () {}\n",
        "examples/sub/b.rig", "main :: () {}\n",
        "node_modules/c.rig", "main :: () {}\n",
        "x/node_modules/d/e.rig", "main :: () {}\n",
        "x/y.rig", "main :: () {}\n",
        "tests/t.rig", "main :: () {}\n",
        "tests/deep/u.rig", "main :: () {}\n",
        "src/tests/keep.rig", "main :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    array_add(&t.exclude, str("examples"));
    array_add(&t.exclude, str("**/node_modules"));
    array_add(&t.exclude, str("tests/**"));
    t.w.folders = t.folders;
    t.w.exclude = t.exclude;
    Scan_Result r = {};
    scan_folders(t.folders, t.exclude, &t.w.places, t.w.cache, t.w.max_files, nullptr, &r);
    // The folder, src, src/tests and x: no directory the globs leave out.
    CHECK_EQ(r.directories, 4);
    CHECK_EQ(r.files.count, 3);
    CHECK(!r.stopped);
    scan_result_free(&r);
    // Told to stop before it starts, it lists nothing.
    s32 stop = 1;
    scan_folders(t.folders, t.exclude, &t.w.places, t.w.cache, t.w.max_files, &stop, &r);
    CHECK(r.stopped);
    CHECK_EQ(r.directories, 0);
    CHECK_EQ(r.files.count, 0);
    scan_result_free(&r);
    CHECK_STR(programs_scan(&t), "program main.rig: main.rig\n"
                                 "program src/tests/keep.rig: src/tests/keep.rig\n"
                                 "program x/y.rig: x/y.rig\n");
    // A file there, scanned again as for an open document or a watched
    // file, stays out too.
    const char *const left_out[] = {"examples/a.rig", "examples/new.rig", "x/node_modules/d/e.rig", "tests/deep/u.rig"};
    for (const char *relative : left_out) {
        String path = programs_path(&t.a, t.folder, relative);
        CHECK(!workspace_takes(&t.w, path));
        workspace_rescan_file(&t.w, path, str("main :: () {}\n"), true);
        CHECK(!table_get(&t.w.files, os_fold_case(&t.a, path)));
    }
    CHECK(workspace_takes(&t.w, programs_path(&t.a, t.folder, "src/tests/keep.rig")));
    bool changed = true;
    CHECK_STR(programs_again(&t, &changed), "program main.rig: main.rig\n"
                                            "program src/tests/keep.rig: src/tests/keep.rig\n"
                                            "program x/y.rig: x/y.rig\n");
    CHECK(!changed);
    programs_end(&t);
}

// ---------------------------------------------------------------------------
// The server's, writing and logging into arrays (test_lsp.cpp's
// lsp_test_server)

// Posts `body`, a message, to `server`.
static void programs_post(Lsp_Server *server, String body) {
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_heap_copy(body), {}, nullptr});
}

// Runs the server's loop until it's idle.
static void programs_run(Lsp_Server *server) {
    lsp_post(server, {LSP_EVENT_QUIT_WHEN_IDLE, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(server), 0);
}

// A didOpen or a didClose of the file at `path`, with `text`.
static String programs_document(Arena *a, const char *method, String path, const char *text) {
    String uri = lsp_uri_from_path(a, path);
    Json_Writer w = {};
    json_write_string(&w, str(text));
    String text_json = json_take(a, &w);
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/%s\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"" STR_FMT "\",\"languageId\":\"rig\",\"version\":1,\"text\":" STR_FMT "}}}",
                         method, STR_ARG(uri), STR_ARG(text_json));
}

// An initialize of the folder at `uri`, with the `options` (JSON, none when
// empty).
static String programs_initialize(Arena *a, String uri, const char *options) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                         "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":{}%s%s}}",
                         STR_ARG(uri), *options ? ",\"initializationOptions\":" : "", options);
}

static const char *const PROGRAMS_INITIALIZED = "{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}";

// A didChangeConfiguration whose rig section is `rig` (JSON).
static String programs_configuration(Arena *a, const char *rig) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":"
                         "{\"settings\":{\"rig\":%s}}}",
                         rig);
}

// A didChangeWatchedFiles of the file at `path`, of the change's `type`
// (1 made, 2 changed, 3 deleted).
static String programs_watched(Arena *a, String path, int type) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWatchedFiles\",\"params\":"
                         "{\"changes\":[{\"uri\":\"" STR_FMT "\",\"type\":%d}]}}",
                         STR_ARG(lsp_uri_from_path(a, path)), type);
}

// Ends the server with shutdown and exit, and frees it and its output.
static void programs_server_end(Lsp_Server *server, Lsp_Test_Output *out) {
    programs_post(server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(server), 0);
    lsp_server_free(server);
    array_free(&out->written);
    array_free(&out->log);
}

TEST(lsp_programs_in_the_log) {
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_programs_in_the_log");
    programs_write(&a, folder, "main.rig", "#load \"world.rig\";\nmain :: () {}\n");
    programs_write(&a, folder, "world.rig", "greet :: () {}\n");
    // The folder by its URI, as the server has it (test_lsp.cpp's
    // lsp_settings).
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    String main = path_join(&a, folder, str("main.rig"));
    String world = path_join(&a, folder, str("world.rig"));
    String main_line = string_printf(&a, "rig lsp: program " STR_FMT "\n", STR_ARG(main));
    String world_line = string_printf(&a, "rig lsp: program " STR_FMT "\n", STR_ARG(world));

    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    // world.rig left out: main.rig is the one program, and world.rig is no
    // file of it.
    programs_post(server, string_printf(&a,
                                        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                        "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":{},"
                                        "\"initializationOptions\":{\"exclude\":[\"**/world.rig\"]}}}",
                                        STR_ARG(uri)));
    programs_post(server, str("{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}"));
    programs_run(server);
    String log = lsp_test_log_text(&out);
    CHECK(contains(log, "rig lsp: scanned 1 .rig file in 1 directory in "));
    CHECK_EQ(count_of(log, string_cstr(&a, main_line)), 1);
    CHECK_EQ(count_of(log, string_cstr(&a, world_line)), 0);
    CHECK_EQ(server->workspace.programs.count, 1);

    // Open, world.rig is checked alone; closed, it's gone again.
    programs_post(server, programs_document(&a, "didOpen", world, "greet :: () {}\n"));
    programs_run(server);
    log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, string_cstr(&a, main_line)), 2);
    CHECK_EQ(count_of(log, string_cstr(&a, world_line)), 1);
    CHECK_EQ(server->workspace.programs.count, 2);
    programs_post(server, programs_document(&a, "didClose", world, ""));
    programs_run(server);
    log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, string_cstr(&a, main_line)), 3);
    CHECK_EQ(count_of(log, string_cstr(&a, world_line)), 1);
    CHECK_EQ(server->workspace.programs.count, 1);

    // A new file, which the client says was made: a program of its own.
    programs_write(&a, folder, "extra.rig", "main :: () {}\n");
    String extra = path_join(&a, folder, str("extra.rig"));
    programs_post(server, programs_watched(&a, extra, 1));
    programs_run(server);
    log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, string_cstr(&a, string_printf(&a, "rig lsp: program " STR_FMT "\n", STR_ARG(extra)))), 1);
    CHECK_EQ(server->workspace.programs.count, 2);

    // Deleted, which the client says: its program goes.
    CHECK(os_remove_tree(extra));
    programs_post(server, programs_watched(&a, extra, 3));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n");

    // The exclude setting emptied: the folder is scanned again, and
    // world.rig is main.rig's.
    programs_post(server, programs_configuration(&a, "{\"exclude\":[]}"));
    programs_run(server);
    log = lsp_test_log_text(&out);
    CHECK(contains(log, "rig lsp: scanned 2 .rig files in 1 directory in "));
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig, world.rig\n");

    // An exclude setting that isn't a list of strings is said, and the one
    // before it kept.
    programs_post(server, programs_configuration(&a, "{\"exclude\":[\"**/nothing.rig\"]}"));
    programs_run(server);
    programs_post(server, programs_configuration(&a, "{\"exclude\":\"tests/**\"}"));
    programs_run(server);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: the setting exclude must be a list of globs\n"));
    CHECK_EQ(server->settings.exclude.count, 1);
    if (server->settings.exclude.count == 1) CHECK_STR(server->settings.exclude[0], "**/nothing.rig");

    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_programs_of_open_documents) {
    // An open document's text stands for its file's: at the scan, for one
    // opened before the scan is in, and at didOpen; at didClose the file is
    // read again from the disk.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_programs_of_open_documents");
    programs_write(&a, folder, "main.rig", "main :: () {}\n");
    programs_write(&a, folder, "world.rig", "greet :: () {}\n");
    programs_write(&a, folder, "other.rig", "other :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    String main = path_join(&a, folder, str("main.rig"));
    String world = path_join(&a, folder, str("world.rig"));

    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, ""));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_post(server, programs_document(&a, "didOpen", main, "#load \"world.rig\";\nmain :: () {}\n"));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig, world.rig\n"
                                                             "program other.rig: other.rig\n");
    String log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, string_cstr(&a, string_printf(&a, "rig lsp: program " STR_FMT "\n", STR_ARG(world)))), 0);
    // main.rig, opened before the scan was in, is no program of its own
    // meanwhile: the programs are worked out, and logged, once it's in.
    CHECK_EQ(count_of(log, string_cstr(&a, string_printf(&a, "rig lsp: program " STR_FMT "\n", STR_ARG(main)))), 1);
    const char *log_text = string_cstr(&a, log);
    const char *scanned = strstr(log_text, "rig lsp: scanned ");
    const char *first_program = strstr(log_text, "rig lsp: program ");
    CHECK(scanned && first_program && scanned < first_program);

    // A change to main.rig on the disk, which loads nothing there: its open
    // text still stands for it.
    programs_post(server, programs_watched(&a, main, 2));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig, world.rig\n"
                                                             "program other.rig: other.rig\n");

    programs_post(server, programs_document(&a, "didOpen", world, "#load \"other.rig\";\ngreet :: () {}\n"));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig, other.rig, world.rig\n");

    programs_post(server, programs_document(&a, "didClose", main, ""));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n"
                                                             "program world.rig: other.rig, world.rig\n");
    programs_post(server, programs_document(&a, "didClose", world, ""));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n"
                                                             "program other.rig: other.rig\n"
                                                             "program world.rig: world.rig\n");
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_programs_without_a_folder) {
    // A server with no workspace folder, as for a single file opened: there
    // is nothing to scan, so none is said, and an open document is a
    // program of its own while it's open.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_programs_without_a_folder");
    programs_write(&a, folder, "loose.rig", "main :: () {}\n");
    String loose = path_join(&a, folder, str("loose.rig"));
    CHECK(lsp_path_from_uri(&a, lsp_uri_from_path(&a, loose), &loose));
    String loose_line = string_printf(&a, "rig lsp: program " STR_FMT "\n", STR_ARG(loose));

    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                              "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_post(server, programs_document(&a, "didOpen", loose, "main :: () {}\n"));
    programs_run(server);
    String log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, string_cstr(&a, loose_line)), 1);
    CHECK_EQ(count_of(log, "rig lsp: scanned "), 0);
    CHECK_EQ(server->workspace.programs.count, 1);
    programs_post(server, programs_document(&a, "didClose", loose, ""));
    programs_run(server);
    CHECK_EQ(server->workspace.programs.count, 0);
    log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, "rig lsp: scanned "), 0);
    // Closed, it's gone, and that there are none is said.
    CHECK(ends_with(string_cstr(&a, log), "rig lsp: no programs\n"));
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_programs_while_scanning) {
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_programs_while_scanning");
    programs_write(&a, folder, "main.rig", "#load \"world.rig\";\nmain :: () {}\n");
    programs_write(&a, folder, "world.rig", "greet :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));

    // The exclude setting changed while the first scan runs (the loop
    // takes the three messages at once, and the scan's result can only
    // come after them): its result, stale, is dropped, and the folder
    // scanned again.
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, "{\"exclude\":[\"**/world.rig\"]}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_post(server, programs_configuration(&a, "{\"exclude\":[]}"));
    programs_run(server);
    String log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, "rig lsp: scanned "), 1);
    CHECK(contains(log, "rig lsp: scanned 2 .rig files in 1 directory in "));
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig, world.rig\n");

    // A file the editor says was made while a scan runs, after the scan
    // read the disk: it's read once the scan's result is in.
    lsp_handle(server, programs_configuration(&a, "{\"exclude\":[\"**/nothing.rig\"]}"), 0);
    CHECK(server->scanning);
    lsp_lock(server->lock);
    while (!lsp_holds_a_scan(server->queue, 0)) lsp_wait(server->lock, -1);
    lsp_unlock(server->lock);
    programs_write(&a, folder, "extra.rig", "main :: () {}\n");
    lsp_handle(server, programs_watched(&a, path_join(&a, folder, str("extra.rig")), 1), 0);
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program extra.rig: extra.rig\n"
                                                             "program main.rig: main.rig, world.rig\n");
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_programs_follow_the_settings) {
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_programs_follow_the_settings");
    programs_write(&a, folder, "main.rig", "#load \"world.rig\";\nmain :: () {}\n");
    programs_write(&a, folder, "world.rig", "greet :: () {}\n");
    programs_write(&a, folder, "module.rig", "lib :: 1;\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    String second = programs_folder(&a, "lsp_programs_second_folder");
    programs_write(&a, second, "second.rig", "main :: () {}\n");
    String second_uri = lsp_uri_from_path(&a, second);
    CHECK(lsp_path_from_uri(&a, second_uri, &second));

    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, ""));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig, world.rig\n"
                                                             "program module.rig: module.rig\n");

    // A folder added: both are scanned again.
    programs_post(server, string_printf(&a,
                                        "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWorkspaceFolders\","
                                        "\"params\":{\"event\":{\"added\":[{\"uri\":\"" STR_FMT
                                        "\",\"name\":\"second\"}],\"removed\":[]}}}",
                                        STR_ARG(second_uri)));
    programs_run(server);
    String log = lsp_test_log_text(&out);
    CHECK(contains(log, "rig lsp: scanned 4 .rig files in 2 directories in "));
    String second_main = path_join(&a, second, str("second.rig"));
    CHECK_STR(programs_dump(&a, &server->workspace, folder),
              string_cstr(&a, string_printf(&a,
                                            "program main.rig: main.rig, world.rig\n"
                                            "program module.rig: module.rig\n"
                                            "program " STR_FMT ": " STR_FMT "\n",
                                            STR_ARG(second_main), STR_ARG(second_main))));

    // The main setting names world.rig: a program of its own too.
    programs_post(server, programs_configuration(&a, "{\"main\":\"world.rig\"}"));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder),
              string_cstr(&a, string_printf(&a,
                                            "program main.rig: main.rig, world.rig\n"
                                            "program module.rig: module.rig\n"
                                            "program " STR_FMT ": " STR_FMT "\n"
                                            "program world.rig: world.rig\n",
                                            STR_ARG(second_main), STR_ARG(second_main))));

    // A rig.lock made, with a module line: module.rig is the project's own
    // module, and main.rig, open, keeps its text, which loads nothing.
    programs_post(server, programs_document(&a, "didOpen", path_join(&a, folder, str("main.rig")), "main :: () {}\n"));
    programs_write(&a, folder, "rig.lock", "rig.lock 1\nmodule lib\n");
    programs_post(server, programs_watched(&a, path_join(&a, folder, str("rig.lock")), 1));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder),
              string_cstr(&a, string_printf(&a,
                                            "program main.rig: main.rig\n"
                                            "module module.rig: module.rig\n"
                                            "program world.rig: world.rig\n"
                                            "program " STR_FMT ": " STR_FMT "\n",
                                            STR_ARG(second_main), STR_ARG(second_main))));
    programs_server_end(server, &out);
    arena_free(&a);
}

// How many directories programs_big_tree makes, its own included: 10 of
// 10 of 20.
static const s64 PROGRAMS_BIG_TREE = 1 + 10 + 100 + 2000;

// The folder .build/tests/lsp/NAME holding a tree of PROGRAMS_BIG_TREE
// directories, no .rig file in them but main.rig at the top: one a scan
// takes a while to walk. Made once, and kept for the next run (its last
// file written last), since it takes a while to make too.
static String programs_big_tree(Arena *a, const char *name) {
    String relative = string_printf(a, ".build/tests/lsp/%s", name);
    String folder = path_absolute(a, os_current_directory(a), relative, HOST_IS_WINDOWS);
    String made = path_join(a, folder, str("made"));
    if (!os_file_exists(made)) {
        CHECK(os_remove_tree(relative));
        for (int i = 0; i < 10; i++) {
            for (int k = 0; k < 10; k++) {
                for (int m = 0; m < 20; m++) {
                    CHECK(os_make_directories(path_join(a, folder, string_printf(a, "d%d/e%d/f%d", i, k, m))));
                }
            }
        }
        programs_write(a, folder, "main.rig", "main :: () {}\n");
        CHECK(os_write_file(made, str("")));
    }
    String uri = lsp_uri_from_path(a, folder);
    CHECK(lsp_path_from_uri(a, uri, &folder));
    return folder;
}

// The scan whose event waits, unhandled, in the server's queue, or null.
static Lsp_Scan *programs_waiting_scan(Lsp_Server *server) {
    Lsp_Scan *scan = nullptr;
    lsp_lock(server->lock);
    for (s64 i = 0; i < server->queue.count; i++) {
        if (server->queue[i].kind == LSP_EVENT_SCANNED) scan = (Lsp_Scan *)server->queue[i].data;
    }
    for (s64 i = server->taken_next; i < server->taken.count; i++) {
        if (server->taken[i].kind == LSP_EVENT_SCANNED) scan = (Lsp_Scan *)server->taken[i].data;
    }
    lsp_unlock(server->lock);
    return scan;
}

TEST(lsp_exit_stops_the_scan) {
    // exit right after initialized, a scan of a big tree running: the scan
    // is stopped, at the next directory it would list, and the loop returns
    // once its event is in, which nothing then handles, so no thread posts
    // to the server once it's freed. That it stopped is logged.
    Arena a = arena_make();
    String folder = programs_big_tree(&a, "lsp_big_tree");
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, lsp_uri_from_path(&a, folder), ""));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_post(server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(server), 1);
    CHECK(!server->scanning);
    // The scan's event is in, left unhandled: no thread posts any more.
    Lsp_Scan *scan = programs_waiting_scan(server);
    CHECK(scan != nullptr);
    if (scan) CHECK(scan->result.directories < PROGRAMS_BIG_TREE);
    String log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, "rig lsp: scanned "), 0);
    CHECK_EQ(count_of(log, "rig lsp: stopped the scan of the workspace after "), 1);
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);

    // The input's end stops it too.
    out = {};
    server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, lsp_uri_from_path(&a, folder), ""));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    lsp_post(server, {LSP_EVENT_INPUT_ENDED, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(server), 1);
    scan = programs_waiting_scan(server);
    CHECK(scan != nullptr);
    if (scan) CHECK(scan->result.directories < PROGRAMS_BIG_TREE);
    CHECK_EQ(count_of(lsp_test_log_text(&out), "rig lsp: stopped the scan of the workspace after "), 1);
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
}

TEST(lsp_folder_change_stops_the_scan) {
    // The folders changed while a scan of a big tree runs: it's stopped,
    // its result dropped, and the new folders scanned.
    Arena a = arena_make();
    String big = programs_big_tree(&a, "lsp_big_tree");
    String folder = programs_folder(&a, "lsp_folder_change_stops_the_scan");
    programs_write(&a, folder, "small.rig", "main :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, lsp_uri_from_path(&a, big), ""));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_post(server, string_printf(&a,
                                        "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWorkspaceFolders\","
                                        "\"params\":{\"event\":{\"added\":[{\"uri\":\"" STR_FMT
                                        "\",\"name\":\"small\"}],\"removed\":[{\"uri\":\"" STR_FMT
                                        "\",\"name\":\"big\"}]}}}",
                                        STR_ARG(uri), STR_ARG(lsp_uri_from_path(&a, big))));
    programs_run(server);
    String log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, "rig lsp: stopped the scan of the workspace after "), 1);
    CHECK_EQ(count_of(log, "rig lsp: scanned "), 1);
    CHECK(contains(log, "rig lsp: scanned 1 .rig file in 1 directory in "));
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program small.rig: small.rig\n");
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_programs_follow_directories) {
    // A directory deleted takes the .rig files below it with it; one made,
    // or renamed, brings those in it, as the scan would take them. The
    // client is asked to watch every path's making and deleting for that:
    // an editor tells of a directory, not of the files in it.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_programs_follow_directories");
    programs_write(&a, folder, "main.rig", "main :: () {}\n");
    programs_write(&a, folder, "lib/a.rig", "main :: () {}\n");
    programs_write(&a, folder, "lib/deep/b.rig", "main :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, "{\"exclude\":[\"**/skipped\"]}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program lib/a.rig: lib/a.rig\n"
                                                             "program lib/deep/b.rig: lib/deep/b.rig\n"
                                                             "program main.rig: main.rig\n");
    // Renamed: the editor tells of lib deleted and lib2 made.
    String lib = path_join(&a, folder, str("lib"));
    String lib2 = path_join(&a, folder, str("lib2"));
    CHECK(os_rename_directory(lib, lib2));
    programs_post(server, programs_watched(&a, lib, 3));
    programs_post(server, programs_watched(&a, lib2, 1));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program lib2/a.rig: lib2/a.rig\n"
                                                             "program lib2/deep/b.rig: lib2/deep/b.rig\n"
                                                             "program main.rig: main.rig\n");
    // Deleted.
    CHECK(os_remove_tree(lib2));
    programs_post(server, programs_watched(&a, lib2, 3));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n");
    // One the scan leaves out, made, brings nothing in.
    programs_write(&a, folder, "x/skipped/c.rig", "main :: () {}\n");
    programs_write(&a, folder, ".hidden/d.rig", "main :: () {}\n");
    programs_post(server, programs_watched(&a, path_join(&a, folder, str("x")), 1));
    programs_post(server, programs_watched(&a, path_join(&a, folder, str(".hidden")), 1));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n");
    programs_server_end(server, &out);
    arena_free(&a);
}

// A didChangeWatchedFiles of the files at `paths`, every change of the
// change's `type`: one batch.
static String programs_watched_all(Arena *a, Array<String> paths, int type) {
    String changes = string_printf(a, "");
    for (s64 i = 0; i < paths.count; i++) {
        changes = string_printf(a, STR_FMT "%s{\"uri\":\"" STR_FMT "\",\"type\":%d}", STR_ARG(changes), i ? "," : "",
                                STR_ARG(lsp_uri_from_path(a, paths[i])), type);
    }
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWatchedFiles\",\"params\":"
                         "{\"changes\":[" STR_FMT "]}}",
                         STR_ARG(changes));
}

// The scanned file at `path` in `server`'s workspace, or null.
static Scanned_File *programs_scanned(Arena *a, Lsp_Server *server, String path) {
    Scanned_File **f = table_get(&server->workspace.files, os_fold_case(a, path));
    return f ? *f : nullptr;
}

TEST(lsp_watched_paths_that_change_nothing) {
    // A batch of thousands of paths deleted and made where the workspace
    // holds nothing, under .git and an excluded folder, as git and a
    // package manager make them: nothing of the workspace is read again,
    // the open documents' texts aren't scanned again, and the programs
    // aren't worked out again. Each open document's scanned file, and the
    // programs' list, are the same as before.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_watched_paths_that_change_nothing");
    programs_write(&a, folder, "main.rig", "#load \"lib/a.rig\";\nmain :: () {}\n");
    programs_write(&a, folder, "lib/a.rig", "a :: 1;\n");
    programs_write(&a, folder, ".git/objects/x", "");
    programs_write(&a, folder, "node_modules/p/q.txt", "");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    String main = path_join(&a, folder, str("main.rig"));
    String lib_a = programs_path(&a, folder, "lib/a.rig");
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, "{\"exclude\":[\"node_modules\"],\"check\":\"off\"}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_post(server, programs_document(&a, "didOpen", main, "#load \"lib/a.rig\";\nmain :: () {}\n"));
    programs_post(server, programs_document(&a, "didOpen", lib_a, "a :: 2;\n"));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: lib/a.rig, main.rig\n");
    Scanned_File *main_file = programs_scanned(&a, server, main);
    Scanned_File *a_file = programs_scanned(&a, server, lib_a);
    Lsp_Program *programs = server->workspace.programs.data;
    CHECK(main_file && a_file);

    Array<String> gone = {}, made = {};
    for (int i = 0; i < 3000; i++) {
        array_add(&gone, path_join(&a, folder, string_printf(&a, ".git/objects/%02x/%05d", i % 256, i)));
    }
    array_add(&gone, programs_path(&a, folder, "lib/nothing"));
    array_add(&made, programs_path(&a, folder, ".git/objects"));
    array_add(&made, programs_path(&a, folder, "node_modules/p"));
    array_add(&made, programs_path(&a, folder, "node_modules/p/q.txt"));
    programs_post(server, programs_watched_all(&a, gone, 3));
    programs_post(server, programs_watched_all(&a, made, 1));
    programs_run(server);
    CHECK(programs_scanned(&a, server, main) == main_file);
    CHECK(programs_scanned(&a, server, lib_a) == a_file);
    CHECK(server->workspace.programs.data == programs);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: lib/a.rig, main.rig\n");
    array_free(&gone);
    array_free(&made);
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_made_folders_walked_on_the_scan_thread) {
    // A folder made is walked on the scan thread, as the scan is: the main
    // thread answers what comes meanwhile, and its files come in once the
    // walk's result is in.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_made_folders_walked_on_the_scan_thread");
    programs_write(&a, folder, "main.rig", "main :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, "{\"check\":\"off\"}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    lsp_test_bodies(&a, &out);
    programs_write(&a, folder, "made/a.rig", "main :: () {}\n");
    programs_write(&a, folder, "made/deep/b.rig", "main :: () {}\n");
    String made = programs_path(&a, folder, "made");
    lsp_handle(server, programs_watched(&a, made, 1), 0);
    CHECK(server->scanning);
    CHECK(!programs_scanned(&a, server, programs_path(&a, folder, "made/a.rig")));
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"rig/nothing\"}"), 0);
    CHECK(contains(lsp_test_bodies(&a, &out), "\"id\":5,\"error\""));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program made/a.rig: made/a.rig\n"
                                                             "program made/deep/b.rig: made/deep/b.rig\n"
                                                             "program main.rig: main.rig\n");
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_exit_stops_the_walk_of_made_folders) {
    // A walk of big folders made, stopped by the exit as the scan is: the
    // loop returns once its event is in, and that it stopped is logged.
    Arena a = arena_make();
    String folder = programs_big_tree(&a, "lsp_big_tree");
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, lsp_uri_from_path(&a, folder), "{\"check\":\"off\"}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    Array<String> made = {};
    for (int i = 0; i < 10; i++) array_add(&made, path_join(&a, folder, string_printf(&a, "d%d", i)));
    programs_post(server, programs_watched_all(&a, made, 1));
    programs_post(server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(server), 1);
    CHECK(!server->scanning);
    Lsp_Scan *scan = programs_waiting_scan(server);
    CHECK(scan != nullptr);
    if (scan) CHECK(scan->result.directories < PROGRAMS_BIG_TREE - 1);
    CHECK_EQ(count_of(lsp_test_log_text(&out), "rig lsp: stopped walking the directories made after "), 1);
    array_free(&made);
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
}

TEST(lsp_workspace_folder_made_again) {
    // The workspace folder itself deleted, then made again: its files go,
    // then come back, walked as any folder made is.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_workspace_folder_made_again");
    programs_write(&a, folder, "main.rig", "main :: () {}\n");
    programs_write(&a, folder, "s/y.rig", "main :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, "{\"check\":\"off\"}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n"
                                                             "program s/y.rig: s/y.rig\n");
    CHECK(os_remove_tree(folder));
    programs_post(server, programs_watched(&a, folder, 3));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "");
    programs_write(&a, folder, "main.rig", "main :: () {}\n");
    programs_write(&a, folder, "s/y.rig", "main :: () {}\n");
    programs_post(server, programs_watched(&a, folder, 1));
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program main.rig: main.rig\n"
                                                             "program s/y.rig: s/y.rig\n");
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_made_folders_have_room) {
    // Near the most files the workspace holds, a folder made again whose
    // files it holds already has room for them: they're counted once. And
    // a rename whose making the editor tells of before its deleting has
    // room too: a batch's deleted paths are read first.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_made_folders_have_room");
    for (int i = 0; i < 4; i++) programs_write(&a, folder, string_cstr(&a, string_printf(&a, "a/f%d.rig", i)), "x :: 1;\n");
    programs_write(&a, folder, "b/g0.rig", "x :: 1;\n");
    programs_write(&a, folder, "b/g1.rig", "x :: 1;\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    server->workspace.max_files = 6;
    programs_post(server, programs_initialize(&a, uri, "{\"check\":\"off\"}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: scanned 6 .rig files in 3 directories in "));
    String b = programs_path(&a, folder, "b");
    programs_post(server, programs_watched(&a, b, 1));
    programs_run(server);
    String c = programs_path(&a, folder, "c");
    CHECK(os_rename_directory(b, c));
    // The made one first, then the deleted one, in one batch.
    programs_post(server, string_printf(&a,
                                        "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWatchedFiles\","
                                        "\"params\":{\"changes\":[{\"uri\":\"" STR_FMT "\",\"type\":1},"
                                        "{\"uri\":\"" STR_FMT "\",\"type\":3}]}}",
                                        STR_ARG(lsp_uri_from_path(&a, c)), STR_ARG(lsp_uri_from_path(&a, b))));
    programs_run(server);
    CHECK_EQ(count_of(lsp_test_log_text(&out), "rig lsp: stopped looking for .rig files at "), 0);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program a/f0.rig: a/f0.rig\n"
                                                             "program a/f1.rig: a/f1.rig\n"
                                                             "program a/f2.rig: a/f2.rig\n"
                                                             "program a/f3.rig: a/f3.rig\n"
                                                             "program c/g0.rig: c/g0.rig\n"
                                                             "program c/g1.rig: c/g1.rig\n");
    // A folder made past the room: its files past it are left out, and
    // that is said.
    programs_write(&a, folder, "d/h.rig", "x :: 1;\n");
    programs_post(server, programs_watched(&a, programs_path(&a, folder, "d"), 1));
    programs_run(server);
    CHECK_EQ(count_of(lsp_test_log_text(&out), "rig lsp: stopped looking for .rig files at 6\n"), 1);
    CHECK_EQ(server->workspace.held, 6);
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(lsp_made_folders_walked_once) {
    // An editor may tell of every directory made: one below another the
    // batch makes is walked with it, once; and one the scan leaves out
    // isn't walked at all.
    Arena a = arena_make();
    String folder = programs_folder(&a, "lsp_made_folders_walked_once");
    programs_write(&a, folder, "main.rig", "main :: () {}\n");
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    programs_post(server, programs_initialize(&a, uri, "{\"check\":\"off\",\"exclude\":[\"skipped\"]}"));
    programs_post(server, str(PROGRAMS_INITIALIZED));
    programs_run(server);
    programs_write(&a, folder, "made/sub/deep/x.rig", "main :: () {}\n");
    programs_write(&a, folder, "made/other/y.rig", "main :: () {}\n");
    programs_write(&a, folder, "skipped/z.rig", "main :: () {}\n");
    programs_write(&a, folder, ".hidden/w.rig", "main :: () {}\n");
    Array<String> made = {};
    const char *const paths[] = {"made/sub/deep", "made/other", "made", "made/sub", "skipped", ".hidden"};
    for (const char *p : paths) array_add(&made, programs_path(&a, folder, p));
    lsp_handle(server, programs_watched_all(&a, made, 1), 0);
    CHECK(server->scanning);
    if (server->scan) {
        CHECK_EQ(server->scan->directories.count, 1);
        if (server->scan->directories.count == 1) {
            CHECK_STR(server->scan->directories[0], string_cstr(&a, programs_path(&a, folder, "made")));
        }
    }
    programs_run(server);
    CHECK_STR(programs_dump(&a, &server->workspace, folder), "program made/other/y.rig: made/other/y.rig\n"
                                                             "program made/sub/deep/x.rig: made/sub/deep/x.rig\n"
                                                             "program main.rig: main.rig\n");
    array_free(&made);
    programs_server_end(server, &out);
    arena_free(&a);
}

TEST(programs_walk_directories) {
    // A walk of directories made: each from its folder, the exclude
    // setting's globs relative to it; at most so many directories, and so
    // many files, then it says which it stopped at.
    Programs_Test t = {};
    programs_begin(&t, "programs_walk_directories");
    const char *const files[] = {
        "x/a.rig", "main :: () {}\n",
        "x/y/b.rig", "main :: () {}\n",
        "x/y/z/c.rig", "main :: () {}\n",
        "x/gen/d.rig", "main :: () {}\n",
    };
    programs_write_all(&t.a, t.folder, files, sizeof(files) / sizeof(files[0]));
    array_add(&t.exclude, str("x/gen"));
    Array<String> directories = {};
    array_add(&directories, programs_path(&t.a, t.folder, "x"));
    Scan_Result r = {};
    walk_directories(directories, t.folders, t.exclude, &t.w.places, t.w.cache, 10, 0, nullptr, &r);
    CHECK_EQ(r.directories, 3);
    CHECK_EQ(r.files.count, 3);
    CHECK(!r.capped && !r.directories_capped && !r.stopped);
    scan_result_free(&r);
    walk_directories(directories, t.folders, t.exclude, &t.w.places, t.w.cache, 10, 2, nullptr, &r);
    CHECK_EQ(r.directories, 2);
    CHECK(r.directories_capped);
    CHECK(!r.capped);
    scan_result_free(&r);
    walk_directories(directories, t.folders, t.exclude, &t.w.places, t.w.cache, 2, 0, nullptr, &r);
    CHECK_EQ(r.files.count, 2);
    CHECK(r.capped);
    scan_result_free(&r);
    array_free(&directories);
    programs_end(&t);
}
