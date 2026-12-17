// lsp_completion.h: what rig lsp's completion, signature help and inlay
// hints read (issue #314). Completion is asked while a name is typed, so its
// place is almost always in text the last check never saw: the parser
// recovers from the half-written statement by dropping it, and the index
// has nothing there. So two things are read apart and then joined: the
// text before the cursor, as it is now, lexed by Rig's own lexer, says what
// is being typed and what the expression before a `.` is; the program's
// last index (lsp_index.h), at the place the cursor maps back to, says what
// the names in that expression mean. Nothing here knows of the server: a
// text, an offset and an Lsp_Index come in, kinds, steps and JSON go out,
// and lsp.cpp, which has the programs' answers and the open documents,
// asks.
//
// The text before the cursor (lsp_before): the word typed, the identifier
// bytes just before the cursor; whether a '#' right before it makes it a
// directive's; whether the cursor is inside a comment or a string, where
// nothing is completed; and every token from the text's start to the word
// (to the '#' for a directive), each bracket matched with its partner. The
// lexer reads the whole file before the cursor at each request: it is
// linear, and a file's start is the only place a lexer can start, since a
// comment or a string may open anywhere before.
//
// From those tokens, what is completed there (lsp_completion_at): the
// members of the chain before a `.` (lsp_chain: a name, then `.NAME`,
// `[...]`, `(...)` and `.*` steps), the members of the type a bare `.`
// must be where the tokens before it say which (lsp_expected_at), the
// names visible there, with every keyword where a statement starts, or
// the directives. And the call the cursor is in, with the argument it is
// at (lsp_call_at), for signature help.

#pragma once

#include "base.h"
#include "lexer.h"
#include "lsp_text.h"

// Where the cursor is: in the code, or in a comment or a string, where
// completion and signature help answer nothing.
enum Lsp_Inside {
    LSP_IN_CODE,
    LSP_IN_COMMENT,
    LSP_IN_STRING,
};

// One token before the cursor: its kind, its bytes [start, end) in the text
// (text: those bytes, a directive's with its '#'), and, for a bracket ( )
// [ ] { }, the index of its partner among the tokens: -1 for one with
// none, an opening one not closed before the word (or given up, see
// lsp_before), or a closing one with no opening one of its kind still open
// before it.
struct Lsp_Token {
    Token_Kind kind;
    s64 start, end;
    s32 match;
    String text;
};

// The text before the cursor (lsp_before). The word typed is [word_start,
// the cursor); `directive`: a '#' is right before it, at word_start - 1,
// and the tokens stop before that '#'; `number`: the word starts with a
// digit, so it is a number's, as no name's does. `tokens` holds every
// token of the text before the word (before the '#'), TOKEN_ERRORs
// included, the end of the file left out; their texts point into the
// text. On the heap: lsp_before_free frees them.
struct Lsp_Before {
    Lsp_Inside inside;
    s64 word_start;
    bool directive;
    bool number;
    Array<Lsp_Token> tokens;
};

// Reads `text` before the byte offset `offset` (made 0 to text.count) into
// *out:
// - The word: the ASCII letters, digits and '_' just before the offset; a
//   '#' right before them (or right before the offset, with no word) makes
//   it a directive's; a digit first, a number's.
// - The tokens: lex() over text[0, word_start) (to the '#' for a
//   directive), each token's offset made from its Position by Rig's lines,
//   as rig_offset makes it, so a byte-order mark's three bytes count.
//   Brackets are matched as a stack: a closing one matches the nearest
//   opening one of its kind still open, the opening ones between them are
//   given up, left unmatched for good (a `(` left open inside `{ }`), and a
//   closing one with no such opening one is unmatched.
// - Inside: the cursor is in a comment when the lexer's last token is an
//   unterminated block comment, or when the bytes after the last token are
//   white space and comments ending in a `//` with no line break after it;
//   in a string when the last token is an unterminated string (the lexer's
//   TOKEN_ERROR for one, which stops before a line break, so it reaches the
//   word only on the cursor's own line). Anything else is code.
// Lexer errors are no concern here: the text is being typed. Decoded
// strings are allocated in `a`.
void lsp_before(Arena *a, String text, s64 offset, Lsp_Before *out);
void lsp_before_free(Lsp_Before *b);

// What completion lists at the cursor.
enum Lsp_Completion_Kind {
    LSP_COMPLETE_NOTHING,     // in a comment, a string or a number, or after a number's `1.`
    LSP_COMPLETE_NAMES,       // the names visible there and the keywords that are values
    LSP_COMPLETE_STATEMENT,   // the names and every keyword: a statement or a declaration starts there
    LSP_COMPLETE_MEMBERS,     // the members of the chain before the `.`
    LSP_COMPLETE_EXPECTED,    // a bare `.`: the members of the type the value must be
    LSP_COMPLETE_DIRECTIVES,  // after '#': every directive
    LSP_COMPLETE_STARTING_DIRECTIVES,  // after '#' where a statement starts: those that start one
};

// lsp_completion_at's answer: the kind, and for MEMBERS and EXPECTED the
// `.` token's index (the chain before a MEMBERS `.` ends at dot - 1), -1
// for the others.
struct Lsp_Completion_At {
    Lsp_Completion_Kind kind;
    s32 dot;
};

// What is completed at b's word, by the last token before it:
// - in a comment or a string, or a word that is a number's: NOTHING;
// - a directive's word: STARTING_DIRECTIVES where a statement starts (no
//   token before the '#', or `;`, `{`, `}`, `else` or a scope directive,
//   `#scope_file`, written with no `;`), else DIRECTIVES;
// - `.` after a name, `)`, `]`, the `*` of `.*` or the keyword `context`:
//   MEMBERS; after an integer or a float (`1.`): NOTHING; after anything
//   else: EXPECTED, a bare `.` (`.FAST`). `..`, a range's or a spread's,
//   is no `.`: NAMES;
// - no token, `;`, `{`, `}`, `else` or a scope directive: STATEMENT;
// - anything else: NAMES.
Lsp_Completion_At lsp_completion_at(const Lsp_Before *b);

// A step of a postfix chain: its head, a name (LSP_STEP_NAME, the keyword
// `context` one named "context", which no identifier can be), then
// `.NAME`, `[...]`, `(...)` and `.*`. [start, end) is the expression up to
// and including the step, from the head's start; `name` is a NAME's or a
// MEMBER's, empty for the others.
enum Lsp_Step_Kind {
    LSP_STEP_NAME,
    LSP_STEP_MEMBER,
    LSP_STEP_INDEX,
    LSP_STEP_CALL,
    LSP_STEP_DEREF,
};

struct Lsp_Step {
    Lsp_Step_Kind kind;
    String name;
    s64 start, end;
};

// The postfix chain of b's tokens whose last token is `last`, its steps
// from the head into *steps (cleared first): `a.b[1].c(2).*` is NAME a,
// MEMBER b, INDEX, MEMBER c, CALL, DEREF. A bracket's step needs its
// partner. False, with *steps empty, for anything else: a parenthesised
// expression, `(a).b`, a literal, `"s"`, a bare `.NAME`, an unmatched
// bracket.
bool lsp_chain(const Lsp_Before *b, s32 last, Array<Lsp_Step> *steps);

// Where a bare `.` takes the type its value must be from (lsp_expected_at).
enum Lsp_Expected_Kind {
    LSP_EXPECT_NONE,          // nowhere the tokens say
    LSP_EXPECT_WRITTEN_TYPE,  // `NAME : TYPE = .`: the chain TYPE, a type's name, `J.Color`
    LSP_EXPECT_VALUE,         // `c = .` (an assignment), `a == .`, `a != .`: the chain's value's type
    LSP_EXPECT_CASE,          // `case .`: the type of the chain the switch is on
    LSP_EXPECT_RETURN,        // `return .`: the result of the procedure the place is in
    LSP_EXPECT_ARGUMENT,      // `f(x, .`: the parameter of the callee chain at `argument`
};

// lsp_expected_at's answer: `last` is the last token of the chain the kind
// names (the type, the value, the switch's subject or the callee), -1 for
// NONE and RETURN; `argument` an ARGUMENT's index, from 0, else -1;
// `in_case`: the place is a case's value, where a tagged union's members
// all are, not only those that hold nothing.
struct Lsp_Expected {
    Lsp_Expected_Kind kind;
    s32 last;
    s32 argument;
    bool in_case;
};

// Where the bare `.` at token `dot` takes its type from, by the tokens
// before it:
// - `=` after a chain: WRITTEN_TYPE when a `:` comes right before the
//   chain (`c: J.Color = .`, a default's `m: Mode = .`); VALUE when the
//   chain starts a statement, after no token, `;`, `}`, `defer` or a `{`
//   that is no literal's `.{` (`c = .`); else NONE, as for a written type
//   that is no name (`p: *Color = .`) or a literal's field
//   (`Ship.{mode = .`);
// - `==` or `!=` after a chain: VALUE;
// - `case`: CASE, the chain between the `if` (and its `#complete`) and the
//   `==` before the innermost `{` not closed before the `.`, as a switch
//   writes it, `if #complete m == {`;
// - `return`: RETURN;
// - `(` or `,` inside a call (lsp_call_at's, up to the `.`): ARGUMENT;
// - anything else, `x := .` or `a + .`: NONE.
Lsp_Expected lsp_expected_at(const Lsp_Before *b, s32 dot);

// The call around the cursor (lsp_call_at): the callee chain's last token,
// the `(`'s index, and the argument the cursor is in, the commas at the
// `(`'s own depth between it and the cursor.
struct Lsp_Call_At {
    s32 callee_last;
    s32 open;
    s32 argument;
};

// The call b's cursor is inside: from the innermost bracket not closed
// before the word, outward, a `[` is passed (`f(a[|`), a `{` ends the
// search (a block or a literal: no call), a `(` after a name, `)`, `]`,
// the `*` of `.*` or `context` is the call (false when no chain ends
// there), and a `(` after anything else (a keyword, an operator, `::`, a
// cast's `cast(T)`) is a group or a parameter list, passed. False with no
// call.
bool lsp_call_at(const Lsp_Before *b, Lsp_Call_At *out);

// Rig's directives (spec 2.7), with their '#', in the spec's order.
extern const char *const LSP_DIRECTIVES[21];

// Whether `directive` (as LSP_DIRECTIVES writes it) starts a statement or a
// top-level declaration: #if, #run, #load, #import, #scope_module,
// #scope_file, #scope_export and #through, the directives completion lists
// where one starts.
bool lsp_starts_a_statement(const char *directive);
