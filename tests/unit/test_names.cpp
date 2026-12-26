// test_names.cpp: what every written name means, for editors (issue #309):
// the names index (names.h). The runner's names tests (tests/names) pin
// what the index links in whole programs; these pin its parts.

#include "test.h"

// The comment of the declaration that starts at `at` in `text`: its text,
// and its range in that text.
struct Comment_Case {
    const char *text;
    Position at;
    const char *comment;  // names_comment's
    s64 from, to;         // names_comment_range's; -1 for none
};

static const Comment_Case COMMENT_CASES[] = {
    {"// One.\n// Two.\nf :: () {}\n", {0, 3, 1}, "One.\nTwo.", 0, 15},
    {"// Apart.\n\ng :: () {}\n", {0, 3, 1}, "", -1, -1},
    {"x := 1; // after code\nh :: () {}\n", {0, 2, 1}, "", -1, -1},
    {"h :: () {}\n    //   Indented.\n    k :: 1;\n", {0, 3, 5}, "  Indented.", 15, 29},
    {"// T.\nT :: struct { a: int; b: int; }\n", {0, 2, 23}, "", -1, -1},
    {"// One.\r\n// Two.\r\nf :: () {}\r\n", {0, 3, 1}, "One.\nTwo.", 0, 16},
    {"\xEF\xBB\xBF// One.\r\n//\r\n// Two.\r\nf :: () {}\r\n", {0, 4, 1}, "One.\n\nTwo.", 3, 23},
    {"\xEF\xBB\xBF// One.\nf :: () {}\n", {0, 2, 1}, "One.", 3, 10},
    {"//\n// Two.\nf :: () {}\n", {0, 3, 1}, "Two.", 0, 10},
    {"f :: () {}\n", {0, 1, 1}, "", -1, -1},
    {"f :: () {}\n", {0, 0, 0}, "", -1, -1},
};

TEST(names_comment_range_matches_text) {
    // A declaration's comment is the run of // lines right above its line,
    // each without its // and one space after it: none across a blank line,
    // none under a line of code, and none for a declaration that doesn't
    // start its line; a \r\n's \r is no part of it, and line 1 starts after
    // a UTF-8 byte-order mark, which a run of comments may start at.
    // names_comment_text of names_comment_range's range is names_comment,
    // which a language server's hover shows; the range runs from the first
    // line's // to the last line's end, before its line break.
    Arena a = arena_make();
    for (const Comment_Case &c : COMMENT_CASES) {
        Diagnostics d = {};
        diag_add_file(&d, str("test.rig"), str(c.text));
        Names n = {};
        n.d = &d;
        s64 from = -1, to = -1;
        bool found = names_comment_range(&n, c.at, &from, &to);
        CHECK_EQ(found, c.from >= 0);
        if (found) {
            CHECK_EQ(from, c.from);
            CHECK_EQ(to, c.to);
            CHECK_STR(names_comment_text(&a, str(c.text), from, to), c.comment);
        }
        CHECK_STR(names_comment(&a, str(c.text), c.at), c.comment);
        names_free(&n);
        diag_free(&d);
    }
    arena_free(&a);
}

// A program, its checked tree and its names index (indexed).
struct Indexed {
    Token_List *list;
    Ast_File *file;
    Names n;
};

// `text`, as test.rig, checked alone (no Preload) in editor mode, its
// messages `said` (none by default), and its index built, its invariants
// holding (names_check). In the arena; indexed_free frees the rest.
static void indexed(Arena *a, const char *text, Indexed *x, const char *said = "") {
    x->list = src(text);
    x->file = parse(x->list->tokens, a, &x->list->diag);
    x->file->editor = true;
    check(x->file, a, &x->list->diag);
    CHECK_STR(messages(a, &x->list->diag), said);
    x->n = {};
    names_build(&x->n, x->file, &x->list->diag);
    String why = {};
    CHECK(names_check(&x->n, x->file, &why));
    CHECK_STR(why, "");
}

static void indexed_free(Indexed *x) {
    names_free(&x->n);
    check_kept_free(x->file);
    token_list_free(x->list);
}

// The names dump (names_dump) of `text` (indexed, its messages `said`). In
// the arena.
static String names_of(Arena *a, const char *text, const char *said = "") {
    Indexed x;
    indexed(a, text, &x, said);
    String dump = names_dump(a, &x.n, 0);
    indexed_free(&x);
    return dump;
}

// The procedure of x's program named `name`; null for none.
static Ast_Proc *proc_named(Indexed *x, const char *name) {
    for (s64 i = 0; i < x->file->procs.count; i++) {
        if (string_eq(x->file->procs[i]->name, str(name))) return x->file->procs[i];
    }
    return nullptr;
}

// The index of x's reference at line:col; -1 for none.
static s64 reference_at(Indexed *x, s32 line, s32 col) {
    for (s64 i = 0; i < x->n.references.count; i++) {
        Position at = x->n.references[i].at;
        if (at.line == line && at.col == col) return i;
    }
    return -1;
}

TEST(names_check_says_the_first_broken_invariant) {
    // Each invariant broken in turn, and mended: a node's range that ends
    // before it starts, or past its line's end, which would be on a later
    // line (the '\n' of its own is still its line's); a reference whose
    // text isn't its declaration's name, a whole identifier; one whose
    // declaration isn't the index's.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "main :: () {\n"
                "    x := 1;\n"
                "    y := x;\n"
                "}\n",
            &x);
    Ast_Proc *entry = proc_named(&x, "main");
    CHECK(entry && entry->body && entry->body->statements.count == 2);
    Ast *var = entry->body->statements[0];
    CHECK(var->kind == AST_VAR && var->start.line == 2 && var->start.col == 5);
    Position end = var->span_end;
    CHECK(end.line == 2 && end.col == 12);
    String why = {};
    var->span_end = {0, 2, 1};
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a,
                                 "test.rig:2:5: a node of kind %d has no range on its file's lines from its start: "
                                 "2:5-2:1",
                                 (int)AST_VAR)));
    var->span_end = {0, 2, 13};
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a,
                                 "test.rig:2:5: a node of kind %d has no range on its file's lines from its start: "
                                 "2:5-2:13",
                                 (int)AST_VAR)));
    var->span_end = end;
    why = {};
    CHECK(names_check(&x.n, x.file, &why));
    CHECK_STR(why, "");

    s64 r = reference_at(&x, 3, 10);
    CHECK(r >= 0);
    Name_Reference kept = x.n.references[r];
    x.n.references[r].length = 2;
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, "test.rig:3:10: the reference's text isn't its declaration's name, 'x'");
    x.n.references[r] = kept;
    s32 y = names_declaration_at(&x.n, {0, 3, 5});
    CHECK(y >= 0);
    x.n.references[r].declaration = y;
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, "test.rig:3:10: the reference's text isn't its declaration's name, 'y'");
    x.n.references[r].declaration = (s32)x.n.declarations.count;
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, "test.rig:3:10: the reference names no declaration of the index");
    x.n.references[r] = kept;
    why = {};
    CHECK(names_check(&x.n, x.file, &why));
    indexed_free(&x);

    // A reference's text must be its declaration's whole name: the x of xy
    // is no x.
    indexed(&a, "main :: () { x := 1; xy := 2; z := xy; }\n", &x);
    r = reference_at(&x, 1, 36);
    CHECK(r >= 0);
    kept = x.n.references[r];
    s32 declared_x = names_declaration_at(&x.n, {0, 1, 14});
    CHECK(declared_x >= 0);
    x.n.references[r].length = 1;
    x.n.references[r].declaration = declared_x;
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, "test.rig:1:36: the reference's text isn't its declaration's name, 'x'");
    x.n.references[r] = kept;
    why = {};
    CHECK(names_check(&x.n, x.file, &why));
    indexed_free(&x);
    arena_free(&a);
}

TEST(the_declaration_at_a_place) {
    // names_declaration_at: a reference's place gives its declaration; a
    // declaration's own name, itself; any other place, -1: a keyword, the
    // 'for' an implicit it is declared at among them.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "main :: () {\n"
                "    x := 1;\n"
                "    y := x;\n"
                "    for 0..2 { z := it; }\n"
                "}\n",
            &x);
    s32 d = names_declaration_at(&x.n, {0, 3, 10});
    CHECK(d >= 0);
    Name_Declaration *declared = &x.n.declarations[d];
    CHECK(declared->name.line == 2 && declared->name.col == 5 && declared->length == 1);
    CHECK(declared->kind == NAME_LOCAL && declared->decl->kind == AST_VAR);
    CHECK(names_declaration_at(&x.n, {0, 2, 5}) == d);
    s32 entry = names_declaration_at(&x.n, {0, 1, 1});
    CHECK(entry >= 0 && x.n.declarations[entry].kind == NAME_PROCEDURE && x.n.declarations[entry].length == 4);
    s32 it = names_declaration_at(&x.n, {0, 4, 21});
    CHECK(it >= 0 && x.n.declarations[it].name.line == 4 && x.n.declarations[it].name.col == 5);
    CHECK(x.n.declarations[it].length == 2);
    CHECK(names_declaration_at(&x.n, {0, 4, 5}) == -1);
    CHECK(names_declaration_at(&x.n, {0, 1, 6}) == -1);
    CHECK(names_declaration_at(&x.n, {0, 3, 7}) == -1);
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_written_type_keeps_the_type_it_resolved_to) {
    // Ast_Type.resolved, for an editor: each written type's, and each part's
    // of it (*V's V), the type the checker resolved it to; a result's type
    // for lowering, its Ast.type, is the same.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "V :: struct { x: int; }\n"
                "f :: (p: *V, a: [3]int) -> V { return p.*; }\n"
                "main :: () {}\n",
            &x);
    Ast_Proc *f = proc_named(&x, "f");
    CHECK(f && f->params.count == 2 && f->results.count == 1);
    Ast_Type *pointer = f->params[0]->type_expr;
    CHECK(pointer->kind == AST_TYPE_POINTER && pointer->resolved && pointer->resolved->kind == TYPE_POINTER);
    Type *v = pointer->resolved->pointee;
    CHECK(v && v->kind == TYPE_STRUCT && v->decl && string_eq(v->decl->name, str("V")));
    CHECK(pointer->pointee->resolved == v);
    Ast_Type *array = f->params[1]->type_expr;
    CHECK(array->resolved && array->resolved->kind == TYPE_ARRAY && array->resolved->count == 3);
    CHECK(array->resolved->element == &type_int && array->element->resolved == &type_int);
    Ast_Type *result = f->results[0];
    CHECK(result->resolved == v && result->type == v);
    indexed_free(&x);
    arena_free(&a);
}

TEST(an_alias_before_a_member_links_to_the_alias) {
    // An enum's or a tagged union's member reached through an alias, a type
    // alias's M.B or a type parameter's T.A in an instance, links its
    // operand to the alias as written, the constant or the parameter, not
    // to the enum it stands for (Ast_Member.operand_alias). T, and m, are
    // linked first by reset's shadow, which needs no enum to know them; A
    // only by the instance, dependent.
    Arena a = arena_make();
    String dump = names_of(&a, "Mode :: enum { A; B; }\n"
                               "M :: Mode;\n"
                               "reset :: (m: *$T) { m.* = T.A; }\n"
                               "main :: () { x := M.B; y: Mode; reset(*y); }\n");
    CHECK_STR(dump, "1:1-1:5 Mode declares enum\n"
                    "1:16-1:17 A declares enum member\n"
                    "1:19-1:20 B declares enum member\n"
                    "2:1-2:2 M declares constant\n"
                    "2:6-2:10 Mode -> test.rig:1:1 enum\n"
                    "3:1-3:6 reset declares procedure\n"
                    "3:11-3:12 m declares parameter\n"
                    "3:16-3:17 T declares parameter\n"
                    "3:21-3:22 m -> test.rig:3:11 parameter\n"
                    "3:27-3:28 T -> test.rig:3:16 parameter\n"
                    "3:29-3:30 A -> test.rig:1:16 enum member dependent\n"
                    "4:1-4:5 main declares procedure\n"
                    "4:14-4:15 x declares local\n"
                    "4:19-4:20 M -> test.rig:2:1 constant\n"
                    "4:21-4:22 B -> test.rig:1:19 enum member\n"
                    "4:24-4:25 y declares local\n"
                    "4:27-4:31 Mode -> test.rig:1:1 enum\n"
                    "4:33-4:38 reset -> test.rig:3:1 procedure\n"
                    "4:40-4:41 y -> test.rig:4:24 local\n");
    arena_free(&a);
}

TEST(a_reference_names_the_generics_own_declaration) {
    // A reference through an instance's clone, a struct instance's field or
    // a type alias's Ast_Alias names the declaration written there: the
    // generic's own node, or the constant's, never the clone's or the
    // alias's (the dump can't tell: a clone has its generic's places).
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "Vec2 :: struct { x: int; }\n"
                "V :: Vec2;\n"
                "Pair :: struct (T: Type) { first: T; }\n"
                "make :: ($T: Type) -> T {\n"
                "    v: T;\n"
                "    return v;\n"
                "}\n"
                "main :: () {\n"
                "    x := make(int);\n"
                "    p: Pair(int);\n"
                "    p.first = 1;\n"
                "    w: V;\n"
                "}\n",
            &x);
    Ast_Proc *make = proc_named(&x, "make");
    CHECK(make && make->body && make->body->statements.count == 2);
    s32 v = names_declaration_at(&x.n, {0, 6, 12});
    CHECK(v >= 0 && x.n.declarations[v].decl == make->body->statements[0]);
    Ast *pair = nullptr, *alias = nullptr;
    for (s64 i = 0; i < x.file->globals.count; i++) {
        Ast *g = x.file->globals[i];
        if (g->kind == AST_STRUCT && string_eq(((Ast_Struct *)g)->name, str("Pair"))) pair = g;
        if (g->kind == AST_CONST && string_eq(((Ast_Const *)g)->name, str("V"))) alias = g;
    }
    CHECK(pair && ((Ast_Struct *)pair)->fields.count == 1 && alias);
    s32 first = names_declaration_at(&x.n, {0, 11, 7});
    CHECK(first >= 0 && x.n.declarations[first].decl == ((Ast_Struct *)pair)->fields[0]);
    s32 w = names_declaration_at(&x.n, {0, 12, 8});
    CHECK(w >= 0 && x.n.declarations[w].decl == alias);
    indexed_free(&x);
    arena_free(&a);
}

TEST(an_instance_argument_read_as_a_call_links_its_callee) {
    // size(3), a call the parser read as Ring's argument, a written type
    // (check_generic.cpp's instance_as_call): its name links to the
    // procedure, though the call is no constant.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "Ring :: struct (T: Type, N: int) { items: [N]T; }\n"
                "size :: (n: int) -> int { return n; }\n"
                "main :: () {\n"
                "    r: Ring(int, size(3));\n"
                "}\n",
            &x, "4:18: argument 2 of 'Ring' must be known while compiling, for 'N: int'\n");
    s64 r = reference_at(&x, 4, 18);
    CHECK(r >= 0 && x.n.references[r].length == 4);
    if (r >= 0) CHECK(x.n.declarations[x.n.references[r].declaration].decl == proc_named(&x, "size"));
    indexed_free(&x);
    // A using parameter's field there, a name or a call's, means the
    // parameter v, not written there: it links nothing.
    indexed(&a, "Ring :: struct (T: Type, N: int) { items: [N]T; }\n"
                "V :: struct { n: int; f: (int) -> int; }\n"
                "g :: (using v: V) {\n"
                "    a: Ring(int, n);\n"
                "    b: Ring(int, f(3));\n"
                "}\n"
                "main :: () {}\n",
            &x,
            "4:18: argument 2 of 'Ring' must be known while compiling, for 'N: int'\n"
            "5:18: argument 2 of 'Ring' must be known while compiling, for 'N: int'\n");
    CHECK(reference_at(&x, 4, 18) == -1 && reference_at(&x, 5, 18) == -1);
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_shadows_undecided_branches_keep_no_scopes) {
    // A generic's shadow checks each branch of an #if on T, which it can't
    // decide, in a scope of its own (checker.cpp's
    // check_undecided_branches), for its links: neither that scope nor one
    // inside it, the for's, is kept, as in an instance the branch is no
    // scope, and what it declares is in none.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "f :: (a: $T) -> int {\n"
                "    #if T == int { for 0..1 { k := it; } }\n"
                "    return LIMIT;\n"
                "}\n"
                "LIMIT :: 1;\n"
                "main :: () {}\n",
            &x);
    CHECK_STR(names_scopes_dump(&a, &x.n, 0),
              "1:21-4:2 in the top level: a from 1:21, T from 1:21\n"
              "6:12-6:14 in the top level: (none)\n");
    s64 k = names_declaration_at(&x.n, {0, 2, 31});
    CHECK(k >= 0 && x.n.declarations[k].scope == -1);
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_shadows_switch_keeps_the_loops_it) {
    // In a generic's shadow a value of type T has no type, but no error: a
    // switch on it declares no guessed `it` in its cases (checker.cpp's
    // check_switch), so the for's `it` there links to the for's, as in
    // every instance.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "count :: (items: []$T, key: T) -> int {\n"
                "    n := 0;\n"
                "    for items {\n"
                "        if key == { case 1; n += it; }\n"
                "    }\n"
                "    return n;\n"
                "}\n"
                "main :: () { xs := int.[1, 2]; c := count(xs, 1); }\n",
            &x);
    s64 r = reference_at(&x, 4, 34);
    CHECK(r >= 0);
    if (r >= 0) {
        Position declared = x.n.declarations[x.n.references[r].declaration].name;
        CHECK(declared.line == 3 && declared.col == 5);
    }
    indexed_free(&x);
    arena_free(&a);
}

TEST(an_arm_after_a_failed_condition_is_unchecked_from_its_condition) {
    // A condition that failed (its mistake said) takes no branch, and the
    // arms after it were never reached: each is unchecked from its
    // condition, which links nothing; the failed arm's branch, and a last
    // else, from its '{'. A body's #if, and a top-level one, decided as the
    // loader decides it (the program loaded, not only checked).
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "an_arm_after_a_failed_condition");
    const char *text = "OTHER :: 2;\n"
                       "#if NOPE == 1 { A :: 1; } else #if OTHER == 2 { B :: 2; } else { C :: 3; }\n"
                       "f :: () -> int {\n"
                       "    #if NOPE == 1 { return 1; } else #if OTHER == 2 { return 2; } else { return 3; }\n"
                       "    return 0;\n"
                       "}\n"
                       "main :: () { x := f(); }\n";
    String path = string_printf(&a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    Diagnostics d = {};
    Load_Options options = {};
    options.editor = true;
    Ast_File *file = load_program(&a, &d, path, str(text), &options);
    CHECK_STR(file->load_failure, "");
    check(file, &a, &d);
    CHECK_STR(messages(&a, &d), "2:5: unknown identifier 'NOPE'\n");
    Names n = {};
    names_build(&n, file, &d);
    String why = {};
    CHECK(names_check(&n, file, &why));
    CHECK_STR(why, "");
    // The unchecked ranges, in the index's order: the procedures' first,
    // then the top-level #ifs'.
    String found = string_printf(&a, "");
    for (s64 i = 0; i < n.unchecked.count; i++) {
        Name_Range r = n.unchecked[i];
        if (!string_eq(d.files[r.start.file].path, path)) continue;
        found = string_printf(&a, STR_FMT "%d:%d-%d:%d\n", STR_ARG(found), r.start.line, r.start.col, r.end.line,
                              r.end.col);
    }
    CHECK_STR(found, "4:19-4:32\n4:42-4:66\n4:72-4:85\n2:15-2:26\n2:36-2:58\n2:64-2:75\n");
    names_free(&n);
    check_kept_free(file);
    diag_free(&d);
    arena_free(&a);
}

TEST(an_instance_argument_read_as_a_call_links_its_arguments) {
    // The names written in a call read as Ring's argument, LIMIT in
    // size(LIMIT), and a call nested in it, twice(LIMIT), whose generic
    // callee bakes its argument (Ast_Call.baked, out of its args): each
    // links as written (check_generic.cpp's link_made_arguments).
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "Ring :: struct (T: Type, N: int) { items: [N]T; }\n"
                "size :: (n: int) -> int { return n; }\n"
                "twice :: ($N: int) -> int { return N * 2; }\n"
                "LIMIT :: 3;\n"
                "main :: () {\n"
                "    a: Ring(int, size(LIMIT));\n"
                "    b: Ring(int, size(twice(LIMIT)));\n"
                "}\n",
            &x,
            "6:18: argument 2 of 'Ring' must be known while compiling, for 'N: int'\n"
            "7:18: argument 2 of 'Ring' must be known while compiling, for 'N: int'\n");
    const char *dump = string_cstr(&a, names_dump(&a, &x.n, 0));
    CHECK(strstr(dump, "6:23-6:28 LIMIT -> test.rig:4:1 constant\n"));
    CHECK(strstr(dump, "7:23-7:28 twice -> test.rig:3:1 procedure\n"));
    CHECK(strstr(dump, "7:29-7:34 LIMIT -> test.rig:4:1 constant\n"));
    indexed_free(&x);
    arena_free(&a);
}

TEST(names_after_a_byte_order_mark) {
    // Line 1 starts after a UTF-8 byte-order mark: its names are at their
    // columns from there, the declarations and the references.
    Arena a = arena_make();
    String dump = names_of(&a, "\xEF\xBB\xBFX :: 1; main :: () { y := X; }\n");
    CHECK_STR(dump, "1:1-1:2 X declares constant\n"
                    "1:9-1:13 main declares procedure\n"
                    "1:22-1:23 y declares local\n"
                    "1:27-1:28 X -> test.rig:1:1 constant\n");
    arena_free(&a);
}

TEST(a_union_is_a_union) {
    // A plain union is a union, as a tagged one is.
    Arena a = arena_make();
    String dump = names_of(&a, "U :: union { a: int; b: float; }\n"
                               "main :: () { u: U; u.a = 1; }\n");
    CHECK_STR(dump, "1:1-1:2 U declares union\n"
                    "1:14-1:15 a declares field\n"
                    "1:22-1:23 b declares field\n"
                    "2:1-2:5 main declares procedure\n"
                    "2:14-2:15 u declares local\n"
                    "2:17-2:18 U -> test.rig:1:1 union\n"
                    "2:20-2:21 u -> test.rig:2:14 local\n"
                    "2:22-2:23 a -> test.rig:1:14 field\n");
    arena_free(&a);
}

TEST(a_long_name) {
    // A name longer than a declaration's key holds on the stack (names.cpp's
    // KEY_ROOM) is declared and referred to as any.
    Arena a = arena_make();
    char name[201];
    for (s64 i = 0; i < 200; i++) name[i] = (char)('a' + i % 26);
    name[200] = 0;
    String text = string_printf(&a, "%s :: 1;\nmain :: () { y := %s; }\n", name, name);
    String dump = names_of(&a, string_cstr(&a, text));
    CHECK_STR(dump, string_cstr(&a, string_printf(&a,
                                    "1:1-1:201 %s declares constant\n"
                                    "2:1-2:5 main declares procedure\n"
                                    "2:14-2:15 y declares local\n"
                                    "2:19-2:219 %s -> test.rig:1:1 constant\n",
                                    name, name)));
    arena_free(&a);
}

TEST(the_dump_names_a_file_elsewhere_as_given) {
    // A file not under the current directory is named in the dump as the
    // loader named it.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "X :: 1;\nmain :: () { y := X; }\n", &x);
    const char *elsewhere = HOST_IS_WINDOWS ? "Q:\\elsewhere\\test.rig" : "/elsewhere/test.rig";
    x.list->diag.files[0].path = str(elsewhere);
    String dump = names_dump(&a, &x.n, 0);
    CHECK_STR(dump, string_cstr(&a, string_printf(&a,
                                    "1:1-1:2 X declares constant\n"
                                    "2:1-2:5 main declares procedure\n"
                                    "2:14-2:15 y declares local\n"
                                    "2:19-2:20 X -> %s:1:1 constant\n",
                                    elsewhere)));
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_broken_declaration_keeps_its_kind) {
    // A declaration the parser gave up on (Ast_Proc.is_broken) declares
    // what the text after its name says: a struct, a union, an enum, a
    // procedure, a global.
    Arena a = arena_make();
    String dump = names_of(&a,
                           "Vec2 :: struct { x: float = 1; y: float; }\n"
                           "U :: union { a: int = 1; }\n"
                           "E :: enum { A: int; }\n"
                           "f :: (x: int {}\n"
                           "g : int = ;\n"
                           "main :: () { v: Vec2; u: U; f(1); g = 2; }\n",
                           "1:27: expected ';', found '='\n"
                           "2:21: expected ';', found '='\n"
                           "3:14: expected ';', found ':'\n"
                           "4:14: expected ')', found '{'\n"
                           "5:11: expected an expression, found ';'\n");
    CHECK_STR(dump, "1:1-1:5 Vec2 declares struct\n"
                    "2:1-2:2 U declares union\n"
                    "3:1-3:2 E declares enum\n"
                    "4:1-4:2 f declares procedure\n"
                    "5:1-5:2 g declares global\n"
                    "6:1-6:5 main declares procedure\n"
                    "6:14-6:15 v declares local\n"
                    "6:17-6:21 Vec2 -> test.rig:1:1 struct\n"
                    "6:23-6:24 u declares local\n"
                    "6:26-6:27 U -> test.rig:2:1 union\n"
                    "6:29-6:30 f -> test.rig:4:1 procedure\n"
                    "6:35-6:36 g -> test.rig:5:1 global\n");
    arena_free(&a);
}

TEST(names_check_reaches_modify_blocks_and_baked_arguments) {
    // The range invariant holds for a #modify block's code and a generic's
    // call's baked arguments (Ast_Call.baked), which the index walks too.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "twice :: ($T: Type, x: T) -> T #modify {\n"
                "    return T == int, \"ints only\";\n"
                "} { return x + x; }\n"
                "main :: () { t := twice(int, 2); }\n",
            &x);
    Ast_Proc *twice = proc_named(&x, "twice");
    Ast_Proc *entry = proc_named(&x, "main");
    CHECK(twice && twice->modify && twice->modify->proc->body->statements.count == 1);
    CHECK(entry && entry->body && entry->body->statements.count == 1);
    Ast *ret = twice->modify->proc->body->statements[0];
    Position end = ret->span_end;
    String why = {};
    ret->span_end = {0, 2, 1};
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a,
                                 "test.rig:2:5: a node of kind %d has no range on its file's lines from its start: "
                                 "2:5-2:1",
                                 (int)AST_RETURN)));
    ret->span_end = end;
    Ast_Var *t = (Ast_Var *)entry->body->statements[0];
    CHECK(t->kind == AST_VAR && t->value && t->value->kind == AST_CALL);
    Ast_Call *call = (Ast_Call *)t->value;
    CHECK(call->baked.count == 1 && call->baked[0]->start.line == 4 && call->baked[0]->start.col == 25);
    end = call->baked[0]->span_end;
    call->baked[0]->span_end = {0, 4, 1};
    CHECK(!names_check(&x.n, x.file, &why));
    CHECK_STR(why, string_cstr(&a, string_printf(&a,
                                 "test.rig:4:25: a node of kind %d has no range on its file's lines from its start: "
                                 "4:25-4:1",
                                 (int)call->baked[0]->kind)));
    call->baked[0]->span_end = end;
    why = {};
    CHECK(names_check(&x.n, x.file, &why));
    CHECK_STR(why, "");
    indexed_free(&x);
    arena_free(&a);
}

// What program `text`, as test.rig, says, checked with Preload in editor
// mode or not (Ast_File.editor), its messages sorted, and how many
// instances and struct instances its tree is left with, and how many times
// its #modify blocks ran. A "'X' is not a type" note a shadow left behind
// (Ast_File.constants_not_types) would index a message the shadows'
// withdrawal removed: check()'s withdraw_repeated_not_a_type, which reads
// the notes at its end, stops on an assertion there.
struct Checked_Counts {
    String said;
    s64 instances;
    s64 struct_instances;
    s64 modify_runs;
};

static Checked_Counts check_counted(Arena *a, String text, bool editor) {
    Diagnostics d = {};
    Load_Options options = {};
    options.editor = editor;
    Ast_File *file = load_program(a, &d, str("test.rig"), text, &options);
    CHECK_STR(file->load_failure, "");
    check(file, a, &d);
    diag_sort(&d);
    Checked_Counts counts = {messages(a, &d), file->instances.count, file->struct_instances.count, 0};
    for (s64 i = 0; i < file->procs.count; i++) {
        if (file->procs[i]->modify) counts.modify_runs += file->procs[i]->modify->runs.count;
    }
    for (s64 i = 0; i < file->globals.count; i++) {
        Ast *decl = file->globals[i];
        if (decl->kind == AST_STRUCT && ((Ast_Struct *)decl)->modify) {
            counts.modify_runs += ((Ast_Struct *)decl)->modify->runs.count;
        }
    }
    check_kept_free(file);
    diag_free(&d);
    return counts;
}

// That program `text` says the same, and is left with the same instances,
// struct instances and #modify runs, checked in editor mode or not
// (check_counted); `says` whether it says anything.
static void check_shadows_leave_nothing(Arena *a, String text, bool says) {
    Checked_Counts plain = check_counted(a, text, false);
    Checked_Counts editor = check_counted(a, text, true);
    CHECK(says == (plain.said.count > 0));
    CHECK_STR(editor.said, string_cstr(a, plain.said));
    CHECK(editor.instances == plain.instances);
    CHECK(editor.struct_instances == plain.struct_instances);
    CHECK(editor.modify_runs == plain.modify_runs);
}

TEST(shadows_say_nothing) {
    // A generic's own body, checked once more in editor mode as a shadow
    // (check_generic_shadows), says nothing and leaves nothing behind: the
    // same messages, instances, struct instances and #modify runs. This
    // program's generics take constant parameters, whose shadow binding
    // needs its type (ring_sum's crashed without it), and name generic
    // structs, refused ones too.
    Arena a = arena_make();
    String text = {};
    CHECK(os_read_file(&a, str("tests/errors/generic_struct_procedures.rig"), &text));
    check_shadows_leave_nothing(&a, text, true);
    // A generic no one calls, whose body calls generics and names a generic
    // struct's instance with bindings of their own, which nothing else
    // makes: its shadow makes no instance, and runs no #modify block.
    check_shadows_leave_nothing(&a,
                                str("helper :: (x: $T) -> T { return x; }\n"
                                    "Pair :: struct (T: Type) { v: T; }\n"
                                    "picky :: (x: $T) #modify { return false, \"never\"; } {}\n"
                                    "outer :: (a: $T) { helper(1); p: Pair(int); picky(2); }\n"
                                    "main :: () {}\n"),
                                false);
    // A parameter whose own type is a mistake, as when $T: Type is being
    // typed: its shadow binds a constant of no type, whose uses as a type
    // crashed (issue #440).
    check_shadows_leave_nothing(&a,
                                str("Pair :: struct (T: Type) { v: T; }\n"
                                    "f :: ($T: Typ, a: T, b: *T, p: Pair(T)) -> [2]T {\n"
                                    "    x: T; y := size_of(T); z: [T]int; q: Pair(T); w: T(int); #if T == 1 { }\n"
                                    "    return .{};\n"
                                    "}\n"
                                    "main :: () { f(int, 1, null, .{}); }\n"),
                                true);
    // One refused before its type, a fine one, is looked at has none either.
    check_shadows_leave_nothing(&a, str("f :: ($N: int = 3, a: N) { x: N; }\nmain :: () {}\n"), true);
    // A generic whose shadow says "'C' is not a type", a note of it
    // recorded (Ast_File.constants_not_types): it isn't left behind. check()
    // frees the notes at its end, so their count can't be compared after
    // it, but a note left would be read there, indexing a message withdrawn,
    // and stop on an assertion.
    check_shadows_leave_nothing(&a,
                                str("C :: 5;\n"
                                    "shaped :: (a: $T) { v: C; }\n"
                                    "main :: () {}\n"),
                                false);
    // Nor does it take the place of a later use's, an alias's first (issue
    // #430): shaped, never called, says nothing, so main's use does.
    check_shadows_leave_nothing(&a,
                                str("C :: 5;\n"
                                    "D :: C;\n"
                                    "shaped :: (a: $T) { v: D; }\n"
                                    "main :: () { v: D; }\n"),
                                true);
    arena_free(&a);
}

TEST(a_shadow_links_past_its_generics_mistakes) {
    // A generic whose own body has a mistake has no instance's body checked
    // (checker.cpp's check_body), but its shadow is checked all the same:
    // origin.y, which doesn't depend on T, links, not dependent; a.x, which
    // only an instance's body would link, links nothing.
    Arena a = arena_make();
    String dump = names_of(&a,
                           "Vec2 :: struct { x: float; y: float; }\n"
                           "bad :: (a: $T, origin: Vec2) -> float { nope; return origin.y + a.x; }\n"
                           "main :: () { v := Vec2.{1, 2}; bad(v, v); }\n",
                           "2:41: unknown identifier 'nope'\n");
    CHECK_STR(dump, "1:1-1:5 Vec2 declares struct\n"
                    "1:18-1:19 x declares field\n"
                    "1:28-1:29 y declares field\n"
                    "2:1-2:4 bad declares procedure\n"
                    "2:9-2:10 a declares parameter\n"
                    "2:13-2:14 T declares parameter\n"
                    "2:16-2:22 origin declares parameter\n"
                    "2:24-2:28 Vec2 -> test.rig:1:1 struct\n"
                    "2:54-2:60 origin -> test.rig:2:16 parameter\n"
                    "2:61-2:62 y -> test.rig:1:28 field\n"
                    "2:65-2:66 a -> test.rig:2:9 parameter\n"
                    "3:1-3:5 main declares procedure\n"
                    "3:14-3:15 v declares local\n"
                    "3:19-3:23 Vec2 -> test.rig:1:1 struct\n"
                    "3:32-3:35 bad -> test.rig:2:1 procedure\n"
                    "3:36-3:37 v -> test.rig:3:14 local\n"
                    "3:39-3:40 v -> test.rig:3:14 local\n");
    arena_free(&a);
}

TEST(a_shadow_finds_the_instances_made) {
    // A shadow makes no instance, but finds those the program's code made
    // (check_instance's c->shadowing, and check_struct_instance's): in g,
    // which nothing calls, the call of f is of main's f(T = int), so a has
    // its result's type, and the Box(int) written is that type too.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "Box :: struct (T: Type) { v: T; }\n"
                "f :: (x: $T) -> Box(T) { b: Box(T); b.v = x; return b; }\n"
                "g :: (y: $T) -> T { a := f(5); c: Box(int); d := c.v; return y; }\n"
                "main :: () { x := f(5); }\n",
            &x);
    CHECK(x.file->instances.count == 1 && x.file->shadows.count == 2);
    Array<Ast *> &body = x.file->shadows[1]->proc->body->statements;
    CHECK_EQ(body.count, 4);
    Ast_Call *call = (Ast_Call *)((Ast_Var *)body[0])->value;
    CHECK(call->kind == AST_CALL && call->proc == x.file->instances[0]->proc);
    Type *box = proc_named(&x, "main")->body->statements[0]->type;
    CHECK_STR(type_name(&a, box), "Box(int)");
    CHECK(body[0]->type == box && body[1]->type == box);
    CHECK(body[2]->type == &type_int);
    indexed_free(&x);
    arena_free(&a);
}

TEST(scopes_are_kept) {
    // In editor mode the checker keeps each scope it opens, a body's or a
    // block's, one with no names too, and what each declares (Ast_File's
    // kept_scopes, kept_declarations): the index's scopes, each in the one
    // around it, a body's in the top level, with each name visible from its
    // scope's start (a parameter) or from its statement's end (a local).
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "f :: (a: int) -> int {\n"
                "    b := a;\n"
                "    if b > 0 {\n"
                "        c := b;\n"
                "        return c;\n"
                "    }\n"
                "    return b;\n"
                "}\n"
                "main :: () {}\n",
            &x);
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:22-8:2 in the top level: a from 1:22, b from 2:12\n"
                                              "3:14-6:6 in 1:22-8:2: c from 4:16\n"
                                              "9:12-9:14 in the top level: (none)\n");
    s32 c = names_declaration_at(&x.n, {0, 4, 9});
    CHECK(c >= 0 && x.n.declarations[c].scope == 1);
    CHECK(x.n.scopes[1].parent == 0 && x.n.scopes[0].parent == -1);
    s32 f = names_declaration_at(&x.n, {0, 1, 1});
    CHECK(f >= 0 && x.n.declarations[f].scope == -1);
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_local_is_visible_after_its_statement) {
    // A local is visible from its statement's end, as the checker declares
    // it (spec 4.7): in x := x + 1;, the x read is the outer one.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "main :: () {\n    x := 1;\n    {\n        x := x + 1;\n    }\n}\n", &x);
    s32 read = names_declaration_at(&x.n, {0, 4, 14});
    CHECK(read >= 0 && read == names_declaration_at(&x.n, {0, 2, 5}));
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:12-6:2 in the top level: x from 2:12\n"
                                              "3:5-5:6 in 1:12-6:2: x from 4:20\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(each_owner_keeps_its_scope) {
    // Each kind of scope the checker opens, kept: an enum's (its members,
    // each visible from its end, in the top level, as their values see it),
    // a for's (its iterator and it_index, from its body's start), a
    // defer's, one scope with its block's (one range), a while's, a
    // tagged case's (its it from the case's start, a local after its
    // statement; it runs on to the next case's 'case', the last case's to
    // the switch's '}'), and a generic's, by its shadow (its parameter and
    // T from its body's start); a multiple declaration's names from its
    // end.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "Mode :: enum { A; B :: A + 2; }\n"
                "Shape :: union #tagged { circle: float; empty: void; }\n"
                "two :: () -> int, int { return 1, 2; }\n"
                "g :: (x: $T) -> T { y := x; return y; }\n"
                "main :: () {\n"
                "    q, r := two();\n"
                "    for i: 0..q { defer { d := i; } }\n"
                "    while r > 0 { r -= 1; }\n"
                "    s: Shape;\n"
                "    if s == {\n"
                "        case .circle; k := it;\n"
                "        case .empty;\n"
                "    }\n"
                "    m := Mode.B;\n"
                "}\n",
            &x);
    CHECK_STR(names_scopes_dump(&a, &x.n, 0),
              "1:1-1:32 in the top level: A from 1:18, B from 1:30\n"
              "3:23-3:39 in the top level: (none)\n"
              "4:19-4:40 in the top level: x from 4:19, T from 4:19, y from 4:28\n"
              "5:12-15:2 in the top level: q from 6:19, r from 6:19, s from 9:14, m from 14:17\n"
              "7:17-7:38 in 5:12-15:2: i from 7:17, it_index from 7:17\n"
              "7:25-7:36 in 7:17-7:38: d from 7:34\n"
              "8:17-8:28 in 5:12-15:2: (none)\n"
              "11:9-12:9 in 5:12-15:2: it from 11:9, k from 11:31\n"
              "12:9-13:5 in 5:12-15:2: (none)\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_switchs_cases_keep_their_scopes) {
    // A switch that isn't tagged keeps a scope for each case, as a tagged
    // one does, a local in it visible from its statement's end, the switch
    // itself none. Each case's runs on to the next case's 'case', the
    // last's to the switch's '}': text typed after a case's last statement
    // is in the case.
    Arena a = arena_make();
    Indexed x;
    indexed(&a,
            "main :: () {\n"
            "    n := 1;\n"
            "    if n == {\n"
            "        case 1; k := n;\n"
            "        case 2;\n"
            "    }\n"
            "}\n",
            &x);
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:12-7:2 in the top level: n from 2:12\n"
                                              "4:9-5:9 in 1:12-7:2: k from 4:24\n"
                                              "5:9-6:5 in 1:12-7:2: (none)\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(an_unclosed_switchs_last_case_ends_where_it_does) {
    // A switch whose '}' was never read, nor its body's, as text being
    // typed is: the parser resumes at the declaration on column 1. The
    // last case's scope ends where the case does, inside its body's, not
    // at the token the top level resumes at.
    Arena a = arena_make();
    Indexed x;
    indexed(&a,
            "main :: () {\n"
            "    n := 1;\n"
            "    if n == {\n"
            "        case 1; k := n;\n"
            "other :: () {}\n",
            &x, "5:1: expected '}', found identifier 'other'\n");
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:12-4:24 in the top level: n from 2:12\n"
                                              "4:9-4:24 in 1:12-4:24: k from 4:24\n"
                                              "5:13-5:15 in the top level: (none)\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(instances_keep_no_scopes) {
    // An instance's body is its generic's, which its shadow stands for: the
    // checker keeps no scope and no declaration of it, only the shadow's
    // and main's.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "g :: (x: $T) -> T { y := x; return y; }\nmain :: () { a := g(1); b := g(2.0); }\n", &x);
    CHECK(x.file->instances.count == 2 && x.file->shadows.count == 1);
    CHECK(x.file->kept_scopes.count == 2 && x.file->kept_declarations.count == 5);
    for (s64 i = 0; i < x.file->kept_scopes.count; i++) {
        Ast *owner = x.file->kept_scopes[i].owner;
        CHECK(owner != x.file->instances[0]->proc && owner != x.file->instances[1]->proc);
    }
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:19-1:40 in the top level: x from 1:19, T from 1:19, y from 1:28\n"
                                              "2:12-2:39 in the top level: a from 2:24, b from 2:37\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_declaration_is_in_every_scope_that_holds_it) {
    // A #modify block's variable is its generic's $T, and so is the
    // shadow's binding of T: each scope the checker declared it in holds
    // it, the block's from its start (the checker's variable has no range
    // of its own) and the shadow's body's from its start, beside its
    // parameter. Its declaration's scope is the first, the block's.
    Arena a = arena_make();
    Indexed x;
    indexed(&a,
            "g :: (x: $T) -> T #modify {\n"
            "    return true;\n"
            "} {\n"
            "    y := x;\n"
            "    return y;\n"
            "}\n"
            "main :: () { a := g(1); }\n",
            &x);
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:27-3:2 in the top level: T from 1:27\n"
                                              "3:3-6:2 in the top level: x from 3:3, T from 3:3, y from 4:12\n"
                                              "7:12-7:26 in the top level: a from 7:24\n");
    s32 t = names_declaration_at(&x.n, {0, 1, 11});
    CHECK(t >= 0 && x.n.declarations[t].scope == 0);
    indexed_free(&x);
    arena_free(&a);
}

TEST(default_values_are_in_their_procedures_scope) {
    // A procedure's default values are checked in a scope holding its
    // parameters, whose range is its body's, so one scope with its body's;
    // a procedure with no body, a foreign one, has it all the same, its
    // range the procedure's own.
    Arena a = arena_make();
    Indexed x;
    indexed(&a,
            "f :: (a: int, b: int = 2) #foreign libc;\n"
            "h :: (a: int = 1, b: int = 2) -> int { return b; }\n"
            "main :: () { c := h(); }\n",
            &x);
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:1-1:41 in the top level: a from 1:1, b from 1:1\n"
                                              "2:38-2:51 in the top level: a from 2:38, b from 2:38\n"
                                              "3:12-3:25 in the top level: c from 3:23\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_broken_statements_names_are_visible_after_it) {
    // The names a broken statement would have declared (Ast_Error.declares)
    // are visible from the statement's end, as any statement's, not from
    // their own names' ends; a for's broken header's from its body's
    // start, as its iterator's.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "main :: () {\n    y := 1 +;\n    for i 0..9 { z := i; }\n}\n", &x,
            "2:13: expected an expression, found ';'\n"
            "3:11: expected ':' after the iterator's name, as in for i: 0..9\n");
    CHECK_STR(names_scopes_dump(&a, &x.n, 0),
              "1:12-4:2 in the top level: y from 2:14\n"
              "3:16-3:27 in 1:12-4:2: it from 3:16, it_index from 3:16, i from 3:16, z from 3:25\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_pointer_declared_as_in_c_is_visible_after_its_statement) {
    // The p of `P *p = null;`, which only the checker makes (issue #427), is
    // visible from its statement's end, in a generic's shadow too.
    Arena a = arena_make();
    Indexed x;
    indexed(&a,
            "P :: struct { x: int; }\nmain :: () {\n    P *p = null;\n    P **q;\n    p.x = 1;\n}\n"
            "f :: (t: $T) {\n    P *p = null;\n}\n",
            &x, "3:5: 'P' is a type, not a value\n4:5: 'P' is a type, not a value\n8:8: unknown identifier 'p'\n");
    CHECK_STR(names_scopes_dump(&a, &x.n, 0),
              "2:12-6:2 in the top level: p from 3:17, q from 4:10\n"
              "7:14-9:2 in the top level: t from 7:14, T from 7:14, p from 8:17\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_broken_headers_names_are_visible_from_its_end) {
    // An if whose broken header would have declared names owns a scope from
    // the if to the end of its else parts, whose scopes are in it; a
    // switch's, one its cases' are in; a while's and a push_context's names
    // are in their block's. Each name is visible from its header's end. An
    // if whose header would have declared none owns no scope.
    Arena a = arena_make();
    Indexed x;
    indexed(&a,
            "main :: () {\n"
            "    if x := 1; x > 0 {\n"
            "        a := x;\n"
            "    } else if y, z := 2; y > z {\n"
            "        b := y;\n"
            "    } else {\n"
            "        c := x;\n"
            "    }\n"
            "    while w := 1; w > 0 { d := w; }\n"
            "    push_context p := 1; p { e := p; }\n"
            "    if k := 1; k == {\n"
            "        case k; f := k;\n"
            "    }\n"
            "    if 1 2 { g := 1; }\n"
            "}\n",
            &x,
            "2:10: 'if' takes only a condition; declare 'x' before it\n"
            "4:16: 'if' takes only a condition; declare 'y' before it\n"
            "9:13: 'while' takes only a condition; declare 'w' before it\n"
            "10:20: expected '{', found ':='\n"
            "11:10: 'if' takes only a condition; declare 'k' before it\n"
            "14:10: expected '{', found integer literal\n"
            "10:5: push_context needs Preload's 'Context', which the program doesn't have\n");
    CHECK_STR(names_scopes_dump(&a, &x.n, 0),
              "1:12-15:2 in the top level: (none)\n"
              "2:5-8:6 in 1:12-15:2: x from 2:21\n"
              "2:22-4:6 in 2:5-8:6: a from 3:16\n"
              "4:12-8:6 in 2:5-8:6: y from 4:31, z from 4:31\n"
              "4:32-6:6 in 4:12-8:6: b from 5:16\n"
              "6:12-8:6 in 4:12-8:6: c from 7:16\n"
              "9:25-9:36 in 1:12-15:2: w from 9:24, d from 9:34\n"
              "10:28-10:39 in 1:12-15:2: p from 10:27, e from 10:37\n"
              "11:5-13:6 in 1:12-15:2: k from 11:17\n"
              "12:9-13:5 in 11:5-13:6: it from 12:9, f from 12:24\n"
              "14:12-14:23 in 1:12-15:2: g from 14:21\n");
    indexed_free(&x);
    arena_free(&a);
}

TEST(a_guess_a_declaration_replaces_leaves_its_scope) {
    // A declaration after a broken statement that guessed its name takes
    // the guess's place in the scope (checker.cpp's declare): the scope
    // holds it alone, and the guess is in none.
    Arena a = arena_make();
    Indexed x;
    indexed(&a, "main :: () {\n    y := 1 +;\n    y := 2;\n}\n", &x, "2:13: expected an expression, found ';'\n");
    CHECK_STR(names_scopes_dump(&a, &x.n, 0), "1:12-4:2 in the top level: y from 3:12\n");
    s32 guess = names_declaration_at(&x.n, {0, 2, 5});
    CHECK(guess >= 0 && x.n.declarations[guess].scope == -1);
    indexed_free(&x);
    arena_free(&a);
}

TEST(an_enum_a_top_level_if_worked_out_keeps_its_scope) {
    // A top-level #if is decided as the program loads (load.cpp's
    // decide_in_load_order), before check(), and the members of an enum its
    // condition uses are worked out there, never again: the tree is in
    // editor mode from the start (Load_Options.editor), so the decider
    // keeps the enum's scope, as check() keeps any enum's.
    Arena a = arena_make();
    Diagnostics d = {};
    Load_Options options = {};
    options.no_preload = true;
    options.editor = true;
    Ast_File *file = load_program(&a, &d, str("test.rig"),
                                  str("Mode :: enum { A; B :: A + 2; }\n"
                                      "#if Mode.B == .B { f :: () {} }\n"
                                      "main :: () { m := Mode.A; }\n"),
                                  &options);
    check(file, &a, &d);
    CHECK_STR(messages(&a, &d), "");
    Names n = {};
    names_build(&n, file, &d);
    String why = {};
    CHECK(names_check(&n, file, &why));
    CHECK_STR(why, "");
    CHECK_STR(names_scopes_dump(&a, &n, 0), "1:1-1:32 in the top level: A from 1:18, B from 1:30\n"
                                            "2:28-2:30 in the top level: (none)\n"
                                            "3:12-3:28 in the top level: m from 3:26\n");
    names_free(&n);
    check_kept_free(file);
    diag_free(&d);
    arena_free(&a);
}

TEST(a_program_whose_ifs_read_another_meaning_keeps_its_links) {
    // A name a top-level #if's condition read that means something else once
    // the branch is taken is the one error said (checker.cpp's
    // check_decided_names), but the rest of the program is still worked out,
    // so an editor has the links in every body while the error stands.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_program_whose_ifs_read_another_meaning");
    write_scope_module(&a, dir, "m", "module.rig", "Byte :: u8;\n");
    const char *text = "#import \"m\";\n"
                       "#if size_of(Byte) == 1 { Byte :: u16; }\n"
                       "P :: struct { x: int; }\n"
                       "main :: () { p: P; p.x = 1; }\n";
    String path = string_printf(&a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    Diagnostics d = {};
    Load_Options options = {};
    options.editor = true;
    Ast_File *file = load_program(&a, &d, path, str(text), &options);
    CHECK_STR(file->load_failure, "");
    check(file, &a, &d);
    CHECK_STR(messages(&a, &d),
              "2:13: 'Byte' is declared in a top-level #if, so it can't decide another top-level #if\n");
    Names n = {};
    names_build(&n, file, &d);
    String why = {};
    CHECK(names_check(&n, file, &why));
    CHECK_STR(why, "");
    // Each reference on line 4 of main.rig, in the index's order (a field
    // before what it's read from), and the place its declaration is at.
    String found = string_printf(&a, "");
    for (s64 i = 0; i < n.references.count; i++) {
        Name_Reference *r = &n.references[i];
        if (!string_eq(d.files[r->at.file].path, path) || r->at.line != 4) continue;
        Position to = n.declarations[r->declaration].decl->pos;
        found = string_printf(&a, STR_FMT "4:%d -> %d:%d\n", STR_ARG(found), r->at.col, to.line, to.col);
    }
    CHECK_STR(found, "4:17 -> 3:1\n4:22 -> 3:15\n4:20 -> 4:14\n");
    names_free(&n);
    check_kept_free(file);
    diag_free(&d);
    arena_free(&a);
}

// The name top-level declaration `decl` declares, for the_top_level_is_kept.
static String top_level_name(Ast *decl) {
    switch (decl->kind) {
    case AST_PROC: return ((Ast_Proc *)decl)->name;
    case AST_CONST: return ((Ast_Const *)decl)->name;
    case AST_VAR: return ((Ast_Var *)decl)->name;
    case AST_STRUCT: return ((Ast_Struct *)decl)->name;
    case AST_ENUM: return ((Ast_Enum *)decl)->name;
    case AST_LIBRARY: return ((Ast_Library *)decl)->name;
    case AST_LOAD: return ((Ast_Load *)decl)->alias;
    default: return str("?");
    }
}

TEST(the_top_level_is_kept) {
    // In editor mode the checker keeps its top-level lookup tables
    // (Ast_File.kept): what a file sees, its #scope_file names among them,
    // is listed (check_visible_names) and looked up (check_top_level_name)
    // once the program is checked. Without it, nothing is kept.
    Arena a = arena_make();
    const char *text = "main :: () {}\nG :: 1;\n#scope_file\nh :: () {}\n";
    Indexed x;
    indexed(&a, text, &x);
    CHECK(x.file->kept != nullptr);
    Array<Ast *> out = {};
    check_visible_names(x.file->kept, 0, &out);
    Array<String> names = {};
    for (s64 i = 0; i < out.count; i++) {  // sorted by name (ast.cpp's name_before)
        String name = top_level_name(out[i]);
        s64 at = names.count;
        array_add(&names, name);
        while (at > 0 && name_before(name, names[at - 1])) {
            names[at] = names[at - 1];
            at--;
        }
        names[at] = name;
    }
    String joined = string_printf(&a, "");
    for (s64 i = 0; i < names.count; i++) {
        joined = string_printf(&a, STR_FMT "%s" STR_FMT, STR_ARG(joined), i ? ", " : "", STR_ARG(names[i]));
    }
    CHECK_STR(joined, "G, h, main");
    Ast_Proc *h = proc_named(&x, "h");
    CHECK(h && check_top_level_name(x.file->kept, str("h"), {0, 1, 1}, true) == h);
    array_free(&names);
    array_free(&out);
    indexed_free(&x);

    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    check(file, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK(file->kept == nullptr && file->kept_scopes.count == 0 && file->kept_declarations.count == 0);
    token_list_free(list);
    arena_free(&a);
}

TEST(the_top_level_a_file_sees) {
    // What a file sees at the top level (check_visible_names), tier by tier
    // as a lookup looks (check_top_level_name, spec 2.14): the program's own
    // g hides its import m's; m's #scope_module hidden, and the names of a
    // named import's module k, are left out, the import's name K listed; m,
    // imported by the file and by its scope, gives its names once; m's f
    // and n's f, two imports' of one name, are both listed; Preload's names
    // are listed once. Each name listed, but the two f's, which a use
    // would find ambiguous, is the one a lookup finds. The file's own
    // #scope_file mine is listed, and its loaded other.rig's other_pub, but
    // not other.rig's #scope_file other_only, nor a predeclared name (OS,
    // Operating_System), which no table of the top level holds.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "the_top_level_a_file_sees");
    CHECK(os_write_file(string_printf(&a, STR_FMT "/other.rig", STR_ARG(dir)),
                        str("other_pub :: () {}\n#scope_file\nother_only :: () {}\n")));
    write_scope_module(&a, dir, "m", "module.rig", "f :: () {}\ng :: () {}\n#scope_module\nhidden :: () {}\n");
    write_scope_module(&a, dir, "n", "module.rig", "f :: () {}\n");
    write_scope_module(&a, dir, "k", "module.rig", "k_only :: () {}\n");
    const char *text = "#load \"other.rig\";\n"
                       "#import \"m\";\n"
                       "#import \"n\";\n"
                       "K :: #import \"k\";\n"
                       "g :: () {}\n"
                       "main :: () {}\n"
                       "#scope_file\n"
                       "#import \"m\";\n"
                       "mine :: () {}\n";
    String path = string_printf(&a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    Diagnostics d = {};
    Load_Options options = {};
    options.editor = true;
    Ast_File *file = load_program(&a, &d, path, str(text), &options);
    CHECK_STR(file->load_failure, "");
    check(file, &a, &d);
    CHECK_STR(messages(&a, &d), "");
    s32 main_file = -1;
    for (s32 i = 0; i < (s32)d.files.count; i++) {
        if (string_eq(d.files[i].path, path)) main_file = i;
    }
    CHECK(main_file >= 0 && file->kept != nullptr && file->preload_scope > 0);
    Array<Ast *> out = {};
    check_visible_names(file->kept, main_file, &out);
    s32 fs = 0, gs = 0, ks = 0, mains = 0, mines = 0, other_pubs = 0, allocators = 0, left_out = 0;
    s32 f_files[2] = {-1, -1};
    for (s64 i = 0; i < out.count; i++) {
        Ast *decl = out[i];
        String name = top_level_name(decl);
        if (string_eq(name, str("f"))) {
            if (fs < 2) f_files[fs] = decl->pos.file;
            fs++;
            continue;
        }
        if (string_eq(name, str("g"))) {
            gs++;
            CHECK(decl->pos.file == main_file);
        }
        if (string_eq(name, str("K"))) ks++;
        if (string_eq(name, str("main"))) mains++;
        if (string_eq(name, str("mine"))) mines++;
        if (string_eq(name, str("other_pub"))) other_pubs++;
        if (string_eq(name, str("Allocator"))) allocators++;
        if (string_eq(name, str("hidden")) || string_eq(name, str("k_only")) || string_eq(name, str("other_only")) ||
            string_eq(name, str("OS")) || string_eq(name, str("Operating_System"))) {
            left_out++;
        }
        CHECK(check_top_level_name(file->kept, name, {main_file, 1, 1}, true) == decl);
    }
    CHECK(fs == 2 && f_files[0] >= 0 && f_files[1] >= 0 && f_files[0] != f_files[1]);
    CHECK(gs == 1 && ks == 1 && mains == 1 && mines == 1 && other_pubs == 1 && allocators == 1 && left_out == 0);
    array_free(&out);
    check_kept_free(file);
    diag_free(&d);
    arena_free(&a);
}

TEST(a_guess_is_seen_when_no_import_has_its_name) {
    // A name that is only a guess (Ast_Proc.is_guess) is listed only when a
    // lookup finds it (check_visible_names): the program's Table gives way
    // to m's, listed in its place, and m's Bag, a guess too, to nothing.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_guess_is_seen");
    write_scope_module(&a, dir, "m", "module.rig", "Table :: struct { n: int; }\nBag b :: 5;\n");
    const char *text = "#import \"m\";\nTable t :: 5;\nmain :: () {}\n";
    String path = string_printf(&a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    Diagnostics d = {};
    Load_Options options = {};
    options.editor = true;
    Ast_File *file = load_program(&a, &d, path, str(text), &options);
    check(file, &a, &d);
    s32 main_file = -1;
    for (s32 i = 0; i < (s32)d.files.count; i++) {
        if (string_eq(d.files[i].path, path)) main_file = i;
    }
    CHECK(main_file >= 0 && file->kept != nullptr);
    Array<Ast *> out = {};
    check_visible_names(file->kept, main_file, &out);
    s32 tables = 0, bags = 0;
    for (s64 i = 0; i < out.count; i++) {
        String name = top_level_name(out[i]);
        if (string_eq(name, str("Bag"))) bags++;
        if (!string_eq(name, str("Table"))) continue;
        tables++;
        CHECK(out[i]->kind == AST_STRUCT);
    }
    CHECK(tables == 1 && bags == 1);
    array_free(&out);
    check_kept_free(file);
    diag_free(&d);
    arena_free(&a);
}

TEST(a_modules_instance_argument_read_as_a_call_links_its_names) {
    // J.size(2), a module's call the parser read as Ring's argument
    // (check_generic.cpp's instance_as_call): its message spans the call,
    // J links to the import and size to the module's procedure.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "a_modules_instance_argument_read_as_a_call");
    write_named_module(&a, dir);
    const char *text = "J :: #import \"m\";\n"
                       "Ring :: struct (T: Type, N: int) { v: [N]T; }\n"
                       "main :: () { b: Ring(int, J.size(2)); }\n";
    String path = string_printf(&a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str(text)));
    Diagnostics d = {};
    Load_Options options = {};
    options.editor = true;
    Ast_File *file = load_program(&a, &d, path, str(text), &options);
    CHECK_STR(file->load_failure, "");
    check(file, &a, &d);
    diag_fill_ends(&d);
    CHECK_STR(messages(&a, &d), "3:27: argument 2 of 'Ring' must be known while compiling, for 'N: int'\n");
    CHECK(d.messages.count == 1 && d.messages[0].end.line == 3 && d.messages[0].end.col == 36);
    s32 main_file = -1;
    for (s32 i = 0; i < (s32)d.files.count; i++) {
        if (string_eq(d.files[i].path, path)) main_file = i;
    }
    Names n = {};
    names_build(&n, file, &d);
    String why = {};
    CHECK(names_check(&n, file, &why));
    CHECK_STR(why, "");
    // Each reference on main.rig's line 3, in the index's order (a written
    // type's name before its qualifier): "L:C LENGTH KIND\n".
    String found = string_printf(&a, "");
    for (s64 i = 0; i < n.references.count; i++) {
        Name_Reference *r = &n.references[i];
        if (r->at.file != main_file || r->at.line != 3) continue;
        Ast *decl = n.declarations[r->declaration].decl;
        found = string_printf(&a, STR_FMT "%d:%d %d %d\n", STR_ARG(found), r->at.line, r->at.col, r->length,
                              (int)decl->kind);
    }
    CHECK_STR(found, string_cstr(&a, string_printf(&a, "3:17 4 %d\n3:29 4 %d\n3:27 1 %d\n", (int)AST_STRUCT,
                                                   (int)AST_PROC, (int)AST_LOAD)));
    names_free(&n);
    check_kept_free(file);
    diag_free(&d);
    arena_free(&a);
}
