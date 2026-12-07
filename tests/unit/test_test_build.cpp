// test_test_build.cpp: rig test's program (spec 7.14, 10.1): which tests
// it runs and what they're named (test_build.h's test_collect), and the
// main it makes to run them (test_add_main), loaded from small projects
// written under .build/tests/test_build/NAME/. Uses test_load.cpp's
// write_source, in_directory, absolute_in, MAKE_DIRECTORIES, LOCK_SUM,
// test_places, write_module and module_file, and helpers.cpp's messages,
// contains and count_of.

#include "test.h"

// Makes .build/tests/test_build/NAME, and returns its path.
static String test_build_directory(Arena *a, const char *name) {
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    os_make_directory(str(".build/tests/test_build"));
    String dir = string_printf(a, ".build/tests/test_build/%s", name);
    CHECK(os_make_directory(dir));
    return dir;
}

// Loads dir/`main` as rig test loads a program, with rig's own places (so
// Preload and Testing are rig's) unless `places` are given; the project
// it found in *project.
static Ast_File *load_test_program(Arena *a, Diagnostics *d, String dir, const char *main, Project *project,
                                   const Module_Places *places = nullptr, const char *cache = nullptr) {
    String path = str(in_directory(a, dir, main));
    String text = {};
    CHECK(os_read_file(a, path, &text));
    Load_Options options = {};
    options.modules = places;
    options.no_preload = places != nullptr;
    options.project_found = project;
    if (cache) options.cache = str(absolute_in(a, dir, cache));
    return load_program(a, d, path, text, &options);
}

// The entries' names, one per line.
static String entry_names(Arena *a, Array<Test_Entry> tests) {
    String all = string_printf(a, "");
    for (s64 i = 0; i < tests.count; i++) {
        all = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(all), STR_ARG(tests[i].name));
    }
    return all;
}

TEST(collects_program_tests_in_order) {
    // The program's tests, by their names alone, in load order: the main
    // file's, then b.rig's, which it loads. main and the procedure without
    // #test aren't tests.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "collects_program_tests_in_order");
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "#load \"b.rig\";\n"
                 "test_one :: (t: *Test_State) #test {}\n"
                 "helper :: () {}\n"
                 "main :: () {}\n"
                 "test_two :: (t: *Test_State) #test {}\n");
    write_source(&a, dir, "b.rig", "test_three :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "test_one\ntest_two\ntest_three\n");
    for (s64 i = 0; i < tests.count; i++) {
        CHECK(tests[i].proc && tests[i].proc->is_test);
        if (tests[i].proc) CHECK(string_eq(tests[i].name, tests[i].proc->name));
    }
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(collects_project_module_tests) {
    // A module in the project's modules/ that isn't a library's is the
    // project's own: its tests run after the program's, named with the
    // module's name first.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "collects_project_module_tests");
    MAKE_DIRECTORIES(&a, dir, "modules", "modules/geo");
    write_source(&a, dir, "modules/geo/module.rig",
                 "#import \"Testing\";\n"
                 "area :: (w: int, h: int) -> int { return w * h; }\n"
                 "test_area :: (t: *Test_State) #test {}\n");
    write_source(&a, dir, "main.rig",
                 "#import \"geo\";\n"
                 "#import \"Testing\";\n"
                 "test_here :: (t: *Test_State) #test {}\n"
                 "main :: () {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "test_here\ngeo.test_area\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(collects_the_projects_own_module_tests) {
    // The lock's module line names the project's own module, its
    // module.rig at the project's root: its tests run too, by its name.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "collects_the_projects_own_module_tests");
    MAKE_DIRECTORIES(&a, dir, "p", "p/app");
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\nmodule shapes\n");
    write_source(&a, dir, "p/module.rig",
                 "#import \"Testing\";\n"
                 "test_square :: (t: *Test_State) #test {}\n");
    write_source(&a, dir, "p/app/main.rig", "#import \"shapes\";\nmain :: () {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "p/app/main.rig", &project);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "shapes.test_square\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(skips_library_tests) {
    // A library's tests never run: vend, a module the lock names, copied
    // into the project's modules/, and lib, the lock's too, in the cache.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "skips_library_tests");
    MAKE_DIRECTORIES(&a, dir, "p", "p/modules", "p/modules/vend", "cache", "cache/" LOCK_SUM("aa"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "lib  https://x/lib  v1 " LOCK_SUM("aa") "\n"
                 "vend https://x/vend v1 " LOCK_SUM("bb") "\n");
    const char *library = "#import \"Testing\";\n"
                          "test_library :: (t: *Test_State) #test {}\n";
    write_source(&a, dir, "p/modules/vend/module.rig", library);
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/module.rig", library);
    write_source(&a, dir, "p/main.rig",
                 "#import \"lib\";\n"
                 "#import \"vend\";\n"
                 "#import \"Testing\";\n"
                 "test_mine :: (t: *Test_State) #test {}\n"
                 "main :: () {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "p/main.rig", &project, nullptr, "cache");
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "test_mine\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(same_name_in_two_files) {
    // Two #scope_file tests of one name, in two files: each named by its
    // file's path relative to the project's directory, with '/' on every
    // system, so the runner tells them apart. A name alone keeps its name.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "same_name_in_two_files");
    MAKE_DIRECTORIES(&a, dir, "sub");
    const char *scoped = "#scope_file\ntest_a :: (t: *Test_State) #test {}\n";
    write_source(&a, dir, "a.rig", scoped);
    write_source(&a, dir, "sub/b.rig", scoped);
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "#load \"a.rig\";\n"
                 "#load \"sub/b.rig\";\n"
                 "test_b :: (t: *Test_State) #test {}\n"
                 "main :: () {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "test_b\na.rig:test_a\nsub/b.rig:test_a\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(same_name_in_two_files_of_a_module) {
    // A module's two tests of one name keep the module's name first, then
    // their files' paths relative to the module's directory, with '/' on
    // every system, though a module's paths are absolute, with '\\' on
    // Windows.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "same_name_in_two_files_of_a_module");
    MAKE_DIRECTORIES(&a, dir, "modules", "modules/geo", "modules/geo/parts");
    const char *scoped = "#scope_file\ntest_hidden :: (t: *Test_State) #test {}\n";
    write_source(&a, dir, "modules/geo/module.rig",
                 "#import \"Testing\";\n"
                 "#load \"parts/extra.rig\";\n"
                 "test_area :: (t: *Test_State) #test {}\n"
                 "#scope_file\n"
                 "test_hidden :: (t: *Test_State) #test {}\n");
    write_source(&a, dir, "modules/geo/parts/extra.rig", scoped);
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "#import \"geo\";\n"
                 "test_hidden :: (t: *Test_State) #test {}\n"
                 "main :: () {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests),
              "test_hidden\ngeo.test_area\ngeo.module.rig:test_hidden\ngeo.parts/extra.rig:test_hidden\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(user_main_not_called) {
    // rig test's program starts at the main test_add_main made, which calls
    // Testing's test_main with every test, a #scope_file one and a project
    // module's #scope_module one too, none of which its scope declares; the
    // program's own main is an ordinary procedure, which lowering names
    // main$2, and nothing calls.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "user_main_not_called");
    MAKE_DIRECTORIES(&a, dir, "modules", "modules/geo");
    write_source(&a, dir, "modules/geo/module.rig",
                 "#import \"Testing\";\n"
                 "#scope_module\n"
                 "test_area :: (t: *Test_State) #test {}\n");
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "#import \"geo\";\n"
                 "#scope_file\n"
                 "test_a :: (t: *Test_State) #test { expect(t, true); }\n"
                 "#scope_export\n"
                 "main :: () { }\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "test_a\ngeo.test_area\n");
    CHECK(test_add_main(tree, tests, &d, &a));
    CHECK(tree->testing);
    CHECK(check(tree, &a, &d));
    CHECK_STR(messages(&a, &d), "");
    s64 mains = 0;
    for (s64 i = 0; i < tree->procs.count; i++) {
        Ast_Proc *proc = tree->procs[i];
        if (!string_eq(proc->name, str("main"))) continue;
        mains++;
        bool made = proc->pos.file == 0 && proc->pos.line == 1 && proc->pos.col == 1;
        CHECK_EQ(proc->is_program_main, made);
    }
    CHECK_EQ(mains, 2);
    Ir_Module *m = d.error_count == 0 ? ir_lower(tree, &d, &a, true) : nullptr;
    CHECK(m != nullptr);
    String ir = m ? ir_print(&a, m) : String{};
    CHECK_EQ(count_of(ir, "proc @main("), 1);
    CHECK_EQ(count_of(ir, "@main$2("), 1);  // its definition alone: nothing calls it
    CHECK(contains(ir, "proc @test_a("));
    CHECK(contains(ir, "proc @geo.test_area("));
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(missing_contract) {
    // A Testing without test_main can't run the tests: said at the main
    // file's 1:1, naming its module.rig, and no main is made.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "missing_contract");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Testing",
                 "Test_State :: struct { failed: bool; }\n"
                 "Test :: struct { name: string; body: (*Test_State); }\n");
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "test_a :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project, &places);
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    s64 procs = tree->procs.count;
    CHECK(!test_add_main(tree, tests, &d, &a));
    String expected = string_printf(&a, "1:1: rig test needs Testing's test_main, Test and Test_State; %s has no "
                                        "'test_main'\n",
                                    module_file(&a, places.places[0], "Testing", "module.rig"));
    CHECK_STR(messages(&a, &d), string_cstr(&a, expected));
    CHECK_EQ(d.messages.count ? d.messages[0].pos.file : -1, 0);
    CHECK_EQ(tree->procs.count, procs);
    CHECK(!tree->testing);
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(no_testing_no_main) {
    // With no Testing on the program's side, nothing is made and nothing
    // said: each test's *Test_State is then the checker's unknown name.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "no_testing_no_main");
    Module_Places places = test_places(&a, dir);
    write_source(&a, dir, "main.rig", "test_a :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project, &places);
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_EQ(tests.count, 1);
    CHECK(!test_add_main(tree, tests, &d, &a));
    CHECK_STR(messages(&a, &d), "");
    CHECK(!tree->testing);
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(wrong_test_said_once) {
    // A test whose signature is refused is said so at its own parameter,
    // once: the made main, which passes it to test_main, says nothing more.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "wrong_test_said_once");
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "test_a :: (n: int) #test {}\n"
                 "test_b :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK(test_add_main(tree, tests, &d, &a));
    CHECK(!check(tree, &a, &d));
    CHECK_STR(messages(&a, &d), "2:15: a test's parameter is a *Test_State, Testing's, not a 'int'\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(main_is_no_test_in_rig_test_either) {
    // The program's own main, no longer where rig test's program starts,
    // still can't be a test, as in rig build's: said once, at its #test,
    // and not again where the made main names it. What rig build says of
    // its parameter is said too.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "main_is_no_test_in_rig_test_either");
    write_source(&a, dir, "main.rig",
                 "#import \"Testing\";\n"
                 "main :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "main.rig", &project);
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK(test_add_main(tree, tests, &d, &a));
    CHECK(!check(tree, &a, &d));
    CHECK_STR(messages(&a, &d), "2:26: 'main' can't be a test: it's where the program starts\n"
                                "2:1: 'main' must take no arguments and return nothing\n");
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

// A Testing standing in for rig's, its contract's three names and nothing
// more.
static const char *STAND_IN_TESTING = "Test_State :: struct { failed: bool; }\n"
                                      "Test :: struct { name: string; body: (*Test_State); }\n"
                                      "test_main :: (tests: []Test) {}\n";

TEST(locked_testing_is_the_programs) {
    // A Testing the project's lock names, which the program imports, is the
    // program's runner, though a library's tree: a project's own Testing
    // brings its own runner.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "locked_testing_is_the_programs");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "cache", "cache/" LOCK_SUM("cc"));
    write_source(&a, dir, "p/rig.lock", "rig.lock 1\nTesting https://x/testing v1 " LOCK_SUM("cc") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("cc") "/module.rig", STAND_IN_TESTING);
    write_source(&a, dir, "p/main.rig", "#import \"Testing\";\ntest_a :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "p/main.rig", &project, &places, "cache");
    CHECK_STR(messages(&a, &d), "");
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK(test_add_main(tree, tests, &d, &a));
    CHECK_STR(messages(&a, &d), "");
    CHECK(tree->made_main != nullptr);
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}

TEST(a_librarys_testing_isnt_the_programs) {
    // lib's own lock names a Testing, which the project's lock has as a via
    // line: lib imports it, the program can't, and imports none. No runner,
    // and nothing said: the program's test's *Test_State is the checker's
    // to call unknown.
    Arena a = arena_make();
    Diagnostics d = {};
    String dir = test_build_directory(&a, "a_librarys_testing_isnt_the_programs");
    Module_Places places = test_places(&a, dir);
    MAKE_DIRECTORIES(&a, dir, "p", "cache", "cache/" LOCK_SUM("aa"), "cache/" LOCK_SUM("cc"));
    write_source(&a, dir, "p/rig.lock",
                 "rig.lock 1\n"
                 "lib     https://x/lib     v1 " LOCK_SUM("aa") "\n"
                 "Testing https://x/testing v1 " LOCK_SUM("cc") " via lib\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/rig.lock",
                 "rig.lock 1\nTesting https://x/testing v1 " LOCK_SUM("cc") "\n");
    write_source(&a, dir, "cache/" LOCK_SUM("aa") "/module.rig",
                 "#import \"Testing\";\ntest_lib :: (t: *Test_State) #test {}\n");
    write_source(&a, dir, "cache/" LOCK_SUM("cc") "/module.rig", STAND_IN_TESTING);
    write_source(&a, dir, "p/main.rig", "#import \"lib\";\ntest_a :: (t: *Test_State) #test {}\n");
    Project project = {};
    Ast_File *tree = load_test_program(&a, &d, dir, "p/main.rig", &project, &places, "cache");
    CHECK_STR(messages(&a, &d), "");
    bool has_testing = false;
    for (s64 i = 0; i < tree->scopes.count; i++) has_testing |= string_eq(tree->scopes[i].name, str("Testing"));
    CHECK(has_testing);
    Array<Test_Entry> tests = test_collect(tree, &project, &d, &a);
    CHECK_STR(entry_names(&a, tests), "test_a\n");
    CHECK(!test_add_main(tree, tests, &d, &a));
    CHECK_STR(messages(&a, &d), "");
    CHECK(tree->made_main == nullptr);
    array_free(&tests);
    diag_free(&d);
    arena_free(&a);
}
