// test_lsp_completion.cpp: what rig lsp's completion, signature help and
// inlay hints read (src/lsp_completion.h, issue #314), apart from the
// server. The text before the cursor, lexed: whether the cursor is in a
// comment (a nested one too) or a string, the word typed and a directive's
// '#', the tokens' offsets past a byte-order mark, and brackets matched.
// What is completed there, as the lexer sees it: a statement's start, the
// names, the members after a chain's `.` (one on the line before the word
// too, after `.*` and `context`), nothing after `1.`, in a number or in a
// comment, the expected type's members after a bare `.`, and the
// directives. A chain's steps; where a bare `.` takes its type from; the
// call around the cursor and its argument. And Rig's directives, read from
// the spec.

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
    CHECK(e.in_case == (kind == LSP_EXPECT_CASE));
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
    CHECK_EQ(listed.count, 21);
    const s64 count = (s64)(sizeof LSP_DIRECTIVES / sizeof LSP_DIRECTIVES[0]);
    CHECK_EQ(count, 21);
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
