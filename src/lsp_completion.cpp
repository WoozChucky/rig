// lsp_completion.cpp: what rig lsp's completion, signature help and inlay
// hints read (see lsp_completion.h).

#include "lsp_completion.h"

// ---------------------------------------------------------------------------
// The text before the cursor

// Whether `k` is an opening bracket, ( [ {, or a closing one, ) ] }; and
// the opening one a closing one closes.
static bool lsp_opens(Token_Kind k) {
    return k == TOKEN_LPAREN || k == TOKEN_LBRACKET || k == TOKEN_LBRACE;
}

static bool lsp_closes(Token_Kind k) {
    return k == TOKEN_RPAREN || k == TOKEN_RBRACKET || k == TOKEN_RBRACE;
}

static Token_Kind lsp_opener_of(Token_Kind k) {
    if (k == TOKEN_RPAREN) return TOKEN_LPAREN;
    if (k == TOKEN_RBRACKET) return TOKEN_LBRACKET;
    return TOKEN_LBRACE;
}

// Matches each closing bracket of `tokens` with the nearest opening one of
// its kind still open (lsp_before's rule): the stack holds the opening
// ones still open, and those above the one matched are given up, as a `(`
// left open inside a `{ }` is.
static void lsp_match_brackets(Array<Lsp_Token> *tokens) {
    Array<s32> open = {};
    for (s32 i = 0; i < (s32)tokens->count; i++) {
        Token_Kind k = tokens->data[i].kind;
        if (lsp_opens(k)) {
            array_add(&open, i);
        } else if (lsp_closes(k)) {
            s64 at = open.count - 1;
            while (at >= 0 && tokens->data[open.data[at]].kind != lsp_opener_of(k)) at--;
            if (at < 0) continue;
            tokens->data[i].match = open.data[at];
            tokens->data[open.data[at]].match = i;
            open.count = at;
        }
    }
    array_free(&open);
}

// Whether the bytes [from, end) of `text`, white space and comments the
// lexer passed over, end inside a line comment: a `//` with no line break
// after it. A block comment there is closed (an unclosed one is a token,
// the lexer's error), and a `//` inside it starts nothing.
static bool lsp_gap_in_line_comment(String text, s64 from, s64 end) {
    const u8 *s = text.data;
    s64 i = from;
    while (i < end) {
        if (s[i] == '/' && i + 1 < end && s[i + 1] == '/') {
            while (i < end && s[i] != '\n') i++;
            if (i == end) return true;
        } else if (s[i] == '/' && i + 1 < end && s[i + 1] == '*') {
            // Block comments nest, as the lexer reads them.
            s64 depth = 0;
            do {
                if (i + 1 < end && s[i] == '/' && s[i + 1] == '*') {
                    depth++;
                    i += 2;
                } else if (i + 1 < end && s[i] == '*' && s[i + 1] == '/') {
                    depth--;
                    i += 2;
                } else {
                    i++;
                }
            } while (depth > 0 && i < end);
        } else {
            i++;
        }
    }
    return false;
}

// Whether the lexer reported `message` at `pos`: how its TOKEN_ERROR for an
// unterminated string or block comment is told from its other errors.
static bool lsp_lexer_said(const Diagnostics *d, Position pos, const char *message) {
    for (s64 i = 0; i < d->messages.count; i++) {
        const Diagnostic *m = &d->messages.data[i];
        if (m->pos.line == pos.line && m->pos.col == pos.col && string_eq(m->message, str(message))) return true;
    }
    return false;
}

void lsp_before(Arena *a, String text, s64 offset, Lsp_Before *out) {
    *out = {};
    if (offset < 0) offset = 0;
    if (offset > text.count) offset = text.count;
    s64 word_start = offset;
    while (word_start > 0 && lsp_name_byte(text.data[word_start - 1])) word_start--;
    out->word_start = word_start;
    out->number = word_start < offset && text.data[word_start] >= '0' && text.data[word_start] <= '9';
    s64 end = word_start;
    if (word_start > 0 && text.data[word_start - 1] == '#') {
        out->directive = true;
        end = word_start - 1;
    }
    String before = {text.data, end};

    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("completion"), before);
    Array<Token> tokens = lex(&d, file, a);

    // Each token's offset from its line and column, by Rig's lines: line 1
    // starts after a byte-order mark, each later one after a '\n'. The
    // tokens come in order, so the lines are walked once. A token's end is
    // its text's, which lies in `before`.
    s64 line = 1;
    bool mark = before.count >= 3 && before.data[0] == 0xEF && before.data[1] == 0xBB && before.data[2] == 0xBF;
    s64 line_start = mark ? 3 : 0;
    for (s64 i = 0; i < tokens.count; i++) {
        const Token *t = &tokens.data[i];
        if (t->kind == TOKEN_EOF) break;
        while (line < t->pos.line) {
            while (line_start < before.count && before.data[line_start] != '\n') line_start++;
            line_start++;
            line++;
        }
        Lsp_Token lt = {};
        lt.kind = t->kind;
        lt.start = line_start + t->pos.col - 1;
        lt.end = (t->text.data + t->text.count) - before.data;
        lt.match = -1;
        lt.text = string_slice(before, lt.start, lt.end - lt.start);
        array_add(&out->tokens, lt);
    }
    lsp_match_brackets(&out->tokens);

    // What the cursor is in, by the last token and the bytes after it.
    out->inside = LSP_IN_CODE;
    s64 gap = 0;
    if (out->tokens.count > 0) {
        const Lsp_Token *last = &out->tokens.data[out->tokens.count - 1];
        const Token *t = &tokens.data[out->tokens.count - 1];
        gap = last->end;
        if (last->kind == TOKEN_ERROR && lsp_lexer_said(&d, t->pos, "unterminated block comment")) {
            out->inside = LSP_IN_COMMENT;
        } else if (last->kind == TOKEN_ERROR && last->end == end &&
                   lsp_lexer_said(&d, t->pos, "unterminated string literal")) {
            out->inside = LSP_IN_STRING;
        }
    }
    if (out->inside == LSP_IN_CODE && lsp_gap_in_line_comment(before, gap, end)) out->inside = LSP_IN_COMMENT;

    array_free(&tokens);
    diag_free(&d);
}

void lsp_before_free(Lsp_Before *b) {
    array_free(&b->tokens);
}

// ---------------------------------------------------------------------------
// What is completed

// Whether token `i` of b can end a postfix chain: a name, `)`, `]`, the `*`
// of `.*`, or the keyword `context`.
static bool lsp_chain_end(const Lsp_Before *b, s32 i) {
    if (i < 0) return false;
    Token_Kind k = b->tokens.data[i].kind;
    if (k == TOKEN_IDENT || k == TOKEN_RPAREN || k == TOKEN_RBRACKET || k == TOKEN_CONTEXT) return true;
    return k == TOKEN_STAR && i > 0 && b->tokens.data[i - 1].kind == TOKEN_DOT;
}

// Whether token `i` of b is `;`, `{` or `}`, after which a statement or a
// declaration starts; or there is no token, i < 0. A scope directive is
// one too, written alone with no `;` before the next declaration (spec
// 2.14), and so is `else`, followed by a keyword's `if`, an `#if` or a
// block.
static bool lsp_statement_after(const Lsp_Before *b, s32 i) {
    if (i < 0) return true;
    const Lsp_Token *t = &b->tokens.data[i];
    if (t->kind == TOKEN_DIRECTIVE) {
        return string_eq(t->text, str("#scope_module")) || string_eq(t->text, str("#scope_file")) ||
               string_eq(t->text, str("#scope_export"));
    }
    return t->kind == TOKEN_SEMICOLON || t->kind == TOKEN_LBRACE || t->kind == TOKEN_RBRACE ||
           t->kind == TOKEN_ELSE;
}

Lsp_Completion_At lsp_completion_at(const Lsp_Before *b) {
    Lsp_Completion_At at = {LSP_COMPLETE_NOTHING, -1};
    if (b->inside != LSP_IN_CODE || b->number) return at;
    s32 last = (s32)b->tokens.count - 1;
    if (b->directive) {
        at.kind = lsp_statement_after(b, last) ? LSP_COMPLETE_STARTING_DIRECTIVES : LSP_COMPLETE_DIRECTIVES;
        return at;
    }
    if (lsp_statement_after(b, last)) {
        at.kind = LSP_COMPLETE_STATEMENT;
        return at;
    }
    if (b->tokens.data[last].kind == TOKEN_DOT) {
        Token_Kind before = last > 0 ? b->tokens.data[last - 1].kind : TOKEN_EOF;
        // `1.` is the integer 1 and a `.`, as the lexer reads a float with
        // no digit after its point: a number has no members.
        if (before == TOKEN_INT || before == TOKEN_FLOAT) return at;
        at.kind = lsp_chain_end(b, last - 1) ? LSP_COMPLETE_MEMBERS : LSP_COMPLETE_EXPECTED;
        at.dot = last;
        return at;
    }
    at.kind = LSP_COMPLETE_NAMES;
    return at;
}

// ---------------------------------------------------------------------------
// Chains

// lsp_chain, giving also the head's token index in *head.
static bool lsp_chain_from(const Lsp_Before *b, s32 last, Array<Lsp_Step> *steps, s32 *head) {
    steps->count = 0;
    s32 i = last;
    bool done = false;
    while (!done) {
        if (i < 0 || i >= (s32)b->tokens.count) {
            steps->count = 0;
            return false;
        }
        const Lsp_Token *t = &b->tokens.data[i];
        Lsp_Step step = {};
        step.end = t->end;
        bool after_dot = i > 0 && b->tokens.data[i - 1].kind == TOKEN_DOT;
        if (t->kind == TOKEN_IDENT && after_dot) {
            step.kind = LSP_STEP_MEMBER;
            step.name = t->text;
            i -= 2;
        } else if (t->kind == TOKEN_IDENT || t->kind == TOKEN_CONTEXT) {
            step.kind = LSP_STEP_NAME;
            step.name = t->text;
            *head = i;
            done = true;
        } else if ((t->kind == TOKEN_RPAREN || t->kind == TOKEN_RBRACKET) && t->match >= 0) {
            step.kind = t->kind == TOKEN_RPAREN ? LSP_STEP_CALL : LSP_STEP_INDEX;
            i = t->match - 1;
        } else if (t->kind == TOKEN_STAR && after_dot) {
            step.kind = LSP_STEP_DEREF;
            i -= 2;
        } else {
            // Anything else ends no chain: after a step, it stands where its
            // head should be, as the `(` of `(a).b` or the `=` of `= .A.b`.
            steps->count = 0;
            return false;
        }
        array_add(steps, step);
    }
    // Gathered from the last step back: turned around, each from the head.
    s64 start = b->tokens.data[*head].start;
    for (s64 x = 0, y = steps->count - 1; x < y; x++, y--) {
        Lsp_Step swap = steps->data[x];
        steps->data[x] = steps->data[y];
        steps->data[y] = swap;
    }
    for (s64 x = 0; x < steps->count; x++) steps->data[x].start = start;
    return true;
}

bool lsp_chain(const Lsp_Before *b, s32 last, Array<Lsp_Step> *steps) {
    s32 head = -1;
    return lsp_chain_from(b, last, steps, &head);
}

// The head's token index of the chain ending at `last`, or -1 for none.
static s32 lsp_chain_head(const Lsp_Before *b, s32 last) {
    Array<Lsp_Step> steps = {};
    s32 head = -1;
    if (!lsp_chain_from(b, last, &steps, &head)) head = -1;
    array_free(&steps);
    return head;
}

// ---------------------------------------------------------------------------
// Calls and expected types

// The innermost bracket before token `from` that is still open at token
// `end` (from <= end): one with no partner, or a partner at or after `end`.
// A bracket closed before `end` is passed whole, with what it holds. -1
// when there is none. Called again from the bracket it gave, it gives the
// next one out.
static s32 lsp_open_before(const Lsp_Before *b, s32 from, s32 end) {
    for (s32 i = from - 1; i >= 0; i--) {
        const Lsp_Token *t = &b->tokens.data[i];
        if (lsp_closes(t->kind) && t->match >= 0) {
            i = t->match;  // the loop steps on before its partner
        } else if (lsp_opens(t->kind) && (t->match < 0 || t->match >= end)) {
            return i;
        }
    }
    return -1;
}

// The commas at the depth of the `(` at `open` between it and token `end`:
// a closed bracket inside is passed whole, and one open inside ends the
// count, its commas being deeper.
static s32 lsp_commas(const Lsp_Before *b, s32 open, s32 end) {
    s32 commas = 0;
    for (s32 i = open + 1; i < end; i++) {
        const Lsp_Token *t = &b->tokens.data[i];
        if (lsp_opens(t->kind)) {
            if (t->match < 0 || t->match >= end) break;
            i = t->match;
        } else if (t->kind == TOKEN_COMMA) {
            commas++;
        }
    }
    return commas;
}

// lsp_call_at for a cursor just before token `end`.
static bool lsp_call_before(const Lsp_Before *b, s32 end, Lsp_Call_At *out) {
    for (s32 open = lsp_open_before(b, end, end); open >= 0; open = lsp_open_before(b, open, end)) {
        Token_Kind k = b->tokens.data[open].kind;
        if (k == TOKEN_LBRACE) return false;
        if (k == TOKEN_LPAREN && lsp_chain_end(b, open - 1)) {
            // The `(` after a cast's type, `cast(s32) (n % `, is a group's,
            // passed as one after a keyword is.
            const Lsp_Token *p = &b->tokens.data[open - 1];
            if (p->kind == TOKEN_RPAREN && p->match > 0 && b->tokens.data[p->match - 1].kind == TOKEN_CAST) continue;
            // A call of something that is no chain, `(f)(x, `, has no
            // callee to name: the calls around it are no answer either.
            if (lsp_chain_head(b, open - 1) < 0) return false;
            *out = {open - 1, open, lsp_commas(b, open, end)};
            return true;
        }
    }
    return false;
}

bool lsp_call_at(const Lsp_Before *b, Lsp_Call_At *out) {
    return lsp_call_before(b, (s32)b->tokens.count, out);
}

Lsp_Expected lsp_expected_at(const Lsp_Before *b, s32 dot) {
    Lsp_Expected e = {LSP_EXPECT_NONE, -1, -1, false};
    if (dot <= 0 || dot >= (s32)b->tokens.count) return e;
    s32 p = dot - 1;
    Token_Kind k = b->tokens.data[p].kind;
    if (k == TOKEN_EQUAL || k == TOKEN_EQUAL_EQUAL || k == TOKEN_BANG_EQUAL) {
        s32 head = lsp_chain_head(b, p - 1);
        if (head < 0) return e;
        e.last = p - 1;
        if (k != TOKEN_EQUAL) {
            e.kind = LSP_EXPECT_VALUE;
            return e;
        }
        // `=` after `NAME :` and a chain is a written type's; after a chain
        // that starts a statement, an assignment's. Anything else before
        // the chain is neither: a `*`, `]` or `$` is part of a written type
        // that is no name, and a `,` or a literal's `.{` makes the chain a
        // literal's field, which holds no value.
        Token_Kind before = head > 0 ? b->tokens.data[head - 1].kind : TOKEN_EOF;
        bool literal = before == TOKEN_LBRACE && head > 1 && b->tokens.data[head - 2].kind == TOKEN_DOT;
        if (before == TOKEN_COLON) {
            e.kind = LSP_EXPECT_WRITTEN_TYPE;
        } else if ((lsp_statement_after(b, head - 1) && !literal) || before == TOKEN_DEFER) {
            e.kind = LSP_EXPECT_VALUE;
        } else {
            e.last = -1;
        }
        return e;
    }
    if (k == TOKEN_CASE) {
        // The switch: `if [#complete] SUBJECT == {`, its `{` the innermost
        // still open before the `case`.
        s32 brace = lsp_open_before(b, p, p);
        if (brace < 2 || b->tokens.data[brace].kind != TOKEN_LBRACE) return e;
        if (b->tokens.data[brace - 1].kind != TOKEN_EQUAL_EQUAL) return e;
        s32 head = lsp_chain_head(b, brace - 2);
        if (head < 1) return e;
        s32 before = head - 1;
        const Lsp_Token *t = &b->tokens.data[before];
        if (t->kind == TOKEN_DIRECTIVE && string_eq(t->text, str("#complete"))) before--;
        if (before < 0 || b->tokens.data[before].kind != TOKEN_IF) return e;
        e.kind = LSP_EXPECT_CASE;
        e.last = brace - 2;
        e.in_case = true;
        return e;
    }
    if (k == TOKEN_RETURN) {
        e.kind = LSP_EXPECT_RETURN;
        return e;
    }
    if (k == TOKEN_LPAREN || k == TOKEN_COMMA) {
        Lsp_Call_At call = {};
        if (!lsp_call_before(b, dot, &call)) return e;
        e.kind = LSP_EXPECT_ARGUMENT;
        e.last = call.callee_last;
        e.argument = call.argument;
        return e;
    }
    return e;
}

// ---------------------------------------------------------------------------
// Directives

// The compiler has no table of them: the parser knows each where it goes.
// test_lsp_completion.cpp reads spec 2.7's list and checks this one is it.
const char *const LSP_DIRECTIVES[21] = {
    "#foreign", "#no_abc", "#c_call", "#compiler",
    "#load", "#import", "#library", "#system_library",
    "#scope_module", "#scope_file", "#scope_export",
    "#run", "#if", "#caller_location", "#type",
    "#complete", "#through", "#tagged", "#modify", "#symmetric", "#test",
};

bool lsp_starts_a_statement(const char *directive) {
    static const char *const STARTING[] = {
        "#if", "#run", "#load", "#import", "#scope_module", "#scope_file", "#scope_export", "#through",
    };
    for (const char *s : STARTING) {
        if (strcmp(s, directive) == 0) return true;
    }
    return false;
}
