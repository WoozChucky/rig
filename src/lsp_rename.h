// lsp_rename.h: what rig lsp's rename reads in one program's index (issue
// #315). Rename asks more of an index than any other question: not only
// what a place means, but every place where the name can mean it, and
// whether each of them is known. A rename that edits the references the
// last check found and no more would leave behind the uses no check saw:
// a name in an #if branch not taken, in a generic's body no call
// instantiates, in a statement whose error the parser recovered from by
// dropping it. And a use in a generic's body that depends on its type
// parameters links only the declaration its first instance meant, so the
// others are found by no id (lsp_check.h's "references"). So rename reads
// the texts too: every identifier token of the old name in the
// declaration's region, lexed by Rig's own lexer (lsp_completion.h's
// lsp_tokens), never one in a comment or a string; and each one the index
// can't vouch for, with no reference at it and no declaration's own name
// there, is a finding that refuses the rename, saying where. Every rule
// errs toward refusing: a rename that would change what any written name
// means, or that can't see a place where the name may be used, is no
// rename the editor should apply.
//
// What the place is (lsp_rename_place): the declaration, D, a reference or
// a declaration's own name means, which may be refused at once: a
// library's or Rig's own (only the project's own names are renamed, as no
// edit of a read-only file is), the program's `main` (where it starts), a
// `#foreign` procedure with no C name after its library (its name is its
// C function's too), or one declared in an #if branch no program that
// reads its file took (lsp.cpp joins that over the programs).
//
// Where D's name can mean it, its region (lsp_rename_region): a local's
// or a local constant's scope from where it is visible; a parameter's,
// the top-level declaration that holds it, whose signature, #modify block
// and body (a generic struct's fields) may all name it; anything else,
// every project file of the program.
//
// The old name's findings in the region (lsp_rename_findings): each token
// classed by the tokens around it (lsp_token_use), a member after a `.`, a
// field's name before the `=` of a `.{` literal, a parameter's name before
// the `:` of a `(`, or a name. In an #if branch the check didn't take,
// nothing is known; in a generic's body with no instance, a name with no
// reference names what the instance would make it; a name with no
// reference in checked code where D is visible is one the check couldn't
// tell the meaning of. And every dependent
// reference to D, or in a project file written as D's name, is one whose
// meaning depends on the instance. Each finding names its place; the
// server drops one another program that reads the file vouches for
// (lsp_rename_settles), and refuses with the first left.
//
// The new name (lsp_rename_name, lsp_rename_clash): a name, no keyword,
// nothing predeclared; and no clash, the language's rules of names (spec
// 4.6-4.7) kept: not declared already in d's scope, nor a member of d's
// struct or enum; no reference to d that a declaration of the new name
// would take once renamed (hidden), no use of the new name that d would
// take (hides), and no name two imported modules would then both declare.
// The new name's findings are the old name's rule for #if branches, read
// for the new name: a use there may be one the rename would take.
//
// Then the messages, one for each refusal, with the places the server
// names (lsp_rename_message), and the JSON of the answers: the
// WorkspaceEdit (lsp_write_workspace_edit) and prepareRename's range and
// placeholder.
//
// Nothing here knows of the server: an Lsp_Index, a declaration and the
// texts the index's check read come in, hits go out, and lsp.cpp, which
// has the programs' answers and the open documents, joins them over every
// program that reads the file and says why it won't.

#pragma once

#include "base.h"
#include "json.h"
#include "lsp_completion.h"
#include "lsp_index.h"
#include "lsp_text.h"

// Why rename refuses, one message each (the server's design, section 5):
//
// - What the place is: a library's or Rig's own declaration (READ_ONLY); a
//   predeclared name, `it` or `int`, which links nothing (PREDECLARED_AT);
//   the program's main (MAIN); a #foreign procedure whose name is its C
//   function's (FOREIGN); one declared in an #if branch no program took
//   (DECLARED_UNCHECKED).
// - Where the old name or the new one is written that no check here
//   vouches for: an #if branch not taken (WRITTEN_IF), a file the exclude
//   setting leaves out (WRITTEN_EXCLUDED) or that no program reads
//   (WRITTEN_UNREAD), a statement the check couldn't tell the meaning of
//   (WRITTEN_UNLINKED); a use through a generic's body whose meaning
//   depends on the instance (DEPENDENT), or in a generic's body no call
//   instantiates (GENERIC_UNCHECKED); a place the rename would edit where
//   another program's name, a reference or a declaration's own, is
//   another declaration than the one renamed, which that program may not
//   know at all (OTHER_PROGRAM).
// - The new name: not a name (NOT_A_NAME), a keyword (KEYWORD), a
//   predeclared name (PREDECLARED); declared already in D's scope (SCOPE),
//   a member of D's struct or enum already (MEMBER); a reference to D that
//   another declaration of the new name would take (HIDDEN), a use of the
//   new name that D would take (HIDES), or one two imported modules, or
//   two using parameters' fields, would then both name (BOTH).
// - The checks it reads: checking is off (CHECKS_OFF), a program's last
//   check didn't answer (NO_ANSWER) or couldn't load it (NOT_LOADED), the
//   checks didn't end in time (TIMED_OUT), a file the request reads changed
//   while it waited, its own document or one a check it asked for read
//   before the edit (CHANGED), a place isn't where the check saw it
//   (MOVED), the project has too many files, or directories, to read
//   (TOO_MANY_FILES), or one of its files can't be read (UNREADABLE).
enum Lsp_Refusal_Kind {
    LSP_REFUSE_NONE,
    LSP_REFUSE_READ_ONLY,
    LSP_REFUSE_PREDECLARED_AT,
    LSP_REFUSE_MAIN,
    LSP_REFUSE_FOREIGN,
    LSP_REFUSE_DECLARED_UNCHECKED,
    LSP_REFUSE_WRITTEN_IF,
    LSP_REFUSE_WRITTEN_EXCLUDED,
    LSP_REFUSE_WRITTEN_UNREAD,
    LSP_REFUSE_WRITTEN_UNLINKED,
    LSP_REFUSE_DEPENDENT,
    LSP_REFUSE_GENERIC_UNCHECKED,
    LSP_REFUSE_OTHER_PROGRAM,
    LSP_REFUSE_NOT_A_NAME,
    LSP_REFUSE_KEYWORD,
    LSP_REFUSE_PREDECLARED,
    LSP_REFUSE_SCOPE,
    LSP_REFUSE_MEMBER,
    LSP_REFUSE_HIDDEN,
    LSP_REFUSE_HIDES,
    LSP_REFUSE_BOTH,
    LSP_REFUSE_CHECKS_OFF,
    LSP_REFUSE_NO_ANSWER,
    LSP_REFUSE_NOT_LOADED,
    LSP_REFUSE_TIMED_OUT,
    LSP_REFUSE_CHANGED,
    LSP_REFUSE_MOVED,
    LSP_REFUSE_TOO_MANY_FILES,
    LSP_REFUSE_UNREADABLE,
};

// What one index found: `kind`, and where, `file` and `at` the place (a
// token's start, a reference's, a declaration's name); `other` the
// declaration it clashes with, or the generic a use is in; `owner` a
// member clash's struct or enum, or BOTH's other field's struct. -1 for
// none.
struct Lsp_Rename_Hit {
    Lsp_Refusal_Kind kind;
    s32 file;
    s64 at;
    s32 other;
    s32 owner;
};

// Where a declaration's name can mean it (lsp_rename_region): [start, end)
// of file `file`; `file` -1 for every project file of the index, whole
// (start and end 0).
struct Lsp_Region {
    s32 file;
    s64 start, end;
};

// How a name token is used, by the tokens around it: a member, right after
// a `.` (`a.b`, `.FAST`); a field's name in a literal, right before an `=`
// inside a `{` that a `.` opens (`T.{c = 1}`, `.{f = 2}`); a parameter's
// name, right before a `:` inside a `(` (`(count: int) -> int`), which a
// procedure type's parameter list writes with no declaration, and which
// is never looked up; or a name, looked up by scope, anything else.
enum Lsp_Token_Use {
    LSP_USE_NAME,
    LSP_USE_MEMBER,
    LSP_USE_FIELD_NAME,
    LSP_USE_PARAMETER_NAME,
};

// How token i of `tokens` (lsp_tokens') is used (above). The `{` a field's
// name is in, and the `(` a parameter's, is the innermost bracket still
// open before it, by the brackets' matches.
Lsp_Token_Use lsp_token_use(Array<Lsp_Token> tokens, s64 i);

// Whether `name` is one of Rig's keywords (the lexer's table: `if`,
// `context`, `push_context`), which no declaration can take.
bool lsp_is_keyword(String name);

// Whether `name` is predeclared (spec 2.5): a built-in type's (types.cpp's
// NAMED_TYPES, `float` and `Type` among them), a built-in procedure's
// (checker.cpp's BUILTIN_PROCEDURES, the nine `array_*`), `size_of` and
// `type_info`, which the parser reads, the predeclared OS and
// Operating_System, or a for's implicit `it` and `it_index` and a case's
// `it`.
// None of them is a declaration of an index, so rename never renames them,
// and refuses them as a new name.
bool lsp_is_predeclared(String name);

// The refusal of declaration `d` of `x` itself, wherever it is used
// (`at` its name's place, `other` and `owner` -1), in this order: a
// read-only file's (READ_ONLY), the program's main, a top-level procedure
// named main of module 0 (MAIN); a #foreign procedure whose display names
// no C name after its library (FOREIGN). NONE for the rest. One declared in
// an #if branch no program took (DECLARED_UNCHECKED) no one index can tell:
// lsp.cpp's lsp_rename_read refuses it, each program that reads its file
// having left it unchecked (lsp_unchecked_at).
Lsp_Rename_Hit lsp_rename_place(const Lsp_Index *x, s32 d);

// The name of the module of declaration d's file, which a refusal of a
// read-only declaration names (`Basic`, `Preload`, `json`); empty for the
// program's own module, and for a file in none.
String lsp_rename_owner(const Lsp_Index *x, s32 d);

// Where the name of declaration `d` of `x` can mean it:
// - a parameter: the range of the top-level declaration that holds it
//   (lsp_top_level_at), the procedure's or the generic struct's whole, its
//   signature, #modify block and body or fields, none of which the
//   parameter's scope holds whole (a type parameter's is the #modify
//   block's, when there is one; a #foreign procedure's parameter has none);
// - any other declaration a scope holds, but an enum's member (a local, a
//   local constant): that scope's range from the offset the name is visible
//   from, in its file;
// - anything else (a top-level declaration, a field, an enum's member):
//   every project file, file -1.
Lsp_Region lsp_rename_region(const Lsp_Index *x, s32 d);

// The findings for `name`, in d's region of `x` (lsp_rename_region), into
// *out (cleared first), sorted by file and place, each place once;
// `texts[f]` is file f's text, the one the index's check read (only
// project files' are read). Each identifier token of `name` in the region
// (only those used as names for a region of one file, a local's or a
// parameter's), by the first rule it meets:
// - in an #if branch the check didn't take: WRITTEN_IF;
// - with `old_name` only:
//   - a reference at it, or a declaration's own name there: the index
//     vouches for it, nothing;
//   - in a generic's body no call instantiates: GENERIC_UNCHECKED, `other`
//     the top-level declaration that holds it (lsp_top_level_at);
//   - a name where d is visible (lsp_visible_named): WRITTEN_UNLINKED, a
//     statement the check dropped;
//   - anything else, nothing: a member or a field's name with no
//     reference is a built-in member's (an array's count) or an error the
//     program shows, a parameter's name with no declaration a procedure
//     type's, which names nothing, and a name where d isn't visible isn't
//     d.
// And, with `old_name`, every dependent reference that links d, wherever it
// is, and every one in a project file of the region whose text is `name`
// (a member or a literal's field name only when d is a field or an enum's
// member, which are all they name): DEPENDENT, `other` the top-level
// declaration that holds it. The new name (`old_name` false) has the
// WRITTEN_IF findings alone: a name in a generic's body that doesn't
// depend on its type parameters is linked by its shadow, and the clash
// rules read it. For a local or a local constant they are read in its
// scope whole, from its start: a body's #if makes no scope (spec 4.9), so
// the new name declared in a branch before d would be declared twice.
void lsp_rename_findings(Arena *a, const Lsp_Index *x, s32 d, String name, bool old_name, const String *texts,
                         Array<Lsp_Rename_Hit> *out);

// Whether index `x`, another program's that holds the file of `hit` (one of
// lsp_rename_findings'), as `file` among its files (-1, lsp_index_file's
// for a file it doesn't hold, vouches for nothing), vouches for the place:
// it has a reference there (WRITTEN_IF, GENERIC_UNCHECKED,
// WRITTEN_UNLINKED), or, for WRITTEN_IF in a file that is its project's,
// its check took the branch (the place is in none of its #if branches not
// taken); a read-only file's index has no such ranges to tell, so only a
// reference there settles it. A DEPENDENT one, or any other kind, never
// is.
bool lsp_rename_settles(const Lsp_Index *x, s32 file, const Lsp_Rename_Hit *hit);

// The top-level declaration of file `file` of `x` whose whole range holds
// `offset` (start <= offset < end), the last begun when a procedure was
// pasted into another's body (spec 9.2), or -1: the generic a use is in, as
// a refusal names it.
s32 lsp_top_level_at(const Lsp_Index *x, s32 file, s64 offset);

// The struct or union of `x` whose members hold field `field` (an anonymous
// member's fields are its container's), the first, or -1: what a BOTH of
// two fields names each one by (lsp_rename_clash).
s32 lsp_field_owner(const Lsp_Index *x, s32 field);

// ---------------------------------------------------------------------------
// The new name

// Whether `name` can be a declaration's new name: NOT_A_NAME when it isn't
// a name at all (spec 2.5: ASCII letters, digits and '_', not starting
// with a digit, and not empty); KEYWORD for a keyword; PREDECLARED for a
// predeclared name (lsp_is_predeclared), which the language lets a local
// hide and a top-level declaration take when it is a built-in type's, but
// which rename refuses everywhere: a written type looks a built-in type
// up apart from the scopes, which no rule here models. NONE for a name.
Lsp_Refusal_Kind lsp_rename_name(String name);

// The first clash of renaming declaration `d` of `x` to `new_name` (a name,
// lsp_rename_name's NONE, not d's own), in this order, `texts` as for
// lsp_rename_findings:
// - MAIN, at d's name: a top-level declaration of the program's module
//   renamed main would be where the program starts.
// - SCOPE, at d's name, `other` the declaration of the new name: in d's
//   scope, any one, wherever it is visible from (a local's, or a
//   parameter's, the scopes its procedure's parameters are in: its body's
//   and its #modify block's), or an implicit name of it (`other` -1); a
//   parameter or a generic struct's field of the top-level declaration
//   that holds a parameter; for a generic struct's field, its anonymous
//   members' too, its parameters, declared beside its fields; for a
//   top-level declaration, any top-level declaration of its module, of
//   any file and any visibility (a scope's top level is one set of names,
//   spec 4.6; two files' #scope_file names, which never meet, are refused
//   too, stricter than the spec), and Preload's public ones, which no
//   top-level declaration may take. One in an #if branch not taken is left
//   to the new name's findings.
// - MEMBER, at d's name, `other` the member, `owner` the struct or enum:
//   for a field, any member of the new name, at any depth of `using`
//   fields, of its struct or union or of any that reaches it through
//   `using` fields, where `a.NEW` would then mean two things; for an
//   enum's member, any member of its enum.
// - HIDDEN, at a reference to d written as a name (lsp_token_use): a
//   declaration of the new name visible there comes before d
//   (lsp_visible_named, with a type or constant parameter, `$T`, and a
//   generic struct's parameter visible through the whole procedure or
//   struct that has it, its signature and fields too, after the blocks
//   and the using parameters' fields, spec 4.7), and would take the
//   reference once d is renamed; `other` that declaration. For a library
//   renamed libc, at its first reference, after #foreign, where libc is
//   the C runtime always (spec 7.6), `other` -1.
// - HIDES, at a use of the new name in d's region, written as a name and
//   no declaration's own: d is visible there (as for HIDDEN) and comes
//   before the declaration the new name names now, or the new name names
//   nothing (an error), so the use would name d once renamed; `other` the
//   declaration it names now, or -1.
// - BOTH, in either of those two places, instead: d and the other are two
//   imported modules' (LSP_TIER_IMPORTED), whose public names of one name
//   the checker refuses as ambiguous, whichever comes first, `other` the
//   other module's; or two fields that one scope's `using` parameters
//   bring at one depth, whose name the checker refuses as ambiguous too
//   (spec 3.21), `other` the other field and `owner` its struct
//   (lsp_field_owner).
// A member's use (`a.b`, `.FAST`) and a literal's field name are only the
// member rule's: they aren't looked up by scope. A use of the new name in
// an #if branch not taken is the new name's findings', which the server
// asks between the member rule and the hidden one, and isn't read here.
// NONE, with file -1, for none.
Lsp_Rename_Hit lsp_rename_clash(Arena *a, const Lsp_Index *x, s32 d, String new_name, const String *texts);

// ---------------------------------------------------------------------------
// Messages

// A refusal, the server's join of the programs' hits: its kind and what
// its message names. A place, `where` and `other_where`, is `FILE:LINE`,
// FILE relative to the workspace folder that holds it, else absolute.
// - `name`: the name renamed, the old one (BOTH: the name written at
//   `where`, the old one at a reference to the renamed declaration, the
//   new one at a use of it; MAIN names main itself, either name);
// - `new_name`: the name asked for;
// - `other_name`: the other declaration's name, the generic's for
//   DEPENDENT and GENERIC_UNCHECKED;
// - `owner`: READ_ONLY's module (empty for a library's file in none); for
//   a read-only other declaration, which has no place a message names,
//   its module (`Basic's 'print'`); FOREIGN's library; MEMBER's struct,
//   union or enum; BOTH's other module, or of two fields the other's
//   struct;
// - `where`: the place the refusal is at; `other_where`: the other
//   declaration's, empty for a read-only other or none;
// - `path`: the file, main file or project directory a refusal of the
//   checks or of the walk names (UNREADABLE's file, named as `where`'s
//   FILE is); OTHER_PROGRAM's program's main file;
// - `milliseconds`: TIMED_OUT's wait;
// - `enum_member`: MEMBER's other is an enum's member, not a field;
// - `renamed_owner`: BOTH's module of the renamed declaration, or of two
//   fields its struct;
// - `most`: TOO_MANY_FILES's most files the walk reads, or with
//   `directories` the most directories it lists.
struct Lsp_Refusal {
    Lsp_Refusal_Kind kind;
    String name, new_name, other_name, owner, where, other_where, path;
    s64 milliseconds;
    bool enum_member;
    String renamed_owner;
    s64 most;
    bool directories;
};

// The message of refusal `r`, in `a`, the server's design's (section 5) and
// its plan's, one each:
//
//   'print' is Basic's; only the project's own names can be renamed
//   'limit' is also written at main.rig:32, in an #if branch not checked here
//   'total' at main.rig:20 would then name the 'speed' declared at main.rig:19
//   rename waited 10 s for the checks of shared.rig's programs; try again once they've ended
//
// and so on for each kind; empty for NONE.
String lsp_rename_message(Arena *a, const Lsp_Refusal *r);

// Seconds from milliseconds, as few digits as they need: 10, 0.3, 1.25,
// 0.21 (a check's time limit in the server's log, a rename's wait).
String lsp_seconds(Arena *a, s64 milliseconds);

// ---------------------------------------------------------------------------
// JSON

// One edit: a name's range, which the new name replaces.
struct Lsp_Text_Edit {
    Lsp_Position start, end;
};

// The edits of one file: its URI, its open document's version
// (`versioned`) or none, a closed file's, and its edits, in order.
struct Lsp_File_Edits {
    String uri;
    s64 version;
    bool versioned;
    Array<Lsp_Text_Edit> edits;
};

// Writes rename's WorkspaceEdit into `w`, the files in order, each edit
// {"range":R,"newText":NEW}. With `document_changes` (the client's
// workspace.workspaceEdit.documentChanges), {"documentChanges":[
// {"textDocument":{"uri":U,"version":V},"edits":[...]},...]}, V null for a
// file that isn't open, so that a client refuses an edit of an open
// document that changed since; otherwise {"changes":{U:[...],...}}. No
// files is an empty edit: {"changes":{}} or {"documentChanges":[]}.
void lsp_write_workspace_edit(Json_Writer *w, Array<Lsp_File_Edits> files, String new_name, bool document_changes);

// Writes prepareRename's answer into `w`: {"range":R,"placeholder":NAME}, the
// range of the name at the place and the name as written.
void lsp_write_prepare_rename(Json_Writer *w, Lsp_Position start, Lsp_Position end, String placeholder);
