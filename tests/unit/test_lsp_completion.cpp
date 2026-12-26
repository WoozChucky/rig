// test_lsp_completion.cpp: what rig lsp's completion, signature help and
// inlay hints read (src/lsp_completion.h, issue #314), apart from the
// server. The text before the cursor, lexed: whether the cursor is in a
// comment (a nested one too) or a string, the word typed and a directive's
// '#', the tokens' offsets past a byte-order mark, and brackets matched;
// and a whole text lexed, as rename reads it (issue #315).
// What is completed there, as the lexer sees it: a statement's start, the
// names, the members after a chain's `.` (one on the line before the word
// too, after `.*` and `context`), nothing after `1.`, in a number or in a
// comment, the expected type's members after a bare `.`, and the
// directives. A chain's steps; where a bare `.` takes its type from; the
// call around the cursor and its argument. And Rig's directives, read from
// the spec.
// Then names and types in one index (the index tests' `completion` program,
// with a module and Preload beside it): the names visible in a scope, a
// for's implicit names, the members a using parameter brings, a local
// hiding a top-level name; the top level's tiers, a module's names hidden
// from its importers, the runtime's `__` names, the built-in names; an #if
// branch not taken; every declaration of chosen names, none hidden, a
// using field's at each depth; declarations' types; chains' types by name and by the
// check's evidence, untouched or not; members of structs through using, of
// arrays and strings, of enums and tagged unions as a `.` after a name and
// a bare `.` list them, of Operating_System and of a module; the procedure
// a callee names; an argument's parameter's type, a ..T one's too; the
// procedure a place is in; the procedure a call calls, by the check's call
// where its `(` is untouched; and the type a bare `.` must be.
// Then completion's answer: the items' JSON, their order and kinds. Last,
// completion and resolve through the server, with test_lsp_checks.cpp's
// stand-in child: before any check has answered; the first program whose
// index holds the file, one whose #if branch the place is in last; a
// module's names; Preload's Context after `context.`; nothing in a string
// or a comment; an item resolved by its declaration's place now, after a
// newer check too, and one with nothing to add; one typing has moved, by
// its name alone, in one program and in two; the params refused; and
// plain text for a client that prefers it. Last, signature help: a label's
// parameters, split as written, and the one an argument fills, a ..T one's
// for every argument from it on; the SignatureHelp's JSON, its parameters'
// offsets in UTF-16 and UTF-8; and through the server, a call typed since
// the check, a module's procedure, a field of a procedure type, the units
// the client agreed, the places with no call to show (a string, a comment
// or a block in a call, and no index), the check's call while its callee
// and `(` are untouched, and a `__` procedure called by its full name.
// Last, inlay hints: their JSON; and through the server, the hints of every
// program that holds the file, each place once, none from a stale index,
// none for a name typed on, the params refused, and the refresh asked after
// each answer kept, of a client that takes it alone.

#include "test.h"

#include "../../src/lsp_completion.h"

// The text `marked` with its one '|' taken out, in the arena, read before
// the cursor that was there into *b.
static String completion_before(Arena *a, const char *marked, Lsp_Before *b) {
    String m = str(marked);
    u8 *bytes = arena_new_array<u8>(a, m.count);
    s64 n = 0, cursor = -1;
    for (s64 i = 0; i < m.count; i++) {
        if (m.data[i] == '|') {
            cursor = n;
        } else {
            bytes[n++] = m.data[i];
        }
    }
    RIG_ASSERT(cursor >= 0);
    String text = {bytes, n};
    lsp_before(a, text, cursor, b);
    return text;
}

// The text [start, end) a chain's steps cover, from its head to its last.
static String completion_chain_text(String text, Array<Lsp_Step> steps) {
    if (steps.count == 0) return {};
    return string_slice(text, steps[0].start, steps[steps.count - 1].end - steps[0].start);
}

// Checks what the cursor of `marked` is in.
static void check_inside(const char *marked, Lsp_Inside inside) {
    Arena a = arena_make();
    Lsp_Before b = {};
    completion_before(&a, marked, &b);
    if (b.inside != inside) fprintf(stderr, "  in %s\n", marked);
    CHECK_EQ(b.inside, inside);
    lsp_before_free(&b);
    arena_free(&a);
}

TEST(lsp_before_inside) {
    check_inside("x := \"ab|", LSP_IN_STRING);
    check_inside("x := \"ab\"|", LSP_IN_CODE);
    check_inside("// x|", LSP_IN_COMMENT);
    check_inside("/* /* */ x|", LSP_IN_COMMENT);
    check_inside("/* /* */ */ x|", LSP_IN_CODE);
    check_inside("\"//\" x|", LSP_IN_CODE);
    check_inside("x //\n y|", LSP_IN_CODE);
    // An unterminated string ends before its line break: the next line is
    // code, and a comment there is a comment.
    check_inside("x := \"ab\n y|", LSP_IN_CODE);
    check_inside("x := \"ab\n // y|", LSP_IN_COMMENT);
    // A `//` inside a closed block comment starts nothing.
    check_inside("/* // */ x|", LSP_IN_CODE);
    // Nor one inside a nested comment's outer one, closed after it.
    check_inside("/* a /* b */ // c */ x|", LSP_IN_CODE);
    check_inside("y; /* /* */ // */ x|", LSP_IN_CODE);
    // A '#' in a comment or a string leaves the cursor there, where
    // nothing is completed (lsp_completion_kinds).
    check_inside("// #lo|", LSP_IN_COMMENT);
    check_inside("print(\"#lo|", LSP_IN_STRING);
    // A string with a bad escape, closed, is a TOKEN_ERROR too, but the
    // cursor after it is in the code.
    check_inside("x := \"a\\q\"|", LSP_IN_CODE);
}

TEST(lsp_before_word) {
    Arena a = arena_make();
    Lsp_Before b = {};

    completion_before(&a, "    pars|", &b);
    CHECK_EQ(b.word_start, 4);
    CHECK(!b.directive);
    CHECK_EQ(b.tokens.count, 0);
    lsp_before_free(&b);

    // The word ends at the cursor, inside a name.
    completion_before(&a, "x.na|me", &b);
    CHECK_EQ(b.word_start, 2);
    CHECK_EQ(b.tokens.count, 2);
    lsp_before_free(&b);

    completion_before(&a, "#lo|", &b);
    CHECK(b.directive);
    CHECK_EQ(b.word_start, 1);
    CHECK_EQ(b.tokens.count, 0);
    lsp_before_free(&b);

    // A '#' alone is a directive's, its word empty.
    completion_before(&a, "f :: () #|", &b);
    CHECK(b.directive);
    CHECK_EQ(b.word_start, 9);
    CHECK_EQ(b.tokens.count, 4);
    lsp_before_free(&b);

    completion_before(&a, "x := a.|", &b);
    CHECK_EQ(b.word_start, 7);
    CHECK_EQ(b.tokens.count, 4);
    if (b.tokens.count == 4) {
        CHECK_EQ(b.tokens[3].kind, TOKEN_DOT);
        CHECK_EQ(b.tokens[3].start, 6);
        CHECK_EQ(b.tokens[3].end, 7);
    }
    lsp_before_free(&b);

    // A byte-order mark: the lexer's columns start after it, the offsets
    // count its three bytes. A directive's text has its '#'.
    completion_before(&a, "\xEF\xBB\xBF#load \"x.rig\";\nm|", &b);
    CHECK_EQ(b.word_start, 18);
    CHECK_EQ(b.tokens.count, 3);
    if (b.tokens.count == 3) {
        CHECK_EQ(b.tokens[0].kind, TOKEN_DIRECTIVE);
        CHECK_EQ(b.tokens[0].start, 3);
        CHECK_EQ(b.tokens[0].end, 8);
        CHECK_STR(b.tokens[0].text, "#load");
        CHECK_EQ(b.tokens[1].kind, TOKEN_STRING);
        CHECK_EQ(b.tokens[1].start, 9);
        CHECK_EQ(b.tokens[1].end, 16);
        CHECK_STR(b.tokens[1].text, "\"x.rig\"");
        CHECK_EQ(b.tokens[2].start, 16);
    }
    lsp_before_free(&b);

    // Tokens on later lines, after a \r\n.
    completion_before(&a, "a;\r\n  bc;\n d|", &b);
    CHECK_EQ(b.tokens.count, 4);
    if (b.tokens.count == 4) {
        CHECK_EQ(b.tokens[2].start, 6);
        CHECK_STR(b.tokens[2].text, "bc");
        CHECK_EQ(b.tokens[3].start, 8);
    }
    lsp_before_free(&b);

    // An offset outside the text is made 0 or its end: the bytes after the
    // text, here more of the buffer, are never read.
    String buffer = str("f(a, ab;cdefg");
    String text = {buffer.data, 7};
    lsp_before(&a, text, -1, &b);
    CHECK_EQ(b.word_start, 0);
    CHECK_EQ(b.tokens.count, 0);
    lsp_before_free(&b);
    lsp_before(&a, text, text.count + 5, &b);
    CHECK_EQ(b.word_start, 5);
    CHECK_EQ(b.tokens.count, 4);
    lsp_before_free(&b);

    // A word that starts with a digit is a number's.
    completion_before(&a, "x := 0x1F|", &b);
    CHECK(b.number);
    CHECK_EQ(b.word_start, 5);
    lsp_before_free(&b);
    completion_before(&a, "x := s32|", &b);
    CHECK(!b.number);
    lsp_before_free(&b);
    arena_free(&a);
}

TEST(lsp_before_brackets) {
    Arena a = arena_make();
    Lsp_Before b = {};
    // f ( a [ 1 ] , { b } ) g (: 0 to 12.
    completion_before(&a, "f(a[1], {b}) g(|", &b);
    CHECK_EQ(b.tokens.count, 13);
    if (b.tokens.count == 13) {
        CHECK_EQ(b.tokens[10].match, 1);
        CHECK_EQ(b.tokens[1].match, 10);
        CHECK_EQ(b.tokens[5].match, 3);
        CHECK_EQ(b.tokens[3].match, 5);
        CHECK_EQ(b.tokens[9].match, 7);
        CHECK_EQ(b.tokens[12].match, -1);
        CHECK_EQ(b.tokens[0].match, -1);
    }
    lsp_before_free(&b);

    // { f ( } ): the } closes the {, giving up the ( inside, and the ) has
    // nothing left to close.
    completion_before(&a, "{ f( } ) |", &b);
    CHECK_EQ(b.tokens.count, 5);
    if (b.tokens.count == 5) {
        CHECK_EQ(b.tokens[0].match, 3);
        CHECK_EQ(b.tokens[3].match, 0);
        CHECK_EQ(b.tokens[2].match, -1);
        CHECK_EQ(b.tokens[4].match, -1);
    }
    lsp_before_free(&b);
    arena_free(&a);
}

// Checks token `i` of `tokens`: its kind, its bytes [start, end), and its
// partner (-1 for none).
static void check_token(Array<Lsp_Token> tokens, s64 i, Token_Kind kind, s64 start, s64 end, s32 match = -1) {
    CHECK(i < tokens.count);
    if (i >= tokens.count) return;
    CHECK_EQ(tokens[i].kind, kind);
    CHECK_EQ(tokens[i].start, start);
    CHECK_EQ(tokens[i].end, end);
    CHECK_EQ(tokens[i].match, match);
}

TEST(lsp_tokens_whole_text) {
    Arena a = arena_make();
    Array<Lsp_Token> tokens = {};

    // Every token, none for the comment, brackets matched; a string's
    // bytes are its quotes' too.
    lsp_tokens(&a, str("a.b(c) // d\n\"e\" f"), &tokens);
    CHECK_EQ(tokens.count, 8);
    check_token(tokens, 0, TOKEN_IDENT, 0, 1);
    check_token(tokens, 1, TOKEN_DOT, 1, 2);
    check_token(tokens, 2, TOKEN_IDENT, 2, 3);
    check_token(tokens, 3, TOKEN_LPAREN, 3, 4, 5);
    check_token(tokens, 4, TOKEN_IDENT, 4, 5);
    check_token(tokens, 5, TOKEN_RPAREN, 5, 6, 3);
    check_token(tokens, 6, TOKEN_STRING, 12, 15);
    check_token(tokens, 7, TOKEN_IDENT, 16, 17);
    if (tokens.count == 8) {
        CHECK_STR(tokens[2].text, "b");
        CHECK_STR(tokens[7].text, "f");
    }

    // A text that ends in a name, with no line break after it: the name is
    // a token, not a word typed as lsp_before takes it. The tokens are
    // cleared first.
    lsp_tokens(&a, str("x := count"), &tokens);
    CHECK_EQ(tokens.count, 3);
    check_token(tokens, 2, TOKEN_IDENT, 5, 10);
    if (tokens.count == 3) CHECK_STR(tokens[2].text, "count");

    // A byte-order mark: every offset counts its three bytes.
    lsp_tokens(&a, str("\xEF\xBB\xBF" "a.b(c) // d\n\"e\" f"), &tokens);
    CHECK_EQ(tokens.count, 8);
    check_token(tokens, 0, TOKEN_IDENT, 3, 4);
    check_token(tokens, 3, TOKEN_LPAREN, 6, 7, 5);
    check_token(tokens, 6, TOKEN_STRING, 15, 18);
    check_token(tokens, 7, TOKEN_IDENT, 19, 20);

    // An empty text has none.
    lsp_tokens(&a, str(""), &tokens);
    CHECK_EQ(tokens.count, 0);

    array_free(&tokens);
    arena_free(&a);
}

// Checks what is completed at the cursor of `marked`, and, for MEMBERS and
// EXPECTED, that the `.` is token `dot`.
static void check_completion_kind(const char *marked, Lsp_Completion_Kind kind, s32 dot = -1) {
    Arena a = arena_make();
    Lsp_Before b = {};
    completion_before(&a, marked, &b);
    Lsp_Completion_At at = lsp_completion_at(&b);
    if (at.kind != kind) fprintf(stderr, "  at %s\n", marked);
    CHECK_EQ(at.kind, kind);
    if (kind == LSP_COMPLETE_MEMBERS || kind == LSP_COMPLETE_EXPECTED) {
        CHECK_EQ(at.dot, dot);
    } else {
        CHECK_EQ(at.dot, -1);
    }
    lsp_before_free(&b);
    arena_free(&a);
}

TEST(lsp_completion_kinds) {
    check_completion_kind("main :: () { sh|", LSP_COMPLETE_STATEMENT);
    check_completion_kind("x := 1; sh|", LSP_COMPLETE_STATEMENT);
    check_completion_kind("|", LSP_COMPLETE_STATEMENT);
    check_completion_kind("f :: () {}\n|", LSP_COMPLETE_STATEMENT);
    // A scope directive is written alone, with no `;`: a declaration, an
    // operator's too, starts after it. After `else` comes an `if`.
    check_completion_kind("#scope_file\noper|", LSP_COMPLETE_STATEMENT);
    check_completion_kind("#scope_module\n|", LSP_COMPLETE_STATEMENT);
    check_completion_kind("if x {} else i|", LSP_COMPLETE_STATEMENT);
    // Any other directive goes on with what it is in.
    check_completion_kind("x := #run f|", LSP_COMPLETE_NAMES);

    check_completion_kind("x := sh|", LSP_COMPLETE_NAMES);
    check_completion_kind("for 0..n|", LSP_COMPLETE_NAMES);
    check_completion_kind("f(..v|", LSP_COMPLETE_NAMES);

    check_completion_kind("x := a.b|", LSP_COMPLETE_MEMBERS, 3);
    check_completion_kind("x := a.\n    sh|", LSP_COMPLETE_MEMBERS, 3);
    check_completion_kind("p.*.|", LSP_COMPLETE_MEMBERS, 3);
    check_completion_kind("f(x).|", LSP_COMPLETE_MEMBERS, 4);
    check_completion_kind("a[0].|", LSP_COMPLETE_MEMBERS, 4);
    check_completion_kind("context.|", LSP_COMPLETE_MEMBERS, 1);

    check_completion_kind("x := 1.|", LSP_COMPLETE_NOTHING);
    check_completion_kind("x := 1.5.|", LSP_COMPLETE_NOTHING);
    check_completion_kind("// a.|", LSP_COMPLETE_NOTHING);
    check_completion_kind("\"a.|\"", LSP_COMPLETE_NOTHING);
    // A number being typed: no name starts with a digit.
    check_completion_kind("x := 32|", LSP_COMPLETE_NOTHING);
    check_completion_kind("buf: [32|", LSP_COMPLETE_NOTHING);
    check_completion_kind("x := 0x1F|", LSP_COMPLETE_NOTHING);

    check_completion_kind("f(.|", LSP_COMPLETE_EXPECTED, 2);
    check_completion_kind("x = .|", LSP_COMPLETE_EXPECTED, 2);
    check_completion_kind("case .|", LSP_COMPLETE_EXPECTED, 1);
    // A `*` not after a `.` is a product's: the `.` after it is bare.
    check_completion_kind("a * .|", LSP_COMPLETE_EXPECTED, 2);

    check_completion_kind("#lo|", LSP_COMPLETE_STARTING_DIRECTIVES);
    check_completion_kind("x := 1;\n#|", LSP_COMPLETE_STARTING_DIRECTIVES);
    check_completion_kind("#scope_export\n#lo|", LSP_COMPLETE_STARTING_DIRECTIVES);
    check_completion_kind("#if A {} else #|", LSP_COMPLETE_STARTING_DIRECTIVES);
    check_completion_kind("f :: () #fo|", LSP_COMPLETE_DIRECTIVES);
    check_completion_kind("// #lo|", LSP_COMPLETE_NOTHING);
}

// Checks the chain before the `.` that ends `marked`: false for none, else
// steps of the kinds and names (empty for a step with none) given, each
// from the head, the last ending just before the `.`.
static void check_chain(const char *marked, s64 count, const Lsp_Step_Kind *kinds = nullptr,
                        const char *const *names = nullptr, const s64 *ends = nullptr) {
    Arena a = arena_make();
    Lsp_Before b = {};
    completion_before(&a, marked, &b);
    s32 dot = (s32)b.tokens.count - 1;
    CHECK(dot >= 0 && b.tokens[dot].kind == TOKEN_DOT);
    Array<Lsp_Step> steps = {};
    bool ok = lsp_chain(&b, dot - 1, &steps);
    if (ok != (count > 0)) fprintf(stderr, "  chain of %s\n", marked);
    CHECK(ok == (count > 0));
    CHECK_EQ(steps.count, count);
    if (steps.count == count) {
        for (s64 i = 0; i < count; i++) {
            CHECK_EQ(steps[i].kind, kinds[i]);
            CHECK_STR(steps[i].name, names[i]);
            CHECK_EQ(steps[i].start, 0);
            CHECK_EQ(steps[i].end, ends[i]);
        }
    }
    array_free(&steps);
    lsp_before_free(&b);
    arena_free(&a);
}

TEST(lsp_chains) {
    {
        const Lsp_Step_Kind kinds[] = {LSP_STEP_NAME, LSP_STEP_MEMBER, LSP_STEP_INDEX,
                                       LSP_STEP_MEMBER, LSP_STEP_CALL, LSP_STEP_DEREF};
        const char *const names[] = {"a", "b", "", "c", "", ""};
        const s64 ends[] = {1, 3, 6, 8, 11, 13};
        check_chain("a.b[1].c(2).*.|", 6, kinds, names, ends);
    }
    {
        const Lsp_Step_Kind kinds[] = {LSP_STEP_NAME, LSP_STEP_MEMBER, LSP_STEP_CALL};
        const char *const names[] = {"J", "f", ""};
        const s64 ends[] = {1, 3, 6};
        check_chain("J.f(1).|", 3, kinds, names, ends);
    }
    {
        // The keyword `context` is a chain's head (the plan's Settled 2).
        const Lsp_Step_Kind kinds[] = {LSP_STEP_NAME, LSP_STEP_MEMBER};
        const char *const names[] = {"context", "allocator"};
        const s64 ends[] = {7, 17};
        check_chain("context.allocator.|", 2, kinds, names, ends);
    }
    check_chain("(a).b.|", 0);
    check_chain("\"s\".|", 0);
    // A bare `.A` heads nothing.
    check_chain("x = .A.|", 0);
}

// Checks where the bare `.` that ends `marked` takes its type from: the
// kind, the chain's text (null for none), and an ARGUMENT's index.
static void check_expected(const char *marked, Lsp_Expected_Kind kind, const char *chain, s32 argument = -1) {
    Arena a = arena_make();
    Lsp_Before b = {};
    String text = completion_before(&a, marked, &b);
    Lsp_Completion_At at = lsp_completion_at(&b);
    CHECK_EQ(at.kind, LSP_COMPLETE_EXPECTED);
    Lsp_Expected e = lsp_expected_at(&b, at.dot);
    if (e.kind != kind) fprintf(stderr, "  expected at %s\n", marked);
    CHECK_EQ(e.kind, kind);
    CHECK_EQ(e.argument, argument);
    if (chain) {
        Array<Lsp_Step> steps = {};
        CHECK(lsp_chain(&b, e.last, &steps));
        CHECK_STR(completion_chain_text(text, steps), chain);
        array_free(&steps);
    } else {
        CHECK_EQ(e.last, -1);
    }
    lsp_before_free(&b);
    arena_free(&a);
}

TEST(lsp_expected_places) {
    check_expected("c: Color = .|", LSP_EXPECT_WRITTEN_TYPE, "Color");
    check_expected("c: J.Color = .|", LSP_EXPECT_WRITTEN_TYPE, "J.Color");

    // A default's written type, a parameter's or a field's.
    check_expected("f :: (m: Mode = .|", LSP_EXPECT_WRITTEN_TYPE, "Mode");
    // A written type that is no name nor `J.Name` is no enum's.
    check_expected("p: *Color = .|", LSP_EXPECT_NONE, nullptr);
    check_expected("a: [2]Color = .|", LSP_EXPECT_NONE, nullptr);
    check_expected("v: []J.Color = .|", LSP_EXPECT_NONE, nullptr);

    // `=` after a chain that starts a statement: its value's type.
    check_expected("c = .|", LSP_EXPECT_VALUE, "c");
    check_expected("x := 1;\nc = .|", LSP_EXPECT_VALUE, "c");
    check_expected("main :: () { s.mode = .|", LSP_EXPECT_VALUE, "s.mode");
    check_expected("if x { m = .|", LSP_EXPECT_VALUE, "m");
    check_expected("if x {}\nm = .|", LSP_EXPECT_VALUE, "m");
    check_expected("defer m = .|", LSP_EXPECT_VALUE, "m");
    // A literal's field is no value there.
    check_expected("s := Ship.{mode = .|", LSP_EXPECT_NONE, nullptr);
    check_expected("s := Ship.{id = 1, mode = .|", LSP_EXPECT_NONE, nullptr);
    check_expected("s: Ship = .{mode = .|", LSP_EXPECT_NONE, nullptr);

    check_expected("if s.mode == .|", LSP_EXPECT_VALUE, "s.mode");
    check_expected("if m != .|", LSP_EXPECT_VALUE, "m");

    check_expected("if #complete m == {\n case .A;\n case .|", LSP_EXPECT_CASE, "m");
    check_expected("if s.mode == {\n case .A; { f(); }\n case .|", LSP_EXPECT_CASE, "s.mode");
    // A `case` whose innermost open `{` is no switch's has nothing.
    check_expected("f :: () {\n case .|", LSP_EXPECT_NONE, nullptr);

    check_expected("return .|", LSP_EXPECT_RETURN, nullptr);

    check_expected("steer(a, .|", LSP_EXPECT_ARGUMENT, "steer", 1);
    check_expected("f(g(x), .|", LSP_EXPECT_ARGUMENT, "f", 1);
    check_expected("f(.|", LSP_EXPECT_ARGUMENT, "f", 0);

    check_expected("x := .|", LSP_EXPECT_NONE, nullptr);
    check_expected("a + .|", LSP_EXPECT_NONE, nullptr);
    check_expected("v := Vec2.{1, .|", LSP_EXPECT_NONE, nullptr);
}

// Checks the call around the cursor of `marked`: none when `callee` is
// null, else the callee chain's text and the argument.
static void check_call(const char *marked, const char *callee, s32 argument = 0) {
    Arena a = arena_make();
    Lsp_Before b = {};
    String text = completion_before(&a, marked, &b);
    Lsp_Call_At call = {};
    bool ok = lsp_call_at(&b, &call);
    if (ok != (callee != nullptr)) fprintf(stderr, "  call at %s\n", marked);
    CHECK(ok == (callee != nullptr));
    if (ok && callee) {
        Array<Lsp_Step> steps = {};
        CHECK(lsp_chain(&b, call.callee_last, &steps));
        CHECK_STR(completion_chain_text(text, steps), callee);
        CHECK_EQ(call.open, call.callee_last + 1);
        CHECK_EQ(b.tokens[call.open].kind, TOKEN_LPAREN);
        CHECK_EQ(call.argument, argument);
        array_free(&steps);
    }
    lsp_before_free(&b);
    arena_free(&a);
}

TEST(lsp_calls_at) {
    check_call("steer(ships[0], |", "steer", 1);
    check_call("steer(ships[|", "steer", 0);
    check_call("f(g(1, 2), |", "f", 1);
    check_call("(a + |", nullptr);
    check_call("f(Vec2.{1, |", nullptr);
    check_call("f(\"(\", |", "f", 1);
    check_call("J.f(|", "J.f", 0);
    check_call("if (|", nullptr);
    // A group inside a call is passed; a parameter list is no call.
    check_call("f(a, (b + |", "f", 1);
    // So is the one a cast's type is followed by.
    check_call("putchar(cast(s32) (n % |", "putchar", 0);
    check_call("f(a, cast(int) (b + |", "f", 1);
    check_call("f(a, cast,trunc(int) (b + |", "f", 1);
    // The `(` of `cast,trunc(` opens the cast's type: no call of trunc.
    check_call("x := cast,trunc(|", nullptr);
    check_call("f(a, cast,trunc(|", "f", 1);
    check_call("f :: (a: int, |", nullptr);
    // A call is closed by its ): the one around it answers.
    check_call("f(g(1), x|", "f", 1);
    // A call of something that is no chain names nothing.
    check_call("f((g)(|", nullptr);
}

// The names of spec 2.7's directives, as its bullets list them: each
// bullet's leading `#NAME`s, separated by ", " or " and ".
static void completion_spec_directives(Arena *a, String spec, Array<String> *out) {
    s64 from = -1, to = -1;
    for (s64 i = 0; i + 8 <= spec.count; i++) {
        if (i > 0 && spec.data[i - 1] != '\n') continue;
        if (from < 0 && memcmp(spec.data + i, "### 2.7 ", 8) == 0) from = i;
        if (from >= 0 && memcmp(spec.data + i, "### 2.8 ", 8) == 0) {
            to = i;
            break;
        }
    }
    if (from < 0 || to < 0) return;
    for (s64 i = from; i < to; i++) {
        if (spec.data[i - 1] != '\n' || spec.data[i] != '-' || spec.data[i + 1] != ' ') continue;
        s64 j = i + 2;
        for (;;) {
            if (j + 2 > to || spec.data[j] != '`' || spec.data[j + 1] != '#') break;
            s64 end = j + 1;
            while (end < to && spec.data[end] != '`') end++;
            array_add(out, string_copy(a, string_slice(spec, j + 1, end - j - 1)));
            j = end + 1;
            if (j + 3 <= to && memcmp(spec.data + j, ", `", 3) == 0) {
                j += 2;
            } else if (j + 6 <= to && memcmp(spec.data + j, " and `", 6) == 0) {
                j += 5;
            } else {
                break;
            }
        }
    }
}

TEST(lsp_directives_are_the_spec_s) {
    Arena a = arena_make();
    // Paths are from the repository's root, where the tests run.
    String spec = {};
    if (!os_read_file(&a, str("docs/rig-spec.md"), &spec)) {
        test_fail(__FILE__, __LINE__, "reading docs/rig-spec.md");
        arena_free(&a);
        return;
    }
    Array<String> listed = {};
    completion_spec_directives(&a, spec, &listed);
    CHECK_EQ(listed.count, 22);
    const s64 count = (s64)(sizeof LSP_DIRECTIVES / sizeof LSP_DIRECTIVES[0]);
    CHECK_EQ(count, 22);
    for (s64 i = 0; i < listed.count; i++) {
        bool found = false;
        for (s64 j = 0; j < count; j++) found = found || string_eq(listed[i], str(LSP_DIRECTIVES[j]));
        if (!found) fprintf(stderr, "  the spec's " STR_FMT " isn't in LSP_DIRECTIVES\n", STR_ARG(listed[i]));
        CHECK(found);
    }
    for (s64 j = 0; j < count; j++) {
        s64 seen = 0;
        for (s64 i = 0; i < listed.count; i++) seen += string_eq(listed[i], str(LSP_DIRECTIVES[j])) ? 1 : 0;
        if (seen != 1) fprintf(stderr, "  %s is in spec 2.7 %lld times\n", LSP_DIRECTIVES[j], (long long)seen);
        CHECK_EQ(seen, 1);
    }

    s64 starting = 0;
    for (s64 j = 0; j < count; j++) starting += lsp_starts_a_statement(LSP_DIRECTIVES[j]) ? 1 : 0;
    CHECK_EQ(starting, 8);
    const char *const STARTING[] = {"#if",         "#run",         "#load",       "#import",
                                    "#scope_module", "#scope_file", "#scope_export", "#through"};
    for (const char *d : STARTING) CHECK(lsp_starts_a_statement(d));
    CHECK(!lsp_starts_a_statement("#foreign"));
    CHECK(!lsp_starts_a_statement("#complete"));

    array_free(&listed);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Names and types in one index

// The index tests' `completion` program (tests/lsp/index/completion/
// main.rig), file 0: its #import "Basic" made one of a module `shapes`, a
// named import of that module added on its second line, a procedure
// `shadow` with a local `Mode` added at its end, and the generic `each`
// left out. Preload's module.rig is file 1, and shapes' file 2.
static const char *const COMP_MAIN =
    "#import \"shapes\";\n"
    "S :: #import \"shapes\";\n"
    "Mode :: enum { FAST; SLOW; }\n"
    "\n"
    "Entity :: struct { id: int; }\n"
    "\n"
    "Ship :: struct {\n"
    "    using entity: Entity;\n"
    "    mode: Mode;\n"
    "    next: *Ship;\n"
    "}\n"
    "\n"
    "Shape :: union #tagged { circle: float32; empty: void; }\n"
    "\n"
    "steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship {\n"
    "    id = steps;\n"
    "    return s.next;\n"
    "}\n"
    "\n"
    "main :: () {\n"
    "    ships: [..]Ship;\n"
    "    for * ships { steer(it, .FAST); }\n"
    "    shape: Shape;\n"
    "    if shape == {\n"
    "        case .circle; print(\"%\\n\", it);\n"
    "        case;\n"
    "    }\n"
    "}\n"
    "\n"
    "// A named iterator is a declaration, no implicit name; a ..T parameter's\n"
    "// arguments are T's; a call's result is its first.\n"
    "split :: (s: *Ship, steps: int, modes: ..Mode) -> (*Ship, int) {\n"
    "    for m: modes { s.mode = m; }\n"
    "    return s, steps;\n"
    "}\n"
    "\n"
    "shadow :: () {\n"
    "    Mode :: 1;\n"
    "    n := Mode;\n"
    "}\n";

// Preload's, as far as completion reads it: Context's fields are Preload's
// own; Entity is a name the program declares too.
static const char *const COMP_PRELOAD =
    "Allocator :: struct { proc: int; data: *void; }\n"
    "Context :: struct {\n"
    "    allocator: Allocator;\n"
    "    temporary_storage: *Temporary_Storage;\n"
    "    allocation_location: Source_Code_Location;\n"
    "}\n"
    "__malloc :: (size: int) -> *void #foreign libc;\n"
    "Entity :: struct { name: string; }\n";

static const char *const COMP_SHAPES =
    "Circle :: struct { radius: float32; }\n"
    "#scope_module\n"
    "Hidden :: struct { x: int; }\n"
    "#scope_export\n"
    "__internal :: () {}\n";

// The index of the three as rig lsp-check writes it, every M(L,C) an
// offset in COMP_MAIN, P(L,C) in COMP_PRELOAD, H(L,C) in COMP_SHAPES, lines
// and columns from 0. The declarations' ids, in order: S 0; Mode 1, FAST
// 2, SLOW 3; Entity 4, id 5; Ship 6, entity 7, mode 8, next 9; Shape 10,
// circle 11, empty 12; steer 13, its s 14, mode 15, steps 16; main 17, its
// ships 18, shape 19; split 20, its s 21, steps 22, modes 23, m 24; shadow
// 25, its Mode 26, n 27; Preload's Allocator 28, Context 29, its allocator
// 30, temporary_storage 31, allocation_location 32, __malloc 33, Entity
// 34; shapes' Circle 35, Hidden 36, __internal 37. The scopes: Mode's 0,
// steer's body 1, main's 2, its for 3, its cases 4 and 5, split's body 6,
// its for 7, shadow's body 8.
static const char *const COMP_INDEX =
    "{\"files\":["
    "{\"path\":\"/proj/main.rig\",\"project\":true,\"hash\":\"0000000000000001\",\"module\":0,\"imports\":[2]},"
    "{\"path\":\"/rig/modules/Preload/module.rig\",\"project\":false,\"hash\":\"0000000000000002\",\"module\":1},"
    "{\"path\":\"/rig/modules/shapes/module.rig\",\"project\":false,\"hash\":\"0000000000000003\",\"module\":2}],"
    "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]},{\"name\":\"Preload\",\"file\":1,\"imports\":[]},"
    "{\"name\":\"shapes\",\"file\":2,\"imports\":[]}],"
    "\"preload\":1,"
    "\"declarations\":["
    "{\"name\":\"S\",\"kind\":\"module\",\"file\":0,\"at\":M(1,0),\"range\":[M(1,0),M(1,22)],"
    "\"visibility\":\"export\",\"display\":\"S :: #import \\\"shapes\\\"\"},"
    "{\"name\":\"Mode\",\"kind\":\"enum\",\"file\":0,\"at\":M(2,0),\"range\":[M(2,0),M(2,28)],"
    "\"visibility\":\"export\",\"display\":\"Mode :: enum { FAST; SLOW; }\",\"members\":[2,3]},"
    "{\"name\":\"FAST\",\"kind\":\"enum member\",\"file\":0,\"at\":M(2,15),\"range\":[M(2,15),M(2,20)],"
    "\"scope\":0,\"display\":\"Mode.FAST\"},"
    "{\"name\":\"SLOW\",\"kind\":\"enum member\",\"file\":0,\"at\":M(2,21),\"range\":[M(2,21),M(2,26)],"
    "\"scope\":0,\"display\":\"Mode.SLOW\"},"
    "{\"name\":\"Entity\",\"kind\":\"struct\",\"file\":0,\"at\":M(4,0),\"range\":[M(4,0),M(4,29)],"
    "\"visibility\":\"export\",\"display\":\"Entity :: struct { id: int; }\",\"members\":[5]},"
    "{\"name\":\"id\",\"kind\":\"field\",\"file\":0,\"at\":M(4,19),\"range\":[M(4,19),M(4,27)],"
    "\"display\":\"id: int\"},"
    "{\"name\":\"Ship\",\"kind\":\"struct\",\"file\":0,\"at\":M(6,0),\"range\":[M(6,0),M(10,1)],"
    "\"visibility\":\"export\",\"display\":\"Ship :: struct { using entity: Entity; mode: Mode; next: *Ship; }\","
    "\"members\":[7,8,9]},"
    "{\"name\":\"entity\",\"kind\":\"field\",\"file\":0,\"at\":M(7,10),\"range\":[M(7,4),M(7,25)],"
    "\"display\":\"entity: Entity\",\"type_declaration\":4,\"using\":true},"
    "{\"name\":\"mode\",\"kind\":\"field\",\"file\":0,\"at\":M(8,4),\"range\":[M(8,4),M(8,15)],"
    "\"display\":\"mode: Mode\",\"type_declaration\":1},"
    "{\"name\":\"next\",\"kind\":\"field\",\"file\":0,\"at\":M(9,4),\"range\":[M(9,4),M(9,16)],"
    "\"display\":\"next: *Ship\",\"type_declaration\":6},"
    "{\"name\":\"Shape\",\"kind\":\"union\",\"file\":0,\"at\":M(12,0),\"range\":[M(12,0),M(12,56)],"
    "\"visibility\":\"export\",\"display\":\"Shape :: union #tagged { circle: float32; empty: void; }\","
    "\"members\":[11,12]},"
    "{\"name\":\"circle\",\"kind\":\"field\",\"file\":0,\"at\":M(12,25),\"range\":[M(12,25),M(12,41)],"
    "\"display\":\"circle: float32\"},"
    "{\"name\":\"empty\",\"kind\":\"field\",\"file\":0,\"at\":M(12,42),\"range\":[M(12,42),M(12,54)],"
    "\"display\":\"empty: void\"},"
    "{\"name\":\"steer\",\"kind\":\"procedure\",\"file\":0,\"at\":M(14,0),\"range\":[M(14,0),M(17,1)],"
    "\"visibility\":\"export\",\"display\":\"steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship\","
    "\"parameters\":[\"s: *Ship\",\"mode: Mode\",\"steps: int\"],\"result\":\"*Ship\",\"result_declaration\":6,"
    "\"parameter_types\":[6,1,-1]},"
    "{\"name\":\"s\",\"kind\":\"parameter\",\"file\":0,\"at\":M(14,16),\"range\":[M(14,10),M(14,24)],\"scope\":1,"
    "\"display\":\"s: *Ship\",\"type_declaration\":6,\"using\":true},"
    "{\"name\":\"mode\",\"kind\":\"parameter\",\"file\":0,\"at\":M(14,26),\"range\":[M(14,26),M(14,36)],\"scope\":1,"
    "\"display\":\"mode: Mode\",\"type_declaration\":1},"
    "{\"name\":\"steps\",\"kind\":\"parameter\",\"file\":0,\"at\":M(14,38),\"range\":[M(14,38),M(14,52)],"
    "\"scope\":1,\"display\":\"steps: int\"},"
    "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":M(19,0),\"range\":[M(19,0),M(27,1)],"
    "\"visibility\":\"export\",\"display\":\"main :: ()\"},"
    "{\"name\":\"ships\",\"kind\":\"local\",\"file\":0,\"at\":M(20,4),\"range\":[M(20,4),M(20,20)],\"scope\":2,"
    "\"display\":\"ships: [..]Ship\",\"type_declaration\":6},"
    "{\"name\":\"shape\",\"kind\":\"local\",\"file\":0,\"at\":M(22,4),\"range\":[M(22,4),M(22,17)],\"scope\":2,"
    "\"display\":\"shape: Shape\",\"type_declaration\":10},"
    "{\"name\":\"split\",\"kind\":\"procedure\",\"file\":0,\"at\":M(31,0),\"range\":[M(31,0),M(34,1)],"
    "\"visibility\":\"export\",\"display\":\"split :: (s: *Ship, steps: int, modes: ..Mode) -> (*Ship, int)\","
    "\"comment\":[M(29,0),M(30,51)],\"parameters\":[\"s: *Ship\",\"steps: int\",\"modes: ..Mode\"],"
    "\"result\":\"*Ship\",\"result_declaration\":6,\"parameter_types\":[6,-1,1]},"
    "{\"name\":\"s\",\"kind\":\"parameter\",\"file\":0,\"at\":M(31,10),\"range\":[M(31,10),M(31,18)],\"scope\":6,"
    "\"display\":\"s: *Ship\",\"type_declaration\":6},"
    "{\"name\":\"steps\",\"kind\":\"parameter\",\"file\":0,\"at\":M(31,20),\"range\":[M(31,20),M(31,30)],"
    "\"scope\":6,\"display\":\"steps: int\"},"
    "{\"name\":\"modes\",\"kind\":\"parameter\",\"file\":0,\"at\":M(31,32),\"range\":[M(31,32),M(31,45)],"
    "\"scope\":6,\"display\":\"modes: ..Mode\",\"type_declaration\":1},"
    "{\"name\":\"m\",\"kind\":\"local\",\"file\":0,\"at\":M(32,8),\"range\":[M(32,8),M(32,9)],\"scope\":7,"
    "\"display\":\"m: Mode\",\"type_declaration\":1},"
    "{\"name\":\"shadow\",\"kind\":\"procedure\",\"file\":0,\"at\":M(36,0),\"range\":[M(36,0),M(39,1)],"
    "\"visibility\":\"export\",\"display\":\"shadow :: ()\"},"
    "{\"name\":\"Mode\",\"kind\":\"constant\",\"file\":0,\"at\":M(37,4),\"range\":[M(37,4),M(37,14)],\"scope\":8,"
    "\"display\":\"Mode :: 1\"},"
    "{\"name\":\"n\",\"kind\":\"local\",\"file\":0,\"at\":M(38,4),\"range\":[M(38,4),M(38,14)],\"scope\":8,"
    "\"display\":\"n: int\",\"inferred\":\"int\"},"
    "{\"name\":\"Allocator\",\"kind\":\"struct\",\"file\":1,\"at\":P(0,0),\"range\":[P(0,0),P(0,47)],"
    "\"visibility\":\"export\",\"display\":\"Allocator :: struct { proc: int; data: *void; }\"},"
    "{\"name\":\"Context\",\"kind\":\"struct\",\"file\":1,\"at\":P(1,0),\"range\":[P(1,0),P(5,1)],"
    "\"visibility\":\"export\",\"display\":\"Context :: struct { allocator: Allocator; temporary_storage: "
    "*Temporary_Storage; allocation_location: Source_Code_Location; }\",\"members\":[30,31,32]},"
    "{\"name\":\"allocator\",\"kind\":\"field\",\"file\":1,\"at\":P(2,4),\"range\":[P(2,4),P(2,25)],"
    "\"display\":\"allocator: Allocator\",\"type_declaration\":28},"
    "{\"name\":\"temporary_storage\",\"kind\":\"field\",\"file\":1,\"at\":P(3,4),\"range\":[P(3,4),P(3,42)],"
    "\"display\":\"temporary_storage: *Temporary_Storage\"},"
    "{\"name\":\"allocation_location\",\"kind\":\"field\",\"file\":1,\"at\":P(4,4),\"range\":[P(4,4),P(4,46)],"
    "\"display\":\"allocation_location: Source_Code_Location\"},"
    "{\"name\":\"__malloc\",\"kind\":\"procedure\",\"file\":1,\"at\":P(6,0),\"range\":[P(6,0),P(6,47)],"
    "\"visibility\":\"export\",\"display\":\"__malloc :: (size: int) -> *void #foreign libc\","
    "\"parameters\":[\"size: int\"],\"result\":\"*void\"},"
    "{\"name\":\"Entity\",\"kind\":\"struct\",\"file\":1,\"at\":P(7,0),\"range\":[P(7,0),P(7,34)],"
    "\"visibility\":\"export\",\"display\":\"Entity :: struct { name: string; }\"},"
    "{\"name\":\"Circle\",\"kind\":\"struct\",\"file\":2,\"at\":H(0,0),\"range\":[H(0,0),H(0,37)],"
    "\"visibility\":\"export\",\"display\":\"Circle :: struct { radius: float32; }\"},"
    "{\"name\":\"Hidden\",\"kind\":\"struct\",\"file\":2,\"at\":H(2,0),\"range\":[H(2,0),H(2,28)],"
    "\"visibility\":\"module\",\"display\":\"Hidden :: struct { x: int; }\"},"
    "{\"name\":\"__internal\",\"kind\":\"procedure\",\"file\":2,\"at\":H(4,0),\"range\":[H(4,0),H(4,19)],"
    "\"visibility\":\"export\",\"display\":\"__internal :: ()\"}],"
    "\"strings\":[[0,M(0,8),8,2],[0,M(1,13),8,2]],"
    "\"scopes\":["
    "{\"file\":0,\"range\":[M(2,0),M(2,28)],\"parent\":-1,\"names\":[[2,M(2,20)],[3,M(2,26)]]},"
    "{\"file\":0,\"range\":[M(14,63),M(17,1)],\"parent\":-1,"
    "\"names\":[[14,M(14,63)],[15,M(14,63)],[16,M(14,63)]]},"
    "{\"file\":0,\"range\":[M(19,11),M(27,1)],\"parent\":-1,\"names\":[[18,M(20,20)],[19,M(22,17)]]},"
    "{\"file\":0,\"range\":[M(21,16),M(21,37)],\"parent\":2,\"names\":[],"
    "\"implicit\":[[\"it\",\"*Ship\",6],[\"it_index\",\"int\",-1]]},"
    "{\"file\":0,\"range\":[M(24,8),M(25,8)],\"parent\":2,\"names\":[],\"implicit\":[[\"it\",\"float32\",-1]]},"
    "{\"file\":0,\"range\":[M(25,8),M(26,4)],\"parent\":2,\"names\":[]},"
    "{\"file\":0,\"range\":[M(31,63),M(34,1)],\"parent\":-1,"
    "\"names\":[[21,M(31,63)],[22,M(31,63)],[23,M(31,63)]]},"
    "{\"file\":0,\"range\":[M(32,17),M(32,32)],\"parent\":6,\"names\":[[24,M(32,17)]],"
    "\"implicit\":[[\"it_index\",\"int\",-1]]},"
    "{\"file\":0,\"range\":[M(36,13),M(39,1)],\"parent\":-1,\"names\":[[26,M(37,14)],[27,M(38,14)]]}]}";

// The offset of line `line`, column `col` of COMP_MAIN, both from 0.
static s64 comp_at(s32 line, s32 col) {
    return nav_offset(COMP_MAIN, line, col);
}

// COMP_INDEX with its places made offsets, read.
static Lsp_Index *comp_index(Arena *a) {
    Array<u8> out = {};
    for (const char *p = COMP_INDEX; *p; p++) {
        if ((*p == 'M' || *p == 'P' || *p == 'H') && p[1] == '(') {
            const char *text = *p == 'M' ? COMP_MAIN : *p == 'P' ? COMP_PRELOAD : COMP_SHAPES;
            char *end = nullptr;
            long line = strtol(p + 2, &end, 10);
            long col = strtol(end + 1, &end, 10);
            String n = string_printf(a, "%lld", (long long)nav_offset(text, (s32)line, (s32)col));
            for (s64 k = 0; k < n.count; k++) array_add(&out, n.data[k]);
            p = end;  // the ')'
            continue;
        }
        array_add(&out, (u8)*p);
    }
    String text = string_copy(a, String{out.data, out.count});
    array_free(&out);
    return nav_read(a, text);
}

// Where the first `name` of `names` is, -1 for nowhere; and how many there
// are.
static s64 comp_find(Array<Lsp_Name> names, const char *name) {
    for (s64 i = 0; i < names.count; i++) {
        if (string_eq(names[i].name, str(name))) return i;
    }
    return -1;
}

static s64 comp_count(Array<Lsp_Name> names, const char *name) {
    s64 n = 0;
    for (s64 i = 0; i < names.count; i++) n += string_eq(names[i].name, str(name)) ? 1 : 0;
    return n;
}

// Checks that `name` is among `names` once, of tier `tier` and kind `kind`,
// and declaration `declaration` (-1 for none).
static void check_name(Array<Lsp_Name> names, const char *name, Lsp_Tier tier, Lsp_Name_Kind kind,
                       s32 declaration) {
    s64 i = comp_find(names, name);
    if (i < 0) {
        fprintf(stderr, "  %s isn't visible\n", name);
        CHECK(i >= 0);
        return;
    }
    CHECK_EQ(comp_count(names, name), 1);
    CHECK_EQ(names[i].tier, tier);
    CHECK_EQ(names[i].kind, kind);
    CHECK_EQ(names[i].declaration, declaration);
}

// The names of `type`'s members, as lsp_members lists them into *members,
// joined by commas, in the arena.
static String comp_members(Arena *a, const Lsp_Index *x, Lsp_Type type, Lsp_Expected_Kind expected,
                           Array<Lsp_Member> *members, bool with_double_underscore = false) {
    lsp_members(a, x, type, expected, with_double_underscore, members);
    Array<u8> joined = {};
    for (s64 i = 0; i < members->count; i++) {
        if (i > 0) array_add(&joined, (u8)',');
        String name = (*members)[i].name;
        for (s64 k = 0; k < name.count; k++) array_add(&joined, name.data[k]);
    }
    String s = string_copy(a, String{joined.data, joined.count});
    array_free(&joined);
    return s;
}

TEST(lsp_visible_names_scopes) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};

    // Before main's for: ships, visible from its ';', and not shape,
    // declared below; then the top level.
    lsp_visible_names(x, 0, comp_at(21, 4), false, &names);
    CHECK(names.count > 1);
    if (names.count > 1) {
        CHECK_STR(names[0].name, "ships");
        CHECK_EQ(names[0].tier, LSP_TIER_SCOPE);
        CHECK_EQ(names[0].kind, LSP_NAME_DECLARATION);
        CHECK_EQ(names[0].declaration, 18);
        CHECK_EQ(names[1].tier, LSP_TIER_TOP);
    }
    CHECK_EQ(comp_find(names, "shape"), -1);
    check_name(names, "main", LSP_TIER_TOP, LSP_NAME_DECLARATION, 17);
    check_name(names, "steer", LSP_TIER_TOP, LSP_NAME_DECLARATION, 13);
    check_name(names, "Ship", LSP_TIER_TOP, LSP_NAME_DECLARATION, 6);
    // Another body's names are no scope's here.
    CHECK_EQ(comp_find(names, "steps"), -1);
    CHECK_EQ(comp_find(names, "it"), -1);

    // In the for's body: its implicit it and it_index, then ships.
    lsp_visible_names(x, 0, comp_at(21, 20), false, &names);
    CHECK(names.count > 3);
    if (names.count > 3) {
        CHECK_STR(names[0].name, "it");
        CHECK_EQ(names[0].kind, LSP_NAME_IMPLICIT);
        CHECK_EQ(names[0].tier, LSP_TIER_SCOPE);
        CHECK_EQ(names[0].declaration, -1);
        CHECK_STR(names[0].type, "*Ship");
        CHECK_EQ(names[0].type_declaration, 6);
        CHECK_STR(names[1].name, "it_index");
        CHECK_EQ(names[1].kind, LSP_NAME_IMPLICIT);
        CHECK_STR(names[1].type, "int");
        CHECK_EQ(names[1].type_declaration, -1);
        CHECK_STR(names[2].name, "ships");
        CHECK_EQ(names[3].tier, LSP_TIER_TOP);
    }

    // In steer's body: its parameters, then what using s brings, Ship's
    // own fields, but mode, which the parameter hides (spec 3.21), then
    // Entity's id, through Ship's using entity.
    lsp_visible_names(x, 0, comp_at(15, 4), false, &names);
    const char *const in_steer[] = {"s", "mode", "steps", "entity", "next", "id"};
    const s32 declared[] = {14, 15, 16, 7, 9, 5};
    CHECK(names.count > 6);
    if (names.count > 6) {
        for (s64 i = 0; i < 6; i++) {
            CHECK_STR(names[i].name, in_steer[i]);
            CHECK_EQ(names[i].tier, LSP_TIER_SCOPE);
            CHECK_EQ(names[i].kind, LSP_NAME_DECLARATION);
            CHECK_EQ(names[i].declaration, declared[i]);
        }
        CHECK_EQ(names[6].tier, LSP_TIER_TOP);
    }
    CHECK_EQ(comp_count(names, "mode"), 1);

    // Just past the last statement of case .circle, where the next line's
    // typing maps back to: still in the case, which runs on to the next
    // 'case', its it the circle's.
    lsp_visible_names(x, 0, comp_at(24, 39), false, &names);
    CHECK(names.count > 0);
    if (names.count > 0) {
        CHECK_STR(names[0].name, "it");
        CHECK_EQ(names[0].kind, LSP_NAME_IMPLICIT);
        CHECK_STR(names[0].type, "float32");
    }
    // Before the switch's '}', the last case's, which has no it.
    lsp_visible_names(x, 0, comp_at(25, 13), false, &names);
    CHECK_EQ(comp_find(names, "it"), -1);

    // A local Mode hides the top level's; n isn't visible before its ';'.
    lsp_visible_names(x, 0, comp_at(38, 9), false, &names);
    check_name(names, "Mode", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 26);
    CHECK_EQ(comp_find(names, "n"), -1);
    // Nor are an enum's members, outside its braces.
    CHECK_EQ(comp_find(names, "FAST"), -1);
    lsp_index_free(x);

    // f :: (using a: *A, using b: *B) with A :: struct { using e: Entity; },
    // Entity :: struct { id: int; } and B :: struct { id: string; }, its
    // body [50, 100): the structs of both together at depth 0, so b's id,
    // one using away, hides Entity's, two away (spec 3.21).
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,"
                         "\"module\":0}],"
                         "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                         "\"declarations\":["
                         "{\"name\":\"A\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,9],"
                         "\"visibility\":\"export\",\"display\":\"A :: struct { using e: Entity; }\",\"members\":[1]},"
                         "{\"name\":\"e\",\"kind\":\"field\",\"file\":0,\"at\":1,\"range\":[1,2],"
                         "\"display\":\"e: Entity\",\"type_declaration\":2,\"using\":true},"
                         "{\"name\":\"Entity\",\"kind\":\"struct\",\"file\":0,\"at\":10,\"range\":[10,19],"
                         "\"visibility\":\"export\",\"display\":\"Entity :: struct { id: int; }\",\"members\":[3]},"
                         "{\"name\":\"id\",\"kind\":\"field\",\"file\":0,\"at\":11,\"range\":[11,12],"
                         "\"display\":\"id: int\"},"
                         "{\"name\":\"B\",\"kind\":\"struct\",\"file\":0,\"at\":20,\"range\":[20,29],"
                         "\"visibility\":\"export\",\"display\":\"B :: struct { id: string; }\",\"members\":[5]},"
                         "{\"name\":\"id\",\"kind\":\"field\",\"file\":0,\"at\":21,\"range\":[21,22],"
                         "\"display\":\"id: string\"},"
                         "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,100],"
                         "\"visibility\":\"export\",\"display\":\"f :: (using a: *A, using b: *B)\"},"
                         "{\"name\":\"a\",\"kind\":\"parameter\",\"file\":0,\"at\":38,\"range\":[36,42],\"scope\":0,"
                         "\"display\":\"a: *A\",\"type_declaration\":0,\"using\":true},"
                         "{\"name\":\"b\",\"kind\":\"parameter\",\"file\":0,\"at\":46,\"range\":[44,50],\"scope\":0,"
                         "\"display\":\"b: *B\",\"type_declaration\":4,\"using\":true}],"
                         "\"scopes\":[{\"file\":0,\"range\":[50,100],\"parent\":-1,\"names\":[[7,50],[8,50]]}]}"));
    if (x) {
        lsp_visible_names(x, 0, 60, false, &names);
        const char *const in_f[] = {"a", "b", "e", "id"};
        const s32 f_ids[] = {7, 8, 1, 5};
        CHECK(names.count > 4);
        if (names.count > 4) {
            for (s64 i = 0; i < 4; i++) {
                CHECK_STR(names[i].name, in_f[i]);
                CHECK_EQ(names[i].tier, LSP_TIER_SCOPE);
                CHECK_EQ(names[i].declaration, f_ids[i]);
            }
            CHECK_EQ(names[4].tier, LSP_TIER_TOP);
        }
        CHECK_EQ(comp_count(names, "id"), 1);
        lsp_index_free(x);
    }

    array_free(&names);
    arena_free(&a);
}

TEST(lsp_visible_names_pasted) {
    // A procedure pasted in column 1 into a body that goes on after it (spec
    // 9.2): its scope [40, 60) is inside the body's, [10, 90), but the top
    // level's, so none of the body's names is visible there. The one checked
    // first comes first: h when a #run called it. So do its declarations, as
    // a generic's do.
    Arena a = arena_make();
    static const char *const F = "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":0,\"range\":[0,90],"
                                 "\"visibility\":\"export\",\"display\":\"f :: ()\"},"
                                 "{\"name\":\"total\",\"kind\":\"local\",\"file\":0,\"at\":11,\"range\":[11,20],"
                                 "\"scope\":%d,\"display\":\"total: int\"}";
    static const char *const H = "{\"name\":\"h\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,60],"
                                 "\"visibility\":\"export\",\"display\":\"h :: ()\"},"
                                 "{\"name\":\"y\",\"kind\":\"local\",\"file\":0,\"at\":41,\"range\":[41,45],"
                                 "\"scope\":%d,\"display\":\"y: int\"}";
    static const char *const SCOPES[] = {
        "{\"file\":0,\"range\":[10,90],\"parent\":-1,\"names\":[[1,20]]},"
        "{\"file\":0,\"range\":[40,60],\"parent\":-1,\"names\":[[3,45]]},"
        "{\"file\":0,\"range\":[70,80],\"parent\":0,\"names\":[]}",
        "{\"file\":0,\"range\":[40,60],\"parent\":-1,\"names\":[[1,45]]},"
        "{\"file\":0,\"range\":[10,90],\"parent\":-1,\"names\":[[3,20]]},"
        "{\"file\":0,\"range\":[70,80],\"parent\":1,\"names\":[]}",
    };
    for (s32 i = 0; i < 2; i++) {
        s32 f = i == 0 ? 0 : 2;  // f's declaration, total's after it
        s32 h = 2 - f;           // h's, y's after it
        String declarations[] = {string_printf(&a, F, f / 2), string_printf(&a, H, h / 2)};
        String text = string_printf(
            &a,
            "{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0}],"
            "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
            "\"declarations\":[" STR_FMT "," STR_FMT "],\"scopes\":[%s]}",
            STR_ARG(declarations[i]), STR_ARG(declarations[1 - i]), SCOPES[i]);
        Lsp_Index *x = nav_read(&a, text);
        if (!x) continue;
        Array<Lsp_Name> names = {};
        lsp_visible_names(x, 0, 50, false, &names);
        check_name(names, "y", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, h + 1);
        CHECK_EQ(comp_find(names, "total"), -1);
        check_name(names, "f", LSP_TIER_TOP, LSP_NAME_DECLARATION, f);
        // The body's own, after it, in a block too.
        lsp_visible_names(x, 0, 65, false, &names);
        check_name(names, "total", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, f + 1);
        CHECK_EQ(comp_find(names, "y"), -1);
        lsp_visible_names(x, 0, 75, false, &names);
        check_name(names, "total", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, f + 1);
        // The procedure a place is in, whose result a return's `.X` takes.
        CHECK_EQ(lsp_procedure_at(x, 0, 50), h);
        CHECK_EQ(lsp_procedure_at(x, 0, 65), f);
        // And the declaration a refused rename names (lsp_rename.h).
        CHECK_EQ(lsp_top_level_at(x, 0, 50), h);
        CHECK_EQ(lsp_top_level_at(x, 0, 65), f);
        array_free(&names);
        lsp_index_free(x);
    }
    arena_free(&a);
}

TEST(lsp_visible_names_top_level) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    // A blank line between two procedures: no scope holds it.
    lsp_visible_names(x, 0, comp_at(18, 0), false, &names);
    CHECK(names.count > 0);
    if (names.count > 0) CHECK_EQ(names[0].tier, LSP_TIER_TOP);
    // Nearest first: the tiers never go back.
    for (s64 i = 1; i < names.count; i++) CHECK(names[i - 1].tier <= names[i].tier);

    // The file's own, its named import too; Entity is the program's, which
    // hides Preload's.
    const char *const own[] = {"S", "Mode", "Entity", "Ship", "Shape", "steer", "main", "split", "shadow"};
    const s32 own_ids[] = {0, 1, 4, 6, 10, 13, 17, 20, 25};
    for (s64 i = 0; i < 9; i++) check_name(names, own[i], LSP_TIER_TOP, LSP_NAME_DECLARATION, own_ids[i]);
    // The imported module's exported names, not its #scope_module ones,
    // and not its `__` ones.
    check_name(names, "Circle", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 35);
    CHECK_EQ(comp_find(names, "Hidden"), -1);
    CHECK_EQ(comp_find(names, "__internal"), -1);
    // Preload's, not its `__` ones; nor a struct's fields, nor an enum's
    // members.
    check_name(names, "Allocator", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 28);
    check_name(names, "Context", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 29);
    CHECK_EQ(comp_find(names, "__malloc"), -1);
    CHECK_EQ(comp_find(names, "allocator"), -1);
    CHECK_EQ(comp_find(names, "FAST"), -1);
    // The built-in names.
    check_name(names, "int", LSP_TIER_BUILT_IN, LSP_NAME_BUILT_IN_TYPE, -1);
    check_name(names, "string", LSP_TIER_BUILT_IN, LSP_NAME_BUILT_IN_TYPE, -1);
    check_name(names, "array_add", LSP_TIER_BUILT_IN, LSP_NAME_BUILT_IN_PROCEDURE, -1);
    check_name(names, "size_of", LSP_TIER_BUILT_IN, LSP_NAME_BUILT_IN_PROCEDURE, -1);
    check_name(names, "type_info", LSP_TIER_BUILT_IN, LSP_NAME_BUILT_IN_PROCEDURE, -1);
    check_name(names, "OS", LSP_TIER_BUILT_IN, LSP_NAME_OS, -1);
    check_name(names, "Operating_System", LSP_TIER_BUILT_IN, LSP_NAME_OPERATING_SYSTEM, -1);

    // A word typed that starts with `__`: the runtime's names too.
    lsp_visible_names(x, 0, comp_at(18, 0), true, &names);
    check_name(names, "__internal", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 37);
    check_name(names, "__malloc", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 33);
    CHECK_EQ(comp_find(names, "Hidden"), -1);

    // A place in Preload's own file sees its names as its module's, the
    // `__` ones too, and none of the program's.
    lsp_visible_names(x, 1, 0, false, &names);
    check_name(names, "Context", LSP_TIER_TOP, LSP_NAME_DECLARATION, 29);
    check_name(names, "__malloc", LSP_TIER_TOP, LSP_NAME_DECLARATION, 33);
    check_name(names, "Entity", LSP_TIER_TOP, LSP_NAME_DECLARATION, 34);
    CHECK_EQ(comp_find(names, "Ship"), -1);
    CHECK_EQ(comp_find(names, "Circle"), -1);

    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_visible_names_modules) {
    // The program's two files a.rig (0) and b.rig (1); Preload (module 1,
    // file 2); the project's module shapes (module 2, file 3), with a named
    // import J and a Gone in an #if branch the check didn't take, [40,
    // 60); lib (module 3, file 4), which imports the program's module.
    // a.rig imports Preload and shapes; the program's module imports
    // shapes and lib. a.rig's #scope_file dup, b.rig's #scope_module dup,
    // b.rig's #scope_file mine, its #scope_module shared.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(
        &a, str("{\"files\":["
                "{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0,\"imports\":[1,2]},"
                "{\"path\":\"/p/b.rig\",\"hash\":\"0000000000000002\",\"project\":true,\"module\":0,\"imports\":[]},"
                "{\"path\":\"/rig/modules/Preload/module.rig\",\"hash\":\"0000000000000003\",\"project\":false,"
                "\"module\":1},"
                "{\"path\":\"/p/shapes/module.rig\",\"hash\":\"0000000000000004\",\"project\":true,\"module\":2},"
                "{\"path\":\"/rig/modules/lib/module.rig\",\"hash\":\"0000000000000005\",\"project\":false,"
                "\"module\":3}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[2,3]},"
                "{\"name\":\"Preload\",\"file\":2,\"imports\":[]},{\"name\":\"shapes\",\"file\":3,\"imports\":[]},"
                "{\"name\":\"lib\",\"file\":4,\"imports\":[0]}],"
                "\"preload\":1,"
                "\"declarations\":["
                "{\"name\":\"dup\",\"kind\":\"global\",\"file\":0,\"at\":0,\"range\":[0,8],"
                "\"visibility\":\"file\",\"display\":\"dup: int\"},"
                "{\"name\":\"dup\",\"kind\":\"global\",\"file\":1,\"at\":0,\"range\":[0,8],"
                "\"visibility\":\"module\",\"display\":\"dup: int\"},"
                "{\"name\":\"mine\",\"kind\":\"global\",\"file\":1,\"at\":10,\"range\":[10,19],"
                "\"visibility\":\"file\",\"display\":\"mine: int\"},"
                "{\"name\":\"shared\",\"kind\":\"global\",\"file\":1,\"at\":20,\"range\":[20,31],"
                "\"visibility\":\"module\",\"display\":\"shared: int\"},"
                "{\"name\":\"Context\",\"kind\":\"struct\",\"file\":2,\"at\":0,\"range\":[0,20],"
                "\"visibility\":\"export\",\"display\":\"Context :: struct { }\"},"
                "{\"name\":\"Circle\",\"kind\":\"struct\",\"file\":3,\"at\":0,\"range\":[0,20],"
                "\"visibility\":\"export\",\"display\":\"Circle :: struct { }\"},"
                "{\"name\":\"J\",\"kind\":\"module\",\"file\":3,\"at\":21,\"range\":[21,39],"
                "\"visibility\":\"export\",\"display\":\"J :: #import \\\"lib\\\"\"},"
                "{\"name\":\"Gone\",\"kind\":\"struct\",\"file\":3,\"at\":50,\"range\":[50,58],"
                "\"visibility\":\"export\",\"display\":\"Gone :: struct { }\"},"
                "{\"name\":\"Lib_Thing\",\"kind\":\"struct\",\"file\":4,\"at\":0,\"range\":[0,20],"
                "\"visibility\":\"export\",\"display\":\"Lib_Thing :: struct { }\"},"
                "{\"name\":\"lib_own\",\"kind\":\"struct\",\"file\":4,\"at\":30,\"range\":[30,48],"
                "\"visibility\":\"module\",\"display\":\"lib_own :: struct { }\"}],"
                "\"strings\":[[3,34,5,4]],"
                "\"unchecked\":[{\"file\":3,\"range\":[40,60],\"why\":\"if\"}]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};

    // In a.rig: its #scope_file dup first, which hides b.rig's, then the
    // module's; b.rig's #scope_file mine isn't a.rig's.
    lsp_visible_names(x, 0, 100, false, &names);
    check_name(names, "dup", LSP_TIER_TOP, LSP_NAME_DECLARATION, 0);
    check_name(names, "shared", LSP_TIER_TOP, LSP_NAME_DECLARATION, 3);
    CHECK(comp_find(names, "dup") < comp_find(names, "shared"));
    CHECK_EQ(comp_find(names, "mine"), -1);
    // Preload, imported by the file: once, an imported module's. shapes,
    // imported by the file and the module: once. A named import is never
    // public, nor a declaration in a branch not taken; lib's
    // #scope_module name is lib's own.
    check_name(names, "Context", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 4);
    check_name(names, "Circle", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 5);
    CHECK_EQ(comp_find(names, "J"), -1);
    CHECK_EQ(comp_find(names, "Gone"), -1);
    check_name(names, "Lib_Thing", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 8);
    CHECK_EQ(comp_find(names, "lib_own"), -1);

    // In b.rig: its own mine, the module's dup; the module's imports alone,
    // and Preload, not imported, its own tier.
    lsp_visible_names(x, 1, 100, false, &names);
    check_name(names, "mine", LSP_TIER_TOP, LSP_NAME_DECLARATION, 2);
    check_name(names, "dup", LSP_TIER_TOP, LSP_NAME_DECLARATION, 1);
    check_name(names, "Circle", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 5);
    check_name(names, "Lib_Thing", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 8);
    check_name(names, "Context", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 4);

    // In lib, which imports the program's module: its #scope_module names
    // are public there, as #scope_export (spec 2.14); its #scope_file ones
    // aren't.
    lsp_visible_names(x, 4, 100, false, &names);
    check_name(names, "lib_own", LSP_TIER_TOP, LSP_NAME_DECLARATION, 9);
    check_name(names, "shared", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 3);
    check_name(names, "dup", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 1);
    CHECK_EQ(comp_find(names, "mine"), -1);
    CHECK_EQ(comp_find(names, "Circle"), -1);
    check_name(names, "Context", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 4);

    // A module's names after its import's `.`, by the same rule.
    Array<Lsp_Member> m = {};
    CHECK_STR(comp_members(&a, x, {str("J"), -1, 2, false}, LSP_EXPECT_NONE, &m), "Circle");
    CHECK_STR(comp_members(&a, x, {str("P"), -1, 0, false}, LSP_EXPECT_NONE, &m), "dup,shared");
    CHECK_STR(comp_members(&a, x, {str("L"), -1, 3, false}, LSP_EXPECT_NONE, &m), "Lib_Thing");
    array_free(&m);

    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_visible_names_untaken_branch) {
    // g at 0 and an f at 50 the check took; an f at 25 and an h at 30 in
    // an #if branch it didn't, [20, 40).
    Arena a = arena_make();
    Lsp_Index *x = nav_read(
        &a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                "\"declarations\":["
                "{\"name\":\"g\",\"kind\":\"procedure\",\"file\":0,\"at\":0,\"range\":[0,10],"
                "\"visibility\":\"export\",\"display\":\"g :: ()\"},"
                "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":25,\"range\":[25,29],"
                "\"visibility\":\"export\",\"display\":\"f :: ()\"},"
                "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":50,\"range\":[50,60],"
                "\"visibility\":\"export\",\"display\":\"f :: ()\"},"
                "{\"name\":\"h\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,38],"
                "\"visibility\":\"export\",\"display\":\"h :: ()\"}],"
                "\"unchecked\":[{\"file\":0,\"range\":[20,40],\"why\":\"if\"}]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    // Outside the branch: its names are left out, the taken f listed.
    lsp_visible_names(x, 0, 5, false, &names);
    check_name(names, "g", LSP_TIER_TOP, LSP_NAME_DECLARATION, 0);
    check_name(names, "f", LSP_TIER_TOP, LSP_NAME_DECLARATION, 2);
    CHECK_EQ(comp_find(names, "h"), -1);
    // Inside it: its names first, its f hiding the other.
    lsp_visible_names(x, 0, 22, false, &names);
    check_name(names, "f", LSP_TIER_TOP, LSP_NAME_DECLARATION, 1);
    check_name(names, "h", LSP_TIER_TOP, LSP_NAME_DECLARATION, 3);
    check_name(names, "g", LSP_TIER_TOP, LSP_NAME_DECLARATION, 0);
    CHECK(comp_find(names, "h") < comp_find(names, "g"));
    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

// Checks name `i` of `names`: its name, tier, kind and declaration.
static void check_named(Array<Lsp_Name> names, s64 i, const char *name, Lsp_Tier tier, Lsp_Name_Kind kind,
                        s32 declaration) {
    CHECK(i < names.count);
    if (i >= names.count) return;
    CHECK_STR(names[i].name, name);
    CHECK_EQ(names[i].tier, tier);
    CHECK_EQ(names[i].kind, kind);
    CHECK_EQ(names[i].declaration, declaration);
}

TEST(lsp_visible_named_every_declaration) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    Array<String> wanted = {};

    // In shadow's body, where a local Mode hides the top level's: both,
    // the local first.
    array_add(&wanted, str("Mode"));
    lsp_visible_named(x, 0, comp_at(38, 9), wanted, &names);
    CHECK_EQ(names.count, 2);
    check_named(names, 0, "Mode", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 26);
    check_named(names, 1, "Mode", LSP_TIER_TOP, LSP_NAME_DECLARATION, 1);

    // Two names at once: the three in the walk's order.
    array_add(&wanted, str("steer"));
    lsp_visible_named(x, 0, comp_at(38, 9), wanted, &names);
    CHECK_EQ(names.count, 3);
    check_named(names, 0, "Mode", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 26);
    check_named(names, 1, "Mode", LSP_TIER_TOP, LSP_NAME_DECLARATION, 1);
    check_named(names, 2, "steer", LSP_TIER_TOP, LSP_NAME_DECLARATION, 13);

    // A name nothing there declares: none, the names cleared first.
    wanted.count = 0;
    array_add(&wanted, str("nothing"));
    lsp_visible_named(x, 0, comp_at(38, 9), wanted, &names);
    CHECK_EQ(names.count, 0);

    // A built-in name.
    wanted.count = 0;
    array_add(&wanted, str("int"));
    lsp_visible_named(x, 0, comp_at(38, 9), wanted, &names);
    CHECK_EQ(names.count, 1);
    check_named(names, 0, "int", LSP_TIER_BUILT_IN, LSP_NAME_BUILT_IN_TYPE, -1);

    // The program's Entity and Preload's, which it hides, both; and
    // Preload's `__` names, which lsp_visible_names leaves out unless asked;
    // in the walk's order, Preload's in its declarations'.
    wanted.count = 0;
    array_add(&wanted, str("Entity"));
    array_add(&wanted, str("__malloc"));
    lsp_visible_named(x, 0, comp_at(18, 0), wanted, &names);
    CHECK_EQ(names.count, 3);
    check_named(names, 0, "Entity", LSP_TIER_TOP, LSP_NAME_DECLARATION, 4);
    check_named(names, 1, "__malloc", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 33);
    check_named(names, 2, "Entity", LSP_TIER_PRELOAD, LSP_NAME_DECLARATION, 34);

    // In steer's body, its parameter mode and Ship's field mode, which the
    // parameter hides (spec 3.21): both, the parameter first.
    wanted.count = 0;
    array_add(&wanted, str("mode"));
    lsp_visible_named(x, 0, comp_at(15, 4), wanted, &names);
    CHECK_EQ(names.count, 2);
    check_named(names, 0, "mode", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 15);
    check_named(names, 1, "mode", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 8);

    // lsp_visible_names at the same place still gives one Mode.
    lsp_visible_names(x, 0, comp_at(38, 9), false, &names);
    check_name(names, "Mode", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 26);

    array_free(&wanted);
    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_visible_named_using_depths) {
    // f :: (using a: *A) with A :: struct { x: int; using e: E; } and
    // E :: struct { x: float; }, its body [50, 100): A's own x hides E's,
    // one using away (spec 3.21); both are listed, the nearer first.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,"
                                    "\"module\":0}],"
                                    "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                                    "\"declarations\":["
                                    "{\"name\":\"A\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,9],"
                                    "\"visibility\":\"export\",\"display\":\"A :: struct { x: int; using e: E; }\","
                                    "\"members\":[1,2]},"
                                    "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":1,\"range\":[1,2],"
                                    "\"display\":\"x: int\"},"
                                    "{\"name\":\"e\",\"kind\":\"field\",\"file\":0,\"at\":3,\"range\":[3,4],"
                                    "\"display\":\"e: E\",\"type_declaration\":3,\"using\":true},"
                                    "{\"name\":\"E\",\"kind\":\"struct\",\"file\":0,\"at\":10,\"range\":[10,19],"
                                    "\"visibility\":\"export\",\"display\":\"E :: struct { x: float; }\","
                                    "\"members\":[4]},"
                                    "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":11,\"range\":[11,12],"
                                    "\"display\":\"x: float\"},"
                                    "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,100],"
                                    "\"visibility\":\"export\",\"display\":\"f :: (using a: *A)\"},"
                                    "{\"name\":\"a\",\"kind\":\"parameter\",\"file\":0,\"at\":38,\"range\":[36,42],"
                                    "\"scope\":0,\"display\":\"a: *A\",\"type_declaration\":0,\"using\":true}],"
                                    "\"scopes\":[{\"file\":0,\"range\":[50,100],\"parent\":-1,\"names\":[[6,50]]}]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    Array<String> wanted = {};
    array_add(&wanted, str("x"));
    lsp_visible_named(x, 0, 60, wanted, &names);
    CHECK_EQ(names.count, 2);
    check_named(names, 0, "x", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 1);
    check_named(names, 1, "x", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 4);
    // lsp_visible_names gives the nearer alone.
    lsp_visible_names(x, 0, 60, false, &names);
    check_name(names, "x", LSP_TIER_SCOPE, LSP_NAME_DECLARATION, 1);
    array_free(&wanted);
    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_visible_named_two_imports) {
    // a.rig (0) imports beta (module 2, file 2); its module imports alpha
    // (module 1, file 1) and beta. Each declares a public y: alpha's is
    // declaration 0, beta's 1. The walk takes the file's imports first,
    // so beta's y comes before alpha's.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(
        &a, str("{\"files\":["
                "{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0,\"imports\":[2]},"
                "{\"path\":\"/p/alpha/module.rig\",\"hash\":\"0000000000000002\",\"project\":true,\"module\":1},"
                "{\"path\":\"/p/beta/module.rig\",\"hash\":\"0000000000000003\",\"project\":true,\"module\":2}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1,2]},"
                "{\"name\":\"alpha\",\"file\":1,\"imports\":[]},{\"name\":\"beta\",\"file\":2,\"imports\":[]}],"
                "\"declarations\":["
                "{\"name\":\"y\",\"kind\":\"global\",\"file\":1,\"at\":0,\"range\":[0,6],"
                "\"visibility\":\"export\",\"display\":\"y: int\"},"
                "{\"name\":\"y\",\"kind\":\"global\",\"file\":2,\"at\":0,\"range\":[0,6],"
                "\"visibility\":\"export\",\"display\":\"y: int\"}]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    Array<String> wanted = {};
    // Both, each an imported module's, in the walk's order.
    array_add(&wanted, str("y"));
    lsp_visible_named(x, 0, 0, wanted, &names);
    CHECK_EQ(names.count, 2);
    check_named(names, 0, "y", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 1);
    check_named(names, 1, "y", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 0);
    // lsp_visible_names gives the first alone.
    lsp_visible_names(x, 0, 0, false, &names);
    s64 ys = 0;
    for (s64 i = 0; i < names.count; i++) ys += string_eq(names[i].name, str("y"));
    CHECK_EQ(ys, 1);
    check_name(names, "y", LSP_TIER_IMPORTED, LSP_NAME_DECLARATION, 1);
    array_free(&wanted);
    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

// Checks a type: its text, declaration, module and whether it names one.
static void check_type(Lsp_Type t, const char *text, s32 declaration, s32 module, bool names_type) {
    CHECK_STR(t.text, text);
    CHECK_EQ(t.declaration, declaration);
    CHECK_EQ(t.module, module);
    CHECK(t.names_type == names_type);
}

TEST(lsp_declaration_types) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    Lsp_Type t = {};
    CHECK(lsp_declaration_type(&a, x, 18, &t));  // ships
    check_type(t, "[..]Ship", 6, -1, false);
    CHECK(lsp_declaration_type(&a, x, 14, &t));  // steer's s
    check_type(t, "*Ship", 6, -1, false);
    CHECK(lsp_declaration_type(&a, x, 23, &t));  // split's modes: ..Mode
    check_type(t, "[]Mode", 1, -1, false);
    CHECK(lsp_declaration_type(&a, x, 1, &t));  // Mode
    check_type(t, "Mode", 1, -1, true);
    CHECK(lsp_declaration_type(&a, x, 10, &t));  // Shape
    check_type(t, "Shape", 10, -1, true);
    CHECK(lsp_declaration_type(&a, x, 2, &t));  // FAST, a value of Mode
    check_type(t, "Mode", 1, -1, false);
    CHECK(lsp_declaration_type(&a, x, 0, &t));  // S, the module shapes
    check_type(t, "S", -1, 2, false);
    CHECK(lsp_declaration_type(&a, x, 7, &t));  // Ship's entity
    check_type(t, "Entity", 4, -1, false);
    // A procedure is only called; a constant of no known type has none.
    CHECK(!lsp_declaration_type(&a, x, 13, &t));
    CHECK(!lsp_declaration_type(&a, x, 26, &t));
    lsp_index_free(x);

    // A constant whose value is its type's name is a type alias; one whose
    // value is its type's struct literal or member is a value of it; any
    // other has no type said.
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true}],"
                         "\"declarations\":["
                         "{\"name\":\"Ship\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,10],"
                         "\"display\":\"Ship :: struct { }\"},"
                         "{\"name\":\"Boat\",\"kind\":\"constant\",\"file\":0,\"at\":20,\"range\":[20,32],"
                         "\"display\":\"Boat :: Ship\",\"type_declaration\":0},"
                         "{\"name\":\"Raft\",\"kind\":\"constant\",\"file\":0,\"at\":40,\"range\":[40,54],"
                         "\"display\":\"Raft :: J.Ship\",\"type_declaration\":0},"
                         "{\"name\":\"ORIGIN\",\"kind\":\"constant\",\"file\":0,\"at\":60,\"range\":[60,80],"
                         "\"display\":\"ORIGIN :: Ship.{}\",\"type_declaration\":0},"
                         "{\"name\":\"v\",\"kind\":\"global\",\"file\":0,\"at\":90,\"range\":[90,91],"
                         "\"display\":\"v\"},"
                         "{\"name\":\"PS\",\"kind\":\"constant\",\"file\":0,\"at\":100,\"range\":[100,111],"
                         "\"display\":\"PS :: *Ship\",\"type_declaration\":0},"
                         "{\"name\":\"Mode\",\"kind\":\"enum\",\"file\":0,\"at\":120,\"range\":[120,140],"
                         "\"display\":\"Mode :: enum { FAST; }\"},"
                         "{\"name\":\"DEFAULT\",\"kind\":\"constant\",\"file\":0,\"at\":150,\"range\":[150,170],"
                         "\"display\":\"DEFAULT :: Mode.FAST\",\"type_declaration\":6},"
                         "{\"name\":\"FIRST\",\"kind\":\"constant\",\"file\":0,\"at\":180,\"range\":[180,198],"
                         "\"display\":\"FIRST :: f().Ship\",\"type_declaration\":0},"
                         "{\"name\":\"Ships\",\"kind\":\"constant\",\"file\":0,\"at\":200,\"range\":[200,216],"
                         "\"display\":\"Ships :: [4]Ship\",\"type_declaration\":0},"
                         "{\"name\":\"SHIPS\",\"kind\":\"constant\",\"file\":0,\"at\":220,\"range\":[220,244],"
                         "\"display\":\"SHIPS :: Ship.[.{}, .{}]\",\"type_declaration\":0},"
                         "{\"name\":\"LIMIT\",\"kind\":\"constant\",\"file\":0,\"at\":250,\"range\":[250,270],"
                         "\"display\":\"LIMIT :: #run make()\",\"type_declaration\":0},"
                         "{\"name\":\"NEAR\",\"kind\":\"constant\",\"file\":0,\"at\":280,\"range\":[280,297],"
                         "\"display\":\"NEAR :: J.Ship.{}\",\"type_declaration\":0}]}"));
    if (x) {
        CHECK(lsp_declaration_type(&a, x, 1, &t));
        check_type(t, "Ship", 0, -1, true);
        CHECK(lsp_declaration_type(&a, x, 2, &t));
        check_type(t, "Ship", 0, -1, true);
        CHECK(lsp_declaration_type(&a, x, 3, &t));
        check_type(t, "Ship", 0, -1, false);
        // A global whose display has no type (an error) has none.
        CHECK(!lsp_declaration_type(&a, x, 4, &t));
        // A pointer type's alias names no struct, and has no value.
        CHECK(!lsp_declaration_type(&a, x, 5, &t));
        // An enum's member, and a struct literal of a named import's type:
        // values of their types.
        CHECK(lsp_declaration_type(&a, x, 7, &t));
        check_type(t, "Mode", 6, -1, false);
        CHECK(lsp_declaration_type(&a, x, 12, &t));
        check_type(t, "Ship", 0, -1, false);
        // A field of a call's result, an array type's alias, an array's
        // value (`Ship.[...]`, spec 5.17) and a #run's: no value of the
        // type their type_declaration peels to.
        CHECK(!lsp_declaration_type(&a, x, 8, &t));
        CHECK(!lsp_declaration_type(&a, x, 9, &t));
        CHECK(!lsp_declaration_type(&a, x, 10, &t));
        CHECK(!lsp_declaration_type(&a, x, 11, &t));
        lsp_index_free(x);
    }
    arena_free(&a);
}

// The type of the chain before the `.` that ends `chain`, by the names
// visible at `offset` of file 0 of `x`, with no edits since the check:
// false when it has none.
static bool comp_chain_type(Arena *a, const Lsp_Index *x, s64 offset, const char *chain, Lsp_Type *out) {
    String text = str(chain);
    Lsp_Before b = {};
    lsp_before(a, text, text.count, &b);
    Lsp_Completion_At at = lsp_completion_at(&b);
    CHECK_EQ(at.kind, LSP_COMPLETE_MEMBERS);
    Array<Lsp_Step> steps = {};
    Array<Lsp_Name> names = {};
    lsp_visible_names(x, 0, offset, false, &names);
    *out = {};
    bool ok = at.kind == LSP_COMPLETE_MEMBERS && lsp_chain(&b, at.dot - 1, &steps) &&
              lsp_chain_type(a, x, 0, names, nullptr, 0, steps, out);
    array_free(&names);
    array_free(&steps);
    lsp_before_free(&b);
    return ok;
}

// Checks the type of `chain` at `offset` of file 0: none when `text` is
// null.
static void check_chain_type_at(const Lsp_Index *x, s64 offset, const char *chain, const char *text,
                                s32 declaration = -1, bool names_type = false, s32 module = -1) {
    Arena a = arena_make();
    Lsp_Type t = {};
    bool ok = comp_chain_type(&a, x, offset, chain, &t);
    if (ok != (text != nullptr) || (ok && text && !string_eq(t.text, str(text)))) {
        fprintf(stderr, "  the type of %s\n", chain);
    }
    CHECK(ok == (text != nullptr));
    if (ok && text) check_type(t, text, declaration, module, names_type);
    arena_free(&a);
}

// Checks the type of `chain` at line, col of COMP_MAIN.
static void check_chain_type(const Lsp_Index *x, s32 line, s32 col, const char *chain, const char *text,
                             s32 declaration = -1, bool names_type = false, s32 module = -1) {
    check_chain_type_at(x, comp_at(line, col), chain, text, declaration, names_type, module);
}

TEST(lsp_chain_types) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    // In main's body, after ships.
    check_chain_type(x, 21, 4, "ships[0].", "Ship", 6);
    check_chain_type(x, 21, 4, "ships[0].next.", "*Ship", 6);
    check_chain_type(x, 21, 4, "ships[0].next.next.", "*Ship", 6);
    check_chain_type(x, 21, 4, "ships[0].next.*.", "Ship", 6);
    check_chain_type(x, 21, 4, "steer(x).", "*Ship", 6);
    check_chain_type(x, 21, 4, "split(x).mode.", "Mode", 1);
    check_chain_type(x, 21, 4, "ships.count.", "int");
    check_chain_type(x, 21, 4, "ships.data.", "*Ship", 6);
    check_chain_type(x, 21, 4, "ships.data[0].", "Ship", 6);
    check_chain_type(x, 21, 4, "ships.allocator.", "Allocator", 28);
    check_chain_type(x, 21, 4, "ships[0].mode.", "Mode", 1);
    // Through using entity.
    check_chain_type(x, 21, 4, "ships[0].id.", "int");
    // A type's name, an enum's value, a module's name.
    check_chain_type(x, 21, 4, "Mode.", "Mode", 1, true);
    check_chain_type(x, 21, 4, "Mode.FAST.", "Mode", 1);
    check_chain_type(x, 21, 4, "Shape.empty.", "Shape", 10);
    check_chain_type(x, 21, 4, "S.", "S", -1, false, 2);
    check_chain_type(x, 21, 4, "S.Circle.", "Circle", 35, true);
    // The for's implicit it.
    check_chain_type(x, 21, 20, "it.", "*Ship", 6);
    check_chain_type(x, 21, 20, "it.next.", "*Ship", 6);
    // In steer's body, s.id through using entity, and id and next alone,
    // which using s brings.
    check_chain_type(x, 15, 4, "s.id.", "int");
    check_chain_type(x, 15, 4, "id.", "int");
    check_chain_type(x, 15, 4, "next.", "*Ship", 6);
    // The built-in names.
    check_chain_type(x, 21, 4, "OS.", "Operating_System");
    check_chain_type(x, 21, 4, "Operating_System.", "Operating_System", -1, true);
    check_chain_type(x, 21, 4, "Operating_System.LINUX.", "Operating_System");
    check_chain_type(x, 21, 4, "Operating_System.MACOS.", "Operating_System");
    check_chain_type(x, 21, 4, "Operating_System.HAIKU.", nullptr);
    check_chain_type(x, 21, 4, "OS.LINUX.", nullptr);
    // context, a value of Preload's Context (the plan's Settled 2).
    check_chain_type(x, 21, 4, "context.", "Context", 29);
    check_chain_type(x, 21, 4, "context.allocator.", "Allocator", 28);
    // What can't be followed.
    check_chain_type(x, 21, 4, "unknown.x.", nullptr);
    check_chain_type(x, 21, 4, "ships.nothing.", nullptr);
    check_chain_type(x, 21, 4, "ships[0].nothing.", nullptr);
    check_chain_type(x, 21, 4, "steer.", nullptr);
    check_chain_type(x, 21, 4, "Mode.SLOWER.", nullptr);
    check_chain_type(x, 21, 4, "Shape.circle.", nullptr);
    check_chain_type(x, 21, 4, "Mode[0].", nullptr);
    check_chain_type(x, 21, 4, "ships(1).", nullptr);
    check_chain_type(x, 21, 4, "ships[0].*.", nullptr);
    check_chain_type(x, 21, 4, "S.Hidden.", nullptr);
    check_chain_type(x, 21, 4, "array_add(x).", nullptr);
    // A name out of its scope: steer's s, in main.
    check_chain_type(x, 21, 4, "s.", nullptr);
    // A tagged union's members are read in a switch, never by `.` (spec
    // 5.12).
    check_chain_type(x, 23, 4, "shape.", "Shape", 10);
    check_chain_type(x, 23, 4, "shape.circle.", nullptr);
    check_chain_type(x, 23, 4, "shape.empty.", nullptr);
    // A view, split's modes: count and data, no resizable array's
    // allocated and allocator.
    check_chain_type(x, 33, 4, "modes.count.", "int");
    check_chain_type(x, 33, 4, "modes.allocated.", nullptr);
    check_chain_type(x, 33, 4, "modes.allocator.", nullptr);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_chain_types_through) {
    // Ship :: struct { next: *Ship; }, and globals pp: **Ship, pa: **[..]Ship
    // and name: string.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(
        &a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                "\"declarations\":["
                "{\"name\":\"Ship\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,9],"
                "\"visibility\":\"export\",\"display\":\"Ship :: struct { next: *Ship; }\",\"members\":[1]},"
                "{\"name\":\"next\",\"kind\":\"field\",\"file\":0,\"at\":1,\"range\":[1,2],"
                "\"display\":\"next: *Ship\",\"type_declaration\":0},"
                "{\"name\":\"pp\",\"kind\":\"global\",\"file\":0,\"at\":10,\"range\":[10,19],"
                "\"visibility\":\"export\",\"display\":\"pp: **Ship\",\"type_declaration\":0},"
                "{\"name\":\"pa\",\"kind\":\"global\",\"file\":0,\"at\":20,\"range\":[20,29],"
                "\"visibility\":\"export\",\"display\":\"pa: **[..]Ship\",\"type_declaration\":0},"
                "{\"name\":\"name\",\"kind\":\"global\",\"file\":0,\"at\":30,\"range\":[30,39],"
                "\"visibility\":\"export\",\"display\":\"name: string\"}]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    // `.` reaches a member through one pointer, not two; a built-in one
    // through none (spec 5.12).
    check_chain_type_at(x, 50, "pp.next.", nullptr);
    check_chain_type_at(x, 50, "pp.*.", "*Ship", 0);
    check_chain_type_at(x, 50, "pp.*.next.", "*Ship", 0);
    check_chain_type_at(x, 50, "pa.count.", nullptr);
    check_chain_type_at(x, 50, "pa.*.count.", nullptr);
    check_chain_type_at(x, 50, "pa.*.*.count.", "int");
    // A string's element is a u8, which has no members.
    check_chain_type_at(x, 50, "name[0].", "u8");
    check_chain_type_at(x, 50, "name.count.", "int");
    check_chain_type_at(x, 50, "name.allocated.", nullptr);
    Array<Lsp_Member> m = {};
    CHECK_STR(comp_members(&a, x, {str("u8"), -1, -1, false}, LSP_EXPECT_NONE, &m), "");
    array_free(&m);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_chain_evidence) {
    // make, a generic, its result unknown by its name; the check's type
    // of make(int) at [10, 19), Box(int), which peels to Box, and its
    // field n linked at 20; a global b
    // and a procedure hidden, which no tier lists, their names linked at
    // 30 and 40.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(
        &a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                "\"declarations\":["
                "{\"name\":\"make\",\"kind\":\"procedure\",\"file\":0,\"at\":0,\"range\":[0,9],"
                "\"visibility\":\"export\",\"display\":\"make :: ($T: Type) -> Box(T)\",\"parameters\":[\"$T: Type\"]},"
                "{\"name\":\"Box\",\"kind\":\"struct\",\"file\":0,\"at\":40,\"range\":[40,60],"
                "\"display\":\"Box :: struct ($T: Type) { x: T; n: int; }\"},"
                "{\"name\":\"b\",\"kind\":\"global\",\"file\":0,\"at\":70,\"range\":[70,80],"
                "\"display\":\"b: Box(int)\",\"type_declaration\":1},"
                "{\"name\":\"hidden\",\"kind\":\"procedure\",\"file\":0,\"at\":90,\"range\":[90,100],"
                "\"display\":\"hidden :: ()\"},"
                "{\"name\":\"n\",\"kind\":\"field\",\"file\":0,\"at\":53,\"range\":[53,59],"
                "\"display\":\"n: int\"}],"
                "\"references\":[[0,20,1,4],[0,30,1,2],[0,40,6,3]],"
                "\"types\":[[0,10,19,\"Box(int)\",1]]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    lsp_visible_names(x, 0, 10, false, &names);
    Array<Lsp_Step> steps = {};
    Lsp_Type t = {};

    // Untouched: the check's type.
    String text = str("box :=    make(int).");
    Lsp_Before b = {};
    lsp_before(&a, text, text.count, &b);
    CHECK(lsp_chain(&b, (s32)b.tokens.count - 2, &steps));
    CHECK(lsp_chain_type(&a, x, 0, names, nullptr, 0, steps, &t));
    check_type(t, "Box(int)", 1, -1, false);
    // An edit inside it: by its names, and a generic's call has no result.
    Lsp_Edit inside = {12, 13, 1};
    CHECK(!lsp_chain_type(&a, x, 0, names, &inside, 1, steps, &t));
    lsp_before_free(&b);

    // Three bytes typed before it: it moved, untouched.
    text = str("box :=       make(int).");
    lsp_before(&a, text, text.count, &b);
    CHECK(lsp_chain(&b, (s32)b.tokens.count - 2, &steps));
    Lsp_Edit typed = {2, 2, 3};
    CHECK(lsp_chain_type(&a, x, 0, names, &typed, 1, steps, &t));
    check_type(t, "Box(int)", 1, -1, false);
    lsp_before_free(&b);

    // A name the check linked: its declaration's type; touched, by its
    // name, which no tier has.
    text = str("                              b.");
    lsp_before(&a, text, text.count, &b);
    CHECK(lsp_chain(&b, (s32)b.tokens.count - 2, &steps));
    CHECK(lsp_chain_type(&a, x, 0, names, nullptr, 0, steps, &t));
    check_type(t, "Box(int)", 1, -1, false);
    Lsp_Edit name = {30, 31, 1};
    CHECK(!lsp_chain_type(&a, x, 0, names, &name, 1, steps, &t));
    lsp_before_free(&b);

    // A member the check linked, of a type known only by the check's:
    // its declaration's type; touched, by its name, which Box(int) has
    // none of here.
    text = str("box :=    make(int).n.");
    lsp_before(&a, text, text.count, &b);
    CHECK(lsp_chain(&b, (s32)b.tokens.count - 2, &steps));
    CHECK(lsp_chain_type(&a, x, 0, names, nullptr, 0, steps, &t));
    check_type(t, "int", -1, -1, false);
    Lsp_Edit member = {20, 21, 1};
    CHECK(!lsp_chain_type(&a, x, 0, names, &member, 1, steps, &t));
    lsp_before_free(&b);

    // A callee the check linked, untouched; touched, by its name, which
    // no tier has.
    text = str("                                        hidden(");
    lsp_before(&a, text, text.count, &b);
    Lsp_Call_At call = {};
    CHECK(lsp_call_at(&b, &call) && lsp_chain(&b, call.callee_last, &steps));
    CHECK_EQ(lsp_chain_callee(&a, x, 0, names, nullptr, 0, steps), 3);
    Lsp_Edit callee = {41, 42, 1};
    CHECK_EQ(lsp_chain_callee(&a, x, 0, names, &callee, 1, steps), -1);
    lsp_before_free(&b);

    array_free(&steps);
    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

// Checks member `i` of `members`: its detail, declaration, order and
// whether a using field brings it.
static void check_member(Array<Lsp_Member> members, s64 i, const char *detail, s32 declaration, s32 order,
                         bool through_using) {
    CHECK(i < members.count);
    if (i >= members.count) return;
    CHECK_STR(members[i].detail, detail);
    CHECK_EQ(members[i].declaration, declaration);
    CHECK_EQ(members[i].order, order);
    CHECK(members[i].through_using == through_using);
}

TEST(lsp_members_of) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Member> m = {};
    const Lsp_Expected_Kind NONE = LSP_EXPECT_NONE;

    // A struct's own members, then what its using fields bring.
    CHECK_STR(comp_members(&a, x, {str("Ship"), 6, -1, false}, NONE, &m), "entity,mode,next,id");
    check_member(m, 0, "entity: Entity", 7, 0, false);
    check_member(m, 1, "mode: Mode", 8, 1, false);
    check_member(m, 2, "next: *Ship", 9, 2, false);
    check_member(m, 3, "id: int", 5, 0, true);
    // Through one pointer, not two.
    CHECK_STR(comp_members(&a, x, {str("*Ship"), 6, -1, false}, NONE, &m), "entity,mode,next,id");
    CHECK_STR(comp_members(&a, x, {str("**Ship"), 6, -1, false}, NONE, &m), "");
    // A struct's name has no members.
    CHECK_STR(comp_members(&a, x, {str("Ship"), 6, -1, true}, NONE, &m), "");

    // The built-in members.
    CHECK_STR(comp_members(&a, x, {str("[..]Ship"), 6, -1, false}, NONE, &m), "count,data,allocated,allocator");
    check_member(m, 0, "count: int", -1, 0, false);
    check_member(m, 1, "data: *Ship", -1, 1, false);
    check_member(m, 2, "allocated: int", -1, 2, false);
    check_member(m, 3, "allocator: Allocator", -1, 3, false);
    // Never through a pointer (spec 5.12).
    CHECK_STR(comp_members(&a, x, {str("*[..]Ship"), 6, -1, false}, NONE, &m), "");
    CHECK_STR(comp_members(&a, x, {str("*string"), -1, -1, false}, NONE, &m), "");
    CHECK_STR(comp_members(&a, x, {str("[3]int"), -1, -1, false}, NONE, &m), "count,data");
    check_member(m, 1, "data: *int", -1, 1, false);
    CHECK_STR(comp_members(&a, x, {str("[]Mode"), 1, -1, false}, NONE, &m), "count,data");
    check_member(m, 1, "data: *Mode", -1, 1, false);
    CHECK_STR(comp_members(&a, x, {str("string"), -1, -1, false}, NONE, &m), "count,data");
    check_member(m, 1, "data: *u8", -1, 1, false);
    CHECK_STR(comp_members(&a, x, {str("int"), -1, -1, false}, NONE, &m), "");

    // An enum: its members after its name, none after a value's `.`, and
    // all of them at a bare `.` that must be one.
    CHECK_STR(comp_members(&a, x, {str("Mode"), 1, -1, true}, NONE, &m), "FAST,SLOW");
    check_member(m, 0, "Mode.FAST", 2, 0, false);
    check_member(m, 1, "Mode.SLOW", 3, 1, false);
    CHECK_STR(comp_members(&a, x, {str("Mode"), 1, -1, false}, NONE, &m), "");
    CHECK_STR(comp_members(&a, x, {str("Mode"), 1, -1, false}, LSP_EXPECT_VALUE, &m), "FAST,SLOW");
    CHECK_STR(comp_members(&a, x, {str("Mode"), 1, -1, true}, LSP_EXPECT_WRITTEN_TYPE, &m), "FAST,SLOW");
    CHECK_STR(comp_members(&a, x, {str("Mode"), 1, -1, false}, LSP_EXPECT_ARGUMENT, &m), "FAST,SLOW");
    // A bare `.` is no pointer's nor array's.
    CHECK_STR(comp_members(&a, x, {str("*Mode"), 1, -1, false}, LSP_EXPECT_VALUE, &m), "");
    CHECK_STR(comp_members(&a, x, {str("[]Mode"), 1, -1, false}, LSP_EXPECT_ARGUMENT, &m), "");
    // Nor a struct's.
    CHECK_STR(comp_members(&a, x, {str("Ship"), 6, -1, false}, LSP_EXPECT_VALUE, &m), "");

    // A tagged union: after its name and at `==` or `=`, the members that
    // hold nothing; in a case, all of them.
    CHECK_STR(comp_members(&a, x, {str("Shape"), 10, -1, true}, NONE, &m), "empty");
    check_member(m, 0, "empty: void", 12, 1, false);
    CHECK_STR(comp_members(&a, x, {str("Shape"), 10, -1, false}, LSP_EXPECT_CASE, &m), "circle,empty");
    CHECK_STR(comp_members(&a, x, {str("Shape"), 10, -1, false}, LSP_EXPECT_VALUE, &m), "empty");
    // A value's `.` reads none of them, nor through a pointer: a switch
    // does (spec 5.12).
    CHECK_STR(comp_members(&a, x, {str("Shape"), 10, -1, false}, NONE, &m), "");
    CHECK_STR(comp_members(&a, x, {str("*Shape"), 10, -1, false}, NONE, &m), "");

    // Operating_System, built in, after its name and at a bare `.`.
    CHECK_STR(comp_members(&a, x, {str("Operating_System"), -1, -1, true}, NONE, &m), "WINDOWS,LINUX,MACOS");
    check_member(m, 0, "Operating_System.WINDOWS", -1, 0, false);
    check_member(m, 1, "Operating_System.LINUX", -1, 1, false);
    check_member(m, 2, "Operating_System.MACOS", -1, 2, false);
    CHECK_STR(comp_members(&a, x, {str("Operating_System"), -1, -1, false}, LSP_EXPECT_VALUE, &m),
              "WINDOWS,LINUX,MACOS");
    CHECK_STR(comp_members(&a, x, {str("Operating_System"), -1, -1, false}, NONE, &m), "");

    // A module's public names, not its #scope_module ones nor `__` ones,
    // unless the word typed starts with `__`.
    CHECK_STR(comp_members(&a, x, {str("S"), -1, 2, false}, NONE, &m), "Circle");
    check_member(m, 0, "Circle :: struct { radius: float32; }", 35, 0, false);
    CHECK_STR(comp_members(&a, x, {str("S"), -1, 2, false}, NONE, &m, true), "Circle,__internal");
    // Preload's Context, a struct with no using.
    CHECK_STR(comp_members(&a, x, {str("Context"), 29, -1, false}, NONE, &m),
              "allocator,temporary_storage,allocation_location");
    lsp_index_free(x);

    // A :: struct { using b: B; using c: C; x: int; },
    // B :: struct { using d: D; y: int; }, C :: struct { x: float32; z: int; }
    // and D :: struct { w: int; using a: *A; }: A's own, then depth 1, B's
    // and C's, C's x hidden by A's, then depth 2, D's; D's using a, back to
    // A, ends there.
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true}],"
                         "\"declarations\":["
                         "{\"name\":\"A\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,9],"
                         "\"display\":\"A :: struct { using b: B; using c: C; x: int; }\",\"members\":[1,2,3]},"
                         "{\"name\":\"b\",\"kind\":\"field\",\"file\":0,\"at\":1,\"range\":[1,2],"
                         "\"display\":\"b: B\",\"type_declaration\":4,\"using\":true},"
                         "{\"name\":\"c\",\"kind\":\"field\",\"file\":0,\"at\":3,\"range\":[3,4],"
                         "\"display\":\"c: C\",\"type_declaration\":7,\"using\":true},"
                         "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":5,\"range\":[5,6],"
                         "\"display\":\"x: int\"},"
                         "{\"name\":\"B\",\"kind\":\"struct\",\"file\":0,\"at\":10,\"range\":[10,19],"
                         "\"display\":\"B :: struct { using d: D; y: int; }\",\"members\":[5,6]},"
                         "{\"name\":\"d\",\"kind\":\"field\",\"file\":0,\"at\":11,\"range\":[11,12],"
                         "\"display\":\"d: D\",\"type_declaration\":10,\"using\":true},"
                         "{\"name\":\"y\",\"kind\":\"field\",\"file\":0,\"at\":13,\"range\":[13,14],"
                         "\"display\":\"y: int\"},"
                         "{\"name\":\"C\",\"kind\":\"struct\",\"file\":0,\"at\":20,\"range\":[20,29],"
                         "\"display\":\"C :: struct { x: float32; z: int; }\",\"members\":[8,9]},"
                         "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":21,\"range\":[21,22],"
                         "\"display\":\"x: float32\"},"
                         "{\"name\":\"z\",\"kind\":\"field\",\"file\":0,\"at\":23,\"range\":[23,24],"
                         "\"display\":\"z: int\"},"
                         "{\"name\":\"D\",\"kind\":\"struct\",\"file\":0,\"at\":30,\"range\":[30,39],"
                         "\"display\":\"D :: struct { w: int; using a: *A; }\",\"members\":[11,12]},"
                         "{\"name\":\"w\",\"kind\":\"field\",\"file\":0,\"at\":31,\"range\":[31,32],"
                         "\"display\":\"w: int\"},"
                         "{\"name\":\"a\",\"kind\":\"field\",\"file\":0,\"at\":33,\"range\":[33,34],"
                         "\"display\":\"a: *A\",\"type_declaration\":0,\"using\":true}]}"));
    if (x) {
        CHECK_STR(comp_members(&a, x, {str("A"), 0, -1, false}, NONE, &m), "b,c,x,d,y,z,w,a");
        const s32 ids[] = {1, 2, 3, 5, 6, 9, 11, 12};
        const s32 orders[] = {0, 1, 2, 0, 1, 2, 3, 4};
        for (s64 i = 0; i < 8 && i < m.count; i++) {
            CHECK_EQ(m[i].declaration, ids[i]);
            CHECK_EQ(m[i].order, orders[i]);
            CHECK(m[i].through_using == (i >= 3));
        }
        lsp_index_free(x);
    }

    array_free(&m);
    arena_free(&a);
}

// The declaration the callee of the call that ends `call` (its `(`, then
// arguments) names, by the names visible at line `line`, column `col` of
// COMP_MAIN; -2 when there is no call.
static s32 comp_callee(const Lsp_Index *x, s32 line, s32 col, const char *call) {
    Arena a = arena_make();
    String text = str(call);
    Lsp_Before b = {};
    lsp_before(&a, text, text.count, &b);
    Lsp_Call_At at = {};
    Array<Lsp_Step> steps = {};
    Array<Lsp_Name> names = {};
    lsp_visible_names(x, 0, comp_at(line, col), false, &names);
    s32 callee = -2;
    if (lsp_call_at(&b, &at) && lsp_chain(&b, at.callee_last, &steps)) {
        callee = lsp_chain_callee(&a, x, 0, names, nullptr, 0, steps);
    }
    array_free(&names);
    array_free(&steps);
    lsp_before_free(&b);
    arena_free(&a);
    return callee;
}

TEST(lsp_chain_callees) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(comp_callee(x, 21, 4, "steer("), 13);
    CHECK_EQ(comp_callee(x, 21, 4, "x := split(ships[0], "), 20);
    CHECK_EQ(comp_callee(x, 21, 4, "ships[0].next("), -1);
    CHECK_EQ(comp_callee(x, 21, 4, "unknown("), -1);
    CHECK_EQ(comp_callee(x, 21, 4, "array_add("), -1);
    CHECK_EQ(comp_callee(x, 21, 4, "steer(x)("), -1);
    // A module's `__` member, written.
    CHECK_EQ(comp_callee(x, 21, 4, "S.__internal("), 37);
    lsp_index_free(x);

    // A procedure value, its display's type a procedure's, and a named
    // import's procedure; no constant, though its value starts with '(':
    // a value, or a procedure type's alias.
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,"
                         "\"module\":0},{\"path\":\"/m/module.rig\",\"hash\":\"0000000000000002\",\"project\":false,"
                         "\"module\":1}],"
                         "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]},"
                         "{\"name\":\"m\",\"file\":1,\"imports\":[]}],"
                         "\"declarations\":["
                         "{\"name\":\"f\",\"kind\":\"global\",\"file\":0,\"at\":0,\"range\":[0,20],"
                         "\"visibility\":\"export\",\"display\":\"f: (int) -> int\"},"
                         "{\"name\":\"M\",\"kind\":\"module\",\"file\":0,\"at\":30,\"range\":[30,50],"
                         "\"visibility\":\"export\",\"display\":\"M :: #import \\\"m\\\"\"},"
                         "{\"name\":\"g\",\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,10],"
                         "\"visibility\":\"export\",\"display\":\"g :: ()\"},"
                         "{\"name\":\"X\",\"kind\":\"constant\",\"file\":0,\"at\":60,\"range\":[60,76],"
                         "\"visibility\":\"export\",\"display\":\"X :: (1 + 2) * 3\"},"
                         "{\"name\":\"SIZE\",\"kind\":\"constant\",\"file\":0,\"at\":80,\"range\":[80,98],"
                         "\"visibility\":\"export\",\"display\":\"SIZE :: (4 * 1024)\"},"
                         "{\"name\":\"CB\",\"kind\":\"constant\",\"file\":0,\"at\":100,\"range\":[100,118],"
                         "\"visibility\":\"export\",\"display\":\"CB :: (int) -> int\"}],"
                         "\"strings\":[[0,43,3,1]]}"));
    if (x) {
        Array<Lsp_Name> names = {};
        lsp_visible_names(x, 0, 200, false, &names);
        const char *const calls[] = {"f(", "M.g(", "X(", "SIZE(", "CB("};
        const s32 callees[] = {0, 2, -1, -1, -1};
        for (s64 i = 0; i < 5; i++) {
            String text = str(calls[i]);
            Lsp_Before b = {};
            lsp_before(&a, text, text.count, &b);
            Lsp_Call_At at = {};
            Array<Lsp_Step> steps = {};
            CHECK(lsp_call_at(&b, &at) && lsp_chain(&b, at.callee_last, &steps));
            CHECK_EQ(lsp_chain_callee(&a, x, 0, names, nullptr, 0, steps), callees[i]);
            array_free(&steps);
            lsp_before_free(&b);
        }
        array_free(&names);
        lsp_index_free(x);
    }
    arena_free(&a);
}

TEST(lsp_parameter_types) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(lsp_parameter_type(x, 13, 0), 6);  // steer's s: *Ship
    CHECK_EQ(lsp_parameter_type(x, 13, 1), 1);  // its mode: Mode
    CHECK_EQ(lsp_parameter_type(x, 13, 2), -1);
    CHECK_EQ(lsp_parameter_type(x, 13, 7), -1);
    CHECK_EQ(lsp_parameter_type(x, 13, -1), -1);
    // A ..T parameter's arguments, from it on, are T's.
    CHECK_EQ(lsp_parameter_type(x, 20, 1), -1);
    CHECK_EQ(lsp_parameter_type(x, 20, 2), 1);
    CHECK_EQ(lsp_parameter_type(x, 20, 4), 1);
    // No parameters, or no parameter_types.
    CHECK_EQ(lsp_parameter_type(x, 17, 0), -1);
    CHECK_EQ(lsp_parameter_type(x, 33, 0), -1);
    lsp_index_free(x);

    // pick :: (n: int, m: Mode): an argument past m, no ..T one, has none.
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true}],"
                         "\"declarations\":["
                         "{\"name\":\"Mode\",\"kind\":\"enum\",\"file\":0,\"at\":0,\"range\":[0,20],"
                         "\"display\":\"Mode :: enum { FAST; }\"},"
                         "{\"name\":\"pick\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,60],"
                         "\"display\":\"pick :: (n: int, m: Mode)\",\"parameters\":[\"n: int\",\"m: Mode\"],"
                         "\"parameter_types\":[-1,0]}]}"));
    if (x) {
        CHECK_EQ(lsp_parameter_type(x, 1, 1), 0);
        CHECK_EQ(lsp_parameter_type(x, 1, 2), -1);
        lsp_index_free(x);
    }
    arena_free(&a);
}

TEST(lsp_procedures_at) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    CHECK_EQ(lsp_procedure_at(x, 0, comp_at(16, 4)), 13);  // steer's return
    CHECK_EQ(lsp_procedure_at(x, 0, comp_at(33, 4)), 20);  // split's
    CHECK_EQ(lsp_procedure_at(x, 0, comp_at(18, 0)), -1);  // a blank line
    CHECK_EQ(lsp_procedure_at(x, 0, comp_at(6, 2)), -1);   // Ship
    CHECK_EQ(lsp_procedure_at(x, 1, comp_at(16, 4)), -1);  // another file
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_callees) {
    // g and f, procedures; the check's call at 13, g's `(`, calls f (as no
    // check would: so that it tells which answers). Untouched, the call
    // answers; with an edit inside its `(` or its callee's name, or the `(`
    // typed since, g's name does.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(
        &a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                "\"declarations\":["
                "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,40],"
                "\"visibility\":\"export\",\"display\":\"f :: ()\"},"
                "{\"name\":\"g\",\"kind\":\"procedure\",\"file\":0,\"at\":50,\"range\":[50,60],"
                "\"visibility\":\"export\",\"display\":\"g :: ()\"}],"
                "\"calls\":[[0,13,16,0,[]]]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    Array<Lsp_Name> names = {};
    lsp_visible_names(x, 0, 0, false, &names);
    String text = str("x :=        g(1, ");
    Lsp_Before b = {};
    lsp_before(&a, text, text.count, &b);
    Lsp_Call_At call = {};
    CHECK(lsp_call_at(&b, &call));
    CHECK_EQ(lsp_callee(&a, x, 0, names, nullptr, 0, &b, call.callee_last, call.open), 0);
    Lsp_Edit inside = {13, 14, 1};
    CHECK_EQ(lsp_callee(&a, x, 0, names, &inside, 1, &b, call.callee_last, call.open), 1);
    // The name retyped, the `(` untouched: the name now there says.
    Lsp_Edit retyped = {12, 13, 1};
    CHECK_EQ(lsp_callee(&a, x, 0, names, &retyped, 1, &b, call.callee_last, call.open), 1);
    // Three bytes typed before it: it moved, untouched.
    Lsp_Edit before = {2, 2, 3};
    lsp_before_free(&b);
    text = str("x :=           g(1, ");
    lsp_before(&a, text, text.count, &b);
    CHECK(lsp_call_at(&b, &call));
    CHECK_EQ(lsp_callee(&a, x, 0, names, &before, 1, &b, call.callee_last, call.open), 0);
    // The `(` typed since: by the name.
    Lsp_Edit typed = {10, 10, 7};
    CHECK_EQ(lsp_callee(&a, x, 0, names, &typed, 1, &b, call.callee_last, call.open), 1);
    lsp_before_free(&b);
    // An edit between the callee's head and its `(`, both untouched, as a
    // member retyped in `J.json_text(` once `J.json_parse(` is: the range
    // maps back, but what it calls may not be the check's, so by the
    // names. Here a space typed after g.
    text = str("x :=        g (1, ");
    lsp_before(&a, text, text.count, &b);
    CHECK(lsp_call_at(&b, &call));
    Lsp_Edit spaced = {13, 13, 1};
    CHECK_EQ(lsp_callee(&a, x, 0, names, &spaced, 1, &b, call.callee_last, call.open), 1);
    lsp_before_free(&b);
    array_free(&names);
    lsp_index_free(x);
    arena_free(&a);
}

// The type a bare `.` at the end of `text` must be (lsp_expected_type),
// into *t, by the names visible at `offset` of COMP_MAIN: false for none.
static bool comp_expected(Arena *a, const Lsp_Index *x, s64 offset, const char *text, Lsp_Type *t) {
    String s = str(text);
    Lsp_Before b = {};
    lsp_before(a, s, s.count, &b);
    Lsp_Completion_At at = lsp_completion_at(&b);
    Array<Lsp_Name> names = {};
    lsp_visible_names(x, 0, offset, false, &names);
    bool known = at.kind == LSP_COMPLETE_EXPECTED &&
                 lsp_expected_type(a, x, 0, offset, names, nullptr, 0, &b, lsp_expected_at(&b, at.dot), t);
    array_free(&names);
    lsp_before_free(&b);
    return known;
}

TEST(lsp_expected_types) {
    Arena a = arena_make();
    Lsp_Index *x = comp_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    Lsp_Type t = {};
    s64 in_main = comp_at(21, 4);
    // A written type names it; a value's, a switch's subject's.
    CHECK(comp_expected(&a, x, in_main, "m: Mode = .", &t));
    check_type(t, "Mode", 1, -1, true);
    CHECK(comp_expected(&a, x, in_main, "ships[0].mode = .", &t));
    check_type(t, "Mode", 1, -1, false);
    CHECK(comp_expected(&a, x, in_main, "if ships[0].mode != .", &t));
    check_type(t, "Mode", 1, -1, false);
    CHECK(comp_expected(&a, x, comp_at(23, 4), "if shape == {\n    case .", &t));
    check_type(t, "Shape", 10, -1, false);
    // steer's result, in its body; none in main's, which has none.
    CHECK(comp_expected(&a, x, comp_at(16, 4), "return .", &t));
    check_type(t, "*Ship", 6, -1, false);
    CHECK(!comp_expected(&a, x, in_main, "return .", &t));
    // A parameter's written type: Mode, *Ship (which lsp_members gives
    // nothing of), and a ..Mode one's for each argument from it on.
    CHECK(comp_expected(&a, x, in_main, "steer(ships[0], .", &t));
    check_type(t, "Mode", 1, -1, false);
    CHECK(comp_expected(&a, x, in_main, "steer(.", &t));
    check_type(t, "*Ship", 6, -1, false);
    CHECK(comp_expected(&a, x, in_main, "split(null, 1, .FAST, .", &t));
    check_type(t, "Mode", 1, -1, false);
    CHECK(!comp_expected(&a, x, in_main, "steer(ships[0], .FAST, .", &t));
    CHECK(!comp_expected(&a, x, in_main, "unknown(.", &t));
    CHECK(!comp_expected(&a, x, in_main, "x := .", &t));
    lsp_index_free(x);

    // An Operating_System parameter, which no declaration of the index is,
    // as a `return .`'s result of it: pick's os, with no parameter_types
    // at all, and two's, -1 beside m's Mode. An argument past them has
    // none still.
    x = nav_read(
        &a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true,\"module\":0}],"
                "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
                "\"declarations\":["
                "{\"name\":\"Mode\",\"kind\":\"enum\",\"file\":0,\"at\":0,\"range\":[0,20],"
                "\"visibility\":\"export\",\"display\":\"Mode :: enum { FAST; }\"},"
                "{\"name\":\"pick\",\"kind\":\"procedure\",\"file\":0,\"at\":30,\"range\":[30,60],"
                "\"visibility\":\"export\",\"display\":\"pick :: (os: Operating_System)\","
                "\"parameters\":[\"os: Operating_System\"]},"
                "{\"name\":\"two\",\"kind\":\"procedure\",\"file\":0,\"at\":70,\"range\":[70,110],"
                "\"visibility\":\"export\",\"display\":\"two :: (m: Mode, os: Operating_System)\","
                "\"parameters\":[\"m: Mode\",\"os: Operating_System\"],\"parameter_types\":[0,-1]}]}"));
    if (x) {
        CHECK(comp_expected(&a, x, 0, "pick(.", &t));
        check_type(t, "Operating_System", -1, -1, false);
        CHECK(comp_expected(&a, x, 0, "two(.FAST, .", &t));
        check_type(t, "Operating_System", -1, -1, false);
        CHECK(comp_expected(&a, x, 0, "two(.", &t));
        check_type(t, "Mode", 0, -1, false);
        CHECK(!comp_expected(&a, x, 0, "pick(.WINDOWS, .", &t));
        lsp_index_free(x);
    }
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Completion's answer

TEST(lsp_completion_items_written) {
    Arena a = arena_make();
    Array<Lsp_Completion_Item> items = {};
    array_add(&items, Lsp_Completion_Item{str("ships"), LSP_ITEM_VARIABLE, str("ships: [..]Ship"), str("0ships"),
                                          {25, 4}, {25, 6}, str("file:///p/main.rig"), 420});
    array_add(&items, Lsp_Completion_Item{str("push_context"), LSP_ITEM_KEYWORD, {}, str("5push_context"), {25, 4},
                                          {25, 6}, {}, 0});
    Json_Writer w = {};
    lsp_write_completion_list(&w, true, items);
    CHECK_STR(json_take(&a, &w),
              "{\"isIncomplete\":true,\"items\":["
              "{\"label\":\"ships\",\"kind\":6,\"detail\":\"ships: [..]Ship\",\"sortText\":\"0ships\",\"textEdit\":"
              "{\"range\":{\"start\":{\"line\":25,\"character\":4},\"end\":{\"line\":25,\"character\":6}},"
              "\"newText\":\"ships\"},\"data\":{\"uri\":\"file:///p/main.rig\",\"at\":420}},"
              "{\"label\":\"push_context\",\"kind\":14,\"sortText\":\"5push_context\",\"textEdit\":"
              "{\"range\":{\"start\":{\"line\":25,\"character\":4},\"end\":{\"line\":25,\"character\":6}},"
              "\"newText\":\"push_context\"}}]}");
    items.count = 0;
    lsp_write_completion_list(&w, false, items);
    CHECK_STR(json_take(&a, &w), "{\"isIncomplete\":false,\"items\":[]}");

    // By sort text, then by label, byte by byte: a lower-case tier-0 name
    // before an upper-case tier-1 one, and two of one sort text by label.
    const char *const sorts[][2] = {{"1Ship", "Ship"}, {"0shape", "shape"}, {"5if", "if"},
                                    {"1Shape", "Shape"}, {"00001", "b"},    {"00001", "a"}};
    for (auto &s : sorts) {
        array_add(&items, Lsp_Completion_Item{str(s[1]), LSP_ITEM_VARIABLE, {}, str(s[0]), {}, {}, {}, 0});
    }
    lsp_sort_items(&items);
    const char *const sorted[] = {"a", "b", "shape", "Shape", "Ship", "if"};
    CHECK_EQ(items.count, 6);
    for (s64 i = 0; i < items.count && i < 6; i++) CHECK_STR(items[i].label, sorted[i]);
    array_free(&items);

    // A member's sort text: its order as wide as any, so that a module of
    // thousands of names keeps it, 10000 after 9999, not after 1000; a
    // struct's own before those its using fields bring.
    CHECK_STR(lsp_member_sort(&a, false, 2), "00000000002");
    CHECK_STR(lsp_member_sort(&a, true, 0), "10000000000");
    CHECK(lsp_compare_strings(lsp_member_sort(&a, false, 1001), lsp_member_sort(&a, false, 10000)) < 0);
    CHECK(lsp_compare_strings(lsp_member_sort(&a, false, 9999), lsp_member_sort(&a, false, 10000)) < 0);
    CHECK(lsp_compare_strings(lsp_member_sort(&a, false, 2147483647), lsp_member_sort(&a, true, 0)) < 0);

    // The kinds, and the keywords that are values.
    CHECK_EQ(lsp_completion_kind(LSP_DECL_PROCEDURE), 3);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_STRUCT), 22);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_UNION), 22);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_ENUM), 13);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_ENUM_MEMBER), 20);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_FIELD), 5);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_CONSTANT), 21);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_GLOBAL), 6);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_LOCAL), 6);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_PARAMETER), 6);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_MODULE), 9);
    CHECK_EQ(lsp_completion_kind(LSP_DECL_LIBRARY), 9);
    const char *const values[] = {"true", "false", "null", "cast", "context"};
    for (const char *v : values) CHECK(lsp_value_keyword(str(v)));
    const char *const statements[] = {"if", "for", "return", "push_context", "defer", "struct", "using"};
    for (const char *k : statements) CHECK(!lsp_value_keyword(str(k)));
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// The requests, through the server (lsp.cpp's lsp_completion and
// lsp_completion_resolve), with test_lsp_checks.cpp's stand-in child

// A request textDocument/completion, `id`, at the editor's (line,
// character) of the file at `path`.
static String comp_request(Arena *a, s64 id, String path, s64 line, s64 character) {
    return nav_request(a, id, "completion", path, line, character);
}

// An item, its word at (line, c1)-(line, c2) of the text now; a
// declaration's, its data the file at `path` (empty for none) and `at`.
static Lsp_Completion_Item comp_item(Checks_Test *t, const char *label, s32 kind, const char *detail,
                                     const char *sort, s64 line, s64 c1, s64 c2, String path = {}, s64 at = 0) {
    String uri = path.count ? lsp_uri_from_path(&t->arena, path) : String{};
    return Lsp_Completion_Item{str(label), kind, str(detail), str(sort), {line, c1}, {line, c2}, uri, at};
}

// The CompletionList of items[0..count), as a result.
static String comp_list(Checks_Test *t, bool incomplete, const Lsp_Completion_Item *items, s64 count) {
    Array<Lsp_Completion_Item> all = {};
    for (s64 i = 0; i < count; i++) array_add(&all, items[i]);
    Json_Writer w = {};
    lsp_write_completion_list(&w, incomplete, all);
    array_free(&all);
    return json_take(&t->arena, &w);
}

// One item as a result: the CompletionList's item, its JSON alone.
static String comp_item_json(Checks_Test *t, Lsp_Completion_Item item) {
    String list = comp_list(t, false, &item, 1);
    String head = str("{\"isIncomplete\":false,\"items\":[");
    return string_slice(list, head.count, list.count - head.count - 2);
}

// An index's entry for the file at `path`, of module `module`, checked
// with `text`: a project file, or a read-only one.
static String comp_index_file(Arena *a, String path, const char *text, bool project, s32 module) {
    Json_Writer w = {};
    json_write_string(&w, path);
    String path_json = json_take(a, &w);
    return string_printf(a, "{\"path\":" STR_FMT ",\"project\":%s,\"hash\":\"" STR_FMT "\",\"module\":%d}",
                         STR_ARG(path_json), project ? "true" : "false", STR_ARG(checks_hash(a, text)), module);
}

// A completionItem/resolve, `id`, of `item` (JSON).
static String comp_resolve(Arena *a, s64 id, String item) {
    return string_printf(a, "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"completionItem/resolve\",\"params\":" STR_FMT
                            "}",
                         (long long)id, STR_ARG(item));
}

TEST(lsp_completion_before_any_answer) {
    // The program's check takes 2 seconds. A completion once it has begun
    // is answered at once, from what needs no index: at a statement's start
    // in main's body, `sh`, the keywords and built-in names that hold an s
    // then an h, push_context alone; incomplete, as the check's answer will
    // know more. A member's place has none, though Operating_System, a
    // built-in name, needs no index: an empty list, incomplete. At a
    // value's place, `flo`, the built-in types that hold an f, an l then an
    // o; at the file's top, `#lo`, the directive #load.
    Checks_Test t;
    checks_begin(&t, "lsp_completion_before_any_answer", "sleep", "2000");
    programs_write(&t.arena, t.folder, "main.rig",
                   "main :: () { sh }\nf :: () { Operating_System. }\ng :: () { x := flo }\n#lo\n");
    checks_loop_start(&t);
    checks_initialize(&t, "");
    checks_wait_for_log(&t, checks_line(&t, "program %s", t.main));
    programs_post(t.server, comp_request(&t.arena, 3, t.main, 0, 15));
    programs_post(t.server, comp_request(&t.arena, 4, t.main, 1, 27));
    programs_post(t.server, comp_request(&t.arena, 5, t.main, 2, 18));
    programs_post(t.server, comp_request(&t.arena, 6, t.main, 3, 3));
    Lsp_Completion_Item push = comp_item(&t, "push_context", LSP_ITEM_KEYWORD, "", "5push_context", 0, 13, 15);
    String answer = string_printf(&t.arena, "{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":" STR_FMT "}",
                                  STR_ARG(comp_list(&t, true, &push, 1)));
    CHECK(nav_wait_for_written(&t, string_cstr(&t.arena, answer), 1500));
    answer = string_printf(&t.arena, "{\"jsonrpc\":\"2.0\",\"id\":4,\"result\":" STR_FMT "}",
                           STR_ARG(comp_list(&t, true, nullptr, 0)));
    CHECK(nav_wait_for_written(&t, string_cstr(&t.arena, answer), 1500));
    Lsp_Completion_Item flo[] = {
        comp_item(&t, "float", LSP_ITEM_STRUCT, "", "4float", 2, 15, 18),
        comp_item(&t, "float32", LSP_ITEM_STRUCT, "", "4float32", 2, 15, 18),
        comp_item(&t, "float64", LSP_ITEM_STRUCT, "", "4float64", 2, 15, 18),
    };
    answer = string_printf(&t.arena, "{\"jsonrpc\":\"2.0\",\"id\":5,\"result\":" STR_FMT "}",
                           STR_ARG(comp_list(&t, true, flo, 3)));
    CHECK(nav_wait_for_written(&t, string_cstr(&t.arena, answer), 1500));
    Lsp_Completion_Item load = comp_item(&t, "#load", LSP_ITEM_KEYWORD, "", "5#load", 3, 0, 3);
    answer = string_printf(&t.arena, "{\"jsonrpc\":\"2.0\",\"id\":6,\"result\":" STR_FMT "}",
                           STR_ARG(comp_list(&t, true, &load, 1)));
    CHECK(nav_wait_for_written(&t, string_cstr(&t.arena, answer), 1500));
    lsp_lock(t.lock);
    CHECK_EQ(t.seen.count, 0);  // the check hasn't ended
    lsp_unlock(t.lock);
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK(checks_loop_wait(&t, 10000));
    CHECK_EQ(t.status, 0);
    checks_test_free(&t);
}

TEST(lsp_completion_not_the_word_itself) {
    // A check of `zeb`, typed alone on its line, declares a local zeb there
    // (the parser's recovery), its name the word itself: what the check
    // made of the word as typed, not a name it means. At its end, zebra
    // alone, which the word matches. The same once main.rig is opened
    // (onSave: never checked) and a line typed above both: zeb's
    // declaration, mapped to the text now, still starts where the word
    // does, and zebra's data is at its place now.
    const char *main_text = "main :: () {\n    zebra := 1;\n    zeb\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_not_the_word_itself", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    CHECK_EQ(nav_offset(main_text, 1, 4), 17);
    CHECK_EQ(nav_offset(main_text, 2, 4), 33);
    CHECK_EQ(nav_offset(main_text, 3, 1), 38);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"declarations\":[{\"name\":\"main\",\"kind\":"
                                     "\"procedure\",\"file\":0,\"at\":0,\"range\":[0,38],\"visibility\":\"module\","
                                     "\"display\":\"main :: ()\"},{\"name\":\"zebra\",\"kind\":\"local\",\"file\":0,"
                                     "\"at\":17,\"range\":[17,27],\"scope\":0,\"display\":\"zebra: int\","
                                     "\"inferred\":\"int\"},{\"name\":\"zeb\",\"kind\":\"local\",\"file\":0,"
                                     "\"at\":33,\"range\":[33,36],\"scope\":0,\"display\":\"zeb\"}],\"scopes\":["
                                     "{\"file\":0,\"range\":[11,38],\"parent\":-1,\"names\":[[1,28],[2,36]]}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    Lsp_Completion_Item zebra = comp_item(&t, "zebra", LSP_ITEM_VARIABLE, "zebra: int", "0zebra", 2, 4, 7, t.main, 17);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 2, 7)), nav_answer(&t, 3, comp_list(&t, false, &zebra, 1)));
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, main_text), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 1, 0, 1, 0, "    x := 2;\n"), lsp_milliseconds());
    zebra = comp_item(&t, "zebra", LSP_ITEM_VARIABLE, "zebra: int", "0zebra", 3, 4, 7, t.main, 29);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 4, t.main, 3, 7)), nav_answer(&t, 4, comp_list(&t, true, &zebra, 1)));
    checks_end(&t);
}

// w.rig, which two programs load: f's body declares zebra, and `zeb` is
// typed on the line below, at (2,4)-(2,7). zebra is at 14, visible from
// 25, the end of its statement; f's body is [8, 35).
static const char *const COMP_W = "f :: () {\n    zebra := 1;\n    zeb\n}\n";

// A program's index of `main` (with `main_text`) and w.rig, at `w_path`,
// read with the text `w_read`: f, and its local `local`, at zebra's place,
// in its body's scope; `unchecked` the JSON of its "unchecked" list.
static String comp_w_index(Checks_Test *t, String main, const char *main_text, String w_path, const char *w_read,
                           const char *local, const char *unchecked) {
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"f\",\"kind\":"
                         "\"procedure\",\"file\":1,\"at\":0,\"range\":[0,35],\"visibility\":\"module\",\"display\":"
                         "\"f :: ()\"},{\"name\":\"%s\",\"kind\":\"local\",\"file\":1,\"at\":14,\"range\":[14,24],"
                         "\"scope\":0,\"display\":\"%s: int\",\"inferred\":\"int\"}],\"scopes\":[{\"file\":1,"
                         "\"range\":[8,35],\"parent\":-1,\"names\":[[1,25]]}],\"unchecked\":[%s]}",
                         STR_ARG(checks_index_file(&t->arena, main, main_text)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_read)), local, local, unchecked);
}

TEST(lsp_completion_first_program_that_holds) {
    // a.rig and b.rig both load w.rig. a's index read another text of it
    // than the disk's: stale, though a comes first, so b's scopes answer,
    // its zebra, not a's zebu. Once b's is stale too, no program answers:
    // the keywords and built-in names alone, none of which holds zeb,
    // incomplete.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_first_program_that_holds", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", COMP_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    CHECK_EQ(nav_offset(COMP_W, 1, 4), 14);
    CHECK_EQ(nav_offset(COMP_W, 2, 7), 33);
    checks_write_index(&t, "a", comp_w_index(&t, a_path, loads, w_path, "f :: () {}\n", "zebu", ""));
    checks_write_index(&t, "b", comp_w_index(&t, b_path, loads, w_path, COMP_W, "zebra", ""));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    Lsp_Completion_Item zebra = comp_item(&t, "zebra", LSP_ITEM_VARIABLE, "zebra: int", "0zebra", 2, 4, 7, w_path, 14);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, w_path, 2, 7)), nav_answer(&t, 3, comp_list(&t, false, &zebra, 1)));
    checks_write_index(&t, "b", comp_w_index(&t, b_path, loads, w_path, "f :: () {}\n", "zebra", ""));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 4, w_path, 2, 7)), nav_answer(&t, 4, comp_list(&t, true, nullptr, 0)));
    checks_end(&t);
}

TEST(lsp_completion_untaken_branch_last) {
    // a.rig, b.rig and c.rig load w.rig. a's and c's checks didn't take
    // the #if branch the place is in (an "if" unchecked range around it),
    // b's did: though a comes first, b's scopes answer, its zebra. A
    // generic's body with no instance is no such branch: a answers, its
    // zebu, with no data, as the text holds zebra at zebu's place: no place
    // now is zebu's. Once a's check leaves the branch out again and b's
    // index is stale, a and c are all there is: the first of them, a,
    // answers still, its zebu, not c's zebc.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    const char *branch = "{\"file\":1,\"range\":[8,35],\"why\":\"if\"}";
    const char *generic = "{\"file\":1,\"range\":[8,35],\"why\":\"generic\"}";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_untaken_branch_last", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "c.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", COMP_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String c_path = path_join(&t.arena, t.folder, str("c.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", comp_w_index(&t, a_path, loads, w_path, COMP_W, "zebu", branch));
    checks_write_index(&t, "b", comp_w_index(&t, b_path, loads, w_path, COMP_W, "zebra", ""));
    checks_write_index(&t, "c", comp_w_index(&t, c_path, loads, w_path, COMP_W, "zebc", branch));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    Lsp_Completion_Item zebra = comp_item(&t, "zebra", LSP_ITEM_VARIABLE, "zebra: int", "0zebra", 2, 4, 7, w_path, 14);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, w_path, 2, 7)), nav_answer(&t, 3, comp_list(&t, false, &zebra, 1)));
    checks_write_index(&t, "a", comp_w_index(&t, a_path, loads, w_path, COMP_W, "zebu", generic));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    Lsp_Completion_Item zebu = comp_item(&t, "zebu", LSP_ITEM_VARIABLE, "zebu: int", "0zebu", 2, 4, 7);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 4, w_path, 2, 7)), nav_answer(&t, 4, comp_list(&t, false, &zebu, 1)));
    checks_write_index(&t, "a", comp_w_index(&t, a_path, loads, w_path, COMP_W, "zebu", branch));
    checks_write_index(&t, "b", comp_w_index(&t, b_path, loads, w_path, "f :: () {}\n", "zebra", ""));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 7);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 5, w_path, 2, 7)), nav_answer(&t, 5, comp_list(&t, false, &zebu, 1)));
    checks_end(&t);
}

TEST(lsp_completion_module) {
    // J names the module shapes, lib/shapes/module.rig, a read-only file
    // (its string at 13 targets it): after `J.`, its public names, Circle,
    // not Hidden, #scope_module there, nor __internal, a `__` name;
    // incomplete, though the index read main.rig as it is: the word, empty,
    // may still grow into `__`, and the module's `__` names are left out
    // until it does. After `J.__`, __internal, complete.
    const char *main_text = "J :: #import \"shapes\";\nmain :: () { J. }\nf :: () { J.__ }\n";
    const char *shapes_text =
        "Circle :: struct { r: int; }\n__internal :: () {}\n#scope_module\nHidden :: struct { x: int; }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_module", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "lib/shapes/module.rig", shapes_text);
    String shapes_path = programs_path(&t.arena, t.folder, "lib/shapes/module.rig");
    CHECK_EQ(nav_offset(shapes_text, 1, 0), 29);
    CHECK_EQ(nav_offset(shapes_text, 3, 0), 63);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]},{\"name\":\"shapes\",\"file\":1,\"imports\":[]}],"
                                     "\"declarations\":["
                                     "{\"name\":\"J\",\"kind\":\"module\",\"file\":0,\"at\":0,\"range\":[0,21],"
                                     "\"visibility\":\"file\",\"display\":\"J :: #import \\\"shapes\\\"\"},"
                                     "{\"name\":\"Circle\",\"kind\":\"struct\",\"file\":1,\"at\":0,\"range\":[0,28],"
                                     "\"visibility\":\"export\",\"display\":\"Circle :: struct { r: int; }\"},"
                                     "{\"name\":\"__internal\",\"kind\":\"procedure\",\"file\":1,\"at\":29,"
                                     "\"range\":[29,48],\"visibility\":\"export\",\"display\":\"__internal :: ()\"},"
                                     "{\"name\":\"Hidden\",\"kind\":\"struct\",\"file\":1,\"at\":63,\"range\":[63,91],"
                                     "\"visibility\":\"module\",\"display\":\"Hidden :: struct { x: int; }\"}],"
                                     "\"strings\":[[0,13,8,1]]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)),
                                     STR_ARG(comp_index_file(&t.arena, shapes_path, shapes_text, false, 1))));
    checks_initialize(&t, "");
    programs_run(t.server);
    Lsp_Completion_Item circle = comp_item(&t, "Circle", LSP_ITEM_STRUCT, "Circle :: struct { r: int; }",
                                           "00000000000", 1, 15, 15, shapes_path, 0);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 1, 15)), nav_answer(&t, 3, comp_list(&t, true, &circle, 1)));
    Lsp_Completion_Item internal = comp_item(&t, "__internal", LSP_ITEM_FUNCTION, "__internal :: ()", "00000000001",
                                             2, 12, 14, shapes_path, 29);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 4, t.main, 2, 14)),
              nav_answer(&t, 4, comp_list(&t, false, &internal, 1)));
    checks_end(&t);
}

// Preload's module.rig as the server's tests have it: Allocator and
// Context, with their fields, Preload's own (COMP_PRELOAD's first six
// lines), allocator's with a comment, and __state, an exported global
// whose name is the runtime's.
static const char *const COMP_PRELOAD_FILE =
    "Allocator :: struct { proc: int; data: *void; }\n"
    "Context :: struct {\n"
    "    // The allocator.\n"
    "    allocator: Allocator;\n"
    "    temporary_storage: *Temporary_Storage;\n"
    "    allocation_location: Source_Code_Location;\n"
    "}\n"
    "__state: Allocator;\n";

TEST(lsp_completion_context) {
    // The keyword context, a value of Preload's Context (lib/Preload/
    // module.rig here, the index's preload module): after `context.` in a
    // body, Context's fields, in their order; after `context.allocator.`,
    // Allocator's. Complete: the index read main.rig as it is. The chain
    // `__state.`, a `__` name typed in full, has Allocator's fields too,
    // though the word after the `.` doesn't start with `__`.
    const char *main_text = "main :: () {\n    context.\n    context.allocator.;\n    __state.;\n    al;\n    _;\n"
                            "    OS;\n    flo;\n}\nalloc :: 1;\n";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_context", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "lib/Preload/module.rig", COMP_PRELOAD_FILE);
    String preload = programs_path(&t.arena, t.folder, "lib/Preload/module.rig");
    auto p = [&](s32 line, s32 col) { return (long long)nav_offset(COMP_PRELOAD_FILE, line, col); };
    long long alloc_at = (long long)nav_offset(main_text, 9, 0);
    checks_write_index(
        &t, "main",
        string_printf(&t.arena,
                      "{\"files\":[" STR_FMT "," STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]},"
                      "{\"name\":\"Preload\",\"file\":1,\"imports\":[]}],\"preload\":1,\"declarations\":["
                      "{\"name\":\"Allocator\",\"kind\":\"struct\",\"file\":1,\"at\":0,\"range\":[0,47],"
                      "\"visibility\":\"export\",\"display\":\"Allocator :: struct { proc: int; data: *void; }\","
                      "\"members\":[1,2]},"
                      "{\"name\":\"proc\",\"kind\":\"field\",\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],"
                      "\"display\":\"proc: int\"},"
                      "{\"name\":\"data\",\"kind\":\"field\",\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],"
                      "\"display\":\"data: *void\"},"
                      "{\"name\":\"Context\",\"kind\":\"struct\",\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],"
                      "\"visibility\":\"export\",\"display\":\"Context :: struct { allocator: Allocator; "
                      "temporary_storage: *Temporary_Storage; allocation_location: Source_Code_Location; }\","
                      "\"members\":[4,5,6]},"
                      "{\"name\":\"allocator\",\"kind\":\"field\",\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],"
                      "\"display\":\"allocator: Allocator\",\"comment\":[%lld,%lld],\"type_declaration\":0},"
                      "{\"name\":\"temporary_storage\",\"kind\":\"field\",\"file\":1,\"at\":%lld,"
                      "\"range\":[%lld,%lld],\"display\":\"temporary_storage: *Temporary_Storage\"},"
                      "{\"name\":\"allocation_location\",\"kind\":\"field\",\"file\":1,\"at\":%lld,"
                      "\"range\":[%lld,%lld],\"display\":\"allocation_location: Source_Code_Location\"},"
                      "{\"name\":\"__state\",\"kind\":\"global\",\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],"
                      "\"visibility\":\"export\",\"display\":\"__state: Allocator\",\"type_declaration\":0},"
                      "{\"name\":\"alloc\",\"kind\":\"constant\",\"file\":0,\"at\":%lld,\"range\":[%lld,%lld],"
                      "\"visibility\":\"module\",\"display\":\"alloc :: 1\"}]}",
                      STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)),
                      STR_ARG(comp_index_file(&t.arena, preload, COMP_PRELOAD_FILE, false, 1)), p(0, 22), p(0, 22),
                      p(0, 31), p(0, 33), p(0, 33), p(0, 44), p(1, 0), p(1, 0), p(6, 1), p(3, 4), p(3, 4), p(3, 24),
                      p(2, 4), p(2, 21), p(4, 4), p(4, 4), p(4, 41), p(5, 4), p(5, 4), p(5, 45), p(7, 0), p(7, 0),
                      p(7, 18), alloc_at, alloc_at, alloc_at + 10));
    checks_initialize(&t, "");
    programs_run(t.server);
    Lsp_Completion_Item fields[] = {
        comp_item(&t, "allocator", LSP_ITEM_FIELD, "allocator: Allocator", "00000000000", 1, 12, 12, preload,
                  p(3, 4)),
        comp_item(&t, "temporary_storage", LSP_ITEM_FIELD, "temporary_storage: *Temporary_Storage", "00000000001", 1,
                  12, 12, preload, p(4, 4)),
        comp_item(&t, "allocation_location", LSP_ITEM_FIELD, "allocation_location: Source_Code_Location", "00000000002",
                  1, 12, 12, preload, p(5, 4)),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 1, 12)), nav_answer(&t, 3, comp_list(&t, false, fields, 3)));
    // Resolving allocator, in Preload's module.rig, a read-only file the
    // index lists, gives its comment, read there, as documentation.
    String item = comp_item_json(&t, fields[0]);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 11, item)),
              nav_answer(&t, 11, string_printf(&t.arena, STR_FMT ",\"documentation\":{\"kind\":\"plaintext\","
                                                         "\"value\":\"The allocator.\"}}",
                                               STR_ARG(string_slice(item, 0, item.count - 1)))));
    Lsp_Completion_Item allocator[] = {
        comp_item(&t, "proc", LSP_ITEM_FIELD, "proc: int", "00000000000", 2, 22, 22, preload, p(0, 22)),
        comp_item(&t, "data", LSP_ITEM_FIELD, "data: *void", "00000000001", 2, 22, 22, preload, p(0, 33)),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 4, t.main, 2, 22)),
              nav_answer(&t, 4, comp_list(&t, false, allocator, 2)));
    Lsp_Completion_Item state[] = {
        comp_item(&t, "proc", LSP_ITEM_FIELD, "proc: int", "00000000000", 3, 12, 12, preload, p(0, 22)),
        comp_item(&t, "data", LSP_ITEM_FIELD, "data: *void", "00000000001", 3, 12, 12, preload, p(0, 33)),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 5, t.main, 3, 12)), nav_answer(&t, 5, comp_list(&t, false, state, 2)));

    // `al`: main.rig's alloc and Preload's Allocator in one list, each
    // item's data its own file's URI; then the keyword false.
    Lsp_Completion_Item al[] = {
        comp_item(&t, "alloc", LSP_ITEM_CONSTANT, "alloc :: 1", "1alloc", 4, 4, 6, t.main, alloc_at),
        comp_item(&t, "Allocator", LSP_ITEM_STRUCT, "Allocator :: struct { proc: int; data: *void; }", "3Allocator",
                  4, 4, 6, preload, 0),
        comp_item(&t, "false", LSP_ITEM_KEYWORD, "", "5false", 4, 4, 6),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 6, t.main, 4, 6)), nav_answer(&t, 6, comp_list(&t, false, al, 3)));
    // The word `_` lists no `__` name, and may still grow into `__`:
    // incomplete. At `__`, typed where __state is, __state, then the
    // built-in procedures with two `_`, each with what it is; complete.
    const char *underscore = nav_ask(&t, comp_request(&t.arena, 7, t.main, 5, 5));
    CHECK(starts_with(underscore, "{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{\"isIncomplete\":true,"));
    CHECK(contains(str(underscore), "\"label\":\"size_of\""));
    CHECK(!contains(str(underscore), "__state"));
    const char *built_in = "built into the language, for resizable arrays";
    Lsp_Completion_Item two[] = {
        comp_item(&t, "__state", LSP_ITEM_VARIABLE, "__state: Allocator", "3__state", 3, 4, 6, preload, p(7, 0)),
        comp_item(&t, "array_remove_ordered", LSP_ITEM_FUNCTION, built_in, "4array_remove_ordered", 3, 4, 6),
        comp_item(&t, "array_remove_unordered", LSP_ITEM_FUNCTION, built_in, "4array_remove_unordered", 3, 4, 6),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 8, t.main, 3, 6)), nav_answer(&t, 8, comp_list(&t, false, two, 3)));
    // OS, a constant, and Operating_System, an enum, with what they are;
    // the built-in types, with nothing more.
    Lsp_Completion_Item os[] = {
        comp_item(&t, "OS", LSP_ITEM_CONSTANT, "the system the program is built for", "4OS", 6, 4, 6),
        comp_item(&t, "Operating_System", LSP_ITEM_ENUM, "the systems a program can be built for",
                  "4Operating_System", 6, 4, 6),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 9, t.main, 6, 6)), nav_answer(&t, 9, comp_list(&t, false, os, 2)));
    Lsp_Completion_Item flo[] = {
        comp_item(&t, "float", LSP_ITEM_STRUCT, "", "4float", 7, 4, 7),
        comp_item(&t, "float32", LSP_ITEM_STRUCT, "", "4float32", 7, 4, 7),
        comp_item(&t, "float64", LSP_ITEM_STRUCT, "", "4float64", 7, 4, 7),
    };
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 10, t.main, 7, 7)), nav_answer(&t, 10, comp_list(&t, false, flo, 3)));
    checks_end(&t);
}

TEST(lsp_completion_in_a_string) {
    // In a string, unterminated on its line, or a comment, nothing is
    // completed: null, with or without an index.
    const char *main_text = "main :: () { print(\"a.\n// a.\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_in_a_string", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 0, 22)), nav_answer(&t, 3, str("null")));
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 4, t.main, 1, 5)), nav_answer(&t, 4, str("null")));
    checks_end(&t);
}

// world.rig with a comment above greet, and the index of main.rig, which
// loads it and has `gr` typed in main's body, at (1,13)-(1,15). Before
// greet, `before`, a declaration of world.rig's (`x :: 1;\n`) or nothing;
// `world` world.rig's text the index read.
static const char *const COMP_GREET_MAIN = "#load \"world.rig\";\nmain :: () { gr }\n";
static const char *const COMP_GREET_WORLD = "// Says hello.\ngreet :: () {}\n";

static String comp_greet_index(Checks_Test *t, const char *world, bool before) {
    s64 at = before ? 8 : 0;
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                         "\"imports\":[]}],\"declarations\":[%s{\"name\":\"greet\",\"kind\":\"procedure\","
                         "\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],\"visibility\":\"module\",\"display\":"
                         "\"greet :: ()\",\"comment\":[%lld,%lld]}]}",
                         STR_ARG(comp_index_file(&t->arena, t->main, COMP_GREET_MAIN, true, 0)),
                         STR_ARG(comp_index_file(&t->arena, t->world, world, true, 0)),
                         before ? "{\"name\":\"x\",\"kind\":\"constant\",\"file\":1,\"at\":0,\"range\":[0,6],"
                                  "\"visibility\":\"module\",\"display\":\"x :: 1\"},"
                                : "",
                         (long long)at + 15, (long long)at + 15, (long long)at + 29, (long long)at,
                         (long long)at + 14);
}

TEST(lsp_completion_lists_a_declaration_at_the_cursor) {
    // With no word typed, at the start of greet's line in world.rig,
    // greet's declaration starts where the (empty) word does, but its name
    // isn't the word, as a local the parser's recovery declared from it is
    // (lsp_completion_not_the_word_itself): greet is listed, as anywhere
    // else in the file.
    Checks_Test t;
    checks_begin(&t, "lsp_completion_lists_a_declaration_at_the_cursor", "index");
    programs_write(&t.arena, t.folder, "main.rig", COMP_GREET_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", COMP_GREET_WORLD);
    checks_write_index(&t, "main", comp_greet_index(&t, COMP_GREET_WORLD, false));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    Lsp_Completion_Item greet = comp_item(&t, "greet", LSP_ITEM_FUNCTION, "greet :: ()", "1greet", 1, 0, 0, t.world, 15);
    CHECK(contains(str(nav_ask(&t, comp_request(&t.arena, 3, t.world, 1, 0))),
                   string_cstr(&t.arena, comp_item_json(&t, greet))));
    checks_end(&t);
}

TEST(lsp_completion_resolve_after_a_check) {
    // greet, in world.rig, with a comment. world.rig is opened with the
    // text the check read, and a line typed above everything: completion
    // in main.rig lists greet, its data its name's place in world.rig's
    // text now, 23. Resolve finds it there, in that index, and gives its
    // comment as documentation, plain text for a client that takes no
    // other. Then world.rig is saved and checked again: the newer index
    // has greet at 23 in its own text, under another id. Resolve finds it
    // there still. An item with no data, or whose declaration isn't at its
    // place, or one with no comment, is answered as it is, and one resolved
    // before has the comment's documentation in place of its own.
    Checks_Test t;
    checks_begin(&t, "lsp_completion_resolve_after_a_check", "index");
    programs_write(&t.arena, t.folder, "main.rig", COMP_GREET_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", COMP_GREET_WORLD);
    checks_write_index(&t, "main", comp_greet_index(&t, COMP_GREET_WORLD, false));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.world, COMP_GREET_WORLD), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 2, 0, 0, 0, 0, "x :: 1;\n"), lsp_milliseconds());
    Lsp_Completion_Item greet = comp_item(&t, "greet", LSP_ITEM_FUNCTION, "greet :: ()", "1greet", 1, 13, 15, t.world, 23);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 1, 15)), nav_answer(&t, 3, comp_list(&t, false, &greet, 1)));
    String item = comp_item_json(&t, greet);
    String documented = string_printf(&t.arena, STR_FMT ",\"documentation\":{\"kind\":\"plaintext\",\"value\":"
                                                        "\"Says hello.\"}}",
                                      STR_ARG(string_slice(item, 0, item.count - 1)));
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 4, item)), nav_answer(&t, 4, documented));

    const char *edited = "x :: 1;\n// Says hello.\ngreet :: () {}\n";
    checks_write_index(&t, "main", comp_greet_index(&t, edited, true));
    programs_post(t.server, checks_save(&t.arena, t.world));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 5, item)), nav_answer(&t, 5, documented));

    // x has no comment; at 3 is no declaration, and world.rig declares no
    // gone; and an item with no data. (At 3 greet would be found by its
    // name alone: lsp_completion_resolve_moved.)
    Lsp_Completion_Item x = comp_item(&t, "x", LSP_ITEM_CONSTANT, "x :: 1", "1x", 1, 13, 14, t.world, 0);
    String x_item = comp_item_json(&t, x);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 6, x_item)), nav_answer(&t, 6, x_item));
    Lsp_Completion_Item gone = comp_item(&t, "gone", LSP_ITEM_FUNCTION, "gone :: ()", "1gone", 1, 13, 15, t.world, 3);
    String nowhere = comp_item_json(&t, gone);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 7, nowhere)), nav_answer(&t, 7, nowhere));
    String keyword = str("{\"label\":\"push_context\",\"kind\":14}");
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 8, keyword)), nav_answer(&t, 8, keyword));

    // An item resolved before: the client's documentation gives way to the
    // comment's, once, after data. And an offset no name can be at, so
    // large that the name's end would overflow, or negative: as it is.
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 9, documented)), nav_answer(&t, 9, documented));
    const s64 offsets[] = {INT64_MAX, INT64_MAX - 2, -1};
    for (s64 i = 0; i < 3; i++) {
        greet.at = offsets[i];
        String nameless = comp_item_json(&t, greet);
        CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 10 + i, nameless)), nav_answer(&t, 10 + i, nameless));
    }
    checks_end(&t);
}

TEST(lsp_completion_resolve_moved) {
    // Completion in main.rig lists greet, its data its place in world.rig's
    // text then, 15. Then a line is typed above it, as typing on moves a
    // declaration below the place in the place's own file, while the
    // client filters the list it has and resolves its items later: greet
    // is at 23 now, and no program knows a declaration at 15. world.rig's
    // only greet, still there, is the item's: its comment. Then a greet
    // with no comment is typed above it, and checked: which of the two the
    // item is can't be told, so it comes back as it is.
    Checks_Test t;
    checks_begin(&t, "lsp_completion_resolve_moved", "index");
    programs_write(&t.arena, t.folder, "main.rig", COMP_GREET_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", COMP_GREET_WORLD);
    checks_write_index(&t, "main", comp_greet_index(&t, COMP_GREET_WORLD, false));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.world, COMP_GREET_WORLD), lsp_milliseconds());
    Lsp_Completion_Item greet = comp_item(&t, "greet", LSP_ITEM_FUNCTION, "greet :: ()", "1greet", 1, 13, 15, t.world, 15);
    CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 1, 15)), nav_answer(&t, 3, comp_list(&t, false, &greet, 1)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 2, 0, 0, 0, 0, "x :: 1;\n"), lsp_milliseconds());
    String item = comp_item_json(&t, greet);
    String documented = string_printf(&t.arena, STR_FMT ",\"documentation\":{\"kind\":\"plaintext\",\"value\":"
                                                        "\"Says hello.\"}}",
                                      STR_ARG(string_slice(item, 0, item.count - 1)));
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 4, item)), nav_answer(&t, 4, documented));
    // Its name typed on, greets: no greet is there, so the comment above
    // greets isn't the item's. Taken out again, it is.
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 3, 2, 5, 2, 5, "s"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 5, item)), nav_answer(&t, 5, item));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 4, 2, 5, 2, 6, ""), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 6, item)), nav_answer(&t, 6, documented));

    const char *twice = "x :: 1;\ngreet :: () {}\n// Says hello.\ngreet :: () {}\n";
    String index = string_printf(
        &t.arena,
        "{\"files\":[" STR_FMT "," STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[]}],"
        "\"declarations\":[{\"name\":\"greet\",\"kind\":\"procedure\",\"file\":1,\"at\":8,\"range\":[8,22],"
        "\"visibility\":\"module\",\"display\":\"greet :: ()\"},"
        "{\"name\":\"greet\",\"kind\":\"procedure\",\"file\":1,\"at\":38,\"range\":[38,52],"
        "\"visibility\":\"module\",\"display\":\"greet :: ()\",\"comment\":[23,37]}]}",
        STR_ARG(comp_index_file(&t.arena, t.main, COMP_GREET_MAIN, true, 0)),
        STR_ARG(comp_index_file(&t.arena, t.world, twice, true, 0)));
    checks_write_index(&t, "main", index);
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 5, 1, 0, 1, 0, "greet :: () {}\n"), lsp_milliseconds());
    programs_post(t.server, checks_save(&t.arena, t.world));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 7, item)), nav_answer(&t, 7, item));
    checks_end(&t);
}

// w.rig with a comment above its top-level zebra, at 8, and f, whose body,
// [28, 47), declares another zebra, at 34, visible from 45.
static const char *const COMP_ZEBRAS = "// Top.\nzebra :: 1;\nf :: () {\n    zebra := 2;\n}\n";

// A program's index of `main` (with `main_text`) and w.rig, at `w_path`,
// read with the text `w_read`: the top-level zebra when `top`, f, and f's
// zebra when `local`.
static String comp_zebras_index(Checks_Test *t, String main, const char *main_text, String w_path,
                                const char *w_read, bool top, bool local) {
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[%s{\"name\":\"f\",\"kind\":"
                         "\"procedure\",\"file\":1,\"at\":20,\"range\":[20,47],\"visibility\":\"module\","
                         "\"display\":\"f :: ()\"}%s],\"scopes\":[{\"file\":1,\"range\":[28,47],\"parent\":-1,"
                         "\"names\":[%s]}]}",
                         STR_ARG(checks_index_file(&t->arena, main, main_text)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_read)),
                         top ? "{\"name\":\"zebra\",\"kind\":\"constant\",\"file\":1,\"at\":8,\"range\":[8,18],"
                               "\"visibility\":\"module\",\"display\":\"zebra :: 1\",\"comment\":[0,7]},"
                             : "",
                         local ? ",{\"name\":\"zebra\",\"kind\":\"local\",\"file\":1,\"at\":34,\"range\":[34,44],"
                                 "\"scope\":0,\"display\":\"zebra: int\",\"inferred\":\"int\"}"
                               : "",
                         local ? (top ? "[2,45]" : "[1,45]") : "");
}

TEST(lsp_completion_resolve_in_two_programs) {
    // a.rig and b.rig both load w.rig. a's check knows its top-level zebra
    // alone, b's f's zebra too. An item for f's zebra, at its place: b
    // knows it there, though a comes first and knows a zebra by its name
    // alone, the top-level one: f's has no comment, so the item comes back
    // as it is. An item for a zebra at a place no program knows one at, as
    // once typing has moved it: b has two, so which it is can't be told, as
    // it is. Once b's check knows the top-level zebra alone too, both have
    // that one, the item's: its comment. Once b's knows f's alone, each
    // program's zebra is another: as it is. Once a's index read another
    // text of w.rig, stale, its two zebras say nothing, and b's one, the
    // top-level zebra again, is the item's: its comment.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_completion_resolve_in_two_programs", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", COMP_ZEBRAS);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    CHECK_EQ(nav_offset(COMP_ZEBRAS, 1, 0), 8);
    CHECK_EQ(nav_offset(COMP_ZEBRAS, 2, 8), 28);
    CHECK_EQ(nav_offset(COMP_ZEBRAS, 3, 4), 34);
    CHECK_EQ(nav_offset(COMP_ZEBRAS, 4, 1), 47);
    checks_write_index(&t, "a", comp_zebras_index(&t, a_path, loads, w_path, COMP_ZEBRAS, true, false));
    checks_write_index(&t, "b", comp_zebras_index(&t, b_path, loads, w_path, COMP_ZEBRAS, true, true));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    Lsp_Completion_Item local = comp_item(&t, "zebra", LSP_ITEM_VARIABLE, "zebra: int", "0zebra", 3, 4, 9, w_path, 34);
    String local_item = comp_item_json(&t, local);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 3, local_item)), nav_answer(&t, 3, local_item));
    Lsp_Completion_Item moved = comp_item(&t, "zebra", LSP_ITEM_CONSTANT, "zebra :: 1", "1zebra", 3, 4, 9, w_path, 3);
    String item = comp_item_json(&t, moved);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 4, item)), nav_answer(&t, 4, item));

    checks_write_index(&t, "b", comp_zebras_index(&t, b_path, loads, w_path, COMP_ZEBRAS, true, false));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    String documented = string_printf(&t.arena, STR_FMT ",\"documentation\":{\"kind\":\"plaintext\",\"value\":"
                                                        "\"Top.\"}}",
                                      STR_ARG(string_slice(item, 0, item.count - 1)));
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 5, item)), nav_answer(&t, 5, documented));

    checks_write_index(&t, "b", comp_zebras_index(&t, b_path, loads, w_path, COMP_ZEBRAS, false, true));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 6, item)), nav_answer(&t, 6, item));

    checks_write_index(&t, "a", comp_zebras_index(&t, a_path, loads, w_path, "zebra :: 1;\n", true, true));
    checks_write_index(&t, "b", comp_zebras_index(&t, b_path, loads, w_path, COMP_ZEBRAS, true, false));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 7);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 7, item)), nav_answer(&t, 7, documented));
    checks_end(&t);
}

TEST(lsp_completion_resolve_params) {
    // Resolve's params must be an item, an object; completion's need a
    // place, as every request about a place does. On a document that is no
    // file, completion has no answer.
    Checks_Test t;
    checks_begin(&t, "lsp_completion_resolve_params", "index");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 3, str("5"))),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32602,\"message\":\"completionItem/resolve's params "
              "must be a completion item\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"completionItem/resolve\"}")),
              "{\"jsonrpc\":\"2.0\",\"id\":4,\"error\":{\"code\":-32602,\"message\":\"completionItem/resolve's params "
              "must be a completion item\"}}\n");
    String no_position = string_printf(&t.arena,
                                       "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"textDocument/completion\",\"params\":"
                                       "{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                                       STR_ARG(lsp_uri_from_path(&t.arena, t.main)));
    CHECK_STR(nav_ask(&t, no_position),
              "{\"jsonrpc\":\"2.0\",\"id\":5,\"error\":{\"code\":-32602,\"message\":\"textDocument/completion's params "
              "need a textDocument with a uri and a position\"}}\n");
    String untitled = str("{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"textDocument/completion\",\"params\":"
                          "{\"textDocument\":{\"uri\":\"untitled:x\"},\"position\":{\"line\":0,\"character\":0}}}");
    CHECK_STR(nav_ask(&t, untitled), nav_answer(&t, 6, str("null")));
    checks_end(&t);
}

TEST(lsp_completion_plaintext) {
    // A client that takes plain text first, Markdown after, has a
    // declaration's comment as plain text.
    Checks_Test t;
    checks_begin(&t, "lsp_completion_plaintext", "index");
    programs_write(&t.arena, t.folder, "main.rig", COMP_GREET_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", COMP_GREET_WORLD);
    checks_write_index(&t, "main", comp_greet_index(&t, COMP_GREET_WORLD, false));
    programs_post(t.server, string_printf(&t.arena,
                                          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                          "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":"
                                          "{\"textDocument\":{\"completion\":{\"completionItem\":"
                                          "{\"documentationFormat\":[\"plaintext\",\"markdown\"]}}}}}}",
                                          STR_ARG(t.uri)));
    programs_post(t.server, str(PROGRAMS_INITIALIZED));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    String item = comp_item_json(
        &t, comp_item(&t, "greet", LSP_ITEM_FUNCTION, "greet :: ()", "1greet", 1, 13, 15, t.world, 15));
    CHECK_STR(nav_ask(&t, comp_resolve(&t.arena, 3, item)),
              nav_answer(&t, 3, string_printf(&t.arena, STR_FMT ",\"documentation\":{\"kind\":\"plaintext\","
                                                        "\"value\":\"Says hello.\"}}",
                                              STR_ARG(string_slice(item, 0, item.count - 1)))));
    checks_end(&t);
}

// ---------------------------------------------------------------------------
// Signature help

// Checks that lsp_signature_parameters splits `label` into the `count`
// parameters `expected`, each one's span its text in the label.
static void check_parameters(const char *label, const char *const *expected, s64 count) {
    Array<Lsp_Span> spans = {};
    lsp_signature_parameters(str(label), &spans);
    CHECK_EQ(spans.count, count);
    for (s64 i = 0; i < spans.count && i < count; i++) {
        CHECK_STR(string_slice(str(label), spans[i].start, spans[i].end - spans[i].start), expected[i]);
    }
    array_free(&spans);
}

TEST(lsp_signature_parameters_split) {
    // A procedure's parameters are the list after its `::`, a procedure
    // value's the list its type starts with, after its `: `; split at the
    // commas of the list's own depth outside strings, each trimmed, a
    // using's, a default's and a $T's as written.
    const char *steer = "steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship";
    Array<Lsp_Span> spans = {};
    lsp_signature_parameters(str(steer), &spans);
    CHECK_EQ(spans.count, 3);
    const s64 ends[][2] = {{10, 24}, {26, 36}, {38, 52}};
    for (s64 i = 0; i < spans.count && i < 3; i++) {
        CHECK_EQ(spans[i].start, ends[i][0]);
        CHECK_EQ(spans[i].end, ends[i][1]);
    }
    array_free(&spans);
    const char *printf_parameters[] = {"format: *u8", ".."};
    check_parameters("printf :: (format: *u8, ..) -> s32 #foreign libc", printf_parameters, 2);
    const char *apply[] = {"f: (int) -> int", "n: int"};
    check_parameters("apply :: (f: (int) -> int, n: int) -> int", apply, 2);
    const char *log[] = {"s: string = \"a, (b\"", "n: int"};
    check_parameters("log :: (s: string = \"a, (b\", n: int)", log, 2);
    const char *escaped[] = {"s: string = \"\\\", (\"", "n: int"};
    check_parameters("log :: (s: string = \"\\\", (\", n: int)", escaped, 2);
    const char *make[] = {"$T: Type", "n: int"};
    check_parameters("make :: ($T: Type, n: int) -> int", make, 2);
    const char *pair[] = {"a: [2]int = .[1, 2]", "v: Vec2 = .{x = 1, y = 2}"};
    check_parameters("pair :: (a: [2]int = .[1, 2], v: Vec2 = .{x = 1, y = 2})", pair, 2);
    const char *op[] = {"int", "int"};
    check_parameters("op: (int, int) -> int", op, 2);
    // No parameters: an empty list, a value of no procedure type, a name
    // alone (a procedure's display the parser couldn't read).
    check_parameters("main :: ()", nullptr, 0);
    check_parameters("count: int", nullptr, 0);
    check_parameters("broken", nullptr, 0);
    // A list cut short ends at the label's end.
    const char *cut[] = {"a: int", "b"};
    check_parameters("f :: (a: int, b", cut, 2);
}

TEST(lsp_active_parameters) {
    // The argument's own parameter, up to a ..T one's, or a C variadic's
    // `..`, which take every argument from theirs on; past the last of a
    // procedure with neither, the argument's index as it is, no parameter.
    struct Case {
        const char *label;
        s32 argument, active;
    };
    const Case cases[] = {
        {"sum :: (first: int, rest: ..int)", 0, 0},
        {"sum :: (first: int, rest: ..int)", 1, 1},
        {"sum :: (first: int, rest: ..int)", 5, 1},
        {"steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship", 1, 1},
        {"steer :: (using s: *Ship, mode: Mode, steps: int = 2) -> *Ship", 3, 3},
        {"printf :: (format: *u8, ..) -> s32 #foreign libc", 4, 1},
        {"f: (int, ..int) -> int", 3, 1},
        {"g :: (f: (a: ..int) -> int, n: int)", 1, 1},
        {"main :: ()", 0, 0},
    };
    for (const Case &c : cases) {
        Array<Lsp_Span> spans = {};
        lsp_signature_parameters(str(c.label), &spans);
        CHECK_EQ(lsp_active_parameter(str(c.label), spans, c.argument), c.active);
        array_free(&spans);
    }
}

TEST(lsp_signature_help_written) {
    // The SignatureHelp: one signature, its documentation only with a
    // comment, Markdown or plain; its parameters as offsets into the label,
    // in the agreed units, or as their texts.
    Arena a = arena_make();
    String label = str("f :: (s: string = \"\xc3\xa9\", n: int)");
    Array<Lsp_Span> spans = {};
    lsp_signature_parameters(label, &spans);
    Json_Writer w = {};
    lsp_write_signature_help(&w, label, str("Says f."), true, spans, true, LSP_UTF16, 1);
    CHECK_STR(json_take(&a, &w),
              "{\"signatures\":[{\"label\":\"f :: (s: string = \\\"\xc3\xa9\\\", n: int)\",\"documentation\":"
              "{\"kind\":\"markdown\",\"value\":\"Says f.\"},\"parameters\":[{\"label\":[6,21]},{\"label\":[23,29]}]}],"
              "\"activeSignature\":0,\"activeParameter\":1}");
    lsp_write_signature_help(&w, label, {}, false, spans, true, LSP_UTF8, 0);
    CHECK_STR(json_take(&a, &w),
              "{\"signatures\":[{\"label\":\"f :: (s: string = \\\"\xc3\xa9\\\", n: int)\",\"parameters\":"
              "[{\"label\":[6,22]},{\"label\":[24,30]}]}],\"activeSignature\":0,\"activeParameter\":0}");
    lsp_write_signature_help(&w, label, str("Says f."), false, spans, false, LSP_UTF16, 2);
    CHECK_STR(json_take(&a, &w),
              "{\"signatures\":[{\"label\":\"f :: (s: string = \\\"\xc3\xa9\\\", n: int)\",\"documentation\":"
              "{\"kind\":\"plaintext\",\"value\":\"Says f.\"},\"parameters\":[{\"label\":\"s: string = \\\"\xc3\xa9\\\"\"},"
              "{\"label\":\"n: int\"}]}],\"activeSignature\":0,\"activeParameter\":2}");
    // A character past U+FFFF is two UTF-16 units, four UTF-8 ones.
    String wide = str("f :: (s: string = \"\xf0\x9f\x9a\x80\", n: int)");
    lsp_signature_parameters(wide, &spans);
    lsp_write_signature_help(&w, wide, {}, false, spans, true, LSP_UTF16, 0);
    CHECK(contains(json_take(&a, &w), "\"parameters\":[{\"label\":[6,22]},{\"label\":[24,30]}]"));
    array_free(&spans);
    arena_free(&a);
}

// A request textDocument/signatureHelp, `id`, at the editor's (line,
// character) of the file at `path`.
static String sig_request(Arena *a, s64 id, String path, s64 line, s64 character) {
    return nav_request(a, id, "signatureHelp", path, line, character);
}

// Posts initialize, with the client's `capabilities` (JSON) and check
// `check`, and initialized.
static void sig_initialize(Checks_Test *t, const char *capabilities, const char *check) {
    programs_post(t->server, string_printf(&t->arena,
                                           "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                           "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":%s,"
                                           "\"initializationOptions\":{\"checkDelay\":10,\"check\":\"%s\"}}}",
                                           STR_ARG(t->uri), capabilities, check));
    programs_post(t->server, str(PROGRAMS_INITIALIZED));
}

// A SignatureHelp of `label` (its parameters' texts, as a client with no
// label offsets gets them), `documentation` plain text or none, as a
// result.
static String sig_help(Checks_Test *t, const char *label, const char *documentation, s32 active) {
    Array<Lsp_Span> spans = {};
    lsp_signature_parameters(str(label), &spans);
    Json_Writer w = {};
    lsp_write_signature_help(&w, str(label), str(documentation), false, spans, false, LSP_UTF16, active);
    array_free(&spans);
    return json_take(&t->arena, &w);
}

TEST(lsp_signature_help_typed_since) {
    // main.rig opened, a call of greet typed on a new line in main's body
    // since the check (onSave: never checked): no call of the index is
    // there, and greet's name, among the names visible where the line was
    // typed, says which procedure, with its comment. Once its `)` is typed,
    // the cursor after it is in no call.
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_typed_since", "index");
    programs_write(&t.arena, t.folder, "main.rig", COMP_GREET_MAIN);
    programs_write(&t.arena, t.folder, "world.rig", COMP_GREET_WORLD);
    checks_write_index(&t, "main", comp_greet_index(&t, COMP_GREET_WORLD, false));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, COMP_GREET_MAIN), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 1, 12, 1, 12, "\n    greet("), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 3, t.main, 2, 10)),
              nav_answer(&t, 3, sig_help(&t, "greet :: ()", "Says hello.", 0)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 3, 2, 10, 2, 10, ");"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 4, t.main, 2, 11)), nav_answer(&t, 4, str("null")));
    // gr, retyped as an unknown name and called: no procedure, null.
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 4, 2, 12, 2, 12, " gr("), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 5, t.main, 2, 16)), nav_answer(&t, 5, str("null")));
    checks_end(&t);
}

TEST(lsp_signature_help_module) {
    // J names the module shapes (its string at 13 targets file 1): in
    // `J.f(1, `, f is J's exported f, with no comment, at its second
    // argument; a call of no chain's, `(J.f)(`, has no callee to name.
    const char *main_text = "J :: #import \"shapes\";\nmain :: () { J.f(1, }\ng :: () { (J.f)( }\n";
    const char *shapes_text = "f :: (n: int, m: int) {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_module", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "lib/shapes/module.rig", shapes_text);
    String shapes_path = programs_path(&t.arena, t.folder, "lib/shapes/module.rig");
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]},{\"name\":\"shapes\",\"file\":1,\"imports\":[]}],"
                                     "\"declarations\":["
                                     "{\"name\":\"J\",\"kind\":\"module\",\"file\":0,\"at\":0,\"range\":[0,21],"
                                     "\"visibility\":\"file\",\"display\":\"J :: #import \\\"shapes\\\"\"},"
                                     "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,24],"
                                     "\"visibility\":\"export\",\"display\":\"f :: (n: int, m: int)\"}],"
                                     "\"strings\":[[0,13,8,1]]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)),
                                     STR_ARG(comp_index_file(&t.arena, shapes_path, shapes_text, false, 1))));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 3, t.main, 1, 20)),
              nav_answer(&t, 3, sig_help(&t, "f :: (n: int, m: int)", "", 1)));
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 4, t.main, 2, 16)), nav_answer(&t, 4, str("null")));
    checks_end(&t);
}

// main.rig's text for lsp_signature_help_encodings: f, whose default holds
// an é, two bytes in UTF-8 and one unit in UTF-16, and a call of it in
// main's body at (1,15), just past its `(`.
static const char *const SIG_ENCODED = "f :: (s: string = \"\xc3\xa9\", n: int) {}\nmain :: () { f( }\n";

// Asks for the signature in SIG_ENCODED's call of a server whose client has
// `capabilities`: what it answers, as a result, in `a`.
static String sig_encoded(Arena *a, const char *name, const char *capabilities) {
    Checks_Test t;
    checks_begin(&t, name, "index");
    programs_write(&t.arena, t.folder, "main.rig", SIG_ENCODED);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]}],\"declarations\":["
                                     "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":0,\"range\":[0,34],"
                                     "\"visibility\":\"module\",\"display\":\"f :: (s: string = \\\"\xc3\xa9\\\", "
                                     "n: int)\"},"
                                     "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":35,"
                                     "\"range\":[35,52],\"visibility\":\"module\",\"display\":\"main :: ()\"}]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, SIG_ENCODED, true, 0))));
    sig_initialize(&t, capabilities, "onSave");
    programs_run(t.server);
    const char *answer = nav_ask(&t, sig_request(&t.arena, 3, t.main, 1, 15));
    String head = str("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":");
    String result = {};
    if (starts_with(answer, string_cstr(&t.arena, head))) {
        result = string_slice(str(answer), head.count, (s64)strlen(answer) - head.count - 2);  // its } and \n
    }
    // Copied out of the test's arena, which checks_end frees.
    String copy = string_copy(a, result);
    checks_end(&t);
    return copy;
}

TEST(lsp_signature_help_encodings) {
    // The parameters' offsets into the label, in the units agreed: UTF-16's
    // by default, where é is one; UTF-8's when the client offers them, where
    // it is two. A client with no label offsets gets the texts.
    const char *offsets = "{\"textDocument\":{\"signatureHelp\":{\"signatureInformation\":{\"parameterInformation\":"
                          "{\"labelOffsetSupport\":true}}}}}";
    const char *utf8 = "{\"general\":{\"positionEncodings\":[\"utf-8\"]},\"textDocument\":{\"signatureHelp\":"
                       "{\"signatureInformation\":{\"parameterInformation\":{\"labelOffsetSupport\":true}}}}}";
    const char *label = "\"label\":\"f :: (s: string = \\\"\xc3\xa9\\\", n: int)\"";
    Arena a = arena_make();
    String expected = string_printf(&a,
                                    "{\"signatures\":[{%s,\"parameters\":[{\"label\":[6,21]},{\"label\":[23,29]}]}],"
                                    "\"activeSignature\":0,\"activeParameter\":0}",
                                    label);
    CHECK_STR(sig_encoded(&a, "lsp_signature_help_utf16", offsets), string_cstr(&a, expected));
    expected = string_printf(&a,
                             "{\"signatures\":[{%s,\"parameters\":[{\"label\":[6,22]},{\"label\":[24,30]}]}],"
                             "\"activeSignature\":0,\"activeParameter\":0}",
                             label);
    CHECK_STR(sig_encoded(&a, "lsp_signature_help_utf8", utf8), string_cstr(&a, expected));
    expected = string_printf(&a,
                             "{\"signatures\":[{%s,\"parameters\":[{\"label\":\"s: string = \\\"\xc3\xa9\\\"\"},"
                             "{\"label\":\"n: int\"}]}],\"activeSignature\":0,\"activeParameter\":0}",
                             label);
    CHECK_STR(sig_encoded(&a, "lsp_signature_help_texts", "{}"), string_cstr(&a, expected));
    arena_free(&a);
}

TEST(lsp_completion_encodings) {
    // An item's range, the word it replaces, in the units agreed: UTF-16's
    // by default, where é is one, so sh, after it, is at characters 14 to
    // 16; UTF-8's when the client offers them, where é is two, at 15 to 17.
    const char *main_text = "main :: () {\n    s := \"\xc3\xa9\"; sh\n}\n";
    const char *capabilities[] = {"{}", "{\"general\":{\"positionEncodings\":[\"utf-8\"]}}"};
    for (s64 i = 0; i < 2; i++) {
        Checks_Test t;
        checks_begin(&t, "lsp_completion_encodings", "index");
        programs_write(&t.arena, t.folder, "main.rig", main_text);
        CHECK_EQ(nav_offset(main_text, 2, 1), 32);  // main's '}' ends there
        checks_write_index(&t, "main",
                           string_printf(&t.arena,
                                         "{\"files\":[" STR_FMT "],\"declarations\":[{\"name\":\"main\",\"kind\":"
                                         "\"procedure\",\"file\":0,\"at\":0,\"range\":[0,32],\"visibility\":"
                                         "\"module\",\"display\":\"main :: ()\"}]}",
                                         STR_ARG(checks_index_file(&t.arena, t.main, main_text))));
        sig_initialize(&t, capabilities[i], "onSave");
        programs_run(t.server);
        Lsp_Completion_Item push =
            comp_item(&t, "push_context", LSP_ITEM_KEYWORD, "", "5push_context", 1, 14 + i, 16 + i);
        CHECK_STR(nav_ask(&t, comp_request(&t.arena, 3, t.main, 1, 16 + i)),
                  nav_answer(&t, 3, comp_list(&t, false, &push, 1)));
        checks_end(&t);
    }
}

TEST(lsp_signature_help_value) {
    // A field of a procedure type, op, called through a local of its
    // struct, `s.op(`: the field's display is the label, its type's list
    // the parameters. A field of no procedure type, n, has no signature.
    const char *main_text = "S :: struct { op: (int) -> int; n: int; }\nmain :: () {\n    s: S;\n    s.op(\n"
                            "    s.n(\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_value", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    auto at = [&](s32 line, s32 col) { return (long long)nav_offset(main_text, line, col); };
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]}],\"declarations\":["
                                     "{\"name\":\"S\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,41],"
                                     "\"visibility\":\"module\",\"display\":\"S :: struct { op: (int) -> int; "
                                     "n: int; }\",\"members\":[1,2]},"
                                     "{\"name\":\"op\",\"kind\":\"field\",\"file\":0,\"at\":14,\"range\":[14,30],"
                                     "\"display\":\"op: (int) -> int\"},"
                                     "{\"name\":\"n\",\"kind\":\"field\",\"file\":0,\"at\":32,\"range\":[32,38],"
                                     "\"display\":\"n: int\"},"
                                     "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,"
                                     "\"range\":[%lld,%lld],\"visibility\":\"module\",\"display\":\"main :: ()\"},"
                                     "{\"name\":\"s\",\"kind\":\"local\",\"file\":0,\"at\":%lld,\"range\":[%lld,%lld],"
                                     "\"scope\":0,\"display\":\"s: S\",\"type_declaration\":0}],"
                                     "\"scopes\":[{\"file\":0,\"range\":[%lld,%lld],\"parent\":-1,"
                                     "\"names\":[[4,%lld]]}]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)), at(1, 0),
                                     at(1, 0), at(5, 1), at(2, 4), at(2, 4), at(2, 8), at(1, 11), at(5, 1), at(2, 9)));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 3, t.main, 3, 9)),
              nav_answer(&t, 3, sig_help(&t, "op: (int) -> int", "", 0)));
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 4, t.main, 4, 8)), nav_answer(&t, 4, str("null")));
    checks_end(&t);
}

TEST(lsp_signature_help_params) {
    // Its params need a place, as every request about a place does; with
    // no index, no program answers: no call to show.
    const char *main_text = "main :: () { f(\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_params", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    checks_initialize(&t, "");
    programs_run(t.server);
    String no_position = string_printf(&t.arena,
                                       "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"textDocument/signatureHelp\","
                                       "\"params\":{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                                       STR_ARG(lsp_uri_from_path(&t.arena, t.main)));
    CHECK_STR(nav_ask(&t, no_position),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32602,\"message\":\"textDocument/signatureHelp's "
              "params need a textDocument with a uri and a position\"}}\n");
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 4, t.main, 0, 15)), nav_answer(&t, 4, str("null")));
    checks_end(&t);
}

TEST(lsp_signature_help_inside) {
    // Calls of f in main's body, each cut short. After `f(1, `, f at its
    // second argument; in a string or a comment that is an argument of f,
    // and in a literal's block that is one, there is no call to show.
    const char *main_text =
        "f :: (n: int, s: string) {}\nmain :: () {\n    f(1, \n    f(1, \"a, \n    f(1, // c\n    f(.{a, \n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_inside", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    long long main_at = (long long)nav_offset(main_text, 1, 0), end = (long long)strlen(main_text) - 1;
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]}],\"declarations\":["
                                     "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":0,\"range\":[0,27],"
                                     "\"visibility\":\"module\",\"display\":\"f :: (n: int, s: string)\"},"
                                     "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,"
                                     "\"range\":[%lld,%lld],\"visibility\":\"module\",\"display\":\"main :: ()\"}]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)), main_at,
                                     main_at, end));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 3, t.main, 2, 9)),
              nav_answer(&t, 3, sig_help(&t, "f :: (n: int, s: string)", "", 1)));
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 4, t.main, 3, 13)), nav_answer(&t, 4, str("null")));
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 5, t.main, 4, 13)), nav_answer(&t, 5, str("null")));
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 6, t.main, 5, 11)), nav_answer(&t, 6, str("null")));
    checks_end(&t);
}

TEST(lsp_signature_help_calls) {
    // The check's calls at the `(` of g's two calls name f (as no check
    // would: so that it tells which answers). Untouched, the call answers;
    // with its callee's name retyped, g's name does. A line edited above a
    // call moves it, untouched: its call answers at its new place.
    const char *main_text = "f :: (a: int, b: int) {}\ng :: (n: int) {}\nmain :: () {\n    g(1, 2);\n    g(3, 4);\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_calls", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    auto at = [&](s32 line, s32 col) { return (long long)nav_offset(main_text, line, col); };
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]}],\"declarations\":["
                                     "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":0,\"range\":[0,24],"
                                     "\"visibility\":\"module\",\"display\":\"f :: (a: int, b: int)\"},"
                                     "{\"name\":\"g\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,"
                                     "\"range\":[%lld,%lld],\"visibility\":\"module\",\"display\":\"g :: (n: int)\"},"
                                     "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,"
                                     "\"range\":[%lld,%lld],\"visibility\":\"module\",\"display\":\"main :: ()\"}],"
                                     "\"calls\":[[0,%lld,%lld,0,[]],[0,%lld,%lld,0,[]]]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)), at(1, 0),
                                     at(1, 0), at(1, 16), at(2, 0), at(2, 0), at(5, 1), at(3, 5), at(3, 11), at(4, 5),
                                     at(4, 11)));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, main_text), lsp_milliseconds());
    String f = sig_help(&t, "f :: (a: int, b: int)", "", 1);
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 3, t.main, 3, 9)), nav_answer(&t, 3, f));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 3, 4, 3, 5, "g"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 4, t.main, 3, 9)),
              nav_answer(&t, 4, sig_help(&t, "g :: (n: int)", "", 1)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 3, 3, 12, 3, 12, " "), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 5, t.main, 4, 9)), nav_answer(&t, 5, f));
    checks_end(&t);
}

TEST(lsp_signature_help_underscores) {
    // __f, a `__` name Preload exports, called by its name typed in full:
    // its signature, though completion leaves such a name out until `__`
    // is typed.
    const char *main_text = "main :: () { __f( }\n";
    const char *preload_text = "__f :: (n: int) {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_signature_help_underscores", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "lib/Preload/module.rig", preload_text);
    String preload = programs_path(&t.arena, t.folder, "lib/Preload/module.rig");
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"modules\":[{\"name\":\"\",\"file\":-1,"
                                     "\"imports\":[]},{\"name\":\"Preload\",\"file\":1,\"imports\":[]}],"
                                     "\"preload\":1,\"declarations\":["
                                     "{\"name\":\"__f\",\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,18],"
                                     "\"visibility\":\"export\",\"display\":\"__f :: (n: int)\"}]}",
                                     STR_ARG(comp_index_file(&t.arena, t.main, main_text, true, 0)),
                                     STR_ARG(comp_index_file(&t.arena, preload, preload_text, false, 1))));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, sig_request(&t.arena, 3, t.main, 0, 17)),
              nav_answer(&t, 3, sig_help(&t, "__f :: (n: int)", "", 0)));
    checks_end(&t);
}

// ---------------------------------------------------------------------------
// Inlay hints

TEST(lsp_inlay_hints_written) {
    // Each hint a Type hint (kind 1), its label the type after ": ", in the
    // array's order; no hints, an empty array.
    Arena a = arena_make();
    Array<Lsp_Inlay_Hint> hints = {};
    array_add(&hints, Lsp_Inlay_Hint{{25, 9}, str("int")});
    array_add(&hints, Lsp_Inlay_Hint{{26, 6}, str("[..]*Ship")});
    Json_Writer w = {};
    lsp_write_inlay_hints(&w, hints);
    CHECK_STR(json_take(&a, &w), "[{\"position\":{\"line\":25,\"character\":9},\"label\":\": int\",\"kind\":1},"
                                 "{\"position\":{\"line\":26,\"character\":6},\"label\":\": [..]*Ship\",\"kind\":1}]");
    hints.count = 0;
    lsp_write_inlay_hints(&w, hints);
    CHECK_STR(json_take(&a, &w), "[]");
    array_free(&hints);
    arena_free(&a);
}

// A request textDocument/inlayHint, `id`, of the editor's range (l1,c1)-
// (l2,c2) of the file at `path`.
static String hint_request(Arena *a, s64 id, String path, s64 l1, s64 c1, s64 l2, s64 c2) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"textDocument/inlayHint\",\"params\":"
                         "{\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"range\":{\"start\":{\"line\":%lld,"
                         "\"character\":%lld},\"end\":{\"line\":%lld,\"character\":%lld}}}}",
                         (long long)id, STR_ARG(lsp_uri_from_path(a, path)), (long long)l1, (long long)c1,
                         (long long)l2, (long long)c2);
}

// The InlayHints hints[0..count), as a result.
static String hint_list(Checks_Test *t, const Lsp_Inlay_Hint *hints, s64 count) {
    Array<Lsp_Inlay_Hint> all = {};
    for (s64 i = 0; i < count; i++) array_add(&all, hints[i]);
    Json_Writer w = {};
    lsp_write_inlay_hints(&w, all);
    array_free(&all);
    return json_take(&t->arena, &w);
}

// w.rig, which two programs load: f's body declares y, in an #if branch,
// at (1,25), then x, at (2,4).
static const char *const HINT_W = "f :: () {\n    #if OS == .WINDOWS { y := 2; }\n    x := 1;\n}\n";

// a.rig and b.rig, which load w.rig: main's body declares m, at (2,4), and
// uses it at (3,9), where w.rig has x: a hint of w.rig's x taken for this
// file would show on that whole name.
static const char *const HINT_LOADS = "#load \"w.rig\";\nmain :: () {\n    m := 1;\n    m += m;\n}\n";

// A program's index of `main` (with HINT_LOADS) and w.rig, at `w_path`, as
// the check read it, `w_text` (HINT_W, or another text, of its length):
// main's local m, of type int, then f, and its locals y, of type `y_type`
// (none when empty, as for a branch the check didn't take), and x, of type
// `x_type`, in their order in w.rig; `unchecked` the JSON of its
// "unchecked" list.
static String hint_w_index(Checks_Test *t, String main, String w_path, const char *w_text, const char *x_type,
                           const char *y_type, const char *unchecked) {
    long long m = (long long)nav_offset(HINT_LOADS, 2, 4);
    long long x = (long long)nav_offset(HINT_W, 2, 4), y = (long long)nav_offset(HINT_W, 1, 25);
    String y_inferred = *y_type ? string_printf(&t->arena, ",\"inferred\":\"%s\"", y_type) : String{};
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"m\",\"kind\":"
                         "\"local\",\"file\":0,\"at\":%lld,\"range\":[%lld,%lld],\"display\":\"m: int\","
                         "\"inferred\":\"int\"},{\"name\":\"f\",\"kind\":"
                         "\"procedure\",\"file\":1,\"at\":0,\"range\":[0,%lld],\"visibility\":\"module\","
                         "\"display\":\"f :: ()\"},{\"name\":\"y\",\"kind\":\"local\",\"file\":1,\"at\":%lld,"
                         "\"range\":[%lld,%lld],\"display\":\"y\"" STR_FMT "},{\"name\":\"x\",\"kind\":\"local\","
                         "\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],\"display\":\"x: %s\",\"inferred\":\"%s\"}],"
                         "\"unchecked\":[%s]}",
                         STR_ARG(checks_index_file(&t->arena, main, HINT_LOADS)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_text)), m, m, m + 7,
                         (long long)strlen(HINT_W) - 1, y, y, y + 7, STR_ARG(y_inferred), x, x, x + 7, x_type, x_type,
                         unchecked);
}

// The folder of a test of a.rig and b.rig, each a program that loads
// w.rig (HINT_LOADS, HINT_W); their paths in *a_path, *b_path, *w_path.
static void hint_w_write(Checks_Test *t, String *a_path, String *b_path, String *w_path) {
    programs_write(&t->arena, t->folder, "a.rig", HINT_LOADS);
    programs_write(&t->arena, t->folder, "b.rig", HINT_LOADS);
    programs_write(&t->arena, t->folder, "w.rig", HINT_W);
    *a_path = path_join(&t->arena, t->folder, str("a.rig"));
    *b_path = path_join(&t->arena, t->folder, str("b.rig"));
    *w_path = path_join(&t->arena, t->folder, str("w.rig"));
}

TEST(lsp_inlay_hints_every_program) {
    // a.rig and b.rig both load w.rig. a's check didn't take the #if
    // branch y is in (an "if" unchecked range around it): it has no type
    // for y, which b's has. x has a type in both, a different one in each
    // (as no check would: so that it tells which answers). Found program
    // by program, a's x, then b's y and x: each place shows once, the
    // first program's that has a type for it, x's a's and y's b's, sorted
    // by place, y's first. a.rig's own m, of the same index, is a.rig's
    // hint alone: none of w.rig's declarations is a.rig's, and m is none
    // of w.rig's.
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_every_program", "index");
    String a_path, b_path, w_path;
    hint_w_write(&t, &a_path, &b_path, &w_path);
    CHECK_EQ(nav_offset(HINT_LOADS, 3, 9), nav_offset(HINT_W, 2, 4));
    String branch = string_printf(&t.arena, "{\"file\":1,\"range\":[%lld,%lld],\"why\":\"if\"}",
                                  (long long)nav_offset(HINT_W, 1, 23), (long long)nav_offset(HINT_W, 1, 34));
    checks_write_index(&t, "a", hint_w_index(&t, a_path, w_path, HINT_W, "int", "", string_cstr(&t.arena, branch)));
    checks_write_index(&t, "b", hint_w_index(&t, b_path, w_path, HINT_W, "s64", "int", ""));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    Lsp_Inlay_Hint both[] = {{{1, 26}, str("int")}, {{2, 5}, str("int")}};
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 3, w_path, 0, 0, 4, 0)), nav_answer(&t, 3, hint_list(&t, both, 2)));
    // A range that holds y's place alone, and one that holds x's.
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 4, w_path, 1, 0, 2, 0)), nav_answer(&t, 4, hint_list(&t, both, 1)));
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 5, w_path, 2, 0, 3, 0)),
              nav_answer(&t, 5, hint_list(&t, both + 1, 1)));
    Lsp_Inlay_Hint m = {{2, 5}, str("int")};
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 6, a_path, 0, 0, 5, 0)), nav_answer(&t, 6, hint_list(&t, &m, 1)));
    checks_end(&t);
}

TEST(lsp_inlay_hints_stale_program) {
    // a's index read another text of w.rig than the disk's, b's the disk's:
    // a, first, is passed over, not the end of the search, and the hints
    // are b's (x's type s64, where a's said u8).
    const char *w_before = "f :: () {\n    #if OS == .WINDOWS { y := 2; }\n    x := 3;\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_stale_program", "index");
    String a_path, b_path, w_path;
    hint_w_write(&t, &a_path, &b_path, &w_path);
    CHECK_EQ((s64)strlen(w_before), (s64)strlen(HINT_W));
    checks_write_index(&t, "a", hint_w_index(&t, a_path, w_path, w_before, "u8", "u8", ""));
    checks_write_index(&t, "b", hint_w_index(&t, b_path, w_path, HINT_W, "s64", "int", ""));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    Lsp_Inlay_Hint b[] = {{{1, 26}, str("int")}, {{2, 5}, str("s64")}};
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 3, w_path, 0, 0, 4, 0)), nav_answer(&t, 3, hint_list(&t, b, 2)));
    checks_end(&t);
}

TEST(lsp_inlay_hints_stale) {
    // The only program's index read another text of main.rig than the
    // disk's: it says nothing of the file now, null. So for a URI that
    // names no file.
    const char *main_text = "main :: () {\n    count := 1;\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_stale", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"declarations\":[{\"name\":\"count\",\"kind\":"
                                     "\"local\",\"file\":0,\"at\":17,\"range\":[17,28],\"display\":\"count: int\","
                                     "\"inferred\":\"int\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, "main :: () {\n    count := 2;\n}\n"))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 3, t.main, 0, 0, 3, 0)), nav_answer(&t, 3, str("null")));
    String untitled = str("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"textDocument/inlayHint\",\"params\":"
                          "{\"textDocument\":{\"uri\":\"untitled:Untitled-1\"},\"range\":{\"start\":{\"line\":0,"
                          "\"character\":0},\"end\":{\"line\":1,\"character\":0}}}}");
    CHECK_STR(nav_ask(&t, untitled), nav_answer(&t, 4, str("null")));
    checks_end(&t);
}

// main.rig, `count := 1;` in its body, opened as the check read it, then
// "x" typed at (1,`col`): count's hint before it, just past its name; none
// after.
static void hint_typed_at(s64 col) {
    const char *main_text = "main :: () {\n    count := 1;\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_name_typed_on", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    CHECK_EQ(nav_offset(main_text, 1, 4), 17);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"declarations\":[{\"name\":\"main\",\"kind\":"
                                     "\"procedure\",\"file\":0,\"at\":0,\"range\":[0,30],\"visibility\":\"module\","
                                     "\"display\":\"main :: ()\"},{\"name\":\"count\",\"kind\":\"local\",\"file\":0,"
                                     "\"at\":17,\"range\":[17,28],\"display\":\"count: int\",\"inferred\":\"int\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, main_text), lsp_milliseconds());
    Lsp_Inlay_Hint count = {{1, 9}, str("int")};
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 3, t.main, 0, 0, 3, 0)), nav_answer(&t, 3, hint_list(&t, &count, 1)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 1, col, 1, col, "x"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 4, t.main, 0, 0, 3, 0)), nav_answer(&t, 4, hint_list(&t, nullptr, 0)));
    checks_end(&t);
}

TEST(lsp_inlay_hints_name_typed_on) {
    // With count made countx or xcount, the name the check saw is gone: no
    // hint, until the next check says what the new name is. countx's "x"
    // is inside the declaration's range, which an edit has touched then;
    // xcount's is just before it, which leaves the range untouched, its
    // name no longer a whole name (lsp_still_there).
    hint_typed_at(9);
    hint_typed_at(4);
}

// main.rig, `q, r := f();` then `n := q;` in its body, opened as the check
// read it, then the editor's range (l1,c1)-(l2,c2) replaced by `text`: q's,
// r's and n's hints before, `after[0..count)` after.
static void hint_multiple_edited(s64 l1, s64 c1, s64 l2, s64 c2, const char *text, const Lsp_Inlay_Hint *after,
                                 s64 count) {
    const char *main_text = "main :: () {\n    q, r := f();\n    n := q;\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_multiple_variables", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    CHECK_EQ(nav_offset(main_text, 1, 4), 17);
    CHECK_EQ(nav_offset(main_text, 2, 4), 34);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"declarations\":[{\"name\":\"q\",\"kind\":\"local\","
                                     "\"file\":0,\"at\":17,\"range\":[17,18],\"scope\":0,\"display\":\"q: int\","
                                     "\"inferred\":\"int\"},{\"name\":\"r\",\"kind\":\"local\",\"file\":0,\"at\":20,"
                                     "\"range\":[20,21],\"scope\":0,\"display\":\"r: int\",\"inferred\":\"int\"},"
                                     "{\"name\":\"n\",\"kind\":\"local\",\"file\":0,\"at\":34,\"range\":[34,41],"
                                     "\"scope\":0,\"display\":\"n: int\",\"inferred\":\"int\"}],\"scopes\":[{\"file\":0,"
                                     "\"range\":[11,43],\"parent\":-1,\"names\":[[0,29],[1,29],[2,41]]}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, main_text), lsp_milliseconds());
    Lsp_Inlay_Hint all[] = {{{1, 5}, str("int")}, {{1, 8}, str("int")}, {{2, 5}, str("int")}};
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 3, t.main, 0, 0, 4, 0)), nav_answer(&t, 3, hint_list(&t, all, 3)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, l1, c1, l2, c2, text), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, hint_request(&t.arena, 4, t.main, 0, 0, 4, 0)),
              nav_answer(&t, 4, hint_list(&t, after, count)));
    checks_end(&t);
}

TEST(lsp_inlay_hints_multiple_variables) {
    // `q, r := f();`'s variables' ranges are their names alone (parser.cpp's
    // parse_multi_var), their scope's "from" the statement's end: the call
    // changed makes their types unknown, so their hints go, as a single
    // declaration's do when its value changes. n's, untouched, stays. n's
    // value changed, past the statement's end, takes n's alone: q's and r's
    // end at their own "from", not at their scope's last name's.
    Lsp_Inlay_Hint n = {{2, 5}, str("int")};
    hint_multiple_edited(1, 12, 1, 13, "g", &n, 1);
    Lsp_Inlay_Hint q_r[] = {{{1, 5}, str("int")}, {{1, 8}, str("int")}};
    hint_multiple_edited(2, 9, 2, 10, "r", q_r, 2);
}

TEST(lsp_inlay_hints_encodings) {
    // A hint's place, and the range's ends, in the units agreed: UTF-16's
    // by default, where é is one, so n's name ends at character 15; UTF-8's
    // when the client offers them, where it is two, at 16. A range that
    // ends just there holds the hint; one a unit shorter doesn't.
    const char *main_text = "main :: () {\n    s := \"\xc3\xa9\"; n := 1;\n}\n";
    const char *capabilities[] = {"{}", "{\"general\":{\"positionEncodings\":[\"utf-8\"]}}"};
    for (s64 i = 0; i < 2; i++) {
        s64 end = 15 + i;
        Checks_Test t;
        checks_begin(&t, "lsp_inlay_hints_encodings", "index");
        programs_write(&t.arena, t.folder, "main.rig", main_text);
        CHECK_EQ(nav_offset(main_text, 1, 15), 28);  // n, past é's two bytes
        checks_write_index(&t, "main",
                           string_printf(&t.arena,
                                         "{\"files\":[" STR_FMT "],\"declarations\":[{\"name\":\"n\",\"kind\":"
                                         "\"local\",\"file\":0,\"at\":28,\"range\":[28,35],\"display\":\"n: int\","
                                         "\"inferred\":\"int\"}]}",
                                         STR_ARG(checks_index_file(&t.arena, t.main, main_text))));
        sig_initialize(&t, capabilities[i], "onSave");
        programs_run(t.server);
        Lsp_Inlay_Hint n = {{1, end}, str("int")};
        CHECK_STR(nav_ask(&t, hint_request(&t.arena, 3, t.main, 0, 0, 1, end)),
                  nav_answer(&t, 3, hint_list(&t, &n, 1)));
        CHECK_STR(nav_ask(&t, hint_request(&t.arena, 4, t.main, 0, 0, 1, end - 1)),
                  nav_answer(&t, 4, hint_list(&t, nullptr, 0)));
        checks_end(&t);
    }
}

// The refresh the server asks of the client after the check whose answer
// is its `n`th, a body's line, as a C string.
static const char *hint_refresh(Checks_Test *t, s64 n) {
    return string_cstr(&t->arena,
                       string_printf(&t->arena,
                                     "{\"jsonrpc\":\"2.0\",\"id\":\"rig/inlayHint/%lld\",\"method\":"
                                     "\"workspace/inlayHint/refresh\"}\n",
                                     (long long)n));
}

TEST(lsp_inlay_hints_refresh_per_answer) {
    // A client that can be asked to show its hints again (refreshSupport)
    // is asked after each answer kept, each request's id its own: the
    // first check's, then a save's.
    const char *refresh = "{\"workspace\":{\"inlayHint\":{\"refreshSupport\":true}}}";
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_refresh_per_answer", "echo");
    sig_initialize(&t, refresh, "onSave");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    String bodies = checks_bodies(&t);
    CHECK(contains(bodies, hint_refresh(&t, 1)));
    CHECK(!contains(bodies, hint_refresh(&t, 2)));
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    bodies = checks_bodies(&t);
    CHECK(contains(bodies, hint_refresh(&t, 2)));
    CHECK(!contains(bodies, hint_refresh(&t, 3)));
    checks_end(&t);

    // A check an edit stops changes nothing: it asks for none. The check
    // the edit asked for, kept, asks once.
    checks_begin(&t, "lsp_inlay_hints_refresh_per_answer", "sleep", "1000");
    sig_initialize(&t, refresh, "onType");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    checks_loop_start(&t);
    checks_wait_for_log(&t, checks_line(&t, "program %s", t.main));
    pause_for(400);
    programs_post(t.server, checks_change(&t.arena, t.main, 2, CHECKS_MAIN_EDITED));
    lsp_post(t.server, {LSP_EVENT_QUIT_WHEN_IDLE, {}, {}, nullptr});
    CHECK(checks_loop_wait(&t, 10000));
    CHECK_EQ(t.status, 0);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) {
        CHECK_EQ(t.seen[0].outcome, CHECK_STOPPED);
        CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);
    }
    bodies = checks_bodies(&t);
    CHECK(contains(bodies, hint_refresh(&t, 1)));
    CHECK(!contains(bodies, hint_refresh(&t, 2)));
    checks_end(&t);

    // A client that can't be asked is never asked.
    checks_begin(&t, "lsp_inlay_hints_refresh_per_answer", "echo");
    sig_initialize(&t, "{}", "onSave");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK(!contains(checks_bodies(&t), "workspace/inlayHint/refresh"));
    checks_end(&t);

    // A check that ends after shutdown asks for none, as it publishes
    // nothing (lsp_diagnostics_none_after_shutdown): after the shutdown's
    // answer, the server asks nothing.
    checks_begin(&t, "lsp_inlay_hints_refresh_per_answer", "index");
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, ""));
    sig_initialize(&t, refresh, "onType");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    CHECK(contains(checks_bodies(&t), hint_refresh(&t, 1)));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_watched(&t.arena, t.main, 2), now);
    lsp_run_checks(t.server, now + 10);  // past the checkDelay pause
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_STR(checks_bodies(&t), "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n");
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(t.server), 0);
    checks_test_free(&t);
}

TEST(lsp_inlay_hints_params) {
    // Its params need a document's range: with none, or one with no end,
    // the error says so.
    Checks_Test t;
    checks_begin(&t, "lsp_inlay_hints_params", "index");
    checks_initialize(&t, "");
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    const char *error = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"error\":{\"code\":-32602,\"message\":\"textDocument/"
                        "inlayHint's params need a textDocument with a uri and a range\"}}\n";
    String no_range = string_printf(&t.arena,
                                    "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"textDocument/inlayHint\",\"params\":"
                                    "{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                                    STR_ARG(uri));
    CHECK_STR(nav_ask(&t, no_range), string_cstr(&t.arena, string_printf(&t.arena, error, 3)));
    String no_end = string_printf(&t.arena,
                                  "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"textDocument/inlayHint\",\"params\":"
                                  "{\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"range\":{\"start\":{\"line\":0,"
                                  "\"character\":0}}}}",
                                  STR_ARG(uri));
    CHECK_STR(nav_ask(&t, no_end), string_cstr(&t.arena, string_printf(&t.arena, error, 4)));
    checks_end(&t);
}
