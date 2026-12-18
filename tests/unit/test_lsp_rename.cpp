// test_lsp_rename.cpp: what rig lsp's rename reads in one program's index
// (src/lsp_rename.h, issue #315), apart from the server, on a program
// checked in this process as rig lsp-check checks it (test_lsp_check.cpp's
// lsp_check_index_of) and read back (lsp_index_read): the fixture's own
// facts first, a dependent reference, a generic's body no call
// instantiates and an #if branch not taken, so that a change of the checker
// that moves them fails there; how a token is used, a member, a field's
// name, a parameter's name or a name; the keywords and the predeclared
// names; what each kind of place is, a library's, main, a #foreign
// procedure with no C name, one declared in an #if branch not taken, and
// those that are free; each kind of declaration's region, a type
// parameter's with #modify too; the old name's findings, in an #if branch,
// in a generic's body, through a generic's dependent use, by its link or
// its name, and in a statement the check dropped, a local's only where
// it's a name, and the new name's;
// a finding another program's index settles, or doesn't; and the
// top-level declaration that holds a place.

#include "test.h"

#include "../../src/lsp_rename.h"

// The fixture (the plan's Decision 15): main.rig, which loads world.rig and
// imports Basic. Line 32 holds a backslash and an n, as Rig writes them.
static const char *const RENAME_MAIN =
    "#import \"Basic\";\n"
    "#load \"world.rig\";\n"
    "\n"
    "DEBUG :: false;\n"
    "\n"
    "Mode :: enum { FAST; SLOW; }\n"
    "\n"
    "Entity :: struct { id: int; }\n"
    "\n"
    "Ship :: struct {\n"
    "    using entity: Entity;\n"
    "    speed: int;\n"
    "    mode: Mode;\n"
    "}\n"
    "\n"
    "steer :: (using s: *Ship, steps: int) -> int {\n"
    "    total := id + steps;\n"
    "    {\n"
    "        speed := 2;\n"
    "        total += speed;\n"
    "    }\n"
    "    return total + size;\n"
    "}\n"
    "\n"
    "getid :: (v: $T) -> int { return v.id; }\n"
    "\n"
    "never :: (v: $T) -> int { return v.speed; }\n"
    "\n"
    "puts :: (s: *u8) -> s32 #foreign libc;\n"
    "\n"
    "report :: () {\n"
    "    #if DEBUG { print(\"%\\n\", limit); }\n"
    "}\n"
    "\n"
    "main :: () {\n"
    "    ship := Ship.{speed = 2, mode = .FAST};\n"
    "    count := steer(*ship, 3) + getid(ship);\n"
    "    for 0..count { ship.speed += it; }\n"
    "    print(\"%\\n\", count);\n"
    "}\n";

static const char *const RENAME_WORLD =
    "// The world's size.\n"
    "size :: 4;\n"
    "limit :: 9;\n";

// .build/tests/lsp_rename/NAME, emptied and made, absolute.
static String rename_directory(Arena *a, const char *name) {
    String dir = string_printf(a, ".build/tests/lsp_rename/%s", name);
    os_remove_tree(dir);
    CHECK(os_make_directories(dir));
    return path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
}

// The index of the program whose main file is `main`, checked in-process
// and read, into *x, and each of its files' texts, by file, into *texts (in
// `a`). False, after a failed check, when it can't be read.
static bool rename_index(Arena *a, String main, Lsp_Index **x, String **texts) {
    Json *j = lsp_check_index_of(a, main, PROGRAM_MODE_PROGRAM);
    String why = {};
    *x = nullptr;
    *texts = nullptr;
    CHECK(lsp_index_read(a, j, x, &why));
    CHECK_STR(why, "");
    if (!*x) return false;
    *texts = arena_new_array<String>(a, (*x)->files.count);
    for (s64 f = 0; f < (*x)->files.count; f++) {
        (*texts)[f] = {};
        CHECK(os_read_file(a, (*x)->files[f].path, &(*texts)[f]));
    }
    return true;
}

// Writes the fixture into .build/tests/lsp_rename/NAME, main.rig's text
// `main` (RENAME_MAIN, or one changed from it), and reads its index and
// texts (rename_index).
static bool rename_fixture(Arena *a, Lsp_Index **x, String **texts, const char *name = "fixture",
                           const char *main = RENAME_MAIN) {
    String dir = rename_directory(a, name);
    String path = index_test_file(a, dir, "main.rig", str(main));
    index_test_file(a, dir, "world.rig", str(RENAME_WORLD));
    return rename_index(a, path, x, texts);
}

// Writes `main` alone as main.rig into .build/tests/lsp_rename/NAME, and
// reads its index and texts (rename_index).
static bool rename_program(Arena *a, const char *name, const char *main, Lsp_Index **x, String **texts) {
    String dir = rename_directory(a, name);
    return rename_index(a, index_test_file(a, dir, "main.rig", str(main)), x, texts);
}

// The file of `x` whose path's last name is `name`, or -1.
static s32 rename_file(const Lsp_Index *x, const char *name) {
    for (s64 f = 0; f < x->files.count; f++) {
        if (string_eq(path_last_name(x->files[f].path, HOST_IS_WINDOWS), str(name))) return (s32)f;
    }
    return -1;
}

// The offset of the 1-based place `line`:`col` of file `name` of `x`.
static s64 rename_at(const Lsp_Index *x, const String *texts, const char *name, s32 line, s32 col) {
    s32 f = rename_file(x, name);
    CHECK(f >= 0);
    if (f < 0) return -1;
    String text = texts[f];
    s64 at = 0;
    for (s32 l = 1; l < line && at < text.count; at++) {
        if (text.data[at] == '\n') l++;
    }
    return at + col - 1;
}

// The declaration whose name is at `line`:`col` of file `name`: a
// reference's, or the declaration's own; -1 for none.
static s32 rename_declaration(const Lsp_Index *x, const String *texts, const char *name, s32 line, s32 col) {
    s32 f = rename_file(x, name);
    Lsp_Hit hit = lsp_index_at(x, f, rename_at(x, texts, name, line, col), false);
    if (hit.kind != LSP_HIT_REFERENCE && hit.kind != LSP_HIT_DECLARATION) return -1;
    return hit.declaration;
}

static const char *const RENAME_KINDS[] = {
    "NONE",        "READ_ONLY",        "PREDECLARED_AT", "MAIN",          "FOREIGN",      "DECLARED_UNCHECKED",
    "WRITTEN_IF",  "WRITTEN_EXCLUDED", "WRITTEN_UNREAD", "WRITTEN_UNLINKED", "DEPENDENT", "GENERIC_UNCHECKED",
    "NOT_A_NAME",  "KEYWORD",          "PREDECLARED",    "SCOPE",         "MEMBER",       "HIDDEN",
    "HIDES",       "BOTH",             "CHECKS_OFF",     "NO_ANSWER",     "NOT_LOADED",   "TIMED_OUT",
    "CHANGED",     "MOVED",            "TOO_MANY_FILES",
};
static_assert(sizeof RENAME_KINDS / sizeof RENAME_KINDS[0] == LSP_REFUSE_TOO_MANY_FILES + 1,
              "a name for each refusal");

// A hit as `KIND FILE:L:C`, its file's last name and its 1-based place.
static String rename_hit_text(Arena *a, const Lsp_Index *x, const String *texts, const Lsp_Rename_Hit *h) {
    if (h->file < 0) return string_printf(a, "%s", RENAME_KINDS[h->kind]);
    String text = texts[h->file];
    s64 line = 1, col = 1;
    for (s64 i = 0; i < h->at && i < text.count; i++) {
        if (text.data[i] == '\n') {
            line++;
            col = 1;
        } else {
            col++;
        }
    }
    String name = path_last_name(x->files[h->file].path, HOST_IS_WINDOWS);
    return string_printf(a, "%s " STR_FMT ":%lld:%lld", RENAME_KINDS[h->kind], STR_ARG(name), (long long)line,
                         (long long)col);
}

// The hits, each as rename_hit_text writes it, joined by ", "; empty for
// none.
static String rename_hits_text(Arena *a, const Lsp_Index *x, const String *texts, Array<Lsp_Rename_Hit> hits) {
    String out = {};
    for (s64 i = 0; i < hits.count; i++) {
        String one = rename_hit_text(a, x, texts, &hits.data[i]);
        out = i == 0 ? one : string_printf(a, STR_FMT ", " STR_FMT, STR_ARG(out), STR_ARG(one));
    }
    return out;
}

// The name of declaration `d` of `x`, or "(none)" for -1.
static String rename_name(const Lsp_Index *x, s32 d) {
    return d >= 0 ? x->declarations[d].name : str("(none)");
}

// The findings for declaration `d`'s own name as rename_hits_text writes
// them, as the old name's, or with `old_name` false as a new name's.
static String rename_findings_text(Arena *a, const Lsp_Index *x, const String *texts, s32 d,
                                   Array<Lsp_Rename_Hit> *hits, bool old_name = true) {
    CHECK(d >= 0);
    if (d < 0) return str("(no declaration)");
    lsp_rename_findings(a, x, d, x->declarations[d].name, old_name, texts, hits);
    return rename_hits_text(a, x, texts, *hits);
}

TEST(lsp_rename_fixture_checks) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    s32 main = rename_file(x, "main.rig");
    CHECK(main >= 0 && x->files[main].project);
    CHECK(x->files[rename_file(x, "world.rig")].project);

    // v.id in getid, which main calls with a Ship, is dependent.
    s64 dependent = rename_at(x, texts, "main.rig", 25, 36);
    bool found = false;
    for (s64 i = 0; i < x->references.count; i++) {
        const Lsp_Index_Reference *r = &x->references[i];
        if (r->file == main && r->at == dependent) found = (r->flags & 1) != 0;
    }
    CHECK(found);
    // never's body, which no call instantiates, and report's #if branch,
    // which DEBUG false leaves out.
    bool generic = false, branch = false;
    for (s64 i = 0; i < x->unchecked.count; i++) {
        const Lsp_Index_Unchecked *u = &x->unchecked[i];
        if (u->file != main) continue;
        if (u->generic && u->start == rename_at(x, texts, "main.rig", 27, 25) &&
            u->end == rename_at(x, texts, "main.rig", 27, 44)) {
            generic = true;
        }
        if (!u->generic && u->start == rename_at(x, texts, "main.rig", 32, 15) &&
            u->end == rename_at(x, texts, "main.rig", 32, 39)) {
            branch = true;
        }
    }
    CHECK(generic);
    CHECK(branch);
    // v.speed in never's body links nothing, and its v is linked.
    CHECK_EQ(lsp_index_at(x, main, rename_at(x, texts, "main.rig", 27, 36), false).kind, LSP_HIT_NONE);
    CHECK_EQ(lsp_index_at(x, main, rename_at(x, texts, "main.rig", 27, 34), false).kind, LSP_HIT_REFERENCE);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_token_uses) {
    Arena a = arena_make();
    // A name before an `=` in a block, a body's, an if's, is a name; one
    // after a closed bracket in a literal is a field's; a name before a `:`
    // inside a `(` is a parameter's, inside a `{` a name. Each name is
    // written once, so the one classed is the case's.
    String text = str("x := a.b; T.{c = 1}; d == e; .{f = 2}; g = 3; { h = 4; } if j { k = 5; } "
                      "U.{p = r(1), q = 2}; { y: int; } F :: #type (m: int, n: (o: int) -> int) -> int;");
    Array<Lsp_Token> tokens = {};
    lsp_tokens(&a, text, &tokens);
    struct Use {
        const char *name;
        Lsp_Token_Use use;
    };
    const Use uses[] = {
        {"b", LSP_USE_MEMBER},         {"c", LSP_USE_FIELD_NAME},     {"f", LSP_USE_FIELD_NAME},
        {"d", LSP_USE_NAME},           {"e", LSP_USE_NAME},           {"g", LSP_USE_NAME},
        {"a", LSP_USE_NAME},           {"x", LSP_USE_NAME},           {"T", LSP_USE_NAME},
        {"h", LSP_USE_NAME},           {"k", LSP_USE_NAME},           {"p", LSP_USE_FIELD_NAME},
        {"q", LSP_USE_FIELD_NAME},     {"r", LSP_USE_NAME},           {"y", LSP_USE_NAME},
        {"m", LSP_USE_PARAMETER_NAME}, {"n", LSP_USE_PARAMETER_NAME}, {"o", LSP_USE_PARAMETER_NAME},
        {"j", LSP_USE_NAME},           {"U", LSP_USE_NAME},
    };
    for (const Use &u : uses) {
        s64 at = -1;
        for (s64 i = 0; i < tokens.count; i++) {
            if (tokens[i].kind == TOKEN_IDENT && string_eq(tokens[i].text, str(u.name))) at = i;
        }
        CHECK(at >= 0);
        if (at >= 0 && lsp_token_use(tokens, at) != u.use) {
            test_fail(__FILE__, __LINE__, u.name);
        }
    }
    array_free(&tokens);
    arena_free(&a);
}

TEST(lsp_rename_words) {
    static const char *const keywords[] = {"if", "context", "push_context", "enum_flags", "operator"};
    for (const char *k : keywords) {
        if (!lsp_is_keyword(str(k))) test_fail(__FILE__, __LINE__, k);
    }
    static const char *const not_keywords[] = {"int", "it", "x", "iff"};
    for (const char *k : not_keywords) {
        if (lsp_is_keyword(str(k))) test_fail(__FILE__, __LINE__, k);
    }
    static const char *const predeclared[] = {"int",      "float", "Type", "string",           "size_of",
                                              "type_info", "it",   "it_index", "OS", "Operating_System",
                                              "array_add", "array_free"};
    for (const char *p : predeclared) {
        if (!lsp_is_predeclared(str(p))) test_fail(__FILE__, __LINE__, p);
    }
    static const char *const not_predeclared[] = {"Allocator", "print", "x", "if"};
    for (const char *p : not_predeclared) {
        if (lsp_is_predeclared(str(p))) test_fail(__FILE__, __LINE__, p);
    }
}

TEST(lsp_rename_places) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // print, which main calls, is Basic's.
    s32 print = rename_declaration(x, texts, "main.rig", 39, 5);
    CHECK_STR(rename_name(x, print), "print");
    Lsp_Rename_Hit hit = lsp_rename_place(x, print, false);
    CHECK_STR(RENAME_KINDS[hit.kind], "READ_ONLY");
    CHECK_EQ(hit.file, x->declarations[print].file);
    CHECK_EQ(hit.at, x->declarations[print].at);
    CHECK_STR(lsp_rename_owner(x, print), "Basic");
    CHECK_STR(lsp_rename_owner(x, rename_declaration(x, texts, "main.rig", 16, 1)), "");

    hit = lsp_rename_place(x, rename_declaration(x, texts, "main.rig", 35, 1), false);
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "MAIN main.rig:35:1");
    hit = lsp_rename_place(x, rename_declaration(x, texts, "main.rig", 29, 1), false);
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "FOREIGN main.rig:29:1");
    CHECK_EQ(hit.other, -1);
    CHECK_EQ(hit.owner, -1);

    struct Free {
        const char *file;
        s32 line, col;
        const char *name;
    };
    const Free frees[] = {
        {"main.rig", 16, 1, "steer"}, {"world.rig", 2, 1, "size"}, {"main.rig", 8, 20, "id"},
        {"main.rig", 6, 16, "FAST"},  {"main.rig", 36, 5, "ship"}, {"main.rig", 37, 14, "steer"},
    };
    for (const Free &f : frees) {
        s32 d = rename_declaration(x, texts, f.file, f.line, f.col);
        CHECK_STR(rename_name(x, d), f.name);
        if (d < 0) continue;
        hit = lsp_rename_place(x, d, false);
        CHECK_STR(RENAME_KINDS[hit.kind], "NONE");
    }
    hit = lsp_rename_place(x, rename_declaration(x, texts, "main.rig", 16, 1), true);
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "DECLARED_UNCHECKED main.rig:16:1");
    // The other refusals of the place come first.
    hit = lsp_rename_place(x, print, true);
    CHECK_EQ(hit.kind, LSP_REFUSE_READ_ONLY);
    lsp_index_free(x);
    arena_free(&a);
}

// What is free though like a refused place: a #foreign procedure with a C
// name after its library, a #c_call one, and a main that isn't the
// program's (a field's, a local's, a module's top-level procedure, a
// procedure that isn't top-level).
TEST(lsp_rename_places_free) {
    Arena a = arena_make();
    String dir = rename_directory(&a, "places");
    index_test_file(&a, dir, "modules/Thing/module.rig", str("#load \"thing.rig\";\n"));
    index_test_file(&a, dir, "modules/Thing/thing.rig",
                    str("thing :: () -> int { return 1; }\n"
                        "main :: () {}\n"));
    String path = index_test_file(&a, dir, "main.rig",
                                  str("#import \"Thing\";\n"
                                      "Holder :: struct { main: int; }\n"
                                      "c_puts :: (s: *u8) -> s32 #foreign libc \"puts\";\n"
                                      "callback :: (x: int) -> int #c_call { return x; }\n"
                                      "helper :: () -> int { main := 1; return main; }\n"
                                      "main :: () { h: Holder; h.main = helper() + callback(2) + thing(); }\n"));
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_index(&a, path, &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    struct Free {
        const char *file;
        s32 line, col;
        const char *name;
    };
    const Free frees[] = {
        {"main.rig", 3, 1, "c_puts"}, {"main.rig", 4, 1, "callback"}, {"main.rig", 2, 20, "main"},
        {"main.rig", 5, 23, "main"},  {"thing.rig", 2, 1, "main"},
    };
    for (const Free &f : frees) {
        s32 d = rename_declaration(x, texts, f.file, f.line, f.col);
        CHECK_STR(rename_name(x, d), f.name);
        if (d < 0) continue;
        Lsp_Rename_Hit hit = lsp_rename_place(x, d, false);
        CHECK_STR(RENAME_KINDS[hit.kind], "NONE");
    }
    s32 main = rename_declaration(x, texts, "main.rig", 6, 1);
    Lsp_Rename_Hit hit = lsp_rename_place(x, main, false);
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "MAIN main.rig:6:1");
    // A procedure named main that isn't top-level, which Rig doesn't
    // declare yet (a nested procedure is an error, and the index has it a
    // constant): the same main with no visibility, in a stand-in index.
    if (main >= 0) {
        Lsp_Index_Declaration nested = x->declarations[main];
        nested.visibility = LSP_VISIBILITY_NONE;
        Lsp_Index stand_in = {};
        stand_in.files = x->files;
        stand_in.declarations = {&nested, 1};
        CHECK_STR(RENAME_KINDS[lsp_rename_place(&stand_in, 0, false).kind], "NONE");
        nested.visibility = x->declarations[main].visibility;
        CHECK_STR(RENAME_KINDS[lsp_rename_place(&stand_in, 0, false).kind], "MAIN");
    }
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_regions) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    s32 main = rename_file(x, "main.rig");
    struct Local {
        s32 line, col;
        const char *name;
        s32 start_line, start_col, end_line, end_col;
    };
    const Local locals[] = {
        {17, 5, "total", 17, 25, 23, 2},  // from the end of its statement
        {19, 9, "speed", 19, 20, 21, 6},  // the block's
        {27, 11, "v", 27, 1, 27, 44},     // never's parameter: never, whole
        {29, 10, "s", 29, 1, 29, 39},     // puts's, no scope: puts
        {37, 5, "count", 37, 44, 40, 2},
        {16, 17, "s", 16, 1, 23, 2},      // steer's using parameter
    };
    for (const Local &l : locals) {
        s32 d = rename_declaration(x, texts, "main.rig", l.line, l.col);
        CHECK_STR(rename_name(x, d), l.name);
        if (d < 0) continue;
        Lsp_Region r = lsp_rename_region(x, d);
        CHECK_EQ(r.file, main);
        CHECK_EQ(r.start, rename_at(x, texts, "main.rig", l.start_line, l.start_col));
        CHECK_EQ(r.end, rename_at(x, texts, "main.rig", l.end_line, l.end_col));
    }
    // A top-level declaration, a field, an enum's member: every project
    // file.
    const s32 wide[] = {
        rename_declaration(x, texts, "world.rig", 2, 1),  // size
        rename_declaration(x, texts, "main.rig", 8, 20),  // id
        rename_declaration(x, texts, "main.rig", 6, 16),  // FAST
        rename_declaration(x, texts, "main.rig", 16, 1),  // steer
    };
    for (s32 d : wide) {
        CHECK(d >= 0);
        if (d < 0) continue;
        Lsp_Region r = lsp_rename_region(x, d);
        CHECK_EQ(r.file, -1);
        CHECK_EQ(r.start, 0);
        CHECK_EQ(r.end, 0);
    }
    lsp_index_free(x);

    // A type parameter is named in its signature, a later parameter's type
    // and the result's, and in a #modify block, whose scope is its own:
    // its region is its generic's whole, a struct's fields too.
    if (!rename_program(&a, "regions",
                        "first :: (v: $T, w: T) -> T #modify { return true; } { y: T = v; return w; }\n"
                        "Box :: struct (T: Type) #modify { return true; } { v: T; }\n"
                        "plain :: (v: $T) -> T { return v; }\n"
                        "main :: () { b: Box(int); b.v = first(3, 4) + plain(5); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    const Local parameters[] = {
        {1, 15, "T", 1, 1, 1, 77},  // first's, with #modify
        {2, 16, "T", 2, 1, 2, 59},  // Box's, with #modify
        {3, 15, "T", 3, 1, 3, 36},  // plain's
    };
    main = rename_file(x, "main.rig");
    for (const Local &l : parameters) {
        s32 d = rename_declaration(x, texts, "main.rig", l.line, l.col);
        CHECK_STR(rename_name(x, d), l.name);
        if (d < 0) continue;
        Lsp_Region r = lsp_rename_region(x, d);
        CHECK_EQ(r.file, main);
        CHECK_EQ(r.start, rename_at(x, texts, "main.rig", l.start_line, l.start_col));
        CHECK_EQ(r.end, rename_at(x, texts, "main.rig", l.end_line, l.end_col));
    }
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_findings_old) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Rename_Hit> hits = {};
    // limit, written in report's #if branch not taken.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "world.rig", 3, 1), &hits),
              "WRITTEN_IF main.rig:32:30");
    CHECK_EQ(hits.count == 1 ? hits[0].other : -2, -1);
    // id, which getid's v.id reaches through Ship's using, for a Ship.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 8, 20), &hits),
              "DEPENDENT main.rig:25:36");
    CHECK_STR(rename_name(x, hits.count == 1 ? hits[0].other : -1), "getid");
    // The field speed, which never's v.speed may name.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 12, 5), &hits),
              "GENERIC_UNCHECKED main.rig:27:36");
    CHECK_STR(rename_name(x, hits.count == 1 ? hits[0].other : -1), "never");
    // never's v, whose v in its body is linked by the shadow; and the
    // rest, each of whose uses the index links.
    struct Clean {
        const char *file;
        s32 line, col;
    };
    const Clean cleans[] = {
        {"main.rig", 27, 11},  // never's v
        {"main.rig", 36, 5},   // ship
        {"main.rig", 37, 5},   // count
        {"main.rig", 17, 5},   // total
        {"main.rig", 16, 1},   // steer
        {"world.rig", 2, 1},   // size
        {"main.rig", 19, 9},   // the block's speed
        {"main.rig", 6, 16},   // FAST
    };
    for (const Clean &c : cleans) {
        CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, c.file, c.line, c.col), &hits), "");
    }
    // As a new name, only the #if branch's: no generic's, no dependent one.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "world.rig", 3, 1), &hits, false),
              "WRITTEN_IF main.rig:32:30");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 12, 5), &hits, false), "");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 8, 20), &hits, false), "");
    lsp_index_free(x);

    // A statement the parser dropped: line 20 cut to `total +=`, whose
    // total the index links to nothing.
    String broken = str(RENAME_MAIN);
    String whole = str("        total += speed;\n");
    s64 cut = -1;
    for (s64 i = 0; i + whole.count <= broken.count && cut < 0; i++) {
        if (string_eq(string_slice(broken, i, whole.count), whole)) cut = i;
    }
    CHECK(cut >= 0);
    String text = string_printf(&a, "%.*s        total +=\n%s", (int)cut, (const char *)broken.data,
                                (const char *)broken.data + cut + whole.count);
    if (!rename_fixture(&a, &x, &texts, "broken", string_cstr(&a, text))) {
        array_free(&hits);
        arena_free(&a);
        return;
    }
    CHECK(x->diagnostics.count > 0);
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 17, 5), &hits),
              "WRITTEN_UNLINKED main.rig:20:9");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 17, 5), &hits, false),
              "");
    lsp_index_free(x);
    array_free(&hits);
    arena_free(&a);
}

// A name the check couldn't link is a finding only where the declaration
// is visible, hidden by a local's too (lsp_visible_named lists both, and
// to refuse more is safe), and none where it isn't: another procedure's
// local, another file's #scope_file name; and a member with no reference,
// an array's count, is none.
TEST(lsp_rename_findings_unlinked) {
    Arena a = arena_make();
    String dir = rename_directory(&a, "unlinked");
    index_test_file(&a, dir, "other.rig",
                    str("#scope_file\n"
                        "limit :: 9;\n"
                        "#scope_export\n"
                        "other :: () -> int { return limit; }\n"));
    String path = index_test_file(&a, dir, "main.rig",
                                  str("#load \"other.rig\";\n"
                                      "count :: 3;\n"
                                      "\n"
                                      "hidden :: () -> int {\n"
                                      "    count := 2;\n"
                                      "    count +=\n"
                                      "    return count;\n"
                                      "}\n"
                                      "\n"
                                      "member :: () -> int {\n"
                                      "    values: [2]int;\n"
                                      "    return values.count;\n"
                                      "}\n"
                                      "\n"
                                      "seen :: () -> int {\n"
                                      "    count +=\n"
                                      "    return 1;\n"
                                      "}\n"
                                      "\n"
                                      "unseen :: () -> int {\n"
                                      "    limit +=\n"
                                      "    return 1;\n"
                                      "}\n"
                                      "\n"
                                      "main :: () { x := hidden() + member() + seen() + unseen() + other(); }\n"));
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_index(&a, path, &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK(x->diagnostics.count > 0);
    Array<Lsp_Rename_Hit> hits = {};
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 1), &hits),
              "WRITTEN_UNLINKED main.rig:6:5, WRITTEN_UNLINKED main.rig:16:5");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 5, 5), &hits),
              "WRITTEN_UNLINKED main.rig:6:5");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "other.rig", 2, 1), &hits), "");
    lsp_index_free(x);
    array_free(&hits);
    arena_free(&a);
}

// A dependent reference in a project file written as the name is a finding
// though it links another declaration (getx called with a V, then a W,
// links V's x alone), and a member one or a literal's field name only for
// a field or an enum's member; one in a read-only file only when it links
// the declaration (Basic's Table's own `value`); one written as a local's
// name only in the local's region. A procedure type's parameter's name
// names nothing.
TEST(lsp_rename_findings_dependent) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_program(&a, "dependent",
                        "#import \"Basic\";\n"
                        "\n"
                        "V :: struct { x: int; }\n"
                        "W :: struct { x: int; }\n"
                        "Item :: struct { value: int; }\n"
                        "x :: 7;\n"
                        "count :: 3;\n"
                        "Handler :: #type (count: int) -> int;\n"
                        "\n"
                        "getx :: (v: $T) -> int { return v.x; }\n"
                        "\n"
                        "apply :: (f: (count: int) -> int) -> int { return f(count); }\n"
                        "make :: ($T: Type) -> T { return T.{x = 1}; }\n"
                        "build :: (x: int, v: $T) -> T { return T.{x = x}; }\n"
                        "\n"
                        "main :: () {\n"
                        "    a := V.{x = 1};\n"
                        "    b := W.{x = 2};\n"
                        "    t: Table(string, int);\n"
                        "    table_set(*t, \"a\", 1);\n"
                        "    i := Item.{value = 3};\n"
                        "    c := build(4, make(V));\n"
                        "    print(\"%\\n\", getx(a) + getx(b) + x + i.value + c.x + table_find(t, \"a\").*);\n"
                        "}\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    Array<Lsp_Rename_Hit> hits = {};
    // W's x, by its name; V's, which v.x and the literals' x link.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 4, 15), &hits),
              "DEPENDENT main.rig:10:35, DEPENDENT main.rig:13:37, DEPENDENT main.rig:14:43");
    CHECK_STR(rename_name(x, hits.count == 3 ? hits[0].other : -1), "getx");
    CHECK_STR(rename_name(x, hits.count == 3 ? hits[1].other : -1), "make");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 3, 15), &hits),
              "DEPENDENT main.rig:10:35, DEPENDENT main.rig:13:37, DEPENDENT main.rig:14:43");
    // The constant x, and build's parameter x, which no member and no
    // literal's field name names.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 6, 1), &hits), "");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 14, 11), &hits), "");
    // Item's value, though Basic's table.rig has dependent references
    // written `value` that link its own field.
    s32 item_value = rename_declaration(x, texts, "main.rig", 5, 18);
    bool read_only = false;
    for (s64 i = 0; i < x->references.count && item_value >= 0; i++) {
        const Lsp_Index_Reference *r = &x->references[i];
        if (x->files[r->file].project || !(r->flags & 1) || r->declaration == item_value) continue;
        read_only = read_only || string_eq(string_slice(texts[r->file], r->at, r->length), str("value"));
    }
    CHECK(read_only);
    CHECK_STR(rename_findings_text(&a, x, texts, item_value, &hits), "");
    // count, written as the parameters' names of two procedure types.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 7, 1), &hits), "");
    lsp_index_free(x);

    // fast called with a Car, then a Bike, links Mode's FAST alone, and
    // getid's id, a using parameter's field, Car's.
    if (!rename_program(&a, "dependent_names",
                        "Mode :: enum { FAST; SLOW; }\n"
                        "Gear :: enum { FAST; LOW; }\n"
                        "Car :: struct { id: int; m: Mode; }\n"
                        "Bike :: struct { id: int; m: Gear; }\n"
                        "fast :: (v: $T) -> bool { return v.m == .FAST; }\n"
                        "getid :: (using v: $T) -> int { return id; }\n"
                        "main :: () {\n"
                        "    c: Car;\n"
                        "    b: Bike;\n"
                        "    id := getid(c) + getid(b);\n"
                        "    f := fast(c) || fast(b);\n"
                        "    n := id + 1;\n"
                        "}\n",
                        &x, &texts)) {
        array_free(&hits);
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    // Gear's FAST, by its name, a member's; Bike's id, by its name.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 16), &hits),
              "DEPENDENT main.rig:5:42");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 4, 18), &hits),
              "DEPENDENT main.rig:6:40");
    // main's local id, whose region getid's id is outside.
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 10, 5), &hits), "");
    lsp_index_free(x);
    array_free(&hits);
    arena_free(&a);
}

// A local's region holds only its names: a member and a literal's field
// name written as the local's, in an #if branch not taken, are the field's
// findings, not the local's.
TEST(lsp_rename_findings_local) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_program(&a, "local",
                        "Ship :: struct { speed: int; }\n"
                        "main :: () {\n"
                        "    s: Ship;\n"
                        "    speed := 2;\n"
                        "    #if false { s.speed = 1; t := Ship.{speed = 1}; }\n"
                        "    s.speed = speed;\n"
                        "}\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    Array<Lsp_Rename_Hit> hits = {};
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 4, 5), &hits), "");
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 18), &hits),
              "WRITTEN_IF main.rig:5:19, WRITTEN_IF main.rig:5:41");
    lsp_index_free(x);
    array_free(&hits);
    arena_free(&a);
}

// A type parameter's scope is its #modify block, but the body names it
// too: a use there the check didn't link, in a body whose error left it
// unchecked, is its finding.
TEST(lsp_rename_findings_modify) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_program(&a, "modify",
                        "first :: (v: $T) -> int #modify { return true; } {\n"
                        "    y: T = v;\n"
                        "    z := cast(T) +;\n"
                        "    return 1;\n"
                        "}\n"
                        "main :: () { x := first(3); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK(x->diagnostics.count > 0);
    Array<Lsp_Rename_Hit> hits = {};
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 15), &hits),
              "GENERIC_UNCHECKED main.rig:3:15");
    CHECK_STR(rename_name(x, hits.count == 1 ? hits[0].other : -1), "first");
    lsp_index_free(x);
    array_free(&hits);
    arena_free(&a);
}

// A place two references share is one finding: the index doesn't promise
// one reference a place, so the findings make sure. And the findings come
// by place, whatever the references' order: the server refuses with the
// first.
TEST(lsp_rename_findings_once) {
    Arena a = arena_make();
    Lsp_Index_Declaration field = {};
    field.name = str("x");
    field.kind = LSP_DECL_FIELD;
    field.scope = -1;
    Lsp_Index_Reference references[] = {{0, 0, 9, 1, 1}, {0, 0, 7, 1, 1}, {0, 0, 7, 1, 1}};
    Lsp_Index stand_in = {};
    stand_in.declarations = {&field, 1};
    stand_in.references = {references, 3};
    Array<Lsp_Rename_Hit> hits = {};
    lsp_rename_findings(&a, &stand_in, 0, field.name, true, nullptr, &hits);
    CHECK_EQ(hits.count, 2);
    CHECK_EQ(hits.count == 2 ? hits[0].kind : LSP_REFUSE_NONE, LSP_REFUSE_DEPENDENT);
    CHECK_EQ(hits.count == 2 ? hits[0].at : -1, 7);
    CHECK_EQ(hits.count == 2 ? hits[1].kind : LSP_REFUSE_NONE, LSP_REFUSE_DEPENDENT);
    CHECK_EQ(hits.count == 2 ? hits[1].at : -1, 9);
    array_free(&hits);
    arena_free(&a);
}

TEST(lsp_rename_settled) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // The fixture's own index doesn't settle its own findings.
    Array<Lsp_Rename_Hit> hits = {};
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "world.rig", 3, 1), &hits),
              "WRITTEN_IF main.rig:32:30");
    if (hits.count == 1) CHECK(!lsp_rename_settles(x, hits[0].file, &hits[0]));
    lsp_index_free(x);

    // main.rig loaded by two programs, one.rig's DEBUG false and
    // other.rig's true: main.rig can't be a main file too, which would
    // declare its main and DEBUG twice, so its DEBUG line is blank.
    String main = str(RENAME_MAIN);
    String line = str("DEBUG :: false;\n");
    s64 at = -1;
    for (s64 i = 0; i + line.count <= main.count && at < 0; i++) {
        if (string_eq(string_slice(main, i, line.count), line)) at = i;
    }
    CHECK(at >= 0);
    String text = string_printf(&a, "%.*s\n%s", (int)at, (const char *)main.data,
                                (const char *)main.data + at + line.count);
    String dir = rename_directory(&a, "settled");
    index_test_file(&a, dir, "main.rig", text);
    index_test_file(&a, dir, "world.rig", str(RENAME_WORLD));
    String one_path = index_test_file(&a, dir, "one.rig", str("#load \"main.rig\";\nDEBUG :: false;\n"));
    String other_path = index_test_file(&a, dir, "other.rig", str("#load \"main.rig\";\nDEBUG :: true;\n"));
    Lsp_Index *one = nullptr, *other = nullptr;
    String *one_texts = nullptr, *other_texts = nullptr;
    if (!rename_index(&a, one_path, &one, &one_texts) || !rename_index(&a, other_path, &other, &other_texts)) {
        lsp_index_free(one);
        lsp_index_free(other);
        array_free(&hits);
        arena_free(&a);
        return;
    }
    CHECK_EQ(one->diagnostics.count, 0);
    CHECK_EQ(other->diagnostics.count, 0);
    CHECK_STR(
        rename_findings_text(&a, one, one_texts, rename_declaration(one, one_texts, "world.rig", 3, 1), &hits),
        "WRITTEN_IF main.rig:32:30");
    if (hits.count == 1) {
        CHECK(lsp_rename_settles(other, rename_file(other, "main.rig"), &hits[0]));
        CHECK(!lsp_rename_settles(one, hits[0].file, &hits[0]));
    }
    // other.rig took the branch: limit there is world.rig's, no finding.
    CHECK_STR(rename_findings_text(&a, other, other_texts,
                                   rename_declaration(other, other_texts, "world.rig", 3, 1), &hits),
              "");

    // A generic's use is settled by an index with a reference there, and by
    // none without; a dependent one by none.
    CHECK_STR(
        rename_findings_text(&a, one, one_texts, rename_declaration(one, one_texts, "main.rig", 12, 5), &hits),
        "GENERIC_UNCHECKED main.rig:27:36");
    if (hits.count == 1) {
        CHECK(!lsp_rename_settles(one, hits[0].file, &hits[0]));
        CHECK(!lsp_rename_settles(other, rename_file(other, "main.rig"), &hits[0]));
        Lsp_Index_Reference reference = {0, 0, hits[0].at, 5, 1};
        Lsp_Index stand_in = {};
        stand_in.references = {&reference, 1};
        CHECK(lsp_rename_settles(&stand_in, 0, &hits[0]));
        reference.at++;
        CHECK(!lsp_rename_settles(&stand_in, 0, &hits[0]));
        reference.at--;
        Lsp_Rename_Hit dependent = hits[0];
        dependent.kind = LSP_REFUSE_DEPENDENT;
        CHECK(!lsp_rename_settles(&stand_in, 0, &dependent));
        // An unlinked one the same way.
        Lsp_Rename_Hit unlinked = hits[0];
        unlinked.kind = LSP_REFUSE_WRITTEN_UNLINKED;
        CHECK(lsp_rename_settles(&stand_in, 0, &unlinked));
        reference.at++;
        CHECK(!lsp_rename_settles(&stand_in, 0, &unlinked));
        // An #if one in a file the index holds read-only, which has no
        // unchecked ranges to tell: only a reference settles it.
        Lsp_Rename_Hit branch = hits[0];
        branch.kind = LSP_REFUSE_WRITTEN_IF;
        Lsp_Index_File file = {};
        file.module = -1;
        stand_in.files = {&file, 1};
        CHECK(!lsp_rename_settles(&stand_in, 0, &branch));
        reference.at--;
        CHECK(lsp_rename_settles(&stand_in, 0, &branch));
        // A file the index doesn't hold, -1, vouches for nothing.
        CHECK(!lsp_rename_settles(&stand_in, -1, &branch));
        CHECK(!lsp_rename_settles(other, -1, &branch));
        // In a project file with no reference there (a member's, a field's
        // name): a check that took the branch, the place in none of its #if
        // branches not taken, settles it; one that didn't, the place in one
        // of them, doesn't, and a generic's body is no such branch.
        file.project = true;
        reference.at++;
        CHECK(lsp_rename_settles(&stand_in, 0, &branch));
        Lsp_Index_Unchecked range = {0, false, branch.at - 1, branch.at + 5};
        stand_in.unchecked = {&range, 1};
        CHECK(!lsp_rename_settles(&stand_in, 0, &branch));
        range.generic = true;
        CHECK(lsp_rename_settles(&stand_in, 0, &branch));
    }
    lsp_index_free(one);
    lsp_index_free(other);
    array_free(&hits);
    arena_free(&a);
}

TEST(lsp_rename_top_level) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    s32 main = rename_file(x, "main.rig");
    CHECK_STR(rename_name(x, lsp_top_level_at(x, main, rename_at(x, texts, "main.rig", 25, 36))), "getid");
    CHECK_STR(rename_name(x, lsp_top_level_at(x, main, rename_at(x, texts, "main.rig", 27, 36))), "never");
    CHECK_STR(rename_name(x, lsp_top_level_at(x, main, rename_at(x, texts, "main.rig", 22, 12))), "steer");
    CHECK_EQ(lsp_top_level_at(x, main, rename_at(x, texts, "main.rig", 3, 1)), -1);
    CHECK_EQ(lsp_top_level_at(x, main, rename_at(x, texts, "main.rig", 24, 1)), -1);
    lsp_index_free(x);
    arena_free(&a);
}
