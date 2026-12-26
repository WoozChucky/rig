// test_parser.cpp: the parser. Milestone 1's tests (issue #8) build tokens
// by hand with toks() (helpers.cpp), so they don't need the lexer;
// milestone 2a's (issues #33 to #37, floats the last, and the fixes from
// its review, issue #52) lex real source with src().

#include "test.h"

// Parses the tokens; returns the dump, and the errors through `errors`.
static String parse_dump(Arena *a, const char *description, String *errors) {
    Token_List *list = toks(description);
    Ast_File *file = parse(list->tokens, a, &list->diag);
    String dump = ast_dump(a, file);
    *errors = messages(a, &list->diag);
    token_list_free(list);
    return dump;
}

static const char *HELLO_TOKENS =
    "IDENT:puts :: ( IDENT:s : * IDENT:u8 ) -> IDENT:s32 #foreign IDENT:libc ; | "
    "IDENT:main :: ( ) { IDENT:puts ( STRING:Hello,~World! ) ; }";

TEST(parses_hello_world) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_dump(&a, HELLO_TOKENS, &errors),
              "(proc puts (params (s (ptr u8))) (returns s32) (foreign libc))\n"
              "(proc main (params) (block (call puts (string \"Hello, World!\"))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_nested_calls_and_int_args) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_dump(&a, "IDENT:f :: ( ) { IDENT:g ( IDENT:h ( INT:1 ) , INT:2 ) ; }", &errors),
              "(proc f (params) (block (call g (call h (int 1)) (int 2))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_parameters_and_parentheses) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_dump(&a,
                         "IDENT:f :: ( IDENT:a : IDENT:s64 , IDENT:b : * * IDENT:u8 ) { ( IDENT:g ) ( ( INT:7 ) ) ; "
                         "IDENT:x ; }",
                         &errors),
              // (g) is just g: parentheses add no node
              "(proc f (params (a s64) (b (ptr (ptr u8)))) (block (call g (int 7)) (name x)))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(missing_semicolon_is_reported) {
    Arena a = arena_make();
    String errors;
    parse_dump(&a, "IDENT:main :: ( ) { IDENT:puts ( STRING:x ) }", &errors);
    // '}' is token 9 (from 0), each two columns on: column 19
    CHECK_STR(errors, "1:19: expected ';', found '}'\n");
    arena_free(&a);
}

TEST(found_identifier_is_named) {
    Arena a = arena_make();
    String errors;
    parse_dump(&a, "IDENT:main :: ( ) { IDENT:a IDENT:b ; }", &errors);
    CHECK_STR(errors, "1:13: expected ';', found identifier 'b'\n");
    arena_free(&a);
}

TEST(non_procedure_declaration) {
    // Since issue #36 a constant can be declared at the top level too; what
    // follows the name must still make a declaration.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_dump(&a, "IDENT:x :: INT:5 ;", &errors), "(const x (int 5))\n");
    CHECK_STR(errors, "");
    parse_dump(&a, "IDENT:x INT:5 ;", &errors);
    CHECK_STR(errors, "1:3: expected '::', found integer literal\n");
    arena_free(&a);
}

TEST(unknown_directive) {
    Arena a = arena_make();
    String errors;
    parse_dump(&a, "IDENT:f :: ( ) #inline ;", &errors);
    CHECK_STR(errors, "1:9: unknown directive '#inline'\n");
    arena_free(&a);
}

TEST(missing_expression) {
    Arena a = arena_make();
    String errors;
    parse_dump(&a, "IDENT:f :: ( ) { ; }", &errors);
    CHECK_STR(errors, "1:11: expected an expression, found ';'\n");
    arena_free(&a);
}

TEST(parser_recovers_at_next_declaration) {
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a,
                             "IDENT:a :: ( ) { IDENT:f ( } | "
                             "IDENT:b :: INT:5 INT:6 ; | "
                             "IDENT:c :: ( ) { IDENT:g ( ) ; }",
                             &errors);
    CHECK_STR(errors,
              "1:15: expected an expression, found '}'\n"
              "2:7: expected ';', found integer literal\n");
    // a's body loses its broken statement alone, and a is kept (issue #308);
    // b is kept as a broken entry, its name alone, so the checker knows it's
    // declared.
    CHECK_STR(dump, "(proc a (params) (block (error)))\n(broken b)\n(proc c (params) (block (call g)))\n");
    arena_free(&a);
}

TEST(missing_brace_before_next_declaration) {
    // A declaration at the start of a line inside a block means the block
    // wasn't closed: say so there, and keep the declaration, and the
    // procedure whose body ends there.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a,
                             "IDENT:main :: ( ) { IDENT:puts ( STRING:a ) ; | "
                             "IDENT:f :: ( ) { IDENT:g ( ) ; }",
                             &errors);
    CHECK_STR(errors, "2:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump, "(proc main (params) (block (call puts (string \"a\"))))\n(proc f (params) (block (call g)))\n");
    arena_free(&a);
}

TEST(eof_inside_block) {
    Arena a = arena_make();
    String errors;
    parse_dump(&a, "IDENT:main :: ( ) { IDENT:puts ( STRING:x ) ;", &errors);
    CHECK_STR(errors, "1:21: expected '}', found end of file\n");
    arena_free(&a);
}

TEST(lexer_errors_are_not_reported_twice) {
    // The lexer already reported the bad token; the parser stays quiet about
    // it and skips the statement.
    Arena a = arena_make();
    Token_List *list = toks("IDENT:main :: ( ) { IDENT:puts ( INT:0 ) ; } | IDENT:ok :: ( ) { }");
    list->tokens[7].kind = TOKEN_ERROR;  // the INT
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc main (params) (block (error)))\n(proc ok (params) (block))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(broken_declaration_keeps_the_name_it_starts_with) {
    // A ':' for '::' still looks like a declaration of greet: the entry keeps
    // the name, so the call to greet isn't reported as unknown too.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a, "IDENT:greet : ( ) { } | IDENT:main :: ( ) { IDENT:greet ( ) ; }", &errors);
    CHECK_STR(errors, "1:3: expected '::', found ':'\n");
    CHECK_STR(dump, "(broken greet)\n(proc main (params) (block (call greet)))\n");
    arena_free(&a);
}

TEST(broken_declaration_without_a_name) {
    // A stray '}' starts no name: the entry has none, and says so.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a, "} | IDENT:main :: ( ) { }", &errors);
    CHECK_STR(errors, "1:1: expected identifier, found '}'\n");
    CHECK_STR(dump, "(broken)\n(proc main (params) (block))\n");
    arena_free(&a);
}

TEST(stray_tokens_before_a_name_are_skipped) {
    // '*greet ::' is greet's declaration with something stray in front: the
    // parser reports the stray token and parses greet whole, so its body is
    // checked and calls to it aren't unknown. The stray token was no
    // declaration, so it leaves no entry.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a, "IDENT:main :: ( ) { IDENT:greet ( ) ; } | * IDENT:greet :: ( ) { IDENT:g ( ) ; }",
                             &errors);
    CHECK_STR(errors, "2:1: expected identifier, found '*'\n");
    CHECK_STR(dump, "(proc main (params) (block (call greet)))\n(proc greet (params) (block (call g)))\n");

    // A character the lexer refused ('@greet') is skipped the same way,
    // and the lexer's message is the only one.
    Token_List *list = toks("* IDENT:greet :: ( ) { }");
    list->tokens[0].kind = TOKEN_ERROR;
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc greet (params) (block))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(a_declaration_inside_a_broken_one_is_not_a_fresh_start) {
    // Once a signature or a body has begun, a 'x ::' on the same line is
    // inside it, not a declaration after stray tokens: one message, and
    // greet's entry.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a, "IDENT:greet : ( ) { IDENT:x :: INT:5 ; } | IDENT:main :: ( ) { }", &errors);
    CHECK_STR(errors, "1:3: expected '::', found ':'\n");
    CHECK_STR(dump, "(broken greet)\n(proc main (params) (block))\n");
    arena_free(&a);
}

TEST(a_name_a_failed_declaration_read_is_not_a_fresh_start) {
    // A name followed by '::' that a failed global read as its type or value
    // (`l: W ::`, typed half way, issue #322) is the global's, not a
    // declaration stray tokens hid: the recovery doesn't resume there. One
    // message, at the '::', and the global's entry keeps its name; a
    // declaration later on the line, after what the global read, is still
    // read whole, one at the very token the global stopped at too (`x := 1
    // f ::`). A global later on the line is read by itself, so a '::' after
    // its type is its own mistake, said once, and it keeps its name too,
    // after a failed global or stray tokens alike; but not a name followed
    // by ':' that the failed global read itself (`x: W : 5;`), which is the
    // global's as W '::' is. A #run's or an #if's expression that read the
    // name is a stray directive in front of a declaration, as a stray '*'
    // is: the declaration is read whole, from its name, its own errors too
    // (`#run N :: ;`), a global too (`#run g: int = 5;`). A #run whose name
    // is on the next line isn't resumed at, as the search keeps to the line:
    // main is lost, but nothing crashes. A member's name after a '.' is no
    // declaration's (`#run a.b ::`), nor is a for's named iterator, as a '}'
    // too many leaves a body's for at the top level: one message each. A
    // stray '.' in front of a declaration is skipped as a stray '*' is, one
    // a #run read too (`#run .f ::`), and one later on the line after no
    // name (`x: W :: 5; .f ::`, `* * .f ::`); so is the qualifying name of a
    // declaration written as a method (`Vec2.add ::`), whose uses are known.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
    };
    Case cases[] = {
        {"l:W::\n", "1:4: expected ';', found '::'\n", "(broken l)\n"},
        {"main :: () {}\nx: W ::\n", "2:6: expected ';', found '::'\n", "(proc main (params) (block))\n(broken x)\n"},
        {"x: int :: ;\n", "1:8: expected ';', found '::'\n", "(broken x)\n"},
        {"x := W :: 5;\n", "1:8: expected ';', found '::'\n", "(broken x)\n"},
        {"x: Basic.T :: 5;\n", "1:12: expected ';', found '::'\n", "(broken x)\n"},
        {"x: [W :: 5]int;\n", "1:7: expected ']', found '::'\n", "(broken x)\n"},
        {"y: W :: 5; f :: () {}\n", "1:6: expected ';', found '::'\n", "(broken y)\n(proc f (params) (block))\n"},
        {"x := 1 f :: () {}\n", "1:8: expected ';', found identifier 'f'\n", "(broken x)\n(proc f (params) (block))\n"},
        {"x := 1 y: int = 2;\n", "1:8: expected ';', found identifier 'y'\n", "(broken x)\n(var y int (int 2))\n"},
        {"x: W :: 5; y: V :: 6;\n", "1:6: expected ';', found '::'\n1:17: expected ';', found '::'\n",
         "(broken x)\n(broken y)\n"},
        {"counter: int = 1 2; y: V :: 6;\n",
         "1:18: expected ';', found integer literal\n1:26: expected ';', found '::'\n", "(broken counter)\n(broken y)\n"},
        {"*greet: W :: 5;\n", "1:1: expected identifier, found '*'\n1:11: expected ';', found '::'\n",
         "(broken greet)\n"},
        {"x: W :: 5; y := V :: 6;\n", "1:6: expected ';', found '::'\n1:19: expected ';', found '::'\n",
         "(broken x)\n(broken y)\n"},
        {"x: W : 5; y: int = 2;\n", "1:6: expected ';', found ':'\n", "(broken x)\n(var y int (int 2))\n"},
        {"x := 1 + y: int = 2;\n", "1:11: expected ';', found ':'\n", "(broken x)\n"},
        {"x: W : 5;\n", "1:6: expected ';', found ':'\n", "(broken x)\n"},
        {"#run g: int = 5;\n", "1:7: expected ';', found ':'\n", "(var g int (int 5))\n"},
        {"#if g: int = 5;\n", "1:6: expected '{', found ':'\n", "(var g int (int 5))\n"},
        {"#run main :: () {}\n", "1:11: expected ';', found '::'\n", "(proc main (params) (block))\n"},
        {"#if main :: () {}\n", "1:10: expected '{', found '::'\n", "(proc main (params) (block))\n"},
        {"#run N :: ;\n", "1:8: expected ';', found '::'\n1:11: expected an expression, found ';'\n", "(broken N)\n"},
        {"#run\nmain :: () {}\n", "2:6: expected ';', found '::'\n", "(broken)\n"},
        {"#run a.b :: 1;\n", "1:10: expected ';', found '::'\n", "(broken)\n"},
        {"* a.b :: 1;\n", "1:1: expected identifier, found '*'\n", "(broken)\n"},
        {".f :: () {}\n", "1:1: expected identifier, found '.'\n", "(proc f (params) (block))\n"},
        {"main :: () { f(); }\n.f :: () {}\n", "2:1: expected identifier, found '.'\n",
         "(proc main (params) (block (call f)))\n(proc f (params) (block))\n"},
        {"* .f :: () {}\n", "1:1: expected identifier, found '*'\n", "(proc f (params) (block))\n"},
        {"#run .f :: () {}\n", "1:9: expected ';', found '::'\n", "(proc f (params) (block))\n"},
        {"x: W :: 5; .f :: () {}\n", "1:6: expected ';', found '::'\n", "(broken x)\n(proc f (params) (block))\n"},
        {"* * .f :: () {}\n", "1:1: expected identifier, found '*'\n", "(proc f (params) (block))\n"},
        {"Vec2.N :: 5;\n", "1:5: expected '::', found '.'\n", "(const N (int 5))\n"},
        {"#if OS == .WINDOWS :: 2; } else { k :: 3; }\n", "1:20: expected '{', found '::'\n", "(broken)\n"},
        {"main :: () {}\n    for i: xs { }\n", "2:5: expected identifier, found 'for'\n",
         "(proc main (params) (block))\n(broken)\n"},
        {"x := 1 for i: xs { }\n", "1:8: expected ';', found 'for'\n", "(broken x)\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        token_list_free(list);
    }
    CHECK_STR(check_source(&a,
                           "Vec2 :: struct { x: int; }\n"
                           "Vec2.add :: (a: int) -> int { return a; }\n"
                           "main :: () { n := add(1); v: Vec2; }\n"),
              "2:5: expected '::', found '.'\n");
    arena_free(&a);
}

TEST(a_directive_where_the_name_goes_keeps_the_name) {
    // '#greet ::' is greet's declaration with a stray '#', which the lexer
    // made a directive of: the entry is named greet.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a, "#greet :: ( ) { } | IDENT:main :: ( ) { IDENT:greet ( ) ; }", &errors);
    CHECK_STR(errors, "1:1: expected identifier, found directive\n");
    CHECK_STR(dump, "(broken greet)\n(proc main (params) (block (call greet)))\n");
    arena_free(&a);
}

// Parses a broken declaration of greet followed by main calling it, and
// checks greet's entry kept its name and the parse error is `error`.
static void check_named_broken_greet(Arena *a, const char *greet, const char *error) {
    String errors;
    String dump = parse_dump(a, string_cstr(a, string_printf(a, "%s | IDENT:main :: ( ) { IDENT:greet ( ) ; }", greet)),
                             &errors);
    CHECK_STR(errors, error);
    CHECK_STR(dump, "(broken greet)\n(proc main (params) (block (call greet)))\n");
}

TEST(a_mistyped_declaration_keeps_its_name) {
    // What can only be greet's declaration, written wrong, keeps the name:
    // the '::' left out (a C habit), a variable's ':=' or '=' for it, or a
    // stray token between the name and the '::'.
    Arena a = arena_make();
    check_named_broken_greet(&a, "IDENT:greet ( ) { }", "1:3: expected '::', found '('\n");
    check_named_broken_greet(&a, "IDENT:greet := ( ) { }", "1:3: expected '::', found ':='\n");
    check_named_broken_greet(&a, "IDENT:greet = ( ) { }", "1:3: expected '::', found '='\n");
    check_named_broken_greet(&a, "IDENT:greet * :: ( ) { }", "1:3: expected '::', found '*'\n");
    // Without its '::', a signature is still told from a call by what comes
    // before any ';': a return type, or a directive.
    check_named_broken_greet(&a, "IDENT:greet ( IDENT:s : * IDENT:u8 ) -> IDENT:s32 #foreign IDENT:libc ;",
                             "1:3: expected '::', found '('\n");
    check_named_broken_greet(&a, "IDENT:greet ( ) #foreign IDENT:libc ;", "1:3: expected '::', found '('\n");
    // What follows the ')' decides, wherever the lines break: the return
    // type's '->', or the body's '{' on the next line, or parameters over
    // two lines.
    check_named_broken_greet(&a, "IDENT:greet ( ) -> IDENT:s32 | { }", "1:3: expected '::', found '('\n");
    check_named_broken_greet(&a, "IDENT:greet ( ) | { }", "1:3: expected '::', found '('\n");
    check_named_broken_greet(&a, "IDENT:greet ( IDENT:s : * IDENT:u8 , | IDENT:n : IDENT:s32 ) { }",
                             "1:3: expected '::', found '('\n");
    arena_free(&a);
}

TEST(a_name_is_kept_only_where_a_declaration_could_be) {
    // A stray call outside any body names nothing: 'foo(' can't begin foo's
    // declaration, and naming it would hide the unknown foo everywhere else.
    Arena a = arena_make();
    String errors;
    String dump = parse_dump(&a, "IDENT:main :: ( ) { } | IDENT:foo ( STRING:x ) ;", &errors);
    CHECK_STR(errors, "2:3: expected '::', found '('\n");
    CHECK_STR(dump, "(proc main (params) (block))\n(broken)\n");
    // Its ';' comes first, so a block after it on the line doesn't make it
    // a signature.
    dump = parse_dump(&a, "IDENT:main :: ( ) { } | IDENT:foo ( ) ; { }", &errors);
    CHECK_STR(errors, "2:3: expected '::', found '('\n");
    CHECK_STR(dump, "(proc main (params) (block))\n(broken)\n");
    // A directive inside the parentheses is an argument, not a signature's
    // #foreign: what follows the ')' is a ';'.
    dump = parse_dump(&a, "IDENT:main :: ( ) { } | IDENT:foo ( #run ) ;", &errors);
    CHECK_STR(errors, "2:3: expected '::', found '('\n");
    CHECK_STR(dump, "(proc main (params) (block))\n(broken)\n");
    // A call with its ';' left out, at the end of the file or before the
    // next declaration, is still a call.
    dump = parse_dump(&a, "IDENT:main :: ( ) { } | IDENT:foo ( STRING:x )", &errors);
    CHECK_STR(errors, "2:3: expected '::', found '('\n");
    CHECK_STR(dump, "(proc main (params) (block))\n(broken)\n");
    dump = parse_dump(&a, "IDENT:foo ( STRING:x ) | IDENT:main :: ( ) { }", &errors);
    CHECK_STR(errors, "1:3: expected '::', found '('\n");
    CHECK_STR(dump, "(broken)\n(proc main (params) (block))\n");
    // Parentheses never closed: no signature to see, so no name.
    dump = parse_dump(&a, "IDENT:foo ( STRING:x | IDENT:main :: ( ) { }", &errors);
    CHECK_STR(dump, "(broken)\n(proc main (params) (block))\n");
    // The search for the ')' stops at the next declaration: a stray ')'
    // and '{' after main don't close foo's '(' and make it a signature.
    dump = parse_dump(&a, "IDENT:foo ( STRING:x | IDENT:main :: ( ) { } | ) { }", &errors);
    CHECK_STR(dump, "(broken)\n(proc main (params) (block))\n(broken)\n");

    // A token the lexer refused right after the name ('greet @:: ...') may
    // be a mistyped '::': the name is kept.
    Token_List *list = toks("IDENT:greet :: ( ) { }");
    list->tokens[1].kind = TOKEN_ERROR;
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file), "(broken greet)\n");
    token_list_free(list);
    arena_free(&a);
}

// Milestone 2a (issue #33): expressions with operators, local declarations,
// assignments and return. These lex real source with src() (helpers.cpp).

// Parses `text`; returns the dump, and the errors through `errors`.
static String parse_src(Arena *a, const char *text, String *errors) {
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, a, &list->diag);
    String dump = ast_dump(a, file);
    *errors = messages(a, &list->diag);
    token_list_free(list);
    return dump;
}

// The statements `body` parses to, as the dump of the block holding them:
// body is the inside of f :: () { ... }, starting on line 2, column 5 (so an
// error at the body's first token is at 2:5). When f doesn't parse, the
// whole dump.
static String body_dump(Arena *a, const char *body, String *errors) {
    String text = string_printf(a, "f :: () {\n    %s\n}\n", body);
    String dump = parse_src(a, string_cstr(a, text), errors);
    // "(proc f (params) (block ...))\n" -> "(block ...)"
    const char *prefix = "(proc f (params) ";
    s64 n = (s64)strlen(prefix);
    if (dump.count < n + 2 || memcmp(dump.data, prefix, (size_t)n) != 0) return dump;
    return string_slice(dump, n, dump.count - n - 2);
}

TEST(pratt_precedence) {
    // * and << bind tighter than + and |, and operators of one level group
    // from the left: ((a + ((b * c) << 2)) | d).
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "a + b * c << 2 | d;", &errors),
              "(block (binary | (binary + (name a) (binary << (binary * (name b) (name c)) (int 2))) (name d)))");
    CHECK_STR(errors, "");
    // & is a multiplication (level 5), ^ an addition (level 4), as in Go.
    CHECK_STR(body_dump(&a, "a ^ b & c >> 1;", &errors),
              "(block (binary ^ (name a) (binary >> (binary & (name b) (name c)) (int 1))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(binary_operators_associate_left) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "a - b - c;", &errors), "(block (binary - (binary - (name a) (name b)) (name c)))");
    CHECK_STR(body_dump(&a, "a << b << c;", &errors), "(block (binary << (binary << (name a) (name b)) (name c)))");
    // Parentheses group otherwise, and add no node.
    CHECK_STR(body_dump(&a, "a - (b - c);", &errors), "(block (binary - (name a) (binary - (name b) (name c))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(unary_binds_tighter_than_binary) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "-a * ~b;", &errors), "(block (binary * (unary - (name a)) (unary ~ (name b))))");
    CHECK_STR(body_dump(&a, "- -a;", &errors), "(block (unary - (unary - (name a))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(calls_bind_tightest) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "-f(x) + 1;", &errors), "(block (binary + (unary - (call f (name x))) (int 1)))");
    CHECK_STR(body_dump(&a, "g(a + b, -c);", &errors),
              "(block (call g (binary + (name a) (name b)) (unary - (name c))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_local_declarations) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "x : int = 5; y := x; w : int = ---; z : u8; N :: 10;", &errors),
              "(block (var x int (int 5)) (var y _ (name x)) (var w int ---) (var z u8) (const N (int 10)))");
    CHECK_STR(errors, "");
    // A constant's value in parentheses is an expression, not a procedure's
    // parameters: no '{', '->' or directive follows its ')'.
    CHECK_STR(body_dump(&a, "N :: (2 + 3) * 4;", &errors),
              "(block (const N (binary * (binary + (int 2) (int 3)) (int 4))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_assignments) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "x = 1; x += 2; x <<= 1;", &errors),
              "(block (assign = (name x) (int 1)) (assign += (name x) (int 2)) (assign <<= (name x) (int 1)))");
    CHECK_STR(body_dump(&a, "x -= 1; x *= 2; x &= 3; x |= 4; x ^= 5; x >>= 6;", &errors),
              "(block (assign -= (name x) (int 1)) (assign *= (name x) (int 2)) (assign &= (name x) (int 3)) "
              "(assign |= (name x) (int 4)) (assign ^= (name x) (int 5)) (assign >>= (name x) (int 6)))");
    // Anything can be on the left as far as the parser is concerned; the
    // checker says what can be assigned to.
    CHECK_STR(body_dump(&a, "f() = 1;", &errors), "(block (assign = (call f) (int 1)))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_return_and_nested_blocks) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "f :: () -> s32 {\n"
                        "    { x := 1; { return x + 1; } }\n"
                        "    return;\n"
                        "}\n",
                        &errors),
              "(proc f (params) (returns s32) (block (block (var x _ (int 1)) (block (return (binary + (name x) "
              "(int 1))))) (return)))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(a_block_knows_where_it_ends) {
    // Its '}': where the checker says a procedure reaches its end.
    Arena a = arena_make();
    Token_List *list = src("f :: () {\n    x := 1;\n  }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Block *body = file->procs[0]->body;
    CHECK(body != nullptr);
    if (body) {
        CHECK_EQ(body->end.line, 3);
        CHECK_EQ(body->end.col, 3);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(uninitialised_without_a_type) {
    // --- leaves a variable as it is, so there's no value to infer its type
    // from.
    Arena a = arena_make();
    String errors;
    body_dump(&a, "x := ---;", &errors);
    CHECK_STR(errors, "2:10: '---' needs a type, as in x : int = ---;\n");
    arena_free(&a);
}

TEST(local_procedure_is_reported) {
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "main :: () {\n"
                            "    helper :: () { }\n"
                            "}\n"
                            "g :: () { }\n",
                            &errors);
    CHECK_STR(errors, "2:5: procedures can only be declared at the top level, for now\n");
    // The statement is given up, its braces with it, and main kept; helper
    // is a constant with no value, so its uses say nothing more.
    CHECK_STR(dump, "(proc main (params) (block (const helper (error))))\n(proc g (params) (block))\n");
    arena_free(&a);
}

TEST(recovery_skips_the_rest_of_a_body) {
    // After an error in a body, the statement alone is given up, and the
    // rest of the body read: an indented 'N ::' further down is a local
    // constant inside it, not the next declaration. One message.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "f :: () {\n"
                            "    x := ;\n"
                            "    N :: 5;\n"
                            "    y := N;\n"
                            "}\n"
                            "g :: () { }\n",
                            &errors);
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n");
    CHECK_STR(dump,
              "(proc f (params) (block (var x _ (error)) (const N (int 5)) (var y _ (name N))))\n"
              "(proc g (params) (block))\n");
    arena_free(&a);
}

TEST(missing_operand_is_reported) {
    Arena a = arena_make();
    String errors;
    body_dump(&a, "x := a + ;", &errors);
    CHECK_STR(errors, "2:14: expected an expression, found ';'\n");
    body_dump(&a, "x = ;", &errors);
    CHECK_STR(errors, "2:9: expected an expression, found ';'\n");
    body_dump(&a, "return 1 2;", &errors);
    CHECK_STR(errors, "2:14: expected ';', found integer literal\n");
    arena_free(&a);
}

// Milestone 2a (issue #34): bools, comparisons and logic, if, while, for,
// break and continue.

TEST(parses_if_else_chain) {
    // else if is an if as the else part: the chain nests to the right.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "if c { f(); } else if d { g(); } else { h(); }", &errors),
              "(block (if (name c) (block (call f)) (if (name d) (block (call g)) (block (call h)))))");
    CHECK_STR(errors, "");
    // No else; parentheses around a condition are only a parenthesised
    // expression.
    CHECK_STR(body_dump(&a, "if (a) { } if b { x = 1; }", &errors),
              "(block (if (name a) (block)) (if (name b) (block (assign = (name x) (int 1)))))");
    CHECK_STR(errors, "");
    // The bodies are always blocks in braces (spec 6.1).
    body_dump(&a, "if a f();", &errors);
    CHECK_STR(errors, "2:10: expected '{', found identifier 'f'\n");
    body_dump(&a, "if a { } else f();", &errors);
    CHECK_STR(errors, "2:19: expected '{', found identifier 'f'\n");
    arena_free(&a);
}

TEST(parses_while_and_for) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "while i < 10 { i += 1; break; }", &errors),
              "(block (while (binary < (name i) (int 10)) (block (assign += (name i) (int 1)) (break))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "for 0..9 { continue; } while true { }", &errors),
              "(block (for it (int 0) (int 9) (block (continue))) (while (bool true) (block)))");
    CHECK_STR(errors, "");
    // The ends are whole expressions: '..' binds looser than any operator.
    CHECK_STR(body_dump(&a, "for a + 1..f(b) * 2 { }", &errors),
              "(block (for it (binary + (name a) (int 1)) (binary * (call f (name b)) (int 2)) (block)))");
    CHECK_STR(errors, "");
    body_dump(&a, "break", &errors);
    CHECK_STR(errors, "3:1: expected ';', found '}'\n");
    arena_free(&a);
}

// The for loop that is the first statement of f's body in `text`, or null
// (after a failed check) when there's none.
static Ast_For *first_loop(Arena *a, const char *text, Token_List **list) {
    *list = src(text);
    Ast_File *file = parse((*list)->tokens, a, &(*list)->diag);
    CHECK_STR(messages(a, &(*list)->diag), "");
    Ast_Block *body = file->procs[0]->body;
    bool found = body && body->statements.count && body->statements[0]->kind == AST_FOR;
    CHECK(found);
    return found ? (Ast_For *)body->statements[0] : nullptr;
}

TEST(for_with_named_iterator) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "for i: a..b { g(i, it_index); }", &errors),
              "(block (for i (name a) (name b) (block (call g (name i) (name it_index)))))");
    CHECK_STR(errors, "");
    // The iterator is at its name; it and it_index are read-only variables
    // the loop declares.
    Token_List *list;
    Ast_For *loop = first_loop(&a, "f :: () {\n    for i: a..b { }\n}\n", &list);
    if (loop) {
        CHECK_STR(loop->iterator->name, "i");
        CHECK_EQ(loop->iterator->pos.col, 9);
        CHECK(loop->iterator->is_iterator);
        CHECK_STR(loop->index->name, "it_index");
        CHECK(loop->index->is_iterator);
        CHECK_EQ(loop->dots.col, 13);
    }
    token_list_free(list);
    // Without a name, the iterator is it, at the 'for'.
    loop = first_loop(&a, "f :: () {\n    for 1..2 { }\n}\n", &list);
    if (loop) {
        CHECK_STR(loop->iterator->name, "it");
        CHECK_EQ(loop->iterator->pos.col, 5);
        CHECK(loop->iterator->is_iterator);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(for_without_dots_goes_over_a_sequence) {
    // An expression with no '..' after it, then the body: what the loop goes
    // over (an array or a view, issue #59). Whether it is one is the
    // checker's to say, so `for 10 { }` parses.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "for 10 { }", &errors), "(block (for it (int 10) (block)))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "for i: n + 1 { }", &errors), "(block (for i (binary + (name n) (int 1)) (block)))");
    CHECK_STR(errors, "");
    body_dump(&a, "for 0.. { }", &errors);
    CHECK_STR(errors, "2:13: expected an expression, found '{'\n");
    arena_free(&a);
}

TEST(for_with_a_mistyped_iterator) {
    // A name, then neither '..' nor the body's '{': the ':' of a named
    // iterator is missing, or another language's `in` took its place. The
    // message shows the form, at what came instead of the ':' (issue #52).
    // Anything else that isn't '..' or '{' is "expected '..' or the loop's '{'".
    Arena a = arena_make();
    String errors;
    body_dump(&a, "for i 0..9 { }", &errors);
    CHECK_STR(errors, "2:11: expected ':' after the iterator's name, as in for i: 0..9\n");
    body_dump(&a, "for x in 0..9 { }", &errors);
    CHECK_STR(errors, "2:11: expected ':' after the iterator's name, as in for i: 0..9\n");
    body_dump(&a, "for x := 0..9 { }", &errors);
    CHECK_STR(errors, "2:11: expected ':' after the iterator's name, as in for i: 0..9\n");
    body_dump(&a, "for 0 9 { }", &errors);
    CHECK_STR(errors, "2:11: expected '..' or the loop's '{', found integer literal\n");
    body_dump(&a, "for i: x y { }", &errors);
    CHECK_STR(errors, "2:14: expected '..' or the loop's '{', found identifier 'y'\n");
    arena_free(&a);
}

TEST(comparison_precedence) {
    // Go's levels (spec 6.1): || loosest, then &&, then the comparisons,
    // then + and *; all left-associative.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "a + 1 < b && c == d || e;", &errors),
              "(block (binary || (binary && (binary < (binary + (name a) (int 1)) (name b)) (binary == (name c) "
              "(name d))) (name e)))");
    CHECK_STR(errors, "");
    // Unlike C, x & 1 == 0 is (x & 1) == 0: & is a multiplication.
    CHECK_STR(body_dump(&a, "x & 1 == 0;", &errors), "(block (binary == (binary & (name x) (int 1)) (int 0)))");
    // The comparisons are one level, grouping from the left like the rest
    // (the checker then finds that a bool doesn't order).
    CHECK_STR(body_dump(&a, "a <= b != c >= d;", &errors),
              "(block (binary >= (binary != (binary <= (name a) (name b)) (name c)) (name d)))");
    CHECK_STR(body_dump(&a, "a || b || c && d;", &errors),
              "(block (binary || (binary || (name a) (name b)) (binary && (name c) (name d))))");
    CHECK_STR(body_dump(&a, "a > b; a >= b; a != b;", &errors),
              "(block (binary > (name a) (name b)) (binary >= (name a) (name b)) (binary != (name a) (name b)))");
    // ! is a prefix operator, binding tighter than any binary one.
    CHECK_STR(body_dump(&a, "!a && !!b;", &errors),
              "(block (binary && (unary ! (name a)) (unary ! (unary ! (name b)))))");
    CHECK_STR(body_dump(&a, "x := true; y : bool = false;", &errors),
              "(block (var x _ (bool true)) (var y bool (bool false)))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

// Milestone 2a (issue #35): division, remainder and casts.

TEST(parses_division_and_casts) {
    // / and % bind as * does (level 5, Go's), and a cast is a prefix
    // operator: it takes only the operand right after it.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "cast(u8) a / b % c;", &errors),
              "(block (binary % (binary / (cast u8 (name a)) (name b)) (name c)))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "a + b / c - d % e;", &errors),
              "(block (binary - (binary + (name a) (binary / (name b) (name c))) (binary % (name d) (name e))))");
    CHECK_STR(body_dump(&a, "x /= 2; x %= 3;", &errors),
              "(block (assign /= (name x) (int 2)) (assign %= (name x) (int 3)))");
    // Parentheses make the cast take a whole expression, and a cast binds
    // looser than a call: cast(*u8) f(x) casts the call's value.
    CHECK_STR(body_dump(&a, "y := cast(s32) (n % 10) + 48;", &errors),
              "(block (var y _ (binary + (cast s32 (binary % (name n) (int 10))) (int 48))))");
    CHECK_STR(body_dump(&a, "cast(*u8) f(x); -cast(int) -b;", &errors),
              "(block (cast (ptr u8) (call f (name x))) (unary - (cast int (unary - (name b)))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(cast_trunc) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "y := cast,trunc(u8) x;", &errors), "(block (var y _ (cast,trunc u8 (name x))))");
    CHECK_STR(errors, "");
    // The cast's node is at 'cast', where messages about it point.
    Token_List *list = src("f :: () {\n    y := cast,trunc(u8) x;\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    Ast_Block *body = file->procs[0]->body;  // null if f didn't parse
    Ast *value = body ? ((Ast_Var *)body->statements[0])->value : nullptr;
    CHECK(value && value->kind == AST_CAST);
    if (value && value->kind == AST_CAST) {
        Ast_Cast *cast = (Ast_Cast *)value;
        CHECK(cast->is_trunc);
        CHECK_EQ(cast->pos.col, 10);
        CHECK_EQ(cast->start.col, 10);
        CHECK_STR(cast->type_expr->name, "u8");
    }
    token_list_free(list);
    // What a cast needs: its type in parentheses, then a value.
    body_dump(&a, "y := cast u8 x;", &errors);
    CHECK_STR(errors, "2:15: expected '(', found identifier 'u8'\n");
    body_dump(&a, "y := cast(u8);", &errors);
    CHECK_STR(errors, "2:18: expected an expression, found ';'\n");
    body_dump(&a, "y := cast,(u8) x;", &errors);
    CHECK_STR(errors, "2:15: expected identifier, found '('\n");
    arena_free(&a);
}

TEST(unknown_cast_modifier) {
    Arena a = arena_make();
    String errors;
    body_dump(&a, "y := cast,foo(u8) x;", &errors);
    CHECK_STR(errors, "2:15: unknown cast modifier 'foo'; the one there is is 'trunc'\n");
    arena_free(&a);
}

// Milestone 2a (issue #36): several results, several names or targets
// receiving them, and globals and constants at the top level.

TEST(parses_several_results) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "divmod :: (a: int, b: int) -> int, int {\n"
                        "    q := a / b;\n"
                        "    r := a % b;\n"
                        "    return q, r;\n"
                        "}\n",
                        &errors),
              "(proc divmod (params (a int) (b int)) (returns int int) (block (var q _ (binary / (name a) (name b))) "
              "(var r _ (binary % (name a) (name b))) (return (name q) (name r))))\n");
    CHECK_STR(errors, "");
    // The results' list ends at the body's '{' or the directive; a foreign
    // one with two is the checker's to refuse.
    CHECK_STR(parse_src(&a, "pair :: () -> s32, *u8 #foreign libc;\n", &errors),
              "(proc pair (params) (returns s32 (ptr u8)) (foreign libc))\n");
    CHECK_STR(errors, "");
    // Each value of a return is a whole expression.
    CHECK_STR(body_dump(&a, "return a + 1, f(b, c), -d;", &errors),
              "(block (return (binary + (name a) (int 1)) (call f (name b) (name c)) (unary - (name d))))");
    CHECK_STR(errors, "");
    parse_src(&a, "f :: () -> int, { }\n", &errors);
    CHECK_STR(errors, "1:17: expected a type, found '{'\n");
    body_dump(&a, "return a,;", &errors);
    CHECK_STR(errors, "2:14: expected an expression, found ';'\n");
    arena_free(&a);
}

TEST(parses_multi_var_and_multi_assign) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "q, r := divmod(7, 2);", &errors),
              "(block (multi-var (q r) (call divmod (int 7) (int 2))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "a, b = swap(a, b);", &errors),
              "(block (assign = ((name a) (name b)) (call swap (name a) (name b))))");
    CHECK_STR(errors, "");
    // Three names; one name is still an ordinary declaration or assignment.
    CHECK_STR(body_dump(&a, "x, y, z := f(); x := 1; x = 2;", &errors),
              "(block (multi-var (x y z) (call f)) (var x _ (int 1)) (assign = (name x) (int 2)))");
    CHECK_STR(errors, "");
    // The names are variables, each at its own name; the node is at the
    // first.
    Token_List *list = src("f :: () {\n    q, r := g();\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    Ast_Block *body = file->procs[0]->body;
    Ast *s = body ? body->statements[0] : nullptr;
    CHECK(s && s->kind == AST_MULTI_VAR);
    if (s && s->kind == AST_MULTI_VAR) {
        Ast_Multi_Var *multi = (Ast_Multi_Var *)s;
        CHECK_EQ(multi->pos.col, 5);
        CHECK_EQ(multi->vars.count, 2);
        CHECK_STR(multi->vars[1]->name, "r");
        CHECK_EQ(multi->vars[1]->pos.col, 8);
        CHECK(multi->vars[1]->kind == AST_VAR && !multi->vars[1]->value);
    }
    token_list_free(list);
    // Several targets take only '=': a compound operator has one.
    body_dump(&a, "a, b += f();", &errors);
    CHECK_STR(errors, "2:10: expected '=', found '+='\n");
    body_dump(&a, "a, b;", &errors);
    CHECK_STR(errors, "2:9: expected '=', found ';'\n");
    // '---' has no type to give the names.
    body_dump(&a, "a, b := ---;", &errors);
    CHECK_STR(errors, "2:13: '---' needs a type, as in x : int = ---;\n");
    // Only names can be declared: a target that isn't one makes an
    // assignment, which ':=' isn't.
    body_dump(&a, "a, f() := g();", &errors);
    CHECK_STR(errors, "2:12: expected '=', found ':='\n");
    // Several values come only from a call (spec 6.7): a Go-style swap, or
    // a list of values, gets the checker's message for `a, b = b;`, at the
    // first value, not "expected ';'" at its comma (issue #52).
    body_dump(&a, "a, b = b, a;", &errors);
    CHECK_STR(errors, "2:12: only a call can give several values, as in q, r := divmod(7, 2);\n");
    body_dump(&a, "c, d := 1, 2;", &errors);
    CHECK_STR(errors, "2:13: only a call can give several values, as in q, r := divmod(7, 2);\n");
    arena_free(&a);
}

TEST(parses_globals_and_constants) {
    Arena a = arena_make();
    String errors;
    Token_List *list = src("counter : int;\n"
                           "LIMIT :: 100;\n"
                           "start := LIMIT - 1;\n"
                           "flag : bool = true;\n"
                           "junk : u8 = ---;\n"
                           "main :: () { }\n"
                           "N :: -1;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    // Procedures and globals together, in source order.
    CHECK_STR(ast_dump(&a, file),
              "(var counter int)\n"
              "(const LIMIT (int 100))\n"
              "(var start _ (binary - (name LIMIT) (int 1)))\n"
              "(var flag bool (bool true))\n"
              "(var junk u8 ---)\n"
              "(proc main (params) (block))\n"
              "(const N (unary - (int 1)))\n");
    CHECK_EQ(file->procs.count, 1);
    CHECK_EQ(file->globals.count, 6);
    if (file->globals.count == 6) {
        CHECK(file->globals[0]->kind == AST_VAR && ((Ast_Var *)file->globals[0])->is_global);
        CHECK(file->globals[1]->kind == AST_CONST);
        CHECK(file->globals[4]->kind == AST_VAR && ((Ast_Var *)file->globals[4])->is_uninitialized);
    }
    token_list_free(list);
    // A local is no global.
    list = src("f :: () {\n    x := 1;\n}\n");
    file = parse(list->tokens, &a, &list->diag);
    Ast_Block *body = file->procs[0]->body;
    CHECK(body && !((Ast_Var *)body->statements[0])->is_global);
    token_list_free(list);
    // What a declaration needs is what it needs inside a body.
    parse_src(&a, "x := ---;\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:6: '---' needs a type, as in x : int = ---;\n");
    parse_src(&a, "x : int = 5\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "2:1: expected ';', found identifier 'main'\n");
    arena_free(&a);
}

TEST(parenthesised_constant_isnt_a_procedure) {
    // After '::', '(' ')' or '(' IDENT ':' starts a procedure's parameters;
    // any other '(' starts a constant's value.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "N :: (1 + 2);\n"
                        "M :: (N) * 2;\n"
                        "f :: () { }\n"
                        "g :: (a: int) -> int { return a; }\n",
                        &errors),
              "(const N (binary + (int 1) (int 2)))\n"
              "(const M (binary * (name N) (int 2)))\n"
              "(proc f (params) (block))\n"
              "(proc g (params (a int)) (returns int) (block (return (name a))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(recovery_stops_at_a_global) {
    // After an error, a global variable's declaration in column 1 is the
    // next declaration, as a procedure's is: it's kept, so its uses aren't
    // unknown. Inside a body, a broken statement is given up alone, and an
    // indented local declared the same way is the next statement.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "f :: () {\n"
                            "    x := ;\n"
                            "    y : int;\n"
                            "}\n"
                            "counter : int;\n"
                            "start := 1;\n"
                            "main :: () { }\n",
                            &errors);
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n");
    CHECK_STR(dump,
              "(proc f (params) (block (var x _ (error)) (var y int)))\n(var counter int)\n(var start _ (int 1))\n"
              "(proc main (params) (block))\n");
    // A global that fails is a broken entry with its name, and the next one
    // is kept.
    dump = parse_src(&a, "counter : int = 1 2;\nstart := 1;\n", &errors);
    CHECK_STR(errors, "1:19: expected ';', found integer literal\n");
    CHECK_STR(dump, "(broken counter)\n(var start _ (int 1))\n");
    // Inside a body or a parameter list still open, a name in column 1
    // followed by ':' isn't a global, even right where the failed
    // declaration stopped: one error each, and no entry for y or b. In the
    // body, y is the statement after x's.
    dump = parse_src(&a, "main :: () {\nx := 1\ny : int;\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected ';', found identifier 'y'\n");
    CHECK_STR(dump, "(proc main (params) (block (var x _ (error)) (var y int)))\n");
    dump = parse_src(&a, "f :: (a: int\nb: int) { }\n", &errors);
    CHECK_STR(errors, "2:1: expected ')', found identifier 'b'\n");
    CHECK_STR(dump, "(broken f)\n");
    dump = parse_src(&a, "greet (s: *u8,\nn: s32) { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '::', found '('\n");
    CHECK_STR(dump, "(broken greet)\n");
    // A first parameter missing its ':' (IDENT IDENT, never an expression)
    // still opens a list, so its second line isn't a global.
    dump = parse_src(&a, "f :: (a int,\nb: int) { }\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:9: expected ')', found identifier 'int'\n");
    CHECK_STR(dump, "(broken f)\n(proc main (params) (block))\n");
    // Only a parameter list's parentheses count: a call's or a value's
    // never holds a name in column 1 followed by ':', so a global after
    // one whose ')' is missing is kept, at the top level or after a body;
    // in a body, the '}' still closes it.
    dump = parse_src(&a, "counter : int = f(1\nstart := 1;\n", &errors);
    CHECK_STR(errors, "2:1: expected ')', found identifier 'start'\n");
    CHECK_STR(dump, "(broken counter)\n(var start _ (int 1))\n");
    // A call's first argument may be a spread: a '(' then a '..' opens a
    // list only when the '..' is C's bare one, followed by ')' or ','.
    dump = parse_src(&a, "counter : int = f(..xs\nstart := 1;\n", &errors);
    CHECK_STR(errors, "2:1: expected ')', found identifier 'start'\n");
    CHECK_STR(dump, "(broken counter)\n(var start _ (int 1))\n");
    dump = parse_src(&a, "greet (..,\nn: s32) { }\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '::', found '('\n");
    CHECK_STR(dump, "(broken greet)\n(proc main (params) (block))\n");
    // Right after '::' or ':', where no spread can be, any '..' opens one.
    dump = parse_src(&a, "f :: (..int,\nn: int) { }\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: '..' needs a parameter before it, as in (format: *u8, ..)\n");
    CHECK_STR(dump, "(broken f)\n(proc main (params) (block))\n");
    dump = parse_src(&a, "t : (..int,\nn: int);\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:6: '..' must be the last parameter\n");
    CHECK_STR(dump, "(broken t)\n(proc main (params) (block))\n");
    dump = parse_src(&a, "N :: (1 + 2\nstart := 1;\n", &errors);
    CHECK_STR(errors, "2:1: expected ')', found identifier 'start'\n");
    CHECK_STR(dump, "(broken N)\n(var start _ (int 1))\n");
    dump = parse_src(&a, "main :: () {\n    puts(\"a\"\n}\ncounter := 1;\n", &errors);
    CHECK_STR(errors, "3:1: expected ')', found '}'\n");
    CHECK_STR(dump, "(proc main (params) (block (error)))\n(var counter _ (int 1))\n");
    // A body's '{' ends a parameter list, closed or not.
    dump = parse_src(&a, "f :: (a: int {\n}\nstart := 1;\n", &errors);
    CHECK_STR(errors, "1:14: expected ')', found '{'\n");
    CHECK_STR(dump, "(broken f)\n(var start _ (int 1))\n");
    arena_free(&a);
}

TEST(a_body_after_one_never_closed_reads_the_same) {
    // Whether nothing in the file closes a body's '{' decides how its
    // blocks' missing '}'s are found (never_closed). Each body here gets the
    // error it gets alone after one never closed too, and after another.
    Arena a = arena_make();
    struct Body {
        const char *text, *error;  // the error's place, from the body's first line
        s64 line;
    };
    const Body bodies[] = {
        {"f :: () {\n    if a {\n        b = 1;\n    }\n    c = 1;\n}\n", nullptr, 0},
        // A line left of its if's statements, but every block is closed.
        {"f :: () {\n    if a {\n        b = 1;\n    c = 1;\n    }\n}\n", nullptr, 0},
        // The if's '}' is missing: found at the line left of its statements.
        {"f :: () {\n    if a {\n        b = 1;\n    c = 1;\n}\n", ":5: expected '}', found identifier 'c'\n", 4},
        // An inner one's, which a line at the outer's column shows.
        {"f :: () {\n    while a {\n        if b {\n            c = 1;\n        d = 1;\n    }\n}\n",
         ":9: expected '}', found identifier 'd'\n", 5},
        {"f :: () {\n    s := \"}\";\n    {\n        b = 1;\n    }\n}\n", nullptr, 0},
    };
    const char *before[] = {"", "g :: () {\n    x := 1;\n", "g :: () {\n    x := 1;\nh :: () {\n    if x {\n"};
    const char *said_before[] = {"", "3:1: expected '}', found identifier 'f'\n",
                                 "3:1: expected '}', found identifier 'h'\n5:1: expected '}', found identifier 'f'\n"};
    s64 lines_before[] = {0, 2, 4};
    for (s64 i = 0; i < 3; i++) {
        for (const Body &body : bodies) {
            String errors;
            String text = string_printf(&a, "%s%se :: () { }\n", before[i], body.text);
            parse_src(&a, string_cstr(&a, text), &errors);
            String said = str(said_before[i]);
            if (body.error) {
                said = string_printf(&a, STR_FMT "%lld%s", STR_ARG(said), (long long)(lines_before[i] + body.line),
                                     body.error);
            }
            CHECK_STR(errors, string_cstr(&a, said));
        }
    }
    arena_free(&a);
}

TEST(recovery_keeps_the_globals_after_a_body_never_closed) {
    // A body left open (an if's '}' forgotten) reads the column-1 globals
    // after it as its own statements, until a procedure in column 1 ends
    // it. The body ends before them instead: the column-1 declarations
    // (IDENT ':', ':=' or '::') right before the end, at the body's own
    // level, are read again as globals. So one mistake is one message, at
    // the first of them, and their uses aren't unknown (issue #52).
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "main :: () {\n"
                           "    x := 1;\n"
                           "    if x == 1 {\n"
                           "        x = 2;\n"
                           "}\n"
                           "\n"
                           "counter : int;\n"
                           "start := 1;\n"
                           "f :: () { counter = start; }\n"),
              "7:1: expected '}', found identifier 'counter'\n");
    CHECK_STR(check_source(&a,
                           "puts :: (s: *u8) -> s32 #foreign libc;\n"
                           "main :: () {\n"
                           "    puts(\"x\");\n"
                           "\n"
                           "counter : int = 1;\n"
                           "other :: () {\n"
                           "    counter = 2;\n"
                           "}\n"),
              "5:1: expected '}', found identifier 'counter'\n");
    String errors;
    String dump = parse_src(&a, "main :: () {\n    x := 1;\ncounter : int;\nN :: 2;\nf :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'counter'\n");
    // main is kept, its statements before the run its body.
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n(var counter int)\n(const N (int 2))\n"
              "(proc f (params) (block))\n");
    // An inner block left open too: the globals are the inner block's last
    // statements, and the top level resumes at them all the same; both
    // blocks end there.
    dump = parse_src(&a, "main :: () {\n    if true {\n        x := 1;\ncounter : int;\nf :: () { }\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'counter'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (if (bool true) (block (var x _ (int 1))))))\n(var counter int)\n"
              "(proc f (params) (block))\n");
    // Only the run right before the end: a column-1 local followed by an
    // indented statement, or inside a closed block, stays the body's.
    dump = parse_src(&a, "main :: () {\nx := 1;\n    x = 2;\n    {\ny := 3;\n    }\ncounter : int;\nf :: () { }\n",
                     &errors);
    CHECK_STR(errors, "7:1: expected '}', found identifier 'counter'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1)) (assign = (name x) (int 2)) (block (var y _ (int 3)))))\n"
              "(var counter int)\n(proc f (params) (block))\n");
    // The end of the file ends a body the same way.
    dump = parse_src(&a, "main :: () {\n    x := 1;\ncounter : int;\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'counter'\n");
    CHECK_STR(dump, "(proc main (params) (block (var x _ (int 1))))\n(var counter int)\n");
    // With no such run, the message is where the body's end was found, as
    // in milestone 1.
    dump = parse_src(&a, "main :: () {\n    x := 1;\nf :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump, "(proc main (params) (block (var x _ (int 1))))\n(proc f (params) (block))\n");
    arena_free(&a);
}

TEST(a_broken_global_keeps_its_name) {
    // A global whose declaration fails keeps its name (a broken entry), so
    // its uses aren't unknown (issue #52): written C's way, a name and
    // then a type, two names in a row, which never begin an expression;
    // and with another declaration after it on the same line, which is
    // still parsed whole, written C's way or with '=' too.
    Arena a = arena_make();
    CHECK_STR(check_source(&a, "counter int = 0;\nmain :: () { counter = 1; }\n"),
              "1:9: expected '::', found identifier 'int'\n");
    CHECK_STR(check_source(&a, "counter int = 0; y: int = 3;\nmain :: () { counter = y; }\n"),
              "1:9: expected '::', found identifier 'int'\n");
    CHECK_STR(check_source(&a, "counter = 0; y: int = 3;\nmain :: () { counter = y; }\n"),
              "1:9: expected '::', found '='\n");
    CHECK_STR(check_source(&a, "counter int = 0; f :: () {}\nmain :: () { counter = 1; f(); }\n"),
              "1:9: expected '::', found identifier 'int'\n");
    CHECK_STR(check_source(&a,
                           "counter : int = 1 2; f :: () { counter = 3; }\n"
                           "main :: () { counter = 1; f(); }\n"),
              "1:19: expected ';', found integer literal\n");
    String errors;
    String dump = parse_src(&a, "start := 1 2; f :: () { }\n", &errors);
    CHECK_STR(errors, "1:12: expected ';', found integer literal\n");
    CHECK_STR(dump, "(broken start)\n(proc f (params) (block))\n");
    dump = parse_src(&a, "counter int = 0; y: int = 3;\n", &errors);
    CHECK_STR(errors, "1:9: expected '::', found identifier 'int'\n");
    CHECK_STR(dump, "(broken counter)\n(broken int)\n(var y int (int 3))\n");
    // A character the lexer refused after the name (`counter @ 0; f ::
    // ...`) is a C-style global's mistake too, when the declaration resumed
    // at comes later; the lexer reported it, so the parser says nothing.
    Token_List *list = toks("IDENT:counter + INT:0 ; IDENT:f :: ( ) { } | "
                            "IDENT:main :: ( ) { IDENT:counter = INT:1 ; }");
    list->tokens[1].kind = TOKEN_ERROR;
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(ast_dump(&a, file), "(broken counter)\n(proc f (params) (block))\n"
                                  "(proc main (params) (block (assign = (name counter) (int 1))))\n");
    check(file, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    token_list_free(list);
    // Names alone in front of the one declared each keep an entry (issue
    // #424): any of them may be the one meant.
    CHECK_STR(check_source(&a,
                           "Box x :: struct { n: int; }\nf y :: (b: Box) { }\na, b, c := 5;\n"
                           "main :: () { v: Box; f(v); a = b; }\n"),
              "1:5: expected '::', found identifier 'x'\n2:3: expected '::', found identifier 'y'\n"
              "3:2: expected '::', found ','\n");
    // So does a name with the '::' or more after it forgotten, before a
    // type's keyword, a '->' or a '{', but not one that begins a call.
    CHECK_STR(check_source(&a, "Box struct { n: int; }\nmain :: () { v: Box; }\n"),
              "1:5: expected '::', found 'struct'\n");
    CHECK_STR(check_source(&a, "Box { n: int; }\nmain :: () { v: Box; }\n"), "1:5: expected '::', found '{'\n");
    CHECK_STR(check_source(&a, "f -> int { return 1; }\nmain :: () { f(); }\n"), "1:3: expected '::', found '->'\n");
    CHECK_STR(check_source(&a, "g(1);\nmain :: () { g(2); }\n"),
              "1:2: expected '::', found '('\n2:14: unknown identifier 'g'\n");
    CHECK_STR(check_source(&a, "U union { n: int; }\nmain :: () { u: U; }\n"), "1:3: expected '::', found 'union'\n");
    CHECK_STR(check_source(&a, "E enum { X; }\nmain :: () { e: E; }\n"), "1:3: expected '::', found 'enum'\n");
    CHECK_STR(check_source(&a, "F enum_flags { X; }\nmain :: () { e: F; }\n"),
              "1:3: expected '::', found 'enum_flags'\n");
    CHECK_STR(check_source(&a, "g.x(1);\nmain :: () { g(2); }\n"),
              "1:2: expected '::', found '.'\n2:14: unknown identifier 'g'\n");
    // What comes after a '(' or a '{' says nothing of the name.
    CHECK_STR(check_source(&a, "g.x(1, () -> int { return 1; });\nmain :: () { g(2); }\n"),
              "1:2: expected '::', found '.'\n2:14: unknown identifier 'g'\n");
    CHECK_STR(check_source(&a, "g.x { a -> 2 }\nmain :: () { g(2); }\n"),
              "1:2: expected '::', found '.'\n2:14: unknown identifier 'g'\n");
    // What is passed over with such a name might hold main, which isn't said
    // to be missing.
    CHECK_STR(check_source(&a, "module {\n    main :: () { }\n}\n"), "1:8: expected '::', found '{'\n");
    CHECK_STR(check_source(&a, "app -> void {\n    main :: () { }\n}\n"), "1:5: expected '::', found '->'\n");
    CHECK_STR(check_source(&a, "app struct {\n    main :: () { }\n}\n"), "1:5: expected '::', found 'struct'\n");
    // One with its '::' later on the line, or more names, holds nothing else:
    // main is said to be missing.
    CHECK_STR(check_source(&a, "f :: () { }\ngreet * :: () { }\n"),
              "1:1: a procedure called 'main' is needed\n2:7: expected '::', found '*'\n");
    CHECK_STR(check_source(&a, "Box x :: struct { }\n"),
              "1:1: a procedure called 'main' is needed\n1:5: expected '::', found identifier 'x'\n");
    // Stray tokens in front of a declaration still leave no entry. Nor does a
    // name in front of main (`export main ::`, a C or Go habit), nor one with
    // refused characters after it (`foo @bar ::`, `foo @@bar ::`), so its
    // unknown uses are still reported.
    dump = parse_src(&a, "*greet :: () { }\n", &errors);
    CHECK_STR(errors, "1:1: expected identifier, found '*'\n");
    CHECK_STR(dump, "(proc greet (params) (block))\n");
    dump = parse_src(&a, "export main :: () {}\n", &errors);
    CHECK_STR(errors, "1:8: expected '::', found identifier 'main'\n");
    CHECK_STR(dump, "(proc main (params) (block))\n");
    CHECK_STR(check_source(&a, "export main :: () { export(); }\n"),
              "1:8: expected '::', found identifier 'main'\n1:21: unknown identifier 'export'\n");
    // Nor in front of an operator's declaration, which declares no name.
    CHECK_STR(check_source(&a,
                           "V :: struct { a: int; }\nx operator + :: (a: V, b: V) -> V { return a; }\n"
                           "main :: () { x(1); }\n"),
              "2:3: expected '::', found 'operator'\n3:14: unknown identifier 'x'\n");
    // Several names in front of it are a list, or a mistake nobody can tell.
    CHECK_STR(check_source(&a, "a, b, main :: () { a(); }\n"), "1:2: expected '::', found ','\n");
    list = toks("IDENT:foo + IDENT:bar :: ( ) { }");
    list->tokens[1].kind = TOKEN_ERROR;
    file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc bar (params) (block))\n");
    token_list_free(list);
    list = toks("IDENT:foo + + IDENT:bar :: ( ) { }");
    list->tokens[1].kind = TOKEN_ERROR;
    list->tokens[2].kind = TOKEN_ERROR;
    file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc bar (params) (block))\n");
    token_list_free(list);
    arena_free(&a);
}

// Milestone 2a (issue #37): floats.

TEST(parses_float_literals) {
    // A float literal is a primary, as an integer literal is; - before one
    // is the prefix operator. The dump prints the value as %g does.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "x := 1.5; y : float64 = 2.5e-3 * -x; z := -1e30;", &errors),
              "(block (var x _ (float 1.5)) (var y float64 (binary * (float 0.0025) (unary - (name x)))) "
              "(var z _ (unary - (float 1e+30))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "f : float = cast(float32) 1_000.25;", &errors),
              "(block (var f float (cast float32 (float 1000.25))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

// Milestone 2a's final review (issue #52).

// before, then `open` n times, middle, `close` n times, and after: a nested
// program, as a C string in the arena.
static const char *nested_source(Arena *a, const char *before, const char *open, s64 n, const char *middle,
                                 const char *close, const char *after) {
    s64 open_count = (s64)strlen(open), close_count = (s64)strlen(close);
    s64 count = (s64)strlen(before) + n * (open_count + close_count) + (s64)strlen(middle) + (s64)strlen(after);
    char *text = (char *)arena_alloc(a, count + 1, 1);
    char *at = text;
    at += test_sprintf(at, "%s", before);
    for (s64 i = 0; i < n; i++) at += test_sprintf(at, "%s", open);
    at += test_sprintf(at, "%s", middle);
    for (s64 i = 0; i < n; i++) at += test_sprintf(at, "%s", close);
    test_sprintf(at, "%s", after);
    return text;
}

// Whether `text` goes through every stage that walks the tree recursively
// without a message: the parser, the checker, lowering, and LLVM's module
// (built and verified, for the host). At MAX_DEPTH levels none of them may
// run out of stack, on either system.
static bool builds(Arena *a, const char *text) {
    String errors = check_source(a, text);
    if (errors.count) {
        fprintf(stderr, "builds: " STR_FMT, STR_ARG(errors));
        return false;
    }
    Ir_Module *m = lower_source(a, text);
    String ir = {}, error = {};
    return llvm_ir_text(a, m, target_host(), &ir, &error);
}

// The program `x := ` + open * n + middle + close * n + `;` in main, after
// `y := 1;`, so the expression starts at 3:10. id is a procedure to call.
static const char *nested_expression(Arena *a, const char *open, s64 n, const char *middle, const char *close) {
    return nested_source(a, "main :: () {\n    y := 1;\n    x := ", open, n, middle, close,
                         ";\n}\nid :: (n: int) -> int { return n; }\n");
}

static const char *TOO_DEEP = "3:10: this expression is nested too deeply (more than 1000 levels)\n";

TEST(expressions_nest_up_to_a_thousand_levels) {
    // Each parenthesis, prefix operator, cast, call and binary operator is
    // a level above what it holds. 1000 levels build, through every stage;
    // 1001 are one message, at the expression's start, and nothing more for
    // the rest of it. Values are variables, so lowering walks every level
    // (a constant would be one folded value).
    Arena a = arena_make();
    CHECK(builds(&a, nested_expression(&a, "(", 1000, "y", ")")));
    CHECK_STR(check_source(&a, nested_expression(&a, "(", 1001, "y", ")")), TOO_DEEP);
    CHECK(builds(&a, nested_expression(&a, "- ", 1000, "y", "")));
    CHECK_STR(check_source(&a, nested_expression(&a, "- ", 1001, "y", "")), TOO_DEEP);
    CHECK(builds(&a, nested_expression(&a, "cast(int) ", 1000, "y", "")));
    CHECK_STR(check_source(&a, nested_expression(&a, "cast(int) ", 1001, "y", "")), TOO_DEEP);
    CHECK(builds(&a, nested_expression(&a, "id(", 1000, "y", ")")));
    CHECK_STR(check_source(&a, nested_expression(&a, "id(", 1001, "y", ")")), TOO_DEEP);
    // A chain of 1000 + is 1000 levels: (y + y) + y ... leans left, one
    // level per operator, though the parser builds it in a loop.
    CHECK(builds(&a, nested_source(&a, "main :: () {\n    y := 1;\n    x := y", " + y", 1000, "", "", ";\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    y := 1;\n    x := y", " + y", 1001, "", "", ";\n}\n")),
              TOO_DEEP);
    // && too, which lowering turns into branches.
    CHECK(builds(&a, nested_source(&a, "main :: () {\n    y := 1;\n    x := y == 1", " && y == 1", 999, "", "", ";\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    y := 1;\n    x := y == 1", " && y == 1", 1000, "", "",
                                             ";\n}\n")),
              TOO_DEEP);
    // Mixed: 500 parentheses around a chain of 500 operators is 1000, one
    // more of either is 1001.
    const char *chain = nested_source(&a, "y", " + y", 500, "", "", "");
    CHECK(builds(&a, nested_expression(&a, "(", 500, chain, ")")));
    CHECK_STR(check_source(&a, nested_expression(&a, "(", 501, chain, ")")), TOO_DEEP);
    // After the message the statement is given up, as after any syntax error
    // in a body, x still declared, and the rest of the body and of the file
    // is read and checked.
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    y := 1;\n    x := ", "(", 1001, "y", ")",
                                             ";\n    s: string = y;\n}\nf :: () { z := w; }\n")),
              "3:10: this expression is nested too deeply (more than 1000 levels)\n"
              "4:17: a value of type 'int' doesn't convert to 'string' implicitly\n"
              "6:16: unknown identifier 'w'\n");
    arena_free(&a);
}

TEST(blocks_nest_up_to_a_thousand_levels) {
    // A procedure's body is the first level: with 999 ifs inside it,
    // blocks nest 1000 deep, and build; one more is one message, at the
    // '{' of the 1001st.
    Arena a = arena_make();
    CHECK(builds(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "if y == 1 {", 999, "y = 2;", "}", "\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "if y == 1 {", 1000, "y = 2;", "}",
                                             "\n}\n")),
              "3:11000: blocks are nested too deeply (more than 1000 levels)\n");
    // Plain blocks and loops count the same.
    CHECK(builds(&a, nested_source(&a, "main :: () {\n", "{", 999, "", "}", "\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n", "{", 1000, "", "}", "\n}\n")),
              "2:1000: blocks are nested too deeply (more than 1000 levels)\n");
    CHECK(builds(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "while y == 1 {", 999, "y = 2;", "}", "\n}\n")));
    arena_free(&a);
}

TEST(a_local_constant_in_column_1_is_a_statement) {
    // Indentation means nothing to the language: `N :: 5;` in column 1 of
    // a body is a local constant. Only a procedure's signature after a
    // column-1 IDENT '::' ends a body never closed, since procedures are
    // declared only at the top level.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "putchar :: (c: s32) -> s32 #foreign libc;\n"
                           "main :: () {\n"
                           "N :: 5;\n"
                           "x : int = N;\n"
                           "y := 2;\n"
                           "    putchar(cast(s32) (x + y + 48));\n"
                           "}\n"),
              "");
    String errors;
    String dump = parse_src(&a, "main :: () {\nN :: 5;\nM :: (N + 1);\n}\n", &errors);
    CHECK_STR(errors, "");
    CHECK_STR(dump, "(proc main (params) (block (const N (int 5)) (const M (binary + (name N) (int 1)))))\n");
    // A procedure there still ends the body, as in milestone 1, ...
    dump = parse_src(&a, "main :: () {\n    x := 1;\nf :: () { }\ng :: (n: int) { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n(proc f (params) (block))\n"
              "(proc g (params (n int)) (block))\n");
    // ... and after an error inside a body, a column-1 constant is a
    // statement of the body, as an indented one is.
    dump = parse_src(&a, "main :: () {\n    x := ;\nN :: 5;\n    y := N;\n}\nf :: () { }\n", &errors);
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (error)) (const N (int 5)) (var y _ (name N))))\n"
              "(proc f (params) (block))\n");
    // Outside every brace, a column-1 constant is still the next
    // declaration, kept where a failed one stopped.
    dump = parse_src(&a, "x := 1\nN :: 5;\n", &errors);
    CHECK_STR(errors, "2:1: expected ';', found identifier 'N'\n");
    CHECK_STR(dump, "(broken x)\n(const N (int 5))\n");
    arena_free(&a);
}

// Milestone 2b (issue #57): pointers. *e is e's address, a prefix operator
// as - is; e.* is what e points at, a postfix operator as a call is; null
// and size_of(T) are primaries.

TEST(parses_address_and_deref) {
    Arena a = arena_make();
    String errors;
    // .* binds tighter than the prefix *: *p.* is the address of what p
    // points at, which is p again.
    CHECK_STR(body_dump(&a, "*p.*;", &errors), "(block (unary * (deref (name p))))");
    CHECK_STR(body_dump(&a, "p.*.*;", &errors), "(block (deref (deref (name p))))");
    // The lexer reads a '*' right after a '.' alone, so p.*=5 is .* then =,
    // not . then *=; and p.*==q compares.
    CHECK_STR(body_dump(&a, "p.*=5;", &errors), "(block (assign = (deref (name p)) (int 5)))");
    CHECK_STR(body_dump(&a, "x := p.*==q;", &errors), "(block (var x _ (binary == (deref (name p)) (name q))))");
    CHECK_STR(body_dump(&a, "p.* *= 2; p.**=3;", &errors),
              "(block (assign *= (deref (name p)) (int 2)) (assign *= (deref (name p)) (int 3)))");
    // A call's result can be dereferenced, and a dereference called... the
    // checker says what it thinks of that.
    CHECK_STR(body_dump(&a, "f(x).*; **q;", &errors), "(block (deref (call f (name x))) (unary * (unary * (name q))))");
    CHECK_STR(errors, "");
    // The deref's node is at its '.', the address's at its '*'.
    Token_List *list = src("f :: () {\n    x := *p.*;\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Unary *address = (Ast_Unary *)((Ast_Var *)file->procs[0]->body->statements[0])->value;
    CHECK_EQ(address->kind, AST_UNARY);
    CHECK_EQ(address->pos.col, 10);
    CHECK_EQ(address->operand->kind, AST_DEREF);
    CHECK_EQ(address->operand->pos.col, 12);
    CHECK_EQ(address->operand->start.col, 11);
    token_list_free(list);
    // A '.' followed by a name is a field (structs, issue #58); followed by
    // anything else that isn't '*' or '{', it's an error.
    body_dump(&a, "p.(x);", &errors);
    CHECK_STR(errors, "2:7: expected a field's name, found '('\n");
    arena_free(&a);
}

TEST(parses_null_and_size_of) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "p : *int = null;", &errors), "(block (var p (ptr int) (null)))");
    CHECK_STR(body_dump(&a, "n := size_of(*int) + size_of(u8);", &errors),
              "(block (var n _ (binary + (size_of (ptr int)) (size_of u8))))");
    // size_of without a '(' after it is a name like any other.
    CHECK_STR(body_dump(&a, "n := size_of;", &errors), "(block (var n _ (name size_of)))");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "head : *int = null;\nN :: size_of(s32);\n", &errors),
              "(var head (ptr int) (null))\n(const N (size_of s32))\n");
    CHECK_STR(errors, "");
    // Its argument is a type, not an expression.
    body_dump(&a, "n := size_of(1);", &errors);
    CHECK_STR(errors, "2:18: expected a type, found integer literal\n");
    body_dump(&a, "n := size_of(int;", &errors);
    CHECK_STR(errors, "2:21: expected ')', found ';'\n");
    arena_free(&a);
}

TEST(address_binds_like_minus) {
    // A prefix operator, as - is: it takes the operand right after it, and
    // binary operators come after.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "*a + 1;", &errors), "(block (binary + (unary * (name a)) (int 1)))");
    CHECK_STR(body_dump(&a, "x := a * *b;", &errors), "(block (var x _ (binary * (name a) (unary * (name b)))))");
    CHECK_STR(body_dump(&a, "x := -*a; y := cast(*u8) *b;", &errors),
              "(block (var x _ (unary - (unary * (name a)))) (var y _ (cast (ptr u8) (unary * (name b)))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_void_pointer_type) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "malloc :: (size: u64) -> *void #foreign libc;\n"
                        "free :: (p: *void) #foreign libc;\n",
                        &errors),
              "(proc malloc (params (size u64)) (returns (ptr void)) (foreign libc))\n"
              "(proc free (params (p (ptr void))) (foreign libc))\n");
    CHECK_STR(body_dump(&a, "p : **void; q := cast(*void) p;", &errors),
              "(block (var p (ptr (ptr void))) (var q _ (cast (ptr void) (name p))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

// Issue #135: a string after #foreign's library names the C function, when
// it isn't the procedure's own name.
TEST(parses_a_foreign_c_name) {
    Arena a = arena_make();
    String errors;
    // With and without the name; an empty one parses too, and the checker
    // reports it. The dump shows the string as Rig writes it.
    CHECK_STR(parse_src(&a,
                        "c_free :: (p: *void) #foreign libc \"free\";\n"
                        "free :: (p: *void) #foreign libc;\n"
                        "odd :: () -> s32 #foreign libc \"\";\n"
                        "tab :: () #foreign libc \"a\\tb\";\n",
                        &errors),
              "(proc c_free (params (p (ptr void))) (foreign libc \"free\"))\n"
              "(proc free (params (p (ptr void))) (foreign libc))\n"
              "(proc odd (params) (returns s32) (foreign libc \"\"))\n"
              "(proc tab (params) (foreign libc \"a\\tb\"))\n");
    CHECK_STR(errors, "");
    Token_List *list = src("c_free :: (p: *void) #foreign libc \"free\";\nfree :: (p: *void) #foreign libc;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(file->procs[0]->has_c_name);
    CHECK_STR(file->procs[0]->c_name, "free");
    CHECK_EQ(file->procs[0]->c_name_pos.line, 1);
    CHECK_EQ(file->procs[0]->c_name_pos.col, 36);
    CHECK(!file->procs[1]->has_c_name);
    CHECK_EQ(file->procs[1]->c_name.count, 0);
    token_list_free(list);
    // Only a string names it: anything else after the library is where the
    // ';' should be.
    parse_src(&a, "c_free :: (p: *void) #foreign libc free;\n", &errors);
    CHECK_STR(errors, "1:36: expected ';', found identifier 'free'\n");
    parse_src(&a, "c_free :: (p: *void) #foreign libc \"free\" \"again\";\n", &errors);
    CHECK_STR(errors, "1:43: expected ';', found string literal\n");
    arena_free(&a);
}

TEST(dereferences_nest_up_to_a_thousand_levels) {
    // Each .* is a level above its operand (MAX_DEPTH), as a call is, though
    // the parser reads a chain of them in a loop.
    Arena a = arena_make();
    String errors;
    String chain = string_printf(&a, "x := p");
    for (int i = 0; i < 1000; i++) chain = string_printf(&a, STR_FMT ".*", STR_ARG(chain));
    body_dump(&a, string_cstr(&a, string_printf(&a, STR_FMT ";", STR_ARG(chain))), &errors);
    CHECK_STR(errors, "");
    body_dump(&a, string_cstr(&a, string_printf(&a, STR_FMT ".*;", STR_ARG(chain))), &errors);
    CHECK_STR(errors, "2:10: this expression is nested too deeply (more than 1000 levels)\n");
    arena_free(&a);
}

// Milestone 2b (issue #58): structs. A struct is declared at the top level,
// Name :: struct { field: type; ... }; e.x is a field, a postfix operator as
// .* is; T.{...} and .{...} are literals.

TEST(parses_struct_declarations) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "Vec2 :: struct {\n"
                        "    x: float32;\n"
                        "    y: float32;\n"
                        "}\n"
                        "origin : Vec2;\n"
                        "Node :: struct { value: int; next: *Node; }\n"
                        "Empty :: struct {}\n"
                        "main :: () { }\n",
                        &errors),
              "(struct Vec2 (x float32) (y float32))\n"
              "(var origin Vec2)\n"
              "(struct Node (value int) (next (ptr Node)))\n"
              "(struct Empty)\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    // The fields' types are dumped as written: float, not float32.
    CHECK_STR(parse_src(&a, "V :: struct { x: float; }\n", &errors), "(struct V (x float))\n");
    CHECK_STR(errors, "");
    // The structs are in the file's globals, in source order with the
    // variables and constants; each at its name, each field at its own.
    Token_List *list = src("N :: 1;\nVec2 :: struct {\n    x: float;\n    y: float;\n}\ng : Vec2;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->globals.count, 3);
    CHECK_EQ(file->globals[1]->kind, AST_STRUCT);
    Ast_Struct *s = (Ast_Struct *)file->globals[1];
    CHECK_STR(s->name, "Vec2");
    CHECK_EQ(s->pos.line, 2);
    CHECK_EQ(s->pos.col, 1);
    CHECK_EQ(s->fields.count, 2);
    CHECK_EQ(s->fields[1]->kind, AST_FIELD);
    CHECK_STR(s->fields[1]->name, "y");
    CHECK_EQ(s->fields[1]->pos.line, 4);
    CHECK_EQ(s->fields[1]->pos.col, 5);
    token_list_free(list);
    // A field is a name, ':' and a type, then ';', even the last.
    parse_src(&a, "V :: struct { x: float }\n", &errors);
    CHECK_STR(errors, "1:24: expected ';', found '}'\n");
    parse_src(&a, "V :: struct { x float; }\n", &errors);
    CHECK_STR(errors, "1:17: expected ':', found identifier 'float'\n");
    parse_src(&a, "V :: struct { 1 }\n", &errors);
    CHECK_STR(errors, "1:15: expected a field's name, found integer literal\n");
    parse_src(&a, "V :: struct x: int;\n", &errors);
    CHECK_STR(errors, "1:13: expected '{', found identifier 'x'\n");
    arena_free(&a);
}

TEST(parses_member_access) {
    Arena a = arena_make();
    String errors;
    // A postfix operator, applied left to right as calls and .* are, and
    // tighter than any prefix one.
    CHECK_STR(body_dump(&a, "a.b.c;", &errors), "(block (member (member (name a) b) c))");
    CHECK_STR(body_dump(&a, "p.*.x;", &errors), "(block (member (deref (name p)) x))");
    CHECK_STR(body_dump(&a, "x := -a.b;", &errors), "(block (var x _ (unary - (member (name a) b))))");
    CHECK_STR(body_dump(&a, "x := *a.b + f(p).next.*.value;", &errors),
              "(block (var x _ (binary + (unary * (member (name a) b)) "
              "(member (deref (member (call f (name p)) next)) value))))");
    CHECK_STR(body_dump(&a, "p.x = 1; v.pos.y += 2;", &errors),
              "(block (assign = (member (name p) x) (int 1)) (assign += (member (member (name v) pos) y) (int 2)))");
    CHECK_STR(errors, "");
    // The member's node is at its field's name, and starts where its
    // operand does.
    Token_List *list = src("f :: () {\n    x := (v).pos;\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Member *member = (Ast_Member *)((Ast_Var *)file->procs[0]->body->statements[0])->value;
    CHECK_EQ(member->kind, AST_MEMBER);
    CHECK_STR(member->name, "pos");
    CHECK_EQ(member->pos.col, 14);
    CHECK_EQ(member->start.col, 10);
    CHECK_EQ(member->operand->kind, AST_NAME);
    token_list_free(list);
    arena_free(&a);
}

TEST(parses_struct_literals) {
    Arena a = arena_make();
    String errors;
    // The four forms: a type or none, the values in order or named.
    CHECK_STR(body_dump(&a, "v := Vec2.{1, 2};", &errors), "(block (var v _ (literal Vec2 (int 1) (int 2))))");
    CHECK_STR(body_dump(&a, "v := Vec2.{y = 2};", &errors), "(block (var v _ (literal Vec2 (y (int 2)))))");
    CHECK_STR(body_dump(&a, "v : Vec2 = .{1, 2};", &errors), "(block (var v Vec2 (literal _ (int 1) (int 2))))");
    CHECK_STR(body_dump(&a, "v : Vec2 = .{x = 1, y = 2};", &errors),
              "(block (var v Vec2 (literal _ (x (int 1)) (y (int 2)))))");
    // None at all, a comma after the last, nested, and as an argument, an
    // operand or a member's operand.
    CHECK_STR(body_dump(&a, "v := Vec2.{}; w := Rect.{.{1, 2}, Vec2.{x = 3,},};", &errors),
              "(block (var v _ (literal Vec2)) "
              "(var w _ (literal Rect (literal _ (int 1) (int 2)) (literal Vec2 (x (int 3))))))");
    CHECK_STR(body_dump(&a, "f(.{a == b}, Vec2.{-1, 2}.x);", &errors),
              "(block (call f (literal _ (binary == (name a) (name b))) "
              "(member (literal Vec2 (unary - (int 1)) (int 2)) x)))");
    CHECK_STR(errors, "");
    // The literal is at its '.', and starts at its type when it has one; a
    // named value's name is where it's written.
    Token_List *list = src("f :: () {\n    v := Vec2.{y = 2};\n    w := .{1};\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Literal *typed = (Ast_Literal *)((Ast_Var *)file->procs[0]->body->statements[0])->value;
    CHECK_EQ(typed->kind, AST_LITERAL);
    CHECK_EQ(typed->pos.col, 14);
    CHECK_EQ(typed->start.col, 10);
    CHECK_EQ(typed->name_positions.count, 1);
    CHECK_EQ(typed->name_positions[0].col, 16);
    Ast_Literal *untyped = (Ast_Literal *)((Ast_Var *)file->procs[0]->body->statements[1])->value;
    CHECK(!untyped->type_expr);
    CHECK_EQ(untyped->pos.col, 10);
    CHECK_EQ(untyped->start.col, 10);
    token_list_free(list);
    // Named and in order don't mix: said at the first that breaks the
    // pattern.
    body_dump(&a, "v := Vec2.{x = 1, 2};", &errors);
    CHECK_STR(errors, "2:23: a struct literal's fields are all named or all in order, not both\n");
    body_dump(&a, "v := Vec2.{1, y = 2};", &errors);
    CHECK_STR(errors, "2:19: a struct literal's fields are all named or all in order, not both\n");
    // A literal's type is a name before the '.', or a name with arguments,
    // an instance's (parses_instance_literals), a module's too, J.Box(int)
    // (qualified_types): a call's result, a.b.f(), is none.
    body_dump(&a, "v := a.b.f().{1};", &errors);
    CHECK_STR(errors, "2:18: expected a field's name, found '{'\n");
    // A type is never in parentheses, so neither is a literal's.
    body_dump(&a, "v := (Vec2).{1};", &errors);
    CHECK_STR(errors, "2:17: expected a field's name, found '{'\n");
    body_dump(&a, "v := .{1 2};", &errors);
    CHECK_STR(errors, "2:14: expected '}', found integer literal\n");
    arena_free(&a);
}

TEST(struct_in_a_body_is_reported) {
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "main :: () {\n"
                            "    Vec2 :: struct { x: int; }\n"
                            "}\n"
                            "g :: () { }\n",
                            &errors);
    CHECK_STR(errors, "2:5: structs can only be declared at the top level, for now\n");
    // The statement is given up, its braces with it, and main kept; Vec2 is
    // a constant with no value, so its uses say nothing more.
    CHECK_STR(dump, "(proc main (params) (block (const Vec2 (error))))\n(proc g (params) (block))\n");
    arena_free(&a);
}

// Issue #223: unions and anonymous members (spec 3.19).

TEST(parses_union_declarations) {
    // A union is declared as a struct is; among either's fields, `union {`
    // or `struct {` starts an anonymous member, its fields in its braces,
    // then its ';', nested to any depth. The dump writes one as its struct
    // with no name.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "Value :: union { i: s64; f: float64; p: *void; }\n"
                        "Empty :: union {}\n"
                        "Event :: struct {\n"
                        "    kind: s32;\n"
                        "    union { key: Key; mouse: Mouse; };\n"
                        "}\n"
                        "Word :: union { struct { lo: u16; hi: u16; }; all: u32; }\n"
                        "Deep :: struct { union { struct { union { a: u8; }; }; }; }\n"
                        "main :: () { }\n",
                        &errors),
              "(union Value (i s64) (f float64) (p (ptr void)))\n"
              "(union Empty)\n"
              "(struct Event (kind s32) (union (key Key) (mouse Mouse)))\n"
              "(union Word (struct (lo u16) (hi u16)) (all u32))\n"
              "(struct Deep (union (struct (union (a u8)))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    // Event's anonymous member is a field with no name, at its keyword,
    // whose struct, unnamed too, is a union; a declared union is a struct
    // with is_union.
    Token_List *list = src("Event :: struct {\n    kind: s32;\n    union { key: Key; mouse: Mouse; };\n}\n"
                           "Value :: union { i: s64; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->globals.count, 2);
    Ast_Struct *event = (Ast_Struct *)file->globals[0];
    CHECK(!event->is_union);
    CHECK_EQ(event->fields.count, 2);
    if (event->fields.count == 2) {
        Ast_Field *member = event->fields[1];
        CHECK_STR(member->name, "");
        CHECK(!member->type_expr);
        CHECK_EQ(member->pos.line, 3);
        CHECK_EQ(member->pos.col, 5);
        CHECK(member->anonymous && member->anonymous->is_union);
        if (member->anonymous) {
            CHECK_STR(member->anonymous->name, "");
            CHECK_EQ(member->anonymous->fields.count, 2);
            CHECK_EQ(member->anonymous->pos.col, 5);
        }
    }
    CHECK(((Ast_Struct *)file->globals[1])->is_union);
    token_list_free(list);
    arena_free(&a);
}

TEST(union_declaration_mistakes) {
    // Each alone: a union in a body, something else where a member's name
    // goes, an #if among the members, an anonymous member without its ';'
    // or its '{', a named field of an anonymous type (no type is written
    // so), and anonymous members nested past the limit.
    Arena a = arena_make();
    String errors;
    parse_src(&a, "main :: () {\n    U :: union { a: int; }\n}\n", &errors);
    CHECK_STR(errors, "2:5: unions can only be declared at the top level, for now\n");
    parse_src(&a, "U :: union { 5; }\n", &errors);
    CHECK_STR(errors, "1:14: expected a member's name, found integer literal\n");
    parse_src(&a, "U :: union { #if X { a: int; } }\n", &errors);
    CHECK_STR(errors, "1:14: #if can't be among a union's members, for now\n");
    parse_src(&a, "S :: struct { union { a: int; } }\n", &errors);
    CHECK_STR(errors, "1:33: expected ';', found '}'\n");
    parse_src(&a, "S :: struct { union a: int; }\n", &errors);
    CHECK_STR(errors, "1:21: expected '{', found identifier 'a'\n");
    parse_src(&a, "S :: struct { x: union { a: int; }; }\n", &errors);
    CHECK_STR(errors, "1:18: expected a type, found 'union'\n");
    // Inside an anonymous member, its own keyword says which messages.
    parse_src(&a, "U :: union { struct { 5; }; }\n", &errors);
    CHECK_STR(errors, "1:23: expected a field's name, found integer literal\n");
    parse_src(&a, "S :: struct { union { #if X { a: int; } }; }\n", &errors);
    CHECK_STR(errors, "1:23: #if can't be among a union's members, for now\n");
    // Each anonymous member's braces are a level: 1000 nest, and check; 1001
    // are one message, at the keyword of the 1001st, 15 + 1000 * 8 columns
    // in.
    CHECK_STR(check_source(&a, nested_source(&a, "S :: struct { ", "union { ", 1000, "a: u8; ", "}; ",
                                             "}\nmain :: () { }\n")),
              "");
    parse_src(&a, nested_source(&a, "S :: struct { ", "union { ", 1001, "a: u8; ", "}; ", "}\nmain :: () { }\n"),
              &errors);
    CHECK_STR(errors, "1:8015: anonymous members are nested too deeply (more than 1000 levels)\n");
    // A union in a top-level #if's branch is the top level's.
    CHECK_STR(parse_src(&a, "#if X {\nU :: union { a: int; }\n}\n", &errors),
              "(#if (name X) (block (union U (a int))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(unclosed_body_ends_at_a_union) {
    // A union's declaration in column 1, as a struct's, can't be a
    // statement: a body still open there was never closed, and ends there,
    // its procedure kept, and the union and what follows are the top
    // level's. So is a column-1 #if whose branch declares one.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "main :: () {\n"
                            "    x := 1;\n"
                            "Value :: union { i: s64; }\n"
                            "g :: () { }\n",
                            &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'Value'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n(union Value (i s64))\n(proc g (params) (block))\n");
    dump = parse_src(&a, "main :: () {\n    x := 1;\n#if X {\nU :: union { a: int; }\n}\ng :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n(#if (name X) (block (union U (a int))))\n"
              "(proc g (params) (block))\n");
    arena_free(&a);
}

TEST(unclosed_body_ends_at_a_struct) {
    // A struct's declaration in column 1, like a procedure's, can't be a
    // statement, so a body still open there was never closed, and ends
    // there, its procedure kept: the struct and what follows are read as
    // the top level's.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "main :: () {\n"
                            "    x := 1;\n"
                            "Vec2 :: struct { x: int; }\n"
                            "g :: () { }\n",
                            &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'Vec2'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n(struct Vec2 (x int))\n(proc g (params) (block))\n");
    // A struct's own body, never closed, ends at a procedure's declaration
    // or another struct's in column 1.
    dump = parse_src(&a,
                     "Vec2 :: struct {\n"
                     "    x: int;\n"
                     "Node :: struct { next: *Node; }\n"
                     "main :: () { }\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'Node'\n");
    CHECK_STR(dump, "(broken Vec2)\n(struct Node (next (ptr Node)))\n(proc main (params) (block))\n");
    // After an error inside a struct, parsing goes on after its '}'.
    dump = parse_src(&a, "V :: struct {\n    x int;\n    y: int;\n}\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "2:7: expected ':', found identifier 'int'\n");
    CHECK_STR(dump, "(broken V)\n(proc main (params) (block))\n");
    arena_free(&a);
}

// Milestone 2b (issue #59): fixed arrays, views and indexing. [N]T and []T
// are types; a[i] is a postfix operator, as a call is; T.[a, b] and .[a, b]
// are array literals; for goes over an array or a view; #no_abc turns a
// procedure's bounds checks off.

TEST(parses_array_and_view_types) {
    Arena a = arena_make();
    String errors;
    // The count is an expression, dumped as written; the element any type,
    // an array's or a pointer's too.
    CHECK_STR(parse_src(&a,
                        "grid : [3][4]int;\n"
                        "N :: 2;\n"
                        "row : [N * 2]u8;\n"
                        "f :: (v: []int, p: *[3]int, q: []*u8) -> [2]float { }\n",
                        &errors),
              "(var grid (array (int 3) (array (int 4) int)))\n"
              "(const N (int 2))\n"
              "(var row (array (binary * (name N) (int 2)) u8))\n"
              "(proc f (params (v (view int)) (p (ptr (array (int 3) int))) (q (view (ptr u8)))) "
              "(returns (array (int 2) float)) (block))\n");
    CHECK_STR(errors, "");
    // Anywhere a type goes: a local, a cast, size_of, a struct's field.
    CHECK_STR(body_dump(&a, "x := size_of([2]int) + cast(int) y; v : []u8 = ---;", &errors),
              "(block (var x _ (binary + (size_of (array (int 2) int)) (cast int (name y)))) (var v (view u8) ---))");
    CHECK_STR(parse_src(&a, "S :: struct { items: [8]u16; rest: []S; }\n", &errors),
              "(struct S (items (array (int 8) u16)) (rest (view S)))\n");
    CHECK_STR(errors, "");
    // The type is at its '['; its count and element are nodes of their own.
    Token_List *list = src("g : [3]int;\nh : []u8;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Type *array = ((Ast_Var *)file->globals[0])->type_expr;
    CHECK_EQ(array->kind, AST_TYPE_ARRAY);
    CHECK_EQ(array->pos.col, 5);
    CHECK_EQ(array->count->kind, AST_INT);
    CHECK_EQ(array->count->pos.col, 6);
    CHECK_EQ(array->element->kind, AST_TYPE_NAME);
    CHECK_EQ(array->element->pos.col, 8);
    Ast_Type *view = ((Ast_Var *)file->globals[1])->type_expr;
    CHECK_EQ(view->kind, AST_TYPE_VIEW);
    CHECK(!view->count);
    CHECK_STR(view->element->name, "u8");
    token_list_free(list);
    // A count needs its ']', and a type follows it.
    parse_src(&a, "g : [3 int;\n", &errors);
    CHECK_STR(errors, "1:8: expected ']', found identifier 'int'\n");
    parse_src(&a, "g : [3];\n", &errors);
    CHECK_STR(errors, "1:8: expected a type, found ';'\n");
    parse_src(&a, "g : [];\n", &errors);
    CHECK_STR(errors, "1:7: expected a type, found ';'\n");
    arena_free(&a);
}

TEST(parses_resizable_array_type) {
    // [..]T, a resizable array (spec 3.17), is a type wherever a view's is:
    // a global's, a parameter's, a result's, behind a pointer, its element
    // any type.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "g : [..]int;\nf :: (a: *[..]Vec2, b: [..][]u8) -> [..]int { }\n", &errors),
              "(var g (resizable int))\n"
              "(proc f (params (a (ptr (resizable Vec2))) (b (resizable (view u8)))) (returns (resizable int)) "
              "(block))\n");
    CHECK_STR(errors, "");
    // In a body too, size_of's included.
    CHECK_STR(body_dump(&a, "x := size_of([..]int) + 1; y : [..]u8 = ---;", &errors),
              "(block (var x _ (binary + (size_of (resizable int)) (int 1))) (var y (resizable u8) ---))");
    CHECK_STR(errors, "");
    // The type is at its '['; its element is a node of its own.
    Token_List *list = src("g : [..]int;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Type *resizable = ((Ast_Var *)file->globals[0])->type_expr;
    CHECK_EQ(resizable->kind, AST_TYPE_RESIZABLE);
    CHECK_EQ(resizable->pos.col, 5);
    CHECK(!resizable->count);
    CHECK_EQ(resizable->element->kind, AST_TYPE_NAME);
    CHECK_EQ(resizable->element->pos.col, 9);
    CHECK_STR(resizable->element->name, "int");
    token_list_free(list);
    // The '..' takes no count: its ']' comes right after it.
    parse_src(&a, "g : [..5]int;\n", &errors);
    CHECK_STR(errors, "1:8: expected ']', found integer literal\n");
    arena_free(&a);
}

TEST(parses_index) {
    Arena a = arena_make();
    String errors;
    // A postfix operator, left to right with calls, fields and .*, and
    // tighter than any prefix one.
    CHECK_STR(body_dump(&a, "a[i].x[j];", &errors), "(block (index (member (index (name a) (name i)) x) (name j)))");
    CHECK_STR(body_dump(&a, "x := *a[0];", &errors), "(block (var x _ (unary * (index (name a) (int 0)))))");
    CHECK_STR(body_dump(&a, "a[i + 1] = b[c[0]];", &errors),
              "(block (assign = (index (name a) (binary + (name i) (int 1))) (index (name b) (index (name c) (int 0)))))");
    CHECK_STR(body_dump(&a, "f(x)[2].* += -p[1][2];", &errors),
              "(block (assign += (deref (index (call f (name x)) (int 2))) "
              "(unary - (index (index (name p) (int 1)) (int 2)))))");
    CHECK_STR(errors, "");
    // The node is at its '[', where a bounds check's runtime error points,
    // and starts where its operand does.
    Token_List *list = src("f :: () {\n    x := (v)[n];\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Index *index = (Ast_Index *)((Ast_Var *)file->procs[0]->body->statements[0])->value;
    CHECK_EQ(index->kind, AST_INDEX);
    CHECK_EQ(index->pos.col, 13);
    CHECK_EQ(index->start.col, 10);
    CHECK_EQ(index->operand->kind, AST_NAME);
    CHECK_EQ(index->index->kind, AST_NAME);
    token_list_free(list);
    body_dump(&a, "a[1;", &errors);
    CHECK_STR(errors, "2:8: expected ']', found ';'\n");
    body_dump(&a, "a[];", &errors);
    CHECK_STR(errors, "2:7: expected an expression, found ']'\n");
    arena_free(&a);
}

TEST(parses_array_literals) {
    Arena a = arena_make();
    String errors;
    // T.[...] with its element type T written, .[...] without: it takes its
    // element type and count from where it's used.
    CHECK_STR(body_dump(&a, "v := int.[1, 2, 3];", &errors),
              "(block (var v _ (literal-array int (int 1) (int 2) (int 3))))");
    CHECK_STR(body_dump(&a, "v : [2]int = .[1, 2,];", &errors),
              "(block (var v (array (int 2) int) (literal-array _ (int 1) (int 2))))");
    CHECK_STR(body_dump(&a, "v := Vec2.[.{1, 2}, Vec2.{3, 4}]; w := u8.[];", &errors),
              "(block (var v _ (literal-array Vec2 (literal _ (int 1) (int 2)) (literal Vec2 (int 3) (int 4)))) "
              "(var w _ (literal-array u8)))");
    CHECK_STR(body_dump(&a, "sort(.[.[1], .[2, 3]]); n := int.[4, 5][1];", &errors),
              "(block (call sort (literal-array _ (literal-array _ (int 1)) (literal-array _ (int 2) (int 3)))) "
              "(var n _ (index (literal-array int (int 4) (int 5)) (int 1))))");
    CHECK_STR(errors, "");
    // The literal is at its '.', and starts at its element type when there
    // is one.
    Token_List *list = src("f :: () {\n    v := int.[1];\n    w := .[2];\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    Ast_Literal *typed = (Ast_Literal *)((Ast_Var *)file->procs[0]->body->statements[0])->value;
    CHECK_EQ(typed->kind, AST_LITERAL);
    CHECK(typed->is_array);
    CHECK_STR(typed->type_expr->name, "int");
    CHECK_EQ(typed->pos.col, 13);
    CHECK_EQ(typed->start.col, 10);
    Ast_Literal *untyped = (Ast_Literal *)((Ast_Var *)file->procs[0]->body->statements[1])->value;
    CHECK(untyped->is_array);
    CHECK(!untyped->type_expr);
    CHECK_EQ(untyped->pos.col, 10);
    token_list_free(list);
    // Its values are expressions only: no names.
    body_dump(&a, "v := int.[1 2];", &errors);
    CHECK_STR(errors, "2:17: expected ']', found integer literal\n");
    body_dump(&a, "v := int.[x = 1];", &errors);
    CHECK_STR(errors, "2:17: expected ']', found '='\n");
    // As a struct literal's, its type is a name, never in parentheses.
    body_dump(&a, "v := (int).[1];", &errors);
    CHECK_STR(errors, "2:16: expected a field's name, found '['\n");
    arena_free(&a);
}

TEST(parses_for_over_a_sequence) {
    Arena a = arena_make();
    String errors;
    // for a, for x: a, for * a, for * x: a.
    CHECK_STR(body_dump(&a, "for a { f(it); }", &errors), "(block (for it (name a) (block (call f (name it)))))");
    CHECK_STR(body_dump(&a, "for x: a { }", &errors), "(block (for x (name a) (block)))");
    CHECK_STR(body_dump(&a, "for * a { it.* = 0; }", &errors),
              "(block (for * it (name a) (block (assign = (deref (name it)) (int 0)))))");
    CHECK_STR(body_dump(&a, "for * x: s.items { }", &errors), "(block (for * x (member (name s) items) (block)))");
    // Whether a range takes '*' is the checker's to say.
    CHECK_STR(body_dump(&a, "for * 0..9 { }", &errors), "(block (for * it (int 0) (int 9) (block)))");
    CHECK_STR(errors, "");
    // What the loop goes over is its sequence; first and last are null.
    Token_List *list;
    Ast_For *loop = first_loop(&a, "f :: () {\n    for * x: make() { }\n}\n", &list);
    if (loop) {
        CHECK(loop->by_pointer);
        CHECK_EQ(loop->sequence->kind, AST_CALL);
        CHECK(!loop->first);
        CHECK(!loop->last);
        CHECK_STR(loop->iterator->name, "x");
        CHECK_EQ(loop->iterator->pos.col, 11);
    }
    token_list_free(list);
    loop = first_loop(&a, "f :: () {\n    for 0..9 { }\n}\n", &list);
    if (loop) {
        CHECK(!loop->by_pointer);
        CHECK(!loop->sequence);
    }
    token_list_free(list);
    body_dump(&a, "for * { }", &errors);
    CHECK_STR(errors, "2:11: expected an expression, found '{'\n");
    arena_free(&a);
}

TEST(parses_test_directive) {
    // #test (spec 7.14) marks a procedure a test, among its directives in
    // any order; it has a body, and an operator is no test.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "t :: (s: *Test_State) #test { }\n", &errors),
              "(proc t (params (s (ptr Test_State))) (test) (block))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "t :: (s: *S) #no_abc #test { }\nu :: (s: *S) #test #no_abc { }\n", &errors),
              "(proc t (params (s (ptr S))) (no_abc) (test) (block))\n"
              "(proc u (params (s (ptr S))) (no_abc) (test) (block))\n");
    CHECK_STR(errors, "");
    Token_List *list = src("t :: () #test { }\ng :: () { }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(file->procs[0]->is_test);
    CHECK_EQ(file->procs[0]->test_pos.col, 9);
    CHECK(!file->procs[1]->is_test);
    token_list_free(list);
    parse_src(&a, "t :: (s: *S) #test #test { }\n", &errors);
    CHECK_STR(errors, "1:20: '#test' is written twice\n");
    parse_src(&a, "t :: (s: *S) #test #foreign libc;\n", &errors);
    CHECK_STR(errors, "1:14: a test has a body: it takes no '#foreign'\n");
    parse_src(&a, "t :: (s: *S) #test #compiler;\n", &errors);
    CHECK_STR(errors, "1:14: a test has a body: it takes no '#compiler'\n");
    parse_src(&a, "operator + :: (a: V, b: V) -> V #test { return a; }\n", &errors);
    CHECK_STR(errors, "1:33: an operator takes no '#test'\n");
    arena_free(&a);
}

TEST(parses_no_abc) {
    // #no_abc (Jai's: no array bounds checks) after a procedure's results,
    // before its body.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "f :: (a: []int) -> int #no_abc { return a[0]; }\n"
                        "g :: () #no_abc { }\n",
                        &errors),
              "(proc f (params (a (view int))) (returns int) (no_abc) (block (return (index (name a) (int 0)))))\n"
              "(proc g (params) (no_abc) (block))\n");
    CHECK_STR(errors, "");
    Token_List *list = src("f :: () #no_abc { }\ng :: () { }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(file->procs[0]->no_bounds_checks);
    CHECK(!file->procs[1]->no_bounds_checks);
    token_list_free(list);
    // It needs a body to act on, and it's the only directive there but
    // #foreign.
    parse_src(&a, "p :: () #no_abc #foreign libc;\n", &errors);
    CHECK_STR(errors, "1:17: expected '{', found directive\n");
    parse_src(&a, "p :: () #abc { }\n", &errors);
    CHECK_STR(errors, "1:9: unknown directive '#abc'\n");
    arena_free(&a);
}

// Issue #54: the nesting MAX_DEPTH didn't count yet, types and else-if
// chains.

// "L:C: types are nested too deeply (more than 1000 levels)\n".
static const char *types_too_deep(Arena *a, int line, s64 col) {
    return string_cstr(a, string_printf(a, "%d:%lld: types are nested too deeply (more than 1000 levels)\n", line,
                                        (long long)col));
}

TEST(types_nest_at_most_max_depth) {
    // Each *, [] and [N] is a level (MAX_DEPTH). A type of 1000 levels, a
    // parameter's and a local's, goes through every stage; 1001 is one
    // message, at the '*' or '[' one too many, and no crash (before the
    // limit, ten thousand '*' overflowed the checker's stack). The arrays
    // have one element, so even the deepest is 8 bytes.
    Arena a = arena_make();
    struct Shape {
        const char *pattern;  // repeated to make the type
        s64 levels;           // the levels in one pattern
        const char *one_more; // one level more, after the repeats
    };
    Shape shapes[] = {{"*", 1, "*"}, {"[]", 1, "[]"}, {"[1]", 1, "[1]"}, {"*[]*[1]", 4, "*"}};
    for (const Shape &shape : shapes) {
        s64 n = MAX_DEPTH / shape.levels;
        const char *more = string_cstr(&a, string_printf(&a, "%sint", shape.one_more));
        // The level one too many starts right after the repeats.
        s64 at = n * (s64)strlen(shape.pattern) + 1;
        const char *param = "f :: (p: ", *param_after = ") { }\nmain :: () { }\n";
        CHECK(builds(&a, nested_source(&a, param, shape.pattern, n, "int", "", param_after)));
        CHECK_STR(check_source(&a, nested_source(&a, param, shape.pattern, n, more, "", param_after)),
                  types_too_deep(&a, 1, (s64)strlen(param) + at));
        const char *local = "main :: () {\n    x : ", *local_after = ";\n}\n";
        CHECK(builds(&a, nested_source(&a, local, shape.pattern, n, "int", "", local_after)));
        CHECK_STR(check_source(&a, nested_source(&a, local, shape.pattern, n, more, "", local_after)),
                  types_too_deep(&a, 2, (s64)strlen("    x : ") + at));
    }
    arena_free(&a);
}

TEST(resizable_array_types_nest_at_most_max_depth) {
    // So is each [..]: a global of 1000 levels checks (with Preload, which
    // a resizable array needs); 1001 is one message, at the '[' one too
    // many, from the parser.
    Arena a = arena_make();
    const char *after = "int;\nmain :: () { }\n";
    CHECK_STR(check_with_preload(&a, nested_source(&a, "g : ", "[..]", MAX_DEPTH, after, "", "")), "");
    CHECK_STR(check_with_preload(&a, nested_source(&a, "g : ", "[..]", MAX_DEPTH + 1, after, "", "")),
              types_too_deep(&a, 1, 5 + 4 * MAX_DEPTH));
    String errors = {};
    parse_src(&a, nested_source(&a, "g : ", "[..]", MAX_DEPTH + 1, after, "", ""), &errors);
    CHECK_STR(errors, types_too_deep(&a, 1, 5 + 4 * MAX_DEPTH));
    arena_free(&a);
}

TEST(types_and_expressions_share_max_depth) {
    // A type holds an expression (an array's count) and an expression a
    // type (size_of's, a cast's, type_info's), so the two nest inside each
    // other, and every stage recurses through both: their levels count
    // together, against one MAX_DEPTH. Counted apart, a thousand of each
    // alternating ([size_of([size_of(...u8)]u8)]u8) overflowed Windows'
    // stack, under both limits.
    Arena a = arena_make();
    const char *local = "main :: () {\n    x : ";
    s64 x_col = (s64)strlen("    x : ") + 1;  // where the type starts
    // Each [size_of( is two levels, the array and the size_of: 500 of them
    // are 1000 levels; the 501st '[' is one too many, and a thousand of
    // them are the same one message, with no crash.
    CHECK(builds(&a, nested_source(&a, local, "[size_of(", 500, "u8", ")]u8", ";\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, local, "[size_of(", 501, "u8", ")]u8", ";\n}\n")),
              types_too_deep(&a, 2, x_col + 500 * 9));
    CHECK_STR(check_source(&a, nested_source(&a, local, "[size_of(", MAX_DEPTH, "u8", ")]u8", ";\n}\n")),
              types_too_deep(&a, 2, x_col + 500 * 9));
    // A type in a count: 500 '*', the array, its size_of and 498 '*' in it
    // are 1000 levels; a 499th there is one too many.
    const char *outer = nested_source(&a, local, "*", 500, "[size_of(", "", "");
    CHECK(builds(&a, nested_source(&a, outer, "*", 498, "int)]int", "", ";\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, outer, "*", 499, "int)]int", "", ";\n}\n")),
              types_too_deep(&a, 2, x_col + 500 + 9 + 498));
    // A count's expression: 500 '*' and the array leave 499 levels for it,
    // a chain of 499 operators; 500 are one too many, the expression's
    // message at its start.
    const char *array = nested_source(&a, local, "*", 500, "[1", "", "");
    CHECK(builds(&a, nested_source(&a, array, " * 1", 499, "]u8", "", ";\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, array, " * 1", 500, "]u8", "", ";\n}\n")),
              "2:510: this expression is nested too deeply (more than 1000 levels)\n");
    // A cast's type is read a level down, as its value is: 500 parentheses,
    // the cast and 499 '*' are 1000 levels; a 500th '*' is one too many.
    const char *cast = "main :: () {\n    y : *int = null;\n    x := ";
    CHECK(builds(&a, nested_source(&a, nested_source(&a, cast, "(", 500, "cast(", "", ""), "*", 499, "int) y", "",
                                   nested_source(&a, "", ")", 500, ";\n}\n", "", ""))));
    CHECK_STR(check_source(&a, nested_source(&a, nested_source(&a, cast, "(", 500, "cast(", "", ""), "*", 500,
                                             "int) y", "", nested_source(&a, "", ")", 500, ";\n}\n", "", ""))),
              types_too_deep(&a, 3, (s64)strlen("    x := ") + 1 + 500 + 5 + 499));
    // type_info's type is read a level down too, as size_of's is: each
    // [type_info( is two levels, and the 501st '[' is one too many. Parsed
    // alone, as a count must be an integer and type_info's value isn't.
    String errors = {};
    parse_src(&a, nested_source(&a, local, "[type_info(", 500, "u8", ")]u8", ";\n}\n"), &errors);
    CHECK_STR(errors, "");
    parse_src(&a, nested_source(&a, local, "[type_info(", 501, "u8", ")]u8", ";\n}\n"), &errors);
    CHECK_STR(errors, types_too_deep(&a, 2, x_col + 500 * 11));
    arena_free(&a);
}

TEST(deep_types_are_named_in_messages) {
    // A message naming a type names every level of it. A type written at
    // the limit, 1000 levels, is named in a message as any other; one the
    // checker infers has no limit (each `pN := *pM;` is a pointer a level
    // deeper), and is named too, in a loop: naming it by recursing took
    // time doubling with each level, and stack with the levels.
    Arena a = arena_make();
    const char *stars = nested_source(&a, "", "*", MAX_DEPTH, "", "", "");
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    x : ", "*", MAX_DEPTH, "int", "", " = 5;\n}\n")),
              string_cstr(&a, string_printf(&a, "2:%d: a value of type 'int' doesn't convert to '%sint' implicitly\n",
                                            8 + MAX_DEPTH + 7, stars)));
    const char *arrays = nested_source(&a, "", "[1]", MAX_DEPTH / 2, "", "", "");
    const char *views = nested_source(&a, "", "[]", MAX_DEPTH / 2, "", "", "");
    const char *mixed = string_cstr(&a, string_printf(&a, "%s%sint", arrays, views));
    CHECK_STR(check_source(&a, string_cstr(&a, string_printf(&a, "main :: () {\n    x : %s = 5;\n}\n", mixed))),
              string_cstr(&a, string_printf(&a, "2:%lld: a value of type 'int' doesn't convert to '%s' implicitly\n",
                                            (long long)(8 + strlen(mixed) + 4), mixed)));
    // Ten thousand locals, each a pointer to the one before: they build,
    // and the last one's type, ten thousand levels deep, is named.
    const s64 LOCALS = 10000;
    char *text = (char *)arena_alloc(&a, (u64)(LOCALS * 32 + 256), 1);
    char *at = text + test_sprintf(text, "main :: () {\n    p0 := 0;\n");
    for (s64 i = 1; i <= LOCALS; i++) at += test_sprintf(at, "    p%lld := *p%lld;\n", (long long)i, (long long)(i - 1));
    test_sprintf(at, "    x := p%lld;\n}\n", (long long)LOCALS);
    CHECK(builds(&a, text));
    test_sprintf(at, "    x : int = p%lld;\n}\n", (long long)LOCALS);
    const char *deepest = nested_source(&a, "", "*", LOCALS, "int", "", "");
    CHECK_STR(check_source(&a, text),
              string_cstr(&a, string_printf(&a, "%lld:15: a value of type '%s' doesn't convert to 'int' implicitly\n",
                                            (long long)(LOCALS + 3), deepest)));
    arena_free(&a);
}

TEST(deep_types_of_globals_and_mixed_names) {
    // What types_nest_at_most_max_depth and deep_types_are_named_in_messages
    // leave out. A global's type goes through every stage too, a global of
    // nested arrays starting at zero without the compiler holding its
    // zeros: 1000 levels build, 1001 is the message. Far deeper is still
    // one message, at the 1001st '*'. A name mixes every kind of level, a
    // pointer between an array and a view, in the order written.
    Arena a = arena_make();
    const char *after = ";\nmain :: () { }\n";
    CHECK(builds(&a, nested_source(&a, "x : ", "*", MAX_DEPTH, "int", "", after)));
    CHECK(builds(&a, nested_source(&a, "x : ", "[1]", MAX_DEPTH, "u8", "", after)));
    CHECK_STR(check_source(&a, nested_source(&a, "x : ", "[1]", MAX_DEPTH + 1, "u8", "", after)),
              types_too_deep(&a, 1, 5 + 3 * MAX_DEPTH));
    CHECK_STR(check_source(&a, nested_source(&a, "x : ", "*", 300000, "int", "", after)),
              types_too_deep(&a, 1, 5 + MAX_DEPTH));
    CHECK_STR(type_name(&a, type_view_of(type_array_of(type_pointer_to(type_from_name(str("u8"))), 3))),
              "[][3]*u8");
    CHECK_STR(check_source(&a, nested_source(&a, "x : ", "[]*[2]", 333, "u8", "", ";\nmain :: () { y : int = x; }\n")),
              nested_source(&a, "2:24: a value of type '", "[]*[2]", 333, "u8", "",
                            "' doesn't convert to 'int' implicitly\n"));
    arena_free(&a);
}

// Writes an else-if chain of `arms` arms at `at`, one a line after
// `indent`, arm i taken when x == i and doing `body` (a printf format, its
// %lld the arm's number): `if x == 0 { ... }`, then `else if x == 1 { ... }`
// and so on. Returns the end of what it wrote.
static char *else_if_arms(char *at, s64 arms, const char *indent, const char *body) {
    for (s64 i = 0; i < arms; i++) {
        at += test_sprintf(at, "%s%sif x == %lld { ", indent, i ? "else " : "", (long long)i);
        at += test_sprintf(at, body, (long long)i);
        at += test_sprintf(at, " }\n");
    }
    return at;
}

TEST(else_if_chains_of_10000_arms) {
    // An else-if chain is an if whose else part is the next if, so the
    // tree nests one level per arm; every stage walks the chain in a loop,
    // with no limit to its length. Three procedures of 10000 arms each, for
    // the three walks that follow the chain: pick's arms all return, so the
    // checker's goes_past (does pick reach its end?) follows it to the last
    // else; set's arms assign and join after the chain, as lowering builds
    // them; find's only break is in the last else, so breaks_out_of (does
    // the while true end?) follows the chain to it. main checks each picks
    // the right arm, the first, last, one in between, and none.
    const s64 ARMS = 10000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(3 * ARMS * 64 + 4096), 1);
    char *at = text;
    at += test_sprintf(at, "putchar :: (c: s32) -> s32 #foreign libc;\n"
                      "pick :: (x: int) -> int {\n");
    at = else_if_arms(at, ARMS, "    ", "return %lld;");
    at += test_sprintf(at, "    else { return -1; }\n"
                      "}\n"
                      "set :: (x: int) -> int {\n"
                      "    r := -1;\n");
    at = else_if_arms(at, ARMS, "    ", "r = %lld;");
    at += test_sprintf(at, "    return r;\n"
                      "}\n"
                      "find :: (x: int) -> int {\n"
                      "    while true {\n");
    at = else_if_arms(at, ARMS, "        ", "return %lld;");
    at += test_sprintf(at, "        else { break; }\n"
                      "    }\n"
                      "    return -1;\n"
                      "}\n"
                      "picks :: (x: int, arm: int) -> bool {\n"
                      "    return pick(x) == arm && set(x) == arm && find(x) == arm;\n"
                      "}\n"
                      "main :: () {\n"
                      "    if picks(0, 0) && picks(1, 1) && picks(5000, 5000) && picks(9999, 9999) &&\n"
                      "       picks(10000, -1) && picks(-3, -1) {\n"
                      "        putchar(111);\n"
                      "        putchar(107);\n"
                      "    }\n"
                      "}\n");
    CHECK(builds(&a, text));
    Process_Result run = run_module(&a, lower_source(&a, text), "else-if-test");
    CHECK_EQ(run.exit_code, 0);
    CHECK_STR(run.out, "ok");
    // The tree's dump nests one parenthesis per arm too: every arm is
    // there, and main's if.
    String errors;
    String dump = parse_src(&a, text, &errors);
    CHECK_STR(errors, "");
    CHECK_EQ(count_of(dump, "(if "), 3 * ARMS + 1);
    // find's return after its loop hides whether the checker saw the
    // break: lost has none, so its loop must be found to end, through the
    // break in the chain's last else, ten thousand arms down, for the
    // message to be there; and the same loop without the break never ends.
    for (int has_break = 0; has_break < 2; has_break++) {
        at = text + test_sprintf(text, "lost :: (x: int) -> int {\n"
                                  "    while true {\n");
        at = else_if_arms(at, ARMS, "        ", "");
        test_sprintf(at,
                "        else { %s }\n"
                "    }\n"
                "}\n"
                "main :: () { }\n",
                has_break ? "break;" : "");
        CHECK_STR(check_source(&a, text),
                  has_break ? "10005:1: 'lost' must return a value on every path, and this one reaches its end\n"
                            : "");
    }
    arena_free(&a);
}

// Issue #82: a C function that takes more arguments than it names, declared
// with '..' as its last parameter.

TEST(parses_a_variadic_signature) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                        "f :: (a: int, b: *void, ..) #foreign libc;\n",
                        &errors),
              "(proc printf (params (format (ptr u8)) ..) (returns s32) (foreign libc))\n"
              "(proc f (params (a int) (b (ptr void)) ..) (foreign libc))\n");
    CHECK_STR(errors, "");
    Token_List *list = src("printf :: (format: *u8, ..) -> s32 #foreign libc;\nputs :: (s: *u8) #foreign libc;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(file->procs[0]->is_c_variadic);
    CHECK_EQ(file->procs[0]->params.count, 1);
    CHECK_EQ(file->procs[0]->c_dots_pos.col, 25);
    CHECK(!file->procs[1]->is_c_variadic);
    token_list_free(list);
    // With a body it parses too: only a foreign procedure may have one,
    // which is the checker's to say, so the body is still checked.
    CHECK_STR(parse_src(&a, "g :: (a: int, ..) { }\n", &errors), "(proc g (params (a int) ..) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(misplaced_dots_in_a_signature) {
    Arena a = arena_make();
    String errors;
    // '..' ends the list: what C's '...' stands for comes after every
    // named parameter.
    CHECK_STR(parse_src(&a,
                        "f :: (a: int, .., b: int) -> s32 #foreign libc;\n"
                        "main :: () { }\n",
                        &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:15: '..' must be the last parameter\n");
    // C needs a named parameter before its '...' (before C23), to find
    // where the others start: so does Rig. The parentheses are still a
    // signature's, not a constant's value.
    CHECK_STR(parse_src(&a,
                        "f :: (..) -> s32 #foreign libc;\n"
                        "main :: () { }\n",
                        &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:7: '..' needs a parameter before it, as in (format: *u8, ..)\n");
    // A list that doesn't close after it is any missing ')'.
    parse_src(&a, "f :: (a: int, .. -> s32 #foreign libc;\n", &errors);
    CHECK_STR(errors, "1:18: expected ')', found '->'\n");
    arena_free(&a);
}

// Issue #83: procedure types, written as signatures, and #c_call.

TEST(parses_procedure_types) {
    // A procedure type is a signature: its parameters' types, named or
    // not (the names aren't part of it), and its results after '->', one
    // as it is and several in parentheses. Without '->' it returns nothing.
    // It goes wherever a type does.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "apply :: (f: (int, int) -> int, a: int) -> int { return f(a, a); }\n"
                        "split : (int) -> (int, int);\n"
                        "done : ();\n"
                        "named : (a: *void, b: *void) -> s32 #c_call = ---;\n"
                        "Ops :: struct { op: (int) -> int; ops: [2](int) -> int; }\n"
                        "p : *(int) -> int;\n"
                        "v : [](u8) = .[];\n"
                        "one : (int) -> (int);\n"
                        "main :: () {\n"
                        "    f : (x: int) -> int = cast((int) -> int) null;\n"
                        "    n := size_of(() -> u8);\n"
                        "}\n",
                        &errors),
              "(proc apply (params (f (proc-type (params int int) (returns int))) (a int)) (returns int) "
              "(block (return (call f (name a) (name a)))))\n"
              "(var split (proc-type (params int) (returns int int)))\n"
              "(var done (proc-type (params)))\n"
              "(var named (proc-type (params (ptr void) (ptr void)) (returns s32) (c_call)) ---)\n"
              "(struct Ops (op (proc-type (params int) (returns int))) "
              "(ops (array (int 2) (proc-type (params int) (returns int)))))\n"
              "(var p (ptr (proc-type (params int) (returns int))))\n"
              "(var v (view (proc-type (params u8))) (literal-array _))\n"
              "(var one (proc-type (params int) (returns int)))\n"
              "(proc main (params) (block (var f (proc-type (params int) (returns int)) "
              "(cast (proc-type (params int) (returns int)) (null))) "
              "(var n _ (size_of (proc-type (params) (returns u8))))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(a_procedure_type_can_return_one) {
    // After '->', parentheses followed by another '->' are a procedure
    // type, the one result: () -> (int) -> int returns an (int) -> int.
    // Otherwise they hold the results, so a procedure type with no results
    // as the one result is written in parentheses of its own, ((int)). A
    // #c_call goes with the innermost type that has room for it: after a
    // result that's a procedure type, it's that type's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "maker : () -> (int) -> int;\n"
                        "deeper : () -> (int) -> (int) -> int;\n"
                        "quiet : () -> ((int));\n"
                        "inner : () -> (a: *void) -> s32 #c_call;\n"
                        "outer : () -> (int) #c_call;\n"
                        "both : () -> ((int) #c_call) #c_call;\n"
                        "main :: () { }\n",
                        &errors),
              "(var maker (proc-type (params) (returns (proc-type (params int) (returns int)))))\n"
              "(var deeper (proc-type (params) (returns (proc-type (params int) (returns (proc-type (params int) "
              "(returns int)))))))\n"
              "(var quiet (proc-type (params) (returns (proc-type (params int)))))\n"
              "(var inner (proc-type (params) (returns (proc-type (params (ptr void)) (returns s32) (c_call)))))\n"
              "(var outer (proc-type (params) (returns int) (c_call)))\n"
              "(var both (proc-type (params) (returns (proc-type (params int) (c_call))) (c_call)))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_c_call_declarations) {
    // #c_call before a body, with #no_abc in either order; several results
    // may be written in parentheses in a declaration too. A #c_call after a
    // result that is a procedure type written without parentheses is the
    // result's, the innermost type with room for it, as in a type; after
    // parenthesized results it is the procedure's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "compare :: (a: *void, b: *void) -> s32 #c_call { return 0; }\n"
                        "f :: () #c_call #no_abc { }\n"
                        "g :: () #no_abc #c_call { }\n"
                        "divmod :: (a: int, b: int) -> (int, int) { return a / b, a % b; }\n"
                        "make :: () -> (int) -> int #c_call { }\n"
                        "made :: () -> ((int) -> int) #c_call { }\n",
                        &errors),
              "(proc compare (params (a (ptr void)) (b (ptr void))) (returns s32) (c_call) (block (return (int 0))))\n"
              "(proc f (params) (c_call) (no_abc) (block))\n"
              "(proc g (params) (c_call) (no_abc) (block))\n"
              "(proc divmod (params (a int) (b int)) (returns int int) (block (return (binary / (name a) (name b)) "
              "(binary % (name a) (name b)))))\n"
              "(proc make (params) (returns (proc-type (params int) (returns int) (c_call))) (block))\n"
              "(proc made (params) (returns (proc-type (params int) (returns int))) (c_call) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(misplaced_c_call_and_dots) {
    Arena a = arena_make();
    String errors;
    // A foreign procedure is C's already.
    parse_src(&a, "p :: (s: *u8) #c_call #foreign libc;\n", &errors);
    CHECK_STR(errors, "1:15: a foreign procedure is C's already: it takes no '#c_call'\n");
    parse_src(&a, "f :: () #c_call #c_call { }\n", &errors);
    CHECK_STR(errors, "1:17: '#c_call' is written twice\n");
    parse_src(&a, "f :: () #no_abc #no_abc { }\n", &errors);
    CHECK_STR(errors, "1:17: '#no_abc' is written twice\n");
    parse_src(&a, "t : () #c_call #c_call;\n", &errors);
    CHECK_STR(errors, "1:16: '#c_call' is written twice\n");
    // A procedure that takes C's '..' can't be a value, so no procedure
    // type takes C's bare '..' (a Rig procedure's type says '..T').
    parse_src(&a, "t : (*u8, ..) -> s32;\n", &errors);
    CHECK_STR(errors, "1:11: a procedure type can't take '..': a procedure that takes C's '..' can't be a value\n");
    // A type ends at a ',': several results take parentheses.
    parse_src(&a, "t : (int) -> int, int;\n", &errors);
    CHECK_STR(errors, "1:17: expected ';', found ','\n");
    parse_src(&a, "t : () -> ();\n", &errors);
    CHECK_STR(errors, "1:12: expected a type, found ')'\n");
    arena_free(&a);
}

TEST(a_variable_of_a_procedure_type_isnt_a_mistyped_procedure) {
    // `greet : () { }` is still a procedure with its '::' mistyped; a
    // procedure type followed by '=' or ';' is a variable's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "op : (int, int) -> int = add;\n"
                        "hook : () #c_call;\n"
                        "main :: () { }\n",
                        &errors),
              "(var op (proc-type (params int int) (returns int)) (name add))\n"
              "(var hook (proc-type (params) (c_call)))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    parse_src(&a, "greet : (s: *u8) -> int #c_call { }\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '::', found ':'\n");
    parse_src(&a, "greet : () #foreign libc;\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '::', found ':'\n");
    arena_free(&a);
}

TEST(procedure_types_nest_at_most_max_depth) {
    // A procedure type's '(' is a level, as a '*' is: (((int))) is 3.
    Arena a = arena_make();
    const char *local = "main :: () {\n    x : ";
    CHECK(builds(&a, nested_source(&a, local, "(", MAX_DEPTH, "int", ")", ";\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, local, "(", MAX_DEPTH + 1, "int", ")", ";\n}\n")),
              types_too_deep(&a, 2, (s64)strlen("    x : ") + MAX_DEPTH + 1));
    arena_free(&a);
}

// Issue #112: #load "PATH"; at the top level, which pulls another file's
// declarations into the program. The parser only records each load; the
// loader (load.cpp) reads the files.

TEST(parse_load) {
    // The load is kept with its path and where the path is written, which
    // messages about the file point at; the dump shows it among the
    // declarations, in source order.
    Arena a = arena_make();
    Token_List *list = src("#load \"a.rig\";\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->loads.count, 1);
    if (file->loads.count == 1) {
        CHECK_STR(file->loads[0]->path, "a.rig");
        CHECK_EQ(file->loads[0]->pos.line, 1);
        CHECK_EQ(file->loads[0]->pos.col, 1);
        CHECK_EQ(file->loads[0]->path_pos.line, 1);
        CHECK_EQ(file->loads[0]->path_pos.col, 7);
    }
    CHECK_STR(ast_dump(&a, file), "(load \"a.rig\")\n(proc main (params) (block))\n");
    token_list_free(list);

    String errors;
    CHECK_STR(parse_src(&a, "main :: () {}\n#load \"b.rig\";\nN :: 1;\n#load \"c.rig\";\n", &errors),
              "(proc main (params) (block))\n(load \"b.rig\")\n(const N (int 1))\n(load \"c.rig\")\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_load_escapes) {
    // The path is the string literal's bytes, its escapes decoded as any
    // string's are: "dir\\x.rig" names dir\x.rig.
    Arena a = arena_make();
    Token_List *list = src("#load \"dir\\\\x.rig\";\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->loads.count, 1);
    if (file->loads.count == 1) CHECK_STR(file->loads[0]->path, "dir\\x.rig");
    CHECK_STR(ast_dump(&a, file), "(load \"dir\\\\x.rig\")\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_load_in_a_body) {
    // Loads are declarations of the top level: in a body, one is reported
    // at its '#' and skipped up to its ';', and the body goes on.
    Arena a = arena_make();
    Token_List *list = src("main :: () { #load \"a.rig\"; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "1:14: #load can only be at the top level\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc main (params) (block))\n");
    token_list_free(list);

    // The statements after it are kept, and one without its ';' stops
    // before the block's '}', so the block still closes.
    String errors;
    CHECK_STR(body_dump(&a, "#load \"a.rig\";\n    if true { #load \"b.rig\"; }\n    x := 1;", &errors),
              "(block (if (bool true) (block)) (var x _ (int 1)))");
    CHECK_STR(errors,
              "2:5: #load can only be at the top level\n"
              "3:15: #load can only be at the top level\n");
    CHECK_STR(body_dump(&a, "#load \"a.rig\"", &errors), "(block)");
    CHECK_STR(errors, "2:5: #load can only be at the top level\n");
    // The skipping stops at the ';': a statement after it on the same line
    // is kept, so x is still declared.
    CHECK_STR(body_dump(&a, "#load \"a.rig\"; x := 1;\n    x = 2;", &errors),
              "(block (var x _ (int 1)) (assign = (name x) (int 2)))");
    CHECK_STR(errors, "2:5: #load can only be at the top level\n");

    // One without its ';' is skipped to the end of its line, no further: the
    // next statement is kept, so x is still declared.
    CHECK_STR(body_dump(&a, "#load \"a.rig\"\n    x := 1;\n    x = 2;", &errors),
              "(block (var x _ (int 1)) (assign = (name x) (int 2)))");
    CHECK_STR(errors, "2:5: #load can only be at the top level\n");
    // Nor past a brace on its line: the block it opens or closes is kept.
    CHECK_STR(body_dump(&a, "#load \"a.rig\" { x := 1; }", &errors), "(block (block (var x _ (int 1))))");
    CHECK_STR(errors, "2:5: #load can only be at the top level\n");
    CHECK_STR(body_dump(&a, "if true { #load \"a.rig\" }\n    x := 1;", &errors),
              "(block (if (bool true) (block)) (var x _ (int 1)))");
    CHECK_STR(errors, "2:15: #load can only be at the top level\n");
    // Where a block should start, after if, while, for or else, the same
    // message, rather than "expected '{'", and the statement is given up.
    CHECK_STR(body_dump(&a, "if true #load \"a.rig\";", &errors), "(block (error))");
    CHECK_STR(errors, "2:13: #load can only be at the top level\n");
    CHECK_STR(body_dump(&a, "if true {} else #load \"a.rig\";", &errors), "(block (error))");
    CHECK_STR(errors, "2:21: #load can only be at the top level\n");
    // Nor past the end of the file, in a body never closed, which ends
    // there, its procedure kept.
    CHECK_STR(parse_src(&a, "main :: () {\n    #load \"a.rig\"", &errors), "(proc main (params) (block))\n");
    CHECK_STR(errors,
              "2:5: #load can only be at the top level\n"
              "2:18: expected '}', found end of file\n");
    arena_free(&a);
}

TEST(parse_load_in_a_struct) {
    // A struct's fields are a list of declarations too, where a #load may be
    // written: it's reported as in a body, and the fields after it are kept.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "S :: struct {\n    #load \"a.rig\";\n    x: int;\n}\n", &errors), "(struct S (x int))\n");
    CHECK_STR(errors, "2:5: #load can only be at the top level\n");
    // One in column 1 too, when a field follows it or the '}' closes after
    // it: it stays among the fields.
    CHECK_STR(parse_src(&a, "S :: struct {\n#load \"a.rig\";\n    x: int;\n}\n", &errors), "(struct S (x int))\n");
    CHECK_STR(errors, "2:1: #load can only be at the top level\n");
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\n#load \"a.rig\";\n}\n", &errors), "(struct S (x int))\n");
    CHECK_STR(errors, "3:1: #load can only be at the top level\n");
    arena_free(&a);
}

TEST(parse_load_after_a_struct_never_closed) {
    // As after a body never closed: the #loads in column 1 right before the
    // next declaration (or the end) are read again at the top level, where
    // they're in their place, and aren't reported. So the one mistake, S's
    // '}' forgotten, gives one error, and the load is kept.
    Arena a = arena_make();
    Token_List *list = src("S :: struct {\n    x: int;\n#load \"a.rig\";\nmain :: () { y := helper(); }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:1: expected '}', found directive\n");
    CHECK_EQ(file->loads.count, 1);
    CHECK_STR(ast_dump(&a, file),
              "(broken S)\n(load \"a.rig\")\n(proc main (params) (block (var y _ (call helper))))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);

    // Up to the end of the file too.
    String errors;
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\n#load \"a.rig\";\n#load \"b.rig\";\n", &errors),
              "(broken S)\n(load \"a.rig\")\n(load \"b.rig\")\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    // A field after the load keeps it among the fields, reported.
    CHECK_STR(parse_src(&a, "S :: struct {\n#load \"a.rig\";\n    x: int;\nmain :: () {}\n", &errors),
              "(broken S)\n(proc main (params) (block))\n");
    CHECK_STR(errors,
              "2:1: #load can only be at the top level\n"
              "4:1: expected '}', found identifier 'main'\n");

    // A load not in column 1 is reported at once, and is neither kept nor
    // lost when the next declaration ends the fields: alone, after a field,
    list = src("S :: struct {\n    x: int;\n    #load \"a.rig\";\nmain :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "3:5: #load can only be at the top level\n"
              "4:1: expected '}', found identifier 'main'\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK_STR(ast_dump(&a, file), "(broken S)\n(proc main (params) (block))\n");
    token_list_free(list);
    // or after one in column 1, which it keeps among the fields too.
    list = src("S :: struct {\n#load \"a.rig\";\n    #load \"b.rig\";\nmain :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "2:1: #load can only be at the top level\n"
              "3:5: #load can only be at the top level\n"
              "4:1: expected '}', found identifier 'main'\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK_STR(ast_dump(&a, file), "(broken S)\n(proc main (params) (block))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_load_in_an_expression) {
    // Where an expression starts, the same message, rather than "expected
    // an expression", and the statement is given up.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "main :: () {\n    x := #load \"a.rig\";\n}\n", &errors),
              "(proc main (params) (block (var x _ (error))))\n");
    CHECK_STR(errors, "2:10: #load can only be at the top level\n");
    arena_free(&a);
}

TEST(parse_load_where_a_token_is_expected) {
    // Where a token should come, the same message, rather than "expected
    // ';'" or the like: a statement's ';', a call's ')', a field's name after
    // '.', a for loop's '..' after its first expression (a name there too,
    // where the iterator's ':' isn't asked for), a struct's field's ';', or
    // a load's ';'. The statement is given up in a body, the declaration
    // anywhere else, and the misplaced load's file isn't loaded, so the
    // program lacks it; but a load before it that is missing only its ';' is
    // kept (parse_load), its file loaded.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
    };
    Case cases[] = {
        {"main :: () {\n    x := 1 #load \"a.rig\";\n}\n", "2:12: #load can only be at the top level\n",
         "(proc main (params) (block (var x _ (error))))\n"},
        {"main :: () {\n    f(1 #load \"a.rig\");\n}\n", "2:9: #load can only be at the top level\n",
         "(proc main (params) (block (error)))\n"},
        {"main :: () {\n    x := a.#load \"a.rig\";\n}\n", "2:12: #load can only be at the top level\n",
         "(proc main (params) (block (var x _ (error (name a)))))\n"},
        {"main :: () {\n    for 0 #load \"a.rig\";\n}\n", "2:11: #load can only be at the top level\n",
         "(proc main (params) (block (error)))\n"},
        {"main :: () {\n    for a #load \"a.rig\";\n}\n", "2:11: #load can only be at the top level\n",
         "(proc main (params) (block (error)))\n"},
        {"S :: struct { a: int #load \"a.rig\"; }\n", "1:22: #load can only be at the top level\n", "(broken S)\n"},
        {"#load \"a.rig\" #load \"b.rig\";\n", "1:15: #load can only be at the top level\n", "(load \"a.rig\")\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK(file->lost_a_file);
        token_list_free(list);
    }
    arena_free(&a);
}

TEST(parse_load_in_a_type) {
    // Where a type is expected, or a directive after a signature, the same
    // message, rather than "expected a type" or "unknown directive", and the
    // declaration is given up, or in a body the statement.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "g : #load \"a.rig\";\nmain :: () {}\n", &errors),
              "(broken g)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:5: #load can only be at the top level\n");
    CHECK_STR(body_dump(&a, "x : #load \"a.rig\";", &errors), "(block (var x _ (error)))");
    CHECK_STR(errors, "2:9: #load can only be at the top level\n");
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: #load \"a.rig\";\n}\nmain :: () {}\n", &errors),
              "(broken S)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:8: #load can only be at the top level\n");
    CHECK_STR(parse_src(&a, "f :: (a: #load \"a.rig\") {}\n", &errors), "(broken f)\n");
    CHECK_STR(errors, "1:10: #load can only be at the top level\n");
    // Where a parameter should start, after the first.
    CHECK_STR(parse_src(&a, "f :: (a: int, #load \"a.rig\") {}\n", &errors), "(broken f)\n");
    CHECK_STR(errors, "1:15: #load can only be at the top level\n");
    CHECK_STR(parse_src(&a, "main :: () #load \"a.rig\" {}\n", &errors), "(broken main)\n");
    CHECK_STR(errors, "1:12: #load can only be at the top level\n");
    arena_free(&a);
}

TEST(parse_load_starting_the_next_line) {
    // A #load starting the line after a top-level declaration that stopped
    // short, outside any braces, is where the recovery resumes: it's read as
    // the top-level load it is, and kept. So it isn't misplaced, and the
    // error is what's missing before it: a body, a type or a value.
    Arena a = arena_make();
    const char *sources[] = {
        "f :: ()\n#load \"a.rig\";\nmain :: () {}\n",
        "g :\n#load \"a.rig\";\nmain :: () {}\n",
        "N ::\n#load \"a.rig\";\nmain :: () {}\n",
        "x : int =\n#load \"a.rig\";\nmain :: () {}\n",
    };
    const char *expected[] = {
        "2:1: expected '{', found directive\n",
        "2:1: expected a type, found directive\n",
        "2:1: expected an expression, found directive\n",
        "2:1: expected an expression, found directive\n",
    };
    const char *broken[] = {"f", "g", "N", "x"};
    for (s64 i = 0; i < 4; i++) {
        Token_List *list = src(sources[i]);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), expected[i]);
        CHECK_EQ(file->loads.count, 1);
        CHECK_STR(ast_dump(&a, file),
                  string_cstr(&a, string_printf(&a, "(broken %s)\n(load \"a.rig\")\n(proc main (params) (block))\n",
                                                broken[i])));
        CHECK(!file->lost_a_file);
        token_list_free(list);
    }

    // Braces are counted from where the declaration that stopped short
    // began, not from the file's start: main's '{', never closed, ended
    // before helper, main kept, so N's load is outside every brace, and
    // kept.
    Token_List *unclosed = src("main :: () {\nhelper :: () {}\nN ::\n#load \"a.rig\";\nf :: () {}\n");
    Ast_File *kept = parse(unclosed->tokens, &a, &unclosed->diag);
    CHECK_STR(messages(&a, &unclosed->diag),
              "2:1: expected '}', found identifier 'helper'\n"
              "4:1: expected an expression, found directive\n");
    CHECK_EQ(kept->loads.count, 1);
    CHECK_STR(ast_dump(&a, kept),
              "(proc main (params) (block))\n(proc helper (params) (block))\n(broken N)\n(load \"a.rig\")\n"
              "(proc f (params) (block))\n");
    token_list_free(unclosed);

    // Inside braces, it's misplaced there: the statement that failed at it
    // ends before it, and the body reads it as a misplaced load, said once
    // though both say it (parse_into).
    Token_List *list = src("main :: () {\n    x :=\n#load \"a.rig\";\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:1: #load can only be at the top level\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc main (params) (block (var x _ (error))))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_load_after_a_body_never_closed) {
    // A #load in column 1 belongs to the run of column-1 declarations that a
    // body never closed is taken to end before: it's read again at the top
    // level, where it's in its place, and not reported. So the one mistake,
    // main's '}' forgotten, gives one error, and the load is kept, as is
    // main, its body ending before the run.
    Arena a = arena_make();
    Token_List *list = src("main :: () {\n    x := 1;\nN :: 5;\n#load \"a.rig\";\nhelper :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:1: expected '}', found identifier 'N'\n");
    CHECK_EQ(file->loads.count, 1);
    CHECK_STR(ast_dump(&a, file),
              "(proc main (params) (block (var x _ (int 1))))\n(const N (int 5))\n(load \"a.rig\")\n"
              "(proc helper (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);

    // Up to the end of the file too, the load first in the run.
    String errors;
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n\n#load \"b.rig\";\nN :: 1;\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n(load \"b.rig\")\n(const N (int 1))\n");
    CHECK_STR(errors, "4:1: expected '}', found directive\n");

    // A #load in column 1 that stays in the body is reported: the body goes
    // on with another statement, or closes after it.
    CHECK_STR(parse_src(&a, "main :: () {\n#load \"a.rig\";\n    x := 1;\nhelper :: () {}\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n(proc helper (params) (block))\n");
    CHECK_STR(errors,
              "2:1: #load can only be at the top level\n"
              "4:1: expected '}', found identifier 'helper'\n");
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n#load \"a.rig\";\n}\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n");
    CHECK_STR(errors, "3:1: #load can only be at the top level\n");

    // Or a statement after it fails, which is given up alone: x := in
    // column 1 doesn't end the run, but the load stays in the body.
    list = src("main :: () {\n#load \"a.rig\";\nx := ;\n}\nhelper :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    diag_sort(&list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "2:1: #load can only be at the top level\n"
              "3:6: expected an expression, found ';'\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK_STR(ast_dump(&a, file), "(proc main (params) (block (var x _ (error))))\n(proc helper (params) (block))\n");
    token_list_free(list);

    // Or a statement of the run holds a block found never closed: the body
    // ends there, the statement its last, so the run stays in it, and its
    // load is reported, its file lost.
    list = src("f :: () {\n    x := 1;\n#load \"a.rig\";\n#if true {\n    y: string = 1;\n");
    file = parse(list->tokens, &a, &list->diag);
    diag_sort(&list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "3:1: #load can only be at the top level\n"
              "6:1: expected '}', found end of file\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK(file->lost_a_file);
    CHECK_STR(ast_dump(&a, file),
              "(proc f (params) (block (var x _ (int 1)) (#if (bool true) (block (var y string (int 1))))))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_load_inside_a_broken_body) {
    // After an error in a body, the statement alone is given up, and a
    // #load after it in the body's braces, column 1 or not, is misplaced, as
    // anywhere in a body: a load there isn't the next declaration, and
    // resuming at it would leave the body's '}' stray. Where it is the
    // failed statement's error, it's said once.
    Arena a = arena_make();
    const char *sources[] = {
        "f :: () {\n    x := ;\n#load \"a.rig\";\n}\nmain :: () {}\n",      // in column 1
        "f :: () {\n    x := 1\n#load \"a.rig\";\n}\nmain :: () {}\n",      // where the ';' should be
        "f :: () {\n    x := ;\n    #load \"a.rig\";\n}\nmain :: () {}\n",  // indented
    };
    const char *expected[] = {
        "2:10: expected an expression, found ';'\n3:1: #load can only be at the top level\n",
        "3:1: #load can only be at the top level\n",
        "2:10: expected an expression, found ';'\n3:5: #load can only be at the top level\n",
    };
    for (s64 i = 0; i < 3; i++) {
        Token_List *list = src(sources[i]);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), expected[i]);
        CHECK_EQ(file->loads.count, 0);
        CHECK(file->lost_a_file);
        CHECK_STR(ast_dump(&a, file), "(proc f (params) (block (var x _ (error))))\n(proc main (params) (block))\n");
        token_list_free(list);
    }
    arena_free(&a);
}

TEST(parse_load_later_on_a_line) {
    // The recovery resumes at a #load only where it starts a line: one later
    // on the line of a declaration, where its ';' should be, is misplaced,
    // and skipped with it.
    Arena a = arena_make();
    Token_List *list = src("N :: 1 #load \"a.rig\";\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "1:8: #load can only be at the top level\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK(file->lost_a_file);
    CHECK_STR(ast_dump(&a, file), "(broken N)\n(proc main (params) (block))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_load_before_a_declaration_on_its_line) {
    // After stray tokens, the recovery resumes at a declaration later on the
    // same line (declaration_after_stray_tokens). A #load it passes over on
    // the way isn't reported, as one skip_to_next_declaration passes over
    // isn't, but the file it names isn't loaded either, so the program lacks
    // it: after a stray '*', after a global's value, and after a load
    // missing its ';' (which is kept). With no #load passed over, nothing is
    // lost, and a declaration or a global after a load missing its ';' is
    // read whole.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"* #load \"a.rig\"; main :: () {}\n", "1:1: expected identifier, found '*'\n",
         "(proc main (params) (block))\n", true},
        {"counter : int = 1 2 #load \"a.rig\"; main :: () {}\n", "1:19: expected ';', found integer literal\n",
         "(broken counter)\n(proc main (params) (block))\n", true},
        {"#load \"a.rig\" ) #load \"b.rig\"; main :: () {}\n", "1:15: expected ';', found ')'\n",
         "(load \"a.rig\")\n(proc main (params) (block))\n", true},
        {"* main :: () {}\n", "1:1: expected identifier, found '*'\n", "(proc main (params) (block))\n", false},
        {"#load \"a.rig\" ) main :: () {}\n", "1:15: expected ';', found ')'\n",
         "(load \"a.rig\")\n(proc main (params) (block))\n", false},
        {"#load \"a.rig\" y: int = 5;\n", "1:15: expected ';', found identifier 'y'\n",
         "(load \"a.rig\")\n(var y int (int 5))\n", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    arena_free(&a);
}

TEST(parse_load_after_parentheses) {
    // A ')' followed by a #load isn't a signature's, as one followed by
    // #foreign is: at the top level, the load begins the next declaration.
    // So a declaration there missing its ';' before a #load line is reported
    // as that, not as a procedure mistyped: a value in parentheses,
    Arena a = arena_make();
    Token_List *list = src("x := (1 + 2)\n#load \"a.rig\";\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "2:1: expected ';', found directive\n");
    CHECK_EQ(file->loads.count, 1);
    CHECK_STR(ast_dump(&a, file), "(broken x)\n(load \"a.rig\")\n(proc main (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);
    // or a stray call outside any body, which keeps no name (broken_entry).
    String errors;
    CHECK_STR(parse_src(&a, "foo(1)\n#load \"a.rig\";\nmain :: () {}\n", &errors),
              "(broken)\n(load \"a.rig\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:4: expected '::', found '('\n");
    // A global's procedure type isn't taken for a signature with its '::'
    // mistyped either (variable_follows): the global is missing its ';', as
    // one of type int would be, and the load on the next line is kept.
    list = src("op : (int) -> int\n#load \"a.rig\";\nmain :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "2:1: expected ';', found directive\n");
    CHECK_EQ(file->loads.count, 1);
    CHECK_STR(ast_dump(&a, file), "(broken op)\n(load \"a.rig\")\n(proc main (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);
    // On the type's line, the load is misplaced, as after `op : int`.
    CHECK_STR(parse_src(&a, "op : (int) -> int #load \"a.rig\";\nmain :: () {}\n", &errors),
              "(broken op)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:19: #load can only be at the top level\n");
    // In a body, a local constant in parentheses isn't taken for a procedure
    // mistyped either; the load there begins no declaration, and is
    // reported as misplaced, once, the constant's statement given up.
    CHECK_STR(body_dump(&a, "N :: (1)\n#load \"a.rig\";", &errors), "(block (const N (error)))");
    CHECK_STR(errors, "3:1: #load can only be at the top level\n");
    arena_free(&a);
}

TEST(parse_load_without_a_string) {
    // The path is a string literal, and nothing else: a name is reported at
    // the name, and the parser goes on at the next declaration, keeping the
    // failed load as a broken entry, as any failed declaration is kept, but
    // with no name: a load declares none.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#load a;\nmain :: () {}\n", &errors), "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:7: expected a string after #load, as in #load \"other.rig\";\n");
    // But `#load ::` reads as a stray '#' before a name, and keeps the name
    // load (broken_entry).
    CHECK_STR(parse_src(&a, "#load :: () {}\nmain :: () {}\n", &errors),
              "(broken load)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:7: expected a string after #load, as in #load \"other.rig\";\n");

    // The next declaration may be a load, which is kept: losing it would
    // make every use of what it declares unknown too.
    Token_List *list = src("#load a;\n#load \"b.rig\";\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "1:7: expected a string after #load, as in #load \"other.rig\";\n");
    CHECK_EQ(file->loads.count, 1);
    if (file->loads.count == 1) CHECK_STR(file->loads[0]->path, "b.rig");
    token_list_free(list);

    // A string never closed was reported by the lexer, and isn't again.
    Diagnostics d = {};
    s32 unclosed = diag_add_file(&d, str("test.rig"), str("#load \"a.rig\nmain :: () {}\n"));
    Array<Token> tokens = lex(&d, unclosed, &a);
    file = parse(tokens, &a, &d);
    CHECK_STR(messages(&a, &d), "1:7: unterminated string literal\n");
    CHECK_STR(ast_dump(&a, file), "(broken)\n(proc main (params) (block))\n");
    array_free(&tokens);
    diag_free(&d);
    arena_free(&a);
}

TEST(parse_load_without_a_semicolon) {
    // The parser's usual message, but the load is kept: it's whole but for
    // its ';', and losing it would make every use of what it declares
    // unknown too. The declaration after it is parsed whole: a procedure, or
    // another load.
    Arena a = arena_make();
    Token_List *list = src("#load \"a.rig\"\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "2:1: expected ';', found identifier 'main'\n");
    CHECK_EQ(file->loads.count, 1);
    CHECK_STR(ast_dump(&a, file), "(load \"a.rig\")\n(proc main (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);

    String errors;
    CHECK_STR(parse_src(&a, "#load \"a.rig\"\n#load \"b.rig\";\nmain :: () {}\n", &errors),
              "(load \"a.rig\")\n(load \"b.rig\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:1: expected ';', found directive\n");
    // Whatever came instead of the ';' is skipped, up to the next
    // declaration, as after any error.
    CHECK_STR(parse_src(&a, "#load \"a.rig\" x;\nmain :: () {}\n", &errors),
              "(load \"a.rig\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:15: expected ';', found identifier 'x'\n");
    // A declaration later on the line is parsed whole.
    CHECK_STR(parse_src(&a, "#load \"a.rig\" main :: () {}\n", &errors),
              "(load \"a.rig\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:15: expected ';', found identifier 'main'\n");
    arena_free(&a);
}

TEST(parse_into_appends) {
    // Two files' tokens parsed into one tree, as the loader parses each file
    // a program is made of: the second file's declarations, its loads too,
    // follow the first's, each at a position in its own file.
    Arena a = arena_make();
    Diagnostics d = {};
    s32 first = diag_add_file(&d, str("main.rig"), str("#load \"b.rig\";\nmain :: () { helper(); }\n"));
    s32 second = diag_add_file(&d, str("b.rig"), str("#load \"c.rig\";\nhelper :: () {}\nN :: 1;\n"));
    Array<Token> first_tokens = lex(&d, first, &a);
    Array<Token> second_tokens = lex(&d, second, &a);
    Ast_File *file = arena_new<Ast_File>(&a);
    parse_into(file, first_tokens, &a, &d);
    parse_into(file, second_tokens, &a, &d);
    CHECK_STR(messages(&a, &d), "");
    CHECK_EQ(file->procs.count, 2);
    if (file->procs.count == 2) {
        CHECK_STR(file->procs[0]->name, "main");
        CHECK_EQ(file->procs[0]->pos.file, first);
        CHECK_STR(file->procs[1]->name, "helper");
        CHECK_EQ(file->procs[1]->pos.file, second);
    }
    CHECK_EQ(file->globals.count, 1);
    if (file->globals.count == 1) CHECK_EQ(file->globals[0]->pos.file, second);
    CHECK_EQ(file->loads.count, 2);
    if (file->loads.count == 2) {
        CHECK_STR(file->loads[0]->path, "b.rig");
        CHECK_EQ(file->loads[0]->pos.file, first);
        CHECK_STR(file->loads[1]->path, "c.rig");
        CHECK_EQ(file->loads[1]->pos.file, second);
    }
    // The dump goes file by file, in load order: the second file's load, at
    // line 1, comes after the first file's main, at line 2, and before the
    // second file's other declarations.
    CHECK_STR(ast_dump(&a, file),
              "(load \"b.rig\")\n"
              "(proc main (params) (block (call helper)))\n"
              "(load \"c.rig\")\n"
              "(proc helper (params) (block))\n"
              "(const N (int 1))\n");
    array_free(&first_tokens);
    array_free(&second_tokens);
    diag_free(&d);
    arena_free(&a);
}

// Issue #115: #run (spec 7.8). As an expression it's a prefix operator; at
// the top level, #run e; and #run { ... } are declarations of their own,
// kept in Ast_File.runs. A #run starting a line is where the recovery
// resumes, as at a #load, and one in column 1 is among the column-1
// declarations a body never closed is taken to end before.

TEST(parse_run_as_a_prefix_operator) {
    // #run binds as - and ! do: it takes the operand after it, and the
    // binary operators after that apply to the run's value.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "main :: () { x := #run f() + 1; }", &errors),
              "(proc main (params) (block (var x _ (binary + (run (call f)) (int 1)))))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "main :: () { x := #run (f() + 1); }", &errors),
              "(proc main (params) (block (var x _ (run (binary + (call f) (int 1))))))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "main :: () { x := -#run f(); y := #run -f(); z := #run #run f(); w := #run f() * 2; }",
                        &errors),
              "(proc main (params) (block (var x _ (unary - (run (call f)))) (var y _ (run (unary - (call f))))"
              " (var z _ (run (run (call f)))) (var w _ (binary * (run (call f)) (int 2)))))\n");
    CHECK_STR(errors, "");
    // Wherever a value goes: a constant's, an array's count.
    CHECK_STR(parse_src(&a, "N :: #run f();\ng : [#run f()]int;\n", &errors),
              "(const N (run (call f)))\n(var g (array (run (call f)) int))\n");
    CHECK_STR(errors, "");
    // The prefix operator's run isn't a top-level one: it runs for its
    // value, and has no procedure of its own.
    Token_List *list = src("N :: #run f();\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->runs.count, 0);
    CHECK_EQ(file->globals.count, 1);
    if (file->globals.count == 1 && file->globals[0]->kind == AST_CONST) {
        Ast *value = ((Ast_Const *)file->globals[0])->value;
        CHECK(value != nullptr && value->kind == AST_RUN);
        if (value && value->kind == AST_RUN) {
            CHECK(!((Ast_Run *)value)->is_top_level);
            CHECK(((Ast_Run *)value)->proc == nullptr);
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_top_level_runs) {
    // A top-level #run is a declaration of its own, in Ast_File.runs and
    // among the declarations in the dump: #run e; for any expression, the
    // whole of it up to the ';', or #run { ... }, a procedure named #run.
    Arena a = arena_make();
    Token_List *list = src("f :: () {}\n#run f();\n#run { x := 1; return; }\n#run 1 + 2;\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(proc f (params) (block))\n"
              "(run (call f))\n"
              "(run (block (var x _ (int 1)) (return)))\n"
              "(run (binary + (int 1) (int 2)))\n"
              "(proc main (params) (block))\n");
    CHECK_EQ(file->runs.count, 3);
    CHECK_EQ(file->procs.count, 2);
    CHECK_EQ(file->globals.count, 0);
    if (file->runs.count == 3) {
        for (s64 i = 0; i < 3; i++) CHECK(file->runs[i]->is_top_level);
        CHECK(file->runs[0]->operand != nullptr);
        CHECK(file->runs[0]->proc == nullptr);
        Ast_Proc *proc = file->runs[1]->proc;
        CHECK(proc != nullptr);
        if (proc) {
            CHECK_STR(proc->name, "#run");
            CHECK_EQ(proc->pos.line, 3);
            CHECK_EQ(proc->pos.col, 1);
            CHECK(proc->body != nullptr && proc->body->proc == proc);
        }
        CHECK(file->runs[1]->operand == nullptr);
    }
    if (file->procs.count == 2) CHECK(file->procs[1]->body->proc == file->procs[1]);
    token_list_free(list);

    // Runs and loads, two lists of their own, are merged into the dump by
    // position: before the first declaration, between two, and after the
    // last, a run before a load and a load before a run alike.
    String errors;
    CHECK_STR(parse_src(&a,
                        "#run a();\n#load \"x.rig\";\n#run b();\nmain :: () {}\n"
                        "#load \"y.rig\";\n#run c();\n#load \"z.rig\";\n#run d();\n",
                        &errors),
              "(run (call a))\n(load \"x.rig\")\n(run (call b))\n(proc main (params) (block))\n"
              "(load \"y.rig\")\n(run (call c))\n(load \"z.rig\")\n(run (call d))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_run_at_the_top_level_broken) {
    // A top-level #run that fails is a broken entry with no name, as a
    // failed #load is, and the recovery goes on after it.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#run f()\nmain :: () {}\n", &errors), "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:1: expected ';', found identifier 'main'\n");
    // But a #run { } whose block is never closed is kept, as a procedure
    // is, its block ending there; it never runs, its block having a
    // syntax error.
    CHECK_STR(parse_src(&a, "#run {\n    g();\n", &errors), "(run (block (call g)))\n");
    CHECK_STR(errors, "3:1: expected '}', found end of file\n");
    // Read as a stray '#' before a name, `#run ::` keeps the name run.
    CHECK_STR(parse_src(&a, "#run :: () {}\n", &errors), "(broken run)\n");
    CHECK_STR(errors, "1:6: expected an expression, found '::'\n");
    arena_free(&a);
}

TEST(parse_run_block_only_at_the_top_level) {
    // In a body, #run takes an expression, and a block isn't one.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "main :: () { x := #run { }; }", &errors),
              "(proc main (params) (block (var x _ (error))))\n");
    CHECK_STR(errors, "1:24: expected an expression, found '{'\n");
    // As a statement, indented, it doesn't end the body as a #run { in
    // column 1 would: the statement is given up, its block with it.
    CHECK_STR(parse_src(&a, "main :: () {\n    #run { g(); }\n}\n", &errors), "(proc main (params) (block (error)))\n");
    CHECK_STR(errors, "2:10: expected an expression, found '{'\n");
    arena_free(&a);
}

TEST(parse_run_in_a_body_is_a_statement) {
    // The parser takes it as an expression statement; the checker says a
    // #run there must be a value.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "main :: () { #run f(); }", &errors), "(proc main (params) (block (run (call f))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_run_starting_the_next_line) {
    // A #run starting the line after a top-level declaration that stopped
    // short is where the recovery resumes, as at a #load: it's read as the
    // top-level run it is, and the error is what's missing before it.
    Arena a = arena_make();
    const char *sources[] = {
        "f :: ()\n#run g();\nmain :: () {}\n",
        "g :\n#run g();\nmain :: () {}\n",
        "x := (1 + 2)\n#run g();\nmain :: () {}\n",
        "foo(1)\n#run g();\nmain :: () {}\n",
        "op : (int) -> int\n#run g();\nmain :: () {}\n",
    };
    const char *expected[] = {
        "2:1: expected '{', found directive\n",
        "2:1: expected a type, found directive\n",
        "2:1: expected ';', found directive\n",
        "1:4: expected '::', found '('\n",
        "2:1: expected ';', found directive\n",
    };
    const char *broken[] = {"(broken f)", "(broken g)", "(broken x)", "(broken)", "(broken op)"};
    for (s64 i = 0; i < 5; i++) {
        String errors;
        String dump = parse_src(&a, sources[i], &errors);
        CHECK_STR(errors, expected[i]);
        CHECK_STR(dump, string_cstr(&a, string_printf(&a, "%s\n(run (call g))\n(proc main (params) (block))\n",
                                                      broken[i])));
    }

    // A #run is a value too, so on the line after a declaration still
    // waiting for one, it's that value: no error.
    String errors;
    CHECK_STR(parse_src(&a, "N ::\n    #run f();\nx : int =\n#run f();\nmain :: () {}\n", &errors),
              "(const N (run (call f)))\n(var x int (run (call f)))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_run_after_a_body_never_closed) {
    // A #run in column 1 belongs to the run of column-1 declarations that a
    // body never closed is taken to end before, as a #load does; and
    // #run { in column 1, which only the top level can hold, ends the body
    // as a procedure's declaration does. Among a struct's fields, a #run in
    // column 1 ends them too.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n#run g();\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n(run (call g))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    // Followed by another statement, it stays in the body.
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n#run g();\n    y := 2;\n}\n", &errors),
              "(proc main (params) (block (var x _ (int 1)) (run (call g)) (var y _ (int 2))))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n#run {\n    g();\n}\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n(run (block (call g)))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\n#run g();\nmain :: () {}\n", &errors),
              "(broken S)\n(run (call g))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    // Indented, it's where a field's name should be.
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\n    #run g();\n}\nmain :: () {}\n", &errors),
              "(broken S)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:5: expected a field's name, found directive\n");

    // After an error in a body, the statement alone is given up: a #run
    // g(); in column 1 after it is a statement of the body, which closes
    // at its '}'. But a #run { in column 1 ends the body, never closed, as
    // without the error, main kept, and its own block's broken statement
    // is given up alone too.
    CHECK_STR(parse_src(&a, "main :: () {\n    x := ;\n#run g();\n}\nh :: () { y := ; }", &errors),
              "(proc main (params) (block (var x _ (error)) (run (call g))))\n"
              "(proc h (params) (block (var y _ (error))))\n");
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n5:16: expected an expression, found ';'\n");
    CHECK_STR(parse_src(&a, "main :: () {\n    x := ;\n#run {\n    y := ;\n}", &errors),
              "(proc main (params) (block (var x _ (error))))\n(run (block (var y _ (error))))\n");
    CHECK_STR(errors,
              "2:10: expected an expression, found ';'\n3:1: expected '}', found directive\n"
              "4:10: expected an expression, found ';'\n");
    arena_free(&a);
}

// Issue #116: #import (spec 2.14). #import "NAME"; names a module that
// ships with rig, which the loader finds (load.h); the parser records it as
// it records a #load, an Ast_Load with is_import set, and every rule a
// #load has where it's misplaced, #import has too.

TEST(parse_import) {
    // The name is kept as the load's path, where the string is written, and
    // the dump shows it as an import; a #load stays a load.
    Arena a = arena_make();
    Token_List *list = src("#import \"Basic\";\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->loads.count, 1);
    if (file->loads.count == 1) {
        CHECK(file->loads[0]->is_import);
        CHECK_STR(file->loads[0]->path, "Basic");
        CHECK_EQ(file->loads[0]->path_pos.line, 1);
        CHECK_EQ(file->loads[0]->path_pos.col, 9);
    }
    CHECK_STR(ast_dump(&a, file), "(import \"Basic\")\n(proc main (params) (block))\n");
    token_list_free(list);

    list = src("#load \"a.rig\";\nmain :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->loads.count, 1);
    if (file->loads.count == 1) CHECK(!file->loads[0]->is_import);
    CHECK_STR(ast_dump(&a, file), "(load \"a.rig\")\n(proc main (params) (block))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_import_errors) {
    // Each of #load's mistakes, made with #import: the message names the
    // directive written, and the program lacks the module when the parser
    // can't keep it.
    Arena a = arena_make();
    // No string: the example is a module's name, not a file's.
    Token_List *list = src("#import Basic;\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "1:9: expected a string after #import, as in #import \"Basic\";\n");
    CHECK(file->lost_a_file);
    token_list_free(list);

    // Inside a body.
    list = src("main :: () { #import \"Basic\"; }\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "1:14: #import can only be at the top level\n");
    CHECK_EQ(file->loads.count, 0);
    CHECK(file->lost_a_file);
    token_list_free(list);

    // Starting the line after a declaration that stopped short: the
    // recovery resumes at it, and keeps it.
    list = src("f :: ()\n#import \"Basic\";\nmain :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "2:1: expected '{', found directive\n");
    CHECK_STR(ast_dump(&a, file), "(broken f)\n(import \"Basic\")\n(proc main (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);

    // In column 1 after a struct never closed, it's read again at the top
    // level, and kept, as #load's twin test has it.
    list = src("S :: struct {\n    x: int;\n#import \"Basic\";\nmain :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:1: expected '}', found directive\n");
    CHECK_STR(ast_dump(&a, file), "(broken S)\n(import \"Basic\")\n(proc main (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_import_misplaced) {
    // #load's misplaced cases, made with #import: where an expression, a
    // token or a type is expected, and later on a declaration's line, the
    // message names #import and the program lacks the module; one in a body
    // after a broken statement is misplaced as anywhere in a body; a
    // recovery that passes over an #import on the way to a declaration later
    // on its line loses it too; and after a value or a procedure type in
    // parentheses, the #import on the next line begins the next declaration
    // and is kept.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"main :: () {\n    x := #import \"Basic\";\n}\n", "2:10: #import can only be at the top level\n",
         "(proc main (params) (block (var x _ (error))))\n", true},
        {"main :: () {\n    x := 1 #import \"Basic\";\n}\n", "2:12: #import can only be at the top level\n",
         "(proc main (params) (block (var x _ (error))))\n", true},
        {"main :: () {\n    f(1 #import \"Basic\");\n}\n", "2:9: #import can only be at the top level\n",
         "(proc main (params) (block (error)))\n", true},
        {"main :: () {\n    x := a.#import \"Basic\";\n}\n", "2:12: #import can only be at the top level\n",
         "(proc main (params) (block (var x _ (error (name a)))))\n", true},
        {"main :: () {\n    for 0 #import \"Basic\";\n}\n", "2:11: #import can only be at the top level\n",
         "(proc main (params) (block (error)))\n", true},
        {"main :: () {\n    for a #import \"Basic\";\n}\n", "2:11: #import can only be at the top level\n",
         "(proc main (params) (block (error)))\n", true},
        {"S :: struct { a: int #import \"Basic\"; }\n", "1:22: #import can only be at the top level\n", "(broken S)\n",
         true},
        {"#import \"Alpha\" #import \"Beta\";\n", "1:17: #import can only be at the top level\n",
         "(import \"Alpha\")\n", true},
        {"g : #import \"Basic\";\nmain :: () {}\n", "1:5: #import can only be at the top level\n",
         "(broken g)\n(proc main (params) (block))\n", true},
        {"S :: struct {\n    x: #import \"Basic\";\n}\nmain :: () {}\n", "2:8: #import can only be at the top level\n",
         "(broken S)\n(proc main (params) (block))\n", true},
        {"f :: (a: #import \"Basic\") {}\n", "1:10: #import can only be at the top level\n", "(broken f)\n", true},
        {"f :: (a: int, #import \"Basic\") {}\n", "1:15: #import can only be at the top level\n", "(broken f)\n",
         true},
        {"main :: () #import \"Basic\" {}\n", "1:12: #import can only be at the top level\n", "(broken main)\n",
         true},
        {"N :: 1 #import \"Basic\";\nmain :: () {}\n", "1:8: #import can only be at the top level\n",
         "(broken N)\n(proc main (params) (block))\n", true},
        {"op : (int) -> int #import \"Basic\";\nmain :: () {}\n", "1:19: #import can only be at the top level\n",
         "(broken op)\n(proc main (params) (block))\n", true},
        {"f :: () {\n    x := ;\n#import \"Basic\";\n}\nmain :: () {}\n",
         "2:10: expected an expression, found ';'\n3:1: #import can only be at the top level\n",
         "(proc f (params) (block (var x _ (error))))\n(proc main (params) (block))\n", true},
        {"* #import \"Basic\"; main :: () {}\n", "1:1: expected identifier, found '*'\n",
         "(proc main (params) (block))\n", true},
        {"x := (1 + 2)\n#import \"Basic\";\nmain :: () {}\n", "2:1: expected ';', found directive\n",
         "(broken x)\n(import \"Basic\")\n(proc main (params) (block))\n", false},
        {"op : (int) -> int\n#import \"Basic\";\nmain :: () {}\n", "2:1: expected ';', found directive\n",
         "(broken op)\n(import \"Basic\")\n(proc main (params) (block))\n", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    arena_free(&a);
}

// Issue #116: #compiler procedures (spec 7.9). A procedure the compiler
// implements is declared with #compiler after its signature, and no body.

TEST(parse_compiler_procedures) {
    // The directive is kept, where it's written, and the body stays null.
    Arena a = arena_make();
    Token_List *list = src("make :: (name: string) -> Workspace #compiler;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file), "(proc make (params (name string)) (returns Workspace) (compiler))\n");
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) {
        Ast_Proc *proc = file->procs[0];
        CHECK(proc->is_compiler);
        CHECK(!proc->is_foreign);
        CHECK_EQ(proc->compiler_pos.line, 1);
        CHECK_EQ(proc->compiler_pos.col, 37);
        CHECK(proc->body == nullptr);
    }
    token_list_free(list);

    // The compiler's procedure is no C function, so #c_call has no place
    // before it, as before #foreign; #no_abc is a body's, and none follows.
    String errors;
    parse_src(&a, "f :: () #c_call #compiler;\n", &errors);
    CHECK_STR(errors, "1:9: a #compiler procedure is the compiler's: it takes no '#c_call'\n");
    parse_src(&a, "f :: () #no_abc #compiler;\n", &errors);
    CHECK_STR(errors, "1:17: expected '{', found directive\n");
    // A body after it is no part of it: the ';' must come next.
    parse_src(&a, "f :: () #compiler {}\n", &errors);
    CHECK_STR(errors, "1:19: expected ';', found '{'\n");
    arena_free(&a);
}

// Issue #147: #if (spec 4.9).

TEST(parse_if_directive_at_the_top_level) {
    // A top-level #if's branches hold top-level declarations, in source
    // order, and nothing of them is in the file's lists: the #if itself is
    // in Ast_File.ifs, the loader's to decide.
    Arena a = arena_make();
    Token_List *list = src("#if OS == .WINDOWS {\n    f :: () {}\n    N :: 1;\n    #load \"w.rig\";\n} else {\n"
                           "    g : int;\n}\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(#if (binary == (name OS) (dot WINDOWS)) (block (proc f (params) (block)) (const N (int 1)) "
              "(load \"w.rig\")) (block (var g int)))\n"
              "(proc main (params) (block))\n");
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_If_Directive *chain = file->ifs[0];
        CHECK_EQ(chain->kind, AST_IF_DIRECTIVE);
        CHECK(chain->is_top_level);
        CHECK(!chain->decided);
        CHECK(chain->taken == nullptr);
        CHECK_EQ(chain->pos.line, 1);
        CHECK_EQ(chain->pos.col, 1);
        CHECK(chain->else_part != nullptr && chain->else_part->kind == AST_BLOCK);
    }
    CHECK_EQ(file->procs.count, 1);
    CHECK_EQ(file->globals.count, 0);
    CHECK_EQ(file->loads.count, 0);
    CHECK_EQ(file->runs.count, 0);
    token_list_free(list);

    // Among the other declarations, the dump has it in its place, as a load
    // or a run: before a declaration, between a load and a run, and last.
    String errors;
    CHECK_STR(parse_src(&a, "#if A {}\n#load \"x.rig\";\n#if B {}\n#run f();\nmain :: () {}\n#if C {}\n", &errors),
              "(#if (name A) (block))\n(load \"x.rig\")\n(#if (name B) (block))\n(run (call f))\n"
              "(proc main (params) (block))\n(#if (name C) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_if_directive_chains) {
    // `else #if` is the chain's next arm, in the arm before's else part, as
    // `else if` is an if's: the dump nests to the right. With no else, the
    // arm has none.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#if A {} else #if B {} else #if C {} else {}\n", &errors),
              "(#if (name A) (block) (#if (name B) (block) (#if (name C) (block) (block))))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "#if A {}\n", &errors), "(#if (name A) (block))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "#if A {} else #if B {}\n", &errors), "(#if (name A) (block) (#if (name B) (block)))\n");
    CHECK_STR(errors, "");
    // In a body too.
    CHECK_STR(body_dump(&a, "#if A {} else #if B {} else #if C {} else {}", &errors),
              "(block (#if (name A) (block) (#if (name B) (block) (#if (name C) (block) (block)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "#if A {}", &errors), "(block (#if (name A) (block)))");
    CHECK_STR(errors, "");
    // Every arm of a top-level chain is a top-level one; only the first is
    // in Ast_File.ifs, and a nested #if is its branch's, not the file's.
    Token_List *list = src("#if A {\n    #if B {}\n} else #if C {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_If_Directive *first = file->ifs[0];
        CHECK(first->is_top_level);
        Ast_If_Directive *second = (Ast_If_Directive *)first->else_part;
        CHECK(second != nullptr && second->kind == AST_IF_DIRECTIVE && second->is_top_level);
        CHECK_EQ(first->then_block->statements.count, 1);
        if (first->then_block->statements.count == 1) {
            Ast *nested = first->then_block->statements[0];
            CHECK(nested->kind == AST_IF_DIRECTIVE && ((Ast_If_Directive *)nested)->is_top_level);
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_if_directive_in_a_body) {
    // In a body it's a statement among the block's, its branches blocks of
    // statements; it isn't a top-level one.
    Arena a = arena_make();
    const char *text = "main :: () { #if true { x := 1; } else { x := 2; } y := x; }\n";
    String errors;
    CHECK_STR(parse_src(&a, text, &errors),
              "(proc main (params) (block (#if (bool true) (block (var x _ (int 1))) (block (var x _ (int 2)))) "
              "(var y _ (name x))))\n");
    CHECK_STR(errors, "");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->ifs.count, 0);
    if (file->procs.count == 1 && file->procs[0]->body->statements.count == 2) {
        Ast *statement = file->procs[0]->body->statements[0];
        CHECK_EQ(statement->kind, AST_IF_DIRECTIVE);
        CHECK(!((Ast_If_Directive *)statement)->is_top_level);
    } else {
        CHECK(!"main's body has the #if and y");
    }
    token_list_free(list);
    // Its branches are a body's blocks: no procedure there, its statement
    // given up.
    CHECK_STR(parse_src(&a, "main :: () {\n    #if A {\n        helper :: () {}\n    }\n}\n", &errors),
              "(proc main (params) (block (#if (name A) (block (const helper (error))))))\n");
    CHECK_STR(errors, "3:9: procedures can only be declared at the top level, for now\n");
    arena_free(&a);
}

TEST(parse_else_if_after_if_directive_is_refused) {
    // `else if` after an #if is the if statement, which isn't compiled
    // conditionally: refused at the `if`, the #if given up as a broken entry
    // with no name.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#if A {} else if B {}\nmain :: () {}\n", &errors),
              "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:15: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n");
    body_dump(&a, "#if A {} else if B {}", &errors);
    CHECK_STR(errors, "2:19: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n");
    arena_free(&a);
}

TEST(parse_if_directive_in_a_struct) {
    // A struct's fields can't be conditional, for now: the struct is given
    // up, its name kept. In column 1, the #if ends fields whose '}' is
    // missing, as a column-1 #run does, and is read as the top level's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\n    #if A { y: int; }\n}\nmain :: () {}\n", &errors),
              "(broken S)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:5: #if can't be among a struct's fields, for now\n");
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\n#if A { y: int; }\nmain :: () {}\n", &errors),
              "(broken S)\n(#if (name A) (block (var y int)))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    arena_free(&a);
}

TEST(parse_if_directive_in_column_1_in_a_type) {
    // An #if in column 1 among a type's fields or members is one mistake
    // when the type's '}' is there (issue #355), as an indented one is: the
    // type is given up, up to that '}'. With the '}' missing, it's the top
    // level's, and read there.
    Arena a = arena_make();
    struct {
        const char *text;  // main follows each
        const char *errors;
        const char *dump;
    } cases[] = {
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        {"S :: struct {\n    x: int;\n#if A {\n    y: int;\n} else #if B\n{\n    y: u8;\n}\nelse {\n    y: s8;\n}\n"
         "    z: int;\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        {"U :: union {\n    x: int;\n#if A { y: int; }\n}\n", "3:1: #if can't be among a union's members, for now\n",
         "(broken U)\n"},
        {"U :: union #tagged {\n    x: int;\n#if A { y: int; }\n}\n",
         "3:1: #if can't be among a union's members, for now\n", "(broken U)\n"},
        {"E :: enum {\n    P;\n#if A { Q; }\n    R;\n}\n", "3:1: #if can't be among an enum's members, for now\n",
         "(broken E)\n"},
        // In an anonymous member: up to the '}' of the type it's in.
        {"S :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\n    z: int;\n}\n",
         "4:1: #if can't be among a union's members, for now\n", "(broken S)\n"},
        // A procedure in a branch after that member is the branch's.
        {"S :: struct {\n    union {\n#if A { y: int; }\n    };\n#if B {\nf :: () { }\n}\n}\n",
         "3:1: #if can't be among a union's members, for now\n", "(broken S)\n"},
        // After a generic struct's parameters and its #modify block.
        {"S :: struct (T: Type) #modify { return true; } {\n    x: T;\n#if A { y: T; }\n    z: T;\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // Its condition, or its branch's '{', isn't looked at.
        {"S :: struct {\n#if A :: 1 { y: int; }\n}\n", "2:1: #if can't be among a struct's fields, for now\n",
         "(broken S)\n"},
        // Whatever is in column 1 before the '}' is the type's: another #if,
        // a procedure in a branch, after an indented #if too.
        {"S :: struct {\n    #if A {\nf :: () { if x { } }\n}\n#if B { y: int; }\n}\n",
         "2:5: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // A procedure in the #if's own branch doesn't make it the top level's.
        {"S :: struct {\n    x: int;\n#if A {\nf :: () { }\n}\n    z: int;\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // A #run of a call in column 1 doesn't say the '}' is missing.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n#run g();\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // Loads before it are misplaced.
        {"S :: struct {\n#load \"a.rig\";\n#if A { y: int; }\n}\n",
         "2:1: #load can only be at the top level\n3:1: #if can't be among a struct's fields, for now\n",
         "(broken S)\n"},
        // In a branch, whose '}' isn't the type's.
        {"#if B {\nS :: struct {\n    x: int;\n#if A { y: int; }\n}\nN :: 1;\n}\n",
         "4:1: #if can't be among a struct's fields, for now\n", "(#if (name B) (block (broken S) (const N (int 1))))\n"},
        {"#if B {\nS :: struct {\n    x: int;\n#if A { y: int; }\nN :: 1;\n}\n",
         "4:1: expected '}', found directive\n",
         "(#if (name B) (block (broken S) (#if (name A) (block (var y int))) (const N (int 1))))\n"},
        // Nor with an anonymous member open: the member's '}' and the
        // branch's are there, the type's isn't.
        {"#if B {\nS :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\nN :: 1;\n}\n",
         "5:1: expected '}', found directive\n6:6: expected identifier, found ';'\n"
         "8:1: expected identifier, found '}'\n",
         "(#if (name B) (block (broken S) (#if (name A) (block (var y int)))))\n(broken)\n(const N (int 1))\n"
         "(broken)\n"},
        // A procedure in the branch after the type doesn't say its '}' is
        // missing: only the type's comes before it.
        {"#if B {\nS :: struct {\n    x: int;\n#if A { y: int; }\n}\nf :: () { }\n}\n",
         "4:1: #if can't be among a struct's fields, for now\n",
         "(#if (name B) (block (broken S) (proc f (params) (block))))\n"},
        // What follows the type on the next line is read, indented too.
        {"#if B {\n    S :: struct {\n        x: int;\n#if A { y: int; }\n    }\n    N :: 1;\n}\n",
         "4:1: #if can't be among a struct's fields, for now\n", "(#if (name B) (block (broken S) (const N (int 1))))\n"},
        // The '}' missing, the #if's declarations are kept.
        {"S :: struct {\n    x: int;\n#if A { f :: () {} } else { f :: () {} }\n",
         "3:1: expected '}', found directive\n",
         "(broken S)\n(#if (name A) (block (proc f (params) (block))) (block (proc f (params) (block))))\n"},
        {"E :: enum {\n    P;\n#if A {\n    f :: () {}\n}\n", "3:1: expected '}', found directive\n",
         "(broken E)\n(#if (name A) (block (proc f (params) (block))))\n"},
        {"S :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\n",
         "4:1: expected '}', found directive\n5:5: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(broken)\n"},
        // So are the loads in column 1 right before it.
        {"S :: struct {\n    x: int;\n#load \"a.rig\";\n#if A { f :: () {} }\n",
         "3:1: expected '}', found directive\n",
         "(broken S)\n(load \"a.rig\")\n(#if (name A) (block (proc f (params) (block))))\n"},
        // With the '}' missing, an indented #if is still the type's.
        {"S :: struct {\n    x: int;\n    #if A { y: int; }\n",
         "3:5: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // A '}' too many after a procedure isn't taken for the type's.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\nf :: () { } }\n",
         "3:1: expected '}', found directive\n4:13: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(proc f (params) (block))\n(broken)\n"},
        {"S :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\nf :: () { } }\n",
         "4:1: expected '}', found directive\n5:5: expected identifier, found '}'\n"
         "6:13: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(broken)\n(proc f (params) (block))\n(broken)\n"},
        // One in the type's column after any other declaration only the top
        // level has is the type's, the #if and that one pasted into it.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\nT :: struct { a: int; }\n}\n",
         "3:1: expected '}', found directive\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(struct T (a int))\n"},
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n#run { }\n}\n",
         "3:1: expected '}', found directive\n", "(broken S)\n(#if (name A) (block (var y int)))\n(run (block))\n"},
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n#scope_export\n}\n",
         "3:1: expected '}', found directive\n", "(broken S)\n(#if (name A) (block (var y int)))\n"},
        // But one inside braces opened after the #if doesn't say the '}' is
        // missing, an anonymous member's too.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n    union {\n        z: int;\nf :: () { }\n    };\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        const char *text = string_cstr(&a, string_printf(&a, "%smain :: () {}\n", cases[i].text));
        const char *dump = string_cstr(&a, string_printf(&a, "%s(proc main (params) (block))\n", cases[i].dump));
        CHECK_STR(parse_src(&a, text, &errors), dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(parse_if_directive_with_unindented_contents) {
    // Branches written the C way, unindented, as after #ifdef. No column-1
    // rule ends a branch: its declarations are its own up to its '}', and
    // what follows is the top level's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#if A {\nf :: () {}\nN :: 1;\n}\nmain :: () {}\n", &errors),
              "(#if (name A) (block (proc f (params) (block)) (const N (int 1))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    // Every kind of declaration, a nested #if too.
    CHECK_STR(parse_src(&a,
                        "#if A {\nG := 1;\nS :: struct { x: int; }\n#load \"a.rig\";\n#import \"Basic\";\n#run f();\n"
                        "#run { g(); }\n#if B {\nh :: () {}\n}\n}\nmain :: () {}\n",
                        &errors),
              "(#if (name A) (block (var G _ (int 1)) (struct S (x int)) (load \"a.rig\") (import \"Basic\") "
              "(run (call f)) (run (block (call g))) (#if (name B) (block (proc h (params) (block))))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_if_directive_recovers_inside_a_branch) {
    // A syntax error inside a branch is recovered from as at the top level,
    // the broken declaration kept in the branch; the skipping stops at the
    // '}' that closes the branch, so it still closes there, and what follows
    // is the top level's. One in a body there loses its statement alone.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#if A {\n    f :: () { x := ; }\n    g :: () {}\n}\nmain :: () {}\n", &errors),
              "(#if (name A) (block (proc f (params) (block (var x _ (error)))) (proc g (params) (block))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "2:20: expected an expression, found ';'\n");
    // Stopped right at the '}'.
    CHECK_STR(parse_src(&a, "#if A {\n    N :: 1\n}\nmain :: () {}\n", &errors),
              "(#if (name A) (block (broken N)))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected ';', found '}'\n");
    // Skipping to it, in the else branch, nested in another branch.
    CHECK_STR(parse_src(&a, "#if A {} else {\n    #if B {\n        x := 1 2;\n    }\n    g :: () {}\n}\n", &errors),
              "(#if (name A) (block) (block (#if (name B) (block (broken x))) (proc g (params) (block))))\n");
    CHECK_STR(errors, "3:16: expected ';', found integer literal\n");
    // Stray tokens before a declaration on the same line are skipped, but
    // not past the branch's '}'.
    CHECK_STR(parse_src(&a, "#if A { * N :: 1; }\nmain :: () {}\n", &errors),
              "(#if (name A) (block (const N (int 1))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:9: expected identifier, found '*'\n");
    CHECK_STR(parse_src(&a, "#if A { * } N :: 1;\nmain :: () {}\n", &errors),
              "(#if (name A) (block (broken)))\n(const N (int 1))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:9: expected identifier, found '*'\n");
    // A body never closed in a branch written the C way, unindented, ends
    // before the next column-1 declaration, which stays in the branch, its
    // procedure kept: the branch still closes at its '}'.
    CHECK_STR(parse_src(&a, "#if A {\nf :: () {\n    x := 1;\ng :: () {}\n}\nmain :: () {}\n", &errors),
              "(#if (name A) (block (proc f (params) (block (var x _ (int 1)))) (proc g (params) (block))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "4:1: expected '}', found identifier 'g'\n");
    arena_free(&a);
}

TEST(parse_if_directive_in_column_1_resumes) {
    // An #if starting a line outside every brace is where the recovery
    // resumes, as a #load or a #run is, and after a signature it's where the
    // body's '{' should be; one in column 1 is among the declarations a
    // body never closed is taken to end before, and the skipping resumes at
    // it inside braces too.
    Arena a = arena_make();
    const char *sources[] = {
        "N ::\n#if A { M :: 1; }\nmain :: () {}\n",
        "f :: ()\n#if A { M :: 1; }\nmain :: () {}\n",
        "g :\n#if A { M :: 1; }\nmain :: () {}\n",
        "x := (1 + 2)\n#if A { M :: 1; }\nmain :: () {}\n",
        "foo(1)\n#if A { M :: 1; }\nmain :: () {}\n",
        "op : (int) -> int\n#if A { M :: 1; }\nmain :: () {}\n",
    };
    const char *expected[] = {
        "2:1: expected an expression, found directive\n",
        "2:1: expected '{', found directive\n",
        "2:1: expected a type, found directive\n",
        "2:1: expected ';', found directive\n",
        "1:4: expected '::', found '('\n",
        "2:1: expected ';', found directive\n",
    };
    const char *broken[] = {"(broken N)", "(broken f)", "(broken g)", "(broken x)", "(broken)", "(broken op)"};
    for (s64 i = 0; i < 6; i++) {
        String errors;
        String dump = parse_src(&a, sources[i], &errors);
        CHECK_STR(errors, expected[i]);
        CHECK_STR(dump, string_cstr(&a, string_printf(&a,
                                                      "%s\n(#if (name A) (block (const M (int 1))))\n"
                                                      "(proc main (params) (block))\n",
                                                      broken[i])));
    }

    // Indented too, at the top level and in a branch, where the nested #if
    // stays in the branch: where the declaration stopped, and skipping.
    String errors;
    CHECK_STR(parse_src(&a, "#if A {\n    N ::\n    #if B { M :: 1; }\n}\nmain :: () {}\n", &errors),
              "(#if (name A) (block (broken N) (#if (name B) (block (const M (int 1))))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:5: expected an expression, found directive\n");
    CHECK_STR(parse_src(&a, "N :: 1 2\n    #if A { M :: 1; }\nmain :: () {}\n", &errors),
              "(broken N)\n(#if (name A) (block (const M (int 1))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:8: expected ';', found integer literal\n");
    CHECK_STR(parse_src(&a, "#if A {\n    N :: 1 2\n    #if B {}\n}\nmain :: () {}\n", &errors),
              "(#if (name A) (block (broken N) (#if (name B) (block))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:12: expected ';', found integer literal\n");
    CHECK_STR(parse_src(&a, "foo(1)\n    #if B { M :: 1; }\nmain :: () {}\n", &errors),
              "(broken)\n(#if (name B) (block (const M (int 1))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:4: expected '::', found '('\n");

    // A body never closed ends before the column-1 globals and #ifs right
    // before the end: both are the top level's, and f is kept.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\nG := 2;\n#if A {}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (int 1))))\n(var G _ (int 2))\n(#if (name A) (block))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found identifier 'G'\n");
    // Followed by another statement, the #if stays in the body, a statement
    // of it: in column 1 it doesn't end the body by itself.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\n#if A {}\n    y := 2;\n}\n", &errors),
              "(proc f (params) (block (var x _ (int 1)) (#if (name A) (block)) (var y _ (int 2))))\n");
    CHECK_STR(errors, "");
    // After an error in a body, the statement alone is given up: a column-1
    // #if after it, right before the end of a body never closed, is still
    // the top level's, the body said never closed there, and an indented
    // one is a statement of the body.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := ;\n#if A {}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (error))))\n(#if (name A) (block))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "f :: () {\n    x := ;\n    #if A {}\n}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (error)) (#if (name A) (block))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n");
    // The body's statement failing right at a column-1 #if keeps it.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1 +\n#if A {}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (error (int 1)))))\n(#if (name A) (block))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected an expression, found directive\n");

    // A column-1 #if whose branch declares a procedure or a struct, which no
    // body's #if can, is the top level's, as a #run { is: it ends a body
    // never closed by itself, and its branches are read as the top level's.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\n#if true {\n    helper :: () {}\n}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (int 1))))\n(#if (bool true) (block (proc helper (params) (block))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "f :: () {\n#if A {} else {\n    S :: struct { x: int; }\n}\nmain :: () {}\n", &errors),
              "(proc f (params) (block))\n(#if (name A) (block) (block (struct S (x int))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "2:1: expected '}', found directive\n");
    // So is one whose branch holds a #run { }, which no body can either,
    // indented or not.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\n#if A {\n    #run { g(); }\n}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (run (block (call g)))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\n#if A {\n#run { g(); }\n}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (run (block (call g)))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    // So is one whose nested #if's branch declares it, right inside its
    // braces, indented or not, in an else too.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\n#if A {\n    #if B {\n        g :: () {}\n    }\n}\nmain :: () {}\n",
                        &errors),
              "(proc f (params) (block (var x _ (int 1))))\n"
              "(#if (name A) (block (#if (name B) (block (proc g (params) (block))))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "f :: () {\n    x := 1;\n#if A {\n#if B {\ng :: () {}\n}\n}\nmain :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (int 1))))\n"
              "(#if (name A) (block (#if (name B) (block (proc g (params) (block))))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "f :: () {\n#if A {\n    #if B {} else #if C {} else {\n        S :: struct {}\n    }\n}\n", &errors),
              "(proc f (params) (block))\n"
              "(#if (name A) (block (#if (name B) (block) (#if (name C) (block) (block (struct S))))))\n");
    CHECK_STR(errors, "2:1: expected '}', found directive\n");
    // A procedure in a block of a nested branch, not right inside it, isn't
    // one: no branch can hold a block, so the #if is a body's statement, and
    // the procedure's statement is given up.
    CHECK_STR(parse_src(&a, "f :: () {\n#if A {\n    #if B {\n        if c {\n            g :: () {}\n        }\n    }\n}\n}\n",
                        &errors),
              "(proc f (params) (block (#if (name A) (block (#if (name B) (block (if (name c) (block (const g "
              "(error))))))))))\n");
    CHECK_STR(errors, "5:13: procedures can only be declared at the top level, for now\n");

    // A #load in the branch of a column-1 #if read again at the top level is
    // the top level's: it isn't misplaced, and its file is loaded. When the
    // #if stays in the body, it's misplaced there.
    Token_List *list = src("f :: () {\n    x := 1;\n#if A {\n    #load \"a.rig\";\n}\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:1: expected '}', found directive\n");
    CHECK_STR(ast_dump(&a, file),
              "(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (load \"a.rig\")))\n"
              "(proc main (params) (block))\n");
    CHECK(!file->lost_a_file);
    token_list_free(list);
    list = src("f :: () {\n    x := 1;\n#if A {\n    #load \"a.rig\";\n}\n    y := 2;\n}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "4:5: #load can only be at the top level\n");
    CHECK(file->lost_a_file);
    token_list_free(list);
    list = src("f :: () {\n#if A {\n    #load \"a.rig\";\n}\n}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:5: #load can only be at the top level\n");
    CHECK(file->lost_a_file);
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_if_directive_never_closed) {
    // A branch ends only at its '}': at the end of the file, "expected '}'"
    // there, and the whole #if is a broken entry with no name; when a body
    // never closed inside it said so at that very place already, that's the
    // one message.
    Arena a = arena_make();
    Token_List *list = src("#if A {\n    f :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:1: expected '}', found end of file\n");
    CHECK_STR(ast_dump(&a, file), "(broken)\n");
    CHECK_EQ(file->ifs.count, 0);
    CHECK(file->lost_a_file);  // f, given up with the #if, isn't said to be unknown
    token_list_free(list);
    String errors;
    CHECK_STR(parse_src(&a, "#if A {\n    f :: () {\n", &errors), "(broken)\n");
    CHECK_STR(errors, "3:1: expected '}', found end of file\n");
    CHECK_STR(parse_src(&a, "#if A {\n#if B {\n", &errors), "(broken)\n");
    CHECK_STR(errors, "3:1: expected '}', found end of file\n");
    CHECK_STR(parse_src(&a, "#if A {} else {\n    N :: 1;\n", &errors), "(broken)\n");
    CHECK_STR(errors, "3:1: expected '}', found end of file\n");
    arena_free(&a);
}

TEST(parse_if_directive_errors) {
    // A condition, then a block; after else, a block or another #if. #if is
    // no expression.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "#if {}\nmain :: () {}\n", &errors), "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:5: expected an expression, found '{'\n");
    CHECK_STR(parse_src(&a, "#if A }\nmain :: () {}\n", &errors), "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:7: expected '{', found '}'\n");
    CHECK_STR(parse_src(&a, "#if A {} else B\nmain :: () {}\n", &errors), "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:15: expected '{', found identifier 'B'\n");
    // In a body, the '}' typed for '{' on the line the #if begins is its
    // block's, its '{' forgotten: the body's own '}' closes the body.
    CHECK_STR(body_dump(&a, "#if A }", &errors), "(block (error (might_declare)))");
    CHECK_STR(errors, "2:11: expected '{', found '}'\n");
    // On a line the statement doesn't begin, it closes the block it's in.
    CHECK_STR(parse_src(&a, "f :: () { #if A }\nmain :: () {}\n", &errors),
              "(proc f (params) (block (error (might_declare))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:17: expected '{', found '}'\n");
    body_dump(&a, "x := #if A {};", &errors);
    CHECK_STR(errors, "2:10: expected an expression, found directive\n");
    // After a branch, the #if's own recovery counts the braces from the
    // '#if', not from the branch's last declaration: the #load is inside
    // the '.{' the else's condition left open, so it's misplaced, and its
    // file isn't loaded (no load in the dump; the #if given up loses the
    // names its branches might have declared anyway, lost_a_file).
    Token_List *list = src("#if A {\n    N :: 1;\n} else #if .{1,\n#load \"x.rig\";\nmain :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "4:1: #load can only be at the top level\n");
    CHECK_STR(ast_dump(&a, file), "(broken)\n(proc main (params) (block))\n");
    CHECK(file->lost_a_file);
    token_list_free(list);
    arena_free(&a);
}

TEST(if_condition_with_a_declaration_is_one_mistake) {
    // What isn't an expression in an #if's condition (issue #277) is one
    // mistake, said once. A statement before the condition, as C++ and Go
    // take one, ends at its ';' when an expression follows it, and the '{'
    // after that is the branch's. At the top level the #if is given up
    // whole when its branch's '{' follows on its line or begins the next:
    // the recovery doesn't go back to a name the condition read, unless that
    // name declares a procedure, an operator, a struct, a union or an enum
    // (issue #322), whose '{' is its own. With no '{' there, a declaration
    // the condition read is still the one a stray #if hid. A top-level #if
    // given up might have declared any name (Ast_File.lost_a_file).
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"#if F :: 1; true { X :: 1; }\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if x :: 1 {\n    Y :: 1;\n}\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if v := 1; v > 0 { V :: 1; }\nmain :: () {}\n", "1:7: expected '{', found ':='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if return; true { T :: 1; }\nmain :: () {}\n", "1:5: expected an expression, found 'return'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if f(); true { T :: 1; }\nmain :: () {}\n", "1:8: expected '{', found ';'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if := 1 { Z :: 1; }\nmain :: () {}\n", "1:5: expected an expression, found ':='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if F :: 1; true { X :: 1; } else { X :: 2; }\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A { X :: 1; } else #if F :: 1; true { X :: 2; }\nmain :: () {}\n",
         "1:30: expected '{', found '::'\n", "(broken)\n(proc main (params) (block))\n", true},
        // After a branch's '{', a procedure in an else's #if is given up with
        // the chain: it isn't a stray directive's.
        {"#if A { X :: 1; } else #if h :: () -> int { return 3; }\nmain :: () {}\n",
         "1:30: expected '{', found '::'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    #if F :: 1; true { X :: 1; }\n    N :: 2;\n}\n", "2:11: expected '{', found '::'\n",
         "(#if (name A) (block (broken) (const N (int 2))))\n", true},
        {"#if h :: () -> int { return 3; }\n", "1:7: expected '{', found '::'\n",
         "(proc h (params) (returns int) (block (return (int 3))))\n", false},
        {"#if S :: struct { a: int; }\n", "1:7: expected '{', found '::'\n", "(struct S (a int))\n", false},
        {"#if U :: union { a: int; }\n", "1:7: expected '{', found '::'\n", "(union U (a int))\n", false},
        {"#if E :: enum { A; }\n", "1:7: expected '{', found '::'\n", "(enum E _ (A))\n", false},
        {"#if E :: enum_flags { A; }\n", "1:7: expected '{', found '::'\n", "(enum_flags E _ (A))\n", false},
        {"#if operator + :: (a: V, b: V) -> V { return a; }\n", "1:5: expected an expression, found 'operator'\n",
         "(proc operator+ (params (a V) (b V)) (returns V) (block (return (name a))))\n", false},
        {"#if .f :: () {}\n", "1:8: expected '{', found '::'\n", "(proc f (params) (block))\n", false},
        // A procedure type's alias takes no block: the '{' is the branch's.
        {"#if P :: () -> int; true { X :: 1; }\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        {"#if F :: 1; X :: 2;\n", "1:7: expected '{', found '::'\n", "(const F (int 1))\n(const X (int 2))\n", false},
        {"#if F :: 1; f :: () {}\n", "1:7: expected '{', found '::'\n",
         "(const F (int 1))\n(proc f (params) (block))\n", false},
        // An operator's declaration after the ';' is the next declaration,
        // as a procedure's is: its '{' isn't the branch's.
        {"#if F :: 1; operator + :: (a: V, b: V) -> V { return a; }\n", "1:7: expected '{', found '::'\n",
         "(const F (int 1))\n(proc operator+ (params (a V) (b V)) (returns V) (block (return (name a))))\n", false},
        // So is a #run { } after it, a top-level declaration of its own, and
        // a declaration after stray tokens.
        {"#if F :: 1; #run { }\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(const F (int 1))\n(run (block))\n(proc main (params) (block))\n", false},
        {"#if F :: 1; .f :: () {}\n", "1:7: expected '{', found '::'\n1:13: expected identifier, found '.'\n",
         "(const F (int 1))\n(proc f (params) (block))\n", false},
        // The #if given up doesn't stop the recovery from going back to a
        // declaration the next one's expression read.
        {"#if F :: 1; true { X :: 1; }\n#run main :: () {}\n",
         "1:7: expected '{', found '::'\n2:11: expected ';', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // Given up for an else with no '{', a branch never closed or no '{'
        // on its line, the #if might have declared any name all the same.
        {"#if A { X :: 1; } else Y :: 2;\nmain :: () {}\n", "1:24: expected '{', found identifier 'Y'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\nX :: 1;\n", "3:1: expected '}', found end of file\n", "(broken)\n", true},
        {"#if f();\nmain :: () {}\n", "1:8: expected '{', found ';'\n", "(broken)\n(proc main (params) (block))\n",
         true},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    // A stray #if loses no name, so a real unknown one is still said.
    CHECK_STR(check_source(&a, "#if F :: 1; #run { }\nmain :: () { b := Q; }\n"),
              "1:7: expected '{', found '::'\n2:19: unknown identifier 'Q'\n");
    // In a body the #if is given up whole, to the end of its branch, past
    // the statement before its condition; nothing after it is unknown.
    String errors;
    CHECK_STR(body_dump(&a, "#if F :: 1; true { x := 1; }\n    y := 2;", &errors),
              "(block (error (declares F) (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    CHECK_STR(body_dump(&a, "#if b := 1; b > 0 {\n        c := b;\n    }\n    y := 2;", &errors),
              "(block (error (declares b) (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found ':='\n");
    // A ';' right before the branch's '{' is passed over the same way, the
    // else with it.
    CHECK_STR(body_dump(&a, "#if A; {\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := x;", &errors),
              "(block (error (might_declare)) (var y _ (name x)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // The statement ends with its branch's '}' and its else's, whatever
    // their columns: an #if in column 1, its branches' statements too, as
    // C's #ifdef is written, doesn't take the indented statements after it.
    CHECK_STR(body_dump(&a, "x := 1;\n#if OS == .WINDOWS; {\ny := 2;\n}\n    z := 3;", &errors),
              "(block (var x _ (int 1)) (error (might_declare)) (var z _ (int 3)))");
    CHECK_STR(errors, "3:19: expected '{', found ';'\n");
    CHECK_STR(body_dump(&a, "x := 1;\n#if F :: 1; true {\ny := 2;\n} else #if B {\ny := 3;\n} else {\ny := 4;\n}\n    z := 3;",
                        &errors),
              "(block (var x _ (int 1)) (error (declares F) (might_declare)) (var z _ (int 3)))");
    CHECK_STR(errors, "3:7: expected '{', found '::'\n");
    // A literal's braces in an else's #if aren't its block's.
    CHECK_STR(body_dump(&a, "#if A; {\n    } else #if V == .{1, 2} {\n        x := 1;\n    } z := 3;", &errors),
              "(block (error (might_declare)) (var z _ (int 3)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // Nor is a ';' in it the statement's end.
    CHECK_STR(body_dump(&a, "#if A; {\n    } else #if B; {\n        x := 1;\n    }\n    y := 2;", &errors),
              "(block (error (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // A literal's '{' a condition leaves open before the branch's isn't one
    // the branch's '}' closes: the statement ends at that '}' all the same.
    CHECK_STR(body_dump(&a, "#if A == .{1 ; {\n        x := 1;\n    }\n    y := 2;", &errors),
              "(block (error (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:18: expected '}', found ';'\n");
    // A '{' whose '}' more of the line follows, no else, no '}' and no
    // statement, was no branch's: the statement goes on from there as any
    // other does, to its ';' or its line's end, the else and the block
    // after it with it.
    CHECK_STR(body_dump(&a, "#if () {} true { } else if false { }\n    y := 2;", &errors),
              "(block (error (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:10: expected an expression, found ')'\n");
    CHECK_STR(body_dump(&a, "#if A == { a } := 1; y := 2;", &errors),
              "(block (error (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found '=='\n");
    CHECK_STR(body_dump(&a, "#if A f :: () {} {\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := 2;",
                        &errors),
              "(block (error (declares f) (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found identifier 'f'\n");
    // But a name or `context` there whose ';' is on its line, with no '{'
    // before it but a literal's, '.{', begins the next statement, an
    // assignment or a call: the #if ends at the '}', its else's too, and
    // that statement is read.
    CHECK_STR(body_dump(&a, "#if A :: 1 { } y = 2;", &errors),
              "(block (error (declares A) (might_declare)) (assign = (name y) (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    CHECK_STR(body_dump(&a, "#if A :: 1 { } else { } v = .{1};\n    y := 2;", &errors),
              "(block (error (declares A) (might_declare)) (assign = (name v) (literal _ (int 1))) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    CHECK_STR(body_dump(&a, "#if A :: 1 { } context.n = 1;", &errors),
              "(block (error (declares A) (might_declare)) (assign = (member (context) n) (int 1)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    // Any other '{' before it is the branch's, the name the condition's,
    // whatever follows the branch.
    CHECK_STR(body_dump(&a, "#if A f :: () {} g(x) { x := 1; } y = 2;\n    z := 3;", &errors),
              "(block (error (declares f) (might_declare)) (var z _ (int 3)))");
    CHECK_STR(errors, "2:11: expected '{', found identifier 'f'\n");
    // Nor is one whose line ends first, or whose block closes, a statement
    // of its own.
    CHECK_STR(body_dump(&a, "#if A f :: () {} x\n    y := 2;", &errors),
              "(block (error (declares f) (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found identifier 'f'\n");
    CHECK_STR(body_dump(&a, "if c { #if A :: 1 { } g() }", &errors),
              "(block (if (name c) (block (error (declares A) (might_declare)))))");
    CHECK_STR(errors, "2:18: expected '{', found '::'\n");
    CHECK_STR(parse_src(&a, "f :: () {\n    #if A :: 1 { } x", &errors),
              "(proc f (params) (block (error (declares A) (might_declare))))\n");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n2:21: expected '}', found end of file\n");
    // A '}' after the branch's on its line closes the block the #if is in,
    // though a ';' follows it; and a line after the branch's '}' is read as
    // ever, whatever it begins with.
    CHECK_STR(parse_src(&a, "f :: () {\n    #if A :: 1 { } };\ng :: () {}\n", &errors),
              "(proc f (params) (block (error (declares A) (might_declare))))\n(broken)\n(proc g (params) (block))\n");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n2:21: expected identifier, found ';'\n");
    CHECK_STR(body_dump(&a, "x := 1;\n#if A; {\n}\n    -x;", &errors),
              "(block (var x _ (int 1)) (error (might_declare)) (unary - (name x)))");
    CHECK_STR(errors, "3:6: expected '{', found ';'\n");
    // A '}' that begins a line left of the #if closes the block it's in,
    // the branch's '}' forgotten: here the body's, which still closes it.
    CHECK_STR(body_dump(&a, "#if A; {\n        x := 1;\n    y := 2;", &errors), "(block (error (might_declare)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // An else's header ends at a '}', which closes the block it's in, or at
    // a line that begins with no '{' (nor an #if), a statement of the body.
    CHECK_STR(body_dump(&a, "#if F :: 1; true {\n        x := 1;\n    } else\n    y := 3;", &errors),
              "(block (error (declares F) (might_declare)) (var y _ (int 3)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    CHECK_STR(parse_src(&a, "f :: () {\n    #if A; { } else }\nmain :: () {}\n", &errors),
              "(proc f (params) (block (error (might_declare))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    CHECK_STR(body_dump(&a, "#if A; {\n    } else\n    #if B {\n        x := 1;\n    }\n    y := 2;", &errors),
              "(block (error (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // In a body the top level's checks after the ';' don't apply: a #run
    // there starts no statement (starts_a_statement), and a body holds no
    // #run { }, so its '{' is taken as the branch's, and the #run is given
    // up with the #if, one mistake.
    CHECK_STR(body_dump(&a, "#if A; #run { x := 1; }\n    y := 2;", &errors),
              "(block (error (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // A keyword's statement after the ';' is the next statement, not the
    // condition: the #if ends at the ';', and the while is read.
    CHECK_STR(body_dump(&a, "#if A x; while y { }", &errors),
              "(block (error (might_declare)) (while (name y) (block)))");
    CHECK_STR(errors, "2:11: expected '{', found identifier 'x'\n");
    // A line that ends after the ';' passed has no '{' for the branch: the
    // statement ended on its line, and the lines after it aren't its block,
    // even right of it.
    CHECK_STR(body_dump(&a, "#if F :: 1;\n        f();\n    y := 2;", &errors),
              "(block (error (declares F) (might_declare)) (call f) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    // A second ';' ends the search: two statements before the condition are
    // two mistakes.
    CHECK_STR(body_dump(&a, "#if f(); g(); true { x := 1; }", &errors),
              "(block (error (might_declare)) (call g) (error (might_declare)))");
    CHECK_STR(errors,
              "2:12: expected '{', found ';'\n"
              "2:24: an expression takes a block only after a keyword, as in if x > 0 { ... }\n");
    // The checker says nothing more: no name the #if might have declared is
    // unknown, at the top level or after it in a body.
    CHECK_STR(check_source(&a, "#if F :: 1; true { X :: 1; }\nmain :: () { a := X + F; }\n"),
              "1:7: expected '{', found '::'\n");
    CHECK_STR(check_source(&a, "main :: () { a := Y; }\n#if A { Y :: 1; } else B\n"),
              "2:24: expected '{', found identifier 'B'\n");
    CHECK_STR(check_source(&a, "main :: () {\n    #if F :: 1; true { x := 1; }\n    y := x + F;\n}\n"),
              "2:11: expected '{', found '::'\n");
    // But the statements after an #if given up in column 1 are still
    // checked, a type error among them reported.
    CHECK_STR(check_source(&a, "main :: () {\n    x := 1;\n#if OS == .WINDOWS; {\ny := 2;\n}\n    z: int = \"s\";\n}\n"),
              "3:19: expected '{', found ';'\n6:14: a value of type 'string' doesn't convert to 'int' implicitly\n");
    // So are those after a branch whose '}' was forgotten: a '}' left of the
    // #if closes the block it's in, the next procedure, or the if's block,
    // the statements after it the body's.
    CHECK_STR(check_source(&a, "main :: () {\n    #if F :: 1; true {\n        x := 1;\n}\nf :: () { a: int = \"s\"; }\n"),
              "2:11: expected '{', found '::'\n5:20: a value of type 'string' doesn't convert to 'int' implicitly\n");
    CHECK_STR(check_source(&a, "main :: () {\n    c := true;\n    if c {\n        #if A; {\n            x := 1;\n    }\n"
                               "    y: int = \"s\";\n}\n"),
              "4:14: expected '{', found ';'\n7:14: a value of type 'string' doesn't convert to 'int' implicitly\n");
    // And those after a literal's '{' the condition left open, and after an
    // else's header that a statement's line ended.
    CHECK_STR(check_source(&a, "main :: () {\n    #if A == .{1 ; {\n        x := 1;\n    }\n    y := 2;\n    z: int = \"s\";\n}\n"),
              "2:18: expected '}', found ';'\n6:14: a value of type 'string' doesn't convert to 'int' implicitly\n");
    CHECK_STR(check_source(&a, "main :: () {\n    #if F :: 1; true {\n        x := 1;\n    } else\n    y := 2;\n"
                               "    z: int = \"s\";\n}\n"),
              "2:11: expected '{', found '::'\n6:14: a value of type 'string' doesn't convert to 'int' implicitly\n");
    arena_free(&a);
}

TEST(if_given_up_unindented_is_one_mistake) {
    // A top-level #if given up for its header is one mistake when its
    // branches hold declarations in column 1 too (issue #356): the skipping
    // passes over them, to the chain's last '}'. With a '}' missing, too
    // few after such a declaration to close the #if's braces and the
    // branches around it, it's read, as after any error.
    Arena a = arena_make();
    struct {
        const char *text;  // `main :: () {}` follows each
        const char *errors;
        const char *dump;
        bool lost;  // Ast_File.lost_a_file
    } cases[] = {
        {"#if x :: 1 {\nf :: () {}\n}\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        // Each declaration the skipping stops at in column 1.
        {"#if x :: 1 {\nS :: struct {\n    a: int;\n}\nU :: union { a: int; }\nE :: enum { A; }\nl :: #library \"l\";\n"
         "operator + :: (a: S, b: S) -> S { return a; }\n#run { f(); }\n#scope_file\n#if B { }\n}\n",
         "1:7: expected '{', found '::'\n", "(broken)\n", true},
        // Its else parts, a broken one too, and an else whose own header is
        // the mistake.
        {"#if x :: 1 {\nf :: () {}\n} else #if y :: 2 {\nf :: () {}\n}\nelse {\nf :: () {}\n}\n",
         "1:7: expected '{', found '::'\n", "(broken)\n", true},
        {"#if A {\nf :: () {}\n} else #if {\nf :: () {}\n} else {\nf :: () {}\n}\n",
         "3:12: expected an expression, found '{'\n", "(broken)\n", true},
        {"#if A {\nf :: () {}\n} else if B {\nf :: () {}\n} else {\nf :: () {}\n}\n",
         "3:8: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n", "(broken)\n", true},
        // An #if inside, in column 1 or not, broken too.
        {"#if A == {\n#if x :: 1 {\nf :: () {}\n}\n    #if B {\nf :: () {}\n    }\ng :: () {}\n}\n",
         "1:7: expected '{', found '=='\n", "(broken)\n", true},
        // Its first line indented and the next ones not.
        {"#if x :: 1 {\n    N :: 1;\nf :: () {}\n}\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        // Its '{' beginning the next line, after a name the condition read.
        {"#if x :: 1\n{\nf :: () {}\n}\nelse\n{\nf :: () {}\n}\n", "1:7: expected '{', found '::'\n", "(broken)\n", true},
        {"#if x := g();\n{\n    f :: () {}\n}\n", "1:7: expected '{', found ':='\n", "(broken)\n", true},
        // Its else's '{' there too: a '}' too many later isn't its branch's.
        {"#if A {\nf :: () {}\n} else x\n{\nf :: () {}\n}\n", "3:8: expected '{', found identifier 'x'\n", "(broken)\n", true},
        {"#if A {\n    N :: 1;\n} else x\n{\n    N :: 1;\n}\ng :: () {}\n}\n",
         "3:8: expected '{', found identifier 'x'\n8:1: expected identifier, found '}'\n",
         "(broken)\n(proc g (params) (block))\n(broken)\n", true},
        // But a stray #if's declaration still has its own there, and so
        // does one after another's ';'.
        {"#if h :: () -> int\n{\n    return 3;\n}\n", "1:7: expected '{', found '::'\n",
         "(proc h (params) (returns int) (block (return (int 3))))\n", false},
        {"#if N :: 5; f :: ()\n{\n}\n", "1:7: expected '{', found '::'\n",
         "(const N (int 5))\n(proc f (params) (block))\n", false},
        // In a branch: the rest of that branch is read.
        {"#if A {\n#if x :: 1 {\nf :: () {}\n}\nelse {\nf :: () {}\n}\ng :: () {}\n}\n",
         "2:7: expected '{', found '::'\n", "(#if (name A) (block (broken) (proc g (params) (block))))\n", true},
        // A later procedure's '}' missing isn't the #if's.
        {"#if x :: 1 {\nf :: () {}\n}\ng :: () {\n", "1:7: expected '{', found '::'\n5:1: expected '}', found identifier 'main'\n",
         "(broken)\n(proc g (params) (block))\n", true},
        // Its '}' missing, or its else's: what follows is read.
        {"#if x :: 1 {\nf :: () {}\n", "1:7: expected '{', found '::'\n", "(broken)\n(proc f (params) (block))\n", true},
        {"#if x :: 1 {\nf :: () {}\n} else {\ng :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc g (params) (block))\n", true},
        {"#if A {\n#if x :: 1 {\nf :: () {}\n}\n", "2:7: expected '{', found '::'\n",
         "(#if (name A) (block (broken) (proc f (params) (block))))\n", true},
        // So it is with an #if of the branch open too, one '}' for the two.
        {"#if x :: 1 {\n    #if B {\nf :: () {}\n}\n",
         "1:7: expected '{', found '::'\n4:1: expected identifier, found '}'\n",
         "(broken)\n(proc f (params) (block))\n(broken)\n", true},
        // An #if in column 1 is read there too, its branch a constant alone.
        {"#if x :: 1 {\nK :: 1;\n#if B { N :: 1; }\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(#if (name B) (block (const N (int 1))))\n", true},
        // With a '}' too many later, up to that one is the branch, as it is
        // once the header is fixed.
        {"#if x :: 1 {\nf :: () {}\ng :: () { } }\nh :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc h (params) (block))\n", true},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        const char *text = string_cstr(&a, string_printf(&a, "%smain :: () {}\n", cases[i].text));
        Token_List *list = src(text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        const char *dump = string_cstr(&a, string_printf(&a, "%s(proc main (params) (block))\n", cases[i].dump));
        CHECK_STR(ast_dump(&a, file), dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    arena_free(&a);
}

TEST(if_missing_brace_is_one_mistake) {
    // A top-level #if whose branch's '{' is missing (issue #362) is one
    // mistake, said once: its branch is the lines right of the #if's line's
    // column, or every line when its first one isn't (unindented, as C's
    // #ifdef is written), up to the first '}' none of them opens; the #if is
    // given up whole there, its else parts with it, and it might have
    // declared any name (Ast_File.lost_a_file). An else's '{' missing is the
    // same. A '}' too many in a branch, which closes the #if early, is one
    // mistake too, when the lines after it are right of the #if's column up
    // to a '}' in that column: said at the '}' too many, naming that later
    // one. With no such '}', the recovery is as before.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"#if A\n    X :: 1;\n    f :: () {}\n} else {\n    X :: 2;\n    f :: () {}\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\nX :: 1;\nf :: () {}\n} else {\nX :: 2;\nf :: () {}\n}\nmain :: () {}\n",
         "2:1: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n}\nN :: 2;\n", "2:5: expected '{', found identifier 'X'\n", "(broken)\n(const N (int 2))\n",
         true},
        {"#if A ||\n    B\n    X :: 1;\n}\nmain :: () {}\n", "3:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A = 1\n    X :: 1;\n}\nmain :: () {}\n", "1:7: expected '{', found '='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n} else #if B\n    X :: 2;\n} else {\n    X :: 3;\n}\nmain :: () {}\n",
         "4:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n} else\n    X :: 2;\n    Y :: 2;\n}\nmain :: () {}\n",
         "4:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} {\n    X :: 2;\n}\nmain :: () {}\n", "2:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // Its header's line may leave a literal's '{' open, after a ';' too.
        {"#if A; f(.{\n    1 })\n    g :: () {}\n}\nmain :: () {}\n", "1:6: expected '{', found ';'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if x := f(.{\n    1 })\n    g :: () {}\n}\nmain :: () {}\n", "1:7: expected '{', found ':='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A == B C.{\n    1 }\n    g :: () {}\n    h :: () {}\n}\nmain :: () {}\n",
         "1:12: expected '{', found identifier 'C'\n", "(broken)\n(proc main (params) (block))\n", true},
        // The else parts after the '}' go with it: an `else #if`'s '{' is
        // the first on its line outside parentheses and brackets, and not a
        // literal's; without one, its branch is found by indentation, as an
        // else's whose '{' is missing is. An else never closed runs to the
        // end of the file.
        {"#if A\n    X :: 1;\n} else #if B {\n    X :: 2;\n} else {\n    X :: 3;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if f(.{1, 2}) {\n    X :: 2;\n} else {\n    X :: 3;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        // A '{' in parentheses isn't the branch's, after no '.' too (the
        // condition is left unread, so it needn't be valid).
        {"#if A\n    X :: 1;\n} else #if f(x {1}) {\n    X :: 2;\n} else {\n    X :: 3;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if B == .{1} || C {\n    X :: 2;\n} else {\n    X :: 3;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        // A condition going on past the else's line has its '{' at the end
        // of a later line, before a line that starts a declaration; with
        // none, the branch is found by indentation.
        {"#if A\n    X :: 1;\n} else #if B ||\n    C {\n    X :: 2;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if B ||\n    C\n    X :: 2;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        // A '{' in parentheses left open on the else's line, or a literal's
        // on a later line, isn't the branch's.
        {"#if A\n    X :: 1;\n} else #if f(\n    x {1}) {\n    X :: 2;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if B ||\n    C == .{1} {\n    X :: 2;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if B\n    X :: 2;\n} else\n    X :: 3;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if B {\n    X :: 2;\n} else #if C\n    X :: 3;\n} else {\n    X :: 4;\n}\nmain :: () "
         "{}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else {\n    X :: 2;\n", "2:5: expected '{', found identifier 'X'\n", "(broken)\n", true},
        // A '}' ending the else's own line closes its branch too.
        {"#if A {\n    X :: 1;\n} else X :: 2; }\nmain :: () {}\n", "3:8: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    #if B\n        X :: 1;\n    }\n    N :: 2;\n}\n", "3:9: expected '{', found identifier 'X'\n",
         "(#if (name A) (block (broken) (const N (int 2))))\n", true},
        // A '}' on the #if's own line closes the branch too.
        {"#if A X :: 1; } else { X :: 2; }\nmain :: () {}\n", "1:7: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A X :: 1; f :: () {} }\nmain :: () {}\n", "1:7: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // A declaration the header failed at, its branch on the lines after
        // it up to a '}', is the branch's, not a stray directive's (#326).
        {"#if N :: 5\n    X :: 1;\n}\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // Only after a ';' or a '}' after the token the header failed at:
        // after anything else the recovery is as before.
        {"#if return; true }\n{ T :: 1; }\nmain :: () {}\n", "1:5: expected an expression, found 'return'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if OS == .}\nWINDOWS { X :: 1; }\nmain :: () {}\n", "1:11: expected an expression, found '.'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A; }\n{ T :: 1; }\nmain :: () {}\n", "1:6: expected '{', found ';'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // And only when that '}' ends the line, or the file, or an else
        // follows it: with more after it on its line too.
        {"#if A X :: 1; } Y :: 2;\nmain :: () {}\n",
         "1:7: expected '{', found identifier 'X'\n1:15: expected identifier, found '}'\n",
         "(const X (int 1))\n(const Y (int 2))\n(proc main (params) (block))\n", false},
        {"main :: () {}\n#if A X :: 1; }", "2:7: expected '{', found identifier 'X'\n",
         "(proc main (params) (block))\n(broken)\n", true},
        // With no '}' before a line at the #if's column, the recovery is as
        // before: it doesn't take the declarations after the #if.
        {"#if A\n    X :: 1;\nmain :: () {}\nM :: 2;\n", "2:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n(const M (int 2))\n", true},
        // So too for an else's '{' missing, after a branch read or one whose
        // '{' is missing and whose '}' was found.
        {"#if A {\n    X :: 1;\n} else\n    X :: 2;\nmain :: () {}\nM :: 2;\n", "4:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n(const M (int 2))\n", true},
        {"#if A\n    X :: 1;\n} else\n    X :: 2;\nmain :: () {}\n", "2:5: expected '{', found identifier 'X'\n",
         "(broken)\n(const X (int 2))\n(proc main (params) (block))\n", true},
        // Unindented, every line is the branch's up to a '}' none of them
        // opens: a stray one later takes what comes before it.
        {"#if A\nX :: 1;\nmain :: () {}\n}\nM :: 2;\n", "2:1: expected '{', found identifier 'X'\n",
         "(broken)\n(const M (int 2))\n", true},
        // A '}' left of the #if's column is the branch's around it.
        {"#if A {\n    #if B\n    X :: 1;\n}\nN :: 2;\n", "3:5: expected '{', found identifier 'X'\n",
         "(#if (name A) (block (broken)))\n(const N (int 2))\n", true},
        // So is one in its column with no '}' after it to close the branch
        // around it, as a style indenting braces with the lines writes it.
        {"#if A {\n    #if B\n        X :: 1;\n    }\nN :: 2;\n", "3:9: expected '{', found identifier 'X'\n",
         "(#if (name A) (block (broken)))\n(const N (int 2))\n", true},
        // A line left of its column ends the search for its '}' too: the
        // '}' after it isn't its, and the outer #if is given up.
        {"#if A {\n    #if B\nX :: 1;\n    }\n}\nmain :: () {}\n", "3:1: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // A '}' too many: said at it, the '}' that closed the branch while
        // lines of the branch follow, naming the '}' in the #if's column.
        {"#if A {\n    X :: 1;\n}\n    Y :: 1;\n} else {\n    X :: 2;\n    Y :: 2;\n}\nmain :: () {}\n",
         "3:1: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:5:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n    }\n} else {\n    X :: 2;\n}\nmain :: () {}\n",
         "3:5: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:4:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n} else {\n    X :: 2;\n}\n    Y :: 1;\n}\nmain :: () {}\n",
         "5:1: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:7:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // An else after the later '}' whose '{' is missing and whose '}'
        // isn't found: the #if is given up as any declaration is.
        {"#if A {\n    X :: 1;\n}\n    Y :: 1;\n} else\n    Y :: 2;\nmain :: () {}\n",
         "3:1: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:5:1\n",
         "(broken)\n(const Y (int 2))\n(proc main (params) (block))\n", true},
        // An else #if after it whose condition goes on past its line.
        {"#if A {\n    X :: 1;\n}\n    Y :: 1;\n} else #if B ||\n    C {\n    X :: 2;\n}\nmain :: () {}\n",
         "3:1: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:5:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // In a branch, an #if right of the column the branch's #if's line
        // begins at is checked too, so the message is at the '}' added; the
        // outer #if is read on.
        {"#if A {\n    #if B {\n        X :: 1;\n        }\n        Y :: 1;\n    }\n    Z :: 1;\n}\nmain :: () {}\n",
         "4:9: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:6:5\n",
         "(#if (name A) (block (broken) (const Z (int 1))))\n(proc main (params) (block))\n", true},
        // Unless no '}' after the later one closes the branches around it:
        // the later one was the branch's around it, its braces indented
        // with its lines, and the #if is valid.
        {"#if A {\n    #if B {\n        X :: 1;\n        }\n    }\nY :: 1;\nmain :: () {}\n", "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))))))\n(const Y (int 1))\n(proc main (params) "
         "(block))\n",
         false},
        {"#if A {\n  #if B {\n    X :: 1;\n  } else {\n    X :: 2;\n    }\n  }\nmain :: () {}\n", "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2))))))\n(proc main "
         "(params) (block))\n",
         false},
        {"#if A {\n    #if B { X :: 1; }\n        Y :: 1;\n    }\nmain :: () {}\n", "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1)))) (const Y (int 1))))\n(proc main (params) "
         "(block))\n",
         false},
        {"#if A {\n    #if B {\n        #if C {\n            X :: 1;\n            }\n        }\n    }\nmain :: () {}\n", "",
         "(#if (name A) (block (#if (name B) (block (#if (name C) (block (const X (int 1))))))))\n(proc main (params) "
         "(block))\n",
         false},
        // So too when the lines after the later '}', up to the '}' that would
        // close the branch around it, aren't indented right of that branch's
        // #if's column: a stray '}' further on isn't the branch's.
        {"#if A {\n    #if B {\n        X :: 1;\n        } else {\n        X :: 2;\n        }\n    }\nmain :: () {}\n}\n",
         "9:1: expected identifier, found '}'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2))))))\n(proc main "
         "(params) (block))\n(broken)\n",
         false},
        // One in that column isn't checked: the '}' its indented lines lead
        // to is the branch's around it, even with a '}' after it to close
        // that branch.
        {"#if A {\n#if B {\nX :: 1;\n}\n    Y :: 1;\n}\nmain :: () {}\n", "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1)))) (const Y (int 1))))\n(proc main (params) "
         "(block))\n",
         false},
        {"#if A {\n#if B {\nX :: 1;\n} else {\nX :: 2;\n}\n    Y :: 1;\n}\nmain :: () {}\n", "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2)))) (const Y (int "
         "1))))\n(proc main (params) (block))\n",
         false},
        {"#if A {\n#if B {\nX :: 1;\n}\n    Y :: 1;\n}\n}\nmain :: () {}\n", "7:1: expected identifier, found '}'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1)))) (const Y (int 1))))\n(broken)\n(proc main "
         "(params) (block))\n",
         false},
        // A branch's own error said, the '}' it closed the branch at too
        // early says nothing more.
        {"#if A {\n    X :: } 1;\n    Y :: 1;\n}\nmain :: () {}\n", "2:10: expected an expression, found '}'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // A '}' right after a one-line #if is no branch's: the #if is kept.
        {"#if A { X :: 1; }\n}\nmain :: () {}\n", "2:1: expected identifier, found '}'\n",
         "(#if (name A) (block (const X (int 1))))\n(broken)\n(proc main (params) (block))\n", false},
        // Nor one after more on the #if's line: no line came between.
        {"#if A { X :: 1; } Y :: 1;\n}\nmain :: () {}\n", "2:1: expected identifier, found '}'\n",
         "(#if (name A) (block (const X (int 1))))\n(const Y (int 1))\n(broken)\n(proc main (params) (block))\n",
         false},
        // Nor a '}' in the middle of a line after it, which isn't in its
        // column.
        {"#if A { X :: 1; }\n    Y :: } 1;\nZ :: 1;\n}\nmain :: () {}\n",
         "2:10: expected an expression, found '}'\n4:1: expected identifier, found '}'\n",
         "(#if (name A) (block (const X (int 1))))\n(broken Y)\n(const Z (int 1))\n(broken)\n(proc main (params) "
         "(block))\n",
         false},
        // Nor is a '}' after a line in the #if's column, or one beginning a
        // line right of it.
        {"#if A { X :: 1; }\nmain :: () {}\n}\nM :: 2;\n", "3:1: expected identifier, found '}'\n",
         "(#if (name A) (block (const X (int 1))))\n(proc main (params) (block))\n(broken)\n(const M (int 2))\n", false},
        {"#if A { X :: 1; }\n    Y :: 1;\n    }\nmain :: () {}\n", "3:5: expected identifier, found '}'\n",
         "(#if (name A) (block (const X (int 1))))\n(const Y (int 1))\n(broken)\n(proc main (params) (block))\n", false},
        // Indented declarations after an #if up to a '}' in its column were
        // its branch's, whatever they hold: the #if's '}' was one too many.
        {"#if A { X :: 1; }\n    f :: ()\n        x := 1;\n}\nmain :: () {}\n",
         "1:17: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:4:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // Indented declarations after an #if, with no '}' after them, are the
        // top level's.
        {"#if A { X :: 1; }\n    Y :: 1;\nmain :: () {}\n", "",
         "(#if (name A) (block (const X (int 1))))\n(const Y (int 1))\n(proc main (params) (block))\n", false},
        // One in column 1 among a struct's fields is said to be there (issue
        // #355), and the '}' after the lines after it is the struct's.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n    z: int;\n}\nmain :: () {}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n(proc main (params) (block))\n", false},
        {"S :: struct {\n    x: int;\n#if A { y: int; } z: int;\n}\nmain :: () {}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n(proc main (params) (block))\n", false},
        // One pasted into a body isn't checked: the '}' after the lines after
        // it is the body's, and the #if is kept.
        {"f :: () {\n    x := 1;\n#if A {\n    g :: () {}\n}\n    y := x;\n}\nmain :: () {}\n",
         "3:1: expected '}', found directive\n",
         "(proc f (params) (block (var x _ (int 1)) (var y _ (name x))))\n(#if (name A) (block (proc g (params) "
         "(block))))\n(proc main (params) (block))\n",
         false},
        // Nor is one the skipping after a declaration's error resumed at
        // inside braces the declaration left open, where it failed, after
        // its signature, or after the declaration ran over lines, as one
        // whose '{' is missing does. The '}' after its lines may be the
        // declaration's.
        {"f :: (a: int {\n    x := 1;\n#if A { X :: 1; }\n    y := 2;\n}\nmain :: () {}\n",
         "1:14: expected ')', found '{'\n5:1: expected identifier, found '}'\n",
         "(broken f)\n(#if (name A) (block (const X (int 1))))\n(var y _ (int 2))\n(broken)\n(proc main (params) "
         "(block))\n",
         false},
        {"f :: (a: int {\n#if A { X :: 1; }\n    y := 2;\n}\nmain :: () {}\n",
         "1:14: expected ')', found '{'\n4:1: expected identifier, found '}'\n",
         "(broken f)\n(#if (name A) (block (const X (int 1))))\n(var y _ (int 2))\n(broken)\n(proc main (params) "
         "(block))\n",
         false},
        {"f :: () -> int\n#if A { X :: 1; }\n    return 1;\n}\nmain :: () {}\n",
         "2:1: expected '{', found directive\n3:5: expected identifier, found 'return'\n",
         "(broken f)\n(#if (name A) (block (const X (int 1))))\n(broken)\n(proc main (params) (block))\n", false},
        {"S :: struct\n    a: int;\n#if A { b: int; }\n    c: int;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'a'\n5:1: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var b int)))\n(var c int)\n(broken)\n(proc main (params) (block))\n", false},
        {"E :: enum\n    A;\n#if X { B :: 1; }\n    C;\n}\nmain :: () {}\n",
         "2:6: expected '{', found ';'\n4:6: expected '::', found ';'\n",
         "(broken E)\n(#if (name X) (block (const B (int 1))))\n(broken)\n(proc main (params) (block))\n", false},
        {"X :: 1 +\n    2 3;\n#if A {\n    Y :: 1;\n}\n    Z :: 2;\n}\nmain :: () {}\n",
         "2:7: expected ';', found integer literal\n7:1: expected identifier, found '}'\n",
         "(broken X)\n(#if (name A) (block (const Y (int 1))))\n(const Z (int 2))\n(broken)\n(proc main (params) "
         "(block))\n",
         false},
        {"f :: ()\n    x := 1;\n#if A {\n    g :: () {}\n}\n    y := x;\n}\nmain :: () {}\n",
         "2:5: expected ';', found identifier 'x'\n7:1: expected identifier, found '}'\n",
         "(broken f)\n(#if (name A) (block (proc g (params) (block))))\n(var y _ (name x))\n(broken)\n(proc main (params) "
         "(block))\n",
         false},
        // One resumed at after a declaration that failed on its only line,
        // the skipping passing the rest of that line, is checked as any
        // other: the '}' after its lines is its own.
        {"X :: 1 +;\n#if A {\n    Y :: 1;\n}\n    Z :: 2;\n}\nmain :: () {}\n",
         "1:9: expected an expression, found ';'\n4:1: '}' closes the #if's branch, but more of it follows, up to the '}' at "
         "test.rig:6:1\n",
         "(broken X)\n(broken)\n(proc main (params) (block))\n", true},
        {"x: int = 1 2;\n#if A {\n    Y :: 1;\n}\n    Z :: 2;\n}\nmain :: () {}\n",
         "1:12: expected ';', found integer literal\n4:1: '}' closes the #if's branch, but more of it follows, up to the '}' "
         "at test.rig:6:1\n",
         "(broken x)\n(broken)\n(proc main (params) (block))\n", true},
        // An #if in its branch's #if's column whose '{' is missing: its
        // lines in that column are its branch's, up to its '}', and the
        // lines after it in that column the outer branch's.
        {"#if A {\n#if B\nX :: 1;\n}\nY :: 1;\n}\nmain :: () {}\n", "3:1: expected '{', found identifier 'X'\n",
         "(#if (name A) (block (broken) (const Y (int 1))))\n(proc main (params) (block))\n", true},
        // Past the innermost branch's '}', an else of the branch around it
        // may hold lines in any column.
        {"#if A {\n    #if B {\n        #if C {\n            X :: 1;\n            }\n            Y :: 1;\n        }\n    } "
         "else {\nZ :: 1;\n    }\n}\nmain :: () {}\n",
         "5:13: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:7:9\n",
         "(#if (name A) (block (#if (name B) (block (broken)) (block (const Z (int 1))))))\n(proc main (params) "
         "(block))\n",
         true},
        // A '{' beginning the line after the '}' isn't an else's.
        {"#if A\n    X :: 1;\n}\n{ T :: 1; }\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n4:1: expected identifier, found '{'\n",
         "(broken)\n(broken)\n(proc main (params) (block))\n", true},
        // An else #if's condition going on past its line has no '{' after a
        // ';', nor one that doesn't end its line: its branch is found by
        // indentation.
        {"#if A\n    X :: 1;\n} else #if B ||\n    C;\n    D {\n    X :: 2;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n7:1: expected identifier, found '}'\n",
         "(broken)\n(const X (int 2))\n(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} else #if B ||\n    C { X :: 2; }\n    Y :: 2;\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        // A '}' left of its column begins no line of its branch: it's the
        // '}' of the branch around it, and the outer #if, its '}' too many
        // found, is given up whole.
        {"#if A {\n    #if B\n        X :: 1;\n}\n    Y :: 1;\n}\nN :: 2;\n", "3:9: expected '{', found identifier 'X'\n",
         "(broken)\n(const N (int 2))\n", true},
        // A ';' ending the header's line, a stray #if in front of a
        // declaration (#326), isn't a branch on the lines after it.
        {"#if N :: 5;\n    X :: 1;\n}\nmain :: () {}\n", "1:7: expected '{', found '::'\n3:1: expected identifier, found '}'\n",
         "(const N (int 5))\n(const X (int 1))\n(broken)\n(proc main (params) (block))\n", false},
        // An else #if's condition going on past its line ends before a line
        // starting a declaration: no '{' ending that line is its branch's.
        {"#if A\n    X :: 1;\n} else #if B ||\n    C\n    f :: () {\n    }\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        // An else's branch, or an else #if's, is the lines right of the
        // column the chain's first #if's line begins at, not the else's.
        {"#if A {\n    X :: 1;\n    } else\n        X :: 2;\n    Y :: 2;\n    }\nmain :: () {}\n",
         "4:9: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n    } else #if B\n        X :: 2;\n    Y :: 2;\n    }\nmain :: () {}\n",
         "4:9: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        // A stray #if in front of a procedure whose '{' begins the next line
        // (#322) is no branch whose '{' is missing: the procedure is read.
        {"#if h :: () -> int\n    {\n        return 3;\n    }\n}\nmain :: () {}\n",
         "1:7: expected '{', found '::'\n5:1: expected identifier, found '}'\n",
         "(proc h (params) (returns int) (block (return (int 3))))\n(broken)\n(proc main (params) (block))\n", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    // Nothing the #if might have declared is unknown, nor does the other
    // branch's declaration clash with the first's.
    CHECK_STR(check_source(&a, "#if A\n    X :: 1;\n} else {\n    X :: 2;\n}\nmain :: () { a := X; }\n"),
              "2:5: expected '{', found identifier 'X'\n");
    // In a body the #if's missing '{' was already one mistake
    // (statement_end): its block is the lines right of it, to its '}'.
    String errors;
    CHECK_STR(body_dump(&a, "#if A\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := x;", &errors),
              "(block (error (might_declare)) (var y _ (name x)))");
    CHECK_STR(errors, "3:9: expected '{', found identifier 'x'\n");
    arena_free(&a);
}

TEST(if_missing_close_before_an_else_is_one_mistake) {
    // An else where a declaration starts, in a top-level #if's then branch,
    // with too few '}'s after it to close the branches around it, is that
    // branch's '}' forgotten (issue #365): "expected '}'" there, once, and
    // the branch ends there, as does each branch it's in up to that one,
    // whose #if takes the else. The #if is kept, and no name is said to be
    // unknown (Ast_File.lost_a_file).
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"#if A {\n    X :: 1;\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // On one line, and unindented.
        {"#if A { X :: 1; else { X :: 2; }\nN :: 3;\n",
         "1:17: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (block (const X (int 2))))\n(const N (int 3))\n", true},
        {"#if A {\nX :: 1;\nelse {\nX :: 2;\n}\nN :: 3;\n",
         "3:1: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // An else #if, its '{' on its line or on a later one.
        {"#if A {\n    X :: 1;\n else #if B {\n    X :: 2;\n} else {\n    X :: 3;\n}\n",
         "3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (#if (name B) (block (const X (int 2))) (block (const X "
         "(int 3)))))\n", true},
        {"#if A {\n    X :: 1;\n else #if B ||\n    C {\n    X :: 2;\n}\n",
         "3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (#if (binary || (name B) (name C)) (block (const X "
         "(int 2)))))\n", true},
        // In an else #if's branch.
        {"#if A {\n} else #if B {\n    X :: 2;\n else {\n    X :: 3;\n}\n",
         "4:2: expected '}', found 'else'\n",
         "(#if (name A) (block) (#if (name B) (block (const X (int 2))) (block (const X (int 3)))))\n", true},
        // Nested: the innermost #if's, or the outer's when the inner has its
        // else, or when the else's line is left of the inner's.
        {"#if A {\n    #if B {\n        X :: 1;\n     else {\n        X :: 2;\n    }\n    Y :: 1;\n}\n",
         "4:6: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2)))) (const Y "
         "(int 1))))\n", true},
        {"#if A {\n    #if B {\n    } else {\n        X :: 2;\n    }\n else {\n    X :: 3;\n}\n",
         "6:2: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block) (block (const X (int 2))))) (block (const X (int 3))))\n", true},
        {"#if A {\n    #if B {\n        X :: 1;\n    }\n else {\n    X :: 3;\n}\n",
         "5:2: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))))) (block (const X (int 3))))\n", true},
        // The inner's own '}' missing, the '}' before the else the outer's.
        {"#if A {\n    #if B {\n        X :: 1;\n} else {\n    X :: 3;\n}\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))))) (block (const X (int 3))))\n", true},
        // The column is its line's, not the else's own, which is the inner
        // #if's here.
        {"#if A {\n  #if B {\n    X :: 1;\n} else {\n  X :: 3;\n}\nN :: 3;\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))))) (block (const X (int 3))))\n(const N (int 3))\n",
         true},
        // Three deep, the middle's.
        {"#if A {\n    #if B {\n        #if C {\n        }\n     else {\n        X :: 1;\n    }\n    Y :: 1;\n}\n",
         "5:6: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (#if (name C) (block))) (block (const X (int 1)))) "
         "(const Y (int 1))))\n", true},
        // A then branch in an else branch.
        {"#if A {\n} else {\n    #if B {\n        X :: 1;\n     else {\n        X :: 2;\n    }\n}\nN :: 3;\n",
         "5:6: expected '}', found 'else'\n",
         "(#if (name A) (block) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2))))))\n"
         "(const N (int 3))\n", true},
        // An else branch in a then branch ends at it too, both '}'s missing.
        {"#if A {\n    #if B {\n    } else {\n        X :: 2;\n else {\n    X :: 3;\n}\nN :: 3;\n",
         "5:2: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block) (block (const X (int 2))))) (block (const X (int 3))))\n"
         "(const N (int 3))\n", true},
        // With one missing, the else branch alone ends there, and the else,
        // no #if's, is passed over with its block, its message said.
        {"#if A {\n    #if B {\n    } else {\n        X :: 2;\n     else {\n        X :: 3;\n    }\n    Y :: 1;\n}\nN :: 3;\n",
         "5:6: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block) (block (const X (int 2)))) (broken) (const Y (int 1))))\n"
         "(const N (int 3))\n", true},
        // The '}' before the else closes the inner's else branch, and the
        // then branch around it ends at the else.
        {"#if A {\n    #if B {\n    } else {\n        X :: 2;\n} else {\n    X :: 3;\n}\n",
         "5:3: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block) (block (const X (int 2))))) (block (const X (int 3))))\n", true},
        // With every '}' there, columns mean nothing: the innermost #if's.
        {"#if A {\n    #if B {\n        X :: 1;\n    }\nelse {\n    X :: 2;\n}\n}\n",
         "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2))))))\n", false},
        // So they do with a '}' missing further on, after the branches' own.
        {"#if A {\n    #if B {\n        X :: 1;\n    }\nelse {\n    X :: 2;\n}\n}\nf :: () {\n",
         "10:1: expected '}', found end of file\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2))))))\n"
         "(proc f (params) (block))\n", false},
        // After a declaration that fails at the else, its message alone.
        {"#if A {\n    X :: 1\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "3:2: expected ';', found 'else'\n",
         "(#if (name A) (block (broken X)) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // After one that failed before it, a mistake of its own, too.
        {"#if A {\n    X :: 1 2;\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "2:12: expected ';', found integer literal\n3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken X)) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // Also unindented: the else is in that declaration's column, but only
        // an #if has one of its own there.
        {"#if A {\nX :: 1 2;\nelse {\nX :: 2;\n}\nN :: 3;\n",
         "2:8: expected ';', found integer literal\n3:1: expected '}', found 'else'\n",
         "(#if (name A) (block (broken X)) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // The #if given up after the else, a second mistake: the '}' said to
        // be missing isn't waited for, so the branch around the #if still
        // closes at its own, and the declarations after the #if are read.
        {"#if A {\n    #if B {\n        X :: 1;\n     else if C {\n        X :: 2;\n    }\n    Y :: 1;\n}\nN :: 3;\n",
         "4:6: expected '}', found 'else'\n"
         "4:11: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n",
         "(#if (name A) (block (broken) (const Y (int 1))))\n(const N (int 3))\n", true},
        {"#if A {\n    #if B {\n        X :: 1;\n     else #if C 3 {\n        X :: 2;\n    }\n    Y :: 1;\n}\nN :: 3;\n",
         "4:6: expected '}', found 'else'\n4:17: expected '{', found integer literal\n",
         "(#if (name A) (block (broken) (const Y (int 1))))\n(const N (int 3))\n", true},
        {"#if A {\n    X :: 1;\n else if B {\n    X :: 2;\n}\nN :: 3;\n",
         "3:2: expected '}', found 'else'\n"
         "3:7: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n",
         "(broken)\n(const N (int 3))\n", true},
        // One given up inside takes its own else with it, on a line of its own
        // or on its '}'s: the else left of it is the one with a '}' missing
        // before it, and with none there, the end of the file is.
        {"#if A {\n    #if B 3 {\n        X :: 1;\n    }\n    else {\n        X :: 2;\n    }\n    Y :: 1;\n else {\n    Y :: 2;\n}\nN :: 3;\n",
         "2:11: expected '{', found integer literal\n9:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken) (const Y (int 1))) (block (const Y (int 2))))\n(const N (int 3))\n", true},
        {"#if A {\n    #if B 3 {\n        X :: 1;\n    } else {\n        X :: 2;\n    }\n    Y :: 1;\n else {\n    Y :: 2;\n}\nN :: 3;\n",
         "2:11: expected '{', found integer literal\n8:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken) (const Y (int 1))) (block (const Y (int 2))))\n(const N (int 3))\n", true},
        {"#if A {\n    #if B {\n        X :: 1;\n    } else if C {\n        X :: 2;\n    }\n    else {\n        X :: 3;\n    }\n else {\n    X :: 4;\n}\nN :: 3;\n",
         "4:12: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n"
         "10:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken)) (block (const X (int 4))))\n(const N (int 3))\n", true},
        {"#if A {\n    #if B 3 {\n        X :: 1;\n    }\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "2:11: expected '{', found integer literal\n5:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken)) (block (const X (int 2))))\n(const N (int 3))\n", true},
        {"#if A {\n    #if B 3 {\n        X :: 1;\n    }\n    else {\n        X :: 2;\n    }\n    Y :: 1;\n",
         "2:11: expected '{', found integer literal\n9:1: expected '}', found end of file\n",
         "(broken)\n", true},
        // The column is its line's, not the #if's own, which the inner else
        // is left of here.
        {"#if A { #if B 3 {\n        X :: 1;\n    }\n    else {\n        X :: 2;\n    }\n    Y :: 1;\n else {\n    Y :: 2;\n}\nN :: 3;\n",
         "1:15: expected '{', found integer literal\n8:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken) (const Y (int 1))) (block (const Y (int 2))))\n(const N (int 3))\n", true},
        // An else after a '}' on its line goes with the one given up, even
        // when that line begins left of it.
        {"#if A {\n    #if B 3 {\n        X :: 1;\n} else {\n    X :: 2;\n}\nN :: 3;\n",
         "2:11: expected '{', found integer literal\n8:1: expected '}', found end of file\n",
         "(broken)\n", true},
        // Nor is one missing in an #if inside the one given up, nor before a
        // #load where the '{' should be, which is the top level's.
        {"#if A {\n    #if B {\n        X :: 1;\n     else {\n        X :: 2;\n    }\n} else if C {\n    X :: 3;\n}\nN :: 3;\n",
         "4:6: expected '}', found 'else'\n"
         "7:8: an #if's else is a block or another #if, as in else #if OS == .LINUX { ... }\n",
         "(broken)\n(const N (int 3))\n", true},
        {"#if A {\n    X :: 1;\n else #if B\n#load \"x.rig\";\nN :: 3;\n",
         "3:2: expected '}', found 'else'\n4:1: expected '{', found directive\n",
         "(broken)\n(load \"x.rig\")\n(const N (int 3))\n", true},
        // The recovery doesn't stop at an else inside braces the failed
        // declaration opened, which is that declaration's: the '}' missing
        // may be its own too.
        {"#if A {\n    f :: () 3 {\n        if x {\n        }\n        else {\n        }\n else {\n    Y :: 1;\n}\nN :: 3;\n",
         "2:13: expected '{', found integer literal\n11:1: expected '}', found end of file\n",
         "(broken)\n", true},
        // Nor at an else in the middle of a line, typed in the declaration.
        {"#if A {\n    X :: else { 2;\n}\nN :: 3;\n",
         "2:10: expected an expression, found 'else'\n5:1: expected '}', found end of file\n",
         "(broken)\n", true},
        // A struct's or a procedure's '}' missing: the branch's closed it.
        {"#if A {\n    S :: struct {\n        x: int;\n} else {\n}\nN :: 3;\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (struct S (x int))) (block))\n(const N (int 3))\n", true},
        {"#if A {\n    f :: () {\n        g();\n} else {\n}\nN :: 3;\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (proc f (params) (block (call g)))) (block))\n(const N (int 3))\n", true},
        // The recovery passes over an if's else in a procedure whose '{' is
        // missing: it isn't the branch's.
        {"#if A {\n    f :: ()\n        if x {\n        } else {\n        }\n    }\n}\nN :: 3;\n",
         "3:9: expected '{', found 'if'\n",
         "(broken)\n(const N (int 3))\n", true},
        // With as many '}'s as '{'s, the else is the mistake, passed over with
        // its block as before: one after a declaration, one first in a
        // branch, one in an else branch, or one in no #if.
        {"#if A {\n    #if B {\n    }\n    X :: 1;\n    else {\n        X :: 2;\n    }\n    Y :: 1;\n}\n",
         "5:5: expected identifier, found 'else'\n",
         "(#if (name A) (block (#if (name B) (block)) (const X (int 1)) (broken) (const Y (int 1))))\n", false},
        {"#if A {\n    else\n    X :: 1;\n}\n",
         "2:5: expected identifier, found 'else'\n",
         "(#if (name A) (block (broken) (const X (int 1))))\n", false},
        {"#if A {\n} else {\n    X :: 1;\n    else {\n    }\n}\n",
         "4:5: expected identifier, found 'else'\n",
         "(#if (name A) (block) (block (const X (int 1)) (broken)))\n", false},
        {"X :: 1;\nelse {\n    Y :: 2;\n}\nN :: 3;\n",
         "2:1: expected identifier, found 'else'\n",
         "(const X (int 1))\n(broken)\n(const N (int 3))\n", false},
        // An else branch with no then branch around it gives none up.
        {"#if A {\n} else {\n    X :: 1;\n else {\n    X :: 2;\n}\n",
         "4:2: expected identifier, found 'else'\n7:1: expected '}', found end of file\n",
         "(broken)\n", true},
        {"#if A {\n} else {\n    #if B {\n        X :: 1;\n} else {\n    X :: 2;\n}\nN :: 3;\n",
         "9:1: expected '}', found end of file\n",
         "(broken)\n", true},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    // The branch ends at the else, and its range with its last declaration.
    Token_List *list = src("#if A {\n    X :: 1;\n else {\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_Block *branch = file->ifs[0]->then_block;
        CHECK_EQ(branch->end.line, 3);
        CHECK_EQ(branch->end.col, 2);
        CHECK_EQ(branch->span_end.line, 2);
        CHECK_EQ(branch->span_end.col, 12);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(parse_if_directives_nested_too_deeply) {
    // A top-level #if's branches are blocks too (MAX_DEPTH): 1000 nested
    // parse, 1001 is the message at the '{' one too many, and the branches
    // around it still close. In a body, the body's own block is the first.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a, nested_source(&a, "", "#if A {", MAX_DEPTH, "", "}", "\nmain :: () {}\n"), &errors);
    CHECK_STR(errors, "");
    CHECK_EQ(count_of(dump, "(#if "), MAX_DEPTH);
    // The 1001st is a broken entry in the 1000th's branch, and the branches
    // around it close at their '}': main is still the top level's.
    dump = parse_src(&a, nested_source(&a, "", "#if A {", MAX_DEPTH + 1, "", "}", "\nmain :: () {}\n"), &errors);
    CHECK_STR(errors, "1:7007: blocks are nested too deeply (more than 1000 levels)\n");
    CHECK_EQ(count_of(dump, "(#if "), MAX_DEPTH);
    CHECK_EQ(count_of(dump, "(block (broken))"), 1);
    CHECK_EQ(count_of(dump, ")\n(proc main (params) (block))\n"), 1);
    parse_src(&a, nested_source(&a, "main :: () {\n", "#if A {", MAX_DEPTH - 1, "", "}", "\n}\n"), &errors);
    CHECK_STR(errors, "");
    // Taken at every level, they go through every stage, as nested ifs do
    // (blocks_nest_up_to_a_thousand_levels): the checker and lowering
    // recurse through each taken branch.
    CHECK(builds(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "#if true {", MAX_DEPTH - 1, "y = 2;", "}", "\n}\n")));
    // In a body, the body is the first block: the 1000th #if's '{' is one
    // too many, and that #if is a statement given up, which might have
    // declared anything (Ast_Error.might_declare), in the 999th's branch.
    CHECK_STR(parse_src(&a, nested_source(&a, "main :: () {\n", "#if A {", MAX_DEPTH, "", "}", "\n}\n"), &errors),
              nested_source(&a, "(proc main (params) (block ", "(#if (name A) (block ", MAX_DEPTH - 1,
                            "(error (might_declare))", "))", "))\n"));
    CHECK_STR(errors, "2:7000: blocks are nested too deeply (more than 1000 levels)\n");
    // A body in top-level branches counts after them: 998 branches, the
    // body and a block in it are 1000; one more branch, and the block is
    // the one too many, a statement of f given up, the branches around it
    // still closing.
    dump = parse_src(&a, nested_source(&a, "", "#if A {", MAX_DEPTH - 2, "\nf :: () { { } }\n", "}", "\nmain :: () {}\n"),
                     &errors);
    CHECK_STR(errors, "");
    CHECK_EQ(count_of(dump, "(#if "), MAX_DEPTH - 2);
    CHECK_EQ(count_of(dump, "(proc f (params) (block (block)))"), 1);
    dump = parse_src(&a, nested_source(&a, "", "#if A {", MAX_DEPTH - 1, "\nf :: () { { } }\n", "}", "\nmain :: () {}\n"),
                     &errors);
    CHECK_STR(errors, "2:11: blocks are nested too deeply (more than 1000 levels)\n");
    CHECK_EQ(count_of(dump, "(#if "), MAX_DEPTH - 1);
    CHECK_EQ(count_of(dump, "(block (proc f (params) (block (error))))"), 1);
    CHECK_EQ(count_of(dump, ")\n(proc main (params) (block))\n"), 1);
    arena_free(&a);
}

TEST(parse_if_directive_branches_arent_body_levels) {
    // A body's levels (Ast_Proc.body_levels) are its own: a #run that
    // reaches it works it out from its own block, the branches around it
    // not on the stack. So a procedure and a #run { } in two nested
    // branches have the levels they have outside them.
    Arena a = arena_make();
    Token_List *plain = src("f :: () { x := (1 + 2); }\n#run { { y := (3); } }\n");
    Ast_File *plain_file = parse(plain->tokens, &a, &plain->diag);
    CHECK_STR(messages(&a, &plain->diag), "");
    Token_List *nested = src("#if A {\n    #if B {\n        f :: () { x := (1 + 2); }\n"
                             "        #run { { y := (3); } }\n    }\n}\n");
    Ast_File *nested_file = parse(nested->tokens, &a, &nested->diag);
    CHECK_STR(messages(&a, &nested->diag), "");
    Ast_Block *outer = nested_file->ifs.count == 1 ? nested_file->ifs[0]->then_block : nullptr;
    Ast_Block *inner = outer && outer->statements.count == 1 && outer->statements[0]->kind == AST_IF_DIRECTIVE
                           ? ((Ast_If_Directive *)outer->statements[0])->then_block
                           : nullptr;
    if (plain_file->procs.count == 1 && plain_file->runs.count == 1 && inner && inner->statements.count == 2 &&
        inner->statements[0]->kind == AST_PROC && inner->statements[1]->kind == AST_RUN) {
        Ast_Proc *f = (Ast_Proc *)inner->statements[0];
        Ast_Run *run = (Ast_Run *)inner->statements[1];
        CHECK_EQ(plain_file->procs[0]->body_levels, 3);
        CHECK_EQ(f->body_levels, plain_file->procs[0]->body_levels);
        CHECK_EQ(plain_file->runs[0]->proc->body_levels, 3);
        CHECK_EQ(run->proc->body_levels, plain_file->runs[0]->proc->body_levels);
    } else {
        CHECK(!"each file has f and the #run");
    }
    token_list_free(nested);
    token_list_free(plain);
    arena_free(&a);
}

// Issue #149: defer (spec 6.12).

TEST(parse_defer_forms) {
    // defer and a statement, any but a declaration: a block, an if, another
    // defer, an #if. return, break and continue parse too; the checker
    // refuses them.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "defer free(p);", &errors), "(block (defer (call free (name p))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer count -= 1;", &errors), "(block (defer (assign -= (name count) (int 1))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer if open { close(); }", &errors),
              "(block (defer (if (name open) (block (call close)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer { a(); b(); }", &errors), "(block (defer (block (call a) (call b))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer defer f();", &errors), "(block (defer (defer (call f))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer #if A { x := 1; }", &errors),
              "(block (defer (#if (name A) (block (var x _ (int 1))))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer return; defer break; defer continue;", &errors),
              "(block (defer (return)) (defer (break)) (defer (continue)))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_defer_refuses_a_declaration) {
    // The deferred statement's block ends when it runs, so what it declared
    // would end with it: refused at the declaration's first name, and the
    // statement given up, though the names it declared are still declared,
    // so their uses say nothing more. A declaration inside a deferred block
    // or if is that block's, and fine.
    Arena a = arena_make();
    const char *declarations[] = {"defer x := 1;", "defer N :: 1;", "defer a, b := f();"};
    const char *dumps[] = {"(block (error (declares x)))", "(block (error (declares N)))",
                           "(block (error (declares a) (declares b)))"};
    for (s64 i = 0; i < 3; i++) {
        String errors;
        CHECK_STR(body_dump(&a, declarations[i], &errors), dumps[i]);
        CHECK_STR(errors, "2:11: a deferred statement can't declare anything: its block ends when it runs\n");
    }
    String errors;
    CHECK_STR(body_dump(&a, "defer { x := 1; }", &errors), "(block (defer (block (var x _ (int 1)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "defer if c { x := 1; }", &errors),
              "(block (defer (if (name c) (block (var x _ (int 1))))))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parse_defer_errors) {
    // A statement must follow the defer.
    Arena a = arena_make();
    String errors;
    body_dump(&a, "defer;", &errors);
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n");
    body_dump(&a, "defer", &errors);
    CHECK_STR(errors, "3:1: expected an expression, found '}'\n");
    arena_free(&a);
}

TEST(parse_defer_at_the_top_level) {
    // defer is a statement: at the top level, and in a top-level #if's
    // branch, it's refused at the keyword, a broken entry with no name, and
    // the parser goes on with the next declaration.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "defer f();\nmain :: () {}\n", &errors), "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:1: defer can only be in a body\n");
    // A declaration later on the same line is read: defer is a stray token.
    CHECK_STR(parse_src(&a, "defer f :: () {}\nmain :: () {}\n", &errors),
              "(proc f (params) (block))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:1: defer can only be in a body\n");
    CHECK_STR(parse_src(&a, "#if true { defer f(); }\nmain :: () {}\n", &errors),
              "(#if (bool true) (block (broken)))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:12: defer can only be in a body\n");
    arena_free(&a);
}

TEST(parse_defers_nested_too_deeply) {
    // Each defer is a block level (MAX_DEPTH), its statement a block of its
    // own: the body and 999 defers are 1000 levels; the 1000th defer is the
    // one too many, at its keyword. defer { ... } is two levels, the second
    // its '{'. The deepest that parse build too: every stage walks a defer
    // inside deferred code by recursion, lowering a copy inside a copy.
    Arena a = arena_make();
    String errors;
    const char *deepest = nested_source(&a, "main :: () {\n    y := 1;\n", "defer ", 999, "y = 2;", "", "\n}\n");
    parse_src(&a, deepest, &errors);
    CHECK_STR(errors, "");
    CHECK(builds(&a, deepest));
    parse_src(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "defer ", 1000, "y = 2;", "", "\n}\n"), &errors);
    CHECK_STR(errors, "3:5995: blocks are nested too deeply (more than 1000 levels)\n");
    deepest = nested_source(&a, "main :: () {\n    y := 1;\n", "defer { ", 499, "y = 2;", " }", "\n}\n");
    parse_src(&a, deepest, &errors);
    CHECK_STR(errors, "");
    CHECK(builds(&a, deepest));
    parse_src(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "defer { ", 500, "y = 2;", " }", "\n}\n"), &errors);
    CHECK_STR(errors, "3:3999: blocks are nested too deeply (more than 1000 levels)\n");
    // A body's levels (Ast_Proc.body_levels) count each defer as a block:
    // defer return; reaches as far as { return; } does, though no
    // expression in it reaches that level.
    Token_List *list = src("f :: () { defer return; }\nh :: () { { return; } }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    if (file->procs.count == 2) {
        CHECK_EQ(file->procs[0]->body_levels, 2);
        CHECK_EQ(file->procs[0]->body_levels, file->procs[1]->body_levels);
    } else {
        CHECK(!"the file has f and h");
    }
    token_list_free(list);
    arena_free(&a);
}

// Issue #150: variadic Rig procedures, '..T' parameters and spreads (spec 5.10, 7.2).

TEST(parses_variadic_parameters) {
    // name: ..T, a procedure's one at most: its type as written is T,
    // marked. A foreign procedure's parses too: refusing it is the
    // checker's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "sum :: (first: int, rest: ..int) -> int { return first; }\n"
                        "all :: (lists: ..[]int) { }\n"
                        "c_sum :: (count: int, values: ..int) -> int #foreign libc;\n",
                        &errors),
              "(proc sum (params (first int) (rest (.. int))) (returns int) (block (return (name first))))\n"
              "(proc all (params (lists (.. (view int)))) (block))\n"
              "(proc c_sum (params (count int) (values (.. int))) (returns int) (foreign libc))\n");
    CHECK_STR(errors, "");
    Token_List *list = src("sum :: (first: int, rest: ..int) -> int { return first; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    if (file->procs.count == 1 && file->procs[0]->params.count == 2) {
        CHECK(file->procs[0]->params[1]->is_variadic);
        CHECK_EQ(file->procs[0]->params[1]->dots.col, 27);
        CHECK(!file->procs[0]->params[0]->is_variadic);
        CHECK(!file->procs[0]->is_c_variadic);
    } else {
        CHECK(!"the file has sum, with two parameters");
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(a_parameter_may_follow_the_dots) {
    // Parameters may follow a '..T' one (issue #197): only their defaults
    // ever fill them, which is the checker's to say, so one without a
    // default parses too.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "f :: (format: string, args: ..int, n: int = 1) { }\n"
                        "g :: (args: ..int, n: int) { }\n",
                        &errors),
              "(proc f (params (format string) (args (.. int)) (n int (default (int 1)))) (block))\n"
              "(proc g (params (args (.. int)) (n int)) (block))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(misplaced_variadic_parameters) {
    // A '..T' parameter takes every argument after the fixed ones, so a
    // procedure has one at most: a second, beside the first or further on,
    // is given up with the declaration, the error at its '..'. C's '..'
    // after a '..T' parameter parses, as it does after any other: what a
    // procedure may take is the checker's to say.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "f :: (rest: ..int, more: ..int) { }\n"
                        "main :: () { }\n",
                        &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:26: a procedure takes at most one '..' parameter\n");
    CHECK_STR(parse_src(&a,
                        "f :: (a: ..int, n: int = 1, b: ..int) { }\n"
                        "main :: () { }\n",
                        &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:32: a procedure takes at most one '..' parameter\n");
    parse_src(&a,
              "f :: (a: int, rest: ..int, ..) #foreign libc;\n"
              "main :: () { }\n",
              &errors);
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(parses_variadic_procedure_types) {
    // A procedure type's last parameter may be '..T', named or not: T is
    // the last of its parameters, and the type is marked. Anywhere else
    // it's misplaced, and C's bare '..' has no place in one at all.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "op : (int, ..int) -> int;\n"
                        "named : (first: int, rest: ..int);\n"
                        "main :: () { }\n",
                        &errors),
              "(var op (proc-type (params int (.. int)) (returns int)))\n"
              "(var named (proc-type (params int (.. int))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    parse_src(&a, "bad : (..int, int);\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:8: '..' must be the last parameter\n");
    parse_src(&a, "c : (format: *u8, ..) -> s32;\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:19: a procedure type can't take '..': a procedure that takes C's '..' can't be a value\n");
    parse_src(&a, "d : (..);\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:6: a procedure type can't take '..': a procedure that takes C's '..' can't be a value\n");
    parse_src(&a, "e : (.., int);\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:6: a procedure type can't take '..': a procedure that takes C's '..' can't be a value\n");
    parse_src(&a, "q : (rest: ..);\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:12: a procedure type can't take '..': a procedure that takes C's '..' can't be a value\n");
    arena_free(&a);
}

TEST(parses_spreads) {
    // ..e is a prefix operator, as - is, wherever an operand starts: the
    // parser takes it anywhere, and the checker says where it may be (a
    // call's last argument, for a '..T' parameter). It binds as - does,
    // so ..a + b spreads only a.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "f(..xs);", &errors), "(block (call f (spread (name xs))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "f(1, ..g(), ..a[0]);", &errors),
              "(block (call f (int 1) (spread (call g)) (spread (index (name a) (int 0)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "x := ..xs;", &errors), "(block (var x _ (spread (name xs))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "f(..a + b);", &errors), "(block (call f (binary + (spread (name a)) (name b))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "f(-..a);", &errors), "(block (call f (unary - (spread (name a)))))");
    CHECK_STR(errors, "");
    // A spread needs its operand.
    body_dump(&a, "f(..);", &errors);
    CHECK_STR(errors, "2:9: expected an expression, found ')'\n");
    arena_free(&a);
}

// Issue #153: type_info(T) (spec 5.19).

TEST(parses_type_info) {
    // type_info is read as size_of is: the name type_info followed by '('
    // takes a type, not a value, and is a leaf of the expression around it;
    // without a '(' it's a name like any other.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "t := type_info(*Vec2) == type_info([]u8);", &errors),
              "(block (var t _ (binary == (type_info (ptr Vec2)) (type_info (view u8)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "type_info := 1;\n    n := type_info;", &errors),
              "(block (var type_info _ (int 1)) (var n _ (name type_info)))");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "INFO :: type_info(void);\n", &errors), "(const INFO (type_info void))\n");
    CHECK_STR(errors, "");
    // Its argument is a type, not an expression.
    body_dump(&a, "n := type_info(1);", &errors);
    CHECK_STR(errors, "2:20: expected a type, found integer literal\n");
    body_dump(&a, "n := type_info(int;", &errors);
    CHECK_STR(errors, "2:23: expected ')', found ';'\n");
    arena_free(&a);
}

// Issue #155: default parameter values (spec 7.2).

TEST(parses_default_values) {
    // `= value` after a parameter's type, any expression, kept with its
    // '=' and its levels. A gap and a '..T' parameter with one parse: the
    // checker refuses them, and keeps the procedure.
    Arena a = arena_make();
    String errors;
    const char *text = "repeat :: (s: string, times: int = 2, separator: string = \" \") { }\n"
                       "alloc :: (size: int, allocator: Allocator = heap.allocator) -> *void #foreign libc;\n"
                       "place :: (p: Vec2 = .{1, 2}, n: int = f(1) + 2) { }\n"
                       "gap :: (a: int = 1, b: int) { }\n"
                       "rest :: (first: int, more: ..int = 1) { }\n";
    CHECK_STR(parse_src(&a, text, &errors),
              "(proc repeat (params (s string) (times int (default (int 2))) (separator string (default (string \" \")))) (block))\n"
              "(proc alloc (params (size int) (allocator Allocator (default (member (name heap) allocator)))) (returns (ptr void)) (foreign libc))\n"
              "(proc place (params (p Vec2 (default (literal _ (int 1) (int 2)))) (n int (default (binary + (call f (int 1)) (int 2))))) (block))\n"
              "(proc gap (params (a int (default (int 1))) (b int)) (block))\n"
              "(proc rest (params (first int) (more (.. int) (default (int 1)))) (block))\n");
    CHECK_STR(errors, "");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 5);
    if (file->procs.count == 5) {
        Ast_Proc *repeat = file->procs[0];
        CHECK_EQ(repeat->params[1]->equals.line, 1);
        CHECK_EQ(repeat->params[1]->equals.col, 34);
        CHECK(repeat->params[0]->default_value == nullptr);
        CHECK_EQ(repeat->params[1]->default_levels, 0);
        // A call and a binary operator: two levels.
        CHECK_EQ(file->procs[2]->params[1]->default_levels, 2);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(misplaced_default_values) {
    // A procedure type keeps no defaults, nested in a signature too; and a
    // parameter with one still needs its type. Both are the parser's to
    // refuse, at the '=' and at the ':=', and the declaration is given up.
    Arena a = arena_make();
    String errors;
    parse_src(&a, "t : (a: int = 1) -> int;\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:13: a procedure type can't have default values\n");
    CHECK_STR(parse_src(&a, "apply :: (f: (n: int = 1) -> int) { }\nmain :: () { }\n", &errors),
              "(broken apply)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:22: a procedure type can't have default values\n");
    // `(n :=` is a parameter list, as `(n :` is: no expression has ':='.
    CHECK_STR(parse_src(&a, "f :: (n := 0) { }\nmain :: () { }\n", &errors), "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:9: a parameter needs its type, as in n: int = 0\n");
    parse_src(&a, "g :: (a: int, n := 0) { }\nmain :: () { }\n", &errors);
    CHECK_STR(errors, "1:17: a parameter needs its type, as in n: int = 0\n");
    // So a first parameter written `n :=` opens a list for the recovery
    // too, and the list's next line isn't a global.
    CHECK_STR(parse_src(&a, "f :: (n := 0,\nm: int) { }\nmain :: () { }\n", &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:9: a parameter needs its type, as in n: int = 0\n");
    // A default value that fails gives the declaration up, as a type does.
    CHECK_STR(parse_src(&a, "f :: (n: int = ) { }\nmain :: () { }\n", &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:16: expected an expression, found ')'\n");
    arena_free(&a);
}

// Issue #156: the context (spec 7.10, 6.13).

TEST(parses_context_and_push_context) {
    // context is a primary expression, as null is: its fields read and
    // assigned, its address taken. push_context is a statement, an
    // expression and a block; what the expression may be is the checker's
    // to say.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a,
                        "a := context.allocator; p := *context; context.allocator = b; push_context other { f(); } "
                        "push_context make() { } push_context .{allocator = b} { }",
                        &errors),
              "(block (var a _ (member (context) allocator)) (var p _ (unary * (context))) "
              "(assign = (member (context) allocator) (name b)) (push_context (name other) (block (call f))) "
              "(push_context (call make) (block)) (push_context (literal _ (allocator (name b))) (block)))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(push_context_is_only_in_a_body) {
    // As defer: only a body has a block to run with another context, so at
    // the top level it's refused at the keyword, a broken entry with no
    // name, and the parser goes on with the next declaration.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "push_context c { }\nmain :: () { }\n", &errors),
              "(broken)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:1: push_context can only be in a body\n");
    // A declaration later on the same line is read: push_context is a stray
    // token.
    CHECK_STR(parse_src(&a, "push_context f :: () { }\nmain :: () { }\n", &errors),
              "(proc f (params) (block))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:1: push_context can only be in a body\n");
    CHECK_STR(parse_src(&a, "#if true { push_context c { } }\nmain :: () { }\n", &errors),
              "(#if (bool true) (block (broken)))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:12: push_context can only be in a body\n");
    arena_free(&a);
}

TEST(push_context_errors) {
    // An expression and a block must follow the keyword. When the expression
    // fails, it alone is given up, its block read after it; when the block
    // isn't on its line, the statement is given up, as any statement that
    // fails, and the procedure kept.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "f :: () { push_context { } }\nmain :: () { }\n", &errors),
              "(proc f (params) (block (push_context (error) (block))))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:24: expected an expression, found '{'\n");
    CHECK_STR(parse_src(&a, "f :: () { push_context c; }\nmain :: () { }\n", &errors),
              "(proc f (params) (block (error)))\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:25: expected '{', found ';'\n");
    arena_free(&a);
}

TEST(context_is_no_name) {
    // context and push_context are keywords: no constant, field, parameter
    // or variable takes either name, and no field is reached by it. Each is
    // the parser's message for a keyword where a name goes.
    Arena a = arena_make();
    struct Case {
        const char *source;
        const char *errors;
    };
    const Case cases[] = {
        {"context :: 1;", "1:1: expected identifier, found 'context'\n"},
        {"S :: struct { context: int; }", "1:15: expected a field's name, found 'context'\n"},
        {"f :: (context: int) { }", "1:14: expected ')', found ':'\n"},
        {"g :: () { context := 1; }", "1:19: expected ';', found ':='\n"},
        {"h :: () { push_context := 1; }", "1:24: expected an expression, found ':='\n"},
        {"k :: (s: S) { n := s.context; }", "1:22: expected a field's name, found 'context'\n"},
    };
    for (const Case &c : cases) {
        String errors;
        parse_src(&a, string_cstr(&a, string_printf(&a, "%s\nmain :: () { }\n", c.source)), &errors);
        CHECK_STR(errors, c.errors);
    }
    arena_free(&a);
}

// Issue #194: caller locations (spec 7.2).

TEST(caller_location_is_a_primary) {
    // #caller_location is a primary expression, a plain node at its '#',
    // wherever an expression starts: a parameter's default value, and a
    // body's variable too, which the checker refuses (only a default may be
    // one).
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "f :: (loc: Source_Code_Location = #caller_location) { }\n", &errors),
              "(proc f (params (loc Source_Code_Location (default (caller_location)))) (block))\n");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "x := #caller_location;", &errors), "(block (var x _ (caller_location)))");
    CHECK_STR(errors, "");
    Token_List *list = src("f :: (loc: Source_Code_Location = #caller_location) { }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 1);
    CHECK_EQ(file->procs.count == 1 ? file->procs[0]->params.count : 0, 1);
    if (file->procs.count == 1 && file->procs[0]->params.count == 1) {
        Ast *value = file->procs[0]->params[0]->default_value;
        CHECK(value->kind == AST_CALLER_LOCATION);
        CHECK_EQ(value->pos.line, 1);
        CHECK_EQ(value->pos.col, 35);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(caller_location_after_a_signature) {
    // A directive Rig knows, so not "unknown directive" there: where the body
    // should be it's what was expected, as a #run on the signature's line is,
    // and starting the next line too, where a #run would be the next
    // declaration; the declaration is given up. At the top level, where no
    // value goes, it's no declaration.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "f :: () #caller_location { }\nmain :: () {}\n", &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:9: expected '{', found directive\n");
    parse_src(&a, "f :: () #caller_location;\n", &errors);
    CHECK_STR(errors, "1:9: expected '{', found directive\n");
    parse_src(&a, "f :: () #no_abc #caller_location { }\n", &errors);
    CHECK_STR(errors, "1:17: expected '{', found directive\n");
    CHECK_STR(parse_src(&a, "f :: ()\n#caller_location;\nmain :: () {}\n", &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:1: expected '{', found directive\n");
    parse_src(&a, "#caller_location;\n", &errors);
    CHECK_STR(errors, "1:1: expected identifier, found directive\n");
    arena_free(&a);
}

// Issue #221: enums and enum_flags (spec 3.18, A.2). NAME :: enum [T] {
// ... } and NAME :: enum_flags [T] { ... } are top-level declarations, each
// member a constant at its name; '.' then a name, where an expression
// starts, is a member without its enum.

TEST(parses_enum_declarations) {
    Arena a = arena_make();
    const char *text = "Mode :: enum { ALLOCATE; RESIZE; }\n"
                       "Small :: enum u8 { A; B :: 5; C; }\n"
                       "Look :: enum_flags { VISIBLE; ALL :: VISIBLE | 4; }\n"
                       "Empty :: enum { }\n";
    String errors;
    CHECK_STR(parse_src(&a, text, &errors),
              "(enum Mode _ (ALLOCATE) (RESIZE))\n"
              "(enum Small u8 (A) (B (int 5)) (C))\n"
              "(enum_flags Look _ (VISIBLE) (ALL (binary | (name VISIBLE) (int 4))))\n"
              "(enum Empty _)\n");
    CHECK_STR(errors, "");
    // The enum's node is at its name, each member's at its own.
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->globals.count, 4);
    if (file->globals.count == 4) {
        Ast_Enum *small = (Ast_Enum *)file->globals[1];
        CHECK(small->kind == AST_ENUM);
        CHECK_EQ(small->pos.line, 2);
        CHECK_EQ(small->pos.col, 1);
        CHECK(!small->is_flags);
        CHECK(((Ast_Enum *)file->globals[2])->is_flags);
        CHECK_EQ(small->members.count, 3);
        if (small->members.count == 3) {
            CHECK(small->members[1]->kind == AST_CONST);
            CHECK_EQ(small->members[1]->pos.line, 2);
            CHECK_EQ(small->members[1]->pos.col, 23);
            CHECK(!small->members[0]->value);
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(parses_members_without_their_enum) {
    // .FREE is a member without its enum wherever an expression starts, an
    // operator's operand included; Mode.C is a member access of the name.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "m = .FREE; f := .A | ~.B; x := Mode.C;", &errors),
              "(block (assign = (name m) (dot FREE)) (var f _ (binary | (dot A) (unary ~ (dot B)))) "
              "(var x _ (member (name Mode) C)))");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(enum_declaration_mistakes) {
    Arena a = arena_make();
    String errors;
    parse_src(&a, "main :: () {\n    E :: enum { A; }\n}\n", &errors);
    CHECK_STR(errors, "2:5: enums can only be declared at the top level, for now\n");
    parse_src(&a, "main :: () {\n    E :: enum_flags u8 { A; }\n}\n", &errors);
    CHECK_STR(errors, "2:5: enums can only be declared at the top level, for now\n");
    parse_src(&a, "E :: enum { 5; }\n", &errors);
    CHECK_STR(errors, "1:13: expected a member's name, found integer literal\n");
    parse_src(&a, "E :: enum { A: int; }\n", &errors);
    CHECK_STR(errors, "1:14: expected ';', found ':'\n");
    parse_src(&a, "E :: enum *u8 { }\n", &errors);
    CHECK_STR(errors, "1:11: expected '{', found '*'\n");
    CHECK_STR(parse_src(&a, "E :: enum { #if X { A; } }\nmain :: () {}\n", &errors),
              "(broken E)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:13: #if can't be among an enum's members, for now\n");
    // A #load among the members is said and skipped, as among a struct's
    // fields.
    CHECK_STR(parse_src(&a, "E :: enum {\n    A;\n    #load \"x.rig\";\n    B;\n}\n", &errors), "(enum E _ (A) (B))\n");
    CHECK_STR(errors, "3:5: #load can only be at the top level\n");
    // A branch of a top-level #if may declare one, and so it ends a body
    // never closed before it (branch_declares_top_level), as an enum's own
    // declaration in column 1 does (starts_declaration).
    CHECK_STR(parse_src(&a, "#if X {\nE :: enum { A; }\n}\n", &errors), "(#if (name X) (block (enum E _ (A))))\n");
    CHECK_STR(errors, "");
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n#if X {\n    E :: enum_flags { A; }\n}\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n(#if (name X) (block (enum_flags E _ (A))))\n");
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\nE :: enum { A; }\n", &errors),
              "(proc main (params) (block (var x _ (int 1))))\n(enum E _ (A))\n");
    CHECK_STR(errors, "3:1: expected '}', found identifier 'E'\n");
    // An enum's braces never closed end there too, and so does a struct's.
    CHECK_STR(parse_src(&a, "E :: enum {\n    A;\nmain :: () {}\n", &errors),
              "(broken E)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found identifier 'main'\n");
    CHECK_STR(parse_src(&a, "S :: struct {\n    x: int;\nE :: enum { A; }\n", &errors), "(broken S)\n(enum E _ (A))\n");
    CHECK_STR(errors, "3:1: expected '}', found identifier 'E'\n");
    arena_free(&a);
}

// Issue #222: the switch (spec 6.14).

// The first statement of f's body when `body` is its inside (as body_dump
// writes it), parsed into `a`; null when f doesn't parse. The caller frees
// *list.
static Ast *first_body_statement(Arena *a, const char *body, Token_List **list) {
    String text = string_printf(a, "f :: () {\n    %s\n}\n", body);
    *list = src(string_cstr(a, text));
    Ast_File *file = parse((*list)->tokens, a, &(*list)->diag);
    if (file->procs.count != 1 || !file->procs[0]->body || !file->procs[0]->body->statements.count) return nullptr;
    return file->procs[0]->body->statements[0];
}

TEST(parses_switches) {
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "if x == { case 1; a(); case; b(); #through; case .FREE; }", &errors),
              "(block (switch (name x) (case (int 1) (block (call a))) (case _ (block (call b)) #through) "
              "(case (dot FREE) (block))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "if #complete m == { }", &errors), "(block (switch #complete (name m)))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "if (x) == { case 1; }", &errors), "(block (switch (name x) (case (int 1) (block))))");
    CHECK_STR(errors, "");
    // The == that ends the expression is never inside it: the switch is on
    // all of what's before it.
    CHECK_STR(body_dump(&a, "if a && b == { }", &errors), "(block (switch (binary && (name a) (name b))))");
    CHECK_STR(errors, "");
    // else if x == { is the switch as the one statement of the else's block.
    CHECK_STR(body_dump(&a, "if n == 1 { } else if n == { case 2; }", &errors),
              "(block (if (binary == (name n) (int 1)) (block) (block (switch (name n) (case (int 2) (block))))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "if x == { case 1; if y == { case 2; } case 3; }", &errors),
              "(block (switch (name x) (case (int 1) (block (switch (name y) (case (int 2) (block))))) "
              "(case (int 3) (block))))");
    CHECK_STR(errors, "");

    // The switch is at the 'if', its equals at the '==', each case at its
    // 'case', and each case's block at its 'case' too, ending at the
    // switch's '}', where the jump out of it is.
    Token_List *list;
    Ast *s = first_body_statement(&a, "if x == { case 1; a(); case; b(); #through; case .FREE; }", &list);
    CHECK(s && s->kind == AST_SWITCH);
    if (s && s->kind == AST_SWITCH) {
        Ast_Switch *sw = (Ast_Switch *)s;
        CHECK_EQ(sw->pos.line, 2);
        CHECK_EQ(sw->pos.col, 5);
        CHECK_EQ(sw->equals.line, 2);
        CHECK_EQ(sw->equals.col, 10);
        CHECK_EQ(sw->end.col, 61);
        CHECK(!sw->is_complete);
        CHECK_EQ(sw->cases.count, 3);
        const s32 case_cols[] = {15, 28, 49};
        for (s64 i = 0; i < sw->cases.count && i < 3; i++) {
            Ast_Case *k = sw->cases[i];
            CHECK(k->kind == AST_CASE);
            CHECK_EQ(k->pos.line, 2);
            CHECK_EQ(k->pos.col, case_cols[i]);
            CHECK_EQ(k->block->pos.col, case_cols[i]);
            CHECK_EQ(k->block->end.line, 2);
            CHECK_EQ(k->block->end.col, 61);
        }
        if (sw->cases.count == 3) {
            CHECK(!sw->cases[1]->value);
            CHECK_EQ(sw->cases[0]->through.line, 0);
            CHECK_EQ(sw->cases[1]->through.line, 2);
            CHECK_EQ(sw->cases[1]->through.col, 39);
        }
    }
    token_list_free(list);
    s = first_body_statement(&a, "if (x) == { case 1; }", &list);
    CHECK(s && s->kind == AST_SWITCH);
    if (s && s->kind == AST_SWITCH) {
        Ast_Switch *sw = (Ast_Switch *)s;
        CHECK_EQ(sw->value->start.col, 8);
        CHECK_EQ(sw->equals.col, 12);
    }
    token_list_free(list);
    s = first_body_statement(&a, "if #complete m == { }", &list);
    CHECK(s && s->kind == AST_SWITCH);
    if (s && s->kind == AST_SWITCH) {
        Ast_Switch *sw = (Ast_Switch *)s;
        CHECK(sw->is_complete);
        CHECK_EQ(sw->complete.col, 8);
        CHECK_EQ(sw->cases.count, 0);
    }
    token_list_free(list);
    // An else if's switch is wrapped in a block at that 'if', ending at the
    // switch's '}', where the if chain's jump out of the block is.
    s = first_body_statement(&a, "if n == 1 { } else if n == { case 2; }", &list);
    CHECK(s && s->kind == AST_IF);
    if (s && s->kind == AST_IF) {
        Ast *part = ((Ast_If *)s)->else_part;
        CHECK(part && part->kind == AST_BLOCK);
        if (part && part->kind == AST_BLOCK) {
            Ast_Block *block = (Ast_Block *)part;
            CHECK_EQ(block->pos.line, 2);
            CHECK_EQ(block->pos.col, 24);
            CHECK_EQ(block->end.line, 2);
            CHECK_EQ(block->end.col, 42);
            CHECK(block->statements.count == 1 && block->statements[0]->kind == AST_SWITCH);
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(the_equals_before_a_brace_ends_any_expression) {
    // A '{' starts no expression, so an '==' right before one is never a
    // comparison: it ends the expression, however deep, and only an if
    // reads it, as a switch. Each of these was an if, and stays one.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "if a == b { }", &errors), "(block (if (binary == (name a) (name b)) (block)))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "if (a == b) { }", &errors), "(block (if (binary == (name a) (name b)) (block)))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "if x == .{1, 2} { }", &errors),
              "(block (if (binary == (name x) (literal _ (int 1) (int 2))) (block)))");
    CHECK_STR(errors, "");
    // Anywhere else but where a statement starts
    // (body_recovery_gives_up_a_header_missing_its_keyword), the expression
    // ends there, and what was expected after it is found to be '=='.
    body_dump(&a, "x := a == { };", &errors);
    CHECK_STR(errors, "2:12: expected ';', found '=='\n");
    body_dump(&a, "if (x == { }", &errors);
    CHECK_STR(errors, "2:11: expected ')', found '=='\n");
    body_dump(&a, "while x == { }", &errors);
    CHECK_STR(errors, "2:13: expected '{', found '=='\n");
    // A name before it in a for was no iterator missing its ':'.
    body_dump(&a, "for n == { }", &errors);
    CHECK_STR(errors, "2:11: expected '..' or the loop's '{', found '=='\n");
    body_dump(&a, "for (n) == { }", &errors);
    CHECK_STR(errors, "2:13: expected '..' or the loop's '{', found '=='\n");
    arena_free(&a);
}

TEST(switch_syntax_mistakes) {
    // As tests/errors/switch_syntax has them, each alone in a body.
    Arena a = arena_make();
    String errors;
    body_dump(&a, "case 1;", &errors);
    CHECK_STR(errors, "2:5: 'case' can only be right inside a switch's braces, as in if x == { case 1; a(); }\n");
    body_dump(&a, "if x == { a := 1; case 1; }", &errors);
    CHECK_STR(errors, "2:15: expected 'case', found identifier 'a'\n");
    body_dump(&a, "if x == { case 1; #through; x += 1; case 2; }", &errors);
    CHECK_STR(errors, "2:23: #through must be its case's last statement\n");
    body_dump(&a, "if x == { case 1; case 2; #through; }", &errors);
    CHECK_STR(errors, "2:31: #through can't end the last case: there's no case after it\n");
    body_dump(&a, "if x == { case 1; { #through; } case 2; }", &errors);
    CHECK_STR(errors, "2:25: #through can only end a switch's case, as in case 1; a(); #through;\n");
    body_dump(&a, "#through;", &errors);
    CHECK_STR(errors, "2:5: #through can only end a switch's case, as in case 1; a(); #through;\n");
    body_dump(&a, "if x == { case 1; } else { }", &errors);
    CHECK_STR(errors, "2:25: a switch takes no else; its 'case;' runs when no case does\n");
    body_dump(&a, "if x == { case 1; } else if y { }", &errors);
    CHECK_STR(errors, "2:25: a switch takes no else; its 'case;' runs when no case does\n");
    body_dump(&a, "if #complete x { }", &errors);
    CHECK_STR(errors, "2:8: #complete is for a switch, as in if #complete x == { ... }\n");
    body_dump(&a, "#if x == { case 1; }", &errors);
    CHECK_STR(errors, "2:11: expected '{', found '=='\n");
    body_dump(&a, "if x == { case 1 x += 1; }", &errors);
    CHECK_STR(errors, "2:22: expected ';', found identifier 'x'\n");
    // A #load before the first case is misplaced, as anywhere in a body.
    body_dump(&a, "if x == { #load \"x.rig\"; case 1; }", &errors);
    CHECK_STR(errors, "2:15: #load can only be at the top level\n");
    // After a signature, a switch's directives are where the body should
    // be, as a #run is there, never unknown directives (spec 2.7).
    parse_src(&a, "f :: () #through { }\n", &errors);
    CHECK_STR(errors, "1:9: expected '{', found directive\n");
    parse_src(&a, "f :: () -> int #complete { return 1; }\n", &errors);
    CHECK_STR(errors, "1:16: expected '{', found directive\n");
    parse_src(&a, "f :: () #c_call #through { }\n", &errors);
    CHECK_STR(errors, "1:17: expected '{', found directive\n");
    arena_free(&a);
}

TEST(a_switch_never_closed_ends_before_a_declaration) {
    // A procedure's declaration in column 1, or the end of the file, where
    // a 'case' or the switch's '}' should be (before the first case, in a
    // case's statements, or after a #through) means the braces were never
    // closed, as in a block: "expected '}'", the switch ends there with the
    // cases read, f kept, and the top level resumes there, main parsed as
    // its own.
    Arena a = arena_make();
    String errors;
    const char *insides[] = {"", "        case 1;\n", "        case 1; x += 1;\n", "        case 1; #through;\n"};
    const char *switches[] = {
        "(switch (name x))",
        "(switch (name x) (case (int 1) (block)))",
        "(switch (name x) (case (int 1) (block (assign += (name x) (int 1)))))",
        "(switch (name x) (case (int 1) (block) #through))",
    };
    for (s64 i = 0; i < 4; i++) {
        String f = string_printf(&a, "(proc f (params (x int)) (block %s))\n", switches[i]);
        String text = string_printf(&a, "f :: (x: int) {\n    if x == {\n%smain :: () {}\n", insides[i]);
        CHECK_STR(parse_src(&a, string_cstr(&a, text), &errors),
                  string_cstr(&a, string_printf(&a, STR_FMT "(proc main (params) (block))\n", STR_ARG(f))));
        CHECK_STR(errors, i == 0 ? "3:1: expected '}', found identifier 'main'\n"
                                 : "4:1: expected '}', found identifier 'main'\n");
        text = string_printf(&a, "f :: (x: int) {\n    if x == {\n%s", insides[i]);
        CHECK_STR(parse_src(&a, string_cstr(&a, text), &errors), string_cstr(&a, f));
        CHECK_STR(errors, i == 0 ? "3:1: expected '}', found end of file\n" : "4:1: expected '}', found end of file\n");
    }
    // A case's statements end before the run of column-1 declarations right
    // before main, which the top level reads again: the switch ends there
    // too, that case its last, with no "expected 'case'" at the run.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case 1;\n        x += 1;\ncounter : int;\nmain :: () {}\n",
                        &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (int 1) (block (assign += (name x) (int 1)))))))\n"
              "(var counter int)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "5:1: expected '}', found identifier 'counter'\n");
    arena_free(&a);
}

TEST(switches_nest_up_to_a_thousand_levels) {
    // A switch's braces are one level of the blocks' limit (spec 6.14),
    // each case's block inside it, as an if's is: with 999 switches inside
    // the body, blocks nest 1000 deep, and build; one more is one message,
    // at the '{' of the 1001st level.
    Arena a = arena_make();
    CHECK(builds(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "if y == { case 1;", 999, "y = 2;", " }", "\n}\n")));
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    y := 1;\n", "if y == { case 1;", 1000, "y = 2;", " }",
                                             "\n}\n")),
              "3:16992: blocks are nested too deeply (more than 1000 levels)\n");
    arena_free(&a);
}

// Issue #224: tagged unions (spec 3.20).

TEST(parses_tagged_unions) {
    // `union #tagged`, then the tag's type's name if any, then the members
    // as a union's. The dump writes the tag's type after the name, _ for
    // none, as an enum's integer type.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "Shape :: union #tagged { circle: Circle; rect: Rect; empty: void; }\n"
                        "Big :: union #tagged u32 { a: int; }\n"
                        "main :: () { }\n",
                        &errors),
              "(union #tagged Shape _ (circle Circle) (rect Rect) (empty void))\n"
              "(union #tagged Big u32 (a int))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    // A tagged union is a struct with is_tagged, not is_union; its tag's
    // type is a name, at the name.
    Token_List *list = src("Shape :: union #tagged { a: int; }\nBig :: union #tagged u32 { a: int; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->globals.count, 2);
    if (file->globals.count == 2) {
        Ast_Struct *shape = (Ast_Struct *)file->globals[0];
        CHECK(shape->is_tagged && !shape->is_union);
        CHECK(!shape->tag_expr);
        Ast_Struct *big = (Ast_Struct *)file->globals[1];
        CHECK(big->is_tagged && !big->is_union);
        CHECK(big->tag_expr && big->tag_expr->kind == AST_TYPE_NAME);
        if (big->tag_expr) {
            CHECK_STR(big->tag_expr->name, "u32");
            CHECK_EQ(big->tag_expr->pos.line, 2);
            CHECK_EQ(big->tag_expr->pos.col, 22);
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(tagged_union_declaration_mistakes) {
    // Each alone: #tagged after struct, an anonymous member inside a tagged
    // union, a tagged union as an anonymous member, no members, something
    // but a name or '{' after #tagged, a tagged union in a body, and
    // #tagged after a signature, where the '{' goes.
    Arena a = arena_make();
    String errors;
    parse_src(&a, "S :: struct #tagged { a: int; }\n", &errors);
    CHECK_STR(errors, "1:13: #tagged is for a union, as in Shape :: union #tagged { ... }\n");
    parse_src(&a, "U :: union #tagged { struct { a: int; }; }\n", &errors);
    CHECK_STR(errors, "1:22: a tagged union's member needs a name, as in circle: Circle;\n");
    parse_src(&a, "S :: struct { union #tagged { a: int; }; }\n", &errors);
    CHECK_STR(errors,
              "1:21: a tagged union can't be an anonymous member; declare it, as in Shape :: union #tagged { ... }\n");
    parse_src(&a, "U :: union #tagged {}\n", &errors);
    CHECK_STR(errors, "1:1: a tagged union needs at least one member\n");
    parse_src(&a, "U :: union #tagged *u8 { a: int; }\n", &errors);
    CHECK_STR(errors, "1:20: expected '{', found '*'\n");
    parse_src(&a, "main :: () {\n    U :: union #tagged { a: int; }\n}\n", &errors);
    CHECK_STR(errors, "2:5: unions can only be declared at the top level, for now\n");
    parse_src(&a, "f :: () #tagged { }\n", &errors);
    CHECK_STR(errors, "1:9: expected '{', found directive\n");
    // Inside a tagged union, a union's words, as a union's own members.
    parse_src(&a, "U :: union #tagged { 5; }\n", &errors);
    CHECK_STR(errors, "1:22: expected a member's name, found integer literal\n");
    parse_src(&a, "U :: union #tagged { #if X { a: int; } }\n", &errors);
    CHECK_STR(errors, "1:22: #if can't be among a union's members, for now\n");
    // struct #tagged as an anonymous member is #tagged after struct.
    parse_src(&a, "U :: union { struct #tagged { a: int; }; }\n", &errors);
    CHECK_STR(errors, "1:21: #tagged is for a union, as in Shape :: union #tagged { ... }\n");
    // Where a value goes, #tagged is any directive that isn't one.
    parse_src(&a, "main :: () { x := #tagged; }\n", &errors);
    CHECK_STR(errors, "1:19: expected an expression, found directive\n");
    arena_free(&a);
}

// Issue #225: using (spec 3.21).

TEST(parses_using_fields) {
    // 'using' before a field's name, in a struct's braces or an anonymous
    // member's, its type a struct or a pointer to one (the checker's to
    // say). The dump writes it first.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "Player :: struct { name: string; using entity: Entity; health: int; }\n"
                        "E :: struct { union { using k: Key; m: int; }; using p: *Node; }\n"
                        "main :: () { }\n",
                        &errors),
              "(struct Player (name string) (using entity Entity) (health int))\n"
              "(struct E (union (using k Key) (m int)) (using p (ptr Node)))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "");
    // The field is at its name, as any field, and says it's a using one.
    Token_List *list = src("Player :: struct { name: string; using entity: Entity; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->globals.count, 1);
    Ast_Struct *player = file->globals.count == 1 ? (Ast_Struct *)file->globals[0] : nullptr;
    CHECK(player && player->kind == AST_STRUCT);
    if (player && player->kind == AST_STRUCT && player->fields.count == 2) {
        CHECK(!player->fields[0]->is_using);
        CHECK(player->fields[1]->is_using);
        CHECK_STR(player->fields[1]->name, "entity");
        CHECK_EQ(player->fields[1]->pos.col, 40);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(using_mistakes) {
    // Each alone: a tagged union's member, an anonymous member, a statement
    // in a body, a top-level declaration and a procedure type's parameter.
    Arena a = arena_make();
    String errors;
    parse_src(&a, "S :: union #tagged { using a: A; }\n", &errors);
    CHECK_STR(errors, "1:22: a tagged union's member can't be 'using': its members are read in a switch\n");
    parse_src(&a, "S :: struct { using union { a: int; }; }\n", &errors);
    CHECK_STR(errors, "1:21: expected a field's name, found 'union'\n");
    parse_src(&a, "main :: () {\n    using e;\n}\n", &errors);
    CHECK_STR(errors, "2:5: 'using' is for a field or a parameter, as in using entity: Entity;\n");
    parse_src(&a, "using Foo;\n", &errors);
    CHECK_STR(errors, "1:1: 'using' is for a field or a parameter, as in using entity: Entity;\n");
    parse_src(&a, "f : (using e: *E) -> int;\n", &errors);
    CHECK_STR(errors, "1:6: expected a type, found 'using'\n");
    arena_free(&a);
}

TEST(parses_using_parameters) {
    // 'using' before a parameter's name, a value's or a pointer's; the dump
    // writes it first. A '(' followed by 'using' after '::' begins a
    // parameter list, so each is a procedure, not a constant.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "move :: (using e: *Entity, dx: float) { }\n"
                        "show :: (using e: Entity) { }\n",
                        &errors),
              "(proc move (params (using e (ptr Entity)) (dx float)) (block))\n"
              "(proc show (params (using e Entity)) (block))\n");
    CHECK_STR(errors, "");
    // The parameter is at its name, as any parameter, and says it's a
    // using one; the other isn't.
    Token_List *list = src("move :: (using e: *Entity, dx: float) { }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1 && file->procs[0]->params.count == 2) {
        Ast_Param *e = file->procs[0]->params[0];
        CHECK(e->is_using);
        CHECK_STR(e->name, "e");
        CHECK_EQ(e->pos.col, 16);
        CHECK(!file->procs[0]->params[1]->is_using);
    }
    token_list_free(list);
    arena_free(&a);
}

// Issue #226: types where a value goes (spec 5.20).

// parse_src for text the lexer refuses part of, which src won't take: the
// dump, and the lexer's and the parser's messages through *errors.
static String lex_and_parse(Arena *a, const char *text, String *errors) {
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("test.rig"), str(text));
    Array<Token> tokens = lex(&d, file, a);
    String dump = ast_dump(a, parse(tokens, a, &d));
    *errors = messages(a, &d);
    array_free(&tokens);
    diag_free(&d);
    return dump;
}

// The messages of lexing and parsing `body`, as body_dump places it, for a
// body the lexer refuses part of (lex_and_parse).
static String lex_and_parse_messages(Arena *a, const char *body) {
    String errors = {};
    lex_and_parse(a, string_cstr(a, string_printf(a, "f :: () {\n    %s\n}\n", body)), &errors);
    return errors;
}

TEST(parses_types_where_values_go) {
    // A '[' starting an expression begins a type, [N]T, []T or [..]T, and
    // #type any type, a procedure type's too: each an Ast_Type_Value,
    // dumped (type T). A name and *X parse as a name and an address, the
    // checker saying whether they name a type.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "b := []int == [..]int;", &errors),
              "(block (var b _ (binary == (type (view int)) (type (resizable int)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "c := [3]Vec2 != #type (int) -> int;", &errors),
              "(block (var c _ (binary != (type (array (int 3) Vec2)) "
              "(type (proc-type (params int) (returns int))))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "d := *Vec2 == *Vec2;", &errors),
              "(block (var d _ (binary == (unary * (name Vec2)) (unary * (name Vec2)))))");
    CHECK_STR(errors, "");
    // No literal follows a type value: only a name is a literal's type.
    body_dump(&a, "e := []int.{1};", &errors);
    CHECK_STR(errors, "2:16: expected a field's name, found '{'\n");
    // An array literal written as C writes one, not .[1, 2, 3] or
    // int.[1, 2, 3] (spec 5.17), is refused at its '[': a ',' in its
    // brackets, or a ']' with no type after it.
    body_dump(&a, "x := [1, 2, 3];", &errors);
    CHECK_STR(errors, "2:10: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    body_dump(&a, "x := [];", &errors);
    CHECK_STR(errors, "2:10: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    body_dump(&a, "x := [1];", &errors);
    CHECK_STR(errors, "2:10: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    body_dump(&a, "x := f([1, 2]);", &errors);
    CHECK_STR(errors, "2:12: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    body_dump(&a, "x := .[[1, 2], [3]];", &errors);
    CHECK_STR(errors, "2:12: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    // The brackets a '[' opens inside close again: f(1)'s ')' and a[0]'s
    // ']' are not the literal's own.
    body_dump(&a, "x := [f(1)];", &errors);
    CHECK_STR(errors, "2:10: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    body_dump(&a, "x := [a[0], 1];", &errors);
    CHECK_STR(errors, "2:10: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    // A ',' nested in the count, in '( )', '[ ]' or '{ }', is no literal's,
    // and a type after the ']' makes it a type, whichever token starts it: a
    // name, '*', '[', '(' or '$'.
    body_dump(&a, "x := [f(1, 2)]int == [g(.[1, 2])]u8;", &errors);
    CHECK_STR(errors, "");
    body_dump(&a, "x := [Vec2.{1, 2}.x]int == [.{1, 2}.n]u8;", &errors);
    CHECK_STR(errors, "");
    body_dump(&a, "x := [.[1, 2].count]int == [.[1, 2][0]]u8;", &errors);
    CHECK_STR(errors, "");
    body_dump(&a, "x := [Vec2.{1}.x, 2];", &errors);
    CHECK_STR(errors, "2:10: an array literal starts with '.', as in .[1, 2, 3] or int.[1, 2, 3]\n");
    body_dump(&a, "x := []*u8 == [2][3]int;", &errors);
    CHECK_STR(errors, "");
    body_dump(&a, "x := [3](int) -> int == [3](int) -> int;", &errors);
    CHECK_STR(errors, "");
    // So is a '[' whose look-ahead meets a ';', the end, or a ')' or '}' it
    // didn't open before its ']'.
    body_dump(&a, "x := [1;", &errors);
    CHECK_STR(errors, "2:12: expected ']', found ';'\n");
    parse_src(&a, "f :: () {\n    x := [1", &errors);
    CHECK_STR(errors, "2:12: expected ']', found end of file\n");
    parse_src(&a, "f :: () {\n    x := [(1", &errors);
    CHECK_STR(errors, "2:13: expected ')', found end of file\n");
    body_dump(&a, "x := [(1; y := 1), 2;", &errors);
    CHECK_STR(errors, "2:13: expected ')', found ';'\n");
    body_dump(&a, "x := [3; ];", &errors);
    CHECK_STR(errors, "2:12: expected ']', found ';'\n");
    body_dump(&a, "x := [1; y := 1, 2];", &errors);
    CHECK_STR(errors, "2:12: expected ']', found ';'\n");
    body_dump(&a, "x := f([1), 2);", &errors);
    CHECK_STR(errors, "2:14: expected ']', found ')'\n");
    // A '}' typed for ']' closes the literal's '{', and the second '}',
    // followed by a ';', which no block's '}' is, is the statement's too, not
    // the body's.
    body_dump(&a, "x := .{[1}, 2};", &errors);
    CHECK_STR(errors, "2:14: expected ']', found '}'\n");
    // A token the lexer refused, between the '[' and its ']' or after the
    // ']', was its to report, and the type's parse says nothing more about
    // it.
    CHECK_STR(lex_and_parse_messages(&a, "x := [] @int;"), "2:13: unexpected character '@'\n");
    CHECK_STR(lex_and_parse_messages(&a, "x := [1 @ 2];"), "2:13: unexpected character '@'\n");
    CHECK_STR(lex_and_parse_messages(&a, "x := [@];"), "2:11: unexpected character '@'\n");
    // [..], a ']' with '$' after it, and a '[' where a type goes are always
    // a type's, with the type's own messages.
    body_dump(&a, "x := [..];", &errors);
    CHECK_STR(errors, "2:14: expected a type, found ';'\n");
    body_dump(&a, "x := []$T;", &errors);
    CHECK_STR(errors, "2:12: '$' declares a type parameter only in a procedure's parameter, as in "
                      "max :: (a: $T, b: T) -> T\n");
    body_dump(&a, "x := #type [1, 2];", &errors);
    CHECK_STR(errors, "2:18: expected ']', found ','\n");
    body_dump(&a, "x : [1, 2]int;", &errors);
    CHECK_STR(errors, "2:11: expected ']', found ','\n");
    // The node is at its '[' or its '#type'.
    Token_List *list = src("f :: () { x := []int; y := #type *u8; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    Ast *x = ((Ast_Var *)file->procs[0]->body->statements[0])->value;
    Ast *y = ((Ast_Var *)file->procs[0]->body->statements[1])->value;
    CHECK_EQ(x->kind, AST_TYPE_VALUE);
    CHECK_EQ(x->pos.col, 16);
    CHECK_EQ(y->kind, AST_TYPE_VALUE);
    CHECK_EQ(y->pos.col, 28);
    token_list_free(list);
    // After a signature, where the body goes, #type is no unknown
    // directive: the '{' is what's missing, as for a #caller_location.
    parse_src(&a, "f :: () #type int { }\n", &errors);
    CHECK_STR(errors, "1:9: expected '{', found directive\n");
    arena_free(&a);
}

// Issue #226: generic procedures (spec 7.11).

TEST(parses_type_parameters) {
    // $T in a parameter's type declares T, at any depth in it, a procedure
    // type's parameters included: a type name marked so, dumped $T, which
    // makes the procedure generic. Its other uses are plain names.
    Arena a = arena_make();
    Token_List *list = src("max :: (a: $T, b: T) -> T { return a; }\n"
                           "first :: (items: []$T, f: ($T) -> T) { }\n"
                           "main :: () { }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file),
              "(proc max (params (a $T) (b T)) (returns T) (block (return (name a))))\n"
              "(proc first (params (items (view $T)) (f (proc-type (params $T) (returns T)))) (block))\n"
              "(proc main (params) (block))\n");
    CHECK(file->procs[0]->is_generic);
    CHECK(file->procs[1]->is_generic);
    CHECK(!file->procs[2]->is_generic);
    // The declaring name is at its '$'.
    Ast_Type *declares = file->procs[0]->params[0]->type_expr;
    CHECK(declares->declares);
    CHECK_EQ(declares->pos.col, 12);
    CHECK(!file->procs[0]->params[1]->type_expr->declares);
    token_list_free(list);
    arena_free(&a);
}

TEST(dollar_mistakes) {
    // Only a procedure declaration's parameter's type declares a type
    // parameter: a '$' in any other type, an instance's argument in one
    // too, is refused at it, and a '$' where an expression starts is none.
    Arena a = arena_make();
    String errors;
    const char *refused =
        "'$' declares a type parameter only in a procedure's parameter, as in max :: (a: $T, b: T) -> T";
    struct Case {
        const char *text;
        s32 col;
    };
    const Case cases[] = {
        {"f :: () -> $T { }\n", 12},
        {"S :: struct { x: $T; }\n", 18},
        {"main :: () { x: $T; }\n", 17},
        {"main :: () { n := size_of($T); }\n", 27},
        {"p : ($T) -> int;\n", 6},
        {"g :: (a: [size_of($T)]int) { }\n", 19},
        {"f :: (a: $T, b: int = size_of($T)) { }\n", 31},
        {"main :: () { x := cast($T) 1; }\n", 24},
        {"main :: () { x := type_info($T); }\n", 29},
        {"main :: () { x := #type $T; }\n", 25},
        {"main :: () { x: Map($K, int); }\n", 21},
        {"g: Map($K, int);\n", 8},
        {"S :: struct { m: *Ring(int, $N); }\n", 29},
    };
    for (const Case &k : cases) {
        parse_src(&a, k.text, &errors);
        CHECK_STR(errors, string_cstr(&a, string_printf(&a, "1:%d: %s\n", k.col, refused)));
    }
    parse_src(&a, "main :: () { x := $T; }\n", &errors);
    CHECK_STR(errors, "1:19: expected an expression, found '$'\n");
    arena_free(&a);
}

TEST(parses_baked_parameters) {
    // A '$' before a parameter's name bakes it (spec 7.11): a type, $T:
    // Type, or a constant, $N: int, dumped with its '$'. Either makes the
    // procedure generic, and '(' '$' after '::' begins a signature. A later
    // parameter's type may name N in an array's count.
    Arena a = arena_make();
    Token_List *list = src("get :: (w: *World, $T: Type) -> *T { return null; }\n"
                           "fill :: ($N: int, items: *[N]$T) { }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_STR(ast_dump(&a, file),
              "(proc get (params (w (ptr World)) ($T Type)) (returns (ptr T)) (block (return (null))))\n"
              "(proc fill (params ($N int) (items (ptr (array (name N) $T)))) (block))\n");
    CHECK_EQ(file->procs.count, 2);
    if (file->procs.count == 2) {
        CHECK(file->procs[0]->is_generic);
        CHECK(file->procs[1]->is_generic);
        Ast_Param *t = file->procs[0]->params[1];
        CHECK(t->is_baked);
        CHECK_EQ(t->dollar.col, 20);
        CHECK_EQ(t->pos.col, 21);
        CHECK(!file->procs[0]->params[0]->is_baked);
        CHECK(file->procs[1]->params[0]->is_baked);
    }
    token_list_free(list);
    arena_free(&a);
}

// Issue #227: type aliases (spec 3.22).

TEST(parses_type_aliases) {
    // Name :: Expression; stays a constant, which the checker makes an alias
    // when its value names a type. After '::', a '(' whose signature reaches
    // its ';' before any '{' or directive but #c_call is a procedure type's
    // alias: a constant whose value is that procedure type, (type
    // (proc-type ...)), at the top level and in a body.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "Ints :: []int;\n"
                        "Cb :: (code: int, name: string) -> bool;\n"
                        "Raw :: (int) -> int #c_call;\n"
                        "My_Int :: int;\n"
                        "f :: (a: int) -> int { return a; }\n"
                        "g :: (a: int) #foreign libc;\n"
                        "main :: () { L :: (a: int) -> int; }\n",
                        &errors),
              "(const Ints (type (view int)))\n"
              "(const Cb (type (proc-type (params int string) (returns bool))))\n"
              "(const Raw (type (proc-type (params int) (returns int) (c_call))))\n"
              "(const My_Int (name int))\n"
              "(proc f (params (a int)) (returns int) (block (return (name a))))\n"
              "(proc g (params (a int)) (foreign libc))\n"
              "(proc main (params) (block (const L (type (proc-type (params int) (returns int))))))\n");
    CHECK_STR(errors, "");
    // In column 1 inside a body, a procedure type's alias is the body's
    // constant, not a top-level procedure ending a body never closed.
    CHECK_STR(parse_src(&a, "main :: () {\nCb :: (a: int) -> int;\n}\n", &errors),
              "(proc main (params) (block (const Cb (type (proc-type (params int) (returns int))))))\n");
    CHECK_STR(errors, "");
    // Nor is one in a column-1 #if's branch inside a body: the #if is the
    // body's statement, its branch holding the constant.
    CHECK_STR(parse_src(&a, "main :: () {\n    x := 1;\n#if true { Cb :: (a: int) -> int; }\n}\n", &errors),
              "(proc main (params) (block (var x _ (int 1)) (#if (bool true) (block (const Cb (type (proc-type "
              "(params int) (returns int))))))))\n");
    CHECK_STR(errors, "");
    // After the ')', a directive or a '{' inside brackets or parentheses,
    // an array's count's, is the signature's, not one that ends the look.
    CHECK_STR(parse_src(&a, "Cb :: () -> [#run n()]u8;\nCc :: () -> [(S.{n = 2}).n]u8;\n", &errors),
              "(const Cb (type (proc-type (params) (returns (array (run (call n)) u8)))))\n"
              "(const Cc (type (proc-type (params) (returns (array (member (literal S (n (int 2))) n) u8)))))\n");
    CHECK_STR(errors, "");
    arena_free(&a);
}

TEST(alias_syntax_mistakes) {
    // A procedure type's alias is read as a procedure type, with its
    // messages: no default values, and no '$', which only a procedure's
    // parameter has.
    Arena a = arena_make();
    String errors;
    parse_src(&a, "Bad :: (a: int = 1) -> int;\n", &errors);
    CHECK_STR(errors, "1:16: a procedure type can't have default values\n");
    parse_src(&a, "Gen :: (a: $T) -> T;\n", &errors);
    CHECK_STR(errors, "1:12: '$' declares a type parameter only in a procedure's parameter, as in "
                      "max :: (a: $T, b: T) -> T\n");
    // The look for the ';' stops at the next declaration, an identifier
    // starting a line, then '::': a procedure whose body is missing keeps
    // being one, said where its '{' should be, whatever ends the next
    // declaration; a '(' not closed before it is no alias either, even
    // when a ')' after it closes it, so a default value there is no
    // procedure type's: the procedure's own messages.
    parse_src(&a, "f :: () -> int\nN :: 5;\nmain :: () {}\n", &errors);
    CHECK_STR(errors, "2:1: expected '{', found identifier 'N'\n");
    parse_src(&a, "f :: () -> int\ng :: () {}\n", &errors);
    CHECK_STR(errors, "2:1: expected '{', found identifier 'g'\n");
    parse_src(&a, "f :: (a: int\nN :: 5;\n", &errors);
    CHECK_STR(errors, "2:1: expected ')', found identifier 'N'\n");
    parse_src(&a, "f :: (a: int = 1\nN :: 5);\n", &errors);
    CHECK_STR(errors, "2:1: expected ')', found identifier 'N'\n2:7: expected ';', found ')'\n");
    arena_free(&a);
}

// Issue #227: generic structs (spec 3.23).

TEST(parses_generic_structs) {
    // A struct with parameters in parentheses after its keyword is generic:
    // each NAME: Type, dumped as a parameter is, (params (K Type) ...). A
    // name followed by '(' where a type is written is an instance of one,
    // (instance Map ...), each argument a type when it is written as only a
    // type can be, or as a name, with or without its own arguments, before
    // a ',' or the ')', and an expression otherwise: 4 + 1, a name with an
    // operator after it, N + 1, Mode.B. A '[' starts a type, []int, [4]u8.
    // size_of(...) and type_info(...) are expressions there, as everywhere,
    // and so is #type. An empty '()' gives no arguments, for the checker to
    // count. A field may hold an instance of its own struct, behind a
    // pointer.
    Arena a = arena_make();
    Token_List *list = src("Map :: struct (K: Type, V: Type) { keys: [..]K; values: [..]V; }\n"
                           "Ring :: struct (T: Type, N: int) { items: [N]T; next: *Ring(T, N); }\n"
                           "m: Map(string, Map(int, *u8));\n"
                           "r: Ring(int, 4 + 1);\n"
                           "Vec2 :: struct { x: float; }\n"
                           "p: Pad(size_of(u8), type_info(u8), #type (int) -> int);\n"
                           "q: Ring(int, N + 1);\n"
                           "t: Tag(Mode.B);\n"
                           "b: Box([]int, [4]u8);\n"
                           "e: Map();\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(struct Map (params (K Type) (V Type)) (keys (resizable K)) (values (resizable V)))\n"
              "(struct Ring (params (T Type) (N int)) (items (array (name N) T)) (next (ptr (instance Ring T N))))\n"
              "(var m (instance Map string (instance Map int (ptr u8))))\n"
              "(var r (instance Ring int (binary + (int 4) (int 1))))\n"
              "(struct Vec2 (x float))\n"
              "(var p (instance Pad (size_of u8) (type_info u8) (type (proc-type (params int) (returns int)))))\n"
              "(var q (instance Ring int (binary + (name N) (int 1))))\n"
              "(var t (instance Tag (member (name Mode) B)))\n"
              "(var b (instance Box (view int) (array (int 4) u8)))\n"
              "(var e (instance Map))\n");
    CHECK_EQ(file->globals.count, 10);
    if (file->globals.count == 10) {
        CHECK(((Ast_Struct *)file->globals[0])->is_generic);
        CHECK(((Ast_Struct *)file->globals[1])->is_generic);
        CHECK(!((Ast_Struct *)file->globals[4])->is_generic);
        Ast_Type *p = ((Ast_Var *)file->globals[5])->type_expr;
        CHECK_EQ(p->args.count, 3);
        if (p->args.count == 3) {
            CHECK_EQ(p->args[0]->kind, AST_SIZE_OF);
            CHECK_EQ(p->args[1]->kind, AST_TYPE_INFO);
            CHECK_EQ(p->args[2]->kind, AST_TYPE_VALUE);
        }
        // An instance is at its name; its arguments are each a written type
        // or an expression, as read.
        Ast_Type *m = ((Ast_Var *)file->globals[2])->type_expr;
        CHECK_EQ(m->kind, AST_TYPE_INSTANCE);
        CHECK_EQ(m->pos.col, 4);
        CHECK_EQ(m->args.count, 2);
        if (m->args.count == 2) {
            CHECK_EQ(m->args[0]->kind, AST_TYPE_NAME);
            CHECK_EQ(m->args[1]->kind, AST_TYPE_INSTANCE);
        }
        // Its '(' is a level, as a procedure type's is: a field's
        // *Ring(T, N) reaches 2.
        Ast_Struct *ring = (Ast_Struct *)file->globals[1];
        CHECK_EQ(ring->fields.count, 2);
        if (ring->fields.count == 2) CHECK_EQ(ring->fields[1]->type_expr->levels, 2);
        Ast_Type *r = ((Ast_Var *)file->globals[3])->type_expr;
        CHECK_EQ(r->args.count, 2);
        if (r->args.count == 2) CHECK_EQ(r->args[1]->kind, AST_BINARY);
        Ast_Type *q = ((Ast_Var *)file->globals[6])->type_expr;
        CHECK_EQ(q->args.count, 2);
        if (q->args.count == 2) CHECK_EQ(q->args[1]->kind, AST_BINARY);
        Ast_Type *t = ((Ast_Var *)file->globals[7])->type_expr;
        CHECK_EQ(t->args.count, 1);
        if (t->args.count == 1) CHECK_EQ(t->args[0]->kind, AST_MEMBER);
        Ast_Type *b = ((Ast_Var *)file->globals[8])->type_expr;
        CHECK_EQ(b->args.count, 2);
        if (b->args.count == 2) {
            CHECK_EQ(b->args[0]->kind, AST_TYPE_VIEW);
            CHECK_EQ(b->args[1]->kind, AST_TYPE_ARRAY);
        }
        CHECK_EQ(((Ast_Var *)file->globals[9])->type_expr->args.count, 0);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(instances_nest_at_most_max_depth) {
    // An instance's '(' is a level, as '*' and '[' are: 1000 instances
    // nested in each other's arguments parse; 1001 is one message, at the
    // name one too many, and no crash.
    Arena a = arena_make();
    String errors = {};
    parse_src(&a, nested_source(&a, "x: ", "W(", MAX_DEPTH, "int", ")", ";\n"), &errors);
    CHECK_STR(errors, "");
    parse_src(&a, nested_source(&a, "x: ", "W(", MAX_DEPTH + 1, "int", ")", ";\n"), &errors);
    CHECK_STR(errors, types_too_deep(&a, 1, 4 + 2 * MAX_DEPTH));
    // A module's instance, J.W(...) (spec 2.14), is a level too, the one too
    // many said at its qualifier, where the type starts.
    parse_src(&a, nested_source(&a, "x: ", "J.W(", MAX_DEPTH, "int", ")", ";\n"), &errors);
    CHECK_STR(errors, "");
    parse_src(&a, nested_source(&a, "x: ", "J.W(", MAX_DEPTH + 1, "int", ")", ";\n"), &errors);
    CHECK_STR(errors, types_too_deep(&a, 1, 4 + 4 * MAX_DEPTH));
    arena_free(&a);
}

TEST(struct_parameter_mistakes) {
    // A struct's parameters are all given by each instance: no '$', no
    // 'using', no '..', no default value, for now, and no empty '()'. A
    // union takes none, for now, nor a tagged one. Each gives the
    // declaration up, at the token that breaks the rule.
    Arena a = arena_make();
    String errors;
    struct Case {
        const char *text;
        const char *message;
    };
    const Case cases[] = {
        {"S :: struct ($T: Type) { }\n",
         "1:14: a struct's parameters take no '$': each instance gives them all, as in Map :: struct (K: Type, V: "
         "Type)\n"},
        {"S :: struct (using T: Type) { }\n", "1:14: a struct's parameter can't be 'using'\n"},
        {"S :: struct (T: ..Type) { }\n", "1:17: a struct's parameter can't be '..'\n"},
        {"S :: struct (T: Type = int) { }\n", "1:22: a struct's parameter can't have a default value, for now\n"},
        {"S :: struct () { }\n",
         "1:13: a struct with no parameters has no '()', as in Vec2 :: struct { x: float; }\n"},
        {"U :: union (T: Type) { a: T; }\n", "1:12: a union can't take parameters, for now\n"},
        {"U :: union #tagged (T: Type) { a: T; }\n", "1:20: a union can't take parameters, for now\n"},
    };
    for (const Case &k : cases) {
        parse_src(&a, k.text, &errors);
        CHECK_STR(errors, k.message);
    }
    arena_free(&a);
}

TEST(parses_instance_literals) {
    // A name with arguments directly before a literal's '.' is an
    // instance's, the literal's type: an AST_TYPE_INSTANCE at the name,
    // whose arguments are the call's expressions as they are, a type's
    // name a name, for the checker to read as types or constants. An
    // array literal's elements may be of one. A type is never in
    // parentheses, so neither is an instance's name, and a name reached
    // through a member is no type's.
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "p := Pair(string, int).{\"a\", 1};", &errors),
              "(block (var p _ (literal (instance Pair (name string) (name int)) (string \"a\") (int 1))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "q := Pair(u8, u8).[.{1, 2}];", &errors),
              "(block (var q _ (literal-array (instance Pair (name u8) (name u8)) (literal _ (int 1) (int 2)))))");
    CHECK_STR(errors, "");
    CHECK_STR(body_dump(&a, "r := Ring(int, N + 1).{};", &errors),
              "(block (var r _ (literal (instance Ring (name int) (binary + (name N) (int 1))))))");
    CHECK_STR(errors, "");
    // The instance is at its name, and ends at the call's ')'.
    Token_List *list = src("f :: () {\n    p := Pair(string, int).{};\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    Ast_Var *p = (Ast_Var *)file->procs[0]->body->statements[0];
    Ast_Literal *literal = (Ast_Literal *)p->value;
    CHECK_EQ(literal->kind, AST_LITERAL);
    CHECK_EQ(literal->type_expr->kind, AST_TYPE_INSTANCE);
    CHECK_EQ(literal->type_expr->pos.col, 10);
    CHECK_EQ(literal->type_expr->end.col, 26);
    CHECK_EQ(literal->start.col, 10);
    token_list_free(list);
    body_dump(&a, "r := (Pair)(u8, u8).{};", &errors);
    CHECK_STR(errors, "2:25: expected a field's name, found '{'\n");
    // a.Pair(u8, u8) is a module's instance (qualified_types), but a
    // member of a member is none.
    body_dump(&a, "r := a.b.Pair(u8, u8).{};", &errors);
    CHECK_STR(errors, "2:27: expected a field's name, found '{'\n");
    body_dump(&a, "r := (Pair(u8, u8)).{};", &errors);
    CHECK_STR(errors, "2:25: expected a field's name, found '{'\n");
    // Only the call just read is the type: an index or a member after it
    // makes something else, which is no type's name.
    body_dump(&a, "r := Pair(u8, u8)[0].{};", &errors);
    CHECK_STR(errors, "2:26: expected a field's name, found '{'\n");
    body_dump(&a, "r := Pair(u8, u8).x.{};", &errors);
    CHECK_STR(errors, "2:25: expected a field's name, found '{'\n");
    // The literal is a level above its type's arguments as well as its
    // values: an instance literal whose argument is a chain of 600 + is
    // 602 levels high, so as the left of another such chain, in another
    // instance's literal, it's too deep, though each chain fits alone.
    const char *inner = nested_source(&a, "Box(y", " + y", 600, "", "", ").{}");
    const char *chain = nested_source(&a, "", " + y", 600, "", "", "");
    CHECK_STR(check_source(&a, nested_source(&a, "main :: () {\n    y := 1;\n    x := Box(", inner, 1, chain, "",
                                             ").{};\n}\nBox :: struct (N: int) { }\n")),
              TOO_DEEP);
    // So is a module's instance's, J.Box(...).{} (qualified_types): its
    // member, J.Box, is no level of the literal's, which is as high as an
    // instance's of a name, a level above the call's '(' and its arguments.
    const char *qualified = nested_source(&a, "J.Box(y", " + y", 600, "", "", ").{}");
    parse_src(&a,
              nested_source(&a, "main :: () {\n    y := 1;\n    x := J.Box(", qualified, 1, chain, "", ").{};\n}\n"),
              &errors);
    CHECK_STR(errors, TOO_DEEP);
    list = src("x := J.Box(1).{};\ny := Box(1).{};\nz := J.Box(N + 1).{};\nw := Box(N + 1).{};\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_EQ(file->globals.count, 4);
    if (file->globals.count == 4) {
        CHECK_EQ(((Ast_Var *)file->globals[0])->levels, 2);
        CHECK_EQ(((Ast_Var *)file->globals[1])->levels, 2);
        CHECK_EQ(((Ast_Var *)file->globals[2])->levels, 3);
        CHECK_EQ(((Ast_Var *)file->globals[3])->levels, 3);
    }
    token_list_free(list);
    arena_free(&a);
}

// Issue #228: #modify (spec 7.12).

TEST(parses_modify) {
    // A generic's #modify block comes after its signature's directives,
    // before its body, or after a generic struct's parameters, before its
    // fields: a procedure of its own named #modify, at the directive, with
    // no parameters, whose results are bool and string, dumped (modify
    // BLOCK).
    Arena a = arena_make();
    Token_List *list = src("widen :: (v: $T) -> T #no_abc #modify { return true; } { return v; }\n"
                           "Box :: struct (T: Type) #modify { return T != u8, \"no bytes\"; } { v: T; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(proc widen (params (v $T)) (returns T) (no_abc) (modify (block (return (bool true)))) "
              "(block (return (name v))))\n"
              "(struct Box (params (T Type)) (modify (block (return (binary != (name T) (name u8)) "
              "(string \"no bytes\")))) (v T))\n");
    CHECK_EQ(file->procs.count, 1);
    CHECK_EQ(file->globals.count, 1);
    if (file->procs.count == 1 && file->globals.count == 1) {
        Ast_Modify *modify = file->procs[0]->modify;
        CHECK(modify != nullptr);
        if (modify) {
            CHECK_EQ(modify->pos.line, 1);
            CHECK_EQ(modify->pos.col, 31);
            Ast_Proc *proc = modify->proc;
            CHECK_STR(proc->name, "#modify");
            CHECK_EQ(proc->pos.col, 31);
            CHECK_EQ(proc->params.count, 0);
            CHECK(proc->modify_of == modify);
            CHECK(proc->body && proc->body->proc == proc);
            CHECK_EQ(proc->results.count, 2);
            if (proc->results.count == 2) {
                CHECK_STR(proc->results[0]->name, "bool");
                CHECK_STR(proc->results[1]->name, "string");
            }
        }
        Ast_Struct *box = (Ast_Struct *)file->globals[0];
        CHECK(box->modify != nullptr);
        if (box->modify) {
            CHECK_EQ(box->modify->pos.line, 2);
            CHECK_EQ(box->modify->pos.col, 25);
            CHECK_STR(box->modify->proc->name, "#modify");
            CHECK(box->modify->proc->modify_of == box->modify);
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(modify_syntax_mistakes) {
    // #modify is a generic's: after a signature that declares no '$', after
    // a struct with no parameters, or after a union, it's refused at the
    // directive. Written twice, the second is said; any other directive
    // after the block is where the body's '{' goes, but for a #load or an
    // #import, which can only be at the top level. Each gives the
    // declaration up.
    Arena a = arena_make();
    String errors;
    const char *not_generic =
        "#modify is for a generic procedure or struct, as in sum :: (values: []$T) -> T #modify { ... } { ... }";
    struct Case {
        const char *text;
        const char *message;
        s32 col;
    };
    const Case cases[] = {
        {"f :: (a: int) #modify { return true; } { }\n", not_generic, 15},
        {"S :: struct #modify { return true; } { a: int; }\n", not_generic, 13},
        {"U :: union #modify { return true; } { a: int; }\n", not_generic, 12},
        {"V :: union #tagged #modify { return true; } { a: int; }\n", not_generic, 20},
        {"g :: (a: $T) #modify { return true; } #modify { return true; } { }\n", "'#modify' is written twice", 39},
        {"B :: struct (T: Type) #modify { return true; } #modify { return true; } { a: T; }\n",
         "'#modify' is written twice", 48},
        {"h :: (a: $T) #modify { return true; } #no_abc { }\n", "expected '{', found directive", 39},
        {"S :: struct (T: Type) #modify { return true; } #no_abc { v: T; }\n", "expected '{', found directive", 48},
        {"g :: (a: $T) #modify { return true; } #load \"x.rig\";\n", "#load can only be at the top level", 39},
        {"B :: struct (T: Type) #modify { return true; } #import \"Basic\";\n", "#import can only be at the top level",
         48},
    };
    for (const Case &k : cases) {
        parse_src(&a, k.text, &errors);
        CHECK_STR(errors, string_cstr(&a, string_printf(&a, "1:%d: %s\n", k.col, k.message)));
    }
    // Anywhere else, #modify is what it is where something else was
    // expected, as #type is.
    body_dump(&a, "x := #modify;", &errors);
    CHECK_STR(errors, "2:10: expected an expression, found directive\n");
    arena_free(&a);
}

// Issue #229: operators (spec 7.13).

TEST(parses_operators) {
    // An operator's declaration is a procedure's, at its 'operator' keyword:
    // the parser names it 'operator' and its token, operator*, its op that
    // token. #symmetric goes among its directives, dumped (symmetric) after
    // (no_abc), and before a generic one's #modify block, dumped (modify
    // ...). A compound one, and a unary one, are declared alike.
    Arena a = arena_make();
    Token_List *list = src("operator * :: (v: Vec2, s: float) -> Vec2 #no_abc #symmetric { return v; }\n"
                           "operator += :: (a: *Vec2, b: Vec2) { }\n"
                           "operator - :: (v: Vec2) -> Vec2 { return v; }\n"
                           "operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N) #symmetric #modify { return true; } "
                           "{ return a; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(proc operator* (params (v Vec2) (s float)) (returns Vec2) (no_abc) (symmetric) (block (return (name "
              "v))))\n"
              "(proc operator+= (params (a (ptr Vec2)) (b Vec2)) (block))\n"
              "(proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))\n"
              "(proc operator+ (params (a (instance Vec $N)) (b (instance Vec N))) (returns (instance Vec N)) "
              "(symmetric) (modify (block (return (bool true)))) (block (return (name a))))\n");
    CHECK_EQ(file->procs.count, 4);
    if (file->procs.count == 4) {
        CHECK(file->procs[3]->is_symmetric && file->procs[3]->modify);
        Ast_Proc *times = file->procs[0];
        CHECK_EQ(times->op, TOKEN_STAR);
        CHECK_EQ(times->pos.line, 1);
        CHECK_EQ(times->pos.col, 1);
        CHECK(times->is_symmetric);
        CHECK_EQ(times->symmetric_pos.col, 51);
        CHECK_EQ(file->procs[1]->op, TOKEN_PLUS_EQUAL);
        CHECK(!file->procs[1]->is_symmetric);
        CHECK_EQ(file->procs[2]->op, TOKEN_MINUS);
        CHECK_EQ(file->procs[2]->pos.line, 3);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(operator_syntax_mistakes) {
    // Only the operators a program may declare can follow 'operator', and
    // then '::' and a signature; an operator is Rig's own, taking no
    // #foreign, #compiler or #c_call; #symmetric is an operator's, once; an
    // operator is declared at the top level only. 'operator' is a keyword:
    // a declaration of the name is refused, at the top level and in a body.
    // Each gives the declaration up.
    Arena a = arena_make();
    String errors;
    const char *overloaded = "can't be overloaded; the operators that can are + - * / % & | ^ << >> == != < <= > >= ~ "
                             "and += -= *= /= %= &= |= ^= <<= >>=";
    const char *example = "as in operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }";
    struct Case {
        const char *text;
        s32 col;
        String message;
    };
    const Case cases[] = {
        {"operator && :: (a: Vec2, b: Vec2) -> bool { }\n", 10, string_printf(&a, "'&&' %s", overloaded)},
        {"operator [] :: (a: Vec2, i: int) -> int { }\n", 10, string_printf(&a, "'[' %s", overloaded)},
        {"operator cast :: (a: Vec2) -> int { }\n", 10, string_printf(&a, "'cast' %s", overloaded)},
        {"operator foo :: (a: Vec2) { }\n", 10, str("expected an operator, found identifier 'foo'")},
        {"operator + (a: Vec2, b: Vec2) -> Vec2 { }\n", 12, str("expected '::', found '('")},
        {"operator + :: 5;\n", 15, string_printf(&a, "an operator is a procedure, %s", example)},
        {"operator + :: (a: Vec2, b: Vec2) -> Vec2 #foreign libc;\n", 42, str("an operator takes no '#foreign'")},
        {"operator + :: (a: Vec2, b: Vec2) -> Vec2 #compiler;\n", 42, str("an operator takes no '#compiler'")},
        {"operator + :: (a: Vec2, b: Vec2) -> Vec2 #c_call { }\n", 42, str("an operator takes no '#c_call'")},
        {"f :: (a: int) #symmetric { }\n", 15,
         str("#symmetric is for an operator, as in operator * :: (v: Vec2, s: float) -> Vec2 #symmetric { ... }")},
        {"operator * :: (v: Vec2, s: float) -> Vec2 #symmetric #symmetric { }\n", 54,
         str("'#symmetric' is written twice")},
        {"g :: (a: $T) #modify { return true; } #symmetric { }\n", 39, str("expected '{', found directive")},
        {"operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N) #modify { return true; } #symmetric { }\n", 74,
         str("expected '{', found directive")},
        {"main :: () { operator + :: (a: Vec2, b: Vec2) -> Vec2 { } }\n", 14,
         string_printf(&a, "an operator is declared at the top level, %s", example)},
        {"operator := 1;\n", 1,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"main :: () { operator := 1; }\n", 14,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"operator :: (a: int) { }\n", 1,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"operator: int;\n", 1,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"operator = 1;\n", 1,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"main :: () { operator = 2; }\n", 14,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"operator = :: (a: *Vec2, b: Vec2) { }\n", 1,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"main :: () { x := operator + 1; }\n", 19, str("expected an expression, found 'operator'")},
        {"f :: (operator: int) { }\n", 7,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"f :: (a: int, operator := 1) { }\n", 15,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"f :: (operator: int) -> int;\n", 7,
         string_printf(&a, "'operator' is a keyword; it starts an operator's declaration, %s", example)},
        {"x := #symmetric;\n", 6, str("expected an expression, found directive")},
    };
    for (const Case &k : cases) {
        parse_src(&a, k.text, &errors);
        CHECK_STR(errors, string_cstr(&a, string_printf(&a, "1:%d: " STR_FMT "\n", k.col, STR_ARG(k.message))));
    }
    // The recovery: the one message, and the next declaration parsed. The
    // broken entry, an operator's, has no name.
    String dump = parse_src(&a, "operator && :: (a: Vec2) { }\nmain :: () { }\n", &errors);
    CHECK_STR(errors, string_cstr(&a, string_printf(&a, "1:10: '&&' %s\n", overloaded)));
    CHECK_STR(dump, "(broken)\n(proc main (params) (block))\n");
    // An operator's declaration in column 1 ends a body never closed, as a
    // procedure's does, and one later on a line after stray tokens is read.
    dump = parse_src(&a, "main :: () {\n    x := 1;\noperator - :: (v: Vec2) -> Vec2 { return v; }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found 'operator'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n"
              "(proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))\n");
    dump = parse_src(&a, "* operator - :: (v: Vec2) -> Vec2 { return v; }\n", &errors);
    CHECK_STR(errors, "1:1: expected identifier, found '*'\n");
    CHECK_STR(dump, "(proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))\n");
    // An indented one on the line after a broken declaration is read too.
    dump = parse_src(&a, "X :: 1 + ;\n    operator - :: (v: Vec2) -> Vec2 { return v; }\n", &errors);
    CHECK_STR(errors, "1:10: expected an expression, found ';'\n");
    CHECK_STR(dump, "(broken X)\n(proc operator- (params (v Vec2)) (returns Vec2) (block (return (name v))))\n");
    // A declaration of the name operator starting a line is where the
    // recovery resumes too, so its own mistake is said after another's.
    const char *keyword = "'operator' is a keyword; it starts an operator's declaration";
    dump = parse_src(&a, "operator := 3;\noperator = :: (a: Vec2, b: Vec2) { }\nX :: 1 + ;\noperator :: 4;\n"
                         "main :: () { }\n",
                     &errors);
    CHECK_STR(errors, string_cstr(&a, string_printf(&a, "1:1: %s, %s\n2:1: %s, %s\n3:10: expected an expression, "
                                                        "found ';'\n4:1: %s, %s\n",
                                                    keyword, example, keyword, example, keyword, example)));
    CHECK_STR(dump, "(broken)\n(broken)\n(broken X)\n(broken)\n(proc main (params) (block))\n");
    // A top-level #if whose branch declares one ends a body never closed.
    dump = parse_src(&a, "f :: () {\n    x := 1;\n#if true {\n    operator - :: (v: Vec2) -> Vec2 { return v; }\n}\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(dump, "(proc f (params) (block (var x _ (int 1))))\n"
                    "(#if (bool true) (block (proc operator- (params (v Vec2)) (returns Vec2) (block "
                    "(return (name v))))))\n");
    // A name before stray tokens and then an 'operator' is no declaration
    // of the name: the '::' after the keyword is the operator's, so foo is
    // still unknown.
    CHECK_STR(check_source(&a, "Vec2 :: struct { x: float; }\n"
                               "foo * operator :: (v: Vec2) -> Vec2 { return v; }\n"
                               "main :: () { foo(); }\n"),
              "2:5: expected '::', found '*'\n"
              "3:14: unknown identifier 'foo'\n");
    arena_free(&a);
}

// Issue #252: module scopes (spec 2.14). #scope_module, #scope_file and
// #scope_export at a file's top level set the visibility of the
// declarations after them in the file; `J :: #import "json";` names the
// module it imports; and a type may be a module's, J.Value, J.Map(K, V).

TEST(scope_directives_set_visibility) {
    // Each directive sets the visibility of every declaration after it in
    // the file, an #import's too, which the dump wraps in (scope_module ...)
    // or (scope_file ...); a public one is shown as before. An operator is
    // in no scope, so its visibility stays EXPORT, which is ignored.
    Arena a = arena_make();
    Token_List *list = src("a :: 1;\n"
                           "#scope_module\n"
                           "b :: () {}\n"
                           "#import \"k\";\n"
                           "#scope_file\n"
                           "S :: struct { x: int; }\n"
                           "#import \"m\";\n"
                           "operator + :: (x: S, y: S) -> S { return x; }\n"
                           "#scope_export\n"
                           "E :: enum { A; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(const a (int 1))\n"
              "(scope_module (proc b (params) (block)))\n"
              "(scope_module (import \"k\"))\n"
              "(scope_file (struct S (x int)))\n"
              "(scope_file (import \"m\"))\n"
              "(proc operator+ (params (x S) (y S)) (returns S) (block (return (name x))))\n"
              "(enum E _ (A))\n");
    CHECK_EQ(file->globals.count, 3);
    if (file->globals.count == 3) {
        CHECK_EQ(((Ast_Const *)file->globals[0])->visibility, VISIBILITY_EXPORT);
        CHECK_EQ(((Ast_Struct *)file->globals[1])->visibility, VISIBILITY_FILE);
        CHECK_EQ(((Ast_Enum *)file->globals[2])->visibility, VISIBILITY_EXPORT);
    }
    CHECK_EQ(file->procs.count, 2);
    if (file->procs.count == 2) {
        CHECK_EQ(file->procs[0]->visibility, VISIBILITY_MODULE);
        CHECK_EQ(file->procs[1]->visibility, VISIBILITY_EXPORT);
    }
    CHECK_EQ(file->loads.count, 2);
    if (file->loads.count == 2) {
        CHECK_EQ(file->loads[0]->visibility, VISIBILITY_MODULE);
        CHECK_EQ(file->loads[1]->visibility, VISIBILITY_FILE);
    }
    token_list_free(list);

    // A global variable takes it too, and so does a broken entry, whose name
    // the checker still declares, and a #load, which the loader may find is
    // an #import (of a module's module.rig). The declarations in a top-level
    // #if's branches take the one in force before the #if.
    list = src("#scope_file\n"
               "g : int;\n"
               "h :: 1 2;\n"
               "#load \"w.rig\";\n"
               "#scope_module\n"
               "#if A {\n"
               "    c :: 2;\n"
               "} else {\n"
               "    v : int;\n"
               "}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "3:8: expected ';', found integer literal\n");
    CHECK_STR(ast_dump(&a, file),
              "(scope_file (var g int))\n"
              "(scope_file (broken h))\n"
              "(scope_file (load \"w.rig\"))\n"
              "(#if (name A) (block (scope_module (const c (int 2)))) (block (scope_module (var v int))))\n");
    CHECK_EQ(file->globals.count, 1);
    if (file->globals.count == 1) CHECK_EQ(((Ast_Var *)file->globals[0])->visibility, VISIBILITY_FILE);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) CHECK_EQ(file->procs[0]->visibility, VISIBILITY_FILE);
    CHECK_EQ(file->loads.count, 1);
    if (file->loads.count == 1) CHECK_EQ(file->loads[0]->visibility, VISIBILITY_FILE);
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_Block *then_block = file->ifs[0]->then_block;
        CHECK_EQ(then_block->statements.count, 1);
        if (then_block->statements.count == 1) {
            CHECK_EQ(((Ast_Const *)then_block->statements[0])->visibility, VISIBILITY_MODULE);
        }
    }
    token_list_free(list);

    // A global variable broken before a declaration later on its line takes
    // it too, as that declaration does.
    list = src("#scope_file\ng : int = 1 2; f :: () {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "2:13: expected ';', found integer literal\n");
    CHECK_STR(ast_dump(&a, file), "(scope_file (broken g))\n(scope_file (proc f (params) (block)))\n");
    CHECK_EQ(file->procs.count, 2);
    if (file->procs.count == 2) {
        CHECK(file->procs[0]->is_broken);
        CHECK_EQ(file->procs[0]->visibility, VISIBILITY_FILE);
        CHECK_EQ(file->procs[1]->visibility, VISIBILITY_FILE);
    }
    token_list_free(list);

    // Each file starts public: a directive holds in its own file only.
    list = src("#scope_file\n");
    file = parse(list->tokens, &a, &list->diag);
    token_list_free(list);
    list = src("n :: 1;\n");
    parse_into(file, list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file), "(const n (int 1))\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(named_import) {
    // `J :: #import "json";` is an import, at its '#import', its path the
    // module's name, and J its alias, where J is written. A plain #import
    // has none.
    Arena a = arena_make();
    Token_List *list = src("J :: #import \"json\";\n#import \"Basic\";\n#scope_file\nK :: #import \"k\";\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file), "(import J \"json\")\n(import \"Basic\")\n(scope_file (import K \"k\"))\n");
    CHECK_EQ(file->loads.count, 3);
    if (file->loads.count == 3) {
        Ast_Load *load = file->loads[0];
        CHECK(load->is_import);
        CHECK_STR(load->path, "json");
        CHECK_STR(load->alias, "J");
        CHECK_EQ(load->alias_pos.line, 1);
        CHECK_EQ(load->alias_pos.col, 1);
        CHECK_EQ(load->pos.col, 6);
        CHECK_EQ(load->path_pos.line, 1);
        CHECK_EQ(load->path_pos.col, 14);
        CHECK_EQ(load->file, -1);
        CHECK_EQ(load->imports, -1);
        CHECK_EQ(load->visibility, VISIBILITY_EXPORT);
        CHECK_EQ(file->loads[1]->alias.count, 0);
        CHECK_EQ(file->loads[2]->visibility, VISIBILITY_FILE);
    }
    token_list_free(list);

    // Missing its ';', it's kept, as a plain #import is, and the recovery
    // goes on at the next declaration.
    String errors;
    CHECK_STR(parse_src(&a, "J :: #import \"json\"\nmain :: () {}\n", &errors),
              "(import J \"json\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:1: expected ';', found identifier 'main'\n");
    arena_free(&a);
}

// Issue #257: C libraries declared by name (spec 7.6). A library is a
// top-level declaration of its own, at its name, kept in Ast_File.globals in
// source order.

TEST(library_declarations) {
    Arena a = arena_make();
    Token_List *list = src("raylib :: #library \"lib/raylib\";\n"
                           "fast :: #library,dynamic \"lib/fast\";\n"
                           "opengl :: #system_library \"opengl32\";\n"
                           "cocoa :: #system_framework \"Cocoa\";\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(library raylib \"lib/raylib\")\n"
              "(library fast \"lib/fast\" dynamic)\n"
              "(system_library opengl \"opengl32\")\n"
              "(system_framework cocoa \"Cocoa\")\n");
    CHECK_EQ(file->globals.count, 4);
    if (file->globals.count == 4) {
        CHECK_EQ(file->globals[0]->kind, AST_LIBRARY);
        Ast_Library *raylib = (Ast_Library *)file->globals[0];
        CHECK_STR(raylib->name, "raylib");
        CHECK_STR(raylib->path, "lib/raylib");
        CHECK_EQ(raylib->pos.line, 1);
        CHECK_EQ(raylib->pos.col, 1);
        CHECK_EQ(raylib->path_pos.line, 1);
        CHECK_EQ(raylib->path_pos.col, 20);
        CHECK(!raylib->is_system);
        CHECK(!raylib->is_dynamic);
        CHECK_EQ(raylib->visibility, VISIBILITY_EXPORT);
        CHECK_EQ(raylib->written_base.count, 0);
        Ast_Library *fast = (Ast_Library *)file->globals[1];
        CHECK(fast->is_dynamic);
        CHECK(!fast->is_system);
        CHECK_EQ(fast->path_pos.col, 26);
        Ast_Library *opengl = (Ast_Library *)file->globals[2];
        CHECK(opengl->is_system);
        CHECK(!opengl->is_dynamic);
        CHECK_STR(opengl->path, "opengl32");
        CHECK(!opengl->is_framework);
        // A framework is a system library too: always dynamic, never copied.
        Ast_Library *cocoa = (Ast_Library *)file->globals[3];
        CHECK_EQ(cocoa->kind, AST_LIBRARY);
        CHECK(cocoa->is_framework);
        CHECK(cocoa->is_system);
        CHECK(!cocoa->is_dynamic);
        CHECK_STR(cocoa->path, "Cocoa");
        CHECK_EQ(cocoa->path_pos.col, 28);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(library_in_if_branch) {
    // raylib's module declares its system libraries per OS (spec 4.9).
    Arena a = arena_make();
    Token_List *list = src("#if OS == .WINDOWS { gl :: #system_library \"opengl32\"; } else { gl :: #system_library \"GL\"; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file), "(#if (binary == (name OS) (dot WINDOWS)) (block (system_library gl \"opengl32\")) "
                                  "(block (system_library gl \"GL\")))\n");
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_If_Directive *chain = file->ifs[0];
        CHECK_EQ(chain->then_block->statements.count, 1);
        if (chain->then_block->statements.count == 1) {
            CHECK_EQ(chain->then_block->statements[0]->kind, AST_LIBRARY);
        }
        CHECK(chain->else_part && chain->else_part->kind == AST_BLOCK);
        if (chain->else_part && chain->else_part->kind == AST_BLOCK) {
            Ast_Block *other = (Ast_Block *)chain->else_part;
            CHECK_EQ(other->statements.count, 1);
            if (other->statements.count == 1) {
                CHECK_EQ(other->statements[0]->kind, AST_LIBRARY);
                CHECK_STR(((Ast_Library *)other->statements[0])->path, "GL");
            }
        }
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(library_visibility) {
    // A library takes the #scope_* before it, as any declaration does (spec
    // 2.14).
    Arena a = arena_make();
    Token_List *list = src("#scope_file\ngreet :: #library \"lib/greet\";\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file), "(scope_file (library greet \"lib/greet\"))\n");
    CHECK_EQ(file->globals.count, 1);
    if (file->globals.count == 1) {
        CHECK_EQ(((Ast_Library *)file->globals[0])->visibility, VISIBILITY_FILE);
        CHECK_EQ(ast_visibility(file->globals[0]), VISIBILITY_FILE);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(library_mistakes) {
    // Each mistake is one message, and leaves a broken entry carrying the
    // name when the declaration has one, so the name is still declared.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "x :: #library;\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:14: expected a string after #library, as in raylib :: #library \"lib/raylib\";\n");
    CHECK_STR(parse_src(&a, "x :: #system_library;\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:21: expected a string after #system_library, as in opengl :: #system_library \"opengl32\";\n");
    CHECK_STR(parse_src(&a, "x :: #library,static \"a\";\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:15: unknown #library modifier 'static'; the one there is is 'dynamic'\n");
    CHECK_STR(parse_src(&a, "x :: #system_library,dynamic \"a\";\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:22: #system_library takes no modifier: a system library is always linked dynamically\n");
    CHECK_STR(parse_src(&a, "#library \"a\";\n", &errors), "(broken)\n");
    CHECK_STR(errors, "1:1: #library needs a name, as in raylib :: #library \"lib/raylib\";\n");
    CHECK_STR(parse_src(&a, "#system_library \"a\";\n", &errors), "(broken)\n");
    CHECK_STR(errors, "1:1: #system_library needs a name, as in opengl :: #system_library \"opengl32\";\n");
    // In a body, its statement is given up, the constant declared with no
    // value.
    CHECK_STR(parse_src(&a, "main :: () { x :: #library \"a\"; }\n", &errors),
              "(proc main (params) (block (const x (error))))\n");
    CHECK_STR(errors, "1:19: #library can only be at the top level, as in raylib :: #library \"lib/raylib\";\n");
    CHECK_STR(parse_src(&a, "y := #system_library \"m\";\n", &errors), "(broken y)\n");
    CHECK_STR(errors,
              "1:6: #system_library can only be at the top level, as in opengl :: #system_library \"opengl32\";\n");

    // Each is said of #system_framework too, with its own example.
    CHECK_STR(parse_src(&a, "x :: #system_framework;\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:23: expected a string after #system_framework, as in cocoa :: #system_framework \"Cocoa\";\n");
    CHECK_STR(parse_src(&a, "x :: #system_framework,dynamic \"A\";\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:24: #system_framework takes no modifier: a framework is always linked dynamically\n");
    CHECK_STR(parse_src(&a, "#system_framework \"A\";\n", &errors), "(broken)\n");
    CHECK_STR(errors, "1:1: #system_framework needs a name, as in cocoa :: #system_framework \"Cocoa\";\n");
    CHECK_STR(parse_src(&a, "main :: () { x :: #system_framework \"A\"; }\n", &errors),
              "(proc main (params) (block (const x (error))))\n");
    CHECK_STR(errors,
              "1:19: #system_framework can only be at the top level, as in cocoa :: #system_framework \"Cocoa\";\n");

    // A missing ';' is said as after any declaration, and the library kept,
    // as a named import missing its ';' is.
    CHECK_STR(parse_src(&a, "x :: #library \"a\"\nmain :: () {}\n", &errors),
              "(library x \"a\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "2:1: expected ';', found identifier 'main'\n");
    // What stands where the ';' should is skipped up to the next
    // declaration, on the next line or later on the same one, and said
    // nothing more of.
    CHECK_STR(parse_src(&a, "x :: #library \"a\" 5\nmain :: () {}\n", &errors),
              "(library x \"a\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:19: expected ';', found integer literal\n");
    CHECK_STR(parse_src(&a, "x :: #system_library \"a\" * main :: () {}\n", &errors),
              "(system_library x \"a\")\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:26: expected ';', found '*'\n");

    // A string the lexer reported is said once, by the lexer, after the
    // directive or its comma; and a comma followed by no word is the word
    // expected.
    CHECK_STR(lex_and_parse(&a, "x :: #library \"a", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:15: unterminated string literal\n");
    CHECK_STR(lex_and_parse(&a, "x :: #system_library,\"a", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:22: unterminated string literal\n");
    CHECK_STR(parse_src(&a, "x :: #library, \"a\";\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:16: expected identifier, found string literal\n");
    CHECK_STR(parse_src(&a, "x :: #system_library,dynamic;\n", &errors), "(broken x)\n");
    CHECK_STR(errors, "1:22: #system_library takes no modifier: a system library is always linked dynamically\n");
    arena_free(&a);
}

TEST(library_after_a_signature) {
    // #library and #system_library are directives Rig knows, so not unknown
    // ones after a signature: there they're where the body should be, as a
    // #run is (spec 2.7).
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "f :: () #library \"a\";\nmain :: () {}\n", &errors),
              "(broken f)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "1:9: expected '{', found directive\n");
    parse_src(&a, "f :: () #no_abc #system_library \"a\";\n", &errors);
    CHECK_STR(errors, "1:17: expected '{', found directive\n");
    arena_free(&a);
}

TEST(unclosed_body_ends_at_a_library) {
    // A library's declaration in column 1, as a struct's, can't be a
    // statement: a body still open there was never closed, and ends there,
    // its procedure kept, and the library and what follows are the top
    // level's. So is a column-1 #if whose
    // branch declares one, as raylib's module declares its system
    // libraries.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a,
                            "main :: () {\n"
                            "    x := 1;\n"
                            "raylib :: #library \"lib/raylib\";\n"
                            "g :: () { }\n",
                            &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'raylib'\n");
    CHECK_STR(dump,
              "(proc main (params) (block (var x _ (int 1))))\n(library raylib \"lib/raylib\")\n"
              "(proc g (params) (block))\n");
    dump = parse_src(&a,
                     "main :: () {\n"
                     "    x := 1;\n"
                     "#if OS == .WINDOWS { gl :: #system_library \"opengl32\"; }\n"
                     "g :: () { }\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(dump, "(proc main (params) (block (var x _ (int 1))))\n"
                    "(#if (binary == (name OS) (dot WINDOWS)) (block (system_library gl \"opengl32\")))\n"
                    "(proc g (params) (block))\n");
    // A struct's fields and an enum's members end there too.
    dump = parse_src(&a,
                     "S :: struct {\n"
                     "    a: int;\n"
                     "raylib :: #library \"lib/raylib\";\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'raylib'\n");
    CHECK_STR(dump, "(broken S)\n(library raylib \"lib/raylib\")\n");
    dump = parse_src(&a,
                     "Mode :: enum {\n"
                     "    FAST;\n"
                     "gl :: #system_library \"GL\";\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'gl'\n");
    CHECK_STR(dump, "(broken Mode)\n(system_library gl \"GL\")\n");
    arena_free(&a);
}

TEST(qualified_types) {
    // A name, a '.' and a name where a type is written is a module's type,
    // J.Value: an AST_TYPE_NAME at the name, its qualifier J, starting at
    // J; an instance of a module's generic struct is qualified the same way,
    // J.Map(...), and so is a literal's type, J.Value.{2}, J.Box(int).{3}.
    // An instance's argument written J.Key stays an expression, as Mode.B
    // does there: the checker tells a module's type from an enum's member.
    Arena a = arena_make();
    Token_List *list = src("x: J.Value;\n"
                           "y: *J.Map(J.Set(int), J.Key);\n"
                           "f :: (v: J.Value) -> J.Value {}\n"
                           "w := J.Value.{2};\n"
                           "b := J.Box(int).{3};\n"
                           "n: int;\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "");
    CHECK_STR(ast_dump(&a, file),
              "(var x J.Value)\n"
              "(var y (ptr (instance J.Map (instance J.Set int) (member (name J) Key))))\n"
              "(proc f (params (v J.Value)) (returns J.Value) (block))\n"
              "(var w _ (literal J.Value (int 2)))\n"
              "(var b _ (literal (instance J.Box (name int)) (int 3)))\n"
              "(var n int)\n");
    CHECK_EQ(file->globals.count, 5);
    if (file->globals.count == 5) {
        Ast_Type *x = ((Ast_Var *)file->globals[0])->type_expr;
        CHECK_EQ(x->kind, AST_TYPE_NAME);
        CHECK_STR(x->qualifier, "J");
        CHECK_STR(x->name, "Value");
        CHECK_EQ(x->pos.col, 6);
        CHECK_EQ(x->start.col, 4);
        CHECK_EQ(x->qualifier_pos.line, 1);
        CHECK_EQ(x->qualifier_pos.col, 4);
        Ast_Type *map = ((Ast_Var *)file->globals[1])->type_expr->pointee;
        CHECK_EQ(map->kind, AST_TYPE_INSTANCE);
        CHECK_STR(map->qualifier, "J");
        CHECK_STR(map->name, "Map");
        CHECK_EQ(map->qualifier_pos.col, 5);
        CHECK_EQ(map->args.count, 2);
        if (map->args.count == 2) {
            CHECK_EQ(map->args[0]->kind, AST_TYPE_INSTANCE);
            CHECK_STR(((Ast_Type *)map->args[0])->qualifier, "J");
            CHECK_EQ(map->args[1]->kind, AST_MEMBER);
        }
        // *J.Map(J.Set(int), ...) is three levels: the '*' and each '('.
        CHECK_EQ(((Ast_Var *)file->globals[1])->levels, 3);
        Ast_Type *literal_type = ((Ast_Literal *)((Ast_Var *)file->globals[2])->value)->type_expr;
        CHECK_STR(literal_type->qualifier, "J");
        CHECK_STR(literal_type->name, "Value");
        CHECK_EQ(literal_type->qualifier_pos.col, 6);
        Ast_Type *box = ((Ast_Literal *)((Ast_Var *)file->globals[3])->value)->type_expr;
        CHECK_EQ(box->kind, AST_TYPE_INSTANCE);
        CHECK_STR(box->qualifier, "J");
        CHECK_EQ(((Ast_Var *)file->globals[4])->type_expr->qualifier.count, 0);
    }
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) {
        CHECK_STR(file->procs[0]->params[0]->type_expr->qualifier, "J");
        CHECK_STR(file->procs[0]->results[0]->qualifier, "J");
    }
    token_list_free(list);

    // An array literal's elements may be of a module's type too.
    String errors;
    CHECK_STR(parse_src(&a, "a := J.Value.[1, 2];\nc := J.Box(int).[1];\n", &errors),
              "(var a _ (literal-array J.Value (int 1) (int 2)))\n"
              "(var c _ (literal-array (instance J.Box (name int)) (int 1)))\n");
    CHECK_STR(errors, "");
    // In parentheses, a member is no literal's type, as a name isn't, and
    // neither is a member of a qualifier in parentheses; nor is a member of
    // anything but a name.
    parse_src(&a, "w := (J.Value).{2};\n", &errors);
    CHECK_STR(errors, "1:16: expected a field's name, found '{'\n");
    parse_src(&a, "w := (J).Value.{2};\n", &errors);
    CHECK_STR(errors, "1:16: expected a field's name, found '{'\n");
    parse_src(&a, "w := a.b.C.{2};\n", &errors);
    CHECK_STR(errors, "1:12: expected a field's name, found '{'\n");
    arena_free(&a);
}

TEST(scope_directive_mistakes) {
    // Anywhere but a file's top level a #scope_ directive is "#scope_file
    // can only be at the top level"; in a top-level #if's branch, "can't be
    // in an #if's branch, for now". In a body it's skipped, as a misplaced
    // #load is, but in the branch of a column-1 #if after a body never
    // closed it's held with the #if's misplaced loads and said once, as the
    // branch's, when the #if is read again at the top level; among a
    // struct's fields or an enum's members the declaration is given up, but
    // one in column 1 is the top level's, after fields or members never
    // closed, as after a body never closed. Where the recovery resumes at
    // it, starting a line outside every brace (after a signature, a value
    // that stopped short), the message is what's missing before it, as for
    // a #load; on the signature's own line it's misplaced, and passed over.
    // Only an #import takes a name, and only at the top level: `J :: #load
    // "x.rig";`, and a named import in a body, are a constant whose value is
    // a misplaced directive, the body's statement given up, J declared.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
    };
    Case cases[] = {
        {"main :: () {\n    #scope_file\n    x := 1;\n}\n", "2:5: #scope_file can only be at the top level\n",
         "(proc main (params) (block (var x _ (int 1))))\n"},
        {"main :: () {\n    x := #scope_file;\n}\n", "2:10: #scope_file can only be at the top level\n",
         "(proc main (params) (block (var x _ (error))))\n"},
        {"#if A {\n    #scope_module\n    f :: () {}\n}\n", "2:5: #scope_module can't be in an #if's branch, for now\n",
         "(#if (name A) (block (proc f (params) (block))))\n"},
        {"S :: struct {\n    #scope_export\n    x: int;\n}\nmain :: () {}\n",
         "2:5: #scope_export can only be at the top level\n", "(broken S)\n(proc main (params) (block))\n"},
        {"S :: struct {\n    x: int;\n#scope_module\nE :: 1;\n", "3:1: expected '}', found directive\n",
         "(broken S)\n(scope_module (const E (int 1)))\n"},
        {"E :: enum {\n    #scope_file\n    A;\n}\nmain :: () {}\n", "2:5: #scope_file can only be at the top level\n",
         "(broken E)\n(proc main (params) (block))\n"},
        {"E :: enum {\n    A;\n#scope_file\nB :: 1;\n", "3:1: expected '}', found directive\n",
         "(broken E)\n(scope_file (const B (int 1)))\n"},
        {"f :: () {\n    x := 1;\n#scope_file\ng :: 1;\n", "3:1: expected '}', found directive\n",
         "(proc f (params) (block (var x _ (int 1))))\n(scope_file (const g (int 1)))\n"},
        {"f :: () {\n    x := 1;\n#if A {\n    #scope_file\n    N :: 1;\n}\n",
         "3:1: expected '}', found directive\n4:5: #scope_file can't be in an #if's branch, for now\n",
         "(proc f (params) (block (var x _ (int 1))))\n(#if (name A) (block (const N (int 1))))\n"},
        {"f :: ()\n#scope_file\ng :: () {}\n", "2:1: expected '{', found directive\n",
         "(broken f)\n(scope_file (proc g (params) (block)))\n"},
        {"f :: () #scope_file\ng :: () {}\n", "1:9: #scope_file can only be at the top level\n",
         "(broken f)\n(proc g (params) (block))\n"},
        {"N ::\n#scope_file\nM :: 1;\n", "2:1: expected an expression, found directive\n",
         "(broken N)\n(scope_file (const M (int 1)))\n"},
        {"J :: #import;\n", "1:13: expected a string after #import, as in #import \"Basic\";\n", "(broken J)\n"},
        {"J : #import \"x\";\nmain :: () {}\n", "1:5: #import can only be at the top level\n",
         "(broken J)\n(proc main (params) (block))\n"},
        {"J :: #load \"x.rig\";\nmain :: () {}\n", "1:6: #load can only be at the top level\n",
         "(broken J)\n(proc main (params) (block))\n"},
        {"main :: () {\n    J :: #import \"json\";\n}\n", "2:10: #import can only be at the top level\n",
         "(proc main (params) (block (const J (error))))\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(parse_src(&a, cases[i].text, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // A misplaced directive names no file: the program lacks none.
    Token_List *list = src("main :: () {\n    #scope_file\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(!file->lost_a_file);
    token_list_free(list);
    // A #load given a name is a misplaced one, whose file is lost.
    list = src("J :: #load \"x.rig\";\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK(file->lost_a_file);
    token_list_free(list);
    arena_free(&a);
}

// Issue #308: a syntax error in a body loses its statement, not the
// procedure. The statement becomes an (error), or a declaration whose value
// is one, and the statements after it are read.

TEST(body_recovery_keeps_the_statements_after_an_error) {
    // A declaration that fails is still a declaration of its names, its type
    // kept when it was read whole; the expression read before the error is
    // kept for an editor (Ast_Error.partial).
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"x := foo.", "(block (var x _ (error (name foo))))", "3:1: expected a field's name, found '}'\n"},
        {"x := 1 +;\n    y := x;", "(block (var x _ (error (int 1))) (var y _ (name x)))",
         "2:13: expected an expression, found ';'\n"},
        {"x: Vec2 = ;", "(block (var x Vec2 (error)))", "2:15: expected an expression, found ';'\n"},
        {"c :: ;", "(block (const c (error)))", "2:10: expected an expression, found ';'\n"},
        {"a, b := ;", "(block (multi-var (a b) (error)))", "2:13: expected an expression, found ';'\n"},
        {"x : ;", "(block (var x _ (error)))", "2:9: expected a type, found ';'\n"},
        {"x := a.b.;", "(block (var x _ (error (member (name a) b))))", "2:14: expected a field's name, found ';'\n"},
        // The innermost of the expressions read before the error: b, not a.
        {"x := a + b.;", "(block (var x _ (error (name b))))", "2:16: expected a field's name, found ';'\n"},
        // A right operand there, which fails itself, keeps no left operand:
        // the error isn't about what came before it.
        {"x := a + f(1 2);", "(block (var x _ (error)))", "2:18: expected ')', found integer literal\n"},
        // The type an earlier statement was declared with isn't this one's.
        {"v: Vec2;\n    x := ;", "(block (var v Vec2) (var x _ (error)))", "3:10: expected an expression, found ';'\n"},
        // Nor is the statement a block in it holds this one's: the
        // expression is kept after a block read whole before it, by the
        // header that failed, its block read after it, its '{' there or not.
        {"if x { g(); } else if a + {\n    }", "(block (if (name x) (block (call g)) (if (error (name a)) (block))))",
         "2:31: expected an expression, found '{'\n"},
        {"if x { g(); } else if a +\n        return;",
         "(block (if (name x) (block (call g)) (if (error (name a)) (block (return)))))",
         "3:9: expected an expression, found 'return'\n"},
        // A statement read again from a line it ran into keeps none: the
        // expression is that line's, kept by its own statement.
        {"x := f(\n    g(a.);", "(block (var x _ (error)) (error (name a)))",
         "3:9: expected a field's name, found ')'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(body_recovery_declares_what_a_broken_statement_would) {
    // Any other statement that fails declares the names followed by ':',
    // ':=' or '::' among its tokens, and the first of two names in a row,
    // but a for's iterator, which is the loop's; a broken #if might have
    // declared anything. A for whose header fails keeps its loop, the
    // names its header would have declared the error's, for its body.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"defer x := 1;", "(block (error (declares x)))",
         "2:11: a deferred statement can't declare anything: its block ends when it runs\n"},
        {"x y := 2;", "(block (error (declares x) (declares y)))", "2:7: expected ';', found identifier 'y'\n"},
        {"count int = 5;", "(block (error (declares count) (declares int)))",
         "2:11: expected ';', found identifier 'int'\n"},
        // Written as in C, any of its words may be the name (issue #427).
        {"int count = 5;", "(block (error (declares int) (declares count)))",
         "2:9: expected ';', found identifier 'count'\n"},
        {"const char *s;", "(block (error (declares const) (declares char) (declares s)))",
         "2:11: expected ';', found identifier 'char'\n"},
        {"int i, j;", "(block (error (declares int) (declares i) (declares j)))",
         "2:9: expected ';', found identifier 'i'\n"},
        {"int d[3];", "(block (error (declares int) (declares d)))", "2:9: expected ';', found identifier 'd'\n"},
        // But a product that fails after its operands declares none.
        {"x * y = 5 5;", "(block (error))", "2:15: expected ';', found integer literal\n"},
        {"defer a, b := f();", "(block (error (declares a) (declares b)))",
         "2:11: a deferred statement can't declare anything: its block ends when it runs\n"},
        {"#if A == {\n        n := 1;\n    }", "(block (error (might_declare)))", "2:11: expected '{', found '=='\n"},
        {"for i: 0..n\n        g(i);\n    }\n    h();", "(block (for i (error) (block (call g (name i)))) (call h))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"for i: 0.. {\n        g(i);\n    }\n    h();", "(block (for i (error) (block (call g (name i)))) (call h))",
         "2:16: expected an expression, found '{'\n"},
        {"for *i: 0.. {\n    }", "(block (for * i (error) (block)))", "2:17: expected an expression, found '{'\n"},
        {"for i 0..9 {\n    }", "(block (for it (error (declares i)) (block)))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"for v, i: a {\n    }", "(block (for it (error (declares i) (declares v)) (block)))",
         "2:10: expected ':' after the iterator's name, as in for i: 0..9\n"},
        // The list's last name, with no ':' after it, too.
        {"for v, i in a {\n    }", "(block (for it (error (declares v) (declares i)) (block)))",
         "2:10: expected ':' after the iterator's name, as in for i: 0..9\n"},
        // A field's name declares nothing.
        {"defer s.b := 1;", "(block (error))", "2:15: expected ';', found ':='\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(body_recovery_ends_a_statement) {
    // Where a broken statement ends (parser.cpp's statement_end), each rule
    // once.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        // At its ';': not the one inside the parentheses, the one after
        // them, so g(); on the same line is the next statement.
        {"x := (1; y := 1); g();", "(block (var x _ (error)) (call g))", "2:12: expected ')', found ';'\n"},
        // But the one inside them when no ')' follows on its line, a ')'
        // whose '(' opens after it closing none of them.
        {"x := (1 + ; y := 2;", "(block (var x _ (error (int 1))) (var y _ (int 2)))",
         "2:15: expected an expression, found ';'\n"},
        {"x := (1 + ; y := f(2);", "(block (var x _ (error (int 1))) (var y _ (call f (int 2))))",
         "2:15: expected an expression, found ';'\n"},
        // A '}' a ';' follows is the statement's, a literal's whose '{' was
        // forgotten, h(); the next statement.
        {"x := V.1, 2};\n    h();", "(block (var x _ (error (name V))) (call h))",
         "2:12: expected a field's name, found integer literal\n"},
        // But it closes the block when the statement opened parentheses and
        // no '{', `};` after a block, the ';' a statement of its own.
        {"if x { g(a };\n    h();", "(block (if (name x) (block (error))) (error) (call h))",
         "2:16: expected ')', found '}'\n2:17: expected an expression, found ';'\n"},
        // At its ';' when the error is said after it, the statement read
        // whole: g(); on the same line is the next statement.
        {"defer x := 1; g();", "(block (error (declares x)) (call g))",
         "2:11: a deferred statement can't declare anything: its block ends when it runs\n"},
        // At the next line, at or left of where it starts.
        {"f(1;\n    g();", "(block (error) (call g))", "2:8: expected ')', found ';'\n"},
        // But not at a line that starts with a ')' or a ']', which goes on
        // with the statement.
        {"f(1 +,\n    );\n    g();", "(block (error (int 1)) (call g))", "2:10: expected an expression, found ','\n"},
        {"x := a[1 +,\n    ];\n    g();", "(block (var x _ (error (int 1))) (call g))",
         "2:15: expected an expression, found ','\n"},
        // Going back to a line it ran into, which declares something.
        {"x := foo.\n    y := 2;", "(block (var x _ (error)) (var y _ (int 2)))", "3:7: expected ';', found ':='\n"},
        // Whatever its column, when the statement failed at its start: a tab
        // is one column, so a line indented with spaces under a tab's is
        // counted right of it.
        {"x := foo.\n        y := 2;", "(block (var x _ (error)) (var y _ (int 2)))",
         "3:11: expected ';', found ':='\n"},
        // Or, a group open, which isn't one it closes: a call's arguments
        // further on are indented.
        {"x := f(\n    g(y);", "(block (var x _ (error)) (call g (name y)))", "3:9: expected ')', found ';'\n"},
        {"x := foo.\n    y: int;", "(block (var x _ (error)) (var y int))", "3:6: expected ';', found ':'\n"},
        {"x := foo.\n    N :: 1;", "(block (var x _ (error)) (const N (int 1)))", "3:7: expected ';', found '::'\n"},
        {"x := foo.\n    a, b := f();", "(block (var x _ (error)) (multi-var (a b) (call f)))",
         "3:6: expected ';', found ','\n"},
        // The type, which read the line too ([4]z), is dropped then.
        {"y: [4]\n    z := 2;", "(block (var y _ (error)) (var z _ (int 2)))", "3:7: expected ';', found ':='\n"},
        // But not one read whole on the statement's own line.
        {"x: Vec2 = foo.\n    y := 2;", "(block (var x Vec2 (error)) (var y _ (int 2)))",
         "3:7: expected ';', found ':='\n"},
        // In a switch's case, at the next case, which is kept, or at a
        // #through, which ends the case.
        {"if n == {\n    case 1; y := 1 + case 2; g();\n    }",
         "(block (switch (name n) (case (int 1) (block (var y _ (error (int 1))))) (case (int 2) (block (call g)))))",
         "3:22: expected an expression, found 'case'\n"},
        {"if n == {\n    case 1; y := 1 + #through;\n    case 2;\n    }",
         "(block (switch (name n) (case (int 1) (block (var y _ (error (int 1)))) #through) (case (int 2) (block))))",
         "3:22: expected an expression, found directive\n"},
        // With the braces it opened.
        {"x := V.{1 2,\n        3};\n    h();", "(block (var x _ (error)) (call h))",
         "2:15: expected '}', found integer literal\n"},
        // But not at a line at or left of it that starts a declaration or a
        // keyword's statement, though a literal's '{' it opened is open.
        {"x := V.{1, 2 3\n    y := 2;", "(block (var x _ (error)) (var y _ (int 2)))",
         "2:18: expected '}', found integer literal\n"},
        // Nor at a '}' inside a call, which a ')' later on its line closes.
        {"g(V.1, 2}, 3);\n    h();", "(block (error (name V)) (call h))", "2:9: expected a field's name, found integer literal\n"},
        // A header's '{' missing, the lines right of it are its block's, up to
        // a '}' at its column, and an else goes on with what came before.
        {"if n > 2\n        g();\n    }\n    else {\n        g();\n    }\n    h();",
         "(block (if (error) (block (call g)) (block (call g))) (call h))",
         "3:9: expected '{', found identifier 'g'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // At the '}' that closes the block: the procedure is kept.
    String errors;
    CHECK_STR(parse_src(&a, "f :: () -> int {\n    x := ;\n}\n", &errors),
              "(proc f (params) (returns int) (block (var x _ (error))))\n");
    CHECK_STR(errors, "2:10: expected an expression, found ';'\n");
    // A ';' with only a literal's '{' open ends the statement, as no literal
    // holds one: its '}' forgotten, g(); is the next statement.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := V.{1, 2;\n    g();\n}\n\nh :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (error)) (call g)))\n(proc h (params) (block))\n");
    CHECK_STR(errors, "2:17: expected '}', found ';'\n");
    // A '}' starting a line left of the statement closes the block, though a
    // '{' the statement opened is left open: a literal's '}' forgotten
    // doesn't swallow the body's, nor the procedure after it.
    CHECK_STR(parse_src(&a, "f :: () {\n    x := V.{1, 2\n        g()\n}\n\nh :: () {}\n", &errors),
              "(proc f (params) (block (var x _ (error))))\n(proc h (params) (block))\n");
    CHECK_STR(errors, "3:9: expected '}', found identifier 'g'\n");
    // At a declaration only the top level has, in column 1, whatever braces
    // it opened: the body was never closed, and ends there, main kept, and
    // the top level resumes there, so helper is declared.
    CHECK_STR(parse_src(&a, "main :: () {\n    x := V.{1 2,\n        3\n\nhelper :: () {}\n", &errors),
              "(proc main (params) (block (var x _ (error))))\n(proc helper (params) (block))\n");
    CHECK_STR(errors, "2:15: expected '}', found integer literal\n5:1: expected '}', found identifier 'helper'\n");
    // A #load skipped with the statement, after its error, isn't reported,
    // but the program lacks the file it names.
    Token_List *list = src("f :: () {\n    x := 1 2 #load \"a.rig\";\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(messages(&a, &list->diag), "2:12: expected ';', found integer literal\n");
    CHECK(file->lost_a_file);
    CHECK_EQ(file->loads.count, 0);
    token_list_free(list);
    arena_free(&a);
}

TEST(body_recovery_reads_the_block_of_a_broken_header) {
    // A header that fails, an if's, a while's, a for's, a push_context's or
    // an else's, is given up alone when its block's '{' is on its line: the
    // block is read, its statements checked, and the statement kept, the
    // header's expression an (error). A switch's value that fails keeps its
    // switch, the '==' right before the '{'.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"if (n == ) {\n        w := 1;\n    }", "(block (if (error (name n)) (block (var w _ (int 1)))))",
         "2:14: expected an expression, found ')'\n"},
        // An else followed by neither an 'if' nor a '{' is an arm whose 'if'
        // was forgotten, which an else may follow.
        {"if n > 0 {\n    } else n {\n        g();\n    } else {\n    }",
         "(block (if (binary > (name n) (int 0)) (block) (if (error) (block (call g)) (block))))",
         "3:12: expected '{', found identifier 'n'\n"},
        // An expression read whole before the tokens passed over to the '{'
        // is unfinished, and given up too.
        {"if a b {\n        g();\n    }", "(block (if (error) (block (call g))))",
         "2:10: expected '{', found identifier 'b'\n"},
        {"for i: 0..n m {\n        g(i);\n    }", "(block (for i (error) (block (call g (name i)))))",
         "2:17: expected '{', found identifier 'm'\n"},
        {"while n > {\n        g();\n    }", "(block (while (error (name n)) (block (call g))))",
         "2:15: expected an expression, found '{'\n"},
        {"push_context c + {\n        g();\n    }", "(block (push_context (error (name c)) (block (call g))))",
         "2:22: expected an expression, found '{'\n"},
        {"if m. == {\n    case 1; g();\n    }",
         "(block (switch (error (name m)) (case (int 1) (block (call g)))))", "2:11: expected a field's name, found '=='\n"},
        // Not a '{' on the next line, nor one after a ';' or a '}' on its
        // line: the statement is given up whole.
        {"push_context c;\n    g();", "(block (error) (call g))", "2:19: expected '{', found ';'\n"},
        // Nor one inside parentheses opened before the error, which a ')'
        // later on the line closes, nor a ';' inside its braces.
        {"if f(() { g(); }, x) {\n        w := 1;\n    }", "(block (if (error) (block (var w _ (int 1)))))",
         "2:11: expected an expression, found ')'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // The procedure has a syntax error all the same.
    Token_List *list = src("f :: () {\n    while n > {\n    }\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) CHECK(file->procs[0]->syntax_error);
    token_list_free(list);
    arena_free(&a);
}

TEST(body_recovery_reads_the_block_after_an_init_statement) {
    // A statement before the condition in a header, as C, C++ and Go take one
    // (issue #353), is one mistake: the block's '{' is found past up to two
    // ';'s, none followed by a declaration, a keyword's statement or a case,
    // or at the start of the next line, and the names it would have declared
    // are the error's, for the checker to declare in the block.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        // An if's, its else's, a while's, a for's, a switch's and a push_context's.
        {"if x := f(); x > 0 {\n        g(x);\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (call g (name x)))) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"if x: int = 1; x > 0 { g(x); } else { }",
         "(block (if (error (declares x)) (block (call g (name x))) (block)))",
         "2:9: expected '{', found ':'\n"},
        {"if n > 0 { } else if a, b := f(); a > b { g(a); }",
         "(block (if (binary > (name n) (int 0)) (block) (if (error (declares a) (declares b)) (block (call g (name a))))))",
         "2:27: 'if' takes only a condition; declare 'a' before it\n"},
        {"while x = f(); x > 0 { g(); }",
         "(block (while (error) (block (call g))))",
         "2:13: expected '{', found '='\n"},
        {"for i := 0; i < 9; i += 1 { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"for i: int = 0; i < 9; i++ { g(i); }",
         "(block (for i (error) (block (call g (name i)))))",
         "2:16: expected '..' or the loop's '{', found '='\n"},
        {"for ;; { g(); }",
         "(block (for it (error) (block (call g))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if x := f(); x == { case 1; g(x); }",
         "(block (switch (error (declares x)) (case (int 1) (block (call g (name x))))))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"push_context c := d; c { g(); }",
         "(block (push_context (error (declares c)) (block (call g))))",
         "2:20: expected '{', found ':='\n"},
        // Names with no ':=' after them are no declaration.
        {"if a, b { g(); }",
         "(block (if (error) (block (call g))))",
         "2:9: expected '{', found ','\n"},
        // With parentheses, and C's types.
        {"if (x := f(); x > 0) { g(x); }",
         "(block (if (error (declares x)) (block (call g (name x)))))",
         "2:11: expected ')', found ':='\n"},
        {"for (int i = 0; i < 9; i++) { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (T *t = a, u = b; t; t = t.next) { g(t); }",
         "(block (for it (error (declares t) (declares u)) (block (call g (name t)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (i = 0; i < 9; i++) { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for ((i = 0; i < 9; i++)) { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // C's names with no '=' too, but none in a value nor in no declaration.
        {"for (int i; i < 9; i++) { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i, j = 0; j < 9; j++) { g(i); }",
         "(block (for it (error (declares i) (declares j)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (T *t = a * b, u, *v; t; ) { g(t); }",
         "(block (for it (error (declares t) (declares u) (declares v)) (block (call g (name t)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if a b, c { g(b); }",
         "(block (if (error) (block (call g (name b)))))",
         "2:10: expected '{', found identifier 'b'\n"},
        {"if n + 1 m, n; { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:14: expected '{', found identifier 'm'\n"},
        {"if !m, n; { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:10: expected '{', found ','\n"},
        {"if x := a * b; x > b { g(b); }",
         "(block (if (error (declares x)) (block (call g (name b)))))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        // Its ')' missing: the '{' is found past the '(' never closed.
        {"for (int i = 0; i < 9; i++ { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for ((int i = 0; i < 9; i++ { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"n += 1; for (int i = 0; i < 9; i++ {\n        g(i);\n    }\n    y := 2;",
         "(block (assign += (name n) (int 1)) (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))",
         "2:17: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++\n    {\n        g(i);\n    }\n    y := 2;",
         "(block (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // After an iterator's name or a '*', the message is at what comes next.
        {"for i: (int j = 0; j < 9; j++) { g(j); }",
         "(block (for i (error (declares j)) (block (call g (name j)))))",
         "2:12: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for *;; { g(); }",
         "(block (for * it (error) (block (call g))))",
         "2:10: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // Its '{' missing: the lines right of it are its block's, up to the '}'
        // at its column, read when its ')' is there, on one line.
        {"for (int i = 0; i < 9; i++)\n        g(i);\n    }\n    y := 2;",
         "(block (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++\n        g(i);\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for ; n > 0;\n        g();\n    }\n    y := 2;",
         "(block (for it (error) (block (call g))) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0;\n         i < 9;\n         i++) {\n        g(i);\n    }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // Nor past its line, nor past its ')', whose ';' ends the statement.
        {"for ; n > 0;\n    g();\n    h();",
         "(block (error) (call g) (call h))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++) g(i); h();\n    y := 2;",
         "(block (error) (call h) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // An if, a while or a for after such a header's ')' keeps its own '{',
        // given up with the header, its else too.
        {"for (int i = 0; i < 9; i++) for (int j = 0; j < 9; j++) { g(j); }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++) if m {\n        g(i);\n    } else {\n        g(2);\n    }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++) if m { g(i); }\n    { g(n); }\n    y := 2;",
         "(block (error) (block (call g (name n))) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++) if n == { case 1; g(i); }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++) #if A { g(i); } else { g(2); }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if (int x = f(); x > 0) for j: 0..n { g(j); }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:13: expected ')', found identifier 'x'\n"},
        {"while (x := f(); (x) > 0) while m { g(x); }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:14: expected ')', found ':='\n"},
        // Not after another ')', nor one that takes no '{' of its own, or has
        // none on the line before a ';'.
        {"for i := 0; i < 9; g(i) if m { g(i); }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"if (x := f(); x > 0) return; else { g(); }",
         "(block (if (error (declares x)) (block (call g))))",
         "2:11: expected ')', found ':='\n"},
        {"for (int i = 0; i < 9; i++) if m\n    {\n        g(i);\n    }",
         "(block (for it (error (declares i)) (block (call g (name i)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"for (int i = 0; i < 9; i++) if m g(i); else { g(2); }",
         "(block (for it (error (declares i)) (block (call g (int 2)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // Nor after a ')' whose '(' is on the line before, nor in a procedure
        // literal in the header.
        {"if f(1,\n         2 3) if m { g(1); }",
         "(block (if (error) (block (call g (int 1)))))",
         "3:12: expected ')', found integer literal\n"},
        {"if x := f(() { for (;;) if m { } }) { g(x); }",
         "(block (if (error (declares x)) (block (call g (name x)))))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        // In a block on one line, it ends at the '}' that closes the block, or
        // at a ';' that a declaration or a keyword's statement follows.
        {"if n > 1 { for (n; }\n    y := 2;",
         "(block (if (binary > (name n) (int 1)) (block (error))) (var y _ (int 2)))",
         "2:20: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if n > 1 { for (int i = 0; i < 9; i++ }\n    y := 2;",
         "(block (if (binary > (name n) (int 1)) (block (error))) (var y _ (int 2)))",
         "2:20: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if n > 1 { for (n g(1); } else { g(2); }\n    y := 2;",
         "(block (if (binary > (name n) (int 1)) (block (error)) (block (call g (int 2)))) (var y _ (int 2)))",
         "2:20: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if n == { case 1; for (n g(1); case 2; g(2); }",
         "(block (switch (name n) (case (int 1) (block (error))) (case (int 2) (block (call g (int 2))))))",
         "2:27: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if n > 1 { for (n g(1); x := 2; g(x); }\n    y := 2;",
         "(block (if (binary > (name n) (int 1)) (block (error) (var x _ (int 2)) (call g (name x)))) (var y _ (int 2)))",
         "2:20: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if n > 1 { for (n g(1); return; }\n    y := 2;",
         "(block (if (binary > (name n) (int 1)) (block (error) (return))) (var y _ (int 2)))",
         "2:20: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // A switch's next case on its line keeps its own block's '{', on the
        // line or the next.
        {"if n == { case 1; if m g(); case 2; { g(2); } }",
         "(block (switch (name n) (case (int 1) (block (error))) (case (int 2) (block (block (call g (int 2)))))))",
         "2:28: expected '{', found identifier 'g'\n"},
        {"if n == { case 1; if m x = 2; case 2;\n    { g(2); } }",
         "(block (switch (name n) (case (int 1) (block (error))) (case (int 2) (block (block (call g (int 2)))))))",
         "2:28: expected '{', found identifier 'x'\n"},
        {"if n == { case 1; for (n g(1); case 2; { g(2); } }",
         "(block (switch (name n) (case (int 1) (block (error))) (case (int 2) (block (block (call g (int 2)))))))",
         "2:27: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // But an #if's header looks for its '{' past a case, as past any ';'.
        {"if n == { case 1; #if m x; case { g(2); } }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare))))))",
         "2:29: expected '{', found identifier 'x'\n"},
        // Not C's for: the ';' is the body's, after the '{' or on the next
        // line, or a statement's after the header's ')'.
        {"for (n { g(); }",
         "(block (for it (error) (block (call g))))",
         "2:12: expected ')', found '{'\n"},
        {"for (n); { g(); }",
         "(block (for it (error) (block (call g))))",
         "2:12: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"for (n\n    g();",
         "(block (error) (call g))",
         "3:5: expected ')', found identifier 'g'\n"},
        {"for\n    ; n > 0; { }",
         "(block (error) (error) (binary > (name n) (int 0)) (block))",
         "3:5: expected an expression, found ';'\n"},
        // An if or a while alone on its line: the next line's declaration is
        // a statement of its own, written before no condition.
        {"if\n    x := f();",
         "(block (error) (var x _ (call f)))",
         "3:7: expected '{', found ':='\n"},
        {"while\n    x := f();",
         "(block (error) (var x _ (call f)))",
         "3:7: expected '{', found ':='\n"},
        // Its '{' on the next line, with or without a statement before it;
        // with no ';'; and a stray ';'.
        {"if x := f(); x > 0\n    {\n        g(x);\n    } else {\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (call g (name x))) (block)) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"for i 0..9\n    {\n        g(i);\n    }\n    y := 2;",
         "(block (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"if x := f() { g(x); }",
         "(block (if (error (declares x)) (block (call g (name x)))))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"if n > 0; { g(); }",
         "(block (if (error) (block (call g))))",
         "2:13: expected '{', found ';'\n"},
        // Not a '{' after a declaration, a keyword's statement or a third
        // ';', nor on a line after a '}' of the block it's in.
        {"if n > 0 x := 1; if n > 1 { g(); }",
         "(block (error (declares x)) (if (binary > (name n) (int 1)) (block (call g))))",
         "2:14: expected '{', found identifier 'x'\n"},
        {"for i := 0; i < 9; i += 1; { g(i); }",
         "(block (error) (binary < (name i) (int 9)) (assign += (name i) (int 1)) (block (call g (name i))))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        {"if n > 0 return;\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:14: expected '{', found 'return'\n"},
        // Nor one that begins the next line after such a ';'; but one with a
        // '(' left open, which no '{' at the start of a line is in but a
        // literal's, after its '.'.
        {"if n > 0 return; q := 1;\n    { g(q); }\n    y := 2;",
         "(block (error) (var q _ (int 1)) (block (call g (name q))) (var y _ (int 2)))",
         "2:14: expected '{', found 'return'\n"},
        {"if n > 0 g(n\n    { g(q); }\n    y := 2;",
         "(block (if (error) (block (call g (name q)))) (var y _ (int 2)))",
         "2:14: expected '{', found identifier 'g'\n"},
        {"if m { if n return; }\n    { g(); }\n    y := 2;",
         "(block (if (name m) (block (error))) (block (call g)) (var y _ (int 2)))",
         "2:17: expected '{', found 'return'\n"},
        // A name before an '=' is declared up to the first ';' or '{' only.
        {"for (int i = 0; i < 9; i++, j = 1) { g(j); }",
         "(block (for it (error (declares i)) (block (call g (name j)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        {"if x := V.{a = 1, b = 2} { g(b); }",
         "(block (if (error (declares x)) (block (call g (name b)))))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        // A call's argument written with its name is no declaration, whichever
        // it is, nor a name between brackets; a name after the call still is.
        {"if f(1, n = 3) { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:15: expected ')', found '='\n"},
        {"if (a b) && f(1, n = 3) { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:11: expected ')', found identifier 'b'\n"},
        {"if a[1, n = 3] { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:11: expected ']', found ','\n"},
        {"for (int i = f(1, n = 3), j = 9; i < j; i++) { g(n); }",
         "(block (for it (error (declares i) (declares j)) (block (call g (name n)))))",
         "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n"},
        // A name assigned is declared by no typo for '=='.
        {"if n = 1 { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:10: expected '{', found '='\n"},
        // Nor by one after a '*' in a longer condition, or that begins it; but
        // a pointer's declaration, C's condition too, declares its name.
        {"if a.b * n = 4 { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:16: expected '{', found '='\n"},
        {"if *n = 4 { g(n); }",
         "(block (if (error) (block (call g (name n)))))",
         "2:11: expected '{', found '='\n"},
        {"while (1 + m * n = 4) { g(n); }",
         "(block (while (error) (block (call g (name n)))))",
         "2:22: expected ')', found '='\n"},
        {"while (T *t = f(1)) { g(t); }",
         "(block (while (error (declares t)) (block (call g (name t)))))",
         "2:17: expected ')', found '='\n"},
        {"if (a.T *t = f(1); t) { g(t); }",
         "(block (if (error (declares t)) (block (call g (name t)))))",
         "2:16: expected ')', found '='\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // C's for, with a token the lexer refused where the header's expression
    // stops: that is the header's error. After that, C's for is one too.
    CHECK_STR(lex_and_parse_messages(&a, "for (@ i = 0; i < 9; i++) { g(); }"), "2:10: unexpected character '@'\n");
    CHECK_STR(lex_and_parse_messages(&a, "for (i @ = 0; i < 9; i++) { g(); }"), "2:12: unexpected character '@'\n");
    CHECK_STR(lex_and_parse_messages(&a, "for ((@ i = 0; i < 9; i++)) { g(); }"), "2:11: unexpected character '@'\n");
    CHECK_STR(lex_and_parse_messages(&a, "for (char c = 'a'; c < 9; c++) { g(); }"),
              "2:19: unexpected character '''\n"
              "2:21: unexpected character '''\n"
              "2:9: 'for' goes over a range or a sequence, as in for i: 0..9\n");
    arena_free(&a);
}

static s64 count_lines(String s) {
    s64 lines = 0;
    for (s64 i = 0; i < s.count; i++) lines += s.data[i] == '\n';
    return lines;
}

TEST(a_declaration_in_column_1_inside_a_body) {
    // One pasted in column 1 into a body that is closed after all ends no
    // block: "expected '}'" at it, once, and it's read after the procedure,
    // whose statements after it are its own (issue #428).
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a, "f :: () {\n    g();\nh :: () { }\n    k();\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (call g) (call k)))\n(proc h (params) (block))\n"
                    "(proc m (params) (block))\n");
    // Inside blocks, with globals and constants in front of it and behind it,
    // which are the top level's then, braces on lines of their own, and in an
    // #if's branch, whose it is only when that isn't indented.
    dump = parse_src(&a,
                     "f :: ()\n{\n    if x\n    {\n        g();\nN :: 4;\ny := 1;\nh :: ()\n{\n}\nz := 2;\n"
                     "        k();\n    }\n    else { g(); }\n}\n",
                     &errors);
    CHECK_STR(errors, "6:1: expected '}', found identifier 'N'\n");
    CHECK_STR(dump, "(proc f (params) (block (if (name x) (block (call g) (call k)) (block (call g)))))\n"
                    "(const N (int 4))\n(var y _ (int 1))\n(proc h (params) (block))\n(var z _ (int 2))\n");
    dump = parse_src(&a, "#if A {\n    f :: () {\nh :: () { }\n        k();\n    }\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(#if (name A) (block (proc f (params) (block (call k)))))\n(proc h (params) (block))\n"
                    "(proc m (params) (block))\n");
    dump = parse_src(&a, "#if A {\nf :: () {\nh :: () { }\n    k();\n}\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(#if (name A) (block (proc f (params) (block (call k))) (proc h (params) (block))))\n"
                    "(proc m (params) (block))\n");
    // Anything only the top level has.
    struct {
        const char *source;
        const char *dump;
    } pasted[] = {
        {"S :: struct { n: int; }", "(struct S (n int))"},
        {"operator + :: (a: S, b: S) -> S { return a; }",
         "(proc operator+ (params (a S) (b S)) (returns S) (block (return (name a))))"},
        {"#run { g(); }", "(run (block (call g)))"},
        {"#if A { h :: () { } }", "(#if (name A) (block (proc h (params) (block))))"},
        {"#if A {\n    h :: () { }\n} else {\n    h :: () { }\n}",
         "(#if (name A) (block (proc h (params) (block))) (block (proc h (params) (block))))"},
        {"L :: #library \"l\";", "(library L \"l\")"},
        {"h :: (t: $T) #modify { return true; } { }",
         "(proc h (params (t $T)) (modify (block (return (bool true)))) (block))"},
        // And what goes with it, next to it.
        {"#import \"n\";\nh :: () { }", "(import \"n\")\n(proc h (params) (block))"},
        {"h :: () { }\n#import \"n\";", "(proc h (params) (block))\n(import \"n\")"},
        {"#load \"n.rig\";\nh :: () { }", "(load \"n.rig\")\n(proc h (params) (block))"},
        {"h :: () { }\n#load \"n.rig\";", "(proc h (params) (block))\n(load \"n.rig\")"},
        {"N :: P.{1};\nh :: () { }", "(const N (literal P (int 1)))\n(proc h (params) (block))"},
        {"h :: () { }\n#run g();", "(proc h (params) (block))\n(run (call g))"},
        {"#if A { x: int; }\nh :: () { }", "(#if (name A) (block (var x int)))\n(proc h (params) (block))"},
        {"h :: () { }\n#if A { x: int; }", "(proc h (params) (block))\n(#if (name A) (block (var x int)))"},
    };
    for (s64 i = 0; i < (s64)(sizeof pasted / sizeof pasted[0]); i++) {
        String source = string_printf(&a, "f :: () {\n    g();\n%s\n    k();\n}\nm :: () { }\n", pasted[i].source);
        dump = parse_src(&a, (const char *)source.data, &errors);
        CHECK(starts_with(errors, "3:1: expected '}', found "));
        CHECK_EQ(count_lines(errors), 1);
        CHECK_STR(dump, (const char *)string_printf(&a, "(proc f (params) (block (call g) (call k)))\n%s\n"
                                                        "(proc m (params) (block))\n", pasted[i].dump).data);
    }
    // One with a stray ')' in it still ends at its '}'.
    parse_src(&a, "f :: () {\n    g();\nh :: () { g); }\n    k();\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n3:12: expected ';', found ')'\n");
    // A #scope_ directive is that of what comes after the body, not of it.
    dump = parse_src(&a, "f :: () {\n    g();\n#scope_file\n    k();\n}\nm :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(dump, "(proc f (params) (block (call g) (call k)))\n(scope_file (proc m (params) (block)))\n");
    // It ends at its own '}', and an #if, an else or a block after that is the
    // body's.
    dump = parse_src(&a, "f :: () {\n    g();\nh :: () { }\n    #if A { g(); }\n    g();\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (call g) (#if (name A) (block (call g))) (call g)))\n(proc h (params) (block))\n");
    dump = parse_src(&a, "f :: () {\n    if a { }\nh :: () { }\n    else { g(); }\n    k();\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n4:5: expected an expression, found 'else'\n");
    CHECK_STR(dump, "(proc f (params) (block (if (name a) (block)) (error) (call k)))\n(proc h (params) (block))\n");
    dump = parse_src(&a, "f :: () {\n    g();\nh :: () { }\n    { g(); }\n    g();\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (call g) (block (call g)) (call g)))\n(proc h (params) (block))\n");
    dump = parse_src(&a, "f :: () {\n    g();\n#if A {\n    h :: () { }\n}\n    { g(); }\n    g();\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found directive\n");
    CHECK_STR(dump, "(proc f (params) (block (call g) (block (call g)) (call g)))\n"
                    "(#if (name A) (block (proc h (params) (block))))\n");
    // Right after a statement left unfinished, whose error is the only one.
    dump = parse_src(&a, "f :: () {\n    x := 1;\n    x = 3\nh :: () { }\n    x = 2;\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected ';', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (var x _ (int 1)) (error) (assign = (name x) (int 2))))\n"
                    "(proc h (params) (block))\n");
    dump = parse_src(&a, "f :: () {\n    x := 1;\n    if x\nh :: () { }\n    x = 2;\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '{', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (var x _ (int 1)) (error) (assign = (name x) (int 2))))\n"
                    "(proc h (params) (block))\n");
    // Two bodies, or two types, of one indented branch: each's are read after
    // the #if.
    dump = parse_src(&a,
                     "#if A {\n    f :: () {\nh :: () { }\n        g();\n    }\n    k :: () {\ni :: () { }\n"
                     "        g();\n    }\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n7:1: expected '}', found identifier 'i'\n");
    CHECK_STR(dump, "(#if (name A) (block (proc f (params) (block (call g))) (proc k (params) (block (call g)))))\n"
                    "(proc h (params) (block))\n(proc i (params) (block))\n(proc m (params) (block))\n");
    dump = parse_src(&a,
                     "#if A {\n    S :: struct {\nh :: () { }\n        b: int;\n    }\n    T :: struct {\ni :: () { }\n"
                     "        b: int;\n    }\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n7:1: expected '}', found identifier 'i'\n");
    CHECK_STR(dump, "(#if (name A) (block (broken S) (broken T)))\n"
                    "(proc h (params) (block))\n(proc i (params) (block))\n(proc m (params) (block))\n");
    // In a deferred block, whose braces are none of the body's blocks'.
    dump = parse_src(&a, "f :: () {\n    defer {\n        g();\nh :: () { }\n        k();\n    }\n    k();\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (defer (block (call g) (call k))) (call k)))\n(proc h (params) (block))\n");
    // A body with a '}' missing, or whose '}' is no longer surely its own, in
    // another column than its procedure's line, or with another line in column
    // 1 before it, ends there.
    dump = parse_src(&a, "f :: () {\n    if x {\n        g();\nh :: () { }\n    k();\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'h'\n5:6: expected '::', found '('\n");
    dump = parse_src(&a, "f :: () {\n    g();\nh :: () { }\n    k();\n    }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n4:6: expected '::', found '('\n");
    dump = parse_src(&a, "f :: () {\n    g();\nh :: () { }\n    g();\ni :: () { g(); }\n    g();\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n4:6: expected '::', found '('\n"
                      "6:6: expected '::', found '('\n");
    // Those after it with no '}' of its own to come.
    dump = parse_src(&a, "f :: () {\n    g();\n\nh :: () { }\nm :: () {\n    k();\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(proc f (params) (block (call g)))\n(proc h (params) (block))\n"
                    "(proc m (params) (block (call k)))\n");
    // When the statement it was pasted into then fails, the recovery passes
    // over it, and the body goes on after that statement. What was pasted next
    // to it is kept too.
    dump = parse_src(&a,
                     "f :: () {\n    if n == {\n    case 1;\n        k();\ng :: () { }\n        k();\n    } else { }\n"
                     "    k();\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "5:1: expected '}', found identifier 'g'\n"
                      "7:7: a switch takes no else; its 'case;' runs when no case does\n");
    CHECK_STR(dump, "(proc f (params) (block (error) (call k)))\n(proc g (params) (block))\n(proc m (params) (block))\n");
    dump = parse_src(&a, "f :: () {\n    if n == {\n    case 1;\n        k();\ng :: () { }\n        #through;\n"
                         "        k();\n    }\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "5:1: expected '}', found identifier 'g'\n6:9: #through must be its case's last statement\n");
    CHECK_STR(dump, "(proc f (params) (block (error)))\n(proc g (params) (block))\n(proc m (params) (block))\n");
    dump = parse_src(&a, "f :: () {\n    #if A {\n        k();\nN :: 4;\ng :: () { }\n        k();\nh :: () { }\n"
                         "        k();\n    } else foo { }\n    k();\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'N'\n6:10: expected '::', found '('\n"
                      "8:10: expected '::', found '('\n");
    dump = parse_src(&a, "f :: () {\n    #if A {\n        k();\nN :: 4;\ng :: () { }\n        k();\n    } else foo { }\n"
                         "    k();\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'N'\n7:12: expected '{', found identifier 'foo'\n");
    CHECK_STR(dump, "(proc f (params) (block (error (might_declare)) (call k)))\n(const N (int 4))\n"
                    "(proc g (params) (block))\n(proc m (params) (block))\n");
    // A #load there is read, so the program lacks no file.
    CHECK_STR(check_source(&a,
                           "main :: () {\n    if true {\n#load \"x.rig\";\nh :: () { }\n    } else 5;\n    nope();\n}\n"),
              "3:1: expected '}', found directive\n5:12: expected '{', found integer literal\n"
              "6:5: unknown identifier 'nope'\n");
    // But when it goes back to a line before it, and the body comes to it
    // again, that ends there, and the top level goes on at it, once.
    dump = parse_src(&a,
                     "f :: () {\n    if a {\n        k();\n    }\n    else\n    if b {\n        k();\nN :: 4;\ng :: () { }\n"
                     "        k();\n    } else 5;\n    k();\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "8:1: expected '}', found identifier 'N'\n11:12: expected '{', found integer literal\n"
                      "10:10: expected '::', found '('\n");
    CHECK_STR(dump, "(proc f (params) (block (error) (if (name b) (block (call k)))))\n(const N (int 4))\n"
                    "(proc g (params) (block))\n(broken)\n(proc m (params) (block))\n");
    // In an #if's branch too, where one after a body that isn't indented is
    // read in the branch, and one after an indented one after the #if.
    dump = parse_src(&a,
                     "#if A {\n    f :: () {\n        if a { }\n        else\n        if b {\ng :: () { }\n"
                     "        } else 5;\n    }\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "6:1: expected '}', found identifier 'g'\n7:16: expected '{', found integer literal\n");
    CHECK_STR(dump, "(broken)\n(proc m (params) (block))\n");
    dump = parse_src(&a,
                     "#if A {\n    f :: () {\n        k();\ng :: () { }\n        k();\n    }\n"
                     "f2 :: () {\n    k();\nh :: () { }\n    k();\n}\n}\nm :: () { }\n",
                     &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'g'\n9:1: expected '}', found identifier 'h'\n");
    CHECK_STR(dump, "(#if (name A) (block (proc f (params) (block (call k) (call k))) "
                    "(proc f2 (params) (block (call k) (call k))) (proc h (params) (block))))\n"
                    "(proc g (params) (block))\n(proc m (params) (block))\n");
    // Those of a later body or type are then its own again.
    dump = parse_src(&a,
                     "f :: () {\n    if a {\n        k();\n    }\n    else\n    if b {\n        k();\ng :: () { }\n"
                     "        k();\n    } else 5;\n}\n"
                     "f2 :: () {\n    k();\nh :: () { }\n    k();\n}\n"
                     "S :: struct {\n    a: int;\ni :: () { }\n    b: int;\n}\n",
                     &errors);
    CHECK_STR(errors, "8:1: expected '}', found identifier 'g'\n10:12: expected '{', found integer literal\n"
                      "9:10: expected '::', found '('\n14:1: expected '}', found identifier 'h'\n"
                      "19:1: expected '}', found identifier 'i'\n");
    CHECK_STR(dump, "(proc f (params) (block (error) (if (name b) (block (call k)))))\n(proc g (params) (block))\n"
                    "(broken)\n(proc f2 (params) (block (call k) (call k)))\n(proc h (params) (block))\n(broken S)\n"
                    "(proc i (params) (block))\n");
    // When a pasted one's own body ends at the next, that is read next, with
    // nothing declared after them too.
    CHECK_STR(check_source(&a,
                           "main :: () { f(1); g(); h(); }\nf :: (n: int) {\n    x := n;\n"
                           "g :: () { if true { x = .1, 2}; }\nh :: () { q: int = \"h\"; }\n    x = 2;\n}\n"),
              "4:1: expected '}', found identifier 'g'\n4:25: expected an expression, found '.'\n"
              "5:1: expected '}', found identifier 'h'\n"
              "5:20: a value of type 'string' doesn't convert to 'int' implicitly\n");
    // One read on past the body it's in ends at the next declaration, as one
    // never closed does, and that is read once.
    dump = parse_src(&a,
                     "f :: () {\n    x();\ng :: () { if a { if a { x = .1, 2}; x = .1, 2}; }\n    x();\n}\n"
                     "k :: () { }\n}\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'g'\n3:29: expected an expression, found '.'\n"
                      "3:41: expected an expression, found '.'\n"
                      "6:1: expected '}', found identifier 'k'\n7:1: expected identifier, found '}'\n");
    CHECK(contains(dump, "\n(proc k (params) (block))\n(broken)\n"));
    CHECK(!contains(dump, "(proc k (params) (block))\n(proc k "));
    // One with a literal's '{' missing in it goes on past that literal's '}':
    // the body ends at it, and nothing is said twice.
    CHECK_STR(check_source(&a,
                           "g :: (v: int) { }\nmain :: () {\n    a := 1;\nhelper :: () { if a > 1 { g(.1, 2}); }\n"
                           "    nope(a);\n    b: int = \"x\";\n}\n"),
              "4:1: expected '}', found identifier 'helper'\n4:19: unknown identifier 'a'\n"
              "4:29: expected an expression, found '.'\n5:5: unknown identifier 'nope'\n"
              "5:10: unknown identifier 'a'\n6:14: a value of type 'string' doesn't convert to 'int' implicitly\n");
    CHECK_STR(check_source(&a,
                           "g :: (v: V) { }\nV :: struct { a: int; b: int; }\nmain :: () {\n    a := 1;\n"
                           "helper :: () {\n    g(V.1, 2});\n    q: int = \"x\";\n}\n    a = 2;\n}\n"),
              "5:1: expected '}', found identifier 'helper'\n6:9: expected a field's name, found integer literal\n"
              "7:14: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "9:7: expected '::', found '='\n");
    CHECK_STR(check_source(&a,
                           "g :: (v: V) { }\nV :: struct { a: int; b: int; }\nmain :: () {\n    a := 1;\n"
                           "helper :: () {\n    v := V.1, 2};\n    g(v);\n}\n    a = 2;\n}\n"),
              "5:1: expected '}', found identifier 'helper'\n6:12: expected a field's name, found integer literal\n"
              "9:7: expected '::', found '='\n");
    // One with a '{' missing in it ends further on than its first '}' that
    // leaves none open, so the body ends at it, and it's read once.
    CHECK_STR(check_source(&a,
                           "f :: (n: int) {\n    g(n);\n\ng :: (n: int) {\n    if n > 2\n        f(n);\n    }\n"
                           "    b: int = \"real\";\n}\nmain :: () { f(1); g(2); }\n"),
              "4:1: expected '}', found identifier 'g'\n6:9: expected '{', found identifier 'f'\n"
              "8:14: a value of type 'string' doesn't convert to 'int' implicitly\n");
    // The procedure it was pasted into has a syntax error: it needs no return
    // and never runs while compiling, and a generic one makes no instance.
    static const char *const BROKEN[] = {
        "f :: () -> int {\n    x := 1;\nh :: () { }\n    x = 2;\n}\nmain :: () { f(); }\n",
        "f :: () -> int {\n    x := 0;\nh :: () { }\n    return 1 / x;\n}\nN :: #run f();\nmain :: () { }\n",
        "f :: ($n: int) -> int {\n    m := n;\nh :: () { }\n    x: string = n;\n    return 1;\n}\nmain :: () { f(3); }\n",
    };
    for (s64 i = 0; i < (s64)(sizeof BROKEN / sizeof BROKEN[0]); i++) {
        CHECK_STR(check_source(&a, BROKEN[i]), "3:1: expected '}', found identifier 'h'\n");
    }
    // Both bodies are checked, and what is declared there is declared.
    CHECK_STR(check_source(&a,
                           "f :: () {\n    x := 1;\nh :: () { q: int = \"h\"; }\n    y: string = x;\n}\n"
                           "main :: () { f(); h(); nope(); }\n"),
              "3:1: expected '}', found identifier 'h'\n"
              "3:20: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "4:17: a value of type 'int' doesn't convert to 'string' implicitly\n"
              "6:24: unknown identifier 'nope'\n");
    arena_free(&a);
}

TEST(a_declaration_written_as_in_c_keeps_its_name) {
    // Each is one error, and its uses say nothing (issue #427).
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "struct Box { n: int; }\nint counter = 5;\nvoid f(int a) { }\n"
                           "Pair (T: Type) :: struct { a: T; }\nLIMIT :: 3;\n"
                           "main :: () { b: Box; b.n = 1; counter = 2; f(1); p: Pair(int); p.a = LIMIT; nope(); }\n"),
              "1:1: expected identifier, found 'struct'\n"
              "2:5: expected '::', found identifier 'counter'\n"
              "3:6: expected '::', found identifier 'f'\n"
              "4:6: expected '::', found '('\n"
              "6:77: unknown identifier 'nope'\n");
    static const char *const DECLARATIONS[] = {
        "enum N { A, B };",       "union N { int a; float b; };",         "typedef struct { int a; } N;",
        "typedef int N;",         "typedef struct N { int a; } N;",       "static const int N = 3;",
        "const char *N;",         "int N[3];",                            "int a, N;",
        "static int N(int a);",   "const char *N(void)\n{\n}",            "type N struct {\n    a int\n}",
        "func N(a int) int {\n}", "fn N(a: int) -> int { return a; }",    "N (a: int) -> int { return a; }",
        "N (a: int) :: enum {\n}", "class N {\n}",                         "N (a: int) { }",
        "enum_flags N { A; B; }",  "N (cb: (a: int), T: Type) :: struct { a: T; }",
    };
    for (s64 i = 0; i < (s64)(sizeof DECLARATIONS / sizeof DECLARATIONS[0]); i++) {
        // Alone, and right after another mistake of the kind.
        for (s64 twice = 0; twice < 2; twice++) {
            String source = string_printf(&a, "%s%s\nmain :: () { N(1); x := N; y: N; nope(); }\n",
                                          twice ? "int first = 1;\n" : "", DECLARATIONS[i]);
            String errors = check_source(&a, (const char *)source.data);
            CHECK_EQ(count_lines(errors), 2 + twice);
            CHECK(contains(errors, ": unknown identifier 'nope'\n"));
        }
    }
    // Right where the declaration before it stopped, its ';' forgotten.
    CHECK_STR(check_source(&a, "x :: 5\nint N = 3;\nmain :: () { y := N; }\n"),
              "2:1: expected ';', found identifier 'int'\n2:5: expected '::', found identifier 'N'\n");
    // A stray call or a product declares nothing, nor does what follows a C
    // declaration's words, but for a typedef's.
    CHECK_STR(check_source(&a, "g(1);\nmain :: () { g(1); }\n"),
              "1:2: expected '::', found '('\n2:14: unknown identifier 'g'\n");
    CHECK_STR(check_source(&a, "g * 2;\nmain :: () { g(1); }\n"),
              "1:3: expected '::', found '*'\n2:14: unknown identifier 'g'\n");
    CHECK_STR(check_source(&a, "int x = nope;\nmain :: () { nope(); }\n"),
              "1:5: expected '::', found identifier 'x'\n2:14: unknown identifier 'nope'\n");
    // A built-in type's name is none it declares.
    CHECK_STR(check_source(&a, "int counter = 5;\nmain :: () { counter = 1; int = 3; }\n"),
              "1:5: expected '::', found identifier 'counter'\n2:27: 'int' is a type, not a value\n");
    arena_free(&a);
}

TEST(a_declaration_in_column_1_inside_a_type) {
    // A declaration pasted in column 1 between a type's fields ends the type,
    // "expected '}'", and is read; the rest of the type, up to its '}' at the
    // column its line begins at, is passed over, silently (issue #403).
    // Those pasted right after it are read too (issue #428); one further on,
    // or a '}' elsewhere, leaves it to the top level.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a, "S :: struct {\n    a: int;\nf :: () { g(); }\n    b: int;\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump, "(broken S)\n(proc f (params) (block (call g)))\n(proc h (params) (block))\n");
    // The declaration's braces on lines of their own don't end the search.
    dump = parse_src(&a, "S :: struct {\n    a: int;\nf :: ()\n{\n    g();\n}\n    b: int;\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump, "(broken S)\n(proc f (params) (block (call g)))\n(proc h (params) (block))\n");
    dump = parse_src(&a, "#if A {\n    E :: enum {\n        X;\n#run g();\n        Y;\n    }\n    h :: () { }\n}\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found directive\n");
    CHECK_STR(dump, "(#if (name A) (block (broken E) (proc h (params) (block))))\n(run (call g))\n");
    // Its '}' missing: the next one is the branch's.
    dump = parse_src(&a, "#if A {\nS :: struct {\n    a: int;\nf :: () { }\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "4:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump, "(#if (name A) (block (broken S) (proc f (params) (block))))\n(proc h (params) (block))\n");
    dump = parse_src(&a, "S :: struct {\nf :: () { }\nh :: () { }\n}\n", &errors);
    CHECK_STR(errors, "2:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump, "(broken S)\n(proc f (params) (block))\n(proc h (params) (block))\n");
    dump = parse_src(&a, "S :: struct {\n    union {\nf :: () { }\n        a: int;\n    };\n    b: int;\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    dump = parse_src(&a, "S :: struct {\n    union { a: int; };\nf :: () { }\n    b: int;\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    dump = parse_src(&a, "S :: struct {\nf :: () { }\n    a: int;\nh :: () { }\n}\n", &errors);
    CHECK_STR(errors, "2:1: expected '}', found identifier 'f'\n5:1: expected identifier, found '}'\n");
    // So does a declaration no type holds, indented or on the first one's line:
    // passed over, its errors would be hidden and its uses unknown. An enum's
    // members have values.
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { }\n\n    g :: () { q: int = \"e1\"; }\n    b: int;\n}\n"
                           "main :: () { f(); g(); }\n"),
              "3:1: expected '}', found identifier 'f'\n"
              "5:24: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "7:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    union {\nf :: () { }\n        a: int;\n    };\n"
                           "    g :: () { x: int = \"a\"; }\n}\nmain :: () { f(); g(); }\n"),
              "3:1: expected '}', found identifier 'f'\n5:5: expected identifier, found '}'\n"
              "6:24: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "7:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    union {\nf :: () { }\n        a: int;\n    };\n"
                           "    operator + :: (a: T, b: T) -> T { return 1; }\n}\nT :: struct { a: int; }\n"
                           "main :: () { f(); t: T; t = t + t; }\n"),
              "3:1: expected '}', found identifier 'f'\n5:5: expected identifier, found '}'\n"
              "6:46: a value of type 'int' doesn't convert to 'T' implicitly\n"
              "7:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { } g :: () { }\n    T :: struct { n: int; }\n"
                           "    N :: 5;\n    b: int;\n}\nmain :: () { f(); g(); t: T; t.n = N; }\n"),
              "3:1: expected '}', found identifier 'f'\n7:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { }\n    N :: 5;\n}\nmain :: () { x: int = N; }\n"),
              "3:1: expected '}', found identifier 'f'\n5:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { } y: int = 3;\n    b: int;\n}\n"
                           "main :: () { f(); y = 1; }\n"),
              "3:1: expected '}', found identifier 'f'\n");
    // A constant or a global there is no field, and the top level's.
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nN :: 4;\n    b: int;\n}\n"
                           "main :: () { n := N; s: S; s.b = \"b\"; q: int = \"e\"; }\n"),
              "3:3: expected ':', found '::'\n"
              "6:48: a value of type 'string' doesn't convert to 'int' implicitly\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\ny: int = 1;\n    b: int;\n}\nmain :: () { y = \"e\"; }\n"),
              "3:8: expected ';', found '='\n"
              "6:18: a value of type 'string' doesn't convert to 'int' implicitly\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\ny := 1;\n    b: int;\n}\nmain :: () { y = \"e\"; }\n"),
              "3:3: expected ':', found ':='\n"
              "6:18: a value of type 'string' doesn't convert to 'int' implicitly\n");
    // The '}' missing before it.
    CHECK_STR(check_source(&a, "S :: struct {\n    a: int;\n\nN :: 4;\nmain :: () { n := N; }\n"),
              "4:3: expected ':', found '::'\n");
    CHECK_STR(check_source(&a, "S :: struct {\n    a: int;\n\ny := 4;\nmain :: () { n := y; }\n"),
              "4:3: expected ':', found ':='\n");
    // An anonymous member's '}' isn't the type's.
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    struct {\n        c: int;\nN :: 4;\n    };\nmain :: () { n := N; }\n"),
              "4:3: expected ':', found '::'\n5:5: expected identifier, found '}'\n");
    // Nor an #if's branch's.
    dump = parse_src(&a, "#if A {\n    S :: struct {\n        a: int;\nN :: 4;\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "4:3: expected ':', found '::'\n");
    CHECK_STR(dump, "(#if (name A) (block (broken S) (const N (int 4))))\n(proc h (params) (block))\n");
    // But not one in a type written unindented, before any field, indented, or
    // with another further on.
    CHECK_STR(check_source(&a, "S :: struct {\na: int;\nb: int = 1;\nc: int;\n}\nmain :: () { s: S; b = 1; }\n"),
              "3:8: expected ';', found '='\n6:20: unknown identifier 'b'\n");
    CHECK_STR(check_source(&a,
                           "E :: struct { n: int; }\ncount: int = 3;\n"
                           "S :: struct {\nusing e: E;\ncount: int = 0;\nm: int;\n}\n"
                           "main :: () { s: S; s.m = 1; count = 2; m = 4; }\n"),
              "5:12: expected ';', found '='\n8:40: unknown identifier 'm'\n");
    CHECK_STR(check_source(&a, "S :: struct {\n    a: int;\nb: int\n    c: int;\n}\nmain :: () { b = 1; }\n"),
              "4:5: expected ';', found identifier 'c'\n6:14: unknown identifier 'b'\n");
    CHECK_STR(check_source(&a, "S :: struct {\n    a: int;\n\nint b = 4;\nmain :: () { b = 1; }\n"),
              "4:5: expected ':', found identifier 'b'\n5:14: unknown identifier 'b'\n");
    CHECK_STR(check_source(&a, "S :: struct {\nN :: 4;\n    b: int;\n}\nmain :: () { n := N; }\n"),
              "2:3: expected ':', found '::'\n5:19: unknown identifier 'N'\n");
    CHECK_STR(check_source(&a, "S :: struct {\n    a: int;\n    n: int = 4;\nmain :: () { n = 1; }\n"),
              "3:12: expected ';', found '='\n4:14: unknown identifier 'n'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nN :: 4;\n    b: int;\nM :: 5;\n    c: int;\n}\n"
                           "main :: () { n := N; m := M; }\n"),
              "3:3: expected ':', found '::'\n8:19: unknown identifier 'N'\n8:27: unknown identifier 'M'\n");
    dump = parse_src(&a, "S :: struct {\nf :: () { }\n    #if A {\n        g :: () { }\n    }\n}\n", &errors);
    CHECK_STR(errors, "2:1: expected '}', found identifier 'f'\n6:1: expected identifier, found '}'\n");
    CHECK_STR(dump, "(broken S)\n(proc f (params) (block))\n(#if (name A) (block (proc g (params) (block))))\n(broken)\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { }\n"
                           "    operator + :: (a: S, b: S) -> int { return \"e\"; }\n}\nmain :: () { f(); }\n"),
              "3:1: expected '}', found identifier 'f'\n"
              "4:48: a value of type 'string' doesn't convert to 'int' implicitly\n"
              "5:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "E :: enum {\n    X;\nf :: () { }\n    Y :: 5;\n    Z :: (1 << 2);\n}\n"
                           "main :: () { f(); }\n"),
              "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(check_source(&a,
                           "E :: enum {\n    X;\nf :: () { }\n    g :: () { }\n}\nmain :: () { f(); g(); }\n"),
              "3:1: expected '}', found identifier 'f'\n5:1: expected identifier, found '}'\n");
    CHECK_STR(check_source(&a,
                           "E :: enum_flags {\n    X;\nf :: () { }\n    Y :: 4;\n}\nmain :: () { f(); }\n"),
              "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(check_source(&a,
                           "E :: enum {\n    X;\nf :: () { }\n    T :: struct { q: int = \"e\"; }\n}\n"
                           "main :: () { f(); }\n"),
              "3:1: expected '}', found identifier 'f'\n"
              "4:26: expected ';', found '='\n");
    // The type may begin after other tokens on its line, whose column its '}'
    // is in.
    parse_src(&a, "#if true { S :: struct {\n    a: int;\nf :: () { }\n    b: int;\n}\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    // A #load or an #import passed over names a file the program lacks, so a
    // name it might declare isn't said to be unknown.
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { }\n    #load \"x.rig\";\n    b: int;\n}\n"
                           "main :: () { f(); in_x(); }\n"),
              "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(check_source(&a,
                           "S :: struct {\n    a: int;\nf :: () { }\n    #import \"m\";\n    b: int;\n}\n"
                           "main :: () { f(); b: Box; }\n"),
              "3:1: expected '}', found identifier 'f'\n");
    // A constant or an #if in the declaration's own body is its own; a line in
    // column 1 there ends the search all the same.
    dump = parse_src(&a,
                     "S :: struct {\n    a: int;\nf :: () {\n    N :: 5;\n    #if A { x := 1; }\n}\n    b: int;\n}\n"
                     "h :: () { }\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n");
    CHECK_STR(dump,
              "(broken S)\n(proc f (params) (block (const N (int 5)) (#if (name A) (block (var x _ (int 1))))))\n"
              "(proc h (params) (block))\n");
    parse_src(&a, "S :: struct {\n    a: int;\nf :: () {\ng();\n}\n    b: int;\n}\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n7:1: expected identifier, found '}'\n");
    // One whose end isn't known, its '}' indented or a ')' missing in it, is read
    // alone, and the rest of the type passed over; after two, the type ends.
    dump = parse_src(&a, "S :: struct {\n    a: int;\nT :: struct\n    {\n    n: int;\n    }\n    b: int;\n}\nk :: () { }\n",
                     &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'T'\n");
    CHECK_STR(dump, "(broken S)\n(struct T (n int))\n(proc k (params) (block))\n");
    dump = parse_src(&a, "S :: struct {\n    a: int;\nf :: () {\n    g(;\n}\n    b: int;\n}\nk :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'f'\n4:7: expected an expression, found ';'\n");
    CHECK_STR(dump, "(broken S)\n(proc f (params) (block (error)))\n(proc k (params) (block))\n");
    parse_src(&a, "S :: struct {\nT :: struct {\n    n: int; }\nf :: () { }\n    b: int;\n}\n", &errors);
    CHECK_STR(errors, "2:1: expected '}', found identifier 'T'\n6:1: expected identifier, found '}'\n");
    // One that is broken itself may run on past the type's '}': the parser
    // doesn't go back to it.
    dump = parse_src(&a, "S :: struct {\n    a: int;\nh :: () -> (\n    b: int;\n}\n+ 2;\nk :: () { }\n", &errors);
    CHECK_STR(errors, "3:1: expected '}', found identifier 'h'\n4:6: expected ')', found ':'\n");
    CHECK_STR(dump, "(broken S)\n(broken h)\n(proc k (params) (block))\n");
    arena_free(&a);
}

TEST(top_level_if_with_a_broken_condition_and_its_brace) {
    // The '{' of a top-level #if's branch begins the next line even with a
    // '(' left open in the condition, and no operator's declaration has a
    // '{' after 'operator' (issue #414): the #if is given up whole.
    Arena a = arena_make();
    String errors;
    String dump = parse_src(&a, "#if x := f(1\n{\n    f :: () { }\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '{', found ':='\n");
    CHECK_STR(dump, "(broken)\n(proc h (params) (block))\n");
    dump = parse_src(&a, "#if A operator {\n    f :: () { }\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '{', found 'operator'\n");
    CHECK_STR(dump, "(broken)\n(proc h (params) (block))\n");
    // Its '{' forgotten, after a statement and the ';' that ends its line too:
    // the lines right of it are its branch.
    dump = parse_src(&a, "#if x := f();\n    + 2;\n}\nh :: () { }\n", &errors);
    CHECK_STR(errors, "1:7: expected '{', found ':='\n");
    CHECK_STR(dump, "(broken)\n(proc h (params) (block))\n");
    arena_free(&a);
}

TEST(body_recovery_finds_the_block_of_a_header_missing_its_brace) {
    // A header whose '{' is missing, nothing after it on its line, takes the
    // lines right of it as its block, up to a '}' at its column, so that '}'
    // doesn't close the body and the statements after it are the body's. The
    // block is read, and an if's elses, when the next line is a statement;
    // an #if's is given up with it, and a switch's, whose cases may be at
    // its column too. With no such '}', the next line at or left of the
    // header ends its block, but an else: that's C's if with no braces, given
    // up whole.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"if n > 2\n        return 1;\n    }\n    y := 2;",
         "(block (if (error) (block (return (int 1)))) (var y _ (int 2)))",
         "3:9: expected '{', found 'return'\n"},
        {"if n >\n        return 1;\n    }\n    y := 2;",
         "(block (if (error (name n)) (block (return (int 1)))) (var y _ (int 2)))",
         "3:9: expected an expression, found 'return'\n"},
        {"while n > 0\n        n -= 1;\n    }\n    y := 2;",
         "(block (while (error) (block (assign -= (name n) (int 1)))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'n'\n"},
        {"push_context c\n        g();\n    }\n    y := 2;",
         "(block (push_context (error) (block (call g))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"while n >\n        return;\n    }\n    y := 2;",
         "(block (while (error (name n)) (block (return))) (var y _ (int 2)))",
         "3:9: expected an expression, found 'return'\n"},
        {"push_context c +\n        return;\n    }\n    y := 2;",
         "(block (push_context (error (name c)) (block (return))) (var y _ (int 2)))",
         "3:9: expected an expression, found 'return'\n"},
        // One that fails on its second line has it on the third.
        {"if n >\n            2 3\n        g();\n    }\n    y := 2;",
         "(block (if (error) (block (call g))) (var y _ (int 2)))",
         "3:15: expected '{', found integer literal\n"},
        {"if n > 0 {\n    } else\n        g();\n    }\n    y := 2;",
         "(block (if (binary > (name n) (int 0)) (block) (if (error) (block (call g)))) (var y _ (int 2)))",
         "4:9: expected '{', found identifier 'g'\n"},
        // A '}' too many in the header.
        {"if n } == 2 {\n        g();\n    }\n    y := 2;",
         "(block (if (error) (block (call g))) (var y _ (int 2)))",
         "2:10: expected '{', found '}'\n"},
        // An #if's else, whose '}' doesn't close the body either.
        {"#if A {\n    } else\n        g();\n    }\n    y := 2;", "(block (error (might_declare)) (var y _ (int 2)))",
         "4:9: expected '{', found identifier 'g'\n"},
        // After a statement written before the condition too (issue #381).
        {"if x := f(); x > 0\n        g(x);\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (call g (name x)))) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"for i := 0; i < 9; i += 1\n        g(i);\n    }\n    y := 2;",
         "(block (for it (error (declares i)) (block (call g (name i)))) (var y _ (int 2)))",
         "2:11: expected ':' after the iterator's name, as in for i: 0..9\n"},
        // A for's header ends before the block, so no name of the block's is
        // taken for one of a list there, nor for what follows a name.
        {"for i: n\n        g(n);\n    }\n    y := 2;",
         "(block (for i (error) (block (call g (name n)))) (var y _ (int 2)))",
         "3:9: expected '..' or the loop's '{', found identifier 'g'\n"},
        {"for v,\n        a, b = f();\n    }\n    y := 2;",
         "(block (for it (error (declares v)) (block (assign = ((name a) (name b)) (call f)))) (var y _ (int 2)))",
         "2:10: expected ':' after the iterator's name, as in for i: 0..9\n"},
        // A name before an '=' in the header may be a typo for '==', with no
        // ';' in the header, though its block has one: it declares none, nor
        // does the block's '='.
        {"if *n = 4\n        a, x = f();\n    }\n    y := 2;",
         "(block (if (error) (block (assign = ((name a) (name x)) (call f)))) (var y _ (int 2)))",
         "2:11: expected '{', found '='\n"},
        // Its elses, in either style.
        {"if n > 2\n        g();\n    } else if m {\n        h();\n    } else {\n    }\n    y := 2;",
         "(block (if (error) (block (call g)) (if (name m) (block (call h)) (block))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"if n > 2\n        g();\n    }\n    else if m\n    {\n        h();\n    }\n    else\n    {\n    }\n    y := 2;",
         "(block (if (error) (block (call g)) (if (name m) (block (call h)) (block))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        // Its '}' is one to come, so the else shows that the inner if's is
        // forgotten.
        {"if x := f(); x > 0\n        while m {\n            if n > 2 {\n                g();\n        }\n"
         "    } else {\n        h();\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (while (name m) (block (if (binary > (name n) (int 2)) (block (call "
         "g)))))) (block (call h))) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n7:7: expected '}', found 'else'\n"},
        // Not after a literal's '{' left open, whose lines may go on with it.
        {"if n S.{ 1\n    { g(); }\n    }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:10: expected '{', found identifier 'S'\n"},
        // An else of an if in the block is its own, also left of that if; any
        // other there with a '}' before it is itself the mistake.
        {"if n > 2\n            if m { g(); }\n        else { h(); }\n    y := 2;",
         "(block (if (error) (block (if (name m) (block (call g)) (block (call h))))) (var y _ (int 2)))",
         "3:13: expected '{', found 'if'\n"},
        {"while n > 2\n        if m { g(); }\n        else { h(); }\n    }\n    y := 2;",
         "(block (while (error) (block (if (name m) (block (call g)) (block (call h))))) (var y _ (int 2)))",
         "3:9: expected '{', found 'if'\n"},
        {"if n > 2\n        while n > 3 { g(); }\n        else { h(); }\n    }\n    y := 2;",
         "(block (if (error) (block (while (binary > (name n) (int 3)) (block (call g))) (error))) (var y _ (int 2)))",
         "3:9: expected '{', found 'while'\n4:9: expected an expression, found 'else'\n"},
        // Its '}' may be right of the header's column.
        {"if n > 2\n        g();\n        }\n    else {\n        h();\n        }\n    y := 2;",
         "(block (if (error) (block (call g)) (block (call h))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"if m ==\n    case 1; g();\n    case 2; h();\n    }\n    y := 2;", "(block (error (name m)) (var y _ (int 2)))",
         "3:5: expected an expression, found 'case'\n"},
        {"if #complete n\n        g();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"#if A\n        x := 1;\n    }\n    y := 2;", "(block (error (might_declare)) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'x'\n"},
        {"#if x := 1; A\n        x := 1;\n    }\n    y := 2;", "(block (error (declares x) (might_declare)) (var y _ (int 2)))",
         "2:11: expected '{', found ':='\n"},
        {"#if A\n        g();\n    }\n    else #if B\n    {\n    }\n    else\n    {\n    }\n    y := 2;",
         "(block (error (might_declare)) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        // An #if's block may hold an if with an else: only the #if's own else,
        // at its column, ends the first.
        {"#if A\n        if x { h(); } else { h(); }\n    }\n    y := 2;",
         "(block (error (might_declare)) (var y _ (int 2)))",
         "3:9: expected '{', found 'if'\n"},
        {"#if A\n        if x {\n            h();\n        } else {\n            h();\n        }\n    } else {\n"
         "        h();\n    }\n    y := 2;",
         "(block (error (might_declare)) (var y _ (int 2)))",
         "3:9: expected '{', found 'if'\n"},
        // Its '}' forgotten too, before a line at its column, and before the
        // '}' of the block it's in.
        {"if n > 2\n        g();\n    y := 2;", "(block (if (error) (block (call g))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"while m {\n        if n > 2\n            g();\n    }\n    y := 2;",
         "(block (while (name m) (block (if (error) (block (call g))))) (var y _ (int 2)))",
         "4:13: expected '{', found identifier 'g'\n"},
        // With a '(' left open the next line may go on with the header, so
        // nothing of it is read.
        {"while f(1\n        g();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "3:9: expected ')', found identifier 'g'\n"},
        {"while a[1\n        g();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "3:9: expected ']', found identifier 'g'\n"},
        // But a ')' too many leaves none open.
        {"if n > 2)\n        g();\n    }\n    y := 2;", "(block (if (error) (block (call g))) (var y _ (int 2)))",
         "2:13: expected '{', found ')'\n"},
        {"if (n > 2))\n        g();\n    }\n    y := 2;", "(block (if (error) (block (call g))) (var y _ (int 2)))",
         "2:15: expected '{', found ')'\n"},
        // Nor when the line begins with a 'case' or a '{', a block of its own,
        // comes after an '==', or is no statement.
        {"if n > 2\n        ;\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "3:9: expected '{', found ';'\n"},
        {"if n\n        case 1; g();\n        case 2; h();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "3:9: expected '{', found 'case'\n"},
        {"if n == }\n        { g(); }\n    y := 2;",
         "(block (error (name n)) (var y _ (int 2)))",
         "2:13: expected an expression, found '}'\n"},
        {"if n 1 ==\n        g();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "2:10: expected '{', found integer literal\n"},
        {"if x := f(); x > 0\n        && m {\n        g();\n    }\n    y := 2;",
         "(block (error (declares x)) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"if n 2\n        gi);\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "2:10: expected '{', found integer literal\n"},
        // Nor one with the block's '{' before its first ';': the header goes on
        // there. A literal's '{' isn't one.
        {"while g(n) and\n          g(2) { n += 1; }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "2:16: expected '{', found identifier 'and'\n"},
        {"if n > 2\n        v = V.{1}; g();\n    }\n    y := 2;",
         "(block (if (error) (block (assign = (name v) (literal V (int 1))) (call g))) (var y _ (int 2)))",
         "3:9: expected '{', found identifier 'v'\n"},
        // Nor when the statement doesn't begin its line: nothing says whose the
        // next one is.
        {"g(1); if n > 2\n                g(2);\n    y := 2;", "(block (call g (int 1)) (error) (var y _ (int 2)))",
         "3:17: expected '{', found identifier 'g'\n"},
        // A '{' left open on the header's line is no block's; a literal closed
        // there leaves none open, and a ';' in a group ends nothing.
        {"if m; f( {\n        g();\n    }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:9: expected '{', found ';'\n"},
        {"if x := V.{1}; m\n        g();\n    }\n    y := 2;",
         "(block (if (error (declares x)) (block (call g))) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"if n 2 f(1;\n        g();\n    }\n    y := 2;",
         "(block (error) (var y _ (int 2)))",
         "2:10: expected '{', found integer literal\n"},
        // One left open with no ';' before it is a literal's, which the lines
        // after it end: they go with the header.
        {"if x := f(V.{\n        1 }); x > 0 {\n        n = 2;\n    }\n    y := 2;",
         "(block (error (declares x)) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"if x := f(V.{\n        1 }); x > 0\n        n = 2;\n    }\n    y := 2;",
         "(block (error (declares x)) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        {"if n 2 V.{\n        1 }\n        f();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "2:10: expected '{', found integer literal\n"},
        {"if n 2 V.{\n        g();\n    }\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "2:10: expected '{', found integer literal\n"},
        // A '}' on the header's line that nothing there opens is its block's,
        // so the lines after it aren't read as one.
        {"if n > 0 {\n        g(2);\n  if n > }\n        g(3);\n    }\n    y := 2;",
         "(block (if (binary > (name n) (int 0)) (block (call g (int 2)) (error (name n)))) (var y _ (int 2)))",
         "4:10: expected an expression, found '}'\n"},
        // The '{' that begins the next line after a '.' is a literal's.
        {"if x := f(V.\n              { 1 }); x > 0 {\n        h();\n    }\n    y := 2;",
         "(block (error (declares x)) (var y _ (int 2)))",
         "2:10: 'if' takes only a condition; declare 'x' before it\n"},
        // A line that ends with a ';' ended the statement.
        {"if n > 2 g(1);\n    y := 2;", "(block (error) (var y _ (int 2)))",
         "2:14: expected '{', found identifier 'g'\n"},
        // What its block declares is the block's, not declared after it.
        {"if n > 2\n        x := 1;\n    }", "(block (if (error) (block (var x _ (int 1)))))",
         "3:9: expected '{', found identifier 'x'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // The file ends where the block would begin.
    String errors;
    CHECK_STR(lex_and_parse(&a, "f :: () {\n    if n == /* 1 {\n", &errors),
              "(proc f (params) (block (error (name n))))\n");
    CHECK_STR(lex_and_parse(&a, "f :: () {\n    if n > 1 2\n        ", &errors), "(proc f (params) (block (error)))\n");
    CHECK_STR(lex_and_parse(&a, "f :: () {\n    while n = 3\n        if n == /* a\n", &errors),
              "(proc f (params) (block (while (error) (block (error (name n))))))\n");
    arena_free(&a);
}

TEST(body_recovery_ends_a_then_block_at_an_else) {
    // An else where a statement starts, in an if's then block, is that
    // block's '}' forgotten when the '}'s after it are too few: "expected
    // '}'" there, once, and the block ends there, as does each block it's in
    // up to the if's, which takes the else. Any other else is the statement's
    // mistake (body_recovery_counts_the_closes_before_an_else).
    Arena a = arena_make();
    String errors;
    CHECK_STR(body_dump(&a, "if n > 0 {\n        g();\n    else {\n        h();\n    }\n    y := 2;", &errors),
              "(block (if (binary > (name n) (int 0)) (block (call g)) (block (call h))) (var y _ (int 2)))");
    CHECK_STR(errors, "4:5: expected '}', found 'else'\n");
    CHECK_STR(body_dump(&a, "if n > 0 {\n        while x {\n            g();\n    else {\n    }\n    y := 2;", &errors),
              "(block (if (binary > (name n) (int 0)) (block (while (name x) (block (call g)))) (block)) "
              "(var y _ (int 2)))");
    CHECK_STR(errors, "5:5: expected '}', found 'else'\n");
    CHECK_STR(body_dump(&a, "g();\n    else {\n    }\n    y := 2;", &errors),
              "(block (call g) (error) (var y _ (int 2)))");
    CHECK_STR(errors, "3:5: expected an expression, found 'else'\n");
    // So is an else that neither a '{' nor an 'if' follows, nor a '{' on its
    // line: no if's, in a while's block in an if's.
    CHECK_STR(body_dump(&a,
                        "if n > 0 {\n        while x {\n            g();\n        else\n            h();\n"
                        "        }\n    }\n    y := 2;",
                        &errors),
              "(block (if (binary > (name n) (int 0)) (block (while (name x) (block (call g) (error))))) "
              "(var y _ (int 2)))");
    CHECK_STR(errors, "5:9: expected an expression, found 'else'\n");
    // The block ends at the else, which is its end.
    Token_List *list = src("f :: () {\n    if x {\n        g();\n    else {\n    }\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) {
        Ast_Proc *f = file->procs[0];
        CHECK(f->syntax_error);
        Ast_If *branch = (Ast_If *)f->body->statements[0];
        CHECK_EQ(branch->then_block->end.line, 4);
        CHECK_EQ(branch->then_block->end.col, 5);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(body_recovery_ends_a_branch_at_an_else_if_directive) {
    // An `else #if` on the line of a body's #if whose '}' is missing before
    // it (issue #372) ends that branch as an `else {` does: "expected '}'"
    // there, once, and the statements after the chain are the body's. Only
    // with too few '}'s after it to close the blocks around it: with them
    // all there, the else is the mistake, its statement given up alone.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"#if A { a := 1; else #if B { a := 2; }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1))) (#if (name B) (block (var a _ (int 2))))) (var b _ (int 3)))",
         "2:21: expected '}', found 'else'\n"},
        // In an else #if's branch, an else after it.
        {"#if A { } else #if B { a := 1; else #if C { } else { a := 2; }\n    b := 3;",
         "(block (#if (name A) (block) (#if (name B) (block (var a _ (int 1))) (#if (name C) (block) (block (var a _ "
         "(int 2)))))) (var b _ (int 3)))",
         "2:36: expected '}', found 'else'\n"},
        // Its condition on two lines.
        {"#if A { a := 1; else #if B ||\n        C { a := 2; }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1))) (#if (binary || (name B) (name C)) (block (var a _ (int 2))))) "
         "(var b _ (int 3)))",
         "2:21: expected '}', found 'else'\n"},
        // Nested: the innermost #if's, or the outer's once that has its else.
        {"#if A { #if B { g(); else #if C { h(); } }\n    b := 3;",
         "(block (#if (name A) (block (#if (name B) (block (call g)) (#if (name C) (block (call h)))))) (var b _ (int "
         "3)))",
         "2:26: expected '}', found 'else'\n"},
        {"#if A { #if B { } else { } else #if C { h(); }\n    b := 3;",
         "(block (#if (name A) (block (#if (name B) (block) (block))) (#if (name C) (block (call h)))) (var b _ (int "
         "3)))",
         "2:32: expected '}', found 'else'\n"},
        // In an if's block, whose else takes no #if: its '#' is a mistake too.
        {"if x { g(); else #if B { h(); }\n    b := 3;",
         "(block (if (name x) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))",
         "2:17: expected '}', found 'else'\n2:22: expected '{', found directive\n"},
        // In a while's block in an #if's: both '}'s missing, or only the
        // while's, whose block ends, the else then the #if's block's mistake.
        {"#if A { while x { g(); else #if B { h(); }\n    b := 3;",
         "(block (#if (name A) (block (while (name x) (block (call g)))) (#if (name B) (block (call h)))) (var b _ (int "
         "3)))",
         "2:28: expected '}', found 'else'\n"},
        {"#if A { while x { g(); else #if B { h(); } }\n    b := 3;",
         "(block (#if (name A) (block (while (name x) (block (call g))) (error))) (var b _ (int 3)))",
         "2:28: expected '}', found 'else'\n"},
        // Every '}' there, and in no if's block.
        {"#if A { a := 1; else #if B { a := 2; } }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1)) (error))) (var b _ (int 3)))",
         "2:21: expected an expression, found 'else'\n"},
        {"g(); else #if B { a := 2; }\n    b := 3;", "(block (call g) (error) (var b _ (int 3)))",
         "2:10: expected an expression, found 'else'\n"},
        // Every '}' there, after an #if closed inside the branch: it no longer
        // counts.
        {"#if A { #if B { } g(); else #if C { h(); } }\n    b := 3;",
         "(block (#if (name A) (block (#if (name B) (block)) (call g) (error))) (var b _ (int 3)))",
         "2:28: expected an expression, found 'else'\n"},
        // Under a defer, a block with no '}' of its own: it isn't counted, so
        // with every '}' there the else is the mistake, and with one missing
        // it's the #if's. Nor is a defer before it.
        {"defer { #if A { g(); else #if B { h(); } } }\n    b := 3;",
         "(block (defer (block (#if (name A) (block (call g) (error))))) (var b _ (int 3)))",
         "2:26: expected an expression, found 'else'\n"},
        {"defer { #if A { g(); else #if B { h(); } }\n    b := 3;",
         "(block (defer (block (#if (name A) (block (call g)) (#if (name B) (block (call h)))))) (var b _ (int 3)))",
         "2:26: expected '}', found 'else'\n"},
        {"defer g(); #if A { g(); else #if B { h(); }\n    b := 3;",
         "(block (defer (call g)) (#if (name A) (block (call g)) (#if (name B) (block (call h)))) (var b _ (int 3)))",
         "2:29: expected '}', found 'else'\n"},
        // Another directive after the else, with a '}' missing: no #if's.
        {"#if A { g(); else #run h();\n    b := 3;", "(block (#if (name A) (block (call g) (error) (var b _ (int 3)))))",
         "2:18: expected an expression, found 'else'\n5:1: expected '}', found end of file\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    String errors;
    // A '}' too many in a later procedure makes up for the missing one in the
    // count to the end of the file; the count before that procedure doesn't.
    CHECK_STR(parse_src(&a,
                        "f :: () {\n    #if A {\n        a := 1;\n    else #if B {\n        a := 2;\n    }\n"
                        "    b := 3;\n}\ng :: () {\n    }\n}\n",
                        &errors),
              "(proc f (params) (block (#if (name A) (block (var a _ (int 1))) (#if (name B) (block (var a _ (int 2))))) "
              "(var b _ (int 3))))\n(proc g (params) (block))\n(broken)\n");
    CHECK_STR(errors, "4:5: expected '}', found 'else'\n11:1: expected identifier, found '}'\n");
    // In a procedure in a top-level #if's branch, whose braces count too.
    CHECK_STR(parse_src(&a, "#if A {\nf :: () {\n    #if B { g(); else #if C { h(); }\n}\n} else {\n}\nN :: 1;\n", &errors),
              "(#if (name A) (block (proc f (params) (block (#if (name B) (block (call g)) (#if (name C) (block (call "
              "h))))))) (block))\n(const N (int 1))\n");
    CHECK_STR(errors, "3:18: expected '}', found 'else'\n");
    // A block comment never closed may hold the '}': none is said missing.
    lex_and_parse(&a, "f :: () {\n    #if B { g(); else #if C { h(); } /* }\n}\n", &errors);
    CHECK_STR(errors, "2:38: unterminated block comment\n2:18: expected an expression, found 'else'\n");
    arena_free(&a);
}

TEST(body_recovery_gives_an_else_to_the_if_it_fits) {
    // An else right after a block of an if or an #if inside a then block whose
    // '}' was forgotten (issue #378): what follows it tells whose it is, as an
    // if takes no `else #if` and an #if no `else if`, or else the column its
    // line begins at. Only with too few '}'s after it to close the blocks
    // around it.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"#if A {\n        if x {\n            g();\n        }\n    else #if B {\n        h();\n    }\n    b := 3;",
         "(block (#if (name A) (block (if (name x) (block (call g)))) (#if (name B) (block (call h)))) (var b _ "
         "(int 3)))",
         "6:5: expected '}', found 'else'\n"},
        // The same on one line: the column says nothing.
        {"#if A { if x { g(); } else #if B { h(); }\n    b := 3;",
         "(block (#if (name A) (block (if (name x) (block (call g)))) (#if (name B) (block (call h)))) (var b _ "
         "(int 3)))",
         "2:27: expected '}', found 'else'\n"},
        {"if x {\n        #if A {\n            g();\n        }\n    else if y {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (#if (name A) (block (call g)))) (if (name y) (block (call h)))) (var b _ "
         "(int 3)))",
         "6:5: expected '}', found 'else'\n"},
        {"if x { #if A { g(); } else if y { h(); }\n    b := 3;",
         "(block (if (name x) (block (#if (name A) (block (call g)))) (if (name y) (block (call h)))) (var b _ "
         "(int 3)))",
         "2:27: expected '}', found 'else'\n"},
        // An `else {` either could take: the outer's by its column, the inner's
        // on the line of the inner one's '}', or right of it.
        {"#if A {\n        if x {\n            g();\n        }\n    else {\n        h();\n    }\n    b := 3;",
         "(block (#if (name A) (block (if (name x) (block (call g)))) (block (call h))) (var b _ (int 3)))",
         "6:5: expected '}', found 'else'\n"},
        {"if x {\n        if y {\n            g();\n        }\n    } else {\n        h();\n    b := 3;",
         "(block (if (name x) (block (if (name y) (block (call g)))) (block (call h))) (var b _ (int 3)))",
         "8:5: expected '}', found identifier 'b'\n"},
        {"#if A {\n        if x {\n            g();\n        } else {\n            h();\n        }\n    else {\n     "
         "   h();\n    }\n    b := 3;",
         "(block (#if (name A) (block (if (name x) (block (call g)) (block (call h)))) (block (call h))) (var b "
         "_ (int 3)))",
         "8:5: expected '}', found 'else'\n"},
        // After an else if's block, the chain's column is its first if's.
        {"if x {\n        if y {\n        } else if x {\n        }\n    else {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (if (name y) (block) (if (name x) (block)))) (block (call h))) (var b _ "
         "(int 3)))",
         "6:5: expected '}', found 'else'\n"},
        // Not its last arm's, an else if further right: this else is the chain's.
        {"if x {\n        if y {\n        }\n            else if z {\n            }\n        else {\n            h();\n"
         "        }\n    b := 3;",
         "(block (if (name x) (block (if (name y) (block) (if (name z) (block) (block (call h)))))) (var b _ (int 3)))",
         "10:5: expected '}', found identifier 'b'\n"},
        {"if x {\n        #if A {\n        }\n            else #if B {\n            }\n        else {\n            h();\n"
         "        }\n    b := 3;",
         "(block (if (name x) (block (#if (name A) (block) (#if (name B) (block) (block (call h)))))) (var b _ (int "
         "3)))",
         "10:5: expected '}', found identifier 'b'\n"},
        // A switch takes no else, so whichever follows its '}' is the outer's;
        // with every '}' there it's the mistake, and goes with its block.
        {"if x {\n        if n == {\n        case 1;\n        }\n    else {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (switch (name n) (case (int 1) (block)))) (block (call h))) (var b _ (int 3)))",
         "6:5: expected '}', found 'else'\n"},
        {"if x { if n == { case 1; g(); } else { h(); } }\n    b := 3;",
         "(block (if (name x) (block (error))) (var b _ (int 3)))",
         "2:37: a switch takes no else; its 'case;' runs when no case does\n"},
        // Only the while's '}' missing: the if around it lacks none, so the else
        // is the inner one's, though its line begins left of it.
        {"if x {\n        while y {\n            if z {\n            }\n        else {\n            h();\n"
         "        }\n    }\n    b := 3;",
         "(block (if (name x) (block (while (name y) (block (if (name z) (block) (block (call h))))))) (var b "
         "_ (int 3)))",
         "10:5: expected '}', found identifier 'b'\n"},
        // An else whose 'if' was forgotten, its line ending with a '{', may be
        // the outer's as any.
        {"if x {\n        if y {\n            g();\n        }\n    else n > 1 {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (if (name y) (block (call g)))) (if (error) (block (call h)))) (var b _ (int "
         "3)))",
         "6:5: expected '}', found 'else'\n6:10: expected '{', found identifier 'n'\n"},
        // One with neither a '{' nor an if after it shows no '}' forgotten: it
        // stays the inner if's, or is a mistake after a switch.
        {"if x {\n        if y {\n            g();\n        }\n    else\n        h();\n    b := 3;",
         "(block (if (name x) (block (error) (call h))) (var b _ (int 3)))",
         "7:9: expected '{', found identifier 'h'\n8:5: expected '}', found identifier 'b'\n"},
        {"if x {\n        if n == {\n        case 1;\n        }\n    else\n        h();\n    b := 3;",
         "(block (if (name x) (block (error) (call h))) (var b _ (int 3)))",
         "6:5: a switch takes no else; its 'case;' runs when no case does\n"
         "8:5: expected '}', found identifier 'b'\n"},
        // Every '}' there: an if inside keeps its else, whatever the columns.
        {"if x {\n        if y {\n        }\n    else {\n        h();\n    }\n    }\n    b := 3;",
         "(block (if (name x) (block (if (name y) (block) (block (call h))))) (var b _ (int 3)))",
         ""},
        // The same under a defer, a level with no '}' of its own.
        {"defer if x {\n        if y {\n        }\n    else {\n        h();\n    }\n    }\n    b := 3;",
         "(block (defer (if (name x) (block (if (name y) (block) (block (call h)))))) (var b _ (int 3)))",
         ""},
        {"defer if x { if n == { case 1; g(); } else { h(); } }\n    b := 3;",
         "(block (defer (if (name x) (block (error)))) (var b _ (int 3)))",
         "2:43: a switch takes no else; its 'case;' runs when no case does\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(body_recovery_counts_the_closes_before_an_else) {
    // An else where a statement starts in a then block, or in a block or a case
    // inside one, is a '}' forgotten when the '}'s after it are too few, and
    // otherwise one too many, given up with its block and the elses after it
    // (issue #379). A case's own asks only for the '}'s of the then block and
    // of the blocks around it, as a switch takes no else.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"#if A { a := 1; else { a := 2; } }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1)) (error))) (var b _ (int 3)))",
         "2:21: expected an expression, found 'else'\n"},
        {"if x { g(); else if y { h(); } else { } a := 1; }\n    b := 3;",
         "(block (if (name x) (block (call g) (error) (var a _ (int 1)))) (var b _ (int 3)))",
         "2:17: expected an expression, found 'else'\n"},
        {"if x { while y { g(); else { h(); } } }\n    b := 3;",
         "(block (if (name x) (block (while (name y) (block (call g) (error))))) (var b _ (int 3)))",
         "2:27: expected an expression, found 'else'\n"},
        // On a line of its own, among its block's statements.
        {"if x {\n        g();\n        else {\n            h();\n        }\n    }\n    b := 3;",
         "(block (if (name x) (block (call g) (error))) (var b _ (int 3)))",
         "4:9: expected an expression, found 'else'\n"},
        // Its own '}' left of it, and right of the if's.
        {"if x {\n        g();\n            else {\n            h();\n        }\n    }\n    b := 3;",
         "(block (if (name x) (block (call g) (error))) (var b _ (int 3)))",
         "4:13: expected an expression, found 'else'\n"},
        // At the column of a while's block, no if around it: no block ends.
        {"while x {\n        g();\n    else {\n        h();\n    }\n    }\n    b := 3;",
         "(block (while (name x) (block (call g) (error))) (var b _ (int 3)))",
         "4:5: expected an expression, found 'else'\n"},
        // The while's '}' missing, and still no if to take the else.
        {"while y { g(); else { h(); }\n    b := 3;",
         "(block (while (name y) (block (call g) (error) (var b _ (int 3)))))",
         "2:20: expected an expression, found 'else'\n5:1: expected '}', found end of file\n"},
        // Two with no '{', given up together.
        {"while x {\n        g();\n    else\n        g();\n    else\n        h();\n    }\n    b := 3;",
         "(block (while (name x) (block (call g) (error))) (var b _ (int 3)))",
         "4:5: expected an expression, found 'else'\n"},
        // One '}' missing, an `else if` after it.
        {"if x { g(); else if y { h(); }\n    b := 3;",
         "(block (if (name x) (block (call g)) (if (name y) (block (call h)))) (var b _ (int 3)))",
         "2:17: expected '}', found 'else'\n"},
        // Or an else whose 'if' was forgotten, its line ending with a '{'.
        {"if x { g(); else n > 1 {\n        h(); }\n    b := 3;",
         "(block (if (name x) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))",
         "2:17: expected '}', found 'else'\n2:22: expected '{', found identifier 'n'\n"},
        // One '}' missing: the while's, whose block is the innermost.
        {"if x { while y { g(); else { h(); } }\n    b := 3;",
         "(block (if (name x) (block (while (name y) (block (call g))) (error))) (var b _ (int 3)))",
         "2:27: expected '}', found 'else'\n"},
        // In a switch's case: the switch's '}' and the while's are missing, and
        // the if takes the else. With only the while's missing, the else is the
        // case's mistake.
        {"if x { if n == { case 1; while y { g(); else { h(); }\n    b := 3;",
         "(block (if (name x) (block (switch (name n) (case (int 1) (block (while (name y) (block (call g))))))) "
         "(block (call h))) (var b _ (int 3)))",
         "2:45: expected '}', found 'else'\n"},
        {"if x { if n == { case 1; while y { g(); else { h(); } } }\n    b := 3;",
         "(block (if (name x) (block (switch (name n) (case (int 1) (block (while (name y) (block (call g))) "
         "(error)))))) (var b _ (int 3)))",
         "2:45: expected '}', found 'else'\n"},
        {"if x { if n == { case 1; g(); else { h(); } } }\n    b := 3;",
         "(block (if (name x) (block (switch (name n) (case (int 1) (block (call g) (error)))))) (var b _ (int 3)))",
         "2:35: expected an expression, found 'else'\n"},
        // Given up with no block of its own, it ends at the next case.
        {"if n == { case 1; g(); else case 2; h(); }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (call g) (error))) (case (int 2) (block (call h)))) "
         "(var b _ (int 3)))",
         "2:28: expected an expression, found 'else'\n"},
        // Only the switch's missing: a switch takes no else, so it's the case's
        // mistake too.
        {"if x { if n == { case 1; g(); else { h(); } }\n    b := 3;",
         "(block (if (name x) (block (switch (name n) (case (int 1) (block (call g) (error)))) (var b _ (int 3)))))",
         "2:35: expected an expression, found 'else'\n5:1: expected '}', found end of file\n"},
        // The switch's missing, and the else left of its case: the switch ends
        // there, and says nothing more of the else.
        {"if n == {\n    case 1;\n        g();\n    else {\n        h();\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (call g)))) (error) (var b _ (int 3)))",
         "5:5: expected '}', found 'else'\n"},
        // Every '}' there, in an unindented branch.
        {"#if A {\n    g(); else { h(); }\n    }\n    b := 3;",
         "(block (#if (name A) (block (call g) (error))) (var b _ (int 3)))",
         "3:10: expected an expression, found 'else'\n"},
        // At the column of the block's line too, or after a '}' that is there.
        {"if x {\n        g();\n    else {\n        h();\n    }\n    }\n    b := 3;",
         "(block (if (name x) (block (call g) (error))) (var b _ (int 3)))",
         "4:5: expected an expression, found 'else'\n"},
        {"if x {\n        while y {\n            g();\n    } else {\n        h();\n    }\n    }\n    b := 3;",
         "(block (if (name x) (block (while (name y) (block (call g))) (error))) (var b _ (int 3)))",
         "5:7: expected an expression, found 'else'\n"},
        {"#if A {\n        while x {\n            g();\n    else if y { h(); }\n    }\n    }\n    b := 3;",
         "(block (#if (name A) (block (while (name x) (block (call g) (error))))) (var b _ (int 3)))",
         "5:5: expected an expression, found 'else'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // A '}' too many in a later procedure hides none missing in this one.
    String errors;
    CHECK_STR(parse_src(&a, "f :: () {\n    #if A { g(); else #if B { h(); }\n}\ng :: () {\n}\n}\n", &errors),
              "(proc f (params) (block (#if (name A) (block (call g)) (#if (name B) (block (call h))))))\n"
              "(proc g (params) (block))\n(broken)\n");
    CHECK_STR(errors, "2:18: expected '}', found 'else'\n6:1: expected identifier, found '}'\n");
    // Every '}' there, in a top-level #if's branch: the '}'s before the next
    // procedure close the blocks of this one, not the branch.
    CHECK_STR(parse_src(&a, "#if A {\nf :: () {\n    #if B { g(); else { h(); } }\n}\ng :: () {\n}\n}\n", &errors),
              "(#if (name A) (block (proc f (params) (block (#if (name B) (block (call g) (error))))) "
              "(proc g (params) (block))))\n");
    CHECK_STR(errors, "3:18: expected an expression, found 'else'\n");
    arena_free(&a);
}

TEST(body_recovery_ends_a_switch_at_a_case_of_the_one_around_it) {
    // A 'case' left of the first case of a switch in another's case is the
    // other's, when the '}'s after it are too few: the inner switch's '}' was
    // forgotten before it.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"if n == {\n    case 1;\n        if m == {\n        case 1;\n            g();\n    case 2;\n        h();\n    }\n"
         "    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block (call g)))))) "
         "(case (int 2) (block (call h)))) (var b _ (int 3)))",
         "7:5: expected '}', found 'case'\n"},
        // An if's else after them is that if's.
        {"if x {\n    if n == {\n    case 1;\n        if m == {\n        case 1;\n    case;\n    }\n    } else {\n        h();\n"
         "    }\n    b := 3;",
         "(block (if (name x) (block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block))))) "
         "(case _ (block)))) (block (call h))) (var b _ (int 3)))",
         "7:5: expected '}', found 'case'\n"},
        // In a block in the case, whose '}' is missing too: said once.
        {"if n == {\n    case 1;\n        while x {\n        if m == {\n        case 1;\n    case 2;\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (while (name x) (block (switch (name m) (case (int 1) "
         "(block))))))) (case (int 2) (block))) (var b _ (int 3)))",
         "7:5: expected '}', found 'case'\n"},
        // A ';' forgotten there too: one error a place.
        {"if n == {\n    case 1;\n        if m == {\n        case 1;\n            g()\n    case 2;\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block (error)))))) "
         "(case (int 2) (block))) (var b _ (int 3)))",
         "7:5: expected ';', found 'case'\n"},
        // In a block in the inner one's case: every '}' is the if's.
        {"if n == {\n    case 1;\n        if m == {\n        case 1;\n            if x {\n        }\n    case 2;\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block (if (name x) (block))))))) "
         "(case (int 2) (block))) (var b _ (int 3)))",
         "8:5: expected '}', found 'case'\n"},
        // Under a defer, a level with no '}' of its own.
        {"if n == {\n    case 1;\n        defer if m == {\n        case 1;\n    case 2;\n        }\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (defer (switch (name m) (case (int 1) (block)) (case (int 2) "
         "(block))))))) (var b _ (int 3)))",
         ""},
        // Every '}' there: the columns say nothing.
        {"if n == {\n    case 1;\n        if m == {\n        case 1;\n    case 2;\n        }\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block)) (case (int 2) (block)))))) "
         "(var b _ (int 3)))",
         ""},
        // Left of the case before it, but not of the switch's first.
        {"if n == {\n    case 1;\n        if m == {\n        case 1;\n            case 2;\n        case 3;\n        }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block)) (case (int 2) (block)) "
         "(case (int 3) (block)))))) (var b _ (int 3)))",
         "9:5: expected '}', found identifier 'b'\n"},
        // One missing, but the case is at the column of the first, or right of
        // it, or the first is on the '{' line, or it's in no other switch's case.
        {"if n == {\n    case 1;\n    if m == {\n    case 1;\n    case 2;\n    }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block)) (case (int 2) (block))) "
         "(var b _ (int 3))))))",
         "10:1: expected '}', found end of file\n"},
        {"if n == {\n    case 1;\n        if m == { case 1;\n    case 2; }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block)) (case (int 2) (block)))))) "
         "(var b _ (int 3)))",
         "6:5: expected '}', found identifier 'b'\n"},
        {"if n == {\n        case 1;\n            if m == {\n                case 1; case 2;\n        }\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block (switch (name m) (case (int 1) (block)) (case (int 2) (block)))))) "
         "(var b _ (int 3)))",
         "7:5: expected '}', found identifier 'b'\n"},
        {"if n == {\n        case 1;\n    case 2;\n    b := 3;",
         "(block (switch (name n) (case (int 1) (block)) (case (int 2) (block (var b _ (int 3))))))",
         "7:1: expected '}', found end of file\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // The body last in a top-level #if's branch, whose '}' it would take.
    String errors;
    CHECK_STR(parse_src(&a,
                        "#if A {\nf :: () {\n    if n == {\n    case 1;\n        if m == {\n        case 1;\n    case 2;\n"
                        "    }\n}\n}\nN :: 1;\n",
                        &errors),
              "(#if (name A) (block (proc f (params) (block (switch (name n) (case (int 1) (block (switch (name m) "
              "(case (int 1) (block))))) (case (int 2) (block)))))))\n(const N (int 1))\n");
    CHECK_STR(errors, "7:5: expected '}', found 'case'\n");
    arena_free(&a);
}

TEST(body_recovery_gives_up_an_ifs_elses) {
    // An if given up goes with the elses after its block (issue #383), each up
    // to the end of its own, but not with one of an if around it. So does one
    // written with no braces, C's: one mistake. One whose block has its '}' isn't
    // given up: its elses are read as any.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"if (n > 0)\n        g();\n    else\n        h();\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"if (n > 0)\n        g(); else\n        h();\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"if x {\n        if (n > 0)\n            g();\n        else if (n > 1)\n            h();\n        else\n"
         "            k();\n    } else {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (error)) (block (call h))) (var b _ (int 3)))",
         "4:13: expected '{', found identifier 'g'\n"},
        {"if m\n        if x { g(); }\n    else\n        h();\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found 'if'\n"},
        // A block with neither brace is read, and lacks no '}' an else after the
        // blocks around it shows.
        {"if x {\n        while n > 0\n            g();\n    } else {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (while (error) (block (call g)))) (block (call h))) (var b _ (int 3)))",
         "4:13: expected '{', found identifier 'g'\n"},
        {"if x {\n        while n > 0\n            while m { g(); }\n            else { g(); }\n    }\n    b := 3;",
         "(block (if (name x) (block (while (error) (block (while (name m) (block (call g))) (error))))) "
         "(var b _ (int 3)))",
         "4:13: expected '{', found 'while'\n5:13: expected an expression, found 'else'\n"},
        {"if n >\n        g();\n    else if n\n        h();\n    else\n        g();\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:12: expected '{', found ';'\n"},
        {"if (n > 0)\n        g(1, 2);\n    else if (n > 1)\n        g(1,\n          2);\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n"},
        // An arm after a block with its '}' says its own mistake.
        {"if n > 2\n        g();\n    } else n > 1 {\n        h();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n4:12: expected '{', found identifier 'n'\n"},
        {"if n > 2\n        g();\n    } else if n 1 {\n        h();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n4:17: expected '{', found integer literal\n"},
        {"if n > 2\n        g();\n    } else if x := f(); x > 1 {\n        h();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (error (declares x)) (block (call h)))) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n4:17: 'if' takes only a condition; declare 'x' before it\n"},
        {"if n > 2\n        g();\n    } else x := f(); x > 1 {\n        h();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (error (declares x)) (block (call h)))) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n4:12: expected '{', found identifier 'x'\n"},
        {"if n > 2\n        g();\n    } else if m {\n        h();\n    } else\n        g();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (name m) (block (call h)) (if (error) (block (call g))))) "
         "(var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n7:9: expected '{', found identifier 'g'\n"},
        // An else of C's may have its statement on its line, which may go on to
        // the next.
        {"if (n > 2)\n        g();\n    else if (n > 1) g();\n    else g();\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"if n > 2\n        g();\n    } else if n x; x > 1 {\n        h();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (error (declares x)) (block (call h)))) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n4:17: expected '{', found identifier 'x'\n"},
        {"if (n > 0)\n        g(1, 2);\n    else if (n > 1) g(1,\n                      2);\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"if n > 0\n        g();\n    } else n > 1\n        h();\n    }\n    b := 3;",
         "(block (if (error) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n4:12: expected '{', found identifier 'n'\n"},
        // An #if's, its '{' forgotten.
        {"#if A 1\n        g();\n    else\n        h();\n    b := 3;",
         "(block (error (might_declare)) (var b _ (int 3)))",
         "2:11: expected '{', found integer literal\n"},
        // An if given up whole there takes its else, but not the block that
        // begins the next line, which is read.
        {"if n f(1\n        g();\n    }\n    else\n    {\n        h();\n    }\n    b := 3;",
         "(block (error) (block (call h)) (var b _ (int 3)))",
         "2:10: expected '{', found identifier 'f'\n"},
        // An else with its '{', on its line or beginning the next.
        {"if n >\n        g();\n    else if x {\n    h();\n    }\n    else\n    {\n    g();\n    }\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:12: expected '{', found ';'\n"},
        // An else's own '}' left of it, and right of the block's around it.
        {"while x {\n            if n >\n                g();\n            else {\n                h();\n        }\n    "
         "}\n    b := 3;",
         "(block (while (name x) (block (error))) (var b _ (int 3)))",
         "4:20: expected '{', found ';'\n"},
        {"if x {\n        if n >\n            g();\n    else {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (error)) (block (call h))) (var b _ (int 3)))",
         "4:16: expected '{', found ';'\n5:5: expected '}', found 'else'\n"},
        {"if x {\n        if n >\n            g();\n        else\n            h();\n    } else {\n        h();\n    "
         "}\n    b := 3;",
         "(block (if (name x) (block (error)) (block (call h))) (var b _ (int 3)))",
         "4:16: expected '{', found ';'\n"},
        // A deferred if goes with its elses too, but not with an outer if's.
        {"defer if (n > 1) g(); else g();\n    b := 3;", "(block (error) (var b _ (int 3)))",
         "2:22: expected '{', found identifier 'g'\n"},
        {"defer if (n > 1)\n        g();\n    else if x\n        h();\n    else {\n        h();\n    }\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:9: expected '{', found identifier 'g'\n"},
        {"defer defer if n >\n        g();\n    else\n        h();\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "3:12: expected '{', found ';'\n"},
        {"if x {\n        defer if n >\n            g();\n    else {\n        h();\n    }\n    b := 3;",
         "(block (if (name x) (block (error)) (block (call h))) (var b _ (int 3)))",
         "4:16: expected '{', found ';'\n5:5: expected '}', found 'else'\n"},
        // A deferred switch, its '{' forgotten: its cases, at its column, go too.
        {"defer if n ==\n    case 1;\n        g();\n    }\n    b := 3;",
         "(block (error (name n)) (var b _ (int 3)))",
         "3:5: expected an expression, found 'case'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(body_recovery_finds_a_directives_brace_on_the_next_line) {
    // The '{' of a body's #if that fails may begin the next line, as an if's may
    // (issue #384): the #if is given up whole, its branches and elses with it.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"#if A 1\n    {\n        a := 1;\n    } else {\n        a := 2;\n    }\n    b := 3;",
         "(block (error (might_declare)) (var b _ (int 3)))",
         "2:11: expected '{', found integer literal\n"},
        {"#if A ==\n    {\n    a := 1;\n    }\n    else #if B\n    {\n    a := 2;\n    }\n    b := 3;",
         "(block (error (might_declare)) (var b _ (int 3)))",
         "2:11: expected '{', found '=='\n"},
        // After a statement on the header's line, it begins a block of the body's
        // own.
        {"#if A 1; g();\n    {\n        a := 1;\n    }\n    b := 3;",
         "(block (error (might_declare)) (call g) (block (var a _ (int 1))) (var b _ (int 3)))",
         "2:11: expected '{', found integer literal\n"},
        // A deferred one, whose branches' names are its own.
        {"defer #if A 1\n    {\n        g();\n    }\n    else\n    {\n        g();\n    }\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "2:17: expected '{', found integer literal\n"},
        {"defer #if A 1 {\n    g();\n    } else {\n    g();\n    }\n    b := 3;",
         "(block (error) (var b _ (int 3)))",
         "2:17: expected '{', found integer literal\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(strings_never_closed_give_back_their_closes) {
    // A string never closed runs to the end of its line, a '}' there with it
    // (issue #377). That '}' still closes its block when the '}'s after it are
    // too few to; otherwise it's the string's own text.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"f :: () {\n    if x { g(\"a); }\n    else { h(); }\n    b := 3;\n}\nN :: 1;\n",
         "(proc f (params) (block (if (name x) (block (error)) (block (call h))) (var b _ (int 3))))\n(const N "
         "(int 1))\n",
         "2:14: unterminated string literal\n"},
        {"#if A {\n    X :: 1;\n    Y :: \"a; }\nN :: 1;\n",
         "(#if (name A) (block (const X (int 1)) (broken Y)))\n(const N (int 1))\n",
         "3:10: unterminated string literal\n"},
        {"#if A { X :: \"a; }\nelse { X :: \"b\"; }\nN :: 1;\n",
         "(#if (name A) (block (broken X)) (block (const X (string \"b\"))))\n(const N (int 1))\n",
         "1:14: unterminated string literal\n"},
        // The file's last token.
        {"f :: () { g(\"a); }\n", "(proc f (params) (block (error)))\n", "1:13: unterminated string literal\n"},
        // Two blocks closed on the line, and a '{' the string opens.
        {"f :: () { if x { g(\"a{}); } }\nN :: 1;\n",
         "(proc f (params) (block (if (name x) (block (error)))))\n(const N (int 1))\n",
         "1:20: unterminated string literal\n"},
        // Every '}' there: the string's text.
        {"f :: () {\n    if x {\n        g(\"a});\n    }\n    b := 3;\n}\nN :: 1;\n",
         "(proc f (params) (block (if (name x) (block (error))) (var b _ (int 3))))\n(const N (int 1))\n",
         "3:11: unterminated string literal\n"},
        // Only the first missing: the second is the text's.
        {"f :: () {\n    if x { g(\"a); } }\n    b := 3;\n}\nN :: 1;\n",
         "(proc f (params) (block (if (name x) (block (error))) (var b _ (int 3))))\n(const N (int 1))\n",
         "2:14: unterminated string literal\n"},
        // The '}'s after it are counted again with those given back: enough for
        // the else to be the mistake.
        {"f :: () {\n    if a { if b { if c { if d { g(\"x); } } } }\n    if x { g(); else { } }\n    b := 3;\n}\n"
         "N :: 1;\n",
         "(proc f (params) (block (if (name a) (block (if (name b) (block (if (name c) (block (if (name d) (block "
         "(error))))))))) (if (name x) (block (call g) (error))) (var b _ (int 3))))\n(const N (int 1))\n",
         "2:35: unterminated string literal\n3:17: expected an expression, found 'else'\n"},
        // A '}' too many before it closes nothing.
        {"}\nf :: () {\n    if x { g(\"a); }\n    b := 3;\n}\nN :: 1;\n",
         "(broken)\n(proc f (params) (block (if (name x) (block (error))) (var b _ (int 3))))\n(const N (int 1))\n",
         "3:14: unterminated string literal\n1:1: expected identifier, found '}'\n"},
        // One missing in a procedure before it isn't missing in this one, whose
        // own are all there.
        {"f :: () {\n    while x {\n        g();\n}\nh :: () {\n    g(\"a});\n    b := 3;\n}\nN :: 1;\n",
         "(proc f (params) (block (while (name x) (block (call g)))))\n(proc h (params) (block (error) (var b _ "
         "(int 3))))\n(const N (int 1))\n",
         "6:7: unterminated string literal\n5:1: expected '}', found identifier 'h'\n"},
        // The same in branches, whose '}'s are still to come.
        {"#if A {\n    X :: 1;\n} else {\n#if B {\nf :: () {\n    while x {\n}\nh :: () {\n    if x { g(\"a); }\n"
         "}\n}\n}\nN :: 1;\n",
         "(#if (name A) (block (const X (int 1))) (block (#if (name B) (block (proc f (params) (block (while (name x) "
         "(block)))) (proc h (params) (block (if (name x) (block (error)))))))))\n(const N (int 1))\n",
         "9:14: unterminated string literal\n8:1: expected '}', found identifier 'h'\n"},
        // Only a top-level #if's '{' opens a branch, not one in the body before
        // it, nor, in a branch, that body's own; and a branch closed before
        // them is no longer open.
        {"f :: () {\n    #if A {\n        g();\n}\nh :: () {\n    g(\"a});\n}\nN :: 1;\n",
         "(proc f (params) (block (#if (name A) (block (call g)))))\n(proc h (params) (block (error)))\n"
         "(const N (int 1))\n",
         "6:7: unterminated string literal\n5:1: expected '}', found identifier 'h'\n"},
        {"#if A { X :: 1; }\nf :: () {\n    while x {\n        g();\n}\nh :: () {\n    g(\"a});\n}\nN :: 1;\n",
         "(#if (name A) (block (const X (int 1))))\n(proc f (params) (block (while (name x) (block (call g)))))\n"
         "(proc h (params) (block (error)))\n(const N (int 1))\n",
         "7:7: unterminated string literal\n6:1: expected '}', found identifier 'h'\n"},
        {"#if A {\nf :: () {\n    while x {\n        g();\n}\nh :: () {\n    g(\"a});\n}\n}\nN :: 1;\n",
         "(#if (name A) (block (proc f (params) (block (while (name x) (block (call g))))) "
         "(proc h (params) (block (error)))))\n(const N (int 1))\n",
         "7:7: unterminated string literal\n6:1: expected '}', found identifier 'h'\n"},
        // Nor is a branch closed by a '}' given back, whether an #if or an else
        // comes next.
        {"#if A { X :: \"a; }\n#if B {\nf :: () {\n    while x {\n}\nh :: () {\n    g(\"b); }\n}\nN :: 1;\n",
         "(#if (name A) (block (broken X)))\n(#if (name B) (block (proc f (params) (block (while (name x) "
         "(block)))) (proc h (params) (block (error)))))\n(const N (int 1))\n",
         "1:14: unterminated string literal\n7:7: unterminated string literal\n"
         "6:1: expected '}', found identifier 'h'\n"},
        {"#if A { X :: \"a; }\nelse {\nf :: () {\n    while x {\n}\nh :: () {\n    g(\"b); }\n}\nN :: 1;\n",
         "(#if (name A) (block (broken X)) (block (proc f (params) (block (while (name x) (block)))) "
         "(proc h (params) (block (error)))))\n(const N (int 1))\n",
         "1:14: unterminated string literal\n7:7: unterminated string literal\n"
         "6:1: expected '}', found identifier 'h'\n"},
        // A literal's '{' in an #if's condition opens no branch either.
        {"#if S.{1} == S.{2} {\nh :: () {\n    g(\"a); }\n}\nN :: 1;\n",
         "(#if (binary == (literal S (int 1)) (literal S (int 2))) (block (proc h (params) (block (error)))))\n"
         "(const N (int 1))\n",
         "3:7: unterminated string literal\n"},
        // One that a '{' in it opens is the text's, so the body's is missing.
        {"f :: () {\n    g(\"{});\nN :: 1;\n",
         "(proc f (params) (block (error)))\n(const N (int 1))\n",
         "2:7: unterminated string literal\n3:1: expected '}', found identifier 'N'\n"},
        // So it is after a '}' given back, which leaves none open in it.
        {"f :: () {\n    if x { g(\"a} {});\nN :: 1;\n",
         "(proc f (params) (block (if (name x) (block (error)))))\n(const N (int 1))\n",
         "2:14: unterminated string literal\n3:1: expected '}', found identifier 'N'\n"},
        // A string closed that the lexer refuses gives nothing back.
        {"f :: () {\n    x := \"\\q }\" + 1;\n    b := 3;\n",
         "(proc f (params) (block (var x _ (error)) (var b _ (int 3))))\n",
         "2:11: unknown escape sequence '\\q'\n4:1: expected '}', found end of file\n"},
        // Nor one that ends its line, where a string never closed does.
        {"f :: () {\n    if x {\n        g(\"\\q }\"\n        );\n    }\n    b := 3;\n",
         "(proc f (params) (block (if (name x) (block (error))) (var b _ (int 3))))\n",
         "3:12: unknown escape sequence '\\q'\n7:1: expected '}', found end of file\n"},
        // An escaped quote closes no string.
        {"f :: () { g(\"a\\\"); }\nN :: 1;\n",
         "(proc f (params) (block (error)))\n(const N (int 1))\n",
         "1:13: unterminated string literal\n"},
        // A block comment never closed may hold the '}' that's missing.
        {"f :: () {\n    g(\"a); }\n    /* }\n",
         "(proc f (params) (block (error) (error)))\n",
         "2:7: unterminated string literal\n3:5: unterminated block comment\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(lex_and_parse(&a, cases[i].text, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // The '}' given back is where it's written, and one byte wide, though the
    // string goes on after it, so its block ends there.
    Diagnostics d = {};
    s32 text = diag_add_file(&d, str("test.rig"), str("f :: () {\n    if x { g(\"a); } \n    b := 3;\n}\n"));
    Array<Token> tokens = lex(&d, text, &a);
    Ast_File *file = parse(tokens, &a, &d);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) {
        Ast_If *branch = (Ast_If *)file->procs[0]->body->statements[0];
        CHECK_EQ(branch->then_block->end.line, 2);
        CHECK_EQ(branch->then_block->end.col, 19);
        CHECK_EQ(branch->then_block->span_end.line, 2);
        CHECK_EQ(branch->then_block->span_end.col, 20);
    }
    array_free(&tokens);
    diag_free(&d);
    arena_free(&a);
}

TEST(body_recovery_gives_up_a_header_missing_its_keyword) {
    // An expression with a '{' where its ';' goes is a header with its
    // keyword forgotten (issue #354): one error, and it's given up with its
    // block and that one's elses, as a broken #if is, any of whose names it
    // might have declared, unless it can't have been an #if: a switch, a for
    // over a range, a push_context. A block on the line after a call is the
    // body's.
    // Of the expressions, only a call may lack just its ';', so only after
    // one does the message ask for it, as it does after an assignment or a
    // declaration, which are no header.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"OS == .WINDOWS {\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))",
         "2:20: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // On one line, the statement after it kept.
        {"n > 1 { g(); } else #if A { } else if m { h(); } else { } y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))",
         "2:11: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"g(1) { h(); } y = 3;", "(block (error (might_declare)) (assign = (name y) (int 3)))",
         "2:10: expected ';', found '{'\n"},
        // Its '{'s on lines of their own.
        {"n > 1\n    {\n        g();\n    }\n    y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "3:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m\n    {\n        g();\n    } else #if A\n    {\n    }\n    else\n    {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))",
         "3:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // After a call, a block of the body's own, but with an else.
        {"g(1)\n    {\n        x := 1;\n    }\n    y := 3;",
         "(block (error) (block (var x _ (int 1))) (var y _ (int 3)))", "3:5: expected ';', found '{'\n"},
        {"g(1)\n    {\n        x := 1;\n    } else {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "3:5: expected ';', found '{'\n"},
        // And after an assignment or a declaration.
        {"n = 1\n    {\n        g();\n    }", "(block (error) (block (call g)))", "3:5: expected ';', found '{'\n"},
        {"x := 1\n    {\n        g();\n    }", "(block (var x _ (error)) (block (call g)))",
         "3:5: expected ';', found '{'\n"},
        // A switch.
        {"n == { case 1; g(); } y := 3;", "(block (error) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"n ==\n    {\n    case 1; g();\n    }\n    y := 3;", "(block (error) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // On a call too, whose ';' never goes before an '=='.
        {"g(1) ==\n    {\n    case 1; g();\n    }\n    y := 3;", "(block (error) (var y _ (int 3)))",
         "2:10: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"context { g(); } y := 3;", "(block (error) (var y _ (int 3)))", "2:13: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // An else's condition over several lines, a broken #if's too; but a
        // line right after the else, or one with a ';' before any '{', is
        // the next statement, the else's block forgotten.
        {"m {\n    } else if n >\n        1 {\n        g();\n    } else if (n &&\n     k(V.{1}) ||\n     k) {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m {\n    } else if g(1,\n                2)\n    {\n    }\n    else {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"#if A B {\n    } else #if C ||\n        D {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:11: expected '{', found identifier 'B'\n"},
        {"m {\n    } else\n    k {\n    }\n    y := 3;",
         "(block (error (might_declare)) (error (might_declare)) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"
         "4:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m { } else if n ||\n     k(V.{1})\n    h();\n    k { }",
         "(block (error (might_declare)) (call h) (error (might_declare)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"
         "5:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m { } else if n\n    h();\n    k { }",
         "(block (error (might_declare)) (call h) (error (might_declare)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"
         "4:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m { } else if n\n    if k { }", "(block (error (might_declare)) (if (name k) (block)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // The space after the keyword left, or a statement before it on its
        // line: its '}' is left of it, but right of the body's.
        {" m {\n        g();\n    } else {\n        g();\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))",
         "2:8: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"g(); m {\n        h();\n    }\n    y := 3;",
         "(block (call g) (error (might_declare)) (var y _ (int 3)))",
         "2:12: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n    case 1; m {\n            g();\n        }\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "3:15: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // In a switch's case, though in the column of the switch's own.
        {"if n == {\n    case 1; m {\n        g();\n    }\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "3:15: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // Both, and a keyword made a comment.
        {" g(); m {\n        h();\n    }\n    y := 3;", "(block (call g) (error (might_declare)) (var y _ (int 3)))",
         "2:13: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"/* if */ m {\n        g();\n    } else {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:16: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // So with a for's, which fails before its '{', a broken #if and a
        // broken literal.
        {" 0..3 {\n        g();\n    }\n    y := 3;", "(block (error) (var y _ (int 3)))",
         "2:7: expected ';', found '..'\n"},
        // A for's over a range too with its '{' on the next line, and the
        // statement after its block on the line kept; but only a for's, so it
        // declares no name. A ';' ends it before the '{'.
        {"0..n\n    {\n        x := it;\n    }\n    y := 3;", "(block (error) (var y _ (int 3)))",
         "2:6: expected ';', found '..'\n"},
        {"g(1)..n { g(); } h();", "(block (error) (call h))", "2:9: expected ';', found '..'\n"},
        {"0..n; g(); m { }", "(block (error) (call g) (error (might_declare)))",
         "2:6: expected ';', found '..'\n"
         "2:18: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"g(); #if A B {\n        h();\n    } else {\n    }\n    y := 3;",
         "(block (call g) (error (might_declare)) (var y _ (int 3)))", "2:16: expected '{', found identifier 'B'\n"},
        {"g(); x := V.{1 2,\n        3\n    };\n    y := 3;",
         "(block (call g) (var x _ (error)) (var y _ (int 3)))", "2:20: expected '}', found integer literal\n"},
        {"g(); g(V.{1 2,\n        3\n    });\n    y := 3;", "(block (call g) (error) (var y _ (int 3)))",
         "2:17: expected '}', found integer literal\n"},
        {"g(); g(V.{1 2,\n        3\n    }, 4);\n    y := 3;", "(block (call g) (error) (var y _ (int 3)))",
         "2:17: expected '}', found integer literal\n"},
        {"g(); a[V.{1 2,\n        3\n    }] = 3;\n    y := 3;", "(block (call g) (error) (var y _ (int 3)))",
         "2:17: expected '}', found integer literal\n"},
        // But a literal that lost its '}' doesn't take the '}' of a block that
        // begins after a statement or a case on its line.
        {"g(); if m {\n        x := V.{1 2\n    }\n    y := 3;",
         "(block (call g) (if (name m) (block (var x _ (error)))) (var y _ (int 3)))",
         "3:19: expected '}', found integer literal\n"},
        {"if n == {\n    case 1; if m {\n            x := V.{\n                1 2\n        } else {\n        }\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (if (name m) (block (var x _ (error))) (block)))) (case (int 2) "
         "(block (call h)))))",
         "5:19: expected '}', found integer literal\n"},
        // Nor the switch's.
        {"g(); if n == {\n        case 1; x := V.{\n                1 2\n    }\n    y := 3;",
         "(block (call g) (switch (name n) (case (int 1) (block (var x _ (error))))) (var y _ (int 3)))",
         "4:19: expected '}', found integer literal\n"},
        // But one in a lost header's block does, the header's '}' then left
        // for the body's.
        {" m {\n        x := V.{1, 2\n    }\n    y := 3;", "(block (error (might_declare)))",
         "2:8: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // Nor does a stray '{' in the block take it.
        {"g(); if m {\n        g(1) { ;\n        h();\n    }\n    y := 3;",
         "(block (call g) (if (name m) (block (error (might_declare)))) (var y _ (int 3)))",
         "3:14: expected ';', found '{'\n"},
        {"if n == {\n    case 1; if m {\n            h();\n            #if A B {\n        }\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (if (name m) (block (call h) (error (might_declare)))))) (case "
         "(int 2) (block (call h)))))",
         "5:19: expected '{', found identifier 'B'\n"},
        {"if n == {\n        case 1; g(1) { ;\n    }\n    y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare))))) (var y _ (int 3)))",
         "3:22: expected ';', found '{'\n"},
        {"if m {\n     g(1) { ;\n    }\n    y := 3;",
         "(block (if (name m) (block (error (might_declare)))) (var y _ (int 3)))",
         "3:11: expected ';', found '{'\n"},
        // Nor one in a case's value the switch's.
        {"if n == {\n        case {1, 2\n        }\n    y := 3;",
         "(block (switch (name n) (case (error) (block))) (var y _ (int 3)))",
         "3:14: expected an expression, found '{'\n"},
        // Nor a broken call, the ';' after it said to be too many.
        {"g(); if m {\n        foo bar\n    };\n    y := 3;",
         "(block (call g) (if (name m) (block (error (declares foo) (declares bar)))) (error) (var y _ (int 3)))",
         "3:13: expected ';', found identifier 'bar'\n4:6: expected an expression, found ';'\n"},
        // A lost header after another statement of such a block keeps its own.
        {"g(); if m {\n        h();\n         m {\n        }\n    }\n    y := 3;",
         "(block (call g) (if (name m) (block (call h) (error (might_declare)))) (var y _ (int 3)))",
         "4:12: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // So does one after a second case on its line, a broken #if too, or
        // after the end of a call begun on a line before, its '}' in the
        // column that line or the call's begins at.
        {"if n == {\n        case 1; g(); case 2; m {\n            g();\n        }\n        case 3; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (call g))) (case (int 2) (block (error (might_declare)))) (case "
         "(int 3) (block (call h)))))",
         "3:32: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n        case 1; g(); case 2; #if A B {\n            g();\n        }\n        case 3; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (call g))) (case (int 2) (block (error (might_declare)))) (case "
         "(int 3) (block (call h)))))",
         "3:36: expected '{', found identifier 'B'\n"},
        {"    g(1 +\n    1); m {\n        h();\n    }\n    y := 3;",
         "(block (call g (binary + (int 1) (int 1))) (error (might_declare)) (var y _ (int 3)))",
         "3:11: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"g(1 +\n      1); m {\n        h();\n    }\n    y := 3;",
         "(block (call g (binary + (int 1) (int 1))) (error (might_declare)) (var y _ (int 3)))",
         "3:13: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n        case 1; g(1 +\n                1); m {\n            g();\n        }\n        case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (call g (binary + (int 1) (int 1))) (error (might_declare)))) "
         "(case (int 2) (block (call h)))))",
         "4:23: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // And one whose '{' begins a line, or its else's does, though its '}'
        // is in the column of the block's own.
        {"if n == {\n    case 1; m\n    {\n        g();\n    }\n    case 2; h();\n    }\n    y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))) (var "
         "y _ (int 3)))",
         "4:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n    case 1; m\n    {\n        g();\n    }\n    else\n    {\n        g();\n    }\n    case 2; h();\n    }\n    y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))) (var "
         "y _ (int 3)))",
         "4:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n    case 1; m\n    {\n        g();\n    } else {\n        g();\n    }\n    case 2; h();\n    }\n    y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))) (var "
         "y _ (int 3)))",
         "4:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if m {\n    g(); m\n    {\n    g();\n    }\n    h();\n    }\n    y := 3;",
         "(block (if (name m) (block (call g) (error (might_declare)) (call h))) (var y _ (int 3)))",
         "4:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // Whatever blocks are in it, and whether its first '{' or only its
        // else's begins a line.
        {"if n == {\n    case 1; m\n    {\n        if k {\n            g();\n        }\n    }\n    case 2; h();\n    }\n    "
         "y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))) (var "
         "y _ (int 3)))",
         "4:5: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n    case 1; m { g(); }\n    else\n    {\n        g();\n    }\n    case 2; h();\n    }\n    y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))) (var "
         "y _ (int 3)))",
         "3:15: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // But a '}' left of its line in that column is the block's, the lost
        // header's own forgotten.
        {"if m {\n        g(); m\n        {\n            g();\n    }\n    y := 3;",
         "(block (if (name m) (block (call g) (error (might_declare)))) (var y _ (int 3)))",
         "4:9: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // But after a '{' on its line, which may be a stray one, the '}' is
        // that one's.
        {"while { m {\n        g();\n    }\n    y := 3;",
         "(block (while (error) (block (error (might_declare)))) (var y _ (int 3)))",
         "2:11: expected an expression, found '{'\n"
         "2:15: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == { case 1; m {\n        g();\n    }\n    y := 3;",
         "(block (switch (name n) (case (int 1) (block (error (might_declare))))) (var y _ (int 3)))",
         "2:25: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // A case on its line begins the next, after a broken #if too.
        {"if n == {\n    case 1; m {\n        if k == {\n        case 3; g();\n        }\n    }\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "3:15: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m { g(); } case 1;\n    y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == { case 1; m { g(); } case 2; h(); }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "2:25: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == { case 1; #if A B { g(); } case 2; h(); }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "2:29: expected '{', found identifier 'B'\n"},
        // And a #through ends its own.
        {"if n == { case 1; m { g(); } #through; case 2; h(); }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare))) #through) (case (int 2) (block (call "
         "h)))))",
         "2:25: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == {\n    case 1; m {\n        g();\n    }\n    #through;\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare))) #through) (case (int 2) (block (call "
         "h)))))",
         "3:15: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if n == { case 1; #if A B { g(); } #through; case 2; h(); }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare))) #through) (case (int 2) (block (call "
         "h)))))",
         "2:29: expected '{', found identifier 'B'\n"},
        // In an if's block, whose else is the if's.
        {"if n { m { g(); } } else { h(); }",
         "(block (if (name n) (block (error (might_declare))) (block (call h))))",
         "2:14: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"defer m { g(); } else { h(); }\n    y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "2:13: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // C's do, whose while ends with a ';': all one statement.
        {"do { g(); } while m; y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))",
         "2:8: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"do {\n        g();\n    } while (n < 1);\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))",
         "2:8: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // But not a while with its block, on its line or the next.
        {"m { g(); } while m { h(); } y := 3;",
         "(block (error (might_declare)) (while (name m) (block (call h))) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"m { g(); } while m\n    {\n        h();\n    }\n    y := 3;",
         "(block (error (might_declare)) (while (name m) (block (call h))) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // Nor one after a broken #if, which is no do.
        {"#if A B { g(); } while m; y := 3;", "(block (error (might_declare)) (error) (var y _ (int 3)))",
         "2:11: expected '{', found identifier 'B'\n2:29: expected '{', found ';'\n"},
        // A literal's '.' forgotten: it ends at its ';'.
        {"V {1, 2}; y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "2:7: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}

TEST(body_recovery_ends_a_block_under_a_wrapped_header) {
    // The '}' of a block goes where its header or its procedure begins, not
    // where the last line of one written over several does, the '{' on it. So
    // a '}' right of that is the lost header's own (issue #354).
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a,
                        "f :: (first: int,\n"
                        "      second: int) {\n"
                        "     OS == .WINDOWS {\n"
                        "        g();\n"
                        "    } else {\n"
                        "        g();\n"
                        "    }\n"
                        "    y := 3;\n"
                        "}\n",
                        &errors),
              "(proc f (params (first int) (second int)) (block (error (might_declare)) (var y _ (int 3))))\n");
    CHECK_STR(errors, "3:21: an expression takes a block only after a keyword, as in if x > 0 { ... }\n");
    CHECK_STR(parse_src(&a,
                        "f :: (\n"
                        "    first: int,\n"
                        "    second: int) {\n"
                        "     m {\n"
                        "        g();\n"
                        "    }\n"
                        "    g(); m {\n"
                        "        g();\n"
                        "    }\n"
                        "    y := 3;\n"
                        "}\n",
                        &errors),
              "(proc f (params (first int) (second int)) (block (error (might_declare)) (call g) (error "
              "(might_declare)) (var y _ (int 3))))\n");
    CHECK_STR(errors,
              "4:8: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"
              "7:12: an expression takes a block only after a keyword, as in if x > 0 { ... }\n");
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"while m ||\n            n {\n         k {\n            g();\n        }\n        y := 3;\n    }\n    z := 4;",
         "(block (while (binary || (name m) (name n)) (block (error (might_declare)) (var y _ (int 3)))) (var z _ (int "
         "4)))",
         "4:12: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        {"if m ||\n            n == {\n        case 1;\n             k {\n                g();\n            }\n        "
         "case 2; h();\n    }",
         "(block (switch (binary || (name m) (name n)) (case (int 1) (block (error (might_declare)))) (case (int 2) "
         "(block (call h)))))",
         "5:16: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // One after another on its line: where the line begins.
        {"if m { while m ||\n            n {\n         k {\n            g();\n        }\n        y := 3;\n    }\n    }\n    "
         "z := 4;",
         "(block (if (name m) (block (while (binary || (name m) (name n)) (block (error (might_declare)) (var y _ (int "
         "3)))))) (var z _ (int 4)))",
         "4:12: an expression takes a block only after a keyword, as in if x > 0 { ... }\n"},
        // A '{' that begins its line has its '}' in its own column, so a
        // stray '{' in the block doesn't take that one.
        {"if m\n      {\n       g(1) { ;\n      }\n    y := 3;",
         "(block (if (name m) (block (error (might_declare)))) (var y _ (int 3)))", "4:13: expected ';', found '{'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // Nor does a block with no '{' end where the last line of its header
    // begins, in a body a '}' is missing from: any line right of its
    // statement is the block's.
    CHECK_STR(parse_src(&a,
                        "f :: () {\n"
                        "    if n >\n"
                        "            0 1\n"
                        "            g();\n"
                        "          h();\n"
                        "    y := 3;\n",
                        &errors),
              "(proc f (params) (block (if (error) (block (call g) (call h))) (var y _ (int 3))))\n");
    CHECK_STR(errors, "3:15: expected '{', found integer literal\n7:1: expected '}', found end of file\n");
    arena_free(&a);
}

TEST(body_recovery_marks_the_procedure) {
    // A body with a broken statement is marked, a procedure's, a top-level
    // #run { }'s and a #modify block's alike, so none of them runs while
    // compiling.
    Arena a = arena_make();
    Token_List *list = src("f :: () { x := ; }\ng :: () { y := 1; }\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 2);
    if (file->procs.count == 2) {
        CHECK(file->procs[0]->syntax_error);
        CHECK(!file->procs[1]->syntax_error);
    }
    token_list_free(list);
    list = src("#run { x := ; }\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->runs.count, 1);
    if (file->runs.count == 1) CHECK(file->runs[0]->proc && file->runs[0]->proc->syntax_error);
    token_list_free(list);
    list = src("m :: (a: $T) #modify { x := ; } {}\n");
    file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) {
        Ast_Modify *modify = file->procs[0]->modify;
        CHECK(modify && modify->proc->syntax_error);
        CHECK(!file->procs[0]->syntax_error);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(body_recovery_says_one_message_a_place) {
    // A statement read again says its mistake once (parse_into).
    Arena a = arena_make();
    String errors;
    // b c); starts no declaration, so the statement isn't read again from
    // it: the ')' closes the call, and the ';' after it ends the statement.
    parse_src(&a, "f :: () {\n    x := foo(1,\n    b c);\n}\n", &errors);
    CHECK_STR(errors, "3:7: expected ')', found identifier 'c'\n");
    // counter's statement fails in main's body, then the body is found never
    // closed before it, and the top level reads it again: 3:14 is said once.
    Token_List *list = src("main :: () {\n    x := 1;\ncounter := 1 2;\nf :: () {}\n");
    parse(list->tokens, &a, &list->diag);
    diag_sort(&list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "3:1: expected '}', found identifier 'counter'\n"
              "3:14: expected ';', found integer literal\n");
    token_list_free(list);
    // Two different messages at one place are both said: only a message said
    // again is withdrawn.
    list = src("main :: () {}\n#if true {\nf :: () {\n    x := 1;\n#scope_file\n}\n");
    parse(list->tokens, &a, &list->diag);
    diag_sort(&list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "5:1: expected '}', found directive\n"
              "5:1: #scope_file can't be in an #if's branch, for now\n");
    token_list_free(list);
    arena_free(&a);
}

TEST(a_body_never_closed_keeps_its_procedure) {
    // A block whose '}' is missing ends where the top level resumes, and the
    // procedure holding it is kept, its statements up to there its body: the
    // if's block and f's both end before main.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "f :: () {\n    if x {\n        g();\n\nmain :: () {}\n", &errors),
              "(proc f (params) (block (if (name x) (block (call g)))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "5:1: expected '}', found identifier 'main'\n");
    // The column-1 statement read in the body is dropped from it, and read
    // again at the top level as the global it was meant to be, its mistake
    // said once.
    Token_List *list = src("main :: () {\n    x := 1;\ncounter := 1 2;\nf :: () {}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_STR(ast_dump(&a, file),
              "(proc main (params) (block (var x _ (int 1))))\n"
              "(broken counter)\n"
              "(proc f (params) (block))\n");
    diag_sort(&list->diag);
    CHECK_STR(messages(&a, &list->diag),
              "3:1: expected '}', found identifier 'counter'\n"
              "3:14: expected ';', found integer literal\n");
    token_list_free(list);
    // What the dropped statements said in the body is taken back, and the
    // top level says what's wrong as it reads them: N's #import is the top
    // level's and kept, and y's #load too, after its own error, so the
    // program lacks no file (the body's #import and #load were misplaced,
    // and statement_end passed over the second #load); helper's '()' is no
    // expression at the top level, which never reads it.
    const char *dropped[][2] = {
        {"main :: () {\n    x := 1;\nN :: #import \"Basic\";\nf :: () { nope(); }\n",
         "3:1: expected '}', found identifier 'N'\n"},
        {"main :: () {\n    x := 1;\ny := 1\n#load \"b.rig\";\nf :: () { z := B; nope(); }\n",
         "3:1: expected '}', found identifier 'y'\n4:1: expected ';', found directive\n"},
        {"main :: () {\n    x := 1;\nhelper := () { }\nf :: () { }\n",
         "3:1: expected '}', found identifier 'helper'\n3:8: expected '::', found ':='\n"},
        {"main :: () {\n    x := 1;\ny := (1 2\n    #load \"b.rig\";\nf :: () { nope(); }\n",
         "3:1: expected '}', found identifier 'y'\n3:9: expected ')', found integer literal\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof dropped / sizeof dropped[0]); i++) {
        list = src(dropped[i][0]);
        file = parse(list->tokens, &a, &list->diag);
        diag_sort(&list->diag);
        CHECK_STR(messages(&a, &list->diag), dropped[i][1]);
        CHECK(!file->lost_a_file);
        CHECK_EQ(file->loads.count, i == 2 ? 0 : 1);
        token_list_free(list);
    }
    // A block comment never closed runs to the end of the file, the body's
    // '}' with it: the lexer said so, its TOKEN_ERROR the file's last, and
    // that's the one message, in a top-level #if's branch too, whose '}'
    // the comment ran over as well.
    CHECK_STR(lex_and_parse(&a, "f :: () {\n    x := 1;\n/* never closed\n", &errors),
              "(proc f (params) (block (var x _ (int 1)) (error)))\n");
    CHECK_STR(errors, "3:1: unterminated block comment\n");
    lex_and_parse(&a, "#if true {\nf :: () {\n    x := 1;\n/* never closed\n", &errors);
    CHECK_STR(errors, "4:1: unterminated block comment\n");
    // Nor is a '}' said to be missing before an else (issue #365), as the
    // comment may have run over it.
    lex_and_parse(&a,
                  "#if A {\n    #if B {\n        X :: 1;\n    }\n  else {\n        X :: 2;\n    }\n/* never closed\n}\n",
                  &errors);
    CHECK_STR(errors, "8:1: unterminated block comment\n");
    // With no inner #if to take it, the else is said to be no declaration.
    lex_and_parse(&a, "#if A {\n    X :: 1;\n else {\n    X :: 2;\n}\n/* never closed\n", &errors);
    CHECK_STR(errors, "6:1: unterminated block comment\n3:2: expected identifier, found 'else'\n");
    // A type's '}' is still said to be missing, at an #if in column 1 among
    // its fields (issue #355), which is read as the top level's.
    CHECK_STR(lex_and_parse(&a, "main :: () {}\nS :: struct {\n    x: int;\n#if A { y: int; }\n/* never closed\n",
                            &errors),
              "(proc main (params) (block))\n(broken S)\n(#if (name A) (block (var y int)))\n(broken)\n");
    CHECK_STR(errors, "5:1: unterminated block comment\n4:1: expected '}', found directive\n");
    // In a top-level #if's branch too, whose '}' isn't taken for the type's.
    CHECK_STR(lex_and_parse(&a,
                            "#if true {\nS :: struct {\n    x: int;\n#if true { y: int; }\nN :: 1;\n}\n"
                            "main :: () { }\n/* never closed\n",
                            &errors),
              "(#if (bool true) (block (broken S) (#if (bool true) (block (var y int))) (const N (int 1))))\n"
              "(proc main (params) (block))\n(broken)\n");
    CHECK_STR(errors, "8:1: unterminated block comment\n4:1: expected '}', found directive\n");
    // Any other mistake the lexer finds on the last line swallows no '}':
    // a string ends at its line, and a refused character is one. The '}'
    // is missing all the same, a mistake of its own.
    lex_and_parse(&a, "main :: () {\n    s := \"abc\n", &errors);
    CHECK_STR(errors, "2:10: unterminated string literal\n3:1: expected '}', found end of file\n");
    lex_and_parse(&a, "main :: () {\n    x := 1;\n    y := 2 @\n", &errors);
    CHECK_STR(errors, "3:12: unexpected character '@'\n4:1: expected '}', found end of file\n");
    lex_and_parse(&a, "#if A {\nx := 1 @\n", &errors);
    CHECK_STR(errors, "2:8: unexpected character '@'\n3:1: expected '}', found end of file\n");
    // A switch never closed ends there too, with the cases read, and so
    // does every block it's in.
    CHECK_STR(parse_src(&a,
                        "f :: (x: int) {\n    while true {\n        if x == {\n        case 1;\n            g();\n\n"
                        "main :: () {}\n",
                        &errors),
              "(proc f (params (x int)) (block (while (bool true) (block (switch (name x) (case (int 1) "
              "(block (call g))))))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "7:1: expected '}', found identifier 'main'\n");
    // But a #modify block never closed gives its generic up: its body was
    // never read, nor a generic struct's fields.
    CHECK_STR(parse_src(&a, "m :: (a: $T) #modify {\n    x := 1;\nmain :: () {}\n", &errors),
              "(broken m)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found identifier 'main'\n");
    CHECK_STR(parse_src(&a, "S :: struct (T: Type) #modify {\n    x := 1;\nmain :: () {}\n", &errors),
              "(broken S)\n(proc main (params) (block))\n");
    CHECK_STR(errors, "3:1: expected '}', found identifier 'main'\n");
    arena_free(&a);
}

TEST(a_broken_case_keeps_its_switch) {
    // A case whose value or ';' fails is skipped to its end, as a statement
    // is, its value an error, and its statements are read after it, as are
    // the cases after it.
    Arena a = arena_make();
    String errors;
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case 1 2;\n        g();\n    case;\n    }\n}\n",
                        &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block (call g))) "
              "(case _ (block)))))\n");
    CHECK_STR(errors, "3:12: expected ';', found integer literal\n");
    // Its ';' forgotten, it ends at the line of its first statement, left
    // of its value, which is kept.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case 1\n        g();\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block (call g))))))\n");
    CHECK_STR(errors, "4:9: expected ';', found identifier 'g'\n");
    // At the next case, on its own line or not, and at a #through.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case 1 2 case 3;\n        g();\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block)) "
              "(case (int 3) (block (call g))))))\n");
    CHECK_STR(errors, "3:12: expected ';', found integer literal\n");
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case 1 2 #through;\n    case 3;\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block) #through) "
              "(case (int 3) (block)))))\n");
    CHECK_STR(errors, "3:12: expected ';', found integer literal\n");
    // The switch's '}' is never skipped with it, even right after the
    // 'case', so the statements after the switch are the body's.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case }\n    g();\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block))) (call g)))\n");
    CHECK_STR(errors, "3:10: expected an expression, found '}'\n");
    // The expression read before the error is kept, for an editor's
    // completion.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case a.;\n        g();\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error (name a)) (block (call g))))))\n");
    CHECK_STR(errors, "3:12: expected a field's name, found ';'\n");
    // It goes back to a line it ran into, which starts a declaration, as a
    // statement does: a.y isn't the value, and the case keeps y.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case a.\n        y := 2;\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block (var y _ (int 2)))))))\n");
    CHECK_STR(errors, "4:11: expected ';', found ':='\n");
    // A value that fails at its first token skips from there, so the case's
    // first statement, written under it, is kept and checked.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case )\n        y := 2;\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block (var y _ (int 2)))))))\n");
    CHECK_STR(errors, "3:10: expected an expression, found ')'\n");
    // Where a body never closed ends, the switch and the body end too, and
    // the top level reads the declaration there: one the value ran into
    // (`case 1 2`), and one the value began, its 'case' alone on its line.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case 1 2\nmain :: () {}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block)))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "3:12: expected ';', found integer literal\n4:1: expected '}', found identifier 'main'\n");
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case\nmain :: () {}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block)))))\n"
              "(proc main (params) (block))\n");
    CHECK_STR(errors, "4:6: expected ';', found '::'\n4:1: expected '}', found identifier 'main'\n");
    // Nor is a token the case ends at that begins the value: the next
    // 'case', a '#through' or the end of the file.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case case 3;\n        g();\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block)) "
              "(case (int 3) (block (call g))))))\n");
    CHECK_STR(errors, "3:10: expected an expression, found 'case'\n");
    CHECK_STR(parse_src(&a,
                        "f :: (x: int) {\n    if x == {\n    case 1;\n    case #through;\n    case 3;\n        g();\n"
                        "    }\n}\n",
                        &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (int 1) (block)) (case (error) (block) "
              "#through) (case (int 3) (block (call g))))))\n");
    CHECK_STR(errors, "4:10: expected an expression, found directive\n");
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block)))))\n");
    CHECK_STR(errors, "3:9: expected an expression, found end of file\n");
    // A value forgotten, the 'case' alone on its line, doesn't take the
    // declaration or the keyword's statement on the next line, which no
    // value goes on with: the case's statements read it, so its names are
    // declared and its own errors said.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case\n        y := 2;\n        g(y);\n    }\n}\n",
                        &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block (var y _ (int 2)) "
              "(call g (name y)))))))\n");
    CHECK_STR(errors, "4:11: expected ';', found ':='\n");
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case\n        if x > 0 { g(); }\n    }\n}\n", &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block (if (binary > (name x) "
              "(int 0)) (block (call g))))))))\n");
    CHECK_STR(errors, "4:9: expected an expression, found 'if'\n");
    // A global in column 1 there, where a body never closed ends, is the top
    // level's, read again there, as after a statement.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    case\ncounter := 1;\ng :: () { counter += 1; }\n",
                        &errors),
              "(proc f (params (x int)) (block (switch (name x) (case (error) (block)))))\n"
              "(var counter _ (int 1))\n"
              "(proc g (params) (block (assign += (name counter) (int 1))))\n");
    CHECK_STR(errors, "4:9: expected ';', found ':='\n4:1: expected '}', found identifier 'counter'\n");
    // The other mistakes of a switch still give it up, as a statement that
    // failed.
    CHECK_STR(parse_src(&a, "f :: (x: int) {\n    if x == {\n    g();\n    }\n    h();\n}\n", &errors),
              "(proc f (params (x int)) (block (error) (call h)))\n");
    CHECK_STR(errors, "3:5: expected 'case', found identifier 'g'\n");
    // The procedure is marked as having a syntax error, so it never runs
    // while compiling.
    Token_List *list = src("f :: (x: int) {\n    if x == {\n    case 1 2;\n    }\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->procs.count, 1);
    if (file->procs.count == 1) CHECK(file->procs[0]->syntax_error);
    token_list_free(list);
    arena_free(&a);
}

// Every node's range (Ast.span_end, issue #309): the nodes of a parsed
// program, each with the text from its start to its end.

struct Node_Range {
    Position start, end;
    String line;
};

struct Ranges {
    Arena *a;
    const char *text;
    Array<Node_Range> ranges;
};

// The byte of `text` at line and column `at`, counted from 0: -1 for no
// place (line 0), and the text's end past it.
static s64 text_offset(const char *text, Position at) {
    if (at.line == 0) return -1;
    s64 i = 0;
    for (s32 line = 1; text[i] && line < at.line; i++) {
        if (text[i] == '\n') line++;
    }
    s64 offset = i + at.col - 1;
    s64 length = (s64)strlen(text);
    return offset < length ? offset : length;
}

// Adds node's line to r's ranges, then its children's (ast_each_child); an
// if's arms after it, along a loop (ast_next_arm), as every walk follows
// them.
static void add_range(Ast *node, void *data) {
    Ranges *r = (Ranges *)data;
    for (; node; node = ast_next_arm(node)) {
        s64 from = text_offset(r->text, node->start);
        s64 to = text_offset(r->text, node->span_end);
        Array<u8> text = {};
        for (s64 i = from; i >= 0 && i < to; i++) {
            if (r->text[i] == '\n') {
                array_add(&text, (u8)'\\');
                array_add(&text, (u8)'n');
            } else {
                array_add(&text, (u8)r->text[i]);
            }
        }
        String line = string_printf(r->a, "%d:%d-%d:%d " STR_FMT, node->start.line, node->start.col,
                                    node->span_end.line, node->span_end.col, (int)text.count, (const char *)text.data);
        array_free(&text);
        array_add(&r->ranges, Node_Range{node->start, node->span_end, line});
        ast_each_child(node, add_range, data);
    }
}

// Whether range a comes before range b: by start, and the longer first.
static bool range_before(Node_Range *a, Node_Range *b) {
    if (a->start.line != b->start.line) return a->start.line < b->start.line;
    if (a->start.col != b->start.col) return a->start.col < b->start.col;
    if (a->end.line != b->end.line) return a->end.line > b->end.line;
    return a->end.col > b->end.col;
}

// Every node of `file`, made from `text`, that its procedures, globals,
// runs, loads and top-level #ifs reach (ast_each_child), one line each,
// `L:C-L:C TEXT`: its range and the text in it, each line break written
// \n. Sorted by start, the longer range first.
static String tree_ranges(Arena *a, const char *text, Ast_File *file) {
    Ranges r = {a, text, {}};
    for (s64 i = 0; i < file->procs.count; i++) add_range(file->procs[i], &r);
    for (s64 i = 0; i < file->globals.count; i++) add_range(file->globals[i], &r);
    for (s64 i = 0; i < file->runs.count; i++) add_range(file->runs[i], &r);
    for (s64 i = 0; i < file->loads.count; i++) add_range(file->loads[i], &r);
    for (s64 i = 0; i < file->ifs.count; i++) add_range(file->ifs[i], &r);
    // Insertion sort, stable: a program's nodes are few.
    for (s64 i = 1; i < r.ranges.count; i++) {
        Node_Range range = r.ranges[i];
        s64 j = i;
        for (; j > 0 && range_before(&range, &r.ranges[j - 1]); j--) r.ranges[j] = r.ranges[j - 1];
        r.ranges[j] = range;
    }
    String dump = string_printf(a, "");
    for (s64 i = 0; i < r.ranges.count; i++) {
        dump = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(dump), STR_ARG(r.ranges[i].line));
    }
    array_free(&r.ranges);
    return dump;
}

// The ranges of what `text` parses to (tree_ranges).
static String ranges_dump(Arena *a, const char *text) {
    Token_List *list = src(text);
    String dump = tree_ranges(a, text, parse(list->tokens, a, &list->diag));
    token_list_free(list);
    return dump;
}

// How many of dump's lines are `line`.
static s64 lines_equal(String dump, const char *line) {
    s64 count = 0;
    s64 n = (s64)strlen(line);
    for (s64 i = 0; i < dump.count;) {
        s64 end = i;
        while (end < dump.count && dump.data[end] != '\n') end++;
        if (end - i == n && memcmp(dump.data + i, line, (size_t)n) == 0) count++;
        i = end + 1;
    }
    return count;
}

TEST(every_node_has_its_range) {
    // A declaration's and a statement's range holds its ';', a block's its
    // '}', an expression's no ';': an expression statement's is its
    // expression's.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "Vec2 :: struct { x: float; y: float; }\n"
                              "f :: () {\n"
                              "    x := foo(1, b.c) + 2;\n"
                              "    p: *[2]Vec2 = null;\n"
                              "}\n"),
              "1:1-1:39 Vec2 :: struct { x: float; y: float; }\n"
              "1:18-1:27 x: float;\n"
              "1:21-1:26 float\n"
              "1:28-1:37 y: float;\n"
              "1:31-1:36 float\n"
              "2:1-5:2 f :: () {\\n    x := foo(1, b.c) + 2;\\n    p: *[2]Vec2 = null;\\n}\n"
              "2:9-5:2 {\\n    x := foo(1, b.c) + 2;\\n    p: *[2]Vec2 = null;\\n}\n"
              "3:5-3:26 x := foo(1, b.c) + 2;\n"
              "3:10-3:25 foo(1, b.c) + 2\n"
              "3:10-3:21 foo(1, b.c)\n"
              "3:10-3:13 foo\n"
              "3:14-3:15 1\n"
              "3:17-3:20 b.c\n"
              "3:17-3:18 b\n"
              "3:24-3:25 2\n"
              "4:5-4:24 p: *[2]Vec2 = null;\n"
              "4:8-4:16 *[2]Vec2\n"
              "4:9-4:16 [2]Vec2\n"
              "4:10-4:11 2\n"
              "4:12-4:16 Vec2\n"
              "4:19-4:23 null\n");
    arena_free(&a);
}

TEST(a_broken_statement_has_its_range) {
    // The variable a broken statement stands for, and its error, span the
    // statement, from its first token past the last one skipped, its ';';
    // the expression read before the error keeps its own.
    Arena a = arena_make();
    String dump = ranges_dump(&a, "f :: () {\n    x := 1 +;\n}\n");
    CHECK_EQ(lines_equal(dump, "2:5-2:14 x := 1 +;"), 2);
    CHECK_EQ(lines_equal(dump, "2:10-2:11 1"), 1);
    arena_free(&a);
}

TEST(a_comment_never_closed_ends_a_range_at_the_end_of_the_file) {
    // What is passed over with a block comment never closed ends where the
    // file does, though the comment runs over lines (issue #425).
    Arena a = arena_make();
    const char *text = "f :: () {\n    x := 1 + /* y\n}";
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("test.rig"), str(text));
    Array<Token> tokens = lex(&d, file, &a);
    String dump = tree_ranges(&a, text, parse(tokens, &a, &d));
    array_free(&tokens);
    diag_free(&d);
    CHECK_EQ(lines_equal(dump, "2:5-3:2 x := 1 + /* y\\n}"), 2);
    CHECK_EQ(lines_equal(dump, "1:1-3:2 f :: () {\\n    x := 1 + /* y\\n}"), 1);
    arena_free(&a);
}

TEST(ranges_of_parentheses_arms_and_assignments) {
    // A value in parentheses spans them, balanced; an if's arm holds the
    // arms after it, each to the chain's end; an assignment starts at its
    // first target.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "f :: () {\n"
                              "    x := (a + b) * (c);\n"
                              "    if a { b(); } else if c { d(); } else { e(); }\n"
                              "    a, b = g();\n"
                              "    x += 1;\n"
                              "}\n"),
              "1:1-6:2 f :: () {\\n    x := (a + b) * (c);\\n    if a { b(); } else if c { d(); } else { e(); }\\n"
              "    a, b = g();\\n    x += 1;\\n}\n"
              "1:9-6:2 {\\n    x := (a + b) * (c);\\n    if a { b(); } else if c { d(); } else { e(); }\\n    a, b = g();\\n"
              "    x += 1;\\n}\n"
              "2:5-2:24 x := (a + b) * (c);\n"
              "2:10-2:23 (a + b) * (c)\n"
              "2:10-2:17 (a + b)\n"
              "2:11-2:12 a\n"
              "2:15-2:16 b\n"
              "2:20-2:23 (c)\n"
              "3:5-3:51 if a { b(); } else if c { d(); } else { e(); }\n"
              "3:8-3:9 a\n"
              "3:10-3:18 { b(); }\n"
              "3:12-3:15 b()\n"
              "3:12-3:13 b\n"
              "3:24-3:51 if c { d(); } else { e(); }\n"
              "3:27-3:28 c\n"
              "3:29-3:37 { d(); }\n"
              "3:31-3:34 d()\n"
              "3:31-3:32 d\n"
              "3:43-3:51 { e(); }\n"
              "3:45-3:48 e()\n"
              "3:45-3:46 e\n"
              "4:5-4:16 a, b = g();\n"
              "4:5-4:6 a\n"
              "4:8-4:9 b\n"
              "4:12-4:15 g()\n"
              "4:12-4:13 g\n"
              "5:5-5:12 x += 1;\n"
              "5:5-5:6 x\n"
              "5:10-5:11 1\n");
    arena_free(&a);
}

TEST(ranges_of_loops_cases_and_literals) {
    // A for's named iterator spans its name, the implicit it and it_index
    // the 'for'; each name of a multiple declaration spans itself; a case, and
    // its statements' block, end with its last statement; a literal's
    // written type spans what names it.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "f :: () {\n"
                              "    for i: 0..n { a(); }\n"
                              "    for xs { }\n"
                              "    a, b := g();\n"
                              "    if x == {\n"
                              "    case 1;\n"
                              "        a();\n"
                              "        b();\n"
                              "    case;\n"
                              "    }\n"
                              "    p := Pair(u8, u8).{};\n"
                              "    v := J.Value.{};\n"
                              "    t := T.{};\n"
                              "}\n"),
              "1:1-14:2 f :: () {\\n    for i: 0..n { a(); }\\n    for xs { }\\n    a, b := g();\\n    if x == {\\n"
              "    case 1;\\n        a();\\n        b();\\n    case;\\n    }\\n    p := Pair(u8, u8).{};\\n"
              "    v := J.Value.{};\\n    t := T.{};\\n}\n"
              "1:9-14:2 {\\n    for i: 0..n { a(); }\\n    for xs { }\\n    a, b := g();\\n    if x == {\\n    case 1;\\n"
              "        a();\\n        b();\\n    case;\\n    }\\n    p := Pair(u8, u8).{};\\n    v := J.Value.{};\\n"
              "    t := T.{};\\n}\n"
              "2:5-2:25 for i: 0..n { a(); }\n"
              "2:5-2:8 for\n"
              "2:9-2:10 i\n"
              "2:12-2:13 0\n"
              "2:15-2:16 n\n"
              "2:17-2:25 { a(); }\n"
              "2:19-2:22 a()\n"
              "2:19-2:20 a\n"
              "3:5-3:15 for xs { }\n"
              "3:5-3:8 for\n"
              "3:5-3:8 for\n"
              "3:9-3:11 xs\n"
              "3:12-3:15 { }\n"
              "4:5-4:17 a, b := g();\n"
              "4:5-4:6 a\n"
              "4:8-4:9 b\n"
              "4:13-4:16 g()\n"
              "4:13-4:14 g\n"
              "5:5-10:6 if x == {\\n    case 1;\\n        a();\\n        b();\\n    case;\\n    }\n"
              "5:8-5:9 x\n"
              "6:5-8:13 case 1;\\n        a();\\n        b();\n"
              "6:5-8:13 case 1;\\n        a();\\n        b();\n"
              "6:10-6:11 1\n"
              "7:9-7:12 a()\n"
              "7:9-7:10 a\n"
              "8:9-8:12 b()\n"
              "8:9-8:10 b\n"
              "9:5-9:10 case;\n"
              "9:5-9:10 case;\n"
              "11:5-11:26 p := Pair(u8, u8).{};\n"
              "11:10-11:25 Pair(u8, u8).{}\n"
              "11:10-11:22 Pair(u8, u8)\n"
              "11:15-11:17 u8\n"
              "11:19-11:21 u8\n"
              "12:5-12:21 v := J.Value.{};\n"
              "12:10-12:20 J.Value.{}\n"
              "12:10-12:17 J.Value\n"
              "13:5-13:15 t := T.{};\n"
              "13:10-13:14 T.{}\n"
              "13:10-13:11 T\n");
    arena_free(&a);
}

TEST(ranges_of_declarations) {
    // A declaration starts at its first token, a named import's at its
    // name, a using or $ parameter's and a using field's at the 'using' or
    // the '$'; a top-level #run { }'s procedure is the run's range.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "J :: #import \"json\";\n"
                              "E :: enum u8 { A; B :: 5; }\n"
                              "S :: union #tagged u8 { a: int; b: float; }\n"
                              "T :: struct { using v: V; union { a: int; b: float; }; }\n"
                              "P :: struct (N: int) { a: [N]int; }\n"
                              "g :: (using p: P, $N: int, $U: Type) {}\n"
                              "#run {}\n"),
              "1:1-1:21 J :: #import \"json\";\n"
              "2:1-2:28 E :: enum u8 { A; B :: 5; }\n"
              "2:11-2:13 u8\n"
              "2:16-2:18 A;\n"
              "2:19-2:26 B :: 5;\n"
              "2:24-2:25 5\n"
              "3:1-3:44 S :: union #tagged u8 { a: int; b: float; }\n"
              "3:20-3:22 u8\n"
              "3:25-3:32 a: int;\n"
              "3:28-3:31 int\n"
              "3:33-3:42 b: float;\n"
              "3:36-3:41 float\n"
              "4:1-4:57 T :: struct { using v: V; union { a: int; b: float; }; }\n"
              "4:15-4:26 using v: V;\n"
              "4:24-4:25 V\n"
              "4:27-4:55 union { a: int; b: float; };\n"
              "4:27-4:54 union { a: int; b: float; }\n"
              "4:35-4:42 a: int;\n"
              "4:38-4:41 int\n"
              "4:43-4:52 b: float;\n"
              "4:46-4:51 float\n"
              "5:1-5:36 P :: struct (N: int) { a: [N]int; }\n"
              "5:14-5:20 N: int\n"
              "5:17-5:20 int\n"
              "5:24-5:34 a: [N]int;\n"
              "5:27-5:33 [N]int\n"
              "5:28-5:29 N\n"
              "5:30-5:33 int\n"
              "6:1-6:40 g :: (using p: P, $N: int, $U: Type) {}\n"
              "6:7-6:17 using p: P\n"
              "6:16-6:17 P\n"
              "6:19-6:26 $N: int\n"
              "6:23-6:26 int\n"
              "6:28-6:36 $U: Type\n"
              "6:32-6:36 Type\n"
              "6:38-6:40 {}\n"
              "7:1-7:8 #run {}\n"
              "7:1-7:8 #run {}\n"
              "7:6-7:8 {}\n");
    arena_free(&a);
}

TEST(ranges_of_a_top_level_if) {
    // Each arm holds the arms after it; each branch's block its '}'.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "#if A { B :: 1; } else #if C { D :: 2; } else { E :: 3; }\n"),
              "1:1-1:58 #if A { B :: 1; } else #if C { D :: 2; } else { E :: 3; }\n"
              "1:5-1:6 A\n"
              "1:7-1:18 { B :: 1; }\n"
              "1:9-1:16 B :: 1;\n"
              "1:14-1:15 1\n"
              "1:24-1:58 #if C { D :: 2; } else { E :: 3; }\n"
              "1:28-1:29 C\n"
              "1:30-1:41 { D :: 2; }\n"
              "1:32-1:39 D :: 2;\n"
              "1:37-1:38 2\n"
              "1:47-1:58 { E :: 3; }\n"
              "1:49-1:56 E :: 3;\n"
              "1:54-1:55 3\n");
    arena_free(&a);
}

TEST(ranges_of_broken_headers_and_loads) {
    // A load missing its ';' ends at its string; a header with nothing
    // before its '{' is an empty error there.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "#import \"Basic\""), "1:1-1:16 #import \"Basic\"\n");
    // Each name in front of the one declared spans itself (issue #424).
    CHECK_STR(ranges_dump(&a, "Box Bag x :: 5;"),
              "1:1-1:4 Box\n1:5-1:8 Bag\n1:9-1:16 x :: 5;\n1:14-1:15 5\n");
    String dump = ranges_dump(&a, "f :: () {\n    while { }\n}\n");
    CHECK_EQ(lines_equal(dump, "2:11-2:11 "), 1);
    arena_free(&a);
}

TEST(ranges_of_every_kind_of_node) {
    // Each kind's children (ast_each_child), each with its range: an inner
    // postfix node ends with its own last token, not its outer one's; a
    // deferred statement holds its ';'; the block an else if's switch is
    // wrapped in spans the switch.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "f :: () {\n"
                              "    y := a[i].x + p.*.z + f(1)(2);\n"
                              "    u := -x;\n"
                              "    g(..xs);\n"
                              "    c := cast(int) y;\n"
                              "    s := size_of(T) + type_info(T);\n"
                              "    v := []int;\n"
                              "    w := #type [..]int;\n"
                              "    q: (int) -> int = h;\n"
                              "    r := #run g();\n"
                              "    defer x = 1;\n"
                              "    push_context c { }\n"
                              "    while c { b(); }\n"
                              "    if a { } else if x == { case 1; }\n"
                              "}\n"),
              "1:1-15:2 f :: () {\\n    y := a[i].x + p.*.z + f(1)(2);\\n    u := -x;\\n    g(..xs);\\n"
              "    c := cast(int) y;\\n    s := size_of(T) + type_info(T);\\n    v := []int;\\n    w := #type [..]int;\\n"
              "    q: (int) -> int = h;\\n    r := #run g();\\n    defer x = 1;\\n    push_context c { }\\n"
              "    while c { b(); }\\n    if a { } else if x == { case 1; }\\n}\n"
              "1:9-15:2 {\\n    y := a[i].x + p.*.z + f(1)(2);\\n    u := -x;\\n    g(..xs);\\n    c := cast(int) y;\\n"
              "    s := size_of(T) + type_info(T);\\n    v := []int;\\n    w := #type [..]int;\\n    q: (int) -> int = h;\\n"
              "    r := #run g();\\n    defer x = 1;\\n    push_context c { }\\n    while c { b(); }\\n"
              "    if a { } else if x == { case 1; }\\n}\n"
              "2:5-2:35 y := a[i].x + p.*.z + f(1)(2);\n"
              "2:10-2:34 a[i].x + p.*.z + f(1)(2)\n"
              "2:10-2:24 a[i].x + p.*.z\n"
              "2:10-2:16 a[i].x\n"
              "2:10-2:14 a[i]\n"
              "2:10-2:11 a\n"
              "2:12-2:13 i\n"
              "2:19-2:24 p.*.z\n"
              "2:19-2:22 p.*\n"
              "2:19-2:20 p\n"
              "2:27-2:34 f(1)(2)\n"
              "2:27-2:31 f(1)\n"
              "2:27-2:28 f\n"
              "2:29-2:30 1\n"
              "2:32-2:33 2\n"
              "3:5-3:13 u := -x;\n"
              "3:10-3:12 -x\n"
              "3:11-3:12 x\n"
              "4:5-4:12 g(..xs)\n"
              "4:5-4:6 g\n"
              "4:7-4:11 ..xs\n"
              "4:9-4:11 xs\n"
              "5:5-5:22 c := cast(int) y;\n"
              "5:10-5:21 cast(int) y\n"
              "5:15-5:18 int\n"
              "5:20-5:21 y\n"
              "6:5-6:36 s := size_of(T) + type_info(T);\n"
              "6:10-6:35 size_of(T) + type_info(T)\n"
              "6:10-6:20 size_of(T)\n"
              "6:18-6:19 T\n"
              "6:23-6:35 type_info(T)\n"
              "6:33-6:34 T\n"
              "7:5-7:16 v := []int;\n"
              "7:10-7:15 []int\n"
              "7:10-7:15 []int\n"
              "7:12-7:15 int\n"
              "8:5-8:24 w := #type [..]int;\n"
              "8:10-8:23 #type [..]int\n"
              "8:16-8:23 [..]int\n"
              "8:20-8:23 int\n"
              "9:5-9:25 q: (int) -> int = h;\n"
              "9:8-9:20 (int) -> int\n"
              "9:9-9:12 int\n"
              "9:17-9:20 int\n"
              "9:23-9:24 h\n"
              "10:5-10:19 r := #run g();\n"
              "10:10-10:18 #run g()\n"
              "10:15-10:18 g()\n"
              "10:15-10:16 g\n"
              "11:5-11:17 defer x = 1;\n"
              "11:11-11:17 x = 1;\n"
              "11:11-11:12 x\n"
              "11:15-11:16 1\n"
              "12:5-12:23 push_context c { }\n"
              "12:18-12:19 c\n"
              "12:20-12:23 { }\n"
              "13:5-13:21 while c { b(); }\n"
              "13:11-13:12 c\n"
              "13:13-13:21 { b(); }\n"
              "13:15-13:18 b()\n"
              "13:15-13:16 b\n"
              "14:5-14:38 if a { } else if x == { case 1; }\n"
              "14:8-14:9 a\n"
              "14:10-14:13 { }\n"
              "14:19-14:38 if x == { case 1; }\n"
              "14:19-14:38 if x == { case 1; }\n"
              "14:22-14:23 x\n"
              "14:29-14:36 case 1;\n"
              "14:29-14:36 case 1;\n"
              "14:34-14:35 1\n");
    arena_free(&a);
}

TEST(ranges_of_recovered_nodes) {
    // What the parser keeps of what it gave up on spans what it skipped: a
    // header's error the tokens before its '{' (a switch's '==' not among
    // them, read again as the switch's), a case's value its tokens to its
    // ';', the names a broken statement would have declared each its name,
    // a broken global what was skipped of it, up to the declaration after
    // it; a load or a library missing its ';' ends at its string, the
    // tokens skipped after it no part of it.
    Arena a = arena_make();
    CHECK_STR(ranges_dump(&a, "f :: () {\n"
                              "    if n 2 == { case; }\n"
                              "    if == { case; }\n"
                              "    while n 3 { }\n"
                              "    if z == {\n"
                              "    case 1 +;\n"
                              "        a();\n"
                              "    case }\n"
                              "    a, , c := f();\n"
                              "}\n"),
              "1:1-10:2 f :: () {\\n    if n 2 == { case; }\\n    if == { case; }\\n    while n 3 { }\\n    if z == {\\n"
              "    case 1 +;\\n        a();\\n    case }\\n    a, , c := f();\\n}\n"
              "1:9-10:2 {\\n    if n 2 == { case; }\\n    if == { case; }\\n    while n 3 { }\\n    if z == {\\n"
              "    case 1 +;\\n        a();\\n    case }\\n    a, , c := f();\\n}\n"
              "2:5-2:24 if n 2 == { case; }\n"
              "2:8-2:11 n 2\n"
              "2:17-2:22 case;\n"
              "2:17-2:22 case;\n"
              "3:5-3:20 if == { case; }\n"
              "3:8-3:8 \n"
              "3:13-3:18 case;\n"
              "3:13-3:18 case;\n"
              "4:5-4:18 while n 3 { }\n"
              "4:11-4:14 n 3\n"
              "4:15-4:18 { }\n"
              "5:5-8:11 if z == {\\n    case 1 +;\\n        a();\\n    case }\n"
              "5:8-5:9 z\n"
              "6:5-7:13 case 1 +;\\n        a();\n"
              "6:5-7:13 case 1 +;\\n        a();\n"
              "6:10-6:14 1 +;\n"
              "6:10-6:11 1\n"
              "7:9-7:12 a()\n"
              "7:9-7:10 a\n"
              "8:5-8:9 case\n"
              "8:5-8:9 case\n"
              "8:5-8:9 case\n"
              "9:5-9:19 a, , c := f();\n"
              "9:5-9:6 a\n"
              "9:10-9:11 c\n");
    CHECK_STR(ranges_dump(&a, "counter : int = 1 2; f :: () {}\n"
                              "total : int = 1 2;\n"
                              "g :: () {}\n"),
              "1:1-1:21 counter : int = 1 2;\n"
              "1:22-1:32 f :: () {}\n"
              "1:30-1:32 {}\n"
              "2:1-2:19 total : int = 1 2;\n"
              "3:1-3:11 g :: () {}\n"
              "3:9-3:11 {}\n");
    CHECK_STR(ranges_dump(&a, "#import \"Basic\" junk\n"
                              "#load \"a.rig\" more f :: () {}\n"
                              "lib :: #library \"x\" junk\n"
                              "g :: () {}\n"),
              "1:1-1:16 #import \"Basic\"\n"
              "2:1-2:14 #load \"a.rig\"\n"
              "2:20-2:30 f :: () {}\n"
              "2:28-2:30 {}\n"
              "3:1-3:20 lib :: #library \"x\"\n"
              "4:1-4:11 g :: () {}\n"
              "4:9-4:11 {}\n");
    // A type or a procedure closed after what was pasted into it ends at its
    // own '}', and what was pasted spans its own text.
    CHECK_STR(ranges_dump(&a, "S :: struct {\n"
                              "    a: int;\n"
                              "h :: () { }\n"
                              "    b: int;\n"
                              "}\n"
                              "f :: () {\n"
                              "    a();\n"
                              "g :: () { }\n"
                              "    b();\n"
                              "}\n"),
              "1:1-5:2 S :: struct {\\n    a: int;\\nh :: () { }\\n    b: int;\\n}\n"
              "3:1-3:12 h :: () { }\n"
              "3:9-3:12 { }\n"
              "6:1-10:2 f :: () {\\n    a();\\ng :: () { }\\n    b();\\n}\n"
              "6:9-10:2 {\\n    a();\\ng :: () { }\\n    b();\\n}\n"
              "7:5-7:8 a()\n"
              "7:5-7:6 a\n"
              "8:1-8:12 g :: () { }\n"
              "8:9-8:12 { }\n"
              "9:5-9:8 b()\n"
              "9:5-9:6 b\n");
    arena_free(&a);
}

TEST(a_modify_block_has_its_range) {
    // A #modify block, reached through its generic (Ast_Proc.modify), is a
    // procedure from its directive to its '}'; its results, written
    // nowhere, span the directive.
    Arena a = arena_make();
    const char *text = "g :: ($T: Type) #modify { return true; } {}\n";
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK(file->procs.count == 1 && file->procs[0]->modify);
    if (file->procs.count == 1 && file->procs[0]->modify) {
        Ranges r = {&a, text, {}};
        add_range(file->procs[0]->modify->proc, &r);
        String dump = string_printf(&a, "");
        for (s64 i = 0; i < r.ranges.count; i++) {
            dump = string_printf(&a, STR_FMT STR_FMT "\n", STR_ARG(dump), STR_ARG(r.ranges[i].line));
        }
        CHECK_STR(dump, "1:17-1:41 #modify { return true; }\n"
                        "1:17-1:24 #modify\n"
                        "1:17-1:24 #modify\n"
                        "1:25-1:41 { return true; }\n"
                        "1:27-1:39 return true;\n"
                        "1:34-1:38 true\n");
        array_free(&r.ranges);
    }
    token_list_free(list);
    arena_free(&a);
}

// How many arms an if's chain, or an #if's, has from `first`, walked as
// every walk does: along a loop (ast_next_arm), no call deeper an arm.
static s64 count_arms(Ast *first) {
    s64 arms = 0;
    for (Ast *arm = first; arm; arm = ast_next_arm(arm)) arms++;
    return arms;
}

static void count_child(Ast *, void *data) {
    (*(s64 *)data)++;
}

// Counts node and every node under it, walked as add_range walks them (its
// children recursively, an if's arms along a loop), keeping no text: a
// tree of 10,000 arms is too big to print each node's.
static void count_nodes(Ast *node, void *data) {
    for (; node; node = ast_next_arm(node)) {
        (*(s64 *)data)++;
        ast_each_child(node, count_nodes, data);
    }
}

TEST(a_walk_follows_10000_arms_along_a_loop) {
    // An arm's next arm is no child of it (ast_each_child), so a walk that
    // recurses through its children goes no deeper an arm: a chain of
    // generated arms may be long (else_if_chains_of_10000_arms).
    const s64 ARMS = 10000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(2 * ARMS * 64 + 4096), 1);
    char *at = text;
    at += test_sprintf(at, "f :: () {\n");
    at = else_if_arms(at, ARMS, "    ", "g(%lld);");
    at += test_sprintf(at, "    else { }\n");
    for (s64 i = 0; i < ARMS; i++) {
        at += test_sprintf(at, "    %s#if X == %lld { g(%lld); }\n", i ? "else " : "", (long long)i, (long long)i);
    }
    test_sprintf(at, "}\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    Ast_Block *body = file->procs[0]->body;
    CHECK_EQ(body->statements.count, 2);
    for (s64 i = 0; i < body->statements.count; i++) {
        Ast *first = body->statements[i];
        CHECK_EQ(count_arms(first), ARMS);
        // The first arm's children: its condition and its block, not the
        // arm after it.
        s64 children = 0;
        ast_each_child(first, count_child, &children);
        CHECK_EQ(children, 2);
    }
    // And the whole tree, walked as the range tests walk it.
    s64 nodes = 0;
    count_nodes(file->procs[0], &nodes);
    CHECK(nodes > 2 * ARMS * 4);
    token_list_free(list);
    arena_free(&a);
}

TEST(a_top_level_if_chain_of_100000_arms_on_one_line) {
    // A generated chain may be long, and all on one line: whether an else is
    // the #if's around the chain (parse_if_directive) is told without
    // walking that line back at every arm, which took time that grew with
    // the square of their count. Nothing here measures the time, but with
    // this many arms such a walk takes minutes, not a fraction of a second.
    const s64 ARMS = 100000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(ARMS * 64 + 64), 1);
    char *at = text;
    at += test_sprintf(at, "#if A {\n    ");
    for (s64 i = 0; i < ARMS; i++) {
        at += test_sprintf(at, "%s#if B == %lld { X :: %lld; }", i ? " else " : "", (long long)i, (long long)i);
    }
    test_sprintf(at, "\n}\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_Block *branch = file->ifs[0]->then_block;
        CHECK_EQ(branch->statements.count, 1);
        if (branch->statements.count == 1) CHECK_EQ(count_arms(branch->statements[0]), ARMS);
    }
    token_list_free(list);
    arena_free(&a);
}

TEST(body_if_chains_of_100000_arms_on_one_line) {
    // The same of an if's chain and an #if's in a body, where whether an else
    // is an outer if's (else_of_an_outer_if) is asked at every arm.
    const s64 ARMS = 100000;
    const char *keywords[] = {"if", "#if"};
    Arena a = arena_make();
    for (const char *keyword : keywords) {
        char *text = (char *)arena_alloc(&a, (u64)(ARMS * 64 + 64), 1);
        char *at = text;
        at += test_sprintf(at, "f :: () { ");
        for (s64 i = 0; i < ARMS; i++) {
            at += test_sprintf(at, "%s%s x == %lld { }", i ? " else " : "", keyword, (long long)i);
        }
        test_sprintf(at, " }\n");
        Token_List *list = src(text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_EQ(list->diag.error_count, 0);
        CHECK_EQ(file->procs.count, 1);
        if (file->procs.count == 1) {
            Ast_Block *body = file->procs[0]->body;
            CHECK_EQ(body->statements.count, 1);
            if (body->statements.count == 1) CHECK_EQ(count_arms(body->statements[0]), ARMS);
        }
        token_list_free(list);
    }
    arena_free(&a);
}

TEST(a_top_level_if_branch_with_100000_elses_at_its_column) {
    // Whether a '}' is missing before an else (else_after_missing_close) is
    // asked at each else whose line begins left of its #if's, valid or not.
    // The rest of the file isn't read again each time, which took time that
    // grew with the square of the elses' count, as in the test above.
    const s64 IFS = 100000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(IFS * 64 + 64), 1);
    char *at = text;
    at += test_sprintf(at, "#if A {\n");
    for (s64 i = 0; i < IFS; i++) at += test_sprintf(at, "  #if B {\n    X :: 1;\n  }\nelse {\n    X :: 2;\n}\n");
    test_sprintf(at, "}\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) CHECK_EQ(file->ifs[0]->then_block->statements.count, IFS);
    token_list_free(list);
    arena_free(&a);
}

TEST(column_1_ifs_in_30000_structs_never_closed) {
    // Whether a type's '}' is missing (type_close) is asked at the #if in
    // each struct here. As many '}'s too many come at the end of the file, so
    // each time the answer depends on the declaration in column 1 before
    // them (closes_before_declaration), past all the lines between. Those
    // aren't read again each time, which took time that grew with the square
    // of the structs' count. Nothing here measures the time, as in the tests
    // above, but such a walk takes over a minute, not a fraction of a second.
    const s64 STRUCTS = 30000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(STRUCTS * 128 + 64), 1);
    char *at = text;
    for (s64 i = 0; i < STRUCTS; i++) at += test_sprintf(at, "    S :: struct {\n        x: int;\n#if A { y: int; }\n");
    for (s64 i = 0; i < STRUCTS; i++) at += test_sprintf(at, "    g :: () { }\n");
    for (s64 i = 0; i < STRUCTS; i++) at += test_sprintf(at, "f :: () { } }\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    // Each struct's '}' missing, and each '}' too many.
    CHECK_EQ(list->diag.error_count, 2 * STRUCTS);
    CHECK_EQ(file->ifs.count, STRUCTS);
    token_list_free(list);
    arena_free(&a);
}

TEST(headers_missing_their_brace_on_30000_split_literals_lines) {
    // The search for a header's '{' goes on past a line that a literal split
    // after its '.' ends (header_brace), but not past the header's ';': the
    // lines after it aren't read again for each statement on them, which took
    // time that grew with the square of the lines' count, as in the tests
    // above.
    const s64 LINES = 30000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(LINES * 32 + 64), 1);
    char *at = text;
    at += test_sprintf(at, "f :: () {\n");
    for (s64 i = 0; i < LINES; i++) at += test_sprintf(at, "if a b (S.\n{ 1 }); ");
    test_sprintf(at, "\n}\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(list->diag.error_count >= LINES);
    CHECK_EQ(file->procs.count, 1);
    token_list_free(list);
    arena_free(&a);
}

TEST(a_top_level_list_of_100000_names) {
    // Each name in front of the last keeps an entry (only_names_before), made
    // without reading the rest of the list again (looks_declared), which took
    // time that grew with the square of the names' count, as in the tests
    // above.
    const s64 NAMES = 100000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(NAMES * 32 + 64), 1);
    char *at = text;
    for (s64 i = 0; i < NAMES; i++) at += test_sprintf(at, "%sa%lld", i ? ", " : "", (long long)i);
    test_sprintf(at, " := 5;\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 1);
    CHECK_EQ(file->procs.count, NAMES - 1);
    CHECK_EQ(file->globals.count, 1);
    token_list_free(list);
    arena_free(&a);
}

TEST(a_statement_of_100000_words) {
    // Each word of a declaration written as in C is declared as it comes
    // (recover_statement), not looked for among those before it, which took
    // time that grew with the square of the words' count, as in the tests
    // above.
    const s64 WORDS = 100000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(WORDS * 32 + 64), 1);
    char *at = text;
    at += test_sprintf(at, "f :: () {\n   ");
    for (s64 i = 0; i < WORDS; i++) at += test_sprintf(at, " a%lld", (long long)i);
    test_sprintf(at, ";\n}\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 1);
    CHECK_EQ(file->procs.count, 1);
    CHECK_EQ(file->procs[0]->body->statements.count, 1);
    CHECK_EQ(file->procs[0]->body->statements[0]->kind, AST_ERROR);
    CHECK_EQ(((Ast_Error *)file->procs[0]->body->statements[0])->declares.count, WORDS);
    token_list_free(list);
    arena_free(&a);
}

TEST(two_words_on_each_of_30000_lines) {
    // The words of a declaration written as in C end with their line
    // (after_words), so the lines after it aren't read again at each, which
    // took time that grew with the square of the lines' count, as in the tests
    // above.
    const s64 LINES = 30000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(LINES * 32 + 64), 1);
    char *at = text;
    for (s64 i = 0; i < LINES; i++) at += test_sprintf(at, "a%lld b\n", (long long)i);
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 1);
    CHECK_EQ(file->procs.count, 2);
    token_list_free(list);
    arena_free(&a);
}

TEST(bodies_read_past_their_brace_30000_times) {
    // Each body here is read on past the '}' that seems its own, up to the
    // next, as a literal's '{' is missing in it. Whether that one was pasted
    // is asked there (pasted_in_body), but where they all end isn't searched
    // for again each time (Parser.scanned), which took time that grew with the
    // square of the bodies' count, as in the tests above.
    const s64 BODIES = 30000;
    Arena a = arena_make();
    char *text = (char *)arena_alloc(&a, (u64)(BODIES * 64 + 64), 1);
    char *at = text;
    for (s64 i = 0; i < BODIES; i++) {
        at += test_sprintf(at, "h%lld :: () { if a { x = .1, 2}; }\n", (long long)i);
    }
    test_sprintf(at, "  } }\nmain :: () { }\n");
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK(list->diag.error_count >= BODIES);
    CHECK_EQ(file->procs.count, BODIES + 2);  // and a broken entry, for the '}' too many
    token_list_free(list);
    arena_free(&a);
}

TEST(a_clone_keeps_its_ranges) {
    // ast_clone copies every node's range (node_like): an instance's, a
    // struct instance's and every other clone's nodes span the text their
    // original does.
    Arena a = arena_make();
    const char *text = "f :: (n: int) -> int {\n"
                       "    x := (n + 1) * 2;\n"
                       "    if x > 2 { return x; } else if x < 0 { return 0; }\n"
                       "    for i: 0..n { x += i; }\n"
                       "    return x;\n"
                       "}\n";
    Token_List *list = src(text);
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(list->diag.error_count, 0);
    Ranges original = {&a, text, {}};
    add_range(file->procs[0], &original);
    Ranges clone = {&a, text, {}};
    add_range(ast_clone(&a, file->procs[0]), &clone);
    CHECK_EQ(clone.ranges.count, original.ranges.count);
    for (s64 i = 0; i < original.ranges.count && i < clone.ranges.count; i++) {
        CHECK(string_eq(clone.ranges[i].line, original.ranges[i].line));
    }
    CHECK(original.ranges.count > 20);
    CHECK_STR(original.ranges[0].line, "1:1-6:2 f :: (n: int) -> int {\\n    x := (n + 1) * 2;\\n    if x > 2 { "
                                       "return x; } else if x < 0 { return 0; }\\n    for i: 0..n { x += i; }\\n    "
                                       "return x;\\n}");
    array_free(&original.ranges);
    array_free(&clone.ranges);
    token_list_free(list);
    arena_free(&a);
}
