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
//   no expression #run and no #modify block runs (Ast_File.
//   no_compile_time_code).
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
// Its standard output is the index's alone: what the program's code prints
// while it's checked, a #run's Rig print or the C it calls (every C
// library of the process, lsp_os.h's lsp_check_stdio), goes to its
// standard error, which the server logs. Its exit status is 0 when it
// wrote the index, whatever the program's errors; 1 when its input isn't
// right, or the index couldn't be written; and a #run's exit()'s, when one
// calls it, which ends the check as it ends rig check's (spec 7.8): the
// diagnostics found so far on stderr, and no index. Anything after
// "lsp-check" on its command line is the usage's mistake, 2.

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
// mode's made main file ("made").
void lsp_check_write_index(Json_Writer *w, Compilation *c, Names *n, bool main_is_made,
                           Array<Lsp_Unchecked_File> unchecked_files);

// rig lsp-check: the command, its exit status. `words` are the words
// after "lsp-check": none; any is a malformed command line, which prints
// the usage and gives 2.
int command_lsp_check(Arena *a, Array<String> words, void (*usage)());
