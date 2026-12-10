// test_names.cpp: what every written name means, for editors (issue #309):
// the names index (names.h). The runner's names tests (tests/names) pin
// what the index links in whole programs; these pin its parts.

#include "test.h"

TEST(a_declarations_comment) {
    // A declaration's comment is the run of // lines right above its line,
    // each without its // and one space after it: none across a blank line,
    // none under a line of code, and none for a declaration that doesn't
    // start its line.
    Arena a = arena_make();
    String text = str("// One.\n"
                      "// Two.\n"
                      "f :: () {}\n"
                      "\n"
                      "// Apart.\n"
                      "\n"
                      "g :: () {}\n"
                      "x := 1; // after code\n"
                      "h :: () {}\n"
                      "    //   Indented.\n"
                      "    k :: 1;\n"
                      "T :: struct { a: int; b: int; }\n");
    CHECK_STR(names_comment(&a, text, {0, 3, 1}), "One.\nTwo.");
    CHECK_STR(names_comment(&a, text, {0, 7, 1}), "");
    CHECK_STR(names_comment(&a, text, {0, 9, 1}), "");
    CHECK_STR(names_comment(&a, text, {0, 11, 5}), "  Indented.");
    CHECK_STR(names_comment(&a, text, {0, 12, 23}), "");
    arena_free(&a);
}

// A program, its checked tree and its names index (indexed).
struct Indexed {
    Token_List *list;
    Ast_File *file;
    Names n;
};

// `text`, as test.rig, checked alone (no Preload) in editor mode, its
// messages none, and its index built, its invariants holding (names_check).
// In the arena; indexed_free frees the rest.
static void indexed(Arena *a, const char *text, Indexed *x) {
    x->list = src(text);
    x->file = parse(x->list->tokens, a, &x->list->diag);
    x->file->editor = true;
    check(x->file, a, &x->list->diag);
    CHECK_STR(messages(a, &x->list->diag), "");
    x->n = {};
    names_build(&x->n, x->file, &x->list->diag);
    String why = {};
    CHECK(names_check(&x->n, x->file, &why));
    CHECK_STR(why, "");
}

static void indexed_free(Indexed *x) {
    names_free(&x->n);
    token_list_free(x->list);
}

// The names dump (names_dump) of `text` (indexed). In the arena.
static String names_of(Arena *a, const char *text) {
    Indexed x;
    indexed(a, text, &x);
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
    // text isn't its declaration's name; one whose declaration isn't the
    // index's.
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
    // to the enum it stands for (Ast_Member.operand_alias).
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
                    "3:21-3:22 m -> test.rig:3:11 parameter dependent\n"
                    "3:27-3:28 T -> test.rig:3:16 parameter dependent\n"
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
