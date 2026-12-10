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
    // A \r\n's \r is no part of a comment, and line 1 starts after a
    // UTF-8 byte-order mark, which a run of comments may start at.
    CHECK_STR(names_comment(&a, str("// One.\r\n// Two.\r\nf :: () {}\r\n"), {0, 3, 1}), "One.\nTwo.");
    CHECK_STR(names_comment(&a, str("\xEF\xBB\xBF// One.\r\n//\r\n// Two.\r\nf :: () {}\r\n"), {0, 4, 1}),
              "One.\n\nTwo.");
    CHECK_STR(names_comment(&a, str("\xEF\xBB\xBF// One.\nf :: () {}\n"), {0, 2, 1}), "One.");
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
    Ast_File *file = load_program(a, &d, str("test.rig"), text);
    CHECK_STR(file->load_failure, "");
    file->editor = editor;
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
