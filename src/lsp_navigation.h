// lsp_navigation.h: what rig lsp's questions about the code read in one
// program's index (issue #313): hover, go to definition and type
// definition, references, document highlights, and document and workspace
// symbols. Each question but the symbols names a place, a file and an
// offset in its text (a file's symbols name the file, the workspace's a
// query); the answer is what the program's last check (lsp_index.h) knows
// of it: a name's declaration, its comment, its type, the file a string
// names, the other places that name it. Nothing here knows of the server:
// an Lsp_Index, offsets and texts come in, entries and JSON go out, and
// lsp.cpp, which has the programs' answers and the open documents, asks.
//
// What is at a place (lsp_index_at) is the first of: a name, a reference
// or a declaration's own, the offset inside it; a #load's or #import's
// string, its quotes included; with `touching`, a name that ends at the
// offset, so a keyboard cursor just past a name means it (a hover's place
// is the character under the mouse, so hover asks without it); and the
// smallest expression the index has a type for (a call, a member) around
// the offset. Outside every such expression, a keyword, a built-in name
// (`int`, `size_of`, which link nothing) and white space are nothing;
// inside one, they are that expression: `array_pop` in `array_pop(*a)`,
// or the space after a call's comma, is the call.
//
// The index's offsets are in the texts its check read, and the editor may
// have typed since. lsp.cpp maps each one through the edits (lsp_text.h's
// lsp_edits_map and lsp_edits_unmap), and asks here whether what the index
// saw is still there: no edit since inside it (lsp_edits_untouched), and,
// for a name, nothing typed on to it, so that `length` made `lengthx` is no
// longer `length` (lsp_whole_name). An answer that isn't still there is
// left out until the next check (with check onType, the one that edit
// asked for).
//
// The answers' JSON is written into a Json_Writer, after the caller's
// "result" key, in the protocol's shapes: a range as lsp_diagnostics.h's
// lsp_write_range writes it, a Location, a Hover, DocumentHighlights,
// DocumentSymbols or SymbolInformations, and the workspace's
// SymbolInformations.

#pragma once

#include "base.h"
#include "json.h"
#include "lsp_diagnostics.h"
#include "lsp_index.h"
#include "lsp_text.h"

// What lsp_index_at found.
enum Lsp_Hit_Kind {
    LSP_HIT_NONE,
    LSP_HIT_REFERENCE,    // a name that links a declaration
    LSP_HIT_DECLARATION,  // a declaration's own name
    LSP_HIT_STRING,       // a #load's or #import's string
    LSP_HIT_TYPE,         // an expression with a type: a call, a member
};

// A place in an index: `entry` is the reference's, string's or type's index
// in its section, or the declaration's id for LSP_HIT_DECLARATION;
// `declaration` is the declaration the name means, or the struct, union or
// enum an expression's type is, -1 for none (always for a string, whose
// file is its entry's target). [start, end) is the name, the string or the
// expression, in the text of the index's file. For LSP_HIT_NONE, entry and
// declaration are -1, start and end 0.
struct Lsp_Hit {
    Lsp_Hit_Kind kind;
    s32 entry;
    s32 declaration;
    s64 start, end;
};

// What is at `offset` in file `file` of `x` (the header's order): a name
// or a string with start <= offset < end; with `touching`, a name with end
// == offset; then the smallest type's range with start <= offset < end, the
// first of equal ones; else LSP_HIT_NONE.
Lsp_Hit lsp_index_at(const Lsp_Index *x, s32 file, s64 offset, bool touching);

// Whether `offset` of file `file` of `x` is in an #if branch its check
// didn't take (an "if" unchecked range, start <= offset < end): the index
// declares the branch's names but knows nothing of what they mean, so
// another program that took the branch answers first. A generic's body
// with no instance is no such branch: the index links its names, as every
// program that reads it does.
bool lsp_unchecked_at(const Lsp_Index *x, s32 file, s64 offset);

// The declaration whose name is at `at` in file `file` of `x`, or -1: how a
// declaration is known across indexes (no two declarations of an index
// share a place).
s32 lsp_declaration_named(const Lsp_Index *x, s32 file, s64 at);

// The enum whose members hold `member`, an enum member, or -1.
s32 lsp_enum_of(const Lsp_Index *x, s32 member);

// Where go to type definition goes from `declaration`: a struct, a union or
// an enum is its own; an enum member's is its enum (lsp_enum_of); a
// procedure, a module or a library has none, -1; any other's (a field, a
// local, a parameter, a global, a constant) is its type_declaration, the
// struct, union or enum its type is, or -1.
s32 lsp_type_definition(const Lsp_Index *x, s32 declaration);

// The file a module declaration (a named import, `J :: #import "json"`)
// names: the target of the string inside its range, its module's
// module.rig. -1 for a declaration that isn't a module, or one with no
// string in its range.
s32 lsp_module_target(const Lsp_Index *x, s32 declaration);

// Whether no edit of edits[0..count) replaced or inserted bytes strictly
// inside [start, end), the range carried through each edit in turn as
// lsp_edits_map carries it: an insert at its start or its end, or an edit
// that ends at its start or starts at its end, leaves it untouched (and
// moves it, or not); an edit that replaces any byte of it, or inserts
// between two of them, touches it. An empty range is carried as its start,
// the byte after it: an insert at it or an edit that ends at it moves it,
// and an edit that replaces that byte touches it, it is gone.
bool lsp_edits_untouched(const Lsp_Edit *edits, s64 count, s64 start, s64 end);

// Whether [start, end) of `text` is still a whole name as written: 0 <=
// start <= end <= text.count, and neither the byte just before `start` nor
// the one at `end` is an ASCII letter, digit or '_' (lsp_name_end's name
// bytes), which would make the name another, longer one. The bounds are
// checked first: an index's offset may lie past its text's end.
bool lsp_whole_name(String text, s64 start, s64 end);

// Whether `query`'s bytes are in `name`, in order but not necessarily
// together, ASCII letters in either case: "mw" matches make_world, "MN"
// main, "vec" Vec2; "nm" doesn't match main. An empty query matches every
// name. Workspace symbols' search.
bool lsp_matches(String name, String query);

// A declaration's kind as the protocol's SymbolKind: a procedure 12
// (Function), a struct or a union 23 (Struct), an enum 10, an enum member
// 22 (EnumMember), a field 8, a constant 14, a global 13 (Variable), a
// module 2, a library 4 (Package). A local and a parameter, which are never
// symbols, are 13 too, so every kind has one.
s32 lsp_symbol_kind(Lsp_Declaration_Kind kind);

// A hover's text, in the arena: `code`, Rig (a declaration's display, an
// expression's type), then `comment` after a blank line, when there is one.
// With `markdown`, the code is a ```rig block and the comment follows as
// written, Markdown: "```rig\nCODE\n```\n\nCOMMENT"; else plain text,
// "CODE\n\nCOMMENT".
String lsp_hover_value(Arena *a, String code, String comment, bool markdown);

// A place to answer with, in the editor's positions. `key` is its file's
// folded path (os_fold_case), which places are sorted and told apart by;
// `uri` is what the editor is sent.
struct Lsp_Location {
    String key;
    String uri;
    Lsp_Position start, end;
};

// Sorts `ls` by key, byte by byte, a shorter one before a longer one it
// starts, then by start, then by end (line, then character), and drops each
// that repeats the one before it: the same key, start and end. So the
// places two programs give for one declaration come once.
void lsp_locations_join(Array<Lsp_Location> *ls);

// A declaration as a symbol: its name, its kind (lsp_symbol_kind), its
// file's URI, its whole range and its name's, in the editor's positions.
// `parent` is the index, in the same array, of the symbol it is a child of
// (a field's struct, an enum member's enum), -1 for the top level; a
// parent comes before its children.
struct Lsp_Symbol {
    String name;
    s32 kind;
    String uri;
    Lsp_Position start, end, name_start, name_end;
    s32 parent;
};

// The answers' JSON, each written into `w` as the value of the caller's
// "result" key. A range is lsp_diagnostics.h's lsp_write_range:
// {"start":{"line":L,"character":C},"end":{...}}.

// A Location: {"uri":U,"range":R}.
void lsp_write_location(Json_Writer *w, const Lsp_Location *l);

// A Hover: {"contents":{"kind":"markdown","value":V},"range":R}, the kind
// "plaintext" without `markdown` (lsp_hover_value's).
void lsp_write_hover(Json_Writer *w, String value, bool markdown, Lsp_Position start, Lsp_Position end);

// DocumentHighlights: [{"range":R},...], one each, in order, with no kind:
// the index doesn't tell a name read from one written.
void lsp_write_highlights(Json_Writer *w, Array<Lsp_Location> ls);

// A file's symbols. `hierarchical`: DocumentSymbols, the top level's in
// order, each {"name":N,"kind":K,"range":R,"selectionRange":S} with its
// children, in order, in "children":[...] when it has any; R is the whole
// declaration, S its name. Otherwise SymbolInformations, in the array's
// order (each parent before its children), each {"name":N,"kind":K,
// "location":{"uri":U,"range":R}} and a child's "containerName":P, its
// parent's name: R is the whole declaration, so a client nests them by
// their ranges.
void lsp_write_document_symbols(Json_Writer *w, Array<Lsp_Symbol> symbols, bool hierarchical);

// The workspace's symbols: SymbolInformations, in the array's order, each
// {"name":N,"kind":K,"location":{"uri":U,"range":R}}, R the name, where the
// editor lands.
void lsp_write_workspace_symbols(Json_Writer *w, Array<Lsp_Symbol> symbols);
