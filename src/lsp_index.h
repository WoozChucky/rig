// lsp_index.h: rig lsp-check's index (lsp_check.h) read into memory, for
// the language server (issue #311). The child writes its index as JSON, and
// the worker that reads it (lsp.h's Check_Run) decodes the JSON tree into an
// Lsp_Index: flat arrays, one for each of the index's sections, its strings
// copied and its hashes read as numbers, all in one arena of its own. The
// tree goes with the run; the server keeps only the Lsp_Index as the
// program's answer, and answers the editor from it.
//
// Why decode at all. A Json node is 48 bytes, and every number and string
// of the index is one, so the tree costs about ten times the text it was
// read from: some 6 MB for a program of a dozen files that imports Basic,
// and a workspace keeps one index for each of its programs. The flat
// arrays cost about the text's size.
//
// Why check it. The index comes from another process, which may be another
// build of rig, and every query of the server indexes one array with what
// another holds: a reference's declaration, a declaration's file. So every
// such id is checked once, here, to be in range, every range to have 0 <=
// start <= end, and every word (a declaration's kind, an unchecked range's
// why) to be one rig lsp-check writes. An index that breaks any of it is no
// index at all, refused whole with what was wrong, and nothing that reads
// an Lsp_Index checks an id's bound again. An offset (or a length) is only
// known to be from 0 to 2^48, far past any file's end, so that no sum of
// them, and no offset moved through edits (lsp_edits_map), overflows: the
// file's text isn't known here, so one may lie past its end, and whatever
// reads a text at an offset clamps it (as lsp_position does).
//
// Each section the JSON leaves out is empty, and "loaded" left out is true:
// rig lsp-check always writes them all (an index not loaded only "files"
// and "diagnostics"), and so any JSON object reads as an index, an empty
// one when it holds none of the keys. Keys the index doesn't have are
// ignored, as lsp_check.h's input ignores them.
//
// It needs nothing of the server's, only base.h, json.h and os.h's
// os_fold_case, so the test runner decodes every index its tests make too.

#pragma once

#include "base.h"
#include "json.h"
#include "os.h"

// A run of entries in an index's arena: an array that never grows.
template<typename T>
struct Lsp_Slice {
    T *data;
    s64 count;

    // Asserts 0 <= i < count.
    T &operator[](s64 i) const {
        RIG_ASSERT(i >= 0 && i < count);
        return data[i];
    }
};

// A declaration's kind, names_kind's words (names.h) in their order. The
// LSP_ prefix keeps them apart from bindings.h's Decl_Kind (DECL_STRUCT),
// which the unity build holds too.
enum Lsp_Declaration_Kind {
    LSP_DECL_PROCEDURE,    // "procedure"
    LSP_DECL_STRUCT,       // "struct"
    LSP_DECL_UNION,        // "union"
    LSP_DECL_ENUM,         // "enum"
    LSP_DECL_ENUM_MEMBER,  // "enum member"
    LSP_DECL_FIELD,        // "field"
    LSP_DECL_CONSTANT,     // "constant"
    LSP_DECL_GLOBAL,       // "global"
    LSP_DECL_LOCAL,        // "local"
    LSP_DECL_PARAMETER,    // "parameter"
    LSP_DECL_MODULE,       // "module"
    LSP_DECL_LIBRARY,      // "library"
};

// A top-level declaration's visibility (spec 2.14); NONE for any other
// declaration, which has none. The prefix keeps them apart from ast.h's
// Visibility.
enum Lsp_Visibility {
    LSP_VISIBILITY_NONE,
    LSP_VISIBILITY_EXPORT,
    LSP_VISIBILITY_MODULE,
    LSP_VISIBILITY_FILE,
};

// The entries, one struct each, as lsp_check.h describes them: offsets are
// s64, into the text of the entry's file; ids and indexes are s32, -1 for
// none.

struct Lsp_Index_File {
    String path;  // absolute
    String key;   // os_fold_case(path), which lsp_index_file looks it up by
    bool project;
    bool made;
    u64 hash;    // hash_string of its text as loaded
    s32 module;  // -1 when the program wasn't loaded
    Lsp_Slice<s32> imports;  // modules
};

struct Lsp_Index_Module {
    String name;  // empty for the program's own
    s32 file;     // its module.rig; -1 for the program's own
    Lsp_Slice<s32> imports;  // modules
};

// A line printed after a diagnostic's caret.
struct Lsp_Index_Related {
    String message;
    s32 file;  // with `at`, the place it names; -1 for a line with none
    s64 at;
};

struct Lsp_Index_Diagnostic {
    s32 file;  // -1, with start and end -1 too, for an error at no place
    s64 start, end;
    String message;
    Lsp_Slice<Lsp_Index_Related> related;
};

struct Lsp_Index_Declaration {
    String name;
    Lsp_Declaration_Kind kind;
    s32 file;
    s64 at;          // its name's offset
    s64 start, end;  // its whole node's range
    s32 scope;       // the scope that holds it, or -1
    Lsp_Visibility visibility;
    String display;
    s64 comment_start, comment_end;  // -1 and -1 without a comment
    s32 type_declaration;            // or -1
    String inferred;                 // empty when none is said
    Lsp_Slice<s32> members;          // declarations
    Lsp_Slice<String> parameters;    // their display texts
    bool is_using;                   // a field or a parameter written with using
    String result;                   // a procedure's first result's type name, or empty
    s32 result_declaration;          // that type's struct, union or enum, or -1
    Lsp_Slice<s32> parameter_types;  // one per parameter, its type's declaration or -1; or none
};

struct Lsp_Index_Reference {
    s32 file;
    s32 declaration;
    s64 at, length;
    s32 flags;  // names.h's Name_Flags: 1, dependent
};

// A #load's or #import's string, its quotes included.
struct Lsp_Index_String {
    s32 file;
    s32 target;  // the file it names
    s64 at, length;
};

// A declaration a scope holds, and the offset it's visible from.
struct Lsp_Index_Scope_Name {
    s32 declaration;
    s64 from;
};

// A name a scope holds that is no declaration of the index (a for's it and
// it_index, a tagged case's it), visible from the scope's start: its type's
// name, and that type's struct, union or enum, or -1.
struct Lsp_Index_Implicit {
    String name;
    String type;
    s32 declaration;
};

struct Lsp_Index_Scope {
    s32 file;
    s32 parent;  // an earlier scope, or -1
    s64 start, end;
    Lsp_Slice<Lsp_Index_Scope_Name> names;
    Lsp_Slice<Lsp_Index_Implicit> implicit;
};

// A call's or a member's type, as a hover shows it.
struct Lsp_Index_Type {
    s32 file;
    s32 declaration;  // the struct, union or enum the type is, or -1
    s64 start, end;
    String type;
};

// An argument written, and the parameter it fills, from 0; -1 past the
// fixed parameters.
struct Lsp_Index_Argument {
    s64 start, end;
    s32 parameter;
};

struct Lsp_Index_Call {
    s32 file;
    s32 procedure;  // the declaration called
    s64 open_paren, end;
    Lsp_Slice<Lsp_Index_Argument> arguments;
};

// Code never checked: an #if's branch not taken ("if"), or a generic's body
// with no instance ("generic").
struct Lsp_Index_Unchecked {
    s32 file;
    bool generic;
    s64 start, end;
};

// A project file only #if branches not taken load.
struct Lsp_Index_Unchecked_File {
    String path;  // absolute
    u64 hash;
};

// An index, read. It and everything it holds are in `arena`, but the
// struct itself, on the heap: lsp_index_free frees both.
struct Lsp_Index {
    Arena arena;
    bool loaded;
    s32 preload;  // Preload's module, or -1
    Lsp_Slice<Lsp_Index_File> files;
    Lsp_Slice<Lsp_Index_Module> modules;
    Lsp_Slice<Lsp_Index_Diagnostic> diagnostics;
    Lsp_Slice<Lsp_Index_Declaration> declarations;
    Lsp_Slice<Lsp_Index_Reference> references;
    Lsp_Slice<Lsp_Index_String> strings;
    Lsp_Slice<Lsp_Index_Scope> scopes;
    Lsp_Slice<Lsp_Index_Type> types;
    Lsp_Slice<Lsp_Index_Call> calls;
    Lsp_Slice<Lsp_Index_Unchecked> unchecked;
    Lsp_Slice<Lsp_Index_Unchecked_File> unchecked_files;
};

// Reads `j`, an index's JSON (an object), into a new Lsp_Index, *out. False,
// with *out null and *why in `why_arena`, when it breaks the index's rules
// (the header's), the first thing wrong said, by where it is:
//
//   files must be a list
//   files[0].path must be a string
//   files[0].hash must be 16 hex digits
//   diagnostics[0].file must name one of the 2 files
//   diagnostics[0].range must be [start, end], 0 <= start <= end <= 2^48
//   references[0] names declaration 9 of 3
//   declarations[0].kind 'widget' isn't one rig lsp-check writes
//   declarations[0].parameter_types must have one per parameter
//   declarations[0].parameter_types[0] names declaration 7 of 3
//   scopes[0].parent must be an earlier scope or -1
//   scopes[0].implicit[0] must be [name, type, declaration]
//   calls[0].arguments[0] must be [start, end, parameter]
//   calls[0].arguments[0] names parameter 7 of 1
//   unchecked[0].why must be "if" or "generic"
//
// and so on for each field. Then nothing is left to free.
bool lsp_index_read(Arena *why_arena, const Json *j, Lsp_Index **out, String *why);

// Frees an index, its arena and itself. Fine on null.
void lsp_index_free(Lsp_Index *x);

// The index of the file whose folded path (os_fold_case) is `key`, or -1.
s32 lsp_index_file(const Lsp_Index *x, String key);
