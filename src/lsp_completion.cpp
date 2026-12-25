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

// Lexes `text` whole with Rig's lexer into *out (cleared first): every token
// but the end of the file, each one's offset made from its Position by
// Rig's lines, brackets matched. The lexer's own tokens and what it
// reported are left in *raw and *d, token i of *out being token i of *raw,
// for lsp_before, which reads them to tell what the cursor is in; the
// caller frees both. Decoded strings are allocated in `a`.
static void lsp_lex(Arena *a, String text, Array<Lsp_Token> *out, Array<Token> *raw, Diagnostics *d) {
    out->count = 0;
    *d = {};
    s32 file = diag_add_file(d, str("lsp"), text);
    *raw = lex(d, file, a);

    // Each token's offset from its line and column, by Rig's lines: line 1
    // starts after a byte-order mark, each later one after a '\n'. The
    // tokens come in order, so the lines are walked once. A token's end is
    // its text's, which lies in `text`.
    s64 line = 1;
    bool mark = text.count >= 3 && text.data[0] == 0xEF && text.data[1] == 0xBB && text.data[2] == 0xBF;
    s64 line_start = mark ? 3 : 0;
    for (s64 i = 0; i < raw->count; i++) {
        const Token *t = &raw->data[i];
        if (t->kind == TOKEN_EOF) break;
        while (line < t->pos.line) {
            while (line_start < text.count && text.data[line_start] != '\n') line_start++;
            line_start++;
            line++;
        }
        Lsp_Token lt = {};
        lt.kind = t->kind;
        lt.start = line_start + t->pos.col - 1;
        lt.end = (t->text.data + t->text.count) - text.data;
        lt.match = -1;
        lt.text = string_slice(text, lt.start, lt.end - lt.start);
        array_add(out, lt);
    }
    lsp_match_brackets(out);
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
    Array<Token> tokens = {};
    lsp_lex(a, before, &out->tokens, &tokens, &d);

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

void lsp_tokens(Arena *a, String text, Array<Lsp_Token> *out) {
    Diagnostics d = {};
    Array<Token> tokens = {};
    lsp_lex(a, text, out, &tokens, &d);
    array_free(&tokens);
    diag_free(&d);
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
// count, its commas being deeper. The comma of `cast,trunc` is no
// argument's.
static s32 lsp_commas(const Lsp_Before *b, s32 open, s32 end) {
    s32 commas = 0;
    for (s32 i = open + 1; i < end; i++) {
        const Lsp_Token *t = &b->tokens.data[i];
        if (lsp_opens(t->kind)) {
            if (t->match < 0 || t->match >= end) break;
            i = t->match;
        } else if (t->kind == TOKEN_COMMA && b->tokens.data[i - 1].kind != TOKEN_CAST) {
            commas++;
        }
    }
    return commas;
}

// Whether the `)` at `rparen` closes a cast's type: `cast(T)`, or
// `cast,trunc(T)`, its modifier a name.
static bool lsp_cast_type_end(const Lsp_Before *b, s32 rparen) {
    const Lsp_Token *p = &b->tokens.data[rparen];
    if (p->kind != TOKEN_RPAREN || p->match < 1) return false;
    const Lsp_Token *t = b->tokens.data;
    if (t[p->match - 1].kind == TOKEN_CAST) return true;
    return p->match >= 3 && t[p->match - 1].kind == TOKEN_IDENT && t[p->match - 2].kind == TOKEN_COMMA &&
           t[p->match - 3].kind == TOKEN_CAST;
}

// lsp_call_at for a cursor just before token `end`.
static bool lsp_call_before(const Lsp_Before *b, s32 end, Lsp_Call_At *out) {
    for (s32 open = lsp_open_before(b, end, end); open >= 0; open = lsp_open_before(b, open, end)) {
        Token_Kind k = b->tokens.data[open].kind;
        if (k == TOKEN_LBRACE) return false;
        if (k == TOKEN_LPAREN && lsp_chain_end(b, open - 1)) {
            // The `(` after a cast's type, `cast(s32) (n % ` or
            // `cast,trunc(s32) (n % `, is a group's, and the one after the
            // modifier of `cast,trunc(` opens the type: each passed as one
            // after a keyword is.
            const Lsp_Token *t = b->tokens.data;
            bool modifier = open >= 3 && t[open - 1].kind == TOKEN_IDENT && t[open - 2].kind == TOKEN_COMMA &&
                            t[open - 3].kind == TOKEN_CAST;
            if (modifier || lsp_cast_type_end(b, open - 1)) continue;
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
    Lsp_Expected e = {LSP_EXPECT_NONE, -1, -1};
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
const char *const LSP_DIRECTIVES[22] = {
    "#foreign", "#no_abc", "#c_call", "#compiler",
    "#load", "#import", "#library", "#system_library", "#system_framework",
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

// ---------------------------------------------------------------------------
// Names and types in one index

// Whether `text` starts with `prefix`.
static bool lsp_has_prefix(String text, const char *prefix) {
    String p = str(prefix);
    return text.count >= p.count && memcmp(text.data, p.data, (size_t)p.count) == 0;
}

// The type a display "NAME: TYPE" says, what follows its first ": "; empty
// for a display with none. Only a global's, a local's, a parameter's or a
// field's display is read so: a constant's "NAME :: VALUE" has a ": " too.
static String lsp_display_type(String display) {
    for (s64 i = 0; i + 1 < display.count; i++) {
        if (display.data[i] == ':' && display.data[i + 1] == ' ') {
            return string_slice(display, i + 2, display.count - i - 2);
        }
    }
    return {};
}

// Whether struct or union `d` is a tagged union (spec 3.20), as its display
// writes it: `Shape :: union #tagged { ... }`, before its members' '{'.
static bool lsp_tagged(const Lsp_Index_Declaration *d) {
    if (d->kind != LSP_DECL_UNION) return false;
    String tag = str("#tagged");
    for (s64 i = 0; i + tag.count <= d->display.count && d->display.data[i] != '{'; i++) {
        if (memcmp(d->display.data + i, tag.data, (size_t)tag.count) == 0) return true;
    }
    return false;
}

// Whether field `d` of a tagged union holds nothing (`empty: void`): its
// name alone is a value of the union.
static bool lsp_holds_nothing(const Lsp_Index_Declaration *d) {
    return string_eq(lsp_display_type(d->display), str("void"));
}

// The "if" unchecked range of file `file` of `x` that holds `offset` (an
// #if branch the check didn't take), or -1.
static s32 lsp_branch_at(const Lsp_Index *x, s32 file, s64 offset) {
    for (s64 i = 0; i < x->unchecked.count; i++) {
        const Lsp_Index_Unchecked *u = &x->unchecked[i];
        if (!u->generic && u->file == file && u->start <= offset && offset < u->end) return (s32)i;
    }
    return -1;
}

// The module of the files declaration `d` of `x` is in, or -1.
static s32 lsp_module_of(const Lsp_Index *x, const Lsp_Index_Declaration *d) {
    return x->files[d->file].module;
}

// Whether a module's declaration `d` is public, as the files that import
// the module see it (checker.cpp's public_name): `export`, or
// `#scope_module` in the program's own module, 0, where it means
// `#scope_export` (spec 2.14, public_in), and no named import, which a
// module never shares; a `__` name, the runtime's, only
// `with_double_underscore`; and none in an #if branch not taken.
static bool lsp_public(const Lsp_Index *x, const Lsp_Index_Declaration *d, bool with_double_underscore) {
    bool exported = d->visibility == LSP_VISIBILITY_EXPORT ||
                    (d->visibility == LSP_VISIBILITY_MODULE && lsp_module_of(x, d) == 0);
    if (!exported || d->kind == LSP_DECL_MODULE) return false;
    if (!with_double_underscore && lsp_has_prefix(d->name, "__")) return false;
    return lsp_branch_at(x, d->file, d->at) < 0;
}

// The struct named `name` among the top-level declarations of the files of
// x's Preload module (Context, Allocator), or -1.
static s32 lsp_preload_struct(const Lsp_Index *x, const char *name) {
    if (x->preload < 0) return -1;
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->kind == LSP_DECL_STRUCT && d->visibility != LSP_VISIBILITY_NONE && lsp_module_of(x, d) == x->preload &&
            string_eq(d->name, str(name))) {
            return (s32)i;
        }
    }
    return -1;
}

// Adds struct or union `s` to *level, unless *reached holds it already:
// each struct is walked once.
static void lsp_reach(Array<s32> *reached, Array<s32> *level, s32 s) {
    for (s64 r = 0; r < reached->count; r++) {
        if ((*reached)[r] == s) return;
    }
    array_add(reached, s);
    array_add(level, s);
}

// The members of the `count` structs and unions at `first`, together
// (lsp_members' order, one struct's; a scope's using parameters', in
// parameter order, spec 3.21), added to *out: their own, `order` from 0;
// then, depth by depth, the members of the structs and unions their
// `using` fields are (spec 5.12), `through_using`, `order` from 0 again;
// each name once, the first (every one with `every_name`, for
// lsp_visible_named, which hides none), and each struct once, so a using
// that comes back to one ends there.
static void lsp_struct_members(const Lsp_Index *x, const s32 *first, s64 count, bool every_name,
                               Array<Lsp_Member> *out) {
    Table<bool> seen = {};
    Array<s32> level = {}, next = {}, reached = {};
    for (s64 i = 0; i < count; i++) lsp_reach(&reached, &level, first[i]);
    bool own = true;
    s32 order = 0;
    while (level.count > 0) {
        next.count = 0;
        for (s64 i = 0; i < level.count; i++) {
            const Lsp_Index_Declaration *s = &x->declarations[level[i]];
            for (s64 k = 0; k < s->members.count; k++) {
                s32 id = s->members[k];
                const Lsp_Index_Declaration *m = &x->declarations[id];
                if (every_name || !table_get(&seen, m->name)) {
                    table_put(&seen, m->name, true);
                    array_add(out, Lsp_Member{m->name, id, m->display, order++, !own});
                }
                s32 inner = m->type_declaration;
                if (!m->is_using || inner < 0) continue;
                Lsp_Declaration_Kind kind = x->declarations[inner].kind;
                if (kind == LSP_DECL_STRUCT || kind == LSP_DECL_UNION) lsp_reach(&reached, &next, inner);
            }
        }
        // Those using fields bring are numbered apart, on from one depth to
        // the next.
        if (own) order = 0;
        own = false;
        Array<s32> swap = level;
        level = next;
        next = swap;
    }
    table_free(&seen);
    array_free(&level);
    array_free(&next);
    array_free(&reached);
}

// The names visible, being gathered: `seen` holds each name listed, so a
// farther one of that name is hidden. With `only` (lsp_visible_named),
// only the names it holds are listed, every one, and none is hidden.
struct Lsp_Names {
    Array<Lsp_Name> *out;
    Table<bool> seen;
    const Array<String> *only;
};

static void lsp_add_name(Lsp_Names *v, Lsp_Name n) {
    if (v->only) {
        for (s64 i = 0; i < v->only->count; i++) {
            if (string_eq(v->only->data[i], n.name)) {
                array_add(v->out, n);
                return;
            }
        }
        return;
    }
    if (table_get(&v->seen, n.name)) return;
    table_put(&v->seen, n.name, true);
    array_add(v->out, n);
}

static void lsp_add_declaration(Lsp_Names *v, const Lsp_Index *x, s32 id, Lsp_Tier tier) {
    lsp_add_name(v, Lsp_Name{x->declarations[id].name, LSP_NAME_DECLARATION, id, tier, {}, -1});
}

// Adds a tier's top-level declarations: with `file` (>= 0), that file's
// #scope_file ones; else those of module `module`, all but its #scope_file
// ones, or only its public ones (lsp_public). Those in the #if branch not
// taken that holds the place, `branch`, come first; those in any other
// such branch are left out.
static void lsp_add_top_level(Lsp_Names *v, const Lsp_Index *x, s32 branch, Lsp_Tier tier, s32 file, s32 module,
                              bool public_only, bool with_double_underscore) {
    for (s32 pass = branch >= 0 ? 0 : 1; pass < 2; pass++) {
        for (s64 i = 0; i < x->declarations.count; i++) {
            const Lsp_Index_Declaration *d = &x->declarations[i];
            if (d->visibility == LSP_VISIBILITY_NONE) continue;
            if (file >= 0) {
                if (d->file != file || d->visibility != LSP_VISIBILITY_FILE) continue;
            } else if (lsp_module_of(x, d) != module || d->visibility == LSP_VISIBILITY_FILE) {
                continue;
            } else if (public_only && !lsp_public(x, d, with_double_underscore)) {
                continue;
            }
            s32 in = lsp_branch_at(x, d->file, d->at);
            if (pass == 0 ? in != branch : in >= 0) continue;
            lsp_add_declaration(v, x, (s32)i, tier);
        }
    }
}

// The walk of lsp_visible_names and lsp_visible_named: every name visible
// at the offset, nearest first, each one offered to lsp_add_name, which
// keeps it or not by `only`.
static void lsp_visible_walk(const Lsp_Index *x, s32 file, s64 offset, bool with_double_underscore,
                             const Array<String> *only, Array<Lsp_Name> *out) {
    out->count = 0;
    Lsp_Names v = {out, {}, only};

    // The scopes the offset is in: the innermost, the shortest that holds it,
    // then each one's parent. Not all that hold it: a procedure pasted into a
    // body that goes on after it (spec 9.2) is the top level's, and sees none
    // of the body's names.
    s32 innermost = -1;
    for (s64 i = 0; i < x->scopes.count; i++) {
        const Lsp_Index_Scope *s = &x->scopes[i];
        if (s->file != file || offset < s->start || offset >= s->end) continue;
        if (innermost < 0 || s->end - s->start < x->scopes[innermost].end - x->scopes[innermost].start) {
            innermost = (s32)i;
        }
    }
    Array<Lsp_Member> brought = {};
    Array<s32> structs = {};
    for (s32 i = innermost; i >= 0; i = x->scopes[i].parent) {
        const Lsp_Index_Scope *s = &x->scopes[i];
        for (s64 k = 0; k < s->names.count; k++) {
            if (s->names[k].from <= offset) lsp_add_declaration(&v, x, s->names[k].declaration, LSP_TIER_SCOPE);
        }
        for (s64 k = 0; k < s->implicit.count; k++) {
            const Lsp_Index_Implicit *m = &s->implicit[k];
            lsp_add_name(&v, Lsp_Name{m->name, LSP_NAME_IMPLICIT, -1, LSP_TIER_SCOPE, m->type, m->declaration});
        }
        // The members the using parameters' structs bring (spec 3.21),
        // after the scope's own names, which hide them: those structs
        // together, depth by depth, in parameter order.
        structs.count = 0;
        for (s64 k = 0; k < s->names.count; k++) {
            const Lsp_Index_Declaration *d = &x->declarations[s->names[k].declaration];
            if (d->kind != LSP_DECL_PARAMETER || !d->is_using || d->type_declaration < 0) continue;
            Lsp_Declaration_Kind kind = x->declarations[d->type_declaration].kind;
            if (kind == LSP_DECL_STRUCT || kind == LSP_DECL_UNION) array_add(&structs, d->type_declaration);
        }
        brought.count = 0;
        lsp_struct_members(x, structs.data, structs.count, only != nullptr, &brought);
        for (s64 m = 0; m < brought.count; m++) lsp_add_declaration(&v, x, brought[m].declaration, LSP_TIER_SCOPE);
    }
    array_free(&brought);
    array_free(&structs);

    // The top level, by check_visible_names' tiers.
    s32 module = file >= 0 && file < x->files.count ? x->files[file].module : -1;
    s32 branch = lsp_branch_at(x, file, offset);
    if (file >= 0 && file < x->files.count) {
        lsp_add_top_level(&v, x, branch, LSP_TIER_TOP, file, -1, false, false);
    }
    if (module >= 0) {
        lsp_add_top_level(&v, x, branch, LSP_TIER_TOP, -1, module, false, false);
        // The modules the file and its module import, each once, the
        // file's own module not among them.
        Array<s32> imported = {};
        for (s32 pass = 0; pass < 2; pass++) {
            Lsp_Slice<s32> imports = pass == 0 ? x->files[file].imports : x->modules[module].imports;
            for (s64 i = 0; i < imports.count; i++) {
                bool seen = imports[i] == module;
                for (s64 k = 0; k < imported.count && !seen; k++) seen = imported[k] == imports[i];
                if (!seen) array_add(&imported, imports[i]);
            }
        }
        for (s64 i = 0; i < imported.count; i++) {
            lsp_add_top_level(&v, x, branch, LSP_TIER_IMPORTED, -1, imported[i], true, with_double_underscore);
        }
        bool listed = x->preload == module;
        for (s64 i = 0; i < imported.count && !listed; i++) listed = imported[i] == x->preload;
        if (x->preload >= 0 && !listed) {
            lsp_add_top_level(&v, x, branch, LSP_TIER_PRELOAD, -1, x->preload, true, with_double_underscore);
        }
        array_free(&imported);
    }

    // The built-in names, the compiler's own tables'.
    for (Type *t : NAMED_TYPES) {
        lsp_add_name(&v, Lsp_Name{t->name, LSP_NAME_BUILT_IN_TYPE, -1, LSP_TIER_BUILT_IN, {}, -1});
    }
    for (const Builtin_Procedure &b : BUILTIN_PROCEDURES) {
        lsp_add_name(&v, Lsp_Name{str(b.name), LSP_NAME_BUILT_IN_PROCEDURE, -1, LSP_TIER_BUILT_IN, {}, -1});
    }
    // size_of and type_info, which the parser reads, are procedures to
    // whoever writes them.
    lsp_add_name(&v, Lsp_Name{str("size_of"), LSP_NAME_BUILT_IN_PROCEDURE, -1, LSP_TIER_BUILT_IN, {}, -1});
    lsp_add_name(&v, Lsp_Name{str("type_info"), LSP_NAME_BUILT_IN_PROCEDURE, -1, LSP_TIER_BUILT_IN, {}, -1});
    lsp_add_name(&v, Lsp_Name{str(PREDECLARED_CONSTANTS[0].name), LSP_NAME_OS, -1, LSP_TIER_BUILT_IN, {}, -1});
    lsp_add_name(&v, Lsp_Name{str(OPERATING_SYSTEM), LSP_NAME_OPERATING_SYSTEM, -1, LSP_TIER_BUILT_IN, {}, -1});
    table_free(&v.seen);
}

void lsp_visible_names(const Lsp_Index *x, s32 file, s64 offset, bool with_double_underscore, Array<Lsp_Name> *out) {
    lsp_visible_walk(x, file, offset, with_double_underscore, nullptr, out);
}

void lsp_visible_named(const Lsp_Index *x, s32 file, s64 offset, Array<String> names, Array<Lsp_Name> *out) {
    lsp_visible_walk(x, file, offset, true, &names, out);
}

const Lsp_Name *lsp_find_name(Array<Lsp_Name> names, String name) {
    for (s64 i = 0; i < names.count; i++) {
        if (string_eq(names[i].name, name)) return &names.data[i];
    }
    return nullptr;
}

bool lsp_declaration_type(Arena *a, const Lsp_Index *x, s32 declaration, Lsp_Type *out) {
    const Lsp_Index_Declaration *d = &x->declarations[declaration];
    *out = {{}, -1, -1, false};
    switch (d->kind) {
    case LSP_DECL_STRUCT:
    case LSP_DECL_UNION:
    case LSP_DECL_ENUM:
        *out = {d->name, declaration, -1, true};
        return true;
    case LSP_DECL_ENUM_MEMBER: {
        s32 e = lsp_enum_of(x, declaration);
        if (e < 0) return false;
        *out = {x->declarations[e].name, e, -1, false};
        return true;
    }
    case LSP_DECL_MODULE: {
        s32 target = lsp_module_target(x, declaration);
        if (target < 0 || x->files[target].module < 0) return false;
        *out = {d->name, -1, x->files[target].module, false};
        return true;
    }
    case LSP_DECL_CONSTANT: {
        // "NAME :: VALUE", VALUE starting with the type's name, alone or
        // after a named import's (`Ship`, `J.Ship`): the type itself when
        // that is all (`Boat :: Ship`, `Raft :: J.Ship`), a value of it when
        // a struct literal (`Ship.{...}`) or a member (`Mode.FAST`) follows.
        // Any other value says no type: its type_declaration is what its
        // type peels to, which an array's (`Ship.[...]`, spec 5.17), a
        // pointer type's alias (`PS :: *Ship`) or a #run's may only hold.
        if (d->type_declaration < 0) return false;
        String type = x->declarations[d->type_declaration].name;
        String value = {};
        s64 skip = d->name.count + 4;  // "NAME :: "
        if (d->display.count > skip && memcmp(d->display.data + d->name.count, " :: ", 4) == 0) {
            value = string_slice(d->display, skip, d->display.count - skip);
        }
        s64 end = lsp_name_end(value, 0);
        if (!string_eq(string_slice(value, 0, end), type)) {
            if (end == 0 || end == value.count || value.data[end] != '.') return false;
            s64 start = end + 1;
            end = lsp_name_end(value, start);
            if (!string_eq(string_slice(value, start, end - start), type)) return false;
        }
        bool alias = end == value.count;
        if (!alias) {
            if (value.data[end] != '.' || end + 1 == value.count) return false;
            if (value.data[end + 1] != '{' && lsp_name_end(value, end + 1) != value.count) return false;
        }
        *out = {type, d->type_declaration, -1, alias};
        return true;
    }
    case LSP_DECL_GLOBAL:
    case LSP_DECL_LOCAL:
    case LSP_DECL_PARAMETER:
    case LSP_DECL_FIELD: {
        String type = lsp_display_type(d->display);
        if (!type.count) return false;
        // A ..T parameter's value is a view of its arguments, []T.
        if (lsp_has_prefix(type, "..")) {
            type = string_printf(a, "[]" STR_FMT, (int)type.count - 2, (const char *)type.data + 2);
        }
        *out = {type, d->type_declaration, -1, false};
        return true;
    }
    case LSP_DECL_PROCEDURE:
    case LSP_DECL_LIBRARY: return false;
    }
    return false;
}

// Where following a chain has got to: a value's or a type's type, or a
// procedure to be called (`procedure` >= 0, `type` empty).
struct Lsp_Follow {
    Lsp_Type type;
    s32 procedure;
};

// *f made what declaration `id` names: a procedure to call, or its type.
static bool lsp_follow_declaration(Arena *a, const Lsp_Index *x, s32 id, Lsp_Follow *f) {
    *f = {{{}, -1, -1, false}, -1};
    if (x->declarations[id].kind == LSP_DECL_PROCEDURE) {
        f->procedure = id;
        return true;
    }
    return lsp_declaration_type(a, x, id, &f->type);
}

// Whether a type's text is an array's, a view's, a resizable array's or a
// string's, which have the built-in members count and data.
static bool lsp_sequence(String text) {
    return lsp_has_prefix(text, "[") || string_eq(text, str("string"));
}

// The element type's text of an array, a view or a resizable array, what
// follows its `[N]`, `[]` or `[..]`.
static String lsp_element(String text) {
    s64 close = 0;
    while (close < text.count && text.data[close] != ']') close++;
    if (close >= text.count) return {};
    return string_slice(text, close + 1, text.count - close - 1);
}

// The text of a value's type through one pointer, `*Ship` as `Ship`: false
// for one through two, which `.` doesn't reach.
static bool lsp_through_pointer(String text, String *out) {
    if (lsp_has_prefix(text, "*")) text = string_slice(text, 1, text.count - 1);
    *out = text;
    return !lsp_has_prefix(text, "*");
}

// The declaration member `name` of what *f is names: a module's public
// declaration; a struct's or an untagged union's member, through one
// pointer, using fields' too (a tagged union's are read in a switch, never
// by `.`, spec 5.12). -1 for none, and for a member that is no
// declaration.
static s32 lsp_member_declaration(const Lsp_Index *x, const Lsp_Follow *f, String name) {
    if (f->procedure >= 0) return -1;
    const Lsp_Type *t = &f->type;
    if (t->module >= 0) {
        for (s64 i = 0; i < x->declarations.count; i++) {
            const Lsp_Index_Declaration *d = &x->declarations[i];
            if (string_eq(d->name, name) && lsp_module_of(x, d) == t->module && lsp_public(x, d, true)) {
                return (s32)i;
            }
        }
        return -1;
    }
    String text = {};
    if (t->names_type || t->declaration < 0 || !lsp_through_pointer(t->text, &text) || lsp_sequence(text)) return -1;
    const Lsp_Index_Declaration *d = &x->declarations[t->declaration];
    if ((d->kind != LSP_DECL_STRUCT && d->kind != LSP_DECL_UNION) || lsp_tagged(d)) return -1;
    Array<Lsp_Member> members = {};
    lsp_struct_members(x, &t->declaration, 1, false, &members);
    s32 found = -1;
    for (s64 i = 0; i < members.count && found < 0; i++) {
        if (string_eq(members[i].name, name)) found = members[i].declaration;
    }
    array_free(&members);
    return found;
}

// The type a built-in member `name` of a value of type `t` has, into *out:
// an array's, a view's or a string's count and data, a resizable array's
// allocated and allocator, never through a pointer (spec 5.12). False for
// any other.
static bool lsp_built_in_member(Arena *a, const Lsp_Index *x, const Lsp_Type *t, String name, Lsp_Type *out) {
    String text = t->text;
    if (t->names_type || t->module >= 0 || !lsp_sequence(text)) return false;
    bool resizable = lsp_has_prefix(text, "[..]");
    if (string_eq(name, str("count")) || (resizable && string_eq(name, str("allocated")))) {
        *out = {str("int"), -1, -1, false};
    } else if (string_eq(name, str("data"))) {
        if (string_eq(text, str("string"))) {
            *out = {str("*u8"), -1, -1, false};
        } else {
            String element = lsp_element(text);
            *out = {string_printf(a, "*" STR_FMT, STR_ARG(element)), t->declaration, -1, false};
        }
    } else if (resizable && string_eq(name, str("allocator"))) {
        *out = {str("Allocator"), lsp_preload_struct(x, "Allocator"), -1, false};
    } else {
        return false;
    }
    return true;
}

// Whether Operating_System has a member `name`.
static bool lsp_operating_system_member(String name) {
    for (const Operating_System_Member &m : OPERATING_SYSTEM_MEMBERS) {
        if (string_eq(name, str(m.name))) return true;
    }
    return false;
}

// Follows `.NAME` from *f (lsp_chain_type's rules).
static bool lsp_follow_member(Arena *a, const Lsp_Index *x, String name, Lsp_Follow *f) {
    if (f->procedure >= 0) return false;
    Lsp_Type t = f->type;
    s32 id = lsp_member_declaration(x, f, name);
    if (id >= 0) return lsp_follow_declaration(a, x, id, f);
    if (t.module >= 0) return false;
    if (t.names_type) {
        // A type's name: an enum's member, Operating_System's, or a tagged
        // union's member that holds nothing, each a value of the type.
        if (t.declaration < 0) {
            if (!string_eq(t.text, str(OPERATING_SYSTEM)) || !lsp_operating_system_member(name)) return false;
            f->type.names_type = false;
            return true;
        }
        const Lsp_Index_Declaration *d = &x->declarations[t.declaration];
        if (d->kind != LSP_DECL_ENUM && !lsp_tagged(d)) return false;
        for (s64 k = 0; k < d->members.count; k++) {
            const Lsp_Index_Declaration *m = &x->declarations[d->members[k]];
            if (!string_eq(m->name, name) || (d->kind == LSP_DECL_UNION && !lsp_holds_nothing(m))) continue;
            f->type = {d->name, t.declaration, -1, false};
            return true;
        }
        return false;
    }
    return lsp_built_in_member(a, x, &t, name, &f->type);
}

// The declaration the check linked at [start, end) of the text now, when
// that range is untouched since: a reference of exactly that place's. -1
// for none.
static s32 lsp_linked(const Lsp_Index *x, s32 file, const Lsp_Edit *edits, s64 count, s64 start, s64 end) {
    if (!lsp_edits_unmap(edits, count, &start, &end) || !lsp_edits_untouched(edits, count, start, end)) return -1;
    for (s64 i = 0; i < x->references.count; i++) {
        const Lsp_Index_Reference *r = &x->references[i];
        if (r->file == file && r->at == start && r->length == end - start) return r->declaration;
    }
    return -1;
}

// What the check saw of step `s` (lsp_chain_type's evidence), into *f:
// the "types" entry of the expression up to it, or the declaration of a
// reference at its name, when the expression is untouched since. False
// when there is none.
static bool lsp_evidence(Arena *a, const Lsp_Index *x, s32 file, const Lsp_Edit *edits, s64 count, const Lsp_Step *s,
                         Lsp_Follow *f) {
    s64 start = s->start, end = s->end;
    if (!lsp_edits_unmap(edits, count, &start, &end) || !lsp_edits_untouched(edits, count, start, end)) return false;
    for (s64 i = 0; i < x->types.count; i++) {
        const Lsp_Index_Type *t = &x->types[i];
        if (t->file == file && t->start == start && t->end == end) {
            *f = {{t->type, t->declaration, -1, false}, -1};
            return true;
        }
    }
    if (s->kind != LSP_STEP_NAME && s->kind != LSP_STEP_MEMBER) return false;
    s32 id = lsp_linked(x, file, edits, count, s->end - s->name.count, s->end);
    return id >= 0 && lsp_follow_declaration(a, x, id, f);
}

// Follows a chain's head, the name `name`, among `names`, into *f.
static bool lsp_follow_head(Arena *a, const Lsp_Index *x, Array<Lsp_Name> names, String name, Lsp_Follow *f) {
    *f = {{{}, -1, -1, false}, -1};
    // The keyword `context`, which no name can be: a value of Preload's
    // Context (spec 7.10).
    if (string_eq(name, str("context"))) {
        s32 context = lsp_preload_struct(x, "Context");
        if (context < 0) return false;
        f->type = {x->declarations[context].name, context, -1, false};
        return true;
    }
    const Lsp_Name *n = lsp_find_name(names, name);
    if (!n) return false;
    switch (n->kind) {
    case LSP_NAME_DECLARATION: return lsp_follow_declaration(a, x, n->declaration, f);
    case LSP_NAME_IMPLICIT: f->type = {n->type, n->type_declaration, -1, false}; return true;
    case LSP_NAME_BUILT_IN_TYPE: f->type = {n->name, -1, -1, true}; return true;
    case LSP_NAME_BUILT_IN_PROCEDURE: return false;
    case LSP_NAME_OS: f->type = {str(OPERATING_SYSTEM), -1, -1, false}; return true;
    case LSP_NAME_OPERATING_SYSTEM: f->type = {str(OPERATING_SYSTEM), -1, -1, true}; return true;
    }
    return false;
}

// Follows steps[0, end) of a chain into *f (lsp_chain_type's rules).
static bool lsp_follow(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits,
                       s64 count, Array<Lsp_Step> steps, s64 end, Lsp_Follow *f) {
    *f = {{{}, -1, -1, false}, -1};
    for (s64 i = 0; i < end; i++) {
        const Lsp_Step *s = &steps[i];
        if (lsp_evidence(a, x, file, edits, count, s, f)) continue;
        Lsp_Type *t = &f->type;
        bool value = f->procedure < 0 && !t->names_type && t->module < 0;
        bool ok = false;
        switch (s->kind) {
        case LSP_STEP_NAME: ok = lsp_follow_head(a, x, names, s->name, f); break;
        case LSP_STEP_MEMBER: ok = lsp_follow_member(a, x, s->name, f); break;
        case LSP_STEP_INDEX:
            // One [N], [] or [..] or one pointer taken off; a string's
            // element is a u8.
            if (!value) break;
            if (lsp_has_prefix(t->text, "[")) {
                t->text = lsp_element(t->text);
                ok = t->text.count > 0;
            } else if (lsp_has_prefix(t->text, "*")) {
                t->text = string_slice(t->text, 1, t->text.count - 1);
                ok = true;
            } else if (string_eq(t->text, str("string"))) {
                *t = {str("u8"), -1, -1, false};
                ok = true;
            }
            break;
        case LSP_STEP_CALL:
            if (f->procedure < 0) break;
            {
                const Lsp_Index_Declaration *p = &x->declarations[f->procedure];
                if (!p->result.count) break;
                *f = {{p->result, p->result_declaration, -1, false}, -1};
                ok = true;
            }
            break;
        case LSP_STEP_DEREF:
            if (!value || !lsp_has_prefix(t->text, "*")) break;
            t->text = string_slice(t->text, 1, t->text.count - 1);
            ok = true;
            break;
        }
        if (!ok) return false;
    }
    return true;
}

bool lsp_chain_type(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits,
                    s64 count, Array<Lsp_Step> steps, Lsp_Type *out) {
    Lsp_Follow f = {};
    *out = {{}, -1, -1, false};
    if (steps.count == 0 || !lsp_follow(a, x, file, names, edits, count, steps, steps.count, &f)) return false;
    // A procedure not called has no members.
    if (f.procedure >= 0) return false;
    *out = f.type;
    return true;
}

// Whether declaration `id` is something to call: a procedure, or a value
// whose display's type is a procedure's, `f: (int) -> int`. A constant is
// neither: a procedure is declared only at the top level, and a constant
// whose value starts with '(' is a procedure type's alias, `CB :: (int) ->
// int`, or a value, `SIZE :: (4 * 1024)`.
static bool lsp_callable(const Lsp_Index *x, s32 id) {
    const Lsp_Index_Declaration *d = &x->declarations[id];
    if (d->kind == LSP_DECL_PROCEDURE) return true;
    if (d->kind != LSP_DECL_GLOBAL && d->kind != LSP_DECL_LOCAL && d->kind != LSP_DECL_PARAMETER &&
        d->kind != LSP_DECL_FIELD) {
        return false;
    }
    return lsp_has_prefix(lsp_display_type(d->display), "(");
}

s32 lsp_chain_callee(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits,
                     s64 count, Array<Lsp_Step> steps) {
    if (steps.count == 0) return -1;
    const Lsp_Step *last = &steps[steps.count - 1];
    if (last->kind != LSP_STEP_NAME && last->kind != LSP_STEP_MEMBER) return -1;
    // What the check linked at the name, while the whole callee is
    // untouched; else the name among the names, or the member of what the
    // steps before it are.
    s64 start = last->start, end = last->end;
    s32 id = -1;
    if (lsp_edits_unmap(edits, count, &start, &end) && lsp_edits_untouched(edits, count, start, end)) {
        id = lsp_linked(x, file, edits, count, last->end - last->name.count, last->end);
    }
    if (id < 0 && last->kind == LSP_STEP_NAME) {
        const Lsp_Name *n = lsp_find_name(names, last->name);
        if (n && n->kind == LSP_NAME_DECLARATION) id = n->declaration;
    } else if (id < 0) {
        Lsp_Follow f = {};
        if (!lsp_follow(a, x, file, names, edits, count, steps, steps.count - 1, &f)) return -1;
        id = lsp_member_declaration(x, &f, last->name);
    }
    return id >= 0 && lsp_callable(x, id) ? id : -1;
}

// Adds an enum's members, or a tagged union's (only those that hold
// nothing, unless `all`), to *out, in order.
static void lsp_values_of(const Lsp_Index *x, s32 declaration, bool all, Array<Lsp_Member> *out) {
    const Lsp_Index_Declaration *d = &x->declarations[declaration];
    if (d->kind != LSP_DECL_ENUM && !lsp_tagged(d)) return;
    for (s64 k = 0; k < d->members.count; k++) {
        const Lsp_Index_Declaration *m = &x->declarations[d->members[k]];
        if (d->kind == LSP_DECL_UNION && !all && !lsp_holds_nothing(m)) continue;
        array_add(out, Lsp_Member{m->name, d->members[k], m->display, (s32)k, false});
    }
}

void lsp_members(Arena *a, const Lsp_Index *x, Lsp_Type type, Lsp_Expected_Kind expected, bool with_double_underscore,
                 Array<Lsp_Member> *out) {
    out->count = 0;
    if (type.module >= 0) {
        if (expected != LSP_EXPECT_NONE) return;
        s32 order = 0;
        for (s64 i = 0; i < x->declarations.count; i++) {
            const Lsp_Index_Declaration *d = &x->declarations[i];
            if (lsp_module_of(x, d) != type.module || !lsp_public(x, d, with_double_underscore)) continue;
            array_add(out, Lsp_Member{d->name, (s32)i, d->display, order++, false});
        }
        return;
    }
    if (type.names_type || expected != LSP_EXPECT_NONE) {
        // The values a type's name makes, or a bare `.` may name: its own
        // members, never a pointer's or an array's.
        if (lsp_has_prefix(type.text, "*") || lsp_has_prefix(type.text, "[")) return;
        if (type.declaration < 0) {
            if (!string_eq(type.text, str(OPERATING_SYSTEM))) return;
            s32 order = 0;
            for (const Operating_System_Member &m : OPERATING_SYSTEM_MEMBERS) {
                String detail = string_printf(a, "%s.%s", OPERATING_SYSTEM, m.name);
                array_add(out, Lsp_Member{str(m.name), -1, detail, order++, false});
            }
            return;
        }
        lsp_values_of(x, type.declaration, expected == LSP_EXPECT_CASE, out);
        return;
    }
    // A value's members, after its `.`: a sequence's built-in ones, not
    // through a pointer; a struct's or an untagged union's, through one.
    if (lsp_sequence(type.text)) {
        const char *const names[] = {"count", "data", "allocated", "allocator"};
        s32 known = lsp_has_prefix(type.text, "[..]") ? 4 : 2;
        for (s32 i = 0; i < known; i++) {
            Lsp_Type member = {};
            lsp_built_in_member(a, x, &type, str(names[i]), &member);
            String detail = string_printf(a, "%s: " STR_FMT, names[i], STR_ARG(member.text));
            array_add(out, Lsp_Member{str(names[i]), -1, detail, i, false});
        }
        return;
    }
    String text = {};
    if (!lsp_through_pointer(type.text, &text) || lsp_sequence(text) || type.declaration < 0) return;
    const Lsp_Index_Declaration *d = &x->declarations[type.declaration];
    if ((d->kind == LSP_DECL_STRUCT || d->kind == LSP_DECL_UNION) && !lsp_tagged(d)) {
        lsp_struct_members(x, &type.declaration, 1, false, out);
    }
}

s32 lsp_parameter_type(const Lsp_Index *x, s32 procedure, s32 argument) {
    if (procedure < 0 || procedure >= x->declarations.count || argument < 0) return -1;
    const Lsp_Index_Declaration *d = &x->declarations[procedure];
    s64 count = d->parameter_types.count;
    if (count == 0) return -1;
    if (argument < count) return d->parameter_types[argument];
    // Past the last parameter: its, when it is a ..T one.
    if (lsp_has_prefix(lsp_display_type(d->parameters[count - 1]), "..")) return d->parameter_types[count - 1];
    return -1;
}

s32 lsp_procedure_at(const Lsp_Index *x, s32 file, s64 offset) {
    s32 at = -1;
    for (s64 i = 0; i < x->declarations.count; i++) {
        const Lsp_Index_Declaration *d = &x->declarations[i];
        if (d->kind == LSP_DECL_PROCEDURE && d->visibility != LSP_VISIBILITY_NONE && d->file == file &&
            d->start <= offset && offset < d->end && (at < 0 || d->start > x->declarations[at].start)) {
            at = (s32)i;
        }
    }
    return at;
}

s32 lsp_callee(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits, s64 count,
               const Lsp_Before *b, s32 callee_last, s32 open) {
    // The callee and its `(`, from the chain's head: a name retyped just
    // before an untouched `(` names another procedure than the check's.
    s32 head = lsp_chain_head(b, callee_last);
    s64 start = head >= 0 ? b->tokens.data[head].start : 0, end = b->tokens.data[open].end;
    if (head >= 0 && lsp_edits_unmap(edits, count, &start, &end) && lsp_edits_untouched(edits, count, start, end)) {
        // The `(`, untouched, is still the range's last byte.
        for (s64 i = 0; i < x->calls.count; i++) {
            const Lsp_Index_Call *c = &x->calls[i];
            if (c->file == file && c->open_paren == end - 1) return c->procedure;
        }
    }
    Array<Lsp_Step> steps = {};
    s32 callee = lsp_chain(b, callee_last, &steps) ? lsp_chain_callee(a, x, file, names, edits, count, steps) : -1;
    array_free(&steps);
    return callee;
}

bool lsp_expected_type(Arena *a, const Lsp_Index *x, s32 file, s64 offset, Array<Lsp_Name> names,
                       const Lsp_Edit *edits, s64 count, const Lsp_Before *b, Lsp_Expected e, Lsp_Type *out) {
    *out = {{}, -1, -1, false};
    switch (e.kind) {
    case LSP_EXPECT_NONE: return false;
    case LSP_EXPECT_WRITTEN_TYPE:
    case LSP_EXPECT_VALUE:
    case LSP_EXPECT_CASE: {
        Array<Lsp_Step> steps = {};
        bool known = lsp_chain(b, e.last, &steps) && lsp_chain_type(a, x, file, names, edits, count, steps, out);
        array_free(&steps);
        return known;
    }
    case LSP_EXPECT_RETURN: {
        s32 p = lsp_procedure_at(x, file, offset);
        if (p < 0 || !x->declarations[p].result.count) return false;
        *out = {x->declarations[p].result, x->declarations[p].result_declaration, -1, false};
        return true;
    }
    case LSP_EXPECT_ARGUMENT: {
        s32 callee = lsp_callee(a, x, file, names, edits, count, b, e.last, e.last + 1);
        if (callee < 0 || callee >= x->declarations.count || e.argument < 0) return false;
        const Lsp_Index_Declaration *p = &x->declarations[callee];
        s64 n = p->parameters.count;
        if (n == 0) return false;
        // An argument past the last parameter is its ..T one's, if it is
        // one.
        s64 k = e.argument < n ? e.argument : n - 1;
        String type = lsp_display_type(p->parameters[k]);
        bool variadic = lsp_has_prefix(type, "..");
        if (e.argument >= n && !variadic) return false;
        if (variadic) type = string_slice(type, 2, type.count - 2);
        // Operating_System, predeclared, is no declaration of the index:
        // its parameter_types entry is -1, as a result of it is (RETURN).
        s32 d = lsp_parameter_type(x, callee, e.argument);
        if (d < 0 && !string_eq(type, str(OPERATING_SYSTEM))) return false;
        *out = {type, d, -1, false};
        return true;
    }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Completion's answer

s32 lsp_completion_kind(Lsp_Declaration_Kind kind) {
    switch (kind) {
    case LSP_DECL_PROCEDURE: return LSP_ITEM_FUNCTION;
    case LSP_DECL_STRUCT:
    case LSP_DECL_UNION: return LSP_ITEM_STRUCT;
    case LSP_DECL_ENUM: return LSP_ITEM_ENUM;
    case LSP_DECL_ENUM_MEMBER: return LSP_ITEM_ENUM_MEMBER;
    case LSP_DECL_FIELD: return LSP_ITEM_FIELD;
    case LSP_DECL_CONSTANT: return LSP_ITEM_CONSTANT;
    case LSP_DECL_GLOBAL:
    case LSP_DECL_LOCAL:
    case LSP_DECL_PARAMETER: return LSP_ITEM_VARIABLE;
    case LSP_DECL_MODULE:
    case LSP_DECL_LIBRARY: return LSP_ITEM_MODULE;
    }
    return LSP_ITEM_VARIABLE;
}

bool lsp_value_keyword(String keyword) {
    static const char *const VALUES[] = {"true", "false", "null", "cast", "context"};
    for (const char *v : VALUES) {
        if (string_eq(keyword, str(v))) return true;
    }
    return false;
}

// By sort text, then label (lsp_diagnostics.cpp's lsp_compare_strings,
// byte by byte, which the unity build has before this file).
static int lsp_compare_items(const void *a, const void *b) {
    const Lsp_Completion_Item *x = (const Lsp_Completion_Item *)a, *y = (const Lsp_Completion_Item *)b;
    int c = lsp_compare_strings(x->sort, y->sort);
    return c ? c : lsp_compare_strings(x->label, y->label);
}

void lsp_sort_items(Array<Lsp_Completion_Item> *items) {
    if (items->count > 1) qsort(items->data, (size_t)items->count, sizeof(Lsp_Completion_Item), lsp_compare_items);
}

String lsp_member_sort(Arena *a, bool through_using, s32 order) {
    return string_printf(a, "%d%010d", through_using ? 1 : 0, (int)order);
}

void lsp_write_completion_list(Json_Writer *w, bool incomplete, Array<Lsp_Completion_Item> items) {
    json_begin_object(w);
    json_write_key(w, str("isIncomplete"));
    json_write_bool(w, incomplete);
    json_write_key(w, str("items"));
    json_begin_array(w);
    for (s64 i = 0; i < items.count; i++) {
        const Lsp_Completion_Item *item = &items[i];
        json_begin_object(w);
        json_write_key(w, str("label"));
        json_write_string(w, item->label);
        json_write_key(w, str("kind"));
        json_write_s64(w, item->kind);
        if (item->detail.count) {
            json_write_key(w, str("detail"));
            json_write_string(w, item->detail);
        }
        json_write_key(w, str("sortText"));
        json_write_string(w, item->sort);
        json_write_key(w, str("textEdit"));
        json_begin_object(w);
        json_write_key(w, str("range"));
        lsp_write_range(w, item->from, item->to);
        json_write_key(w, str("newText"));
        json_write_string(w, item->label);
        json_end_object(w);
        if (item->uri.count) {
            json_write_key(w, str("data"));
            json_begin_object(w);
            json_write_key(w, str("uri"));
            json_write_string(w, item->uri);
            json_write_key(w, str("at"));
            json_write_s64(w, item->at);
            json_end_object(w);
        }
        json_end_object(w);
    }
    json_end_array(w);
    json_end_object(w);
}

// ---------------------------------------------------------------------------
// Signature help

// Past the string that starts at text's byte `i`, its '"': past its
// closing '"', the byte after a backslash skipped; the text's end for one
// not closed. A display holds a string as it is written (lsp_check.cpp's
// one_line), escapes and all.
static s64 lsp_past_string(String text, s64 i) {
    for (i++; i < text.count; i++) {
        if (text.data[i] == '\\') {
            i++;
        } else if (text.data[i] == '"') {
            return i + 1;
        }
    }
    return text.count;
}

void lsp_signature_parameters(String label, Array<Lsp_Span> *out) {
    out->count = 0;
    // The list: right after the first ':', the name's, and a second one, a
    // procedure's `::`. A name has no ':' in it.
    s64 i = 0;
    while (i < label.count && label.data[i] != ':') i++;
    if (i < label.count) i++;
    if (i < label.count && label.data[i] == ':') i++;
    while (i < label.count && label.data[i] == ' ') i++;
    if (i >= label.count || label.data[i] != '(') return;
    s64 start = ++i;
    s32 depth = 0;
    for (;;) {
        bool end = i >= label.count || (depth == 0 && label.data[i] == ')');
        if (end || (depth == 0 && label.data[i] == ',')) {
            s64 from = start, to = i < label.count ? i : label.count;
            while (from < to && label.data[from] == ' ') from++;
            while (to > from && label.data[to - 1] == ' ') to--;
            if (from < to) array_add(out, Lsp_Span{from, to});
            if (end) return;
            start = ++i;
            continue;
        }
        u8 c = label.data[i];
        if (c == '"') {
            i = lsp_past_string(label, i);
            continue;
        }
        if (c == '(' || c == '[' || c == '{') {
            depth++;
        } else if ((c == ')' || c == ']' || c == '}') && depth > 0) {
            depth--;
        }
        i++;
    }
}

s32 lsp_active_parameter(String label, Array<Lsp_Span> spans, s32 argument) {
    for (s64 i = 0; i < spans.count && i < argument; i++) {
        // `..`, a C variadic's, or a parameter whose type is a ..T.
        String p = string_slice(label, spans[i].start, spans[i].end - spans[i].start);
        if (lsp_has_prefix(p, "..") || lsp_has_prefix(lsp_display_type(p), "..")) return (s32)i;
    }
    return argument;
}

// The units of text's bytes [0, end) in `e`, as the editor's positions
// count them (lsp_text.h): UTF-8's, its bytes; UTF-16's, one a character,
// two for one past U+FFFF; a byte that is no part of valid UTF-8 one.
static s64 lsp_units(String text, s64 end, Lsp_Encoding e) {
    if (e == LSP_UTF8) return end;
    s64 units = 0;
    for (s64 at = 0; at < end;) {
        int n = utf8_length(text, at);
        units += n == 4 ? 2 : 1;
        at += n ? n : 1;
    }
    return units;
}

void lsp_write_signature_help(Json_Writer *w, String label, String documentation, bool markdown,
                              Array<Lsp_Span> spans, bool offsets, Lsp_Encoding e, s32 active) {
    json_begin_object(w);
    json_write_key(w, str("signatures"));
    json_begin_array(w);
    json_begin_object(w);
    json_write_key(w, str("label"));
    json_write_string(w, label);
    if (documentation.count) {
        json_write_key(w, str("documentation"));
        json_begin_object(w);
        json_write_key(w, str("kind"));
        json_write_string(w, str(markdown ? "markdown" : "plaintext"));
        json_write_key(w, str("value"));
        json_write_string(w, documentation);
        json_end_object(w);
    }
    json_write_key(w, str("parameters"));
    json_begin_array(w);
    for (s64 i = 0; i < spans.count; i++) {
        json_begin_object(w);
        json_write_key(w, str("label"));
        if (offsets) {
            json_begin_array(w);
            json_write_s64(w, lsp_units(label, spans[i].start, e));
            json_write_s64(w, lsp_units(label, spans[i].end, e));
            json_end_array(w);
        } else {
            json_write_string(w, string_slice(label, spans[i].start, spans[i].end - spans[i].start));
        }
        json_end_object(w);
    }
    json_end_array(w);
    json_end_object(w);
    json_end_array(w);
    json_write_key(w, str("activeSignature"));
    json_write_s64(w, 0);
    json_write_key(w, str("activeParameter"));
    json_write_s64(w, active);
    json_end_object(w);
}

// ---------------------------------------------------------------------------
// Inlay hints

void lsp_write_inlay_hints(Json_Writer *w, Array<Lsp_Inlay_Hint> hints) {
    // Each label, ": " then the type, made in one buffer every hint reuses.
    Array<u8> label = {};
    json_begin_array(w);
    for (s64 i = 0; i < hints.count; i++) {
        label.count = 0;
        array_add(&label, (u8)':');
        array_add(&label, (u8)' ');
        for (s64 k = 0; k < hints[i].type.count; k++) array_add(&label, hints[i].type.data[k]);
        json_begin_object(w);
        json_write_key(w, str("position"));
        json_begin_object(w);
        json_write_key(w, str("line"));
        json_write_s64(w, hints[i].at.line);
        json_write_key(w, str("character"));
        json_write_s64(w, hints[i].at.character);
        json_end_object(w);
        json_write_key(w, str("label"));
        json_write_string(w, String{label.data, label.count});
        json_write_key(w, str("kind"));
        json_write_s64(w, 1);
        json_end_object(w);
    }
    json_end_array(w);
    array_free(&label);
}
