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
//
// Then what those names and chains mean in one index, at the place the
// cursor maps back to: the names visible there, nearest first, by the
// checker's tiers (lsp_visible_names); a chain's type, from what the check
// saw where the chain is untouched since, else by its names
// (lsp_chain_type); the procedure a call's callee names
// (lsp_chain_callee); a type's members, a value's after `.`, a type's after
// its name, a module's public names, or the members a bare `.` may name
// (lsp_members); and an argument's parameter's type (lsp_parameter_type).
// The index's type names are unqualified text (`*Ship`, `[..]Json_Value`):
// a type's shape, a pointer, an array, a view, a resizable array or a
// string, reads from its first characters, and its struct, union or enum
// is the declaration the index peeled it to.
//
// Last, completion's answer: its items, their kinds, their order, and the
// CompletionList's JSON. lsp.cpp makes the items of the names and members
// found here, each with what the server alone knows, its declaration's
// URI and its name's place in the text now.
//
// And signature help's: the parameters of a procedure's display, each one's
// bytes in it, the one an argument fills, and the SignatureHelp's JSON, its
// parameters' offsets in the editor's units. The call and its procedure
// are lsp_call_at's and lsp_callee's, as above.
//
// And inlay hints' JSON. They read no text before a cursor: lsp.cpp finds
// each `x := value` declaration the index has a type for (its "inferred"),
// still as the check read it, and gives its type and place here.
//
// Rename (issue #315) reads two of these too: a whole text's tokens
// (lsp_tokens), where a name written in a comment or a string is none, and
// the declarations of chosen names visible at a place, none hidden
// (lsp_visible_named), to see what a name means there and what it would
// mean once another is renamed.

#pragma once

#include "base.h"
#include "json.h"
#include "lexer.h"
#include "lsp_diagnostics.h"
#include "lsp_index.h"
#include "lsp_text.h"

// Where the cursor is: in the code, or in a comment or a string, where
// completion and signature help answer nothing.
enum Lsp_Inside {
    LSP_IN_CODE,
    LSP_IN_COMMENT,
    LSP_IN_STRING,
};

// One token of a text (before the cursor, or the whole text, lsp_tokens):
// its kind, its bytes [start, end) in the text (text: those bytes, a
// directive's with its '#', a string's with its quotes), and, for a bracket
// ( ) [ ] { }, the index of its partner among the tokens: -1 for one with
// none, an opening one not closed before the word or the text's end (or
// given up, see lsp_before), or a closing one with no opening one of its
// kind still open before it.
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

// Every token of `text`, the whole of it, into *out (cleared first), as
// lsp_before reads the text before the word: Rig's lexer's tokens,
// TOKEN_ERRORs included, the end of the file left out, so a comment is in
// none and a string is one; each [start, end) by Rig's lines, a byte-order
// mark's three bytes counted; brackets matched. A name that ends the text
// is a token like any other. Rename (issue #315) reads a file's names
// this way, never one in a comment or a string. Their texts point into
// `text`; *out is on the heap, the caller's to free. Decoded strings are
// allocated in `a`.
void lsp_tokens(Arena *a, String text, Array<Lsp_Token> *out);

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
// NONE and RETURN; `argument` an ARGUMENT's index, from 0, else -1.
struct Lsp_Expected {
    Lsp_Expected_Kind kind;
    s32 last;
    s32 argument;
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
// cast's `cast(T)` or `cast,trunc(T)`, or the modifier of `cast,trunc(`,
// which opens the type) is a group, a cast's type or a parameter list,
// passed. False with no call.
bool lsp_call_at(const Lsp_Before *b, Lsp_Call_At *out);

// Rig's directives (spec 2.7), with their '#', in the spec's order.
extern const char *const LSP_DIRECTIVES[22];

// Whether `directive` (as LSP_DIRECTIVES writes it) starts a statement or a
// top-level declaration: #if, #run, #load, #import, #scope_module,
// #scope_file, #scope_export and #through, the directives completion lists
// where one starts.
bool lsp_starts_a_statement(const char *directive);

// ---------------------------------------------------------------------------
// Names and types in one index

// How near a visible name is, the nearest first (lsp_visible_names): a
// scope's, the file's top level's (its #scope_file names and its module's),
// an imported module's, Preload's, a built-in name, and a keyword, which
// completion adds after the names.
enum Lsp_Tier {
    LSP_TIER_SCOPE,
    LSP_TIER_TOP,
    LSP_TIER_IMPORTED,
    LSP_TIER_PRELOAD,
    LSP_TIER_BUILT_IN,
    LSP_TIER_KEYWORD,
};

// What a visible name is: a declaration of the index; a name a scope holds
// that is no declaration (a for's it and it_index, a tagged case's it); a
// built-in type (`int`, `string`); a built-in procedure (`array_add`,
// `size_of`, `type_info`); the predeclared constant OS; or its enum,
// Operating_System.
enum Lsp_Name_Kind {
    LSP_NAME_DECLARATION,
    LSP_NAME_IMPLICIT,
    LSP_NAME_BUILT_IN_TYPE,
    LSP_NAME_BUILT_IN_PROCEDURE,
    LSP_NAME_OS,
    LSP_NAME_OPERATING_SYSTEM,
};

// A visible name: `declaration` is a declaration's id (a field a `using`
// parameter brings included), -1 for the other kinds; `type` and
// `type_declaration` are an implicit name's type's name and its struct,
// union or enum (or -1), empty and -1 for the others. `name` points into
// the index, or at a static string.
struct Lsp_Name {
    String name;
    Lsp_Name_Kind kind;
    s32 declaration;
    Lsp_Tier tier;
    String type;
    s32 type_declaration;
};

// The names visible at `offset` of file `file` of `x` (an offset in the text
// the index's check read) into *out (cleared first), nearest first, each
// name once, a nearer one hiding a farther one of its name:
// - The innermost scope holding the offset (start <= offset < end), then
//   each one's parent (not a body a procedure was pasted into, spec 9.2,
//   which holds the offset too): each one's names visible from the offset
//   on (`from <= offset`), then its implicit names, then the members its
//   `using` parameters bring, their structs' and those their own `using`
//   fields reach, the structs of all of them together at depth 0, depth by
//   depth, in parameter order (spec 3.21). LSP_TIER_SCOPE. A read-only file
//   has no scopes: its places see the top level alone.
// - The top level, by check_visible_names' tiers (checker.cpp): the file's
//   #scope_file names, then its module's (LSP_TIER_TOP); the public names
//   of the modules the file and its module import, each module once
//   (LSP_TIER_IMPORTED); Preload's public names, unless the file is in
//   Preload or imports it (LSP_TIER_PRELOAD). Public, as the checker's
//   public_name has it: `export`, and `#scope_module` in the program's own
//   module, 0, where it means `#scope_export` (spec 2.14); a named import
//   never. A declaration in an #if branch the check didn't take (an "if"
//   unchecked range) is left out, unless the offset is in that branch
//   too, where its names come first in their tier.
// - The `__` names of LSP_TIER_IMPORTED and LSP_TIER_PRELOAD, the
//   runtime's own (Preload's __malloc), only `with_double_underscore`:
//   when the word typed starts with `__`, or for the names a chain typed
//   in full may start with.
// - The built-in names (LSP_TIER_BUILT_IN): the types the checker names
//   (types.cpp's NAMED_TYPES), the built-in procedures (checker.cpp's
//   BUILTIN_PROCEDURES, size_of and type_info), OS and Operating_System.
void lsp_visible_names(const Lsp_Index *x, s32 file, s64 offset, bool with_double_underscore, Array<Lsp_Name> *out);

// The declarations of `names` visible at `offset` of file `file` of `x`
// into *out (cleared first): lsp_visible_names' walk, the `__` names
// included, keeping only the names among `names`, every one of them, none
// hidden: a scope's `x` and an outer scope's both, the inner first; a
// parameter and the field of its name a `using` parameter brings, and a
// field reached at each depth of `using` fields; the file's `Entity` and
// Preload's; two imported modules' `y` both, in the walk's order. So the
// first of each name is the one lsp_visible_names gives, what the name
// means there, and the rest what it would mean were the nearer ones gone
// or renamed (rename, issue #315, asks this for the old name and the new
// one at once). Implicit and built-in names are listed as
// lsp_visible_names lists them.
void lsp_visible_named(const Lsp_Index *x, s32 file, s64 offset, Array<String> names, Array<Lsp_Name> *out);

// The first of `names` named `name`, the nearest; null for none.
const Lsp_Name *lsp_find_name(Array<Lsp_Name> names, String name);

// A type, as completion follows it: `text` its name as the index writes it
// (type_name: `*Ship`, `[..]Ship`, `string`); `declaration` the struct,
// union or enum it peels to, or -1; `module` a named import's module, or
// -1 (its text the import's name); `names_type`: the expression names the
// type itself (`Mode`, `Ship`), not a value of it.
struct Lsp_Type {
    String text;
    s32 declaration;
    s32 module;
    bool names_type;
};

// The type of what `declaration` of `x` names, into *out:
// - a global, a local, a parameter or a field: its display's type, the
//   text after "NAME: ", and its type_declaration; a `..T` parameter's is
//   `[]T`;
// - a constant whose value is its type_declaration's name, alone or after
//   a named import's (`Alias :: Ship`, `A :: J.Ship`): a type alias, which
//   names it; one whose value is that name's struct literal or member
//   (`Ship.{...}`, `Mode.FAST`): a value of it; one of any other value (an
//   array's, `Ship.[...]`, a pointer type's alias, `*Ship`, a #run), none;
// - a struct, a union or an enum: itself, names_type;
// - an enum member: a value of its enum;
// - a named import: its module.
// False for any other (a procedure, a library), and for a declaration
// whose type isn't said (a display with no type, a constant with no
// type_declaration, or one of those other values). A text made, a
// `..T` parameter's, is in `a`.
bool lsp_declaration_type(Arena *a, const Lsp_Index *x, s32 declaration, Lsp_Type *out);

// The type of the chain `steps` (lsp_chain's, its ranges in the file's text
// now) in file `file` of `x`, into *out; `names` the names visible at the
// place (lsp_visible_names), `edits` the file's count edits since the
// check. Step by step:
// - Evidence first: the expression up to a step, when it is untouched
//   since the check (it maps back through the edits, lsp_edits_unmap, and
//   no edit is inside it, lsp_edits_untouched), is the type of the index's
//   "types" entry with exactly its range; a NAME's or a MEMBER's name with
//   a reference of the index at exactly its place is that reference's
//   declaration. That answers what the names alone can't, a generic's
//   call (`make(int)[0]`).
// - Else the head by its name among `names`: a declaration's type
//   (lsp_declaration_type), an implicit name's, a built-in type's name,
//   OS (a value of Operating_System) and Operating_System; a procedure,
//   only to be called. The keyword `context` is a value of Preload's
//   Context: the struct named Context among the top-level declarations of
//   the files of the index's Preload module.
// - `.NAME`: on a module, its public declaration NAME (lsp_members', a
//   `__` one too, when it is written); on a value of a struct or an
//   untagged union, through one pointer, its member NAME, its own first,
//   then those its `using` fields bring, depth by depth (spec 5.12); on an
//   array, a view, a resizable array or a string, never through a pointer
//   (spec 5.12), a built-in member (lsp_members'); on an enum's name, a
//   value of it, when it has a member NAME, and on a tagged union's, when
//   that member holds nothing. A tagged union's value has none: a switch
//   reads its members, never `.` (spec 5.12).
// - `[...]`: one leading `[N]`, `[]`, `[..]` or `*` taken off the text; a
//   string's element is a u8.
// - `(...)`: a procedure's result and result_declaration.
// - `.*`: one leading `*` taken off.
// False when a step can't be followed: an unknown name, a member through
// two pointers, a call of no procedure (or one with no result known), a
// generic's T. Texts made (`*Ship`, a resizable array's data) are in `a`.
bool lsp_chain_type(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits,
                    s64 count, Array<Lsp_Step> steps, Lsp_Type *out);

// The declaration a callee chain names (the chain before a call's `(`,
// its last step a NAME or a MEMBER), its steps before the last followed as
// lsp_chain_type follows them, its last found as lsp_chain_type finds a
// name or a member: a procedure, or a global, a local, a parameter or a
// field whose display's type starts with '(' (a procedure value). -1 for
// anything else, a constant too. What a bare `.`'s argument place
// (lsp_expected_at) and signature help read when no "calls" entry of the
// index answers.
s32 lsp_chain_callee(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits,
                     s64 count, Array<Lsp_Step> steps);

// A member completion lists: its name; its declaration, -1 for a built-in
// one (an array's count) or Operating_System's; `detail`, what it is (the
// declaration's display, `count: int`, `Operating_System.LINUX`); `order`,
// its place among the members (its struct's own from 0, then those `using`
// fields bring from 0 again, `through_using`).
struct Lsp_Member {
    String name;
    s32 declaration;
    String detail;
    s32 order;
    bool through_using;
};

// The members of `type` into *out (cleared first), by what is completed:
// - a module: its public declarations (lsp_visible_names' public), in
//   order; its `__` names, the runtime's own, only
//   `with_double_underscore`, when the word typed starts with `__`;
// - a type's name (names_type) with no `expected`, after `Mode.`: an
//   enum's members, Operating_System's, and a tagged union's members that
//   hold nothing (`: void`), the values its name makes (spec 3.20);
// - a value with no `expected`, after `x.`: through one pointer (none
//   through two), a struct's or an untagged union's members, its own
//   first, then those its `using` fields bring, depth by depth, each name
//   once, the nearer hiding the farther (spec 5.12); never through a
//   pointer (spec 5.12), an array's, a view's or a string's count and
//   data, and a resizable array's allocated and allocator too (Preload's
//   Allocator); a tagged union's none, which a switch reads, never `.`
//   (spec 5.12);
// - a bare `.`'s type (`expected` not LSP_EXPECT_NONE, the type or a value
//   of it, with no pointer or array): an enum's members, Operating_System's,
//   a tagged union's members in a `case` (LSP_EXPECT_CASE) and only those
//   that hold nothing elsewhere (after `==` or `=`).
// Anything else has none. Texts made are in `a`.
void lsp_members(Arena *a, const Lsp_Index *x, Lsp_Type type, Lsp_Expected_Kind expected, bool with_double_underscore,
                 Array<Lsp_Member> *out);

// The struct, union or enum the type of `procedure`'s parameter for
// argument `argument` (from 0) peels to, or -1: its parameter_types'
// entry; an argument past the last parameter, when that is a `..T` one,
// is its; any other past the last, or a procedure with no parameter_types,
// -1.
s32 lsp_parameter_type(const Lsp_Index *x, s32 procedure, s32 argument);

// The top-level procedure of file `file` of `x` whose range holds `offset`
// (start <= offset < end), the last begun when one was pasted into another's
// body (spec 9.2), or -1: the procedure a `return .` returns from.
s32 lsp_procedure_at(const Lsp_Index *x, s32 file, s64 offset);

// The procedure the call whose `(` is b's token `open` calls, `callee_last`
// the callee chain's last token (lsp_call_at's): when the callee and its
// `(` are untouched since the check (the range from the chain's head to
// the `(` maps back through the file's `count` edits, and none is inside
// it, so a name retyped just before the `(` isn't), the procedure of the
// index's "calls" entry whose open_paren is there, which knows a
// generic's instance and a callee no name says; else the declaration the
// callee chain names (lsp_chain_callee), -1 for none.
s32 lsp_callee(Arena *a, const Lsp_Index *x, s32 file, Array<Lsp_Name> names, const Lsp_Edit *edits, s64 count,
               const Lsp_Before *b, s32 callee_last, s32 open);

// The type the value at a bare `.` must be, where `e` (lsp_expected_at's,
// of b's tokens) says it is known, into *out; `offset` the place in the
// text the index read, `names` the names visible there, `edits` the
// file's count edits since the check:
// - WRITTEN_TYPE, VALUE, CASE: the type of the chain e.last ends
//   (lsp_chain_type), a type's name (`c: Color = .`) or a value's
//   (`c = .`, `if s.mode == .`, a switch's subject);
// - RETURN: the first result of the procedure that holds the offset
//   (lsp_procedure_at);
// - ARGUMENT: the type of the parameter of the callee (lsp_callee) the
//   argument fills, as written, `Mode`, a ..T parameter's T for every
//   argument from it on (lsp_parameter_type), so that a pointer's or an
//   array's, which lsp_members gives none of, has none; Operating_System,
//   which no declaration of the index is, with declaration -1.
// False for NONE, and where the type isn't known. A text made is in `a`.
bool lsp_expected_type(Arena *a, const Lsp_Index *x, s32 file, s64 offset, Array<Lsp_Name> names,
                       const Lsp_Edit *edits, s64 count, const Lsp_Before *b, Lsp_Expected e, Lsp_Type *out);

// ---------------------------------------------------------------------------
// Completion's answer

// The protocol's CompletionItemKinds that completion gives: a procedure, a
// built-in procedure too, a Function; a struct, a union and a built-in type
// a Struct; an enum, Operating_System too, an Enum; an enum member, an
// Operating_System member too, an EnumMember; a field and a built-in member
// (an array's count) a Field; a constant, OS too, a Constant; a global, a
// local, a parameter and an implicit name (a for's it) a Variable; a module
// and a library a Module; a keyword and a directive a Keyword.
const s32 LSP_ITEM_FUNCTION = 3;
const s32 LSP_ITEM_FIELD = 5;
const s32 LSP_ITEM_VARIABLE = 6;
const s32 LSP_ITEM_MODULE = 9;
const s32 LSP_ITEM_ENUM = 13;
const s32 LSP_ITEM_KEYWORD = 14;
const s32 LSP_ITEM_ENUM_MEMBER = 20;
const s32 LSP_ITEM_CONSTANT = 21;
const s32 LSP_ITEM_STRUCT = 22;

// A declaration's kind as a CompletionItemKind (the list above).
s32 lsp_completion_kind(Lsp_Declaration_Kind kind);

// Whether `keyword` (the lexer's, `if`, `true`) is one that is a value, or
// starts one: true, false, null, cast and context, the keywords completion
// lists where a value goes; every keyword is listed where a statement
// starts.
bool lsp_value_keyword(String keyword);

// A completion item, in the text now: its label, the name (`#load` for a
// directive); its kind (above); `detail`, what it is, empty for none; its
// sort text (lsp.cpp says how it's made: a names list's tier digit then
// the label, a members list's place in it); the word it replaces, [from,
// to), in the editor's positions; and, for an item that is a declaration,
// `uri` and `at`, its file's URI and its name's offset in that file's text
// now, which completionItem/resolve finds it by. `uri` is empty for any
// other item.
struct Lsp_Completion_Item {
    String label;
    s32 kind;
    String detail;
    String sort;
    Lsp_Position from, to;
    String uri;
    s64 at;
};

// Sorts `items` by their sort texts, then by their labels, byte by byte, a
// shorter text before a longer one it starts: the order the editor shows
// them in when nothing is typed.
void lsp_sort_items(Array<Lsp_Completion_Item> *items);

// The sort text of a member (an Lsp_Member) in a members list, in `a`: 0
// for a struct's own, 1 for one its `using` fields bring, then its order,
// ten digits, as wide as any s32's, so that sorted as text the list keeps
// its order, a module's of thousands of names too.
String lsp_member_sort(Arena *a, bool through_using, s32 order);

// A CompletionList, written into `w` as the value of the caller's "result"
// key: {"isIncomplete":B,"items":[...]}, each item, in the array's order,
// {"label":L,"kind":K,"detail":D,"sortText":S,"textEdit":{"range":R,
// "newText":L},"data":{"uri":U,"at":N}}, its "detail" only when it has one
// and its "data" only for a declaration. The text inserted is the label as
// it is, plain text, no snippet: a procedure's name alone, as it suits
// every place a name goes, a call, a procedure value, an #run.
void lsp_write_completion_list(Json_Writer *w, bool incomplete, Array<Lsp_Completion_Item> items);

// ---------------------------------------------------------------------------
// Signature help

// A parameter's bytes in a signature's label, [start, end).
struct Lsp_Span {
    s64 start, end;
};

// The parameters of `label` into *out (cleared first), each one's bytes in
// it: `label` is a procedure's display, `steer :: (using s: *Ship, steps:
// int = 2) -> *Ship`, its parameters the list right after its `::`, or a
// procedure value's, `op: (int) -> int`, its parameters the list its type
// starts with, right after its `:`. The list is split at the commas of its
// own depth outside strings (a default's `"a, (b"`, a procedure type's
// `(int, int)`), each parameter trimmed, as written: `using s: *Ship`,
// `steps: int = 2`, a C variadic's `..`, a generic's `$T: Type`. One cut
// short, with no `)`, ends at the label's end. None for a label with no
// such list: `main :: ()`, a value of another type, a name alone.
void lsp_signature_parameters(String label, Array<Lsp_Span> *out);

// The index of the parameter argument `argument` (from 0) fills, of
// `label`'s parameters `spans` (lsp_signature_parameters'): its own, or a
// variadic one's before it, `..` or a `..T` one's (`rest: ..int`), which
// takes every argument from its own on. Past the last of a procedure with
// neither, the argument's index as it is, which shows no parameter active.
s32 lsp_active_parameter(String label, Array<Lsp_Span> spans, s32 argument);

// A SignatureHelp, written into `w` as the value of the caller's "result"
// key: {"signatures":[{"label":L,"documentation":{"kind":K,"value":D},
// "parameters":[...]}],"activeSignature":0,"activeParameter":N}, one
// signature, as Rig has no overloading. Its "documentation" only with one,
// Markdown or plain text. Each parameter's label is [start, end], its
// span's bytes made `e`'s units in `label`, with `offsets` (a client that
// takes them: labelOffsetSupport), else its text.
void lsp_write_signature_help(Json_Writer *w, String label, String documentation, bool markdown,
                              Array<Lsp_Span> spans, bool offsets, Lsp_Encoding e, s32 active);

// ---------------------------------------------------------------------------
// Inlay hints

// The type of an `x := value` declaration, `type` (the index's "inferred":
// `int`, `*Ship`), shown at `at`, the editor's position just past its name
// in the text now.
struct Lsp_Inlay_Hint {
    Lsp_Position at;
    String type;
};

// The InlayHints `hints`, written into `w` as the value of the caller's
// "result" key, in the array's order: [{"position":P,"label":": TYPE",
// "kind":1}, ...], each a Type hint (kind 1), its label read as the type
// written after the name, `count: int`.
void lsp_write_inlay_hints(Json_Writer *w, Array<Lsp_Inlay_Hint> hints);
