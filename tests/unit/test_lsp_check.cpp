// test_lsp_check.cpp: rig lsp-check, the language server's checker
// (src/lsp_check.h, issue #310): its input read, well formed and not; the
// main file's path as the loader is given it; and the index of programs
// in .build/tests/lsp_check, checked in this process as the command checks
// them (lsp_check.cpp's lsp_check_index), read back with json_parse: a
// byte-order mark's offsets, a main file that is only an overlay, a
// module's made program, and an error in it, which has no place; a program
// that can't be loaded, and a module refused so, whose made main file is
// still made; a file's own imports; a read-only file's lean names, which
// keep its own links to its top level; each kind of declaration's display
// text, visibility, comment and type, and a struct's, an enum's and a
// procedure's in a body; a main at the main file's 1:1 under rig test,
// where its made main is; and rig test's own rules: no main needed, and a
// Testing it can't make a main with said. Two indexes are written instead
// from a Compilation built here by hand, nothing loaded or checked, with
// lsp_check_write_index: a program refused once loaded, whose library's
// files are still read-only, and a message's related lines and their
// places. The command itself, its stdout set aside and its index whole, is
// bin/run-tests' (tests/lsp/index).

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
    {"/W/a.rig", "/w", "/W/a.rig"},  // Linux's names have a case (macOS's root volume may not: below)
    {"/wx/a.rig", "/w", "/wx/a.rig"},
    {"/w/a\\b.rig", "/w", "a\\b.rig"},  // a backslash is a name's on Linux
#endif
    {"/x/a.rig", "/w", "/x/a.rig"},
};

TEST(lsp_check_main_path_cases) {
    Arena a = arena_make();
    for (const Main_Path_Case &c : MAIN_PATH_CASES) {
        const char *expected = c.expected;
#ifndef _WIN32
        // On a volume that ignores case, as a Mac's root is by default, /W is /w.
        if (strcmp(c.main, "/W/a.rig") == 0 && os_folds_case(str("/W"))) expected = "a.rig";
#endif
        CHECK_STR(lsp_check_main_path(&a, str(c.main), str(c.directory)), expected);
    }
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Indexes

// .build/tests/lsp_check/NAME, emptied and made, absolute.
static String index_test_directory(Arena *a, const char *name) {
    String dir = string_printf(a, ".build/tests/lsp_check/%s", name);
    os_remove_tree(dir);
    CHECK(os_make_directories(dir));
    return path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
}

// Writes `text` to `name` in `dir`, making the directories on the way, and
// gives its path.
static String index_test_file(Arena *a, String dir, const char *name, String text) {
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
// bin/unit-tests' own output: stderr.txt beside `main`, in the directory
// its caller made, since bin/unit-tests -j runs this file's tests and
// test_lsp_rename.cpp's, which checks its programs here too, at once.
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
    String err = path_absolute(a, path_directory(main, HOST_IS_WINDOWS), str("stderr.txt"), HOST_IS_WINDOWS);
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

// The index's JSON, read: these four take anything, a null included, so an
// entry that is missing fails the check that reads it, not the run. The
// integer at `j`, or -2 when it isn't one (-1 is the index's own "none").
static s64 index_int(const Json *j) {
    s64 value = -2;
    return json_s64(j, &value) ? value : -2;
}

// The string at `j`, or "(none)".
static String index_text(const Json *j) {
    String s = {};
    return json_string(j, &s) ? s : str("(none)");
}

// Item i of array `j`, or null.
static Json *index_item(const Json *j, s64 i) {
    return j && j->kind == JSON_ARRAY && i >= 0 && i < j->count ? j->items[i] : nullptr;
}

// The items of array `j`, or the members of object `j`; -1 for neither.
static s64 index_count(const Json *j) {
    return j && (j->kind == JSON_ARRAY || j->kind == JSON_OBJECT) ? j->count : -1;
}

// 16 lower-case hex digits of hash_string(text), as the index writes them.
static String hash_text(Arena *a, String text) {
    return string_printf(a, "%016llx", (unsigned long long)hash_string(text));
}

// The id of the declaration of `name` in file `file` of `index`, the first
// there; -1 for none.
static s64 lsp_check_declaration(Json *index, s64 file, const char *name) {
    Json *declarations = json_get(index, "declarations");
    for (s64 i = 0; i < index_count(declarations); i++) {
        Json *d = index_item(declarations, i);
        if (index_int(json_get(d, "file")) == file && string_eq(index_text(json_get(d, "name")), str(name))) return i;
    }
    return -1;
}

// The index of the file of `index` whose path ends in `end`; -1 for none.
static s64 lsp_check_file_ending(Json *index, const char *end) {
    Json *files = json_get(index, "files");
    String tail = str(end);
    for (s64 i = 0; i < index_count(files); i++) {
        String path = index_text(json_get(index_item(files, i), "path"));
        if (path.count >= tail.count && string_eq(string_slice(path, path.count - tail.count, tail.count), tail)) return i;
    }
    return -1;
}

TEST(lsp_check_bom_offsets) {
    // A byte-order mark starts line 1, and offsets count it: 'nosuch' at
    // Rig's 1:6 is at byte 8, after the mark's three.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "bom");
    String text = str("\xEF\xBB\xBFx :: nosuch;\nmain :: () {}\n");
    String main = index_test_file(&a, dir, "main.rig", text);
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *file = index_item(json_get(index, "files"), 0);
    CHECK_STR(index_text(json_get(file, "path")), string_cstr(&a, main));
    bool project = false;
    CHECK(json_bool(json_get(file, "project"), &project) && project);
    CHECK(!json_get(file, "made"));
    CHECK_STR(index_text(json_get(file, "hash")), string_cstr(&a, hash_text(&a, text)));
    CHECK_EQ(index_int(json_get(file, "module")), 0);
    // Preload's file, read-only, in its module.
    Json *preload = index_item(json_get(index, "files"), 1);
    CHECK(json_bool(json_get(preload, "project"), &project) && !project);
    CHECK_EQ(index_int(json_get(index, "preload")), 1);
    CHECK_EQ(index_int(json_get(preload, "module")), 1);
    Json *modules = json_get(index, "modules");
    CHECK_STR(index_text(json_get(index_item(modules, 0), "name")), "");
    CHECK_EQ(index_int(json_get(index_item(modules, 0), "file")), -1);
    CHECK_STR(index_text(json_get(index_item(modules, 1), "name")), "Preload");
    CHECK_EQ(index_int(json_get(index_item(modules, 1), "file")), 1);
    Json *diagnostics = json_get(index, "diagnostics");
    CHECK_EQ(index_count(diagnostics), 1);
    Json *d = index_item(diagnostics, 0);
    CHECK_EQ(index_int(json_get(d, "file")), 0);
    CHECK_EQ(index_int(index_item(json_get(d, "range"), 0)), 8);
    CHECK_EQ(index_int(index_item(json_get(d, "range"), 1)), 14);
    CHECK_STR(index_text(json_get(d, "message")), "unknown identifier 'nosuch'");
    CHECK(!json_get(d, "related"));

    // A declaration's place and a reference's count the mark too: x at
    // byte 3, the x that y's value names at 29.
    dir = index_test_directory(&a, "bom_names");
    main = index_test_file(&a, dir, "main.rig", str("\xEF\xBB\xBFx :: 1;\nmain :: () { y := x; }\n"));
    index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    s64 x = lsp_check_declaration(index, 0, "x");
    CHECK(x >= 0);
    Json *declaration = index_item(json_get(index, "declarations"), x);
    CHECK_EQ(index_int(json_get(declaration, "at")), 3);
    CHECK_EQ(index_int(index_item(json_get(declaration, "range"), 0)), 3);
    CHECK_EQ(index_int(index_item(json_get(declaration, "range"), 1)), 10);
    Json *references = json_get(index, "references");
    s64 found = 0;
    for (s64 i = 0; i < index_count(references); i++) {
        Json *r = index_item(references, i);
        if (index_int(index_item(r, 0)) != 0) continue;
        found++;
        CHECK_EQ(index_int(index_item(r, 1)), 29);
        CHECK_EQ(index_int(index_item(r, 2)), 1);
        CHECK_EQ(index_int(index_item(r, 3)), x);
        CHECK_EQ(index_count(r), 4);  // no flags
    }
    CHECK_EQ(found, 1);
    arena_free(&a);
}

TEST(lsp_check_main_only_an_overlay) {
    // The main file isn't on the disk: its overlay is its text, and the
    // program checks.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "unsaved");
    String main = path_absolute(&a, dir, str("main.rig"), HOST_IS_WINDOWS);
    String text = str("main :: () { b := nosuch; }\n");
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM, nullptr, main, text);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *file = index_item(json_get(index, "files"), 0);
    CHECK_STR(index_text(json_get(file, "path")), string_cstr(&a, main));
    CHECK_STR(index_text(json_get(file, "hash")), string_cstr(&a, hash_text(&a, text)));
    Json *d = index_item(json_get(index, "diagnostics"), 0);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 1);
    CHECK_STR(index_text(json_get(d, "message")), "unknown identifier 'nosuch'");
    CHECK_EQ(index_int(index_item(json_get(d, "range"), 0)), 18);
    CHECK_EQ(index_int(index_item(json_get(d, "range"), 1)), 24);
    arena_free(&a);
}

TEST(lsp_check_module_mode) {
    // modules/shapes/module.rig, with no rig.lock around it: the program is
    // the made rig-test-shapes.rig beside modules/, which isn't the
    // project's, and its tests are the module's.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "module");
    String module = index_test_file(
        &a, dir, "modules/shapes/module.rig",
        str("#import \"Testing\";\n\narea :: (side: int) -> int { return side * side; }\n\n"
            "test_area :: (t: *Test_State) #test { expect(t, area(2) == 4); }\n"));
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE);
    bool loaded = false, flag = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *files = json_get(index, "files");
    Json *made = index_item(files, 0);
    CHECK_STR(index_text(json_get(made, "path")),
              string_cstr(&a, path_absolute(&a, dir, str("rig-test-shapes.rig"), HOST_IS_WINDOWS)));
    CHECK(json_bool(json_get(made, "made"), &flag) && flag);
    CHECK(json_bool(json_get(made, "project"), &flag) && !flag);
    CHECK_STR(index_text(json_get(made, "hash")), string_cstr(&a, hash_text(&a, str("#import \"shapes\";\n"))));
    bool found = false;
    for (s64 i = 1; i < index_count(files); i++) {
        Json *file = index_item(files, i);
        if (!string_eq(index_text(json_get(file, "path")), module)) continue;
        found = true;
        CHECK(json_bool(json_get(file, "project"), &flag) && flag);
        CHECK(!json_get(file, "made"));
    }
    CHECK(found);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 0);
    arena_free(&a);
}

TEST(lsp_check_not_loaded) {
    // A module's directory with no module.rig: said on stderr as rig test
    // DIR says it, naming the directory, and an index that says so, with
    // nothing read.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "no_module");
    String module = path_absolute(&a, dir, str("module.rig"), HOST_IS_WINDOWS);
    String said = {};
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE, &said);
    CHECK_STR(said, string_cstr(&a, string_printf(&a, "rig: error: '" STR_FMT "' has no module.rig\n", STR_ARG(dir))));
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
    // it, naming the directory as that does, and the index says "loaded"
    // false, with no modules, its made main file still made and not the
    // project's, and modules/shapes/module.rig the project's.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "refused");
    index_test_file(&a, dir, "rig.lock", str("rig.lock 1\n"));
    String found = index_test_file(&a, dir, "modules/shapes/module.rig", str("area :: 1;\n"));
    String module = index_test_file(&a, dir, "vendor/shapes/module.rig", str("area :: 2;\n"));
    String said = {};
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE, &said);
    CHECK_STR(said, string_cstr(&a, string_printf(&a,
                                                  "rig: error: '" STR_FMT "' isn't the module 'shapes' this project "
                                                  "finds; that is '" STR_FMT "'\n",
                                                  STR_ARG(path_directory(module, HOST_IS_WINDOWS)),
                                                  STR_ARG(path_directory(found, HOST_IS_WINDOWS)))));
    bool loaded = true, flag = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && !loaded);
    CHECK(!json_get(index, "modules"));
    Json *files = json_get(index, "files");
    Json *made = index_item(files, 0);
    CHECK_STR(index_text(json_get(made, "path")),
              string_cstr(&a, path_absolute(&a, dir, str("rig-test-shapes.rig"), HOST_IS_WINDOWS)));
    CHECK(json_bool(json_get(made, "made"), &flag) && flag);
    CHECK(json_bool(json_get(made, "project"), &flag) && !flag);
    CHECK(!json_get(made, "module"));
    bool seen = false;
    for (s64 i = 1; i < index_count(files); i++) {
        Json *file = index_item(files, i);
        if (!string_eq(index_text(json_get(file, "path")), found)) continue;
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
    String dir = index_test_directory(&a, "file_imports");
    String main = index_test_file(&a, dir, "main.rig", str("#load \"b.rig\";\n\nmain :: () {}\n"));
    String b = index_test_file(&a, dir, "b.rig", str("#scope_file\n#import \"Basic\";\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    Json *files = json_get(index, "files");
    CHECK_STR(index_text(json_get(index_item(files, 0), "path")), string_cstr(&a, main));
    CHECK(!json_get(index_item(files, 0), "imports"));
    bool seen = false;
    for (s64 i = 1; i < index_count(files); i++) {
        Json *file = index_item(files, i);
        if (!string_eq(index_text(json_get(file, "path")), b)) continue;
        seen = true;
        Json *imports = json_get(file, "imports");
        CHECK_EQ(index_count(imports), 1);
        Json *basic = index_item(json_get(index, "modules"), index_int(index_item(imports, 0)));
        CHECK_STR(index_text(json_get(basic, "name")), "Basic");
    }
    CHECK(seen);
    arena_free(&a);
}

TEST(lsp_check_made_file_error) {
    // A module's made main file whose import finds no module (lost/shapes,
    // in no modules/ directory and with no rig.lock around it): the error
    // is the made file's, which no editor has open, so it has no place.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "made_error");
    String module = index_test_file(&a, dir, "lost/shapes/module.rig", str("area :: 1;\n"));
    Json *index = lsp_check_index_of(&a, module, PROGRAM_MODE_MODULE);
    bool loaded = false;
    CHECK(json_bool(json_get(index, "loaded"), &loaded) && loaded);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 1);
    Json *d = index_item(json_get(index, "diagnostics"), 0);
    CHECK(starts_with(index_text(json_get(d, "message")), "there's no module 'shapes'"));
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

TEST(lsp_check_lean_read_only) {
    // Basic's files are read-only: their top level, fields and enum members
    // are declarations, their locals and parameters aren't, and what's
    // written in them links to the declarations kept, Basic's own included.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "lean");
    String main = index_test_file(&a, dir, "main.rig", str("#import \"Basic\";\n\nmain :: () { print(\"hi\\n\"); }\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    Json *files = json_get(index, "files");
    Json *declarations = json_get(index, "declarations");
    s64 print_rig = lsp_check_file_ending(index, "print.rig");
    CHECK(print_rig > 0);
    bool project = true;
    CHECK(json_bool(json_get(index_item(files, print_rig), "project"), &project) && !project);
    for (s64 i = 0; i < index_count(declarations); i++) {
        Json *d = index_item(declarations, i);
        if (index_int(json_get(d, "file")) == 0) continue;
        String kind = index_text(json_get(d, "kind"));
        CHECK(!string_eq(kind, str("local")) && !string_eq(kind, str("parameter")));
        CHECK(!json_get(d, "scope"));
    }
    // print's declaration, with its parameters' texts.
    s64 print = lsp_check_declaration(index, print_rig, "print");
    CHECK(print >= 0);
    Json *parameters = json_get(index_item(declarations, print), "parameters");
    CHECK_EQ(index_count(parameters), 2);
    CHECK_STR(index_text(index_item(parameters, 0)), "format: string");
    CHECK_STR(index_text(index_item(parameters, 1)), "args: ..Any");
    CHECK_STR(index_text(json_get(index_item(declarations, print), "visibility")), "export");
    // Its comment, the // lines above it, a range of print.rig's own text.
    String print_text = {};
    CHECK(os_read_file(&a, index_text(json_get(index_item(files, print_rig), "path")), &print_text));
    Json *comment = json_get(index_item(declarations, print), "comment");
    s64 at = index_int(json_get(index_item(declarations, print), "at")), line = 1;
    for (s64 i = 0; i < at && i < print_text.count; i++) line += print_text.data[i] == '\n';
    String said = names_comment_text(&a, print_text, index_int(index_item(comment, 0)), index_int(index_item(comment, 1)));
    CHECK(starts_with(said, "Writes format to standard output"));
    CHECK_STR(said, string_cstr(&a, names_comment(&a, print_text, {(s32)print_rig, (s32)line, 1})));
    // print's call in main, and Basic's own calls of print (memory_debugger.rig's)
    // and of print_formatted, in print.rig, which print.rig declares.
    s64 formatted = lsp_check_declaration(index, print_rig, "print_formatted");
    CHECK(formatted >= 0);
    s64 from_main = 0, from_basic = 0, inside_print_rig = 0;
    Json *references = json_get(index, "references");
    for (s64 i = 0; i < index_count(references); i++) {
        Json *r = index_item(references, i);
        s64 file = index_int(index_item(r, 0)), declaration = index_int(index_item(r, 3));
        if (declaration == print && file == 0) from_main++;
        if (declaration == print && file > 0) from_basic++;
        if (declaration == formatted && file == print_rig) inside_print_rig++;
    }
    CHECK_EQ(from_main, 1);
    CHECK(from_basic >= 1);
    CHECK(inside_print_rig >= 1);
    // No scopes but the project's.
    Json *scopes = json_get(index, "scopes");
    CHECK_EQ(index_count(scopes), 1);
    CHECK_EQ(index_int(json_get(index_item(scopes, 0), "file")), 0);
    // Preload's structs' fields and enums' members, each its own file's.
    s64 preload = index_int(json_get(index_item(json_get(index, "modules"), index_int(json_get(index, "preload"))), "file"));
    Json *d = index_item(declarations, lsp_check_declaration(index, preload, "Type_Info"));
    Json *members = json_get(d, "members");
    CHECK_EQ(index_count(members), 3);
    Json *member = index_item(declarations, index_int(index_item(members, 1)));
    CHECK_STR(index_text(json_get(member, "kind")), "field");
    CHECK_STR(index_text(json_get(member, "display")), "size: int");
    CHECK_EQ(index_int(json_get(member, "file")), preload);
    d = index_item(declarations, lsp_check_declaration(index, preload, "Array_Kind"));
    members = json_get(d, "members");
    CHECK_EQ(index_count(members), 3);
    member = index_item(declarations, index_int(index_item(members, 0)));
    CHECK_STR(index_text(json_get(member, "kind")), "enum member");
    CHECK_STR(index_text(json_get(member, "display")), "Array_Kind.FIXED");
    CHECK_EQ(index_int(json_get(member, "file")), preload);
    // Basic's generic Table's fields, never checked, with their types as
    // written.
    s64 table_rig = lsp_check_file_ending(index, "table.rig");
    d = index_item(declarations, lsp_check_declaration(index, table_rig, "Table"));
    member = index_item(declarations, index_int(index_item(json_get(d, "members"), 0)));
    CHECK_STR(index_text(json_get(member, "display")), "count: int");
    arena_free(&a);
}

TEST(lsp_check_flags_and_parents) {
    // A reference in a generic's body that depends on its T: flagged 1,
    // dependent, linked through its instance. And a scope in a scope: its
    // parent is the one around it by its id in "scopes", though Basic's and
    // Preload's scopes, left out, shift the names index's own.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "flags");
    String main = index_test_file(&a, dir, "main.rig",
                                       str("#import \"Basic\";\n"
                                           "\n"
                                           "P :: struct { x: int; }\n"
                                           "\n"
                                           "getx :: (a: $T) -> int { return a.x; }\n"
                                           "\n"
                                           "main :: () {\n"
                                           "    p: P;\n"
                                           "    print(\"{}\\n\", p.x);\n"
                                           "    if true { z := getx(p); }\n"
                                           "}\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 0);
    Json *declarations = json_get(index, "declarations");
    s64 x = lsp_check_declaration(index, 0, "x");
    CHECK(x >= 0);
    // a.x's x, at byte 77, dependent; p.x's, at 126, not.
    Json *references = json_get(index, "references");
    s64 dependent = 0, plain = 0;
    for (s64 i = 0; i < index_count(references); i++) {
        Json *r = index_item(references, i);
        if (index_int(index_item(r, 0)) != 0 || index_int(index_item(r, 3)) != x) continue;
        if (index_int(index_item(r, 1)) == 77) {
            dependent++;
            CHECK_EQ(index_count(r), 5);
            CHECK_EQ(index_int(index_item(r, 4)), 1);
        } else {
            plain++;
            CHECK_EQ(index_int(index_item(r, 1)), 126);
            CHECK_EQ(index_count(r), 4);
        }
    }
    CHECK_EQ(dependent, 1);
    CHECK_EQ(plain, 1);
    // z's scope, the if's block, is in main's body's, which holds p.
    Json *scopes = json_get(index, "scopes");
    s64 inner = index_int(json_get(index_item(declarations, lsp_check_declaration(index, 0, "z")), "scope"));
    s64 outer = index_int(json_get(index_item(declarations, lsp_check_declaration(index, 0, "p")), "scope"));
    CHECK(inner >= 0 && outer >= 0 && inner != outer);
    CHECK_EQ(index_int(json_get(index_item(scopes, inner), "parent")), outer);
    CHECK_EQ(index_int(json_get(index_item(scopes, outer), "parent")), -1);
    CHECK_EQ(index_int(index_item(json_get(index_item(scopes, inner), "range"), 0)), 142);
    CHECK_EQ(index_int(index_item(json_get(index_item(scopes, outer), "range"), 0)), 94);
    arena_free(&a);
}

TEST(lsp_check_display_texts) {
    // Each kind of declaration's display text, its visibility at the top
    // level, its comment's range, the struct or enum its type is of (or a
    // type alias's names), and a := variable's inferred type.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "display");
    // Big's members are 10 bytes each, after its 15 bytes to its '{': 38 of
    // them fit in 400 bytes, 395, the rest are cut. Big_Edge's 20 bytes and
    // 38 members make exactly 400, which still fit; its 39th is cut.
    String fields = {}, shown = {};
    for (s32 i = 0; i < 45; i++) fields = string_printf(&a, STR_FMT " f%02d: int;", STR_ARG(fields), i);
    for (s32 i = 0; i < 38; i++) shown = string_printf(&a, STR_FMT " f%02d: int;", STR_ARG(shown), i);
    String edge_fields = string_slice(fields, 0, shown.count);
    String text = string_printf(&a,
                                "#import \"Basic\";\n"
                                "\n"
                                "// A point.\n"
                                "// Two lines.\n"
                                "Vec2 :: struct {\n"
                                "    x: float32;  // across\n"
                                "    y: float32;\n"
                                "}\n"
                                "\n"
                                "#scope_module\n"
                                "\n"
                                "Access :: enum { READ; WRITE :: 4; }\n"
                                "\n"
                                "#scope_file\n"
                                "\n"
                                "LONG :: \"0123456789012345678901234567890123456789012345678901234567890123456789"
                                "012345678901234567890123456789\";\n"
                                "\n"
                                "bigger :: (a: $T, b: T) -> T { if a > b { return a; } return b; }\n"
                                "\n"
                                "total :: (values: ..int) -> int { return 0; }\n"
                                "\n"
                                "Big :: struct {" STR_FMT " }\n"
                                "\n"
                                "Big_Edge :: struct {" STR_FMT " f38: int; }\n"
                                "\n"
                                "Outer :: struct { a: int; struct { b: int; c: int; }; }\n"
                                "\n"
                                "Box :: struct (E: Type) #modify { return true; } { item: E; n: int; }\n"
                                "\n"
                                "clamp :: (val: $T) -> T #modify { return true; } { k: int = 3; return val; }\n"
                                "\n"
                                "B :: #import \"Basic\";\n"
                                "\n"
                                "ORIGIN :: Vec2.{};\n"
                                "\n"
                                "GREETING :: \"a  b\";\n"
                                "\n"
                                "EDGE :: \"0123456789012345678901234567890123456789012345678901234567890123456789"
                                "01234567\";\n"
                                "\n"
                                "join :: (a: int,  // first\n"
                                "         b: /* nested /* */ */ int) -> int { return a; }\n"
                                "\n"
                                "spread :: (\n"
                                "    // the width\n"
                                "    wide: int,\n"
                                "    pt: *Vec2\n"
                                ") -> int { return wide; }\n"
                                "\n"
                                "//\n"
                                "//\n"
                                "BARE :: 1;\n"
                                "\n"
                                "libm :: #system_library \"m\";\n"
                                "\n"
                                "counter: Vec2;\n"
                                "\n"
                                "Point :: *Vec2;\n"
                                "Count :: int;\n"
                                "\n"
                                "#if OS == .WINDOWS {\n"
                                "    WIN :: 1;\n"
                                "    pick :: (q: $T) -> T { return q; }\n"
                                "} else {\n"
                                "    LIN :: 2;\n"
                                "    pick :: (q: $T) -> T { return q; }\n"
                                "}\n"
                                "\n"
                                "main :: () {\n"
                                "    m := Access.READ;\n"
                                "    p: *Vec2;\n"
                                "    w := Vec2.{1, 2};\n"
                                "    s :: 3;\n"
                                "    print(\"{}\\n\", bigger(1, 2));\n"
                                "    vw: []Vec2;\n"
                                "    arr: [2]Access;\n"
                                "    for e: arr {}\n"
                                "    bx: Box(int);\n"
                                "    ra: [..]Vec2;\n"
                                "}\n",
                                STR_ARG(fields), STR_ARG(edge_fields));
    String main = index_test_file(&a, dir, "main.rig", text);
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 0);
    Json *declarations = json_get(index, "declarations");
    s64 vec2 = lsp_check_declaration(index, 0, "Vec2");
    s64 access = lsp_check_declaration(index, 0, "Access");
    Json *d = index_item(declarations, vec2);
    CHECK_STR(index_text(json_get(d, "display")), "Vec2 :: struct { x: float32; y: float32; }");
    CHECK_STR(index_text(json_get(d, "visibility")), "export");
    CHECK_EQ(index_count(json_get(d, "members")), 2);
    Json *comment = json_get(d, "comment");
    CHECK_STR(names_comment_text(&a, text, index_int(index_item(comment, 0)), index_int(index_item(comment, 1))),
              "A point.\nTwo lines.");
    CHECK_EQ(index_int(index_item(comment, 0)), 18);

    d = index_item(declarations, access);
    CHECK_STR(index_text(json_get(d, "display")), "Access :: enum { READ; WRITE :: 4; }");
    CHECK_STR(index_text(json_get(d, "visibility")), "module");
    Json *members = json_get(d, "members");
    CHECK_EQ(index_count(members), 2);
    Json *read = index_item(declarations, index_int(index_item(members, 0)));
    CHECK_STR(index_text(json_get(read, "name")), "READ");
    CHECK_STR(index_text(json_get(read, "kind")), "enum member");
    CHECK_STR(index_text(json_get(read, "display")), "Access.READ");
    CHECK(!json_get(read, "visibility"));

    d = index_item(declarations, lsp_check_declaration(index, 0, "LONG"));
    CHECK_STR(index_text(json_get(d, "visibility")), "file");
    CHECK_STR(index_text(json_get(d, "display")),
              "LONG :: \"0123456789012345678901234567890123456789012345678901234567890123456789012345678...");

    d = index_item(declarations, lsp_check_declaration(index, 0, "bigger"));
    CHECK_STR(index_text(json_get(d, "display")), "bigger :: (a: $T, b: T) -> T");
    CHECK_EQ(index_count(json_get(d, "parameters")), 2);
    CHECK_STR(index_text(index_item(json_get(d, "parameters"), 0)), "a: $T");
    CHECK_STR(index_text(index_item(json_get(d, "parameters"), 1)), "b: T");

    d = index_item(declarations, lsp_check_declaration(index, 0, "total"));
    CHECK_STR(index_text(index_item(json_get(d, "parameters"), 0)), "values: ..int");

    d = index_item(declarations, lsp_check_declaration(index, 0, "Big"));
    String big = index_text(json_get(d, "display"));
    CHECK_EQ(big.count, 401);
    CHECK_STR(big, string_cstr(&a, string_printf(&a, "Big :: struct {" STR_FMT " ... }", STR_ARG(shown))));
    CHECK_EQ(index_count(json_get(d, "members")), 45);
    d = index_item(declarations, lsp_check_declaration(index, 0, "Big_Edge"));
    big = index_text(json_get(d, "display"));
    CHECK_EQ(big.count, 406);
    CHECK_STR(big, string_cstr(&a, string_printf(&a, "Big_Edge :: struct {" STR_FMT " ... }", STR_ARG(shown))));

    // An anonymous member's fields are the struct's own members, in its
    // place.
    d = index_item(declarations, lsp_check_declaration(index, 0, "Outer"));
    CHECK_STR(index_text(json_get(d, "display")), "Outer :: struct { a: int; struct { b: int; c: int; }; }");
    members = json_get(d, "members");
    CHECK_EQ(index_count(members), 3);
    const char *outer_members[] = {"a", "b", "c"};
    for (s64 i = 0; i < 3; i++) {
        Json *member = index_item(declarations, index_int(index_item(members, i)));
        CHECK_STR(index_text(json_get(member, "name")), outer_members[i]);
        CHECK_STR(index_text(json_get(member, "kind")), "field");
    }

    // A generic struct and a generic procedure: their #modify blocks left
    // out, and what they declare, never checked, with its type as written.
    d = index_item(declarations, lsp_check_declaration(index, 0, "Box"));
    CHECK_STR(index_text(json_get(d, "display")), "Box :: struct (E: Type) { item: E; n: int; }");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "E")), "display")), "E: Type");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "item")), "display")),
              "item: E");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "n")), "display")), "n: int");
    d = index_item(declarations, lsp_check_declaration(index, 0, "clamp"));
    CHECK_STR(index_text(json_get(d, "display")), "clamp :: (val: $T) -> T");
    CHECK_STR(index_text(index_item(json_get(d, "parameters"), 0)), "val: $T");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "k")), "display")), "k: int");

    d = index_item(declarations, lsp_check_declaration(index, 0, "B"));
    CHECK_STR(index_text(json_get(d, "kind")), "module");
    CHECK_STR(index_text(json_get(d, "display")), "B :: #import \"Basic\"");
    CHECK_STR(index_text(json_get(d, "visibility")), "file");

    d = index_item(declarations, lsp_check_declaration(index, 0, "ORIGIN"));
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);
    CHECK(!json_get(read, "type_declaration"));

    // A string's bytes as they are; a value of exactly 80 bytes whole; a
    // signature's line breaks and comments, nested ones too, one space, but
    // none just inside its parentheses.
    d = index_item(declarations, lsp_check_declaration(index, 0, "GREETING"));
    CHECK_STR(index_text(json_get(d, "display")), "GREETING :: \"a  b\"");
    d = index_item(declarations, lsp_check_declaration(index, 0, "EDGE"));
    CHECK_STR(index_text(json_get(d, "display")),
              "EDGE :: \"012345678901234567890123456789012345678901234567890123456789012345678901234567\"");
    d = index_item(declarations, lsp_check_declaration(index, 0, "join"));
    CHECK_STR(index_text(json_get(d, "display")), "join :: (a: int, b: int) -> int");
    CHECK_STR(index_text(index_item(json_get(d, "parameters"), 1)), "b: int");
    d = index_item(declarations, lsp_check_declaration(index, 0, "spread"));
    CHECK_STR(index_text(json_get(d, "display")), "spread :: (wide: int, pt: *Vec2) -> int");
    // Bare // lines above a declaration say nothing: no comment.
    d = index_item(declarations, lsp_check_declaration(index, 0, "BARE"));
    CHECK(!json_get(d, "comment"));

    // A library and a global, at the top level.
    d = index_item(declarations, lsp_check_declaration(index, 0, "libm"));
    CHECK_STR(index_text(json_get(d, "kind")), "library");
    CHECK_STR(index_text(json_get(d, "display")), "libm :: #system_library \"m\"");
    CHECK_STR(index_text(json_get(d, "visibility")), "file");
    d = index_item(declarations, lsp_check_declaration(index, 0, "counter"));
    CHECK_STR(index_text(json_get(d, "kind")), "global");
    CHECK_STR(index_text(json_get(d, "display")), "counter: Vec2");
    CHECK_STR(index_text(json_get(d, "visibility")), "file");
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);

    // A top-level #if's branches, taken or not, declare top-level names; a
    // generic procedure in either has its parameters' types as written.
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "WIN")), "visibility")),
              "file");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "LIN")), "visibility")),
              "file");
    s64 picks = 0, qs = 0;
    for (s64 i = 0; i < index_count(declarations); i++) {
        d = index_item(declarations, i);
        String name = index_text(json_get(d, "name"));
        if (string_eq(name, str("pick"))) {
            picks++;
            CHECK_STR(index_text(json_get(d, "visibility")), "file");
            CHECK_STR(index_text(index_item(json_get(d, "parameters"), 0)), "q: $T");
        }
        if (string_eq(name, str("q"))) {
            qs++;
            CHECK_STR(index_text(json_get(d, "display")), "q: $T");
        }
    }
    CHECK_EQ(picks, 2);
    CHECK_EQ(qs, 2);

    d = index_item(declarations, lsp_check_declaration(index, 0, "m"));
    CHECK_STR(index_text(json_get(d, "display")), "m: Access");
    CHECK_STR(index_text(json_get(d, "inferred")), "Access");
    CHECK_EQ(index_int(json_get(d, "type_declaration")), access);
    CHECK(json_get(d, "scope") != nullptr);
    CHECK(!json_get(d, "visibility"));

    d = index_item(declarations, lsp_check_declaration(index, 0, "p"));
    CHECK_STR(index_text(json_get(d, "display")), "p: *Vec2");
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);
    CHECK(!json_get(d, "inferred"));

    d = index_item(declarations, lsp_check_declaration(index, 0, "w"));
    CHECK_STR(index_text(json_get(d, "inferred")), "Vec2");
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);

    d = index_item(declarations, lsp_check_declaration(index, 0, "s"));
    CHECK_STR(index_text(json_get(d, "kind")), "constant");
    CHECK_STR(index_text(json_get(d, "display")), "s :: 3");
    CHECK(!json_get(d, "visibility"));
    CHECK(json_get(d, "scope") != nullptr);

    // An array's, a view's element type is peeled to its declaration; a
    // for's iterator's type isn't a := variable's inferred one.
    d = index_item(declarations, lsp_check_declaration(index, 0, "vw"));
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);
    d = index_item(declarations, lsp_check_declaration(index, 0, "arr"));
    CHECK_EQ(index_int(json_get(d, "type_declaration")), access);
    d = index_item(declarations, lsp_check_declaration(index, 0, "e"));
    CHECK_STR(index_text(json_get(d, "display")), "e: Access");
    CHECK(!json_get(d, "inferred"));
    // A struct instance's type is its generic's; a resizable array's
    // element's peeled too.
    d = index_item(declarations, lsp_check_declaration(index, 0, "bx"));
    CHECK_EQ(index_int(json_get(d, "type_declaration")), lsp_check_declaration(index, 0, "Box"));
    d = index_item(declarations, lsp_check_declaration(index, 0, "ra"));
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);
    // A type alias's is the struct or enum the type it names is, peeled as
    // a variable's type is; an int's is none.
    d = index_item(declarations, lsp_check_declaration(index, 0, "Point"));
    CHECK_EQ(index_int(json_get(d, "type_declaration")), vec2);
    d = index_item(declarations, lsp_check_declaration(index, 0, "Count"));
    CHECK(!json_get(d, "type_declaration"));

    // The for's implicit it_index declares nothing written, so it's no
    // declaration, and no scope holds it.
    CHECK_EQ(lsp_check_declaration(index, 0, "it_index"), -1);
    Json *scopes = json_get(index, "scopes");
    for (s64 i = 0; i < index_count(scopes); i++) {
        Json *names = json_get(index_item(scopes, i), "names");
        for (s64 v = 0; v < index_count(names); v++) CHECK(index_int(index_item(index_item(names, v), 0)) >= 0);
    }
    arena_free(&a);
}

TEST(lsp_check_nested_declarations) {
    // A struct, an enum and a procedure in a body, which only the top level
    // may declare: each a local constant whose value starts at its name, its
    // display text its value's, with no space before it.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "nested");
    String main = index_test_file(&a, dir, "main.rig",
                                       str("main :: () {\n"
                                           "    E :: enum { A; B; }\n"
                                           "    S :: struct { z: int; }\n"
                                           "    P :: () -> int { return 1; }\n"
                                           "}\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 3);
    Json *declarations = json_get(index, "declarations");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "E")), "display")),
              "E :: enum { A; B; }");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "S")), "display")),
              "S :: struct { z: int; }");
    CHECK_STR(index_text(json_get(index_item(declarations, lsp_check_declaration(index, 0, "P")), "display")),
              "P :: () -> int { return 1; }");
    arena_free(&a);
}

TEST(lsp_check_test_mode_user_main) {
    // rig test's made main is at the main file's 1:1, with the name main:
    // a main the main file declares there is its own declaration all the
    // same, its range and display text its own.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "user_main");
    String text = str("main :: () { print(\"hi\\n\"); }\n"
                      "#import \"Basic\";\n"
                      "#import \"Testing\";\n"
                      "test_a :: (t: *Test_State) #test { main(); }\n");
    String main = index_test_file(&a, dir, "main.rig", text);
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_TEST);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 0);
    Json *declarations = json_get(index, "declarations");
    s64 mains = 0;
    for (s64 i = 0; i < index_count(declarations); i++) {
        Json *d = index_item(declarations, i);
        if (index_int(json_get(d, "file")) != 0 || !string_eq(index_text(json_get(d, "name")), str("main"))) continue;
        mains++;
        CHECK_EQ(index_int(index_item(json_get(d, "range"), 0)), 0);
        CHECK_EQ(index_int(index_item(json_get(d, "range"), 1)), 29);
        CHECK_STR(index_text(json_get(d, "display")), "main :: ()");
    }
    CHECK_EQ(mains, 1);
    arena_free(&a);
}

TEST(lsp_check_test_mode_no_main) {
    // A test file with no tests yet and no main: rig test makes the main
    // (Ast_File.test_program), so nothing is said, where program mode says
    // that main is needed.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "test_no_main");
    String main = index_test_file(&a, dir, "main.rig", str("#import \"Testing\";\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_TEST);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 0);
    index = lsp_check_index_of(&a, main, PROGRAM_MODE_PROGRAM);
    CHECK_EQ(index_count(json_get(index, "diagnostics")), 1);
    CHECK_STR(index_text(json_get(index_item(json_get(index, "diagnostics"), 0), "message")),
              "a procedure called 'main' is needed");
    arena_free(&a);
}

TEST(lsp_check_test_mode_missing_contract) {
    // The project's own Testing, with no test_main: rig test can't make its
    // main (test_add_main), and says so at the main file's 1:1, as here.
    Arena a = arena_make();
    String dir = index_test_directory(&a, "missing_contract");
    index_test_file(&a, dir, "modules/Testing/module.rig",
                         str("Test_State :: struct { failed: bool; }\n"
                             "Test :: struct { name: string; body: (*Test_State); }\n"));
    String main = index_test_file(&a, dir, "main.rig",
                                       str("#import \"Testing\";\n"
                                           "test_a :: (t: *Test_State) #test {}\n"));
    Json *index = lsp_check_index_of(&a, main, PROGRAM_MODE_TEST);
    Json *diagnostics = json_get(index, "diagnostics");
    CHECK_EQ(index_count(diagnostics), 1);
    Json *d = index_item(diagnostics, 0);
    String message = index_text(json_get(d, "message"));
    CHECK(starts_with(message, "rig test needs Testing's test_main, Test and Test_State; "));
    CHECK(contains(message, " has no 'test_main'"));
    CHECK_EQ(index_int(json_get(d, "file")), 0);
    CHECK_EQ(index_int(index_item(json_get(d, "range"), 0)), 0);
    arena_free(&a);
}
