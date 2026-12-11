// test_lsp_check.cpp: rig lsp-check, the language server's checker
// (src/lsp_check.h, issue #310): its input read, well formed and not; the
// main file's path as the loader is given it; and the index of programs
// in .build/tests/lsp_check, checked in this process as the command checks
// them (lsp_check.cpp's lsp_check_index), read back with json_parse: a
// byte-order mark's offsets, a main file that is only an overlay, a
// module's made program, and an error in it, which has no place; a program
// that can't be loaded, and one refused once loaded, whose library's files
// are still read-only, and a module refused so, whose made main file is
// still made; a file's own imports; and a message's related lines and
// their places. The command itself, its stdout set aside and its index
// whole, is bin/run-tests' (tests/lsp/index).

#include "test.h"

#include "../../src/lsp_check.h"

// An absolute directory of the host's, as JSON writes it and as it's read:
// the paths of the input tests.
#ifdef _WIN32
#define LSP_W_JSON "C:\\\\w\\\\"
#define LSP_W "C:\\w\\"
#else
#define LSP_W_JSON "/w/"
#define LSP_W "/w/"
#endif

TEST(lsp_check_input_good) {
    Arena a = arena_make();
    const char *text = "{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"test\",\"run_compile_time_code\":false,"
                       "\"overlays\":{\"" LSP_W_JSON "main.rig\":\"main :: () {}\\n\",\"" LSP_W_JSON
                       "b.rig\":\"b :: 1;\\n\"}}";
    Lsp_Check_Input in = {};
    String why = {};
    CHECK(lsp_check_read_input(&a, str(text), &in, &why));
    CHECK_STR(why, "");
    CHECK_STR(in.main, LSP_W "main.rig");
    CHECK_EQ(in.mode, PROGRAM_MODE_TEST);
    CHECK(!in.run_compile_time_code);
    CHECK_EQ(in.overlay_paths.count, 2);
    CHECK_EQ(in.overlay_texts.count, 2);
    if (in.overlay_paths.count == 2 && in.overlay_texts.count == 2) {
        CHECK_STR(in.overlay_paths[0], LSP_W "main.rig");
        CHECK_STR(in.overlay_texts[0], "main :: () {}\n");
        CHECK_STR(in.overlay_paths[1], LSP_W "b.rig");
        CHECK_STR(in.overlay_texts[1], "b :: 1;\n");
    }
    lsp_check_input_free(&in);

    // Every mode's word, and no overlays at all.
    const char *words[] = {"program", "test", "module", "build"};
    Program_Mode modes[] = {PROGRAM_MODE_PROGRAM, PROGRAM_MODE_TEST, PROGRAM_MODE_MODULE, PROGRAM_MODE_BUILD};
    for (s32 i = 0; i < 4; i++) {
        String input = string_printf(&a,
                                     "{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"%s\","
                                     "\"run_compile_time_code\":true,\"overlays\":{}}",
                                     words[i]);
        CHECK(lsp_check_read_input(&a, input, &in, &why));
        CHECK_EQ(in.mode, modes[i]);
        CHECK(in.run_compile_time_code);
        CHECK_EQ(in.overlay_paths.count, 0);
        lsp_check_input_free(&in);
    }
    arena_free(&a);
}

struct Lsp_Input_Case {
    const char *input;
    const char *why;
};

#define LSP_REST ",\"mode\":\"program\",\"run_compile_time_code\":true,\"overlays\":{}}"

static const Lsp_Input_Case LSP_INPUT_CASES[] = {
    {"[1]", "it isn't a JSON object"},
    {"{\"mode\":\"program\",\"run_compile_time_code\":true,\"overlays\":{}}", "'main' is missing"},
    {"{\"main\":3" LSP_REST, "'main' must be an absolute path"},
    {"{\"main\":\"main.rig\"" LSP_REST, "'main' must be an absolute path"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"exe\",\"run_compile_time_code\":true,\"overlays\":{}}",
     "'mode' must be program, test, module or build"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"run_compile_time_code\":true,\"overlays\":{}}",
     "'mode' must be program, test, module or build"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"program\",\"run_compile_time_code\":\"yes\",\"overlays\":{}}",
     "'run_compile_time_code' must be true or false"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"program\",\"run_compile_time_code\":true}",
     "'overlays' must be an object, of paths and texts"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"program\",\"run_compile_time_code\":true,\"overlays\":[]}",
     "'overlays' must be an object, of paths and texts"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"program\",\"run_compile_time_code\":true,"
     "\"overlays\":{\"" LSP_W_JSON "a.rig\":\"\",\"" LSP_W_JSON "b.rig\":1}}",
     "the overlay '" LSP_W "b.rig' must be a text, a string"},
    {"{\"main\":\"" LSP_W_JSON "main.rig\",\"mode\":\"program\",\"run_compile_time_code\":true,"
     "\"overlays\":{\"b.rig\":\"\"}}",
     "the overlay 'b.rig' must be an absolute path"},
    {"{\"main\":", "byte 8: expected a value, found the end of the text"},
};

TEST(lsp_check_input_bad) {
    Arena a = arena_make();
    for (const Lsp_Input_Case &c : LSP_INPUT_CASES) {
        Lsp_Check_Input in = {};
        String why = {};
        CHECK(!lsp_check_read_input(&a, str(c.input), &in, &why));
        CHECK_STR(why, c.why);
        // Nothing is left to free.
        CHECK_EQ(in.overlay_paths.capacity, 0);
        CHECK_EQ(in.overlay_texts.capacity, 0);
    }
    arena_free(&a);
}

struct Main_Path_Case {
    const char *main;
    const char *directory;
    const char *expected;
};

static const Main_Path_Case MAIN_PATH_CASES[] = {
#ifdef _WIN32
    {"C:\\w\\src\\a.rig", "C:\\w", "src/a.rig"},
    {"C:\\w\\a.rig", "C:\\w\\", "a.rig"},
    {"C:\\a.rig", "C:\\", "a.rig"},
    {"C:\\W\\a.rig", "c:\\w", "a.rig"},  // the case folded, as Windows folds names
    {"C:\\wx\\a.rig", "C:\\w", "C:\\wx\\a.rig"},
    {"D:\\w\\a.rig", "C:\\w", "D:\\w\\a.rig"},
#else
    {"/w/src/a.rig", "/w", "src/a.rig"},
    {"/w/a.rig", "/w/", "a.rig"},
    {"/a.rig", "/", "a.rig"},
    {"/W/a.rig", "/w", "/W/a.rig"},  // Linux's names have a case
    {"/wx/a.rig", "/w", "/wx/a.rig"},
    {"/w/a\\b.rig", "/w", "a\\b.rig"},  // a backslash is a name's on Linux
#endif
    {"/x/a.rig", "/w", "/x/a.rig"},
};

TEST(lsp_check_main_path_cases) {
    Arena a = arena_make();
    for (const Main_Path_Case &c : MAIN_PATH_CASES) {
        CHECK_STR(lsp_check_main_path(&a, str(c.main), str(c.directory)), c.expected);
    }
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Indexes

// .build/tests/lsp_check/NAME, emptied and made, absolute.
static String lsp_check_directory(Arena *a, const char *name) {
    String dir = string_printf(a, ".build/tests/lsp_check/%s", name);
    os_remove_tree(dir);
    CHECK(os_make_directories(dir));
    return path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
}

// Writes `text` to `name` in `dir`, making the directories on the way, and
// gives its path.
static String lsp_check_write_file(Arena *a, String dir, const char *name, String text) {
    String path = path_absolute(a, dir, str(name), HOST_IS_WINDOWS);
    CHECK(os_make_directories(path_directory(path, HOST_IS_WINDOWS)));
    CHECK(os_write_file(path, text));
    return path;
}

// The index of the program whose main file is `main`, checked in `mode`
// from this process's directory, as rig lsp-check checks it, with one
// overlay when `overlay` is given (for overlay_path); read back. What it
// says on stderr (a program that can't be loaded) is in *said, read back
// from a file that stands in for stderr meanwhile, so none of it reaches
// bin/unit-tests' own output.
static Json *lsp_check_index_of(Arena *a, String main, Program_Mode mode, String *said = nullptr,
                                String overlay_path = {}, String overlay = {}) {
    Lsp_Check_Input in = {};
    in.main = main;
    in.mode = mode;
    in.run_compile_time_code = true;
    if (overlay_path.count) {
        array_add(&in.overlay_paths, overlay_path);
        array_add(&in.overlay_texts, overlay);
    }
    String err = string_printf(a, ".build/tests/lsp_check/stderr.txt");
    fflush(stderr);
#ifdef _WIN32
    int saved = _dup(_fileno(stderr));
    FILE *file = fopen(string_cstr(a, err), "wb");
    CHECK(saved >= 0 && file);
    _dup2(_fileno(file), _fileno(stderr));
    String index = lsp_check_index(a, &in, os_current_directory(a));
    fflush(stderr);
    _dup2(saved, _fileno(stderr));
    _close(saved);
#else
    int saved = dup(fileno(stderr));
    FILE *file = fopen(string_cstr(a, err), "wb");
    CHECK(saved >= 0 && file);
    dup2(fileno(file), fileno(stderr));
    String index = lsp_check_index(a, &in, os_current_directory(a));
    fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);
#endif
    fclose(file);
    String text = {};
    CHECK(os_read_file(a, err, &text));
    if (said) *said = text;
    else CHECK_STR(text, "");
    lsp_check_input_free(&in);
    Json *root = nullptr;
    String why = {};
    CHECK(json_parse(a, index, &root, &why));
    CHECK_STR(why, "");
    return root;
}

// The integer at `j`, or -2 when it isn't one (-1 is the index's own
// "none").
static s64 json_int(const Json *j) {
    s64 value = -2;
    return json_s64(j, &value) ? value : -2;
}

// The string at `j`, or "(none)".
static String json_text(const Json *j) {
    String s = {};
    return json_string(j, &s) ? s : str("(none)");
}

// Item i of array `j`, or null.
static Json *json_item(const Json *j, s64 i) {
    return j && j->kind == JSON_ARRAY && i >= 0 && i < j->count ? j->items[i] : nullptr;
}

static s64 json_count(const Json *j) {
    return j && (j->kind == JSON_ARRAY || j->kind == JSON_OBJECT) ? j->count : -1;
}

// 16 lower-case hex digits of hash_string(text), as the index writes them.
static String hash_text(Arena *a, String text) {
    return string_printf(a, "%016llx", (unsigned long long)hash_string(text));
}

TEST(lsp_check_bom_offsets) {
    // A byte-order mark starts line 1, and offsets count it: 'nosuch' at
    // Rig's 1:6 is at byte 8, after the mark's three.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "bom");
    String text = str("\xEF\xBB\xBFx :: nosuch;\nmain :: () {}\n");
    String main = lsp_check_write_file(&a, dir, "main.rig", text);
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *file = json_item(json_get(index, "files"), 0);
    CHECK_STR(json_text(json_get(file, "path")), string_cstr(&a, main));
    bool project = false;
    CHECK(json_bool(json_get(file, "project"), &project) && project);
    CHECK(!json_get(file, "made"));
    CHECK_STR(json_text(json_get(file, "hash")), string_cstr(&a, hash_text(&a, text)));
    CHECK_EQ(json_int(json_get(file, "module")), 0);
    // Preload's file, read-only, in its module.
    Json *preload = json_item(json_get(index, "files"), 1);
    CHECK(json_bool(json_get(preload, "project"), &project) && !project);
    CHECK_EQ(json_int(json_get(index, "preload")), 1);
    CHECK_EQ(json_int(json_get(preload, "module")), 1);
    Json *modules = json_get(index, "modules");
    CHECK_STR(json_text(json_get(json_item(modules, 0), "name")), "");
    CHECK_EQ(json_int(json_get(json_item(modules, 0), "file")), -1);
    CHECK_STR(json_text(json_get(json_item(modules, 1), "name")), "Preload");
    CHECK_EQ(json_int(json_get(json_item(modules, 1), "file")), 1);
    Json *diagnostics = json_get(index, "diagnostics");
    CHECK_EQ(json_count(diagnostics), 1);
    Json *d = json_item(diagnostics, 0);
    CHECK_EQ(json_int(json_get(d, "file")), 0);
    CHECK_EQ(json_int(json_item(json_get(d, "range"), 0)), 8);
    CHECK_EQ(json_int(json_item(json_get(d, "range"), 1)), 14);
    CHECK_STR(json_text(json_get(d, "message")), "unknown identifier 'nosuch'");
    CHECK(!json_get(d, "related"));
    arena_free(&a);
}

TEST(lsp_check_main_only_an_overlay) {
    // The main file isn't on the disk: its overlay is its text, and the
    // program checks.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "unsaved");
    String main = path_absolute(&a, dir, str("main.rig"), HOST_IS_WINDOWS);
    String text = str("main :: () { b := nosuch; }\n");
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM, nullptr, main, text);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *file = json_item(json_get(index, "files"), 0);
    CHECK_STR(json_text(json_get(file, "path")), string_cstr(&a, main));
    CHECK_STR(json_text(json_get(file, "hash")), string_cstr(&a, hash_text(&a, text)));
    Json *d = json_item(json_get(index, "diagnostics"), 0);
    CHECK_EQ(json_count(json_get(index, "diagnostics")), 1);
    CHECK_STR(json_text(json_get(d, "message")), "unknown identifier 'nosuch'");
    CHECK_EQ(json_int(json_item(json_get(d, "range"), 0)), 18);
    CHECK_EQ(json_int(json_item(json_get(d, "range"), 1)), 24);
    arena_free(&a);
}

TEST(lsp_check_module_mode) {
    // modules/shapes/module.rig, with no rig.lock around it: the program is
    // the made rig-test-shapes.rig beside modules/, which isn't the
    // project's, and its tests are the module's.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "module");
    String module = lsp_check_write_file(
        &a, dir, "modules/shapes/module.rig",
        str("#import \"Testing\";\n\narea :: (side: int) -> int { return side * side; }\n\n"
            "test_area :: (t: *Test_State) #test { expect(t, area(2) == 4); }\n"));
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE);
    bool loaded = false, flag = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *files = json_get(index, "files");
    Json *made = json_item(files, 0);
    CHECK_STR(json_text(json_get(made, "path")),
              string_cstr(&a, path_absolute(&a, dir, str("rig-test-shapes.rig"), HOST_IS_WINDOWS)));
    CHECK(json_bool(json_get(made, "made"), &flag) && flag);
    CHECK(json_bool(json_get(made, "project"), &flag) && !flag);
    CHECK_STR(json_text(json_get(made, "hash")), string_cstr(&a, hash_text(&a, str("#import \"shapes\";\n"))));
    bool found = false;
    for (s64 i = 1; i < json_count(files); i++) {
        Json *file = json_item(files, i);
        if (!string_eq(json_text(json_get(file, "path")), module)) continue;
        found = true;
        CHECK(json_bool(json_get(file, "project"), &flag) && flag);
        CHECK(!json_get(file, "made"));
    }
    CHECK(found);
    CHECK_EQ(json_count(json_get(index, "diagnostics")), 0);
    arena_free(&a);
}

TEST(lsp_check_not_loaded) {
    // A module's directory with no module.rig: said on stderr as rig test
    // DIR says it, and an index that says so, with nothing read.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "no_module");
    String module = path_absolute(&a, dir, str("module.rig"), HOST_IS_WINDOWS);
    String said = {};
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE, &said);
    CHECK_STR(said, string_cstr(&a, string_printf(&a, "rig: error: '" STR_FMT "' has no module.rig\n", STR_ARG(module))));
    Json_Writer w = {};
    json_write_json(&w, index);
    CHECK_STR(json_take(&a, &w), "{\"loaded\":false,\"files\":[],\"diagnostics\":[]}");

    // A main file that can't be read.
    String main = path_absolute(&a, dir, str("main.rig"), HOST_IS_WINDOWS);
    index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM, &said);
    CHECK(starts_with(said, "rig: error: cannot read '"));
    json_write_json(&w, index);
    CHECK_STR(json_take(&a, &w), "{\"loaded\":false,\"files\":[],\"diagnostics\":[]}");
    arena_free(&a);
}

TEST(lsp_check_not_loaded_library_file) {
    // A module refused once the program was loaded (test_module_is_given):
    // the index says "loaded" false, but the tree is there, and a library's
    // file, in no module's place, is still read-only.
    Arena a = arena_make();
    Compilation c = {};
    c.arena = &a;
    diag_add_file(&c.d, str("main.rig"), str("x\n"));
    diag_add_file(&c.d, str("lib/module.rig"), str("y\n"));
    c.d.files[0].absolute_path = str(LSP_W "main.rig");
    c.d.files[1].absolute_path = str(LSP_W "lib_module.rig");
    Ast_File tree = {};
    Ast_Scope program = {};
    program.module_file = -1;
    Ast_Scope library = {};
    library.name = str("lib");
    library.module_file = 1;
    library.library = true;
    array_add(&tree.scopes, program);
    array_add(&tree.scopes, library);
    array_add(&tree.file_scope, 0);
    array_add(&tree.file_scope, 1);
    c.tree = &tree;
    Json_Writer w = {};
    lsp_check_write_index(&w, &c, nullptr, false, {});
    String expected = string_printf(&a,
                                    "{\"loaded\":false,\"files\":["
                                    "{\"path\":\"" LSP_W_JSON "main.rig\",\"project\":true,\"hash\":\"" STR_FMT "\"},"
                                    "{\"path\":\"" LSP_W_JSON "lib_module.rig\",\"project\":false,"
                                    "\"hash\":\"" STR_FMT "\"}],\"diagnostics\":[]}",
                                    STR_ARG(hash_text(&a, c.d.files[0].text)), STR_ARG(hash_text(&a, c.d.files[1].text)));
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));
    array_free(&tree.scopes);
    array_free(&tree.file_scope);
    compilation_free(&c);
    arena_free(&a);
}

TEST(lsp_check_module_refused) {
    // vendor/shapes, in a project whose `shapes` is modules/shapes: the
    // module is refused once the program is loaded, as rig test DIR refuses
    // it, and the index says "loaded" false, with no modules, its made main
    // file still made and not the project's, and modules/shapes/module.rig
    // the project's.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "refused");
    lsp_check_write_file(&a, dir, "rig.lock", str("rig.lock 1\n"));
    String found = lsp_check_write_file(&a, dir, "modules/shapes/module.rig", str("area :: 1;\n"));
    String module = lsp_check_write_file(&a, dir, "vendor/shapes/module.rig", str("area :: 2;\n"));
    String said = {};
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE, &said);
    CHECK_STR(said, string_cstr(&a, string_printf(&a,
                                                  "rig: error: '" STR_FMT "' isn't the module 'shapes' this project "
                                                  "finds; that is '" STR_FMT "'\n",
                                                  STR_ARG(module), STR_ARG(path_directory(found, HOST_IS_WINDOWS)))));
    bool loaded = true, flag = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && !loaded);
    CHECK(!json_get(index, "modules"));
    Json *files = json_get(index, "files");
    Json *made = json_item(files, 0);
    CHECK_STR(json_text(json_get(made, "path")),
              string_cstr(&a, path_absolute(&a, dir, str("rig-test-shapes.rig"), HOST_IS_WINDOWS)));
    CHECK(json_bool(json_get(made, "made"), &flag) && flag);
    CHECK(json_bool(json_get(made, "project"), &flag) && !flag);
    CHECK(!json_get(made, "module"));
    bool seen = false;
    for (s64 i = 1; i < json_count(files); i++) {
        Json *file = json_item(files, i);
        if (!string_eq(json_text(json_get(file, "path")), found)) continue;
        seen = true;
        CHECK(json_bool(json_get(file, "project"), &flag) && flag);
        CHECK(!json_get(file, "made"));
    }
    CHECK(seen);
    arena_free(&a);
}

TEST(lsp_check_file_imports) {
    // A file's own imports, after its #scope_file: b.rig's alone, Basic's
    // module; main.rig, which #loads it, imports nothing.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "file_imports");
    String main = lsp_check_write_file(&a, dir, "main.rig", str("#load \"b.rig\";\n\nmain :: () {}\n"));
    String b = lsp_check_write_file(&a, dir, "b.rig", str("#scope_file\n#import \"Basic\";\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *files = json_get(index, "files");
    CHECK_STR(json_text(json_get(json_item(files, 0), "path")), string_cstr(&a, main));
    CHECK(!json_get(json_item(files, 0), "imports"));
    bool seen = false;
    for (s64 i = 1; i < json_count(files); i++) {
        Json *file = json_item(files, i);
        if (!string_eq(json_text(json_get(file, "path")), b)) continue;
        seen = true;
        Json *imports = json_get(file, "imports");
        CHECK_EQ(json_count(imports), 1);
        Json *basic = json_item(json_get(index, "modules"), json_int(json_item(imports, 0)));
        CHECK_STR(json_text(json_get(basic, "name")), "Basic");
    }
    CHECK(seen);
    arena_free(&a);
}

TEST(lsp_check_made_file_error) {
    // A module's made main file whose import finds no module (lost/shapes,
    // in no modules/ directory and with no rig.lock around it): the error
    // is the made file's, which no editor has open, so it has no place.
    Arena a = arena_make();
    String dir = lsp_check_directory(&a, "made_error");
    String module = lsp_check_write_file(&a, dir, "lost/shapes/module.rig", str("area :: 1;\n"));
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    CHECK_EQ(json_count(json_get(index, "diagnostics")), 1);
    Json *d = json_item(json_get(index, "diagnostics"), 0);
    CHECK(starts_with(json_text(json_get(d, "message")), "there's no module 'shapes'"));
    CHECK(!json_get(d, "file"));
    CHECK(!json_get(d, "range"));
    arena_free(&a);
}

TEST(lsp_check_related_places) {
    // A failed #run's frames and an instance's chain, after the message:
    // each line trimmed, and its place when it ends in one of the files'
    // paths, as messages name them, then :L:C, after a space or in
    // parentheses; the longest path that does, whichever order the files
    // are in (b.rig, y b.rig and x y b.rig all end "x y b.rig:1:2").
    // Written for a program not loaded, whose index has only files and
    // diagnostics.
    Arena a = arena_make();
    Compilation c = {};
    c.arena = &a;
    diag_add_file(&c.d, str("b.rig"), str("x\ny\n"));
    diag_add_file(&c.d, str("sub/b.rig"), str("\xEF\xBB\xBF" "abc\ndef\n"));
    c.d.files[0].absolute_path = str(LSP_W "b.rig");
    diag_add_file(&c.d, str("x y b.rig"), str("pq\n"));
    diag_add_file(&c.d, str("y b.rig"), str("r\n"));
    c.d.files[1].absolute_path = str(LSP_W "sub_b.rig");
    c.d.files[2].absolute_path = str(LSP_W "x_y_b.rig");
    c.d.files[3].absolute_path = str(LSP_W "y_b.rig");
    diag_error(&c.d, {1, 2, 2}, "oops");
    diag_add_lines(&c.d, str("    in f (sub/b.rig:1:2)\n    ... 3 more calls\n    in g (b.rig:2:1)\n"));
    c.d.context = str("    in 'max' with T = int, called at sub/b.rig:2:3\n    in 'h', called at nob.rig:1:1\n"
                      "    in 'k', called at x y b.rig:1:2\n");
    diag_error(&c.d, {}, "no place");
    c.d.context = {};
    Json_Writer w = {};
    lsp_check_write_index(&w, &c, nullptr, false, {});
    String files = string_printf(&a,
                                 "{\"path\":\"" LSP_W_JSON "b.rig\",\"project\":true,\"hash\":\"" STR_FMT "\"},"
                                 "{\"path\":\"" LSP_W_JSON "sub_b.rig\",\"project\":true,"
                                 "\"hash\":\"" STR_FMT "\"},"
                                 "{\"path\":\"" LSP_W_JSON "x_y_b.rig\",\"project\":true,"
                                 "\"hash\":\"" STR_FMT "\"},"
                                 "{\"path\":\"" LSP_W_JSON "y_b.rig\",\"project\":true,"
                                 "\"hash\":\"" STR_FMT "\"}",
                                 STR_ARG(hash_text(&a, c.d.files[0].text)), STR_ARG(hash_text(&a, c.d.files[1].text)),
                                 STR_ARG(hash_text(&a, c.d.files[2].text)), STR_ARG(hash_text(&a, c.d.files[3].text)));
    String expected = string_printf(
        &a,
        "{\"loaded\":false,\"files\":[" STR_FMT "],\"diagnostics\":["
        "{\"file\":1,\"range\":[8,8],\"message\":\"oops\",\"related\":["
        "{\"message\":\"in f (sub/b.rig:1:2)\",\"file\":1,\"at\":4},"
        "{\"message\":\"... 3 more calls\"},"
        "{\"message\":\"in g (b.rig:2:1)\",\"file\":0,\"at\":2}]},"
        "{\"message\":\"no place\",\"related\":["
        "{\"message\":\"in 'max' with T = int, called at sub/b.rig:2:3\",\"file\":1,\"at\":9},"
        "{\"message\":\"in 'h', called at nob.rig:1:1\"},"
        "{\"message\":\"in 'k', called at x y b.rig:1:2\",\"file\":2,\"at\":1}]}]}",
        STR_ARG(files));
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));
    compilation_free(&c);
    arena_free(&a);
}
