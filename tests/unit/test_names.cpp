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

// The names dump (names_dump) of `text`, as test.rig, checked alone (no
// Preload) in editor mode, its messages none and its index's invariants
// holding (names_check). In the arena.
static String names_of(Arena *a, const char *text) {
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, a, &list->diag);
    file->editor = true;
    check(file, a, &list->diag);
    CHECK_STR(messages(a, &list->diag), "");
    Names n = {};
    names_build(&n, file, &list->diag);
    String why = {};
    CHECK(names_check(&n, file, &why));
    CHECK_STR(why, "");
    String dump = names_dump(a, &n, 0);
    names_free(&n);
    token_list_free(list);
    return dump;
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
