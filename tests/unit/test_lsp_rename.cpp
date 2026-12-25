// test_lsp_rename.cpp: what rig lsp's rename reads in one program's index
// (src/lsp_rename.h, issue #315), apart from the server, on a program
// checked in this process as rig lsp-check checks it (test_lsp_check.cpp's
// lsp_check_index_of) and read back (lsp_index_read): the fixture's own
// facts first, a dependent reference, a generic's body no call
// instantiates and an #if branch not taken, so that a change of the checker
// that moves them fails there; how a token is used, a member, a field's
// name, a parameter's name or a name; the keywords and the predeclared
// names; what each kind of place is, a library's, main, a #foreign
// procedure with no C name, and those that are free (one declared in an
// #if branch not taken is the server's, which the sessions test); each
// kind of declaration's region, a type parameter's with #modify too; the
// old name's findings, in an #if branch, in a generic's body, through a
// generic's dependent use, by its link or its name, a library's by its
// link, and in a statement the check dropped, a local's only where it's a
// name, and the new name's; a finding another program's index settles, or
// doesn't; and the top-level declaration that holds a place. Then the new
// name: whether it is one, a keyword or predeclared; each clash, in the
// scope, among the members, a reference the new name's declaration would
// take (a library's #foreign, renamed libc, too), a use of the new name the
// renamed one would, one two imports would both name; the new name's
// findings; each refusal's message; and the JSON of the edits and of
// prepareRename's answer. Then the requests
// through the server, with test_lsp_checks.cpp's stand-in child answering
// indexes checked here: a rename waits for the check an edit asked for,
// and is answered after it; for the first scan, and for one a workspace
// folder added starts; for the declaration's programs, and for those of a
// file it edits; cancelled while it waits; past its deadline; its document
// edited while it waits; with checking off, after an edit and with nothing
// edited since the last check; a check it asked for that gives no index;
// a place that isn't the old name in the text now; shutdown while it
// waits; several waiting at once, each answered in its turn; and params
// that aren't a rename's, a new name that isn't one refused before any
// wait. Last, the project's files no index lists: one no program reads
// that uses the old name, or the new one, refuses, one that writes it in a
// comment alone doesn't; one only an #if branch not taken loads refuses as
// that branch would, though another program's index lists it; one that
// can't be read refuses.

#include "test.h"

#include "../../src/lsp_rename.h"

#ifndef _WIN32
#include <sys/stat.h>  // chmod
#include <unistd.h>    // geteuid
#endif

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
    "NONE",          "READ_ONLY",        "PREDECLARED_AT", "MAIN",             "FOREIGN",   "DECLARED_UNCHECKED",
    "WRITTEN_IF",    "WRITTEN_EXCLUDED", "WRITTEN_UNREAD", "WRITTEN_UNLINKED", "DEPENDENT", "GENERIC_UNCHECKED",
    "OTHER_PROGRAM", "NOT_A_NAME",       "KEYWORD",        "PREDECLARED",      "SCOPE",     "MEMBER",
    "HIDDEN",        "HIDES",            "BOTH",           "CHECKS_OFF",       "NO_ANSWER", "NOT_LOADED",
    "TIMED_OUT",     "CHANGED",          "MOVED",          "TOO_MANY_FILES",   "UNREADABLE",
};
static_assert(sizeof RENAME_KINDS / sizeof RENAME_KINDS[0] == LSP_REFUSE_UNREADABLE + 1,
              "a name for each refusal");

// A place as `FILE:L:C`, its file's last name and its 1-based place.
static String rename_place_text(Arena *a, const Lsp_Index *x, const String *texts, s32 file, s64 at) {
    String text = texts[file];
    s64 line = 1, col = 1;
    for (s64 i = 0; i < at && i < text.count; i++) {
        if (text.data[i] == '\n') {
            line++;
            col = 1;
        } else {
            col++;
        }
    }
    String name = path_last_name(x->files[file].path, HOST_IS_WINDOWS);
    return string_printf(a, STR_FMT ":%lld:%lld", STR_ARG(name), (long long)line, (long long)col);
}

// A hit as `KIND FILE:L:C` (rename_place_text), or `KIND` for one with no
// place.
static String rename_hit_text(Arena *a, const Lsp_Index *x, const String *texts, const Lsp_Rename_Hit *h) {
    if (h->file < 0) return string_printf(a, "%s", RENAME_KINDS[h->kind]);
    return string_printf(a, "%s " STR_FMT, RENAME_KINDS[h->kind],
                         STR_ARG(rename_place_text(a, x, texts, h->file, h->at)));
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
    Lsp_Rename_Hit hit = lsp_rename_place(x, print);
    CHECK_STR(RENAME_KINDS[hit.kind], "READ_ONLY");
    CHECK_EQ(hit.file, x->declarations[print].file);
    CHECK_EQ(hit.at, x->declarations[print].at);
    CHECK_STR(lsp_rename_owner(x, print), "Basic");
    CHECK_STR(lsp_rename_owner(x, rename_declaration(x, texts, "main.rig", 16, 1)), "");

    hit = lsp_rename_place(x, rename_declaration(x, texts, "main.rig", 35, 1));
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "MAIN main.rig:35:1");
    hit = lsp_rename_place(x, rename_declaration(x, texts, "main.rig", 29, 1));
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
        hit = lsp_rename_place(x, d);
        CHECK_STR(RENAME_KINDS[hit.kind], "NONE");
    }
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
        Lsp_Rename_Hit hit = lsp_rename_place(x, d);
        CHECK_STR(RENAME_KINDS[hit.kind], "NONE");
    }
    s32 main = rename_declaration(x, texts, "main.rig", 6, 1);
    Lsp_Rename_Hit hit = lsp_rename_place(x, main);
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
        CHECK_STR(RENAME_KINDS[lsp_rename_place(&stand_in, 0).kind], "NONE");
        nested.visibility = x->declarations[main].visibility;
        CHECK_STR(RENAME_KINDS[lsp_rename_place(&stand_in, 0).kind], "MAIN");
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
    // getid's id, a using parameter's field, Car's, never the global's of its
    // name.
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
                        "}\n"
                        "id := 5;\n",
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
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 14, 1), &hits),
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

// A dependent reference in a read-only file that links the declaration is a
// finding too (the maintainer's settled question 2): a library's generic
// that reaches a project's field through its first instance, whose name
// there is the library's to keep. Its generic is the top-level declaration
// that holds it.
TEST(lsp_rename_findings_read_only) {
    Arena a = arena_make();
    Lsp_Index_File files[2] = {};
    files[0].project = true;
    files[1].project = false;
    Lsp_Index_Declaration declarations[2] = {};
    declarations[0].name = str("x");
    declarations[0].kind = LSP_DECL_FIELD;
    declarations[0].scope = -1;
    declarations[1].name = str("getx");
    declarations[1].kind = LSP_DECL_PROCEDURE;
    declarations[1].file = 1;
    declarations[1].scope = -1;
    declarations[1].visibility = LSP_VISIBILITY_EXPORT;
    declarations[1].start = 0;
    declarations[1].end = 40;
    Lsp_Index_Reference references[] = {{1, 0, 30, 1, 1}};
    Lsp_Index stand_in = {};
    stand_in.files = {files, 2};
    stand_in.declarations = {declarations, 2};
    stand_in.references = {references, 1};
    String texts[2] = {};
    Array<Lsp_Rename_Hit> hits = {};
    lsp_rename_findings(&a, &stand_in, 0, declarations[0].name, true, texts, &hits);
    CHECK_EQ(hits.count, 1);
    CHECK_EQ(hits.count == 1 ? hits[0].kind : LSP_REFUSE_NONE, LSP_REFUSE_DEPENDENT);
    CHECK_EQ(hits.count == 1 ? hits[0].file : -1, 1);
    CHECK_EQ(hits.count == 1 ? hits[0].at : -1, 30);
    CHECK_EQ(hits.count == 1 ? hits[0].other : -1, 1);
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
TEST(lsp_rename_names) {
    static const char *const names[] = {"extent", "_", "__x", "x1", "Vec2"};
    for (const char *n : names) {
        if (lsp_rename_name(str(n)) != LSP_REFUSE_NONE) test_fail(__FILE__, __LINE__, n);
    }
    struct Refused {
        const char *name;
        Lsp_Refusal_Kind kind;
    };
    const Refused refused[] = {
        {"2x", LSP_REFUSE_NOT_A_NAME},       {"", LSP_REFUSE_NOT_A_NAME},
        {"a-b", LSP_REFUSE_NOT_A_NAME},      {"\xc3\xa4", LSP_REFUSE_NOT_A_NAME},
        {"a b", LSP_REFUSE_NOT_A_NAME},      {"if", LSP_REFUSE_KEYWORD},
        {"context", LSP_REFUSE_KEYWORD},     {"int", LSP_REFUSE_PREDECLARED},
        {"it", LSP_REFUSE_PREDECLARED},      {"OS", LSP_REFUSE_PREDECLARED},
        {"array_add", LSP_REFUSE_PREDECLARED},
    };
    for (const Refused &r : refused) {
        Lsp_Refusal_Kind kind = lsp_rename_name(str(r.name));
        if (kind != r.kind) test_fail(__FILE__, __LINE__, RENAME_KINDS[kind]);
    }
}

// Declaration `d` as `NAME FILE:L:C`, or `NAME MODULE` for a read-only
// file's, whose place a library's edit would move.
static String rename_declaration_text(Arena *a, const Lsp_Index *x, const String *texts, s32 d) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    if (!x->files[decl->file].project) {
        return string_printf(a, STR_FMT " " STR_FMT, STR_ARG(decl->name), STR_ARG(lsp_rename_owner(x, d)));
    }
    return string_printf(a, STR_FMT " " STR_FMT, STR_ARG(decl->name),
                         STR_ARG(rename_place_text(a, x, texts, decl->file, decl->at)));
}

// The clash of renaming declaration `d` to `new_name`: its hit as
// rename_hit_text writes it, then ` other ` and the declaration it clashes
// with (rename_declaration_text), then ` owner ` and the struct or enum of
// a member clash.
static String rename_clash_text(Arena *a, const Lsp_Index *x, const String *texts, s32 d, const char *new_name) {
    CHECK(d >= 0);
    if (d < 0) return str("(no declaration)");
    Lsp_Rename_Hit hit = lsp_rename_clash(a, x, d, str(new_name), texts);
    String out = rename_hit_text(a, x, texts, &hit);
    if (hit.other >= 0) {
        out = string_printf(a, STR_FMT " other " STR_FMT, STR_ARG(out),
                            STR_ARG(rename_declaration_text(a, x, texts, hit.other)));
    }
    if (hit.owner >= 0) {
        out = string_printf(a, STR_FMT " owner " STR_FMT, STR_ARG(out), STR_ARG(rename_name(x, hit.owner)));
    }
    return out;
}

TEST(lsp_rename_clash_scope) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // A parameter in its body's scope; a local declared below in the same
    // block; top-level declarations of the module, in one file and in two;
    // Preload's public Allocator, which no top-level declaration may take.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 17, 5), "steps"),
              "SCOPE main.rig:17:5 other steps main.rig:16:27");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 36, 5), "count"),
              "SCOPE main.rig:36:5 other count main.rig:37:5");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "world.rig", 2, 1), "limit"),
              "SCOPE world.rig:2:1 other limit world.rig:3:1");
    s32 steer = rename_declaration(x, texts, "main.rig", 16, 1);
    CHECK_STR(rename_clash_text(&a, x, texts, steer, "DEBUG"), "SCOPE main.rig:16:1 other DEBUG main.rig:4:1");
    CHECK_STR(rename_clash_text(&a, x, texts, steer, "size"), "SCOPE main.rig:16:1 other size world.rig:2:1");
    CHECK_STR(rename_clash_text(&a, x, texts, steer, "Allocator"), "SCOPE main.rig:16:1 other Allocator Preload");
    // A parameter and the other parameter; one with no scope, #foreign's,
    // and a name nothing in its procedure has.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 16, 17), "steps"),
              "SCOPE main.rig:16:17 other steps main.rig:16:27");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 29, 10), "t"), "NONE");
    // A top-level declaration of the program's module renamed main would be
    // where it starts.
    CHECK_STR(rename_clash_text(&a, x, texts, steer, "main"), "MAIN main.rig:16:1");
    lsp_index_free(x);

    // The parameters whose own scope isn't the body's: a type parameter's,
    // the #modify block's, against a body's local; a #foreign procedure's,
    // which has none, against the other parameter; a generic struct's,
    // against one of its fields.
    if (!rename_program(&a, "scope_parameters",
                        "first :: (v: $T) -> int #modify { return true; } {\n"
                        "    y := 1;\n"
                        "    return y;\n"
                        "}\n"
                        "cmp :: (a: *u8, b: *u8, n: u64) -> s32 #foreign libc \"strncmp\";\n"
                        "Vec :: struct (T: Type) { x: T; }\n"
                        "main :: () { v: Vec(int); v.x = first(3); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 15), "y"),
              "SCOPE main.rig:1:15 other y main.rig:2:5");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 5, 9), "b"),
              "SCOPE main.rig:5:9 other b main.rig:5:17");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 6, 16), "x"),
              "SCOPE main.rig:6:16 other x main.rig:6:27");
    // And the other way: the generic struct's field against its parameter,
    // declared beside it (x renamed T would be T twice).
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 6, 27), "T"),
              "SCOPE main.rig:6:27 other T main.rig:6:16");
    lsp_index_free(x);

    // size renamed limit, which a top-level #if branch not taken declares:
    // no clash here, but the new name's findings' WRITTEN_IF.
    if (!rename_program(&a, "scope_if",
                        "DEBUG :: false;\n"
                        "#if DEBUG { limit :: 1; }\n"
                        "size :: 4;\n"
                        "main :: () { n := size; }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    s32 size = rename_declaration(x, texts, "main.rig", 3, 1);
    CHECK_STR(rename_clash_text(&a, x, texts, size, "limit"), "NONE");
    Array<Lsp_Rename_Hit> hits = {};
    if (size >= 0) lsp_rename_findings(&a, x, size, str("limit"), false, texts, &hits);
    CHECK_STR(rename_hits_text(&a, x, texts, hits), "WRITTEN_IF main.rig:2:13");
    array_free(&hits);
    lsp_index_free(x);

    // A local of a for's body against the for's implicit it, which no
    // declaration is: other -1 (the server's lsp_rename_name refuses it as
    // predeclared first).
    if (!rename_program(&a, "scope_implicit", "main :: () { for 0..3 { k := it; } }\n", &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 25), "it"),
              "SCOPE main.rig:1:25");
    lsp_index_free(x);

    // A field against a parameter of a generic struct with several, and an
    // anonymous member's field against its container's, the compiler's
    // fields too; a procedure type's parameter, a non-generic struct's
    // field, a procedure's parameter, none.
    if (!rename_program(&a, "scope_fields",
                        "Box :: struct (T: Type, N: int) { v: T; f: (x: int) -> int; struct { w: int; }; }\n"
                        "S :: struct { a: int; }\n"
                        "g :: (T: int) -> int { return T; }\n"
                        "main :: () { b: Box(int, 2); s: S; b.v = g(s.a); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 35), "N"),
              "SCOPE main.rig:1:35 other N main.rig:1:25");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 70), "T"),
              "SCOPE main.rig:1:70 other T main.rig:1:16");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 35), "x"), "NONE");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 15), "T"), "NONE");
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_clash_members) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // Ship's mode: Entity's id, which Ship's using entity brings; Ship's own
    // speed; a name no member has.
    s32 mode = rename_declaration(x, texts, "main.rig", 13, 5);
    CHECK_STR(rename_clash_text(&a, x, texts, mode, "id"), "MEMBER main.rig:13:5 other id main.rig:8:20 owner Ship");
    CHECK_STR(rename_clash_text(&a, x, texts, mode, "speed"),
              "MEMBER main.rig:13:5 other speed main.rig:12:5 owner Ship");
    CHECK_STR(rename_clash_text(&a, x, texts, mode, "heading"), "NONE");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 6, 16), "SLOW"),
              "MEMBER main.rig:6:16 other SLOW main.rig:6:22 owner Mode");
    // Entity's id renamed speed: Ship, whose using entity reaches Entity,
    // has a speed of its own, which ship.id written id would then miss.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 8, 20), "speed"),
              "MEMBER main.rig:8:20 other speed main.rig:12:5 owner Ship");
    lsp_index_free(x);

    // Base's tag renamed speed: Ship reaches Base two using fields away,
    // through Entity, and has a speed of its own. An anonymous member's
    // field renamed as its container's other field: they are one struct's.
    if (!rename_program(&a, "members",
                        "Base :: struct { tag: int; }\n"
                        "Entity :: struct { using base: Base; }\n"
                        "Ship :: struct { using entity: Entity; speed: int; }\n"
                        "Rect :: struct { union { w: int; f: float; }; h: int; }\n"
                        "main :: () { s: Ship; s.tag = 1; s.speed = 2; r: Rect; r.w = 3; r.h = 4; }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 18), "speed"),
              "MEMBER main.rig:1:18 other speed main.rig:3:40 owner Ship");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 4, 26), "h"),
              "MEMBER main.rig:4:26 other h main.rig:4:47 owner Rect");
    lsp_index_free(x);
    arena_free(&a);
}

// A name the using parameters' fields bring: two at one depth are
// ambiguous (spec 3.21), whichever parameter comes first.
TEST(lsp_rename_clash_using) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_program(&a, "using",
                        "A :: struct { x: int; }\n"
                        "B :: struct { y: int; }\n"
                        "f :: (using a: *A, using b: *B) -> int { return x; }\n"
                        "main :: () { a: A; b: B; n := f(*a, *b) + b.y; }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    // B's y renamed x: f's x, A's, comes first, but would be both A's and
    // B's.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 15), "x"),
              "BOTH main.rig:3:49 other x main.rig:1:15 owner A");
    // A's x renamed y: f's x, a reference to it, comes first, but would be
    // both A's and B's y.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 15), "y"),
              "BOTH main.rig:3:49 other y main.rig:2:15 owner B");
    CHECK_STR(rename_name(x, lsp_field_owner(x, rename_declaration(x, texts, "main.rig", 2, 15))), "B");
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_clash_hidden) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // total, renamed speed: the block's speed would take total += speed's
    // total.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 17, 5), "speed"),
              "HIDDEN main.rig:20:9 other speed main.rig:19:9");
    // Entity's id, renamed steps: steer's id, which its using s brings,
    // would be its parameter steps, which comes before the fields.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 8, 20), "steps"),
              "HIDDEN main.rig:17:14 other steps main.rig:16:27");
    lsp_index_free(x);

    // Vec renamed T: f's signature, where its type parameter T is visible
    // though its scope is the body's, would read w: T as the parameter.
    if (!rename_program(&a, "hidden_signature",
                        "Vec :: struct { x: int; }\n"
                        "f :: (m: $T, w: Vec) -> int { return w.x; }\n"
                        "main :: () { a: Vec; n := f(1, a); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 1, 1), "T"),
              "HIDDEN main.rig:2:17 other T main.rig:2:11");
    lsp_index_free(x);

    // A library renamed libc: #foreign libc never looks libc up, it's the C
    // runtime always (spec 7.6), so #foreign mylib would then name that, no
    // declaration. Another name doesn't.
    if (!rename_program(&a, "hidden_libc",
                        "mylib :: #system_library \"m\";\n"
                        "abs :: (x: s32) -> s32 #foreign mylib;\n"
                        "main :: () { r := abs(2); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    s32 mylib = rename_declaration(x, texts, "main.rig", 1, 1);
    CHECK_STR(rename_clash_text(&a, x, texts, mylib, "libc"), "HIDDEN main.rig:2:33");
    CHECK_STR(rename_clash_text(&a, x, texts, mylib, "libm"), "NONE");
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_clash_hides) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // The block's speed renamed total would take total += speed's total;
    // ship renamed print, print's call. steer renamed print: report's print,
    // in an #if branch not taken, is the new name's findings', so the first
    // use read here is main's.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 19, 9), "total"),
              "HIDES main.rig:20:9 other total main.rig:17:5");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 36, 5), "print"),
              "HIDES main.rig:39:5 other print Basic");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 16, 1), "print"),
              "HIDES main.rig:39:5 other print Basic");
    lsp_index_free(x);

    // A use of the new name that names nothing now, an error, would name the
    // renamed one.
    if (!rename_program(&a, "hides",
                        "main :: () {\n"
                        "    ship := 1;\n"
                        "    n := boat + ship;\n"
                        "}\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK(x->diagnostics.count > 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 5), "boat"),
              "HIDES main.rig:3:10");
    lsp_index_free(x);

    // A type parameter is visible in its signature and in a generic
    // struct's fields, which its scope (the body's, or none) doesn't hold:
    // f's T renamed Vec would take w: Vec, and Box's T renamed Vec, b: Vec,
    // with or without a use of T in the fields.
    if (!rename_program(&a, "hides_signature",
                        "Vec :: struct { x: int; }\n"
                        "f :: (m: $T, w: Vec) -> int { return w.x; }\n"
                        "Box :: struct (T: Type) { b: Vec; }\n"
                        "Pair :: struct (T: Type) { a: T; b: Vec; }\n"
                        "main :: () { a: Vec; n := f(1, a); c: Box(int); p: Pair(int); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 11), "Vec"),
              "HIDES main.rig:2:17 other Vec main.rig:1:1");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 3, 16), "Vec"),
              "HIDES main.rig:3:30 other Vec main.rig:1:1");
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 4, 17), "Vec"),
              "HIDES main.rig:4:37 other Vec main.rig:1:1");
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_clash_none) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // The id total's statement reads is Ship's, through using s, and is
    // read before total is visible; a local named main is no program's
    // start. Members and literals' field names aren't looked up by scope:
    // speed renamed count, though main's count is visible at ship.speed;
    // steer renamed speed, though v.speed and Ship.{speed = 2} write it.
    struct Free {
        s32 line, col;
        const char *new_name;
    };
    const Free frees[] = {
        {17, 5, "id"},       {36, 5, "boat"},  {37, 5, "n"},     {16, 1, "drive"},
        {36, 5, "main"},     {12, 5, "heading"}, {12, 5, "count"}, {16, 1, "speed"},
    };
    for (const Free &f : frees) {
        s32 d = rename_declaration(x, texts, "main.rig", f.line, f.col);
        String text = rename_clash_text(&a, x, texts, d, f.new_name);
        if (!string_eq(text, str("NONE"))) test_fail(__FILE__, __LINE__, f.new_name);
    }
    lsp_index_free(x);

    // x renamed y, where an inner y := x + 1 reads it: the right side is
    // the outer one still (the inner y is visible from its statement's
    // end), and z := y reads the inner one still.
    if (!rename_program(&a, "none",
                        "main :: () {\n"
                        "    x := 1;\n"
                        "    {\n"
                        "        y := x + 1;\n"
                        "        z := y;\n"
                        "    }\n"
                        "}\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 5), "y"), "NONE");
    // The inner y renamed x: x := x + 1 reads the outer x, as it read it
    // as y := x + 1, and z := x the renamed one, which hides the outer.
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 4, 9), "x"), "NONE");
    lsp_index_free(x);

    // f's T renamed Vec: -> T, in its signature, names the parameter still,
    // which comes before the top-level Vec there.
    if (!rename_program(&a, "none_signature",
                        "Vec :: struct { x: int; }\n"
                        "f :: (m: $T) -> T { return m; }\n"
                        "main :: () { n := f(1); }\n",
                        &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_clash_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 2, 11), "Vec"), "NONE");
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_findings_new) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_fixture(&a, &x, &texts)) {
        arena_free(&a);
        return;
    }
    // print, written in report's #if branch not taken, which steer's region,
    // the project's files, holds and ship's, main's body, doesn't.
    Array<Lsp_Rename_Hit> hits = {};
    lsp_rename_findings(&a, x, rename_declaration(x, texts, "main.rig", 16, 1), str("print"), false, texts, &hits);
    CHECK_STR(rename_hits_text(&a, x, texts, hits), "WRITTEN_IF main.rig:32:17");
    lsp_rename_findings(&a, x, rename_declaration(x, texts, "main.rig", 36, 5), str("print"), false, texts, &hits);
    CHECK_STR(rename_hits_text(&a, x, texts, hits), "");
    lsp_index_free(x);

    // m renamed n, declared in an #if branch not taken before m: a body's
    // #if makes no scope (spec 4.9), so a program that took the branch
    // would declare n twice in main's block.
    if (!rename_program(&a, "findings_new",
                        "main :: () {\n"
                        "    #if false { n := 1; }\n"
                        "    m := 2;\n"
                        "    k := m;\n"
                        "}\n",
                        &x, &texts)) {
        array_free(&hits);
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    lsp_rename_findings(&a, x, rename_declaration(x, texts, "main.rig", 3, 5), str("n"), false, texts, &hits);
    CHECK_STR(rename_hits_text(&a, x, texts, hits), "WRITTEN_IF main.rig:2:17");
    lsp_index_free(x);

    // Only the new name's are read from the scope's start: the n written
    // in the branch before the local n is declared can't name it, so the
    // old name's findings for n have none. The new name's for m renamed n
    // still read that n, which comes before m.
    if (!rename_program(&a, "findings_new_old",
                        "main :: () {\n"
                        "    #if false { k := n; }\n"
                        "    n := 1;\n"
                        "    m := n;\n"
                        "}\n",
                        &x, &texts)) {
        array_free(&hits);
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    CHECK_STR(rename_findings_text(&a, x, texts, rename_declaration(x, texts, "main.rig", 3, 5), &hits), "");
    lsp_rename_findings(&a, x, rename_declaration(x, texts, "main.rig", 4, 5), str("n"), false, texts, &hits);
    CHECK_STR(rename_hits_text(&a, x, texts, hits), "WRITTEN_IF main.rig:2:22");
    lsp_index_free(x);
    array_free(&hits);
    arena_free(&a);
}

TEST(lsp_rename_clash_both) {
    Arena a = arena_make();
    String dir = rename_directory(&a, "both");
    index_test_file(&a, dir, "modules/a/module.rig", str("x :: 1;\n"));
    index_test_file(&a, dir, "modules/b/module.rig", str("y :: 2;\n"));
    String path = index_test_file(&a, dir, "main.rig",
                                  str("#import \"a\";\n"
                                      "#import \"b\";\n"
                                      "main :: () { n := x + y; }\n"));
    Lsp_Index *x = nullptr;
    String *texts = nullptr;
    if (!rename_index(&a, path, &x, &texts)) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(x->diagnostics.count, 0);
    // a's x renamed y: x + y would read both a's y and b's.
    s32 a_x = rename_declaration(x, texts, "main.rig", 3, 19);
    CHECK_STR(rename_name(x, a_x), "x");
    Lsp_Rename_Hit hit = a_x >= 0 ? lsp_rename_clash(&a, x, a_x, str("y"), texts) : Lsp_Rename_Hit{};
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "BOTH main.rig:3:19");
    CHECK_STR(rename_name(x, hit.other), "y");
    CHECK_STR(hit.other >= 0 ? lsp_rename_owner(x, hit.other) : str("(none)"), "b");
    // b's y renamed x: the same, at y, where a's x comes first in the walk
    // and would hide it were they one tier apart: two imports' are both.
    s32 b_y = rename_declaration(x, texts, "main.rig", 3, 23);
    hit = b_y >= 0 ? lsp_rename_clash(&a, x, b_y, str("x"), texts) : Lsp_Rename_Hit{};
    CHECK_STR(rename_hit_text(&a, x, texts, &hit), "BOTH main.rig:3:23");
    CHECK_STR(hit.other >= 0 ? lsp_rename_owner(x, hit.other) : str("(none)"), "a");
    // a's x renamed main: no program starts at a module's main, but the
    // program's own main would take x + y's x.
    CHECK_STR(rename_clash_text(&a, x, texts, a_x, "main"), "HIDDEN main.rig:3:19 other main main.rig:3:1");
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_rename_messages) {
    Arena a = arena_make();
    // Each kind's message, from the fields it reads.
    struct Message {
        Lsp_Refusal_Kind kind;
        const char *name, *new_name, *other_name, *owner, *where, *other_where, *path;
        s64 milliseconds;
        bool enum_member;
        const char *renamed_owner;
        const char *text;
    };
    const Message messages[] = {
        {LSP_REFUSE_NONE, "size", "", "", "", "", "", "", 0, false, "", ""},
        {LSP_REFUSE_READ_ONLY, "print", "", "", "Basic", "", "", "", 0, false, "",
         "'print' is Basic's; only the project's own names can be renamed"},
        {LSP_REFUSE_READ_ONLY, "x", "", "", "", "", "", "", 0, false, "",
         "'x' is a library's; only the project's own names can be renamed"},
        {LSP_REFUSE_PREDECLARED_AT, "it", "", "", "", "", "", "", 0, false, "",
         "'it' is predeclared; only the project's own names can be renamed"},
        {LSP_REFUSE_MAIN, "main", "", "", "", "", "", "", 0, false, "",
         "'main' is where the program starts; it can't be renamed"},
        {LSP_REFUSE_MAIN, "steer", "main", "", "", "", "", "", 0, false, "",
         "'main' is where the program starts; it can't be renamed"},
        {LSP_REFUSE_FOREIGN, "puts", "", "", "libc", "", "", "", 0, false, "",
         "'puts' is also its C function's name; write that after its library, #foreign libc \"puts\", to rename it"},
        {LSP_REFUSE_DECLARED_UNCHECKED, "limit", "", "", "", "", "", "", 0, false, "",
         "'limit' is declared in an #if branch not checked here"},
        {LSP_REFUSE_WRITTEN_IF, "limit", "", "", "", "main.rig:32", "", "", 0, false, "",
         "'limit' is also written at main.rig:32, in an #if branch not checked here"},
        {LSP_REFUSE_WRITTEN_EXCLUDED, "count", "", "", "", "tests/parse.rig:12", "", "", 0, false, "",
         "'count' is also written at tests/parse.rig:12, in a file the exclude setting leaves out"},
        {LSP_REFUSE_WRITTEN_UNREAD, "count", "", "", "", "old/main.rig:3", "", "", 0, false, "",
         "'count' is also written at old/main.rig:3, in a file no program here reads"},
        {LSP_REFUSE_WRITTEN_UNLINKED, "count", "", "", "", "main.rig:12", "", "", 0, false, "",
         "'count' is also written at main.rig:12, where the last check couldn't tell what it names"},
        {LSP_REFUSE_DEPENDENT, "id", "", "getid", "", "main.rig:25", "", "", 0, false, "",
         "'id' is used in generic 'getid' at main.rig:25, where what it names depends on the instance; rename it "
         "by hand"},
        {LSP_REFUSE_DEPENDENT, "id", "", "", "", "main.rig:25", "", "", 0, false, "",
         "'id' is used in a generic at main.rig:25, where what it names depends on the instance; rename it by "
         "hand"},
        {LSP_REFUSE_GENERIC_UNCHECKED, "speed", "", "never", "", "main.rig:27", "", "", 0, false, "",
         "'speed' is used in generic 'never' at main.rig:27, which no call instantiates, so what it names there "
         "isn't known; rename it by hand"},
        {LSP_REFUSE_OTHER_PROGRAM, "size", "", "", "", "shared.rig:2", "", "b.rig", 0, false, "",
         "'size' at shared.rig:2 names another declaration in b.rig's program"},
        {LSP_REFUSE_NOT_A_NAME, "size", "2x", "", "", "", "", "", 0, false, "",
         "'2x' isn't a name: a name is ASCII letters, digits and '_', not starting with a digit"},
        {LSP_REFUSE_KEYWORD, "size", "if", "", "", "", "", "", 0, false, "", "'if' is a keyword"},
        {LSP_REFUSE_PREDECLARED, "size", "int", "", "", "", "", "", 0, false, "", "'int' is predeclared"},
        {LSP_REFUSE_SCOPE, "total", "steps", "steps", "", "", "main.rig:16", "", 0, false, "",
         "'steps' is already declared in this scope, at main.rig:16"},
        {LSP_REFUSE_SCOPE, "steer", "Allocator", "Allocator", "Preload", "", "", "", 0, false, "",
         "'Allocator' is already declared in this scope, as Preload's 'Allocator'"},
        {LSP_REFUSE_SCOPE, "x", "it", "it", "", "", "", "", 0, false, "", "'it' is already declared in this scope"},
        {LSP_REFUSE_MEMBER, "mode", "id", "id", "Ship", "", "main.rig:8", "", 0, false, "",
         "'id' is already a field of Ship, at main.rig:8"},
        {LSP_REFUSE_MEMBER, "mode", "size", "size", "Ship", "", "", "", 0, false, "",
         "'size' is already a field of Ship"},
        {LSP_REFUSE_MEMBER, "FAST", "SLOW", "SLOW", "Mode", "", "main.rig:6", "", 0, true, "",
         "'SLOW' is already a member of Mode, at main.rig:6"},
        {LSP_REFUSE_HIDDEN, "total", "speed", "speed", "", "main.rig:20", "main.rig:19", "", 0, false, "",
         "'total' at main.rig:20 would then name the 'speed' declared at main.rig:19"},
        {LSP_REFUSE_HIDDEN, "total", "print", "print", "Basic", "main.rig:20", "", "", 0, false, "",
         "'total' at main.rig:20 would then name Basic's 'print'"},
        {LSP_REFUSE_HIDDEN, "total", "x", "x", "", "main.rig:20", "", "", 0, false, "",
         "'total' at main.rig:20 would then name 'x'"},
        {LSP_REFUSE_HIDDEN, "mylib", "libc", "", "", "main.rig:2", "", "", 0, false, "",
         "'mylib' at main.rig:2 would then name the C runtime, as #foreign libc always does"},
        {LSP_REFUSE_HIDES, "speed", "total", "total", "", "main.rig:20", "main.rig:17", "", 0, false, "",
         "'total' at main.rig:20 would then name the renamed 'speed', not the 'total' declared at main.rig:17"},
        {LSP_REFUSE_HIDES, "ship", "print", "print", "Basic", "main.rig:39", "", "", 0, false, "",
         "'print' at main.rig:39 would then name the renamed 'ship', not Basic's 'print'"},
        {LSP_REFUSE_HIDES, "ship", "x", "", "", "main.rig:3", "", "", 0, false, "",
         "'x' at main.rig:3 would then name the renamed 'ship'"},
        {LSP_REFUSE_HIDES, "ship", "x", "x", "", "main.rig:3", "", "", 0, false, "",
         "'x' at main.rig:3 would then name the renamed 'ship', not 'x'"},
        {LSP_REFUSE_BOTH, "x", "y", "y", "b", "main.rig:3", "", "", 0, false, "a",
         "'x' at main.rig:3 would then be both a's and b's 'y'"},
        {LSP_REFUSE_BOTH, "x", "x", "x", "A", "main.rig:3", "main.rig:1", "", 0, false, "B",
         "'x' at main.rig:3 would then be both B's and A's 'x'"},
        {LSP_REFUSE_CHECKS_OFF, "size", "", "", "", "", "", "", 0, false, "",
         "rename reads the last checks, and checking is off"},
        {LSP_REFUSE_NO_ANSWER, "size", "", "", "", "", "", "a.rig", 0, false, "",
         "rename can't know a.rig's program's uses of 'size': its last check didn't answer"},
        {LSP_REFUSE_NOT_LOADED, "size", "", "", "", "", "", "a.rig", 0, false, "",
         "rename can't know a.rig's program's uses of 'size': it couldn't be loaded"},
        {LSP_REFUSE_TIMED_OUT, "size", "", "", "", "", "", "shared.rig", 10000, false, "",
         "rename waited 10 s for the checks of shared.rig's programs; try again once they've ended"},
        {LSP_REFUSE_TIMED_OUT, "size", "", "", "", "", "", "main.rig", 210, false, "",
         "rename waited 0.21 s for the checks of main.rig's programs; try again once they've ended"},
        {LSP_REFUSE_CHANGED, "size", "", "", "", "", "", "a.rig", 0, false, "",
         "a.rig changed while rename waited for its checks; try again"},
        {LSP_REFUSE_MOVED, "size", "", "", "", "a.rig:2", "", "", 0, false, "",
         "'size' at a.rig:2 isn't where the last check saw it; try again after the next check"},
        {LSP_REFUSE_UNREADABLE, "size", "", "", "", "", "", "old/main.rig", 0, false, "",
         "rename can't read old/main.rig, which may write 'size'"},
    };
    bool seen[LSP_REFUSE_UNREADABLE + 1] = {};
    for (const Message &m : messages) {
        Lsp_Refusal r = {m.kind,          str(m.name),  str(m.new_name),    str(m.other_name),
                         str(m.owner),    str(m.where), str(m.other_where), str(m.path),
                         m.milliseconds,  m.enum_member, str(m.renamed_owner), 0, false};
        CHECK_STR(lsp_rename_message(&a, &r), m.text);
        seen[m.kind] = true;
    }
    // A walk that stopped at its most files, or its most directories.
    Lsp_Refusal many = {};
    many.kind = LSP_REFUSE_TOO_MANY_FILES;
    many.name = str("size");
    many.path = str("C:/work/game");
    many.most = 10000;
    CHECK_STR(lsp_rename_message(&a, &many), "rename can't read every .rig file of C:/work/game (more than 10000)");
    many.directories = true;
    CHECK_STR(lsp_rename_message(&a, &many),
              "rename can't read every .rig file of C:/work/game (more than 10000 directories)");
    seen[LSP_REFUSE_TOO_MANY_FILES] = true;
    for (s32 k = 0; k <= LSP_REFUSE_UNREADABLE; k++) {
        if (!seen[k]) test_fail(__FILE__, __LINE__, RENAME_KINDS[k]);
    }
    arena_free(&a);
}

TEST(lsp_rename_json) {
    Arena a = arena_make();
    Array<Lsp_File_Edits> files = {};
    Lsp_File_Edits first = {str("file:///a.rig"), 7, true, {}};
    array_add(&first.edits, Lsp_Text_Edit{{1, 18}, {1, 22}});
    array_add(&first.edits, Lsp_Text_Edit{{1, 25}, {1, 29}});
    Lsp_File_Edits second = {str("file:///b.rig"), 0, false, {}};
    array_add(&second.edits, Lsp_Text_Edit{{0, 0}, {0, 4}});
    array_add(&files, first);
    array_add(&files, second);
    const char *r1 = "{\"start\":{\"line\":1,\"character\":18},\"end\":{\"line\":1,\"character\":22}}";
    const char *r2 = "{\"start\":{\"line\":1,\"character\":25},\"end\":{\"line\":1,\"character\":29}}";
    const char *r3 = "{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":4}}";
    String expected = string_printf(&a,
                                    "{\"documentChanges\":["
                                    "{\"textDocument\":{\"uri\":\"file:///a.rig\",\"version\":7},\"edits\":["
                                    "{\"range\":%s,\"newText\":\"extent\"},{\"range\":%s,\"newText\":\"extent\"}]},"
                                    "{\"textDocument\":{\"uri\":\"file:///b.rig\",\"version\":null},\"edits\":["
                                    "{\"range\":%s,\"newText\":\"extent\"}]}]}",
                                    r1, r2, r3);
    Json_Writer w = {};
    lsp_write_workspace_edit(&w, files, str("extent"), true);
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));
    expected = string_printf(&a,
                             "{\"changes\":{\"file:///a.rig\":["
                             "{\"range\":%s,\"newText\":\"extent\"},{\"range\":%s,\"newText\":\"extent\"}],"
                             "\"file:///b.rig\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                             r1, r2, r3);
    lsp_write_workspace_edit(&w, files, str("extent"), false);
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));
    // No files: the old name itself, an empty edit.
    lsp_write_workspace_edit(&w, {}, str("size"), false);
    CHECK_STR(json_take(&a, &w), "{\"changes\":{}}");
    lsp_write_workspace_edit(&w, {}, str("size"), true);
    CHECK_STR(json_take(&a, &w), "{\"documentChanges\":[]}");

    lsp_write_prepare_rename(&w, {1, 0}, {1, 4}, str("size"));
    CHECK_STR(json_take(&a, &w),
              "{\"range\":{\"start\":{\"line\":1,\"character\":0},\"end\":{\"line\":1,\"character\":4}},"
              "\"placeholder\":\"size\"}");
    array_free(&first.edits);
    array_free(&second.edits);
    array_free(&files);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// The requests, through the server (lsp.cpp's lsp_rename, the waiting ones),
// with test_lsp_checks.cpp's stand-in child in mode index answering the
// indexes this process checks

// The server's program: main.rig loads world.rig, which declares size, and
// uses it. RENAME_SERVER_EDITED is main.rig with another use of size and a
// use of z, which nothing declares: an error, which its check publishes.
static const char *const RENAME_SERVER_MAIN = "#load \"world.rig\";\nmain :: () { x := size; }\n";
static const char *const RENAME_SERVER_EDITED = "#load \"world.rig\";\nmain :: () { x := size; y := size + z; }\n";
static const char *const RENAME_SERVER_WORLD = "size :: 4;\n";

// Writes the stand-in's NAME.json: the index of the program whose main file
// is the folder's NAME.rig, checked in this process, that file's text
// `text`, an overlay when it isn't RENAME_SERVER_MAIN, the disk's.
static void rename_server_index_of(Checks_Test *t, const char *name, const char *text) {
    String path = path_join(&t->arena, t->folder, string_printf(&t->arena, "%s.rig", name));
    bool disk = strcmp(text, RENAME_SERVER_MAIN) == 0;
    Json *j = lsp_check_index_of(&t->arena, path, PROGRAM_MODE_PROGRAM, nullptr, disk ? String{} : path,
                                 disk ? String{} : str(text));
    Json_Writer w = {};
    json_write_json(&w, j);
    checks_write_index(t, name, json_take(&t->arena, &w));
}

// Writes the stand-in's main.json: the index of main.rig's program, main.rig's
// text `main` (rename_server_index_of).
static void rename_server_index(Checks_Test *t, const char *main) {
    rename_server_index_of(t, "main", main);
}

// Begins a test of the server on that program, its child the stand-in in
// mode index, each check taking `ms` milliseconds, main.json the index of
// the disk's texts; initializes it with `options` and runs it until its
// first check has ended.
static void rename_server_begin(Checks_Test *t, const char *name, const char *ms, const char *options) {
    checks_begin(t, name, "index", nullptr, ms);
    programs_write(&t->arena, t->folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t->arena, t->folder, "world.rig", RENAME_SERVER_WORLD);
    rename_server_index(t, RENAME_SERVER_MAIN);
    checks_initialize(t, options);
    programs_run(t->server);
}

// A textDocument/rename, `id`, at the editor's (line, character) of the file
// at `path`, to `new_name`.
static String rename_request(Arena *a, s64 id, String path, s64 line, s64 character, const char *new_name) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"textDocument/rename\",\"params\":{"
                         "\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"position\":{\"line\":%lld,\"character\":%lld},"
                         "\"newName\":\"%s\"}}",
                         (long long)id, STR_ARG(lsp_uri_from_path(a, path)), (long long)line, (long long)character,
                         new_name);
}

// A textDocument/prepareRename, `id`, at the editor's (line, character) of
// the file at `path`.
static String rename_prepare_request(Arena *a, s64 id, String path, s64 line, s64 character) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"textDocument/prepareRename\",\"params\":{"
                         "\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"position\":{\"line\":%lld,\"character\":%lld}}}",
                         (long long)id, STR_ARG(lsp_uri_from_path(a, path)), (long long)line, (long long)character);
}

// The refusal of request `id`, `message`, as the server writes it, its line
// break included.
static const char *rename_refused(Checks_Test *t, s64 id, const char *message) {
    return string_cstr(&t->arena, string_printf(&t->arena,
                                                "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"error\":{\"code\":-32803,"
                                                "\"message\":\"" STR_FMT "\"}}\n",
                                                (long long)id, STR_ARG(checks_json_text(&t->arena, str(message)))));
}

// The answer to request `id` renaming size to extent in RENAME_SERVER_EDITED
// and world.rig, its line break included.
static const char *rename_edited_answer(Checks_Test *t, s64 id) {
    String edits = string_printf(&t->arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"},{\"range\":%s,"
                                 "\"newText\":\"extent\"}],\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t->arena, t->main)), nav_range(&t->arena, 1, 18, 1, 22),
                                 nav_range(&t->arena, 1, 29, 1, 33), STR_ARG(lsp_uri_from_path(&t->arena, t->world)),
                                 nav_range(&t->arena, 0, 0, 0, 4));
    return nav_answer(t, id, edits);
}

// Opens main.rig with its file's text, writes main.json for the edit to
// come, and edits it to RENAME_SERVER_EDITED, as version 2, handled at
// once; then a rename of size, at main.rig's (1,18), request 3, handled at
// once too: what was written before it is dropped.
static void rename_server_edit_and_ask(Checks_Test *t) {
    s64 now = lsp_milliseconds();
    lsp_handle(t->server, programs_document(&t->arena, "didOpen", t->main, RENAME_SERVER_MAIN), now);
    rename_server_index(t, RENAME_SERVER_EDITED);
    lsp_handle(t->server, checks_change(&t->arena, t->main, 2, RENAME_SERVER_EDITED), now);
    checks_bodies(t);
    lsp_handle(t->server, rename_request(&t->arena, 3, t->main, 1, 18, "extent"), now);
}

TEST(lsp_rename_waits_for_the_check) {
    // An edit to main.rig asks for its program's check, after the pause:
    // a rename asked at once waits for it, writing nothing meanwhile, and
    // is answered once that check has ended, after its publish, from its
    // index, which holds the edit's second use of size.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_waits_for_the_check", "300", "");
    CHECK_EQ(t.seen.count, 1);
    rename_server_edit_and_ask(&t);
    CHECK_STR(checks_bodies(&t), "");
    CHECK_EQ(t.server->waiting.count, 1);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_EQ(t.server->waiting.count, 0);
    String bodies = checks_bodies(&t);
    s64 publish = index_of(bodies, "\"method\":\"textDocument/publishDiagnostics\"");
    s64 answer = index_of(bodies, rename_edited_answer(&t, 3));
    CHECK(publish >= 0);
    CHECK(answer > publish);
    checks_end(&t);
}

TEST(lsp_rename_waits_for_the_scan) {
    // A rename asked as the server starts, before its scan is in, when no
    // program is known yet: it waits, writing nothing, for the scan and
    // the first check it brings, and is answered from that check's index.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_waits_for_the_scan", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    rename_server_index(&t, RENAME_SERVER_MAIN);
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_initialize(&t.arena, t.uri, "{\"checkDelay\":10}"), now);
    lsp_handle(t.server, str(PROGRAMS_INITIALIZED), now);
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    CHECK_EQ(t.server->waiting.count, 1);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    CHECK_EQ(t.server->waiting.count, 0);
    String edits = string_printf(&t.arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.main)), nav_range(&t.arena, 1, 18, 1, 22),
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.world)), nav_range(&t.arena, 0, 0, 0, 4));
    CHECK(contains(checks_bodies(&t), nav_answer(&t, 3, edits)));
    checks_end(&t);
}

TEST(lsp_rename_waits_and_is_cancelled) {
    // A rename that waits, cancelled: answered so at once, and nothing more
    // once the check it waited for ends. Another id cancels nothing, the
    // string "3" and the number 4 alike, while it waits.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_waits_and_is_cancelled", "300", "");
    rename_server_edit_and_ask(&t);
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"method\":\"$/cancelRequest\",\"params\":{\"id\":\"3\"}}")), "");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"method\":\"$/cancelRequest\",\"params\":{\"id\":4}}")), "");
    CHECK_EQ(t.server->waiting.count, 1);
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"method\":\"$/cancelRequest\",\"params\":{\"id\":3}}")),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32800,\"message\":\"the rename was cancelled\"}}\n");
    CHECK_EQ(t.server->waiting.count, 0);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK(!contains(checks_bodies(&t), "\"id\":3"));
    checks_end(&t);
}

TEST(lsp_rename_waits_past_its_deadline) {
    // main.rig and other.rig, two programs, both read world.rig, one checked
    // at a time, each check stopped at checkTimeout, 0.4 s, long before the
    // stand-in's 5 s, so the first checks give no index either. checkDelay
    // then 200 ms, which doesn't hold back the checks a rename asks for. A
    // rename of size at its declaration asks for both checks again, and
    // waits checkDelay and checkTimeout past its coming, 0.6 s: then the
    // second check, which ends some 0.8 s past it, still runs, and nothing
    // but that deadline wakes the server, which refuses it, saying how long
    // it waited. A checkDelay changed meanwhile changes neither the wait nor
    // what the refusal says of it.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_waits_past_its_deadline", "index", nullptr, "5000", 1);
    programs_write(&t.arena, t.folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "other.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    checks_initialize(&t, "\"checkTimeout\":0.4");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    lsp_handle(t.server, programs_configuration(&t.arena, "{\"checkDelay\":200}"), lsp_milliseconds());
    lsp_handle(t.server, rename_request(&t.arena, 3, t.world, 0, 0, "extent"), lsp_milliseconds());
    CHECK_EQ(t.server->waiting.count, 1);
    lsp_handle(t.server, programs_configuration(&t.arena, "{\"checkDelay\":500}"), lsp_milliseconds());
    checks_bodies(&t);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(checks_bodies(&t),
              rename_refused(&t, 3,
                             "rename waited 0.6 s for the checks of world.rig's programs; try again once they've "
                             "ended"));
    checks_end(&t);
}

TEST(lsp_rename_waits_without_a_deadline) {
    // checkTimeout 0, no limit: the rename waits past checkDelay, 10 ms, for
    // as long as the check it waits for takes, and is answered once it ends.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_waits_without_a_deadline", "300", "\"checkTimeout\":0");
    rename_server_edit_and_ask(&t);
    CHECK_EQ(t.server->waiting.count, 1);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_EQ(t.server->waiting.count, 0);
    CHECK(contains(checks_bodies(&t), rename_edited_answer(&t, 3)));
    checks_end(&t);
}

TEST(lsp_rename_waits_for_the_declarations_programs) {
    // main.rig and other.rig, two programs, both read world.rig; with check
    // onSave, other.rig edited, not saved. A rename of size at its use in
    // main.rig, whose program is fresh, waits for other.rig's too, which
    // reads size's file: it asks for its check, then renames the uses of
    // both programs, other.rig's two in the edit's text.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_waits_for_the_declarations_programs", "index", nullptr, "300");
    programs_write(&t.arena, t.folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "other.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    rename_server_index_of(&t, "main", RENAME_SERVER_MAIN);
    rename_server_index_of(&t, "other", RENAME_SERVER_MAIN);
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String other = path_join(&t.arena, t.folder, str("other.rig"));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", other, RENAME_SERVER_MAIN), now);
    rename_server_index_of(&t, "other", RENAME_SERVER_EDITED);
    lsp_handle(t.server, checks_change(&t.arena, other, 2, RENAME_SERVER_EDITED), now);
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    CHECK_EQ(t.server->waiting.count, 1);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    CHECK_EQ(t.server->waiting.count, 0);
    String edits = string_printf(&t.arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"},{\"range\":%s,"
                                 "\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.main)), nav_range(&t.arena, 1, 18, 1, 22),
                                 STR_ARG(lsp_uri_from_path(&t.arena, other)), nav_range(&t.arena, 1, 18, 1, 22),
                                 nav_range(&t.arena, 1, 29, 1, 33), STR_ARG(lsp_uri_from_path(&t.arena, t.world)),
                                 nav_range(&t.arena, 0, 0, 0, 4));
    CHECK(contains(checks_bodies(&t), nav_answer(&t, 3, edits)));
    checks_end(&t);
}

TEST(lsp_rename_waits_for_an_edited_files_programs) {
    // main.rig declares size, b.rig doesn't, and both load world.rig, whose
    // f returns size: b.rig's program, whose check finds no size there,
    // doesn't know main.rig's. With check onSave, b.rig edited, not saved,
    // to declare a size of its own. A rename of main.rig's size, which edits
    // world.rig's use, waits for b.rig's program too, which reads that
    // file: it asks for its check, whose index links that use to b.rig's
    // size, and refuses, naming b.rig's program.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_waits_for_an_edited_files_programs", "index", nullptr, "300");
    const char *main_text = "#load \"world.rig\";\nsize :: 1;\nmain :: () { x := f(); }\n";
    const char *b_text = "#load \"world.rig\";\nmain :: () { x := f(); }\n";
    const char *b_edited = "#load \"world.rig\";\nsize :: 2;\nmain :: () { x := f(); }\n";
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "b.rig", b_text);
    programs_write(&t.arena, t.folder, "world.rig", "f :: () -> int { return size; }\n");
    rename_server_index_of(&t, "main", main_text);
    rename_server_index_of(&t, "b", b_text);
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String b = path_join(&t.arena, t.folder, str("b.rig"));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", b, b_text), now);
    rename_server_index_of(&t, "b", b_edited);
    lsp_handle(t.server, checks_change(&t.arena, b, 2, b_edited), now);
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 0, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    CHECK_EQ(t.server->waiting.count, 1);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    CHECK_EQ(t.server->waiting.count, 0);
    CHECK(contains(checks_bodies(&t),
                   rename_refused(&t, 3, "'size' at world.rig:1 names another declaration in b.rig's program")));
    checks_end(&t);
}

TEST(lsp_rename_waits_for_a_rescan) {
    // The first scan in, the exclude setting leaving sub/ out; then sub/
    // added as a workspace folder, which holds other.rig, a program that
    // loads world.rig and uses size. A rename of size asked at once, while
    // that scan runs, before the server knows other.rig's program reads
    // world.rig, waits, writing nothing, for the scan and the check it
    // brings, and then edits other.rig's use too.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_waits_for_a_rescan", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    programs_write(&t.arena, t.folder, "sub/other.rig", "#load \"../world.rig\";\nmain :: () { y := size; }\n");
    String other = programs_path(&t.arena, t.folder, "sub/other.rig");
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, other, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "other", json_take(&t.arena, &w));
    rename_server_index(&t, RENAME_SERVER_MAIN);
    checks_initialize(&t, "\"exclude\":[\"sub/**\"]");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    CHECK_EQ(checks_program(&t, other), -1);
    String sub = lsp_uri_from_path(&t.arena, path_join(&t.arena, t.folder, str("sub")));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server,
               string_printf(&t.arena,
                             "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWorkspaceFolders\","
                             "\"params\":{\"event\":{\"removed\":[],\"added\":[{\"uri\":\"" STR_FMT
                             "\",\"name\":\"sub\"}]}}}",
                             STR_ARG(sub)),
               now);
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    CHECK_EQ(t.server->waiting.count, 1);
    programs_run(t.server);
    CHECK(checks_program(&t, other) >= 0);
    CHECK_EQ(t.server->waiting.count, 0);
    String edits = string_printf(&t.arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.main)), nav_range(&t.arena, 1, 18, 1, 22),
                                 STR_ARG(lsp_uri_from_path(&t.arena, other)), nav_range(&t.arena, 1, 18, 1, 22),
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.world)), nav_range(&t.arena, 0, 0, 0, 4));
    CHECK(contains(checks_bodies(&t), nav_answer(&t, 3, edits)));
    checks_end(&t);
}

TEST(lsp_rename_moved) {
    // main.json's reference to size in main.rig one byte longer than the
    // name, its files' hashes kept, so the program is still fresh: that
    // place isn't the old name, whole, in the text now, so a rename of size,
    // asked at its declaration, refuses, rather than edit it.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_moved", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, t.main, PROGRAM_MODE_PROGRAM));
    String index = json_take(&t.arena, &w);
    s64 references = index_of(index, "\"references\":[");
    s64 at = references >= 0 ? index_of(string_slice(index, references, index.count - references), "[0,37,4,") : -1;
    CHECK(at >= 0);
    if (at >= 0) {
        at += references;
        index = string_printf(&t.arena, "%.*s[0,37,5,%.*s", (int)at, (const char *)index.data,
                              (int)(index.count - at - 8), (const char *)index.data + at + 8);
    }
    checks_write_index(&t, "main", index);
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' at main.rig:2 isn't where the last check saw it; try again after the next "
                                    "check"));
    checks_end(&t);
}

TEST(lsp_rename_document_changed) {
    // main.rig edited again while the rename waits: what the editor meant
    // may be elsewhere now, though the edit's check, whose index holds its
    // text, would answer it.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_document_changed", "300", "");
    rename_server_edit_and_ask(&t);
    rename_server_index(&t, RENAME_SERVER_MAIN);
    programs_post(t.server, checks_change(&t.arena, t.main, 3, RENAME_SERVER_MAIN));
    programs_run(t.server);
    CHECK(contains(checks_bodies(&t),
                   rename_refused(&t, 3, "main.rig changed while rename waited for its checks; try again")));
    CHECK_EQ(t.server->waiting.count, 0);
    checks_end(&t);
}

TEST(lsp_rename_checking_off) {
    // With check off, an unsaved edit, which no check will read: refused at
    // once.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_checking_off", "0", "\"check\":\"off\"");
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, RENAME_SERVER_MAIN), now);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, RENAME_SERVER_EDITED), now);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 1, 18, "extent")),
              rename_refused(&t, 3, "rename reads the last checks, and checking is off"));
    CHECK_EQ(t.server->waiting.count, 0);
    checks_end(&t);
}

TEST(lsp_rename_checking_turned_off) {
    // Checked, then check turned off, with nothing edited: the last check
    // still holds the texts now, so the rename is answered from it at once.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_checking_turned_off", "0", "");
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_configuration(&t.arena, "{\"check\":\"off\"}"), lsp_milliseconds());
    String edits = string_printf(&t.arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.main)), nav_range(&t.arena, 1, 18, 1, 22),
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.world)), nav_range(&t.arena, 0, 0, 0, 4));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 1, 18, "extent")), nav_answer(&t, 3, edits));
    CHECK_EQ(t.server->waiting.count, 0);
    checks_end(&t);
}

TEST(lsp_rename_no_answer) {
    // With check onSave, an unsaved edit: the rename asks for main.rig's
    // program's check, which gives no index (main.json isn't JSON), so the
    // program keeps its older index, of another text: refused.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_no_answer", "0", "\"check\":\"onSave\"");
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, RENAME_SERVER_MAIN), now);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, RENAME_SERVER_EDITED), now);
    checks_write_index(&t, "main", str("not JSON"));
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK(contains(checks_bodies(&t),
                   rename_refused(&t, 3,
                                  "rename can't know main.rig's program's uses of 'size': its last check didn't "
                                  "answer")));
    checks_end(&t);
}

TEST(lsp_rename_not_loaded) {
    // As lsp_rename_no_answer, but the asked check answers with an index of
    // a program that couldn't be loaded (a rig.lock it can't read), which
    // no check of this text will mend: refused, saying so.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_not_loaded", "0", "\"check\":\"onSave\"");
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, RENAME_SERVER_MAIN), now);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, RENAME_SERVER_EDITED), now);
    checks_write_index(&t, "main",
                       string_printf(&t.arena, "{\"loaded\":false,\"files\":[" STR_FMT "],\"diagnostics\":[]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, RENAME_SERVER_EDITED))));
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK(contains(checks_bodies(&t),
                   rename_refused(&t, 3,
                                  "rename can't know main.rig's program's uses of 'size': it couldn't be "
                                  "loaded")));
    checks_end(&t);
}

TEST(lsp_rename_another_file_changed) {
    // With check onSave, an unsaved edit: the rename asks for main.rig's
    // program's check, which answers, but world.rig is edited, not saved,
    // while it runs, so the index it gives holds world.rig's older text:
    // refused, naming world.rig, as the request's own document would be.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_another_file_changed", "300", "\"check\":\"onSave\"");
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, RENAME_SERVER_MAIN), now);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, RENAME_SERVER_EDITED), now);
    rename_server_index(&t, RENAME_SERVER_EDITED);
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 3, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, RENAME_SERVER_WORLD));
    programs_post(t.server, checks_change(&t.arena, t.world, 2, "size :: 5;\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);
    CHECK(contains(checks_bodies(&t),
                   rename_refused(&t, 3, "world.rig changed while rename waited for its checks; try again")));
    CHECK_EQ(t.server->waiting.count, 0);
    checks_end(&t);
}

TEST(lsp_rename_shutdown_answers_the_waiting) {
    // shutdown while a rename waits: the rename is answered as cancelled,
    // then shutdown.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_shutdown_answers_the_waiting", "300", "");
    rename_server_edit_and_ask(&t);
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(t.server), 0);
    CHECK_STR(checks_bodies(&t),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32800,\"message\":\"the rename was cancelled\"}}\n"
              "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n");
    checks_test_free(&t);
}

TEST(lsp_rename_several_wait) {
    // Four renames wait for the edit's check: 3 and 5 of main.rig's size, 4
    // at its declaration in world.rig, open, and 6 of main.rig's size too.
    // Cancelling 5 answers it alone, the others kept. world.rig edited, its
    // text kept, refuses 4 at once, though 3, before it, still waits; 3's
    // edits and then 6's come once the check has ended, after its publish.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_several_wait", "300", "");
    rename_server_edit_and_ask(&t);
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.world, RENAME_SERVER_WORLD), now);
    checks_bodies(&t);
    lsp_handle(t.server, rename_request(&t.arena, 4, t.world, 0, 0, "extent"), now);
    lsp_handle(t.server, rename_request(&t.arena, 5, t.main, 1, 18, "extent"), now);
    lsp_handle(t.server, rename_request(&t.arena, 6, t.main, 1, 18, "extent"), now);
    CHECK_STR(checks_bodies(&t), "");
    CHECK_EQ(t.server->waiting.count, 4);
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"method\":\"$/cancelRequest\",\"params\":{\"id\":5}}")),
              "{\"jsonrpc\":\"2.0\",\"id\":5,\"error\":{\"code\":-32800,\"message\":\"the rename was cancelled\"}}\n");
    CHECK_EQ(t.server->waiting.count, 3);
    programs_post(t.server, checks_change(&t.arena, t.world, 2, RENAME_SERVER_WORLD));
    programs_run(t.server);
    CHECK_EQ(t.server->waiting.count, 0);
    String bodies = checks_bodies(&t);
    s64 changed = index_of(bodies, rename_refused(&t, 4, "world.rig changed while rename waited for its checks; try "
                                                         "again"));
    s64 publish = index_of(bodies, "\"method\":\"textDocument/publishDiagnostics\"");
    s64 first = index_of(bodies, rename_edited_answer(&t, 3));
    s64 last = index_of(bodies, rename_edited_answer(&t, 6));
    CHECK(changed >= 0);
    CHECK(publish > changed);
    CHECK(first > publish);
    CHECK(last > first);
    CHECK(!contains(bodies, "\"id\":5"));
    checks_end(&t);

    // shutdown while two wait: each answered as cancelled, in the order they
    // came, then shutdown.
    Checks_Test u;
    rename_server_begin(&u, "lsp_rename_several_wait_shutdown", "300", "");
    rename_server_edit_and_ask(&u);
    lsp_handle(u.server, rename_request(&u.arena, 4, u.main, 1, 18, "extent"), lsp_milliseconds());
    CHECK_EQ(u.server->waiting.count, 2);
    programs_post(u.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(u.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(u.server), 0);
    CHECK_STR(checks_bodies(&u),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32800,\"message\":\"the rename was cancelled\"}}\n"
              "{\"jsonrpc\":\"2.0\",\"id\":4,\"error\":{\"code\":-32800,\"message\":\"the rename was cancelled\"}}\n"
              "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n");
    checks_test_free(&u);
}

TEST(lsp_rename_params) {
    // A rename with no new name, or a prepareRename with no position, is
    // refused as such; a new name that isn't one, at once, before any wait;
    // one on a name the index links to nothing is answered null.
    Checks_Test t;
    rename_server_begin(&t, "lsp_rename_params", "0", "");
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String no_name = string_printf(&t.arena,
                                   "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"textDocument/rename\",\"params\":"
                                   "{\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"position\":{\"line\":1,"
                                   "\"character\":18}}}",
                                   STR_ARG(uri));
    CHECK_STR(nav_ask(&t, no_name),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32602,\"message\":\"textDocument/rename's params "
              "need a textDocument with a uri, a position and a newName\"}}\n");
    String no_position = string_printf(&t.arena,
                                       "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"textDocument/prepareRename\","
                                       "\"params\":{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                                       STR_ARG(uri));
    CHECK_STR(nav_ask(&t, no_position),
              "{\"jsonrpc\":\"2.0\",\"id\":4,\"error\":{\"code\":-32602,\"message\":\"textDocument/prepareRename's "
              "params need a textDocument with a uri and a position\"}}\n");
    // An edit's check on its way, which a refused name doesn't wait for.
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, RENAME_SERVER_MAIN), lsp_milliseconds());
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, RENAME_SERVER_EDITED), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 5, t.main, 1, 18, "int")), rename_refused(&t, 5, "'int' is predeclared"));
    CHECK_EQ(t.server->waiting.count, 0);
    // Settled, the program checked again with the edit's text: the rename's
    // edits, at once.
    rename_server_index(&t, RENAME_SERVER_EDITED);
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 6, t.main, 1, 18, "extent")), rename_edited_answer(&t, 6));
    // z, which the index links to nothing, isn't predeclared and is in no
    // #if branch: nothing to rename, so null, and null to prepareRename.
    CHECK_STR(nav_ask(&t, rename_prepare_request(&t.arena, 7, t.main, 1, 36)),
              "{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":null}\n");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 8, t.main, 1, 36, "w")),
              "{\"jsonrpc\":\"2.0\",\"id\":8,\"result\":null}\n");
    checks_end(&t);
}

// ---------------------------------------------------------------------------
// The project's files no check read (lsp.cpp's lsp_rename_unread): a walk
// of the declaration's project, for a declaration whose name can mean it
// in every project file

// Starts the server of a test begun in mode index (checks_begin) on the
// stand-in's program of main.rig and world.rig, their texts `main` and
// `world`, its index main.rig's program's, checked in this process from
// the disk: initializes it with `options` and runs it until its checks
// have ended.
static void rename_unread_start(Checks_Test *t, const char *main, const char *world, const char *options) {
    programs_write(&t->arena, t->folder, "main.rig", main);
    programs_write(&t->arena, t->folder, "world.rig", world);
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t->arena, t->main, PROGRAM_MODE_PROGRAM));
    checks_write_index(t, "main", json_take(&t->arena, &w));
    checks_initialize(t, options);
    programs_run(t->server);
}

// Begins a test of the server (rename_unread_start) on `main` and `world`,
// with `options`; then writes `files`, pairs of a relative path and its
// text, once the scan is in: the workspace holds none of them, so no
// program does.
static void rename_unread_begin_with(Checks_Test *t, const char *name, const char *main, const char *world,
                                     const char *options, const char *const *files, s64 count) {
    checks_begin(t, name, "index", nullptr, "0");
    rename_unread_start(t, main, world, options);
    programs_write_all(&t->arena, t->folder, files, count);
}

// rename_unread_begin_with on RENAME_SERVER_MAIN and RENAME_SERVER_WORLD,
// with no options.
static void rename_unread_begin(Checks_Test *t, const char *name, const char *const *files, s64 count) {
    rename_unread_begin_with(t, name, RENAME_SERVER_MAIN, RENAME_SERVER_WORLD, "", files, count);
}

// The answer to request `id` renaming size to `new_name` in RENAME_SERVER_MAIN
// and world.rig, its line break included.
static const char *rename_main_answer(Checks_Test *t, s64 id, const char *new_name) {
    String edits = string_printf(&t->arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"%s\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"%s\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t->arena, t->main)), nav_range(&t->arena, 1, 18, 1, 22),
                                 new_name, STR_ARG(lsp_uri_from_path(&t->arena, t->world)),
                                 nav_range(&t->arena, 0, 0, 0, 4), new_name);
    return nav_answer(t, id, edits);
}

TEST(lsp_rename_unread_file) {
    // main.rig's index lists main.rig and world.rig; old.rig writes size in
    // a comment alone, which is no use of it, and stale.rig, made after the
    // scan, which no program holds, uses it: a rename of size refuses,
    // naming that use, and so does a prepareRename. With stale.rig gone
    // from the disk, the rename's edits.
    Checks_Test t;
    const char *const files[] = {"old.rig", "// size\n", "stale.rig", "size + 1\n"};
    rename_unread_begin(&t, "lsp_rename_unread_file", files, 4);
    const char *refused = "'size' is also written at stale.rig:1, in a file no program here reads";
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 1, 18, "extent")), rename_refused(&t, 3, refused));
    CHECK_STR(nav_ask(&t, rename_prepare_request(&t.arena, 4, t.world, 0, 0)), rename_refused(&t, 4, refused));
    CHECK(os_remove_tree(path_join(&t.arena, t.folder, str("stale.rig"))));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 5, t.main, 1, 18, "extent")), rename_main_answer(&t, 5, "extent"));
    checks_end(&t);
}

TEST(lsp_rename_unread_other_program) {
    // other.rig, a program of its own that declares a size of its own and
    // uses it, whose check has given no index (as before its first check
    // answers), so no index lists it: it doesn't read world.rig, so its
    // size can't be the one renamed, and the rename's edits come, as they
    // do once its check has answered.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_other_program", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    programs_write(&t.arena, t.folder, "other.rig", "size :: 7;\nmain :: () { y := size; }\n");
    rename_server_index(&t, RENAME_SERVER_MAIN);
    checks_write_index(&t, "other", str("not JSON"));
    checks_initialize(&t, "");
    programs_run(t.server);
    s64 other = checks_program(&t, path_join(&t.arena, t.folder, str("other.rig")));
    CHECK(other >= 0);
    const Program_Answer *answer = lsp_program_answer(t.server, other);
    CHECK(!answer || !answer->index);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 1, 18, "extent")), rename_main_answer(&t, 3, "extent"));
    checks_end(&t);
}

TEST(lsp_rename_unread_alone_program) {
    // tests/old.rig, which the exclude setting leaves out, loads world.rig
    // and uses size; opened, it's a program of its own, checked alone,
    // whose check has given no index: its files are its main file alone,
    // not what it loads, so nothing says it doesn't read world.rig, and
    // its use refuses.
    Checks_Test t;
    const char *old_text = "#load \"../world.rig\";\nf :: () -> int { return size; }\n";
    const char *const files[] = {"tests/old.rig", old_text};
    rename_unread_begin_with(&t, "lsp_rename_unread_alone_program", RENAME_SERVER_MAIN, RENAME_SERVER_WORLD,
                             "\"exclude\":[\"tests/**\"]", files, 2);
    checks_write_index(&t, "old", str("not JSON"));
    String old = programs_path(&t.arena, t.folder, "tests/old.rig");
    programs_post(t.server, programs_document(&t.arena, "didOpen", old, old_text));
    programs_run(t.server);
    s64 alone = checks_program(&t, old);
    CHECK(alone >= 0);
    const Program_Answer *answer = lsp_program_answer(t.server, alone);
    CHECK(!answer || !answer->index);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at tests/old.rig:2, in a file the exclude setting leaves "
                                    "out"));
    checks_end(&t);

    // other.rig, a program of the scan's, loads world.rig through
    // tests/helper.rig, which the exclude setting leaves out, so the scan
    // can't follow it there: its check has given no index, and its use of
    // size refuses too.
    Checks_Test u;
    checks_begin(&u, "lsp_rename_unread_through_excluded", "index", nullptr, "0");
    programs_write(&u.arena, u.folder, "other.rig", "#load \"tests/helper.rig\";\nmain :: () { y := size; }\n");
    programs_write(&u.arena, u.folder, "tests/helper.rig", "#load \"../world.rig\";\n");
    checks_write_index(&u, "other", str("not JSON"));
    rename_unread_start(&u, RENAME_SERVER_MAIN, RENAME_SERVER_WORLD, "\"exclude\":[\"tests/**\"]");
    CHECK(checks_program(&u, path_join(&u.arena, u.folder, str("other.rig"))) >= 0);
    CHECK_STR(nav_ask(&u, rename_request(&u.arena, 3, u.world, 0, 0, "extent")),
              rename_refused(&u, 3, "'size' is also written at other.rig:2, in a file no program here reads"));
    checks_end(&u);
}

TEST(lsp_rename_unread_first_use) {
    // z.rig and a/x.rig, which no program holds, both use size, a/x.rig on
    // lines 1 and 3, as does limit on line 1: the refusal names the first
    // use in the first file by key, a/x.rig, and the old name's before the
    // new one's, though the walk finds z.rig first (a directory's own files
    // before its subdirectories').
    Checks_Test t;
    const char *const files[] = {"z.rig", "z :: size;\n", "a/x.rig", "limit :: size;\nx :: 1;\ny :: size;\n"};
    rename_unread_begin(&t, "lsp_rename_unread_first_use", files, 4);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "limit")),
              rename_refused(&t, 3, "'size' is also written at a/x.rig:1, in a file no program here reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_unchecked_file) {
    // main.rig loads linux.rig in an #if branch it doesn't take, so its
    // index lists linux.rig among its unchecked files, not its files:
    // linux.rig's use of size refuses as one in such a branch would. Both
    // main.rig's program and other.rig's, which doesn't read world.rig and
    // whose check has given no index, hold linux.rig: it's still read, a
    // file of a program that reads world.rig.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_unchecked_file", "index", nullptr, "0");
    const char *main = "#load \"world.rig\";\n#if false { #load \"linux.rig\"; }\nmain :: () { x := size; }\n";
    programs_write(&t.arena, t.folder, "main.rig", main);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    programs_write(&t.arena, t.folder, "linux.rig", "area :: size * size;\n");
    programs_write(&t.arena, t.folder, "other.rig", "#load \"linux.rig\";\nmain :: () {}\n");
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, t.main, PROGRAM_MODE_PROGRAM));
    String index = json_take(&t.arena, &w);
    CHECK(contains(index, "\"unchecked_files\":[{\"path\":"));
    checks_write_index(&t, "main", index);
    checks_write_index(&t, "other", str("not JSON"));
    checks_initialize(&t, "");
    programs_run(t.server);
    s64 other = checks_program(&t, path_join(&t.arena, t.folder, str("other.rig")));
    CHECK(other >= 0);
    const Program_Answer *answer = lsp_program_answer(t.server, other);
    CHECK(!answer || !answer->index);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 2, 18, "extent")),
              rename_refused(&t, 3, "'size' is also written at linux.rig:1, in an #if branch not checked here"));
    checks_end(&t);
}

TEST(lsp_rename_unread_unchecked_listed) {
    // As lsp_rename_unread_unchecked_file, but other.rig declares a size of
    // its own and its check answers, so its index lists linux.rig, and the
    // scan knows its closure: no rule of a program that reads world.rig
    // reads linux.rig still, so its use of size refuses as before.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_unchecked_listed", "index", nullptr, "0");
    const char *main = "#load \"world.rig\";\n#if false { #load \"linux.rig\"; }\nmain :: () { x := size; }\n";
    programs_write(&t.arena, t.folder, "main.rig", main);
    programs_write(&t.arena, t.folder, "world.rig", RENAME_SERVER_WORLD);
    programs_write(&t.arena, t.folder, "linux.rig", "f :: () -> int { return size; }\n");
    programs_write(&t.arena, t.folder, "other.rig", "#load \"linux.rig\";\nsize :: 9;\nmain :: () { y := f(); }\n");
    String other = path_join(&t.arena, t.folder, str("other.rig"));
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, t.main, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "main", json_take(&t.arena, &w));
    Json_Writer v = {};
    json_write_json(&v, lsp_check_index_of(&t.arena, other, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "other", json_take(&t.arena, &v));
    checks_initialize(&t, "");
    programs_run(t.server);
    s64 id = checks_program(&t, other);
    CHECK(id >= 0);
    const Program_Answer *answer = lsp_program_answer(t.server, id);
    CHECK(answer && answer->index &&
          lsp_index_file(answer->index, os_fold_case(&t.arena, path_join(&t.arena, t.folder, str("linux.rig")))) >= 0);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 2, 18, "extent")),
              rename_refused(&t, 3, "'size' is also written at linux.rig:1, in an #if branch not checked here"));
    checks_end(&t);
}

TEST(lsp_rename_unread_new_name) {
    // old.rig, which no program here reads, writes limit: a rename of size
    // to limit refuses, naming it, as one to a name old.rig doesn't write
    // doesn't.
    Checks_Test t;
    const char *const files[] = {"old.rig", "limit := 2;\n"};
    rename_unread_begin(&t, "lsp_rename_unread_new_name", files, 2);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 1, 18, "limit")),
              rename_refused(&t, 3, "'limit' is also written at old.rig:1, in a file no program here reads"));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 4, t.main, 1, 18, "extent")), rename_main_answer(&t, 4, "extent"));
    checks_end(&t);
}

TEST(lsp_rename_unread_new_name_after_scope) {
    // world.rig declares limit too, and old.rig, which no program here
    // reads, writes it: a rename of size to limit refuses as declared in
    // its scope, which comes first. With older.rig writing size, the old
    // name's use there refuses before any clash of the new name.
    Checks_Test t;
    const char *const files[] = {"old.rig", "y :: limit;\n"};
    rename_unread_begin_with(&t, "lsp_rename_unread_new_name_after_scope", RENAME_SERVER_MAIN,
                             "size :: 4;\nlimit :: 9;\n", "", files, 2);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "limit")),
              rename_refused(&t, 3, "'limit' is already declared in this scope, at world.rig:2"));
    programs_write(&t.arena, t.folder, "older.rig", "z :: size;\n");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 4, t.world, 0, 0, "limit")),
              rename_refused(&t, 4, "'size' is also written at older.rig:1, in a file no program here reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_new_name_after_if) {
    // main.rig writes limit in an #if branch it doesn't take, and old.rig,
    // which no program here reads, writes it too: a rename of size to
    // limit refuses naming the branch's, which comes first.
    Checks_Test t;
    const char *main = "#load \"world.rig\";\nmain :: () { x := size; }\n"
                       "#if false { f :: () -> int { return limit; } }\n";
    const char *const files[] = {"old.rig", "y :: limit;\n"};
    rename_unread_begin_with(&t, "lsp_rename_unread_new_name_after_if", main, RENAME_SERVER_WORLD, "", files, 2);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "limit")),
              rename_refused(&t, 3, "'limit' is also written at main.rig:3, in an #if branch not checked here"));
    checks_end(&t);
}

TEST(lsp_rename_unread_after_old_name_if) {
    // main.rig writes size in an #if branch it doesn't take, and old.rig,
    // which no program here reads, writes it too: the rename refuses
    // naming the branch's, the old name's findings coming before the walk.
    Checks_Test t;
    const char *main = "#load \"world.rig\";\nmain :: () { x := size; }\n"
                       "#if false { f :: () -> int { return size; } }\n";
    const char *const files[] = {"old.rig", "y :: size;\n"};
    rename_unread_begin_with(&t, "lsp_rename_unread_after_old_name_if", main, RENAME_SERVER_WORLD, "", files, 2);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at main.rig:3, in an #if branch not checked here"));
    checks_end(&t);
}

TEST(lsp_rename_unread_new_name_before_hidden) {
    // main.rig declares a local limit before its use of size, which a
    // rename of size to limit would make name the local: refused so. With
    // old.rig, which no program here reads, writing limit, its use refuses
    // first.
    Checks_Test t;
    const char *main = "#load \"world.rig\";\nmain :: () { limit := 1; x := size; }\n";
    rename_unread_begin_with(&t, "lsp_rename_unread_new_name_before_hidden", main, RENAME_SERVER_WORLD, "", nullptr, 0);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "limit")),
              rename_refused(&t, 3, "'size' at main.rig:2 would then name the 'limit' declared at main.rig:2"));
    programs_write(&t.arena, t.folder, "old.rig", "y :: limit;\n");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 4, t.world, 0, 0, "limit")),
              rename_refused(&t, 4, "'limit' is also written at old.rig:1, in a file no program here reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_excluded) {
    // The exclude setting's bare tests, which leaves out the directory and
    // so every file in it: tests/old.rig's use of size refuses as one in a
    // file it leaves out. And one that only an #if branch not taken loads,
    // excluded too, refuses as one in such a branch.
    Checks_Test t;
    const char *const files[] = {"tests/old.rig", "y :: size;\n"};
    rename_unread_begin_with(&t, "lsp_rename_unread_excluded", RENAME_SERVER_MAIN, RENAME_SERVER_WORLD,
                             "\"exclude\":[\"tests\"]", files, 2);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at tests/old.rig:1, in a file the exclude setting leaves "
                                    "out"));
    checks_end(&t);

    Checks_Test u;
    const char *main = "#load \"world.rig\";\n#if false { #load \"tests/linux.rig\"; }\nmain :: () { x := size; }\n";
    checks_begin(&u, "lsp_rename_unread_excluded_if", "index", nullptr, "0");
    programs_write(&u.arena, u.folder, "tests/linux.rig", "area :: size;\n");
    rename_unread_start(&u, main, RENAME_SERVER_WORLD, "\"exclude\":[\"tests/**\"]");
    CHECK_STR(nav_ask(&u, rename_request(&u.arena, 3, u.world, 0, 0, "extent")),
              rename_refused(&u, 3, "'size' is also written at tests/linux.rig:1, in an #if branch not checked "
                                    "here"));
    checks_end(&u);
}

TEST(lsp_rename_unread_nested_folders) {
    // Two workspace folders, the test's and its sub/, the exclude setting
    // leaving sub/ out of the first: sub/x.rig, made after the scan, is
    // one the second folder's scan would take, so its use of size refuses
    // as one in a file no program reads, not one the setting leaves out.
    Checks_Test t;
    const char *const files[] = {"sub/notes.txt", ""};
    rename_unread_begin_with(&t, "lsp_rename_unread_nested_folders", RENAME_SERVER_MAIN, RENAME_SERVER_WORLD,
                             "\"exclude\":[\"sub/**\"]", files, 2);
    String sub = lsp_uri_from_path(&t.arena, path_join(&t.arena, t.folder, str("sub")));
    programs_post(t.server, string_printf(&t.arena,
                                          "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWorkspaceFolders\","
                                          "\"params\":{\"event\":{\"removed\":[],\"added\":[{\"uri\":\"" STR_FMT
                                          "\",\"name\":\"sub\"}]}}}",
                                          STR_ARG(sub)));
    programs_run(t.server);
    CHECK_EQ(t.server->folders.count, 2);
    programs_write(&t.arena, t.folder, "sub/x.rig", "y :: size;\n");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at sub/x.rig:1, in a file no program here reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_open_document) {
    // main.rig loads linux.rig in an #if branch it doesn't take; on the
    // disk linux.rig doesn't use size, but its open document does: the
    // rename refuses, naming that use. Then the other way round: the disk
    // uses it, the document no longer does, and the rename's edits come.
    Checks_Test t;
    const char *main = "#load \"world.rig\";\n#if false { #load \"linux.rig\"; }\nmain :: () { x := size; }\n";
    checks_begin(&t, "lsp_rename_unread_open_document", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "linux.rig", "area :: 4;\n");
    rename_unread_start(&t, main, RENAME_SERVER_WORLD, "");
    String linux = path_join(&t.arena, t.folder, str("linux.rig"));
    programs_post(t.server, programs_document(&t.arena, "didOpen", linux, "area :: size;\n"));
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at linux.rig:1, in an #if branch not checked here"));
    programs_write(&t.arena, t.folder, "linux.rig", "area :: size;\n");
    programs_post(t.server, checks_change(&t.arena, linux, 2, "area :: 4;\n"));
    programs_run(t.server);
    String edits = string_printf(&t.arena,
                                 "{\"changes\":{\"" STR_FMT "\":[{\"range\":%s,\"newText\":\"extent\"}],\"" STR_FMT
                                 "\":[{\"range\":%s,\"newText\":\"extent\"}]}}",
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.main)), nav_range(&t.arena, 2, 18, 2, 22),
                                 STR_ARG(lsp_uri_from_path(&t.arena, t.world)), nav_range(&t.arena, 0, 0, 0, 4));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 4, t.world, 0, 0, "extent")), nav_answer(&t, 4, edits));
    checks_end(&t);
}

// Size declared in src/shared.rig, which the folder's main.rig loads, and
// old/x.rig, made after the scan, using it, a rig.lock at the folder's root
// with `lock`: a rename of size refuses, naming old/x.rig's use.
static void rename_unread_project(const char *name, bool lock) {
    Checks_Test t;
    checks_begin(&t, name, "index", nullptr, "0");
    if (lock) programs_write(&t.arena, t.folder, "rig.lock", "rig.lock 1\n");
    programs_write(&t.arena, t.folder, "main.rig", "#load \"src/shared.rig\";\nmain :: () { x := size; }\n");
    programs_write(&t.arena, t.folder, "src/shared.rig", RENAME_SERVER_WORLD);
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, t.main, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "main", json_take(&t.arena, &w));
    checks_initialize(&t, "");
    programs_run(t.server);
    programs_write(&t.arena, t.folder, "old/x.rig", "y :: size;\n");
    String shared = path_join(&t.arena, t.folder, str("src/shared.rig"));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, shared, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at old/x.rig:1, in a file no program here reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_project_directory) {
    // With a rig.lock at the folder's root, the walk is of the project,
    // from the lock's directory, not from src/, src/shared.rig's own;
    // with none, of main.rig's project, its own directory, which the
    // compiler takes the project from, not of src/shared.rig's.
    rename_unread_project("lsp_rename_unread_project_directory", true);
    rename_unread_project("lsp_rename_unread_no_lock", false);
}

TEST(lsp_rename_unread_project_found) {
    // A rig.lock at the folder's root and the exclude setting leaving lib/
    // out, so neither lib/app.rig, opened, a program checked alone, nor
    // lib/shared.rig, which it loads and which declares size, is scanned:
    // their project is found from the disk, the lock's directory, so
    // old/x.rig, made after the scan, is read, and its use of size
    // refuses.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_project_found", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "rig.lock", "rig.lock 1\n");
    const char *app_text = "#load \"shared.rig\";\nmain :: () { x := size; }\n";
    programs_write(&t.arena, t.folder, "lib/app.rig", app_text);
    programs_write(&t.arena, t.folder, "lib/shared.rig", RENAME_SERVER_WORLD);
    String app = programs_path(&t.arena, t.folder, "lib/app.rig");
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, app, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "app", json_take(&t.arena, &w));
    checks_initialize(&t, "\"exclude\":[\"lib/**\"]");
    programs_run(t.server);
    programs_post(t.server, programs_document(&t.arena, "didOpen", app, app_text));
    programs_run(t.server);
    programs_write(&t.arena, t.folder, "old/x.rig", "y :: size;\n");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, app, 1, 18, "extent")),
              rename_refused(&t, 3, "'size' is also written at old/x.rig:1, in a file no program here reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_outside_folders) {
    // A rig.lock at the test's root, the workspace folder its app/: the
    // walk of the project reaches old.rig, under no workspace folder, made
    // after the scan, whose use of size refuses as one in a file no
    // program reads, named by its absolute path.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_outside_folders", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "rig.lock", "rig.lock 1\n");
    programs_write(&t.arena, t.folder, "app/main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "app/world.rig", RENAME_SERVER_WORLD);
    String app_main = programs_path(&t.arena, t.folder, "app/main.rig");
    String app_world = programs_path(&t.arena, t.folder, "app/world.rig");
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, app_main, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "main", json_take(&t.arena, &w));
    t.uri = lsp_uri_from_path(&t.arena, programs_path(&t.arena, t.folder, "app"));
    checks_initialize(&t, "");
    programs_run(t.server);
    String old = programs_path(&t.arena, t.folder, "old.rig");
    programs_write(&t.arena, t.folder, "old.rig", "y :: size;\n");
    String refused = string_printf(&t.arena, "'size' is also written at " STR_FMT ":1, in a file no program here reads",
                                   STR_ARG(old));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, app_world, 0, 0, "extent")),
              rename_refused(&t, 3, string_cstr(&t.arena, refused)));
    checks_end(&t);
}

TEST(lsp_rename_unread_dot_directory) {
    // .github/scripts/x.rig, opened, declares size: the scan leaves a dot
    // directory out, so it's a program checked alone, and with no lock its
    // project is its own directory, which the walk starts at. There
    // y.rig, made after the scan, uses size: the exclude setting, which is
    // empty, doesn't leave it out, so it refuses as a file no program
    // reads.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_dot_directory", "index", nullptr, "0");
    const char *x_text = "size :: 4;\nmain :: () { y := size; }\n";
    programs_write(&t.arena, t.folder, ".github/scripts/x.rig", x_text);
    String x = programs_path(&t.arena, t.folder, ".github/scripts/x.rig");
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, x, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "x", json_take(&t.arena, &w));
    rename_unread_start(&t, RENAME_SERVER_MAIN, RENAME_SERVER_WORLD, "");
    programs_post(t.server, programs_document(&t.arena, "didOpen", x, x_text));
    programs_run(t.server);
    programs_write(&t.arena, t.folder, ".github/scripts/y.rig", "z :: size;\n");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, x, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at .github/scripts/y.rig:1, in a file no program here "
                                    "reads"));
    checks_end(&t);
}

TEST(lsp_rename_unread_unreadable) {
    // old.rig, which no program holds, can't be read (on Windows another
    // program holds it open sharing nothing, on Linux it has no
    // permissions, unless the test runs as root, whom a mode doesn't
    // stop): it may use size, so the rename refuses, naming it. Readable
    // again, its edits come.
    Checks_Test t;
    const char *const files[] = {"old.rig", "y :: 1;\n"};
    rename_unread_begin(&t, "lsp_rename_unread_unreadable", files, 2);
    String old = programs_path(&t.arena, t.folder, "old.rig");
#ifdef _WIN32
    HANDLE holder =
        CreateFileW(to_wide(&t.arena, old), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(holder != INVALID_HANDLE_VALUE);
    bool refused = holder != INVALID_HANDLE_VALUE;
#else
    CHECK(chmod(string_cstr(&t.arena, old), 0) == 0);
    bool refused = geteuid() != 0;
#endif
    if (refused) {
        CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.main, 1, 18, "extent")),
                  rename_refused(&t, 3, "rename can't read old.rig, which may write 'size'"));
    }
#ifdef _WIN32
    if (holder != INVALID_HANDLE_VALUE) CloseHandle(holder);
#else
    CHECK(chmod(string_cstr(&t.arena, old), 0644) == 0);
#endif
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 4, t.main, 1, 18, "extent")), rename_main_answer(&t, 4, "extent"));
    checks_end(&t);
}

TEST(lsp_rename_unread_unreadable_outside_folders) {
    // lsp_rename_unread_outside_folders' project, old.rig, under no
    // workspace folder, there but unreadable (as in
    // lsp_rename_unread_unreadable): the rename refuses, naming it by its
    // absolute path, which outlives the walk that found it.
    Checks_Test t;
    checks_begin(&t, "lsp_rename_unread_unreadable_outside_folders", "index", nullptr, "0");
    programs_write(&t.arena, t.folder, "rig.lock", "rig.lock 1\n");
    programs_write(&t.arena, t.folder, "app/main.rig", RENAME_SERVER_MAIN);
    programs_write(&t.arena, t.folder, "app/world.rig", RENAME_SERVER_WORLD);
    String app_main = programs_path(&t.arena, t.folder, "app/main.rig");
    String app_world = programs_path(&t.arena, t.folder, "app/world.rig");
    Json_Writer w = {};
    json_write_json(&w, lsp_check_index_of(&t.arena, app_main, PROGRAM_MODE_PROGRAM));
    checks_write_index(&t, "main", json_take(&t.arena, &w));
    t.uri = lsp_uri_from_path(&t.arena, programs_path(&t.arena, t.folder, "app"));
    checks_initialize(&t, "");
    programs_run(t.server);
    String old = programs_path(&t.arena, t.folder, "old.rig");
    programs_write(&t.arena, t.folder, "old.rig", "y :: 1;\n");
#ifdef _WIN32
    HANDLE holder =
        CreateFileW(to_wide(&t.arena, old), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(holder != INVALID_HANDLE_VALUE);
    bool refused = holder != INVALID_HANDLE_VALUE;
#else
    CHECK(chmod(string_cstr(&t.arena, old), 0) == 0);
    bool refused = geteuid() != 0;
#endif
    if (refused) {
        String message =
            string_printf(&t.arena, "rename can't read " STR_FMT ", which may write 'size'", STR_ARG(old));
        CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, app_world, 0, 0, "extent")),
                  rename_refused(&t, 3, string_cstr(&t.arena, message)));
    }
#ifdef _WIN32
    if (holder != INVALID_HANDLE_VALUE) CloseHandle(holder);
#else
    CHECK(chmod(string_cstr(&t.arena, old), 0644) == 0);
#endif
    checks_end(&t);
}

TEST(lsp_rename_unread_too_many) {
    // A project with more .rig files than the workspace's max_files, or more
    // directories than the rename's walk lists: the rename and the
    // prepareRename refuse, saying which.
    Checks_Test t;
    const char *const files[] = {"a.rig", "", "sub/deeper/b.rig", ""};
    rename_unread_begin(&t, "lsp_rename_unread_too_many", files, 4);
    t.server->workspace.max_files = 3;
    String files_refused = string_printf(&t.arena, "rename can't read every .rig file of " STR_FMT " (more than 3)",
                                         STR_ARG(t.folder));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, string_cstr(&t.arena, files_refused)));
    CHECK_STR(nav_ask(&t, rename_prepare_request(&t.arena, 4, t.world, 0, 0)),
              rename_refused(&t, 4, string_cstr(&t.arena, files_refused)));
    t.server->workspace.max_files = SCAN_MAX_FILES;
    t.server->rename_max_directories = 2;
    String directories_refused = string_printf(
        &t.arena, "rename can't read every .rig file of " STR_FMT " (more than 2 directories)", STR_ARG(t.folder));
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 5, t.world, 0, 0, "extent")),
              rename_refused(&t, 5, string_cstr(&t.arena, directories_refused)));
    t.server->rename_max_directories = 3;
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 6, t.world, 0, 0, "extent")), rename_main_answer(&t, 6, "extent"));
    checks_end(&t);
}

TEST(lsp_rename_unread_excluded_directories) {
    // The directories the exclude setting leaves out, sub/ and below, are
    // walked but counted apart from the rest, each count against the most
    // the rename's walk lists: at two, three directories in all,
    // sub/deeper/b.rig is still read, and its use of size refuses; another
    // excluded directory, sub/deeper/deepest/, is past the excluded ones'
    // count. Without it, two more directories that count, other/ and
    // other/more/, are past the rest's.
    Checks_Test t;
    const char *const files[] = {"a.rig", "", "sub/deeper/b.rig", "y :: size;\n"};
    rename_unread_begin_with(&t, "lsp_rename_unread_excluded_directories", RENAME_SERVER_MAIN, RENAME_SERVER_WORLD,
                             "\"exclude\":[\"sub\"]", files, 4);
    t.server->rename_max_directories = 2;
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 3, t.world, 0, 0, "extent")),
              rename_refused(&t, 3, "'size' is also written at sub/deeper/b.rig:1, in a file the exclude setting "
                                    "leaves out"));
    String refused = string_printf(&t.arena, "rename can't read every .rig file of " STR_FMT " (more than 2 directories)",
                                   STR_ARG(t.folder));
    programs_write(&t.arena, t.folder, "sub/deeper/deepest/c.rig", "");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 4, t.world, 0, 0, "extent")),
              rename_refused(&t, 4, string_cstr(&t.arena, refused)));
    CHECK(os_remove_tree(programs_path(&t.arena, t.folder, "sub/deeper/deepest")));
    programs_write(&t.arena, t.folder, "other/more/c.rig", "");
    CHECK_STR(nav_ask(&t, rename_request(&t.arena, 5, t.world, 0, 0, "extent")),
              rename_refused(&t, 5, string_cstr(&t.arena, refused)));
    checks_end(&t);
}
