// lsp_check.h: rig lsp-check, the language server's checker (issue #310,
// the server's design, section 3). rig lsp starts it as its child, one for
// each check of a program (lsp.h's Checks): it checks one program as rig
// check, rig test or rig test DIR would, with the editor's unsaved texts in
// place of the files', and writes the program's index, its diagnostics and
// what is in it, as one JSON object on its standard output. The server
// reads that whole (lsp.h's Check_Run) and answers the editor from it.
//
// The input. One JSON object on standard input, read to its end:
//
//   {"main": PATH, "mode": MODE, "run_compile_time_code": BOOL,
//    "overlays": {PATH: TEXT, ...}}
//
// - main: the program's main file, an absolute path with the host's
//   separators (cache_path_is_absolute's rule). The loader is given it
//   relative to the directory the child runs in when it's under it, '/'
//   between its names, as a person would type it (lsp_check_main_path), so
//   messages name the files as rig check run there names them.
// - mode: how the program is checked, program_mode_name's word:
//   - "program" and "build": as rig check checks it (a build program needs
//     no main under a check, spec 7.9);
//   - "test": as rig test makes it, its tests collected and the main it
//     makes added (test_build.h), then checked;
//   - "module": main is a module's module.rig, checked as rig test DIR
//     checks that module, DIR its directory: the program is a file that
//     isn't on disk, PROJECT/rig-test-NAME.rig, `#import "NAME";` (the
//     made main file), its tests the module's alone.
// - run_compile_time_code: false for a workspace the editor doesn't trust:
//   no expression #run and no #modify block runs
//   (Ast_File.no_compile_time_code).
// - overlays: each open document that is a file, by its absolute path, and
//   its text, which the loader reads in place of the disk's wherever the
//   program loads or imports it (Load_Options.overlay_paths). One the
//   program never reaches is ignored. A main file with an overlay is never
//   read from the disk, so one not saved yet checks too; but not in module
//   mode, whose module.rig must be on the disk for its project to be found
//   (test_target_of_module), though its overlay's text is the one checked.
// Each key must be there; any other is ignored. An input that isn't so is
// said on stderr ("rig: error: lsp-check's input: WHY") with exit 1.
//
// The index. One JSON object, written all at once at the end. Every place
// in it is a byte offset into its file's text as loaded (the overlay's or
// the disk's, a byte-order mark and \r's included), which the server turns
// into the editor's positions (lsp_text.h's lsp_position); line 1 starts
// after a byte-order mark, as Rig's columns do (diag_line_start), so the
// offset of Rig's L:C is rig_offset's. A range is [start, end], end just
// past its last byte, never before its start. Its keys, in this order:
//
// - "loaded": false only when the program couldn't be loaded at all: its
//   main file not read, Preload not found or not read, the project's
//   rig.lock not read or not right (Ast_File.load_failure), or in module
//   mode the module refused (test_target_of_module, test_module_is_given).
//   The reason is said on stderr as rig says it ("rig: error: ..."), which
//   the server logs, and only "files" and "diagnostics" follow, with what
//   was read before the loader stopped: often nothing.
// - "files": the program's files, in the loader's order (Diagnostics.
//   files: the main file first, then Preload's), each an object:
//   - "path": its absolute path (Source_File.absolute_path);
//   - "project": whether it is the project's own, which the editor may
//     change: the loader found it in no module's place (Source_File.
//     in_module) and in no library's module (Ast_Scope.library). Every
//     other file, Preload's, Basic's, a library's, is read-only;
//   - "made": true for module mode's made main file alone, which is on no
//     disk and is never the project's; left out for the others;
//   - "hash": hash_string (base.h, FNV-1a 64) of its text as loaded, 16
//     lower-case hex digits, so the server knows whether the text it has
//     is the one the offsets are into;
//   - "module": its module, an index of "modules" (Ast_File.file_scope);
//     left out when the program wasn't loaded;
//   - "imports": the modules its own #imports after #scope_file import
//     (Checker.file_imports), when there are any.
// - "modules": each module of the program, by its Ast_Scope index, 0 the
//   program's own, each an object: "name" (empty for the program's),
//   "file" (its module.rig's index in "files", -1 for the program's) and
//   "imports" (the modules its scope-wide #imports import, Check_Scope.
//   imports, in the order met).
// - "preload": Preload's module, an index of "modules"; -1 without one.
// - "diagnostics": every error, in the order rig check prints them
//   (diag_sort), each an object:
//   - "file" and "range": where it is, its range's end diag_fill_ends',
//     both left out for an error at no place (line 0), and for one in
//     module mode's made main file, which no editor has open;
//   - "message": the message alone, as rig check prints it after
//     "error: ";
//   - "related": when there are any, the lines printed after its caret,
//     those of a failed #run's frames (Diagnostic.lines), then those of the
//     chain of instances it is in (Diagnostic.context), each an object:
//     "message", the line without the spaces around it, and, for a line
//     that ends in PATH:L:C or (PATH:L:C), PATH being how one of the
//     program's files is named in messages (Source_File.path), that file's
//     index, "file", and the place's offset, "at". A line with no place
//     ("... 12 more calls") has neither.
//   There is no severity: every diagnostic of Rig is an error (spec 9).
//
// Then, for a program loaded, what every name in it means: the names
// index's (names.h), each entry by its file, an index of "files", and its
// places, byte offsets into that file's text.
//
// Each file is the project's or read-only ("project", above). A read-only
// file's entries are lean, since the editor changes none of it and every
// program that imports Basic has it: its top-level declarations, their
// fields and enum members, its strings and every reference to a
// declaration kept, its own included, so going to a definition works
// inside a library too; but no locals or parameters, no scopes, types,
// calls or unchecked ranges. (A procedure's declaration holds its display,
// which signature help splits into its parameters, and its parameters'
// display texts, which give completion an argument's type.)
// Nothing of module mode's made main file is in them, nor rig test's made
// main, which declares no name (names.h), nor any declaration whose name
// isn't written at its place: a for's implicit it and it_index, a tagged
// case's it (a scope's "implicit" names them, below).
//
// - "declarations": each an object, its id its index here (valid in this
//   index alone; across indexes a declaration is its file's path and its
//   name's offset):
//   - "name", as written; "kind", names_kind's word ("procedure",
//     "struct", "union", "enum", "enum member", "field", "constant",
//     "global", "local", "parameter", "module", "library");
//   - "file"; "at", the offset of its name, which is name's bytes long
//     (a $T's after its '$');
//   - "range": the declaration's whole node, from its first byte (a
//     using's or a $'s) to just past its last: its ';' or its '}' when it
//     ends in one, a parameter's type, a $T's T; its name's own range when
//     the node's doesn't hold its name;
//   - "scope": the "scopes" entry that holds it, the first of them, when
//     a scope holds it (names.h's Scopes: a local, a parameter, a local
//     constant, an enum's member);
//   - "visibility": a top-level declaration's (a taken or untaken top-level
//     #if's branch's included): "export", "module" or "file", the #scope_*
//     before it in its file (spec 2.14). With a file's "module" and
//     "imports", each module's "imports" and "preload", an editor lists
//     the names a file's top level sees as the checker does (check.h's
//     check_visible_names): the file's own "file" ones, its module's, the
//     "export" ones of the modules imported, then Preload's;
//   - "display": what it is, on one line, each run of spaces, line breaks
//     and comments one space, but none after a '(' or a '[' or before a
//     ')' or a ']':
//     - a procedure, its text from its name to its body's '{' (or its
//       #modify block, or its end, its ';' left out):
//       "max :: (a: $T, b: T) -> T", "puts :: (s: *u8) -> s32 #foreign libc";
//     - a struct, a union or an enum, its text to its members' '{', then
//       each member's own text, ending in ';', then '}':
//       "Vec2 :: struct { x: float32; y: float32; }", a generic struct's
//       #modify block left out; past 400 bytes, the members that don't
//       fit are left out, for " ... }";
//     - a constant, its text with its ';' left out, "NAME :: VALUE", its
//       value cut to 80 bytes and "..." when longer (a struct, an enum or a
//       procedure in a body, which only the top level may declare, is a
//       constant whose value is all its text, cut so too);
//     - a global, a local, a parameter or a field, "NAME: TYPE", its
//       checked type's name (type_name), a ..T parameter's "NAME: ..T";
//       with its type unknown (an error, no compile-time code run, or a
//       generic's own declaration, which only its instances check: a
//       generic procedure's parameters and locals, a generic struct's
//       parameters and fields), its type as written, "a: $T", "v: T", or
//       its name alone when none is written;
//     - an enum's member, "ENUM.NAME";
//     - a named import or a library, its text with its ';' left out; a
//       procedure's or a constant's the parser gave up on, its name;
//   - "comment": the range of the // lines right above it (names.h's
//     names_comment_range, from the first line's // to the end of the
//     last), when it has one: names_comment_text gives their text, which
//     is never empty (bare // lines are no comment);
//   - "type_declaration": for a global, a local, a parameter, a field or
//     a constant whose type, its pointers, arrays, views and resizable
//     arrays peeled off, is a struct, a union or an enum the index
//     declares (a struct instance's generic), that declaration's id; and
//     for a type alias, likewise of the type it names;
//   - "inferred": a := variable's type's name, when it's known (an inlay
//     hint);
//   - "members": a struct's, a union's or an enum's fields or members, in
//     order, ids (an anonymous member's fields in its place);
//   - "parameters": a procedure's parameters' display texts, in order, when
//     it has any;
//   - "using": true for a field or a parameter written with using (spec
//     3.21), whose struct's fields are reached by their names alone: the
//     display doesn't say it;
//   - "result": a procedure's first result's type name (type_name), when
//     it has one and its type is known (a generic's own isn't), and
//     "result_declaration", that type's struct, union or enum, peeled as
//     for "type_declaration", when the index declares it: what a call
//     typed since the check is, which "types" can't say;
//   - "parameter_types": a procedure's parameters' types, one for each of
//     "parameters", in order, each the declaration its type peels to as
//     for "type_declaration", or -1; written only when one isn't -1. A
//     library's parameters are no declarations of the index, so this is
//     what says an argument's type, an enum's for completion's bare '.'.
//   A generic's declarations are its own, never an instance's (names.h).
// - "references": each where a name is written that means a declaration
//   of the index (names.h's References), an array: [file, at, length,
//   declaration], then its flags when they aren't 0: 1, dependent (names.h's
//   Name_Flags). Never 2, implicit: an implicit it's declaration is left
//   out (above), and every reference to it with it. A declaration's own
//   name is none. A dependent reference, a name in a generic's code that
//   means what its type parameters make it mean, links the declaration it
//   means in the first instance alone: getx :: (v: $T) -> int { return
//   v.x; }, called with a V and then a W, gives v.x's x as V.x, and
//   nothing for W.x. So a rename of W.x can't find that x by its id:
//   dependent references must be matched by their name.
// - "strings": each #load's or #import's string, its quotes included, an
//   array: [file, at, length, target], target the file it names (an
//   import's module's module.rig).
// - "scopes": the project's files' scopes (names.h's Scopes), each an
//   object: "file", "range", "parent" (the scope around it, an earlier
//   entry, -1 for none) and "names", each declaration it holds and the
//   offset it's visible from, [declaration, from]; then "implicit", when
//   it holds any of the names no declaration is (a for's it and it_index,
//   a tagged case's it), their type known: each [name, type, declaration],
//   its type's name (type_name) and the declaration that type peels to,
//   as for "type_declaration", or -1. They are visible from the scope's
//   start; nothing links them, so rename never sees them.
// - "types": the project's files' calls and members, each the type a hover
//   on it shows, an array: [file, start, end, type], type its type's name
//   (type_name), the range the call's or the member's whole expression;
//   then, when that type, peeled as for "type_declaration", is a struct, a
//   union or an enum the index declares, that declaration's id, so a hover
//   can show its display and comment (left out for any other type). One
//   whose type is void or unknown (an error, no compile-time code run) is
//   left out, and so is a generic's own code's that depends on its
//   parameters, whose types are each instance's: a generic's code is typed
//   as its shadow (Ast_File.shadows) has it.
// - "calls": the project's files' calls of a procedure the index declares
//   (one through a procedure value, a built-in's, an operator's, which no
//   call writes, and one of a generic that made no instance, its #modify
//   block not run or its parameters not worked out, are left out), each an
//   array: [file, open_paren, end, procedure, arguments], open_paren the
//   offset of its '(', end just past its ')', procedure the declaration
//   called (a generic's own for an instance), and arguments one [start,
//   end, parameter] for each argument written, in order, parameter the
//   declared procedure's parameter it fills, from 0, a generic's baked ones
//   ($T: Type) counted: -1 past its fixed parameters, for a '..T'
//   parameter's arguments, one by one or spread, and C's '..' ones. Rig has
//   no named arguments, so the n-th argument fills the n-th parameter.
// - "unchecked": the project's files' code never checked, where what a
//   name means isn't known, so an editor renames nothing there (the
//   server's design, section 5), each an object: "file", "range", and
//   "why":
//   - "if": an #if's branch never checked (names.h's Unchecked: one not
//     taken, its condition's too when that was never checked either);
//   - "generic": the body of a generic procedure with no instance, where
//     what depends on its type parameters links nothing (names.h).
// - "unchecked_files": the project's files that only #if branches not
//   taken load, at any depth (#loads only: an #import in a branch not
//   taken isn't resolved, so a project's module only such an #import names
//   is in neither list), which the program never reads, so none is in
//   "files" and nothing in them has a diagnostic: each an object, "path",
//   absolute, and "hash", its text's as a file's is, the overlay's or the
//   disk's. One that can't be read is left out, and so is one outside the
//   project's directory or in a read-only module's directory.
//
// Its standard output is the index's alone: what the program's code prints
// while it's checked, a #run's Rig print or the C it calls (every C
// library of the process, lsp_os.h's lsp_check_stdio), goes to its
// standard error, which the server logs. Its exit status is 0 when it
// wrote the index, whatever the program's errors; 1 when its standard
// output can't be set aside (on Linux, the server that started it already
// gone too: lsp_os.h's lsp_check_stdio), its input can't be read or isn't
// right, or the index couldn't be written, or C that a #run called ran a
// Rig procedure outside every call the run makes (spec 10.8), which ends
// the check with one line on stderr and none of the diagnostics found so
// far, and no index unless it was written by then, as when an atexit
// handler is one; and a #run's exit()'s, when one calls it, which ends the
// check as it ends rig check's (spec 7.8): the diagnostics found so far on
// stderr, and no index. Anything after "lsp-check" on its command line is
// the usage's mistake, 2.

#pragma once

#include "base.h"
#include "json.h"
#include "lsp_programs.h"
#include "names.h"

// The input, read: what rig lsp-check checks and how.
struct Lsp_Check_Input {
    String main;                  // absolute
    Program_Mode mode;
    bool run_compile_time_code;
    Array<String> overlay_paths;  // absolute
    Array<String> overlay_texts;
};

// Reads `text`, the input, into *in, its strings and arrays in the arena
// (the arrays' memory is the heap's: lsp_check_input_free). False with
// *why ("'mode' must be program, test, module or build") when it isn't
// right; *in then holds nothing to free.
bool lsp_check_read_input(Arena *a, String text, Lsp_Check_Input *in, String *why);

// Frees the input's arrays; their strings are the arena's.
void lsp_check_input_free(Lsp_Check_Input *in);

// The path the loader is given for `main`: relative to `directory`, its
// host's separators made '/', when it's under it (on Windows by the
// system's case folding, os_fold_case), else as it is.
String lsp_check_main_path(Arena *a, String main, String directory);

// A project file only not-taken #loads reach (the index's unchecked
// files).
struct Lsp_Unchecked_File {
    String path;  // absolute
    u64 hash;     // hash_string of its text, the overlay's or the disk's
};

struct Compilation;  // driver.cpp's

// Writes c's index (above) to w; c checked, n built from it. n null: the
// program couldn't be loaded, so "loaded" false, then only "files" and
// "diagnostics" (c->tree may be null). main_is_made: file 0 is module
// mode's made main file ("made"). unchecked_files, lsp_check.cpp's
// lsp_check_unchecked_files' for a program loaded, is written as
// "unchecked_files" only when n is given.
void lsp_check_write_index(Json_Writer *w, Compilation *c, Names *n, bool main_is_made,
                           Array<Lsp_Unchecked_File> unchecked_files);

// rig lsp-check: the command, its exit status. `words` are the words
// after "lsp-check": none; any is a malformed command line, which prints
// the usage and gives 2.
int command_lsp_check(Arena *a, Array<String> words, void (*usage)());
