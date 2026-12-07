// test_compiler_module.cpp: the Compiler module's procedures (issue #116,
// spec 7.9), which the compiler does in C++ while compiling
// (compiler_module.h): a build program's #runs make workspaces with them,
// and they fail as runtime errors do. Each test writes its build program
// under .build/tests/compiler/NAME/, NAME the test's, with any other files
// it needs, and runs it as rig build does, with the Compiler module from
// rig's own places, those beside bin/unit-tests. Uses test_load.cpp's
// test_places and write_module, test_checker.cpp's Checked and
// global_named, and helpers.cpp's messages.

#include "test.h"

// Makes .build/tests/compiler/NAME, and returns its path.
static String compiler_test_directory(Arena *a, const char *name) {
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    os_make_directory(str(".build/tests/compiler"));
    String dir = string_printf(a, ".build/tests/compiler/%s", name);
    CHECK(os_make_directory(dir));
    return dir;
}

// Runs `text` as the build program .build/tests/compiler/NAME/build.rig,
// as rig build runs one: written there (and state->program_path set to its
// path), loaded with `places` (null: rig's own, with Preload, which every
// program imports; a test's own have none, so the program leaves it out,
// Load_Options.no_preload), checked in a compile-time world whose
// #compiler calls `state` answers (compiler_module_call), and, when it
// checks with no errors, its top-level #runs run there. Returns the
// messages, sorted, with the path written PATH, and the tree, in the arena,
// through `tree` when given. Whether the program counts as a build program
// is the state's is_build_program, the test's to set: so every program here
// has a main, for the checker, which wants one in an ordinary program.
static String run_build_program(Arena *a, const char *name, const char *text, Build_State *state,
                                const Module_Places *places = nullptr, Ast_File **tree = nullptr) {
    String dir = compiler_test_directory(a, name);
    String path = string_printf(a, STR_FMT "/build.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    state->program_path = path;
    Diagnostics d = {};
    Load_Options options = {};
    options.modules = places;
    options.no_preload = places != nullptr;  // a test's own places have no Preload
    Ast_File *file = load_program(a, &d, path, str(text), &options);
    Compile_Time *world = compile_time_new(&d);
    compile_time_set_compiler(world, compiler_module_call, state);
    check(file, a, &d, world);
    if (d.error_count == 0) compile_time_run_top_level(world, file);
    compile_time_free(world);
    diag_sort(&d);
    String result = replaced(a, messages(a, &d), path, "PATH");
    diag_free(&d);
    if (tree) *tree = file;
    return result;
}

// Writes `text` into dir/name, making the directory `subdirectory` of dir
// first when given.
static void write_build_file(Arena *a, String dir, const char *subdirectory, const char *name, const char *text) {
    if (subdirectory) CHECK(os_make_directory(string_printf(a, STR_FMT "/%s", STR_ARG(dir), subdirectory)));
    CHECK(os_write_file(string_printf(a, STR_FMT "/%s", STR_ARG(dir), name), str(text)));
}

TEST(compiler_procedures_make_workspaces) {
    // Three workspaces, in the order made: the first with its options set,
    // its dynamic names kept in order, and two files, each the path as
    // given resolved against the build program's directory, in the order
    // added; the second as create_workspace leaves it; the third named "",
    // a name as any other. Each keeps where the call that made it is: the
    // callee's name.
    Arena a = arena_make();
    String dir = compiler_test_directory(&a, "compiler_procedures_make_workspaces");
    write_build_file(&a, dir, "src", "src/main.rig", "main :: () {}\n");
    write_build_file(&a, dir, nullptr, "src/more.rig", "more :: () {}\n");
    Build_State state = {};
    state.is_build_program = true;
    CHECK_STR(run_build_program(&a, "compiler_procedures_make_workspaces",
                                "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \"game\";\n"
                                "    o.optimize = true;\n"
                                "    o.bounds_checks = false;\n"
                                "    o.dynamic = string.[\"greet\", \"m.lib\", \"all\"];\n"
                                "    set_build_options(w, o);\n"
                                "    add_build_file(w, \"src/main.rig\");\n"
                                "    add_build_file(w, \"src/more.rig\");\n"
                                "    create_workspace(\"tools\");\n"
                                "    create_workspace(\"\");\n"
                                "}\n"
                                "main :: () {}\n",
                                &state),
              "");
    CHECK_EQ(state.workspaces.count, 3);
    if (state.workspaces.count == 3) {
        Build_Workspace *game = &state.workspaces[0];
        CHECK_STR(game->name, "game");
        CHECK_EQ(game->made_at.line, 3);
        CHECK_EQ(game->made_at.col, 10);
        CHECK_EQ(game->files.count, 2);
        if (game->files.count == 2) {
            CHECK_STR(game->files[0], ".build/tests/compiler/compiler_procedures_make_workspaces/src/main.rig");
            CHECK_STR(game->files[1], ".build/tests/compiler/compiler_procedures_make_workspaces/src/more.rig");
        }
        CHECK_STR(game->output_name, "game");
        CHECK(game->optimize);
        CHECK(!game->bounds_checks);
        CHECK_EQ(game->dynamic.count, 3);
        if (game->dynamic.count == 3) {
            CHECK_STR(game->dynamic[0], "greet");
            CHECK_STR(game->dynamic[1], "m.lib");
            CHECK_STR(game->dynamic[2], "all");
        }
        Build_Workspace *tools = &state.workspaces[1];
        CHECK_STR(tools->name, "tools");
        CHECK_EQ(tools->made_at.line, 12);
        CHECK_EQ(tools->made_at.col, 5);
        CHECK_EQ(tools->files.count, 0);
        CHECK_STR(tools->output_name, "");
        CHECK(!tools->optimize);
        CHECK(tools->bounds_checks);
        CHECK_EQ(tools->dynamic.count, 0);
        Build_Workspace *unnamed = &state.workspaces[2];
        CHECK_STR(unnamed->name, "");
        CHECK_EQ(unnamed->made_at.line, 13);
        CHECK_EQ(unnamed->made_at.col, 5);
    }
    build_state_free(&state);
    arena_free(&a);
}

TEST(build_options_start_as_rig_build_has_them) {
    // A new workspace's options are rig build's: no output name of its own
    // (the first file's then), unoptimised, bounds-checked, no library
    // named dynamic. An expression #run reads them, as the checker runs it,
    // so D is 0 * 1000 + 0 * 100 + 0 + 1.
    Arena a = arena_make();
    Build_State state = {};
    state.is_build_program = true;
    Ast_File *tree = nullptr;
    CHECK_STR(run_build_program(&a, "build_options_start_as_rig_build_has_them",
                                "#import \"Compiler\";\n"
                                "defaults :: () -> int {\n"
                                "    o := get_build_options(create_workspace(\"defaults\"));\n"
                                "    n := o.output_name.count * 100;\n"
                                "    if o.optimize { n += 10; }\n"
                                "    if o.bounds_checks { n += 1; }\n"
                                "    n += o.dynamic.count * 1000;\n"
                                "    return n;\n"
                                "}\n"
                                "D :: #run defaults();\n"
                                "main :: () {}\n",
                                &state, nullptr, &tree),
              "");
    Checked c = {nullptr, tree, true};
    Ast *d = global_named(&c, "D");
    CHECK(d->is_constant);
    CHECK_EQ(d->constant, 1);
    build_state_free(&state);
    arena_free(&a);
}

TEST(build_options_keep_their_own_copy_of_the_name) {
    // A workspace's name and its output's are copied out of the program's
    // memory when they're given: bytes the program changes afterwards
    // change neither. So are its dynamic names, the view and each name's
    // bytes: changing an element of the array given, or a name's bytes,
    // changes none. The output name and the dynamic names get_build_options
    // gives are copies of its own too, so writing into them changes
    // nothing the compiler keeps.
    Arena a = arena_make();
    Build_State state = {};
    state.is_build_program = true;
    CHECK_STR(run_build_program(&a, "build_options_keep_their_own_copy_of_the_name",
                                "#import \"Compiler\";\n"
                                "#run {\n"
                                "    bytes : [4]u8;\n"
                                "    bytes[0] = 103; bytes[1] = 97; bytes[2] = 109; bytes[3] = 101;\n"
                                "    name : string;\n"
                                "    name.data = bytes.data;\n"
                                "    name.count = 4;\n"
                                "    w := create_workspace(name);\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = name;\n"
                                "    names : [2]string;\n"
                                "    names[0] = name;\n"
                                "    names[1] = \"all\";\n"
                                "    o.dynamic = names;\n"
                                "    set_build_options(w, o);\n"
                                "    bytes[0] = 120;\n"
                                "    names[1] = \"none\";\n"
                                "    again := get_build_options(w);\n"
                                "    again.output_name.data.* = 120;\n"
                                "    again.dynamic[0].data.* = 120;\n"
                                "    again.dynamic[1] = \"x\";\n"
                                "}\n"
                                "main :: () {}\n",
                                &state),
              "");
    CHECK_EQ(state.workspaces.count, 1);
    if (state.workspaces.count == 1) {
        CHECK_STR(state.workspaces[0].name, "game");
        CHECK_STR(state.workspaces[0].output_name, "game");
        CHECK_EQ(state.workspaces[0].dynamic.count, 2);
        if (state.workspaces[0].dynamic.count == 2) {
            CHECK_STR(state.workspaces[0].dynamic[0], "game");
            CHECK_STR(state.workspaces[0].dynamic[1], "all");
        }
    }
    build_state_free(&state);
    arena_free(&a);
}

TEST(set_build_options_replaces_the_dynamic_names) {
    // Each set_build_options call's dynamic names replace the ones before,
    // rather than adding to them: get_build_options gives back the two set
    // (2 * 100 + 5 * 10 + 3), setting what it gave keeps them (the same
    // again, so D is 253253), and the last call leaves raylib alone.
    Arena a = arena_make();
    Build_State state = {};
    state.is_build_program = true;
    Ast_File *tree = nullptr;
    CHECK_STR(run_build_program(&a, "set_build_options_replaces_the_dynamic_names",
                                "#import \"Compiler\";\n"
                                "names :: () -> int {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.dynamic = string.[\"greet\", \"all\"];\n"
                                "    set_build_options(w, o);\n"
                                "    again := get_build_options(w);\n"
                                "    n := again.dynamic.count * 100 + again.dynamic[0].count * 10 + "
                                "again.dynamic[1].count;\n"
                                "    set_build_options(w, again);\n"
                                "    back := get_build_options(w);\n"
                                "    n = n * 1000 + back.dynamic.count * 100 + back.dynamic[0].count * 10 + "
                                "back.dynamic[1].count;\n"
                                "    o.dynamic = string.[\"raylib\"];\n"
                                "    set_build_options(w, o);\n"
                                "    return n;\n"
                                "}\n"
                                "D :: #run names();\n"
                                "main :: () {}\n",
                                &state, nullptr, &tree),
              "");
    Checked c = {nullptr, tree, true};
    Ast *d = global_named(&c, "D");
    CHECK(d->is_constant);
    CHECK_EQ(d->constant, 253253);
    CHECK_EQ(state.workspaces.count, 1);
    if (state.workspaces.count == 1) {
        CHECK_EQ(state.workspaces[0].dynamic.count, 1);
        if (state.workspaces[0].dynamic.count == 1) CHECK_STR(state.workspaces[0].dynamic[0], "raylib");
    }
    build_state_free(&state);

    // A call that's refused changes nothing: the names set before stay, and
    // so does the output's name, which the refused call would have changed
    // to "other".
    state = {};
    state.is_build_program = true;
    CHECK_STR(run_build_program(&a, "set_build_options_replaces_the_dynamic_names",
                                "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.dynamic = string.[\"greet\"];\n"
                                "    set_build_options(w, o);\n"
                                "    o.output_name = \"other\";\n"
                                "    o.dynamic = string.[\"\"];\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n",
                                &state),
              "2:1: #run failed: runtime error: a dynamic name can't be empty\n"
              "    in #run (PATH:9:5)\n");
    CHECK_EQ(state.workspaces.count, 1);
    if (state.workspaces.count == 1) {
        CHECK_STR(state.workspaces[0].output_name, "");
        CHECK_EQ(state.workspaces[0].dynamic.count, 1);
        if (state.workspaces[0].dynamic.count == 1) CHECK_STR(state.workspaces[0].dynamic[0], "greet");
    }
    build_state_free(&state);
    arena_free(&a);
}

TEST(set_build_options_takes_a_dynamic_name_holding_a_zero_byte) {
    // Unlike the output's name, a dynamic name holding a zero byte isn't
    // refused: it's kept whole, its count too, and names no library, a
    // mistake the driver says once the program has checked.
    Arena a = arena_make();
    Build_State state = {};
    state.is_build_program = true;
    CHECK_STR(run_build_program(&a, "set_build_options_takes_a_dynamic_name_holding_a_zero_byte",
                                "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.dynamic = string.[\"ray\\0blib\"];\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n",
                                &state),
              "");
    CHECK_EQ(state.workspaces.count, 1);
    if (state.workspaces.count == 1) {
        CHECK_EQ(state.workspaces[0].dynamic.count, 1);
        if (state.workspaces[0].dynamic.count == 1)
            CHECK(string_eq(state.workspaces[0].dynamic[0], String{(const u8 *)"ray\0blib", 8}));
    }
    build_state_free(&state);
    arena_free(&a);
}

// The messages of `text` run as a build program (run_build_program) in a
// fresh state, its is_build_program set.
static String build_failure(Arena *a, const char *text) {
    Build_State state = {};
    state.is_build_program = true;
    String result = run_build_program(a, "compiler_procedures_fail_like_runtime_errors", text, &state);
    build_state_free(&state);
    return result;
}

TEST(compiler_procedures_fail_like_runtime_errors) {
    // Each is a runtime error: the #run fails, at the call's name, with the
    // calls that led there.
    Arena a = arena_make();
    // A workspace no create_workspace made; every procedure checks its own
    // first, before the file's existence, its .rig, or the output's name.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run { w : Workspace; w.id = 7; add_build_file(w, \"x.rig\"); }\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no workspace with id 7\n"
              "    in #run (PATH:2:33)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run { w : Workspace; w.id = 3; add_build_file(w, \"notes.txt\"); }\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no workspace with id 3\n"
              "    in #run (PATH:2:33)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run { w : Workspace; get_build_options(w); }\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no workspace with id 0\n"
              "    in #run (PATH:2:23)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run { w : Workspace; o : Build_Options; o.output_name = \"game.rig\"; "
                                "set_build_options(w, o); }\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no workspace with id 0\n"
              "    in #run (PATH:2:70)\n");
    // Once a workspace is made, the id one past it and a negative id are
    // still no workspace's.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run { w := create_workspace(\"game\"); v := w; v.id = 2; "
                                "add_build_file(v, \"x.rig\"); }\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no workspace with id 2\n"
              "    in #run (PATH:2:57)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run { w := create_workspace(\"game\"); v := w; v.id = -1; get_build_options(v); }\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no workspace with id -1\n"
              "    in #run (PATH:2:58)\n");
    // Two workspaces of one name.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    create_workspace(\"game\");\n"
                                "    create_workspace(\"game\");\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's already a workspace 'game'\n"
              "    in #run (PATH:4:5)\n");
    // A name holding a zero byte is said whole, the zero written \0.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    create_workspace(\"a\\0b\");\n"
                                "    create_workspace(\"a\\0b\");\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's already a workspace 'a\\0b'\n"
              "    in #run (PATH:4:5)\n");
    // A file that isn't there, named as given.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    add_build_file(w, \"src/missing.rig\");\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no file 'src/missing.rig'\n"
              "    in #run (PATH:4:5)\n");
    // A file that isn't a .rig file, whether it's there or not.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    add_build_file(w, \"notes.txt\");\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'notes.txt' isn't a .rig file\n"
              "    in #run (PATH:4:5)\n");
    // Such a path holding a zero byte is said whole too.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    add_build_file(w, \"a\\0.txt\");\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'a\\0.txt' isn't a .rig file\n"
              "    in #run (PATH:4:5)\n");
    // An output named as a source file is.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \"game.rig\";\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: the output 'game.rig' ends in .rig; is it the source file?\n"
              "    in #run (PATH:6:5)\n");
    // An output that names a directory, its last part empty, "." or "..",
    // as -o refuses one: it names no file to write the program to.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \"bin/\";\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: the output 'bin/' names a directory, not a file\n"
              "    in #run (PATH:6:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \".\";\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: the output '.' names a directory, not a file\n"
              "    in #run (PATH:6:5)\n");
    // An output name holding a zero byte, which the system would take as
    // its end: "main.rig\0" doesn't end in .rig, but would name main.rig,
    // the source, which the linker would overwrite.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \"main.rig\\0\";\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: an output name can't contain a zero byte\n"
              "    in #run (PATH:6:5)\n");
    // An empty dynamic name, which names no library, as --dynamic "" is a
    // usage error: refused when it's set, whatever comes before it.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.dynamic = string.[\"greet\", \"\"];\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: a dynamic name can't be empty\n"
              "    in #run (PATH:6:5)\n");
    // A view of names whose count is below zero, and a name in it whose
    // count is, as any string given with one.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    names := string.[\"greet\"];\n"
                                "    v : []string = names;\n"
                                "    v.count = -1;\n"
                                "    o.dynamic = v;\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'set_build_options' was given a view with a negative count\n"
              "    in #run (PATH:9:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    s := \"greet\";\n"
                                "    s.count = -1;\n"
                                "    names : [1]string;\n"
                                "    names[0] = s;\n"
                                "    o.dynamic = names;\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'set_build_options' was given a string with a negative count\n"
              "    in #run (PATH:10:5)\n");
    // The output's name is checked before the dynamic names.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \"game.rig\";\n"
                                "    o.dynamic = string.[\"\"];\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: the output 'game.rig' ends in .rig; is it the source file?\n"
              "    in #run (PATH:7:5)\n");
    // A string or a view whose data is null though its count isn't zero,
    // as a zeroed one whose count was set afterwards is, given to each
    // procedure taking one: refused, never read.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    name : string;\n"
                                "    name.count = 4;\n"
                                "    o.output_name = name;\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'set_build_options' was given a string with a count but no data\n"
              "    in #run (PATH:8:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    v : []string;\n"
                                "    v.count = 2;\n"
                                "    o.dynamic = v;\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'set_build_options' was given a view with a count but no data\n"
              "    in #run (PATH:8:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    s : string;\n"
                                "    s.count = 3;\n"
                                "    names : [1]string;\n"
                                "    names[0] = s;\n"
                                "    o.dynamic = names;\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'set_build_options' was given a string with a count but no data\n"
              "    in #run (PATH:10:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    name : string;\n"
                                "    name.count = 4;\n"
                                "    create_workspace(name);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'create_workspace' was given a string with a count but no data\n"
              "    in #run (PATH:5:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    path : string;\n"
                                "    path.count = 12;\n"
                                "    add_build_file(w, path);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'add_build_file' was given a string with a count but no data\n"
              "    in #run (PATH:6:5)\n");
    // A string with no bytes to copy, given to each procedure taking one.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    name := \"game\";\n"
                                "    name.count = -1;\n"
                                "    create_workspace(name);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'create_workspace' was given a string with a negative count\n"
              "    in #run (PATH:5:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    o := get_build_options(w);\n"
                                "    o.output_name = \"game\";\n"
                                "    o.output_name.count = -1;\n"
                                "    set_build_options(w, o);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'set_build_options' was given a string with a negative count\n"
              "    in #run (PATH:7:5)\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    path := \"src/main.rig\";\n"
                                "    path.count = -1;\n"
                                "    add_build_file(w, path);\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: 'add_build_file' was given a string with a negative count\n"
              "    in #run (PATH:6:5)\n");
    // A path holding a zero byte names no file, though the system, given
    // the bytes before it, would find src/main.rig there.
    write_build_file(&a, compiler_test_directory(&a, "compiler_procedures_fail_like_runtime_errors"), "src",
                     "src/main.rig", "main :: () {}\n");
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "#run {\n"
                                "    w := create_workspace(\"game\");\n"
                                "    add_build_file(w, \"src/main.rig\\0.rig\");\n"
                                "}\n"
                                "main :: () {}\n"),
              "2:1: #run failed: runtime error: there's no file 'src/main.rig\\0.rig'\n"
              "    in #run (PATH:4:5)\n");
    // In a procedure the #run calls: its frame first, at the #compiler
    // call's name, then the #run's, at the ordinary call of make, which is
    // at its statement.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "make :: () { create_workspace(\"a\"); create_workspace(\"a\"); }\n"
                                "#run make();\n"
                                "main :: () {}\n"),
              "3:1: #run failed: runtime error: there's already a workspace 'a'\n"
              "    in make (PATH:2:37)\n"
              "    in #run (PATH:3:1)\n");
    // In a default value a call leaves out (issue #155): at the #compiler
    // call's name still, in open's signature, not at the statement whose
    // call of open fills the default in.
    CHECK_STR(build_failure(&a, "#import \"Compiler\";\n"
                                "open :: (w: Workspace = create_workspace(\"a\")) -> s64 { return w.id; }\n"
                                "#run {\n"
                                "    open();\n"
                                "    open();\n"
                                "}\n"
                                "main :: () {}\n"),
              "3:1: #run failed: runtime error: there's already a workspace 'a'\n"
              "    in #run (PATH:2:25)\n");
    arena_free(&a);
}

TEST(create_workspace_needs_a_build_program) {
    // A program with main is built, so it builds nothing itself: making a
    // workspace fails, even while compiling.
    Arena a = arena_make();
    Build_State state = {};
    CHECK_STR(run_build_program(&a, "create_workspace_needs_a_build_program",
                                "#import \"Compiler\";\n"
                                "#run { create_workspace(\"x\"); }\n"
                                "main :: () {}\n",
                                &state),
              "2:1: #run failed: runtime error: a program with 'main' can't create workspaces\n"
              "    in #run (PATH:2:8)\n");
    CHECK_EQ(state.workspaces.count, 0);
    build_state_free(&state);
    arena_free(&a);
}

TEST(compiler_procedures_unknown_to_the_compiler_fail) {
    // A module of the test's own places declares #compiler procedures the
    // compiler doesn't do as declared: one it has no procedure for, and
    // three whose names it knows: one with another count of parameters, one
    // with as many but not addresses, and one with a scalar result. Each
    // call fails, before anything is read. The program has a main, as every
    // one here does (run_build_program).
    Arena a = arena_make();
    String dir = compiler_test_directory(&a, "compiler_procedures_unknown_to_the_compiler_fail");
    Module_Places places = test_places(&a, dir);
    write_module(&a, places.places[0], "Fake",
                 "nothing :: () #compiler;\n"
                 "create_workspace :: () #compiler;\n"
                 "get_build_options :: (a: int, b: int) #compiler;\n"
                 "add_build_file :: (w: string, p: string) -> int #compiler;\n");
    Build_State state = {};
    state.is_build_program = true;
    CHECK_STR(run_build_program(&a, "compiler_procedures_unknown_to_the_compiler_fail",
                                "#import \"Fake\";\n"
                                "#run nothing();\n"
                                "#run create_workspace();\n"
                                "#run get_build_options(1, 2);\n"
                                "#run add_build_file(\"a\", \"b.rig\");\n"
                                "main :: () {}\n",
                                &state, &places),
              "2:1: #run failed: runtime error: the compiler has no procedure 'nothing'\n"
              "    in #run (PATH:2:6)\n"
              "3:1: #run failed: runtime error: 'create_workspace' isn't declared as the compiler implements it\n"
              "    in #run (PATH:3:6)\n"
              "4:1: #run failed: runtime error: 'get_build_options' isn't declared as the compiler implements it\n"
              "    in #run (PATH:4:6)\n"
              "5:1: #run failed: runtime error: 'add_build_file' isn't declared as the compiler implements it\n"
              "    in #run (PATH:5:6)\n");
    CHECK_EQ(state.workspaces.count, 0);
    build_state_free(&state);
    arena_free(&a);
}

TEST(compiler_procedures_by_rig_name) {
    // The compiler finds a #compiler procedure by its Rig name, its C name
    // (ir_c_name), not by its symbol, Compiler.create_workspace (spec 10.7).
    // A module of the program's own declaring a create_workspace, an
    // ordinary procedure under its own symbol, m.create_workspace, changes
    // nothing: the build program's call makes a workspace, and m's own
    // code's call is m's.
    Arena a = arena_make();
    String dir = compiler_test_directory(&a, "compiler_procedures_by_rig_name");
    CHECK(os_make_directory(string_printf(&a, STR_FMT "/modules", STR_ARG(dir))));
    write_build_file(&a, dir, "modules/m", "modules/m/module.rig",
                     "create_workspace :: (n: int) -> int { return n + 1; }\n"
                     "m_value :: () -> int { return create_workspace(41); }\n");
    Build_State state = {};
    state.is_build_program = true;
    Ast_File *tree = nullptr;
    CHECK_STR(run_build_program(&a, "compiler_procedures_by_rig_name",
                                "#import \"Compiler\";\n"
                                "M :: #import \"m\";\n"
                                "#run { create_workspace(\"game\"); }\n"
                                "V :: #run M.m_value();\n"
                                "main :: () {}\n",
                                &state, nullptr, &tree),
              "");
    CHECK_EQ(state.workspaces.count, 1);
    if (state.workspaces.count == 1) CHECK_STR(state.workspaces[0].name, "game");
    Checked c = {nullptr, tree, true};
    Ast *v = global_named(&c, "V");
    CHECK(v->is_constant);
    CHECK_EQ(v->constant, 42);
    build_state_free(&state);
    arena_free(&a);
}
