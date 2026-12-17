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
// Then names and types in one index (the index tests' `completion` program,
// with a module and Preload beside it): the names visible in a scope, a
// for's implicit names, the members a using parameter brings, a local
// hiding a top-level name; the top level's tiers, a module's names hidden
// from its importers, the runtime's `__` names, the built-in names; an #if
// branch not taken; declarations' types; chains' types by name and by the
// check's evidence, untouched or not; members of structs through using, of
// arrays and strings, of enums and tagged unions as a `.` after a name and
// a bare `.` list them, of Operating_System and of a module; the procedure
// a callee names; an argument's parameter's type, a ..T one's too; and the
// procedure a place is in.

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
    "{\"file\":0,\"range\":[M(24,8),M(24,39)],\"parent\":2,\"names\":[],\"implicit\":[[\"it\",\"float32\",-1]]},"
    "{\"file\":0,\"range\":[M(25,8),M(25,13)],\"parent\":2,\"names\":[]},"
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
    check_chain_type(x, 21, 4, "Operating_System.MACOS.", nullptr);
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
    CHECK_STR(comp_members(&a, x, {str("Operating_System"), -1, -1, true}, NONE, &m), "WINDOWS,LINUX");
    check_member(m, 0, "Operating_System.WINDOWS", -1, 0, false);
    check_member(m, 1, "Operating_System.LINUX", -1, 1, false);
    CHECK_STR(comp_members(&a, x, {str("Operating_System"), -1, -1, false}, LSP_EXPECT_VALUE, &m),
              "WINDOWS,LINUX");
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
