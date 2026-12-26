// diag.h: source files and the errors found in them.
//
// Every error Rig reports points at a place in the source, and looks like
// this (the source line under the message, a caret under the column):
//
//   hello.rig:2:14: error: unknown identifier 'putz'
//       main :: () { putz("Hello, World!"); }
//                    ^
//
// A few have more lines after the caret: a #run that failed while
// compiling is followed by the calls that led to the failure, one a line
// (spec 7.8, Diagnostic.lines); an error inside an instance of a generic
// procedure, after those, by the instances it's in and the calls that made
// them, one a line (spec 7.11, Diagnostic.context).
//
// Errors are collected, not printed at once: the compiler keeps going after
// one (an editor needs that: rig lsp-check, or rig check --stdin or
// --stdin-for, spec 10.1) and prints them all at the end, sorted by file
// (in load order), then line and column (diag_sort).

#pragma once

#include "base.h"

// A place in a source file. Lines and columns count from 1; a column counts
// bytes, so a tab is one column and so is each byte of a UTF-8 character.
struct Position {
    s32 file;  // index into Diagnostics.files
    s32 line;
    s32 col;
};

struct Source_File {
    // What messages name the file by: the main file's path as given on the
    // command line, a loaded file's as load_path (base.h) makes it, by the
    // rules in load.h.
    String path;
    String text;
    // Where the file is, for the debug information (diag_locate_file);
    // empty until then.
    String absolute_path;  // path made absolute (path_absolute)
    String directory;      // the directory rig ran in, which a relative path starts from
    bool in_module;        // inside one of the modules' places (load.h, spec 2.14): a file
                           // of a module that ships with rig, which may declare #compiler
                           // procedures; set by the loader
    s32 order;  // the file's place in load order (spec 2.13), which diagnostics sort by: its index,
                // as diag_add_file sets it, until the loader sets every file's (load.h). It
                // differs from the index in Preload's place: Preload, file 1, is placed first
                // in load order with every file it reaches, so the main file, file 0, and the
                // files after it move down (spec 2.13); and where a #load in a taken #if
                // branch read a file out of order
    Array<s64> line_starts;  // where each line starts in text, in bytes, line 1 first: made from
                             // text the first time one is asked for (diag_line_starts), empty until
                             // then. text must not change after that
};

struct Diagnostic {
    Position pos;
    Position end;  // just past what the message is about, on any line, for an editor to underline it:
                   // the whole value's node for a message about one (ast_error), {} for any other
                   // until diag_fill_ends gives it the end of the token at pos. Never printed, and
                   // neither sorting nor rendering reads it
    String message;
    String lines;  // more lines, printed after the caret: a failed #run's frames ("    in NAME
                   // (PATH:L:C)\n" each, spec 7.8, and "    ... N more calls\n" between the
                   // innermost and outermost ten when there are many: run.cpp's
                   // report_failure); empty for most
    String context;  // the instance chain of an error inside an instance of a generic procedure
                     // or struct (spec 7.11, 3.23), printed after `lines`: "    in 'max' with T =
                     // Vec2, called at PATH:L:C\n" per instance ("..., used at PATH:L:C\n" for a
                     // struct's), innermost first (check_generic.cpp's instance_context); empty
                     // for most
};

// Zero-initialised ({}) is ready to use.
struct Diagnostics {
    Arena arena;  // the messages and the copies of paths
    Array<Source_File> files;
    Array<Diagnostic> messages;
    s64 error_count;
    String context;  // given, copied, to every error recorded while it's set (Diagnostic.context);
                     // empty: none. The checker sets it to the chain of the instance being checked
                     // (check_generic.cpp's enter_instance), lowering to the chain of the instance
                     // whose body it lowers (lower.cpp's lower_body), and the backend, for an error
                     // of a frame too large, to its procedure's (llvm_backend.cpp's
                     // say_frame_too_big)
    void (*at_exit)(void *data);  // called with at_exit_data by the atexit handler
                                  // (diag_print_at_exit) before it sorts and prints the messages;
                                  // null: nothing. check() sets it while it runs, to withdraw first
                                  // the notes that repeat a constant's own mistake (checker.cpp's
                                  // withdraw_at_exit)
    void *at_exit_data;
};

// Registers a file; the result is its index, for Position.file. The text
// isn't copied: the caller keeps it alive.
s32 diag_add_file(Diagnostics *d, String path, String text);

// Records where file `file` is, for the debug information: `directory`, the
// one rig runs in (os_current_directory), and the file's path made
// absolute from it, by Windows' rules or Linux's (path_absolute). Both are
// copied.
void diag_locate_file(Diagnostics *d, s32 file, String directory, bool windows);

// Records an error at pos, with a printf-style message, and the context, if
// one is set (Diagnostics.context), copied.
void diag_error(Diagnostics *d, Position pos, const char *fmt, ...);

// diag_error for a message about everything from start to just before end
// (Diagnostic.end), as a message about a whole value is (ast.h's
// ast_error). end {} leaves it to diag_fill_ends.
void diag_error_range(Diagnostics *d, Position start, Position end, const char *fmt, ...);

// diag_error_range with the arguments in a va_list, for a function that
// takes its own printf-style arguments and passes them on (ast_error).
void diag_error_v(Diagnostics *d, Position start, Position end, const char *fmt, va_list args);

// Gives every message with no end yet (Diagnostic.end {}) the end of the
// token at its position, on its line, by the lexer's rules (lexer.h's
// lex_token_end): the token a message at a point is about, such as a name,
// an operator or the token a syntax error found. A message with no
// position (line 0) keeps none. Only an editor's paths call it: rig build,
// rig test and rig check print no ends.
void diag_fill_ends(Diagnostics *d);

// Withdraws errors said already, such as those found to repeat another:
// withdrawn holds a flag for each of Diagnostics.messages, in its order,
// set for each to withdraw. The others keep their order, and error_count
// goes down one for each withdrawn.
void diag_withdraw(Diagnostics *d, const bool *withdrawn);

// Gives the error reported last these lines, copied: each ends with a line
// break, and they're printed after its caret (Diagnostic.lines).
void diag_add_lines(Diagnostics *d, String lines);

// Where line number `line` (from 1) of source text `text` starts, in bytes,
// as the lexer counts positions: line 1 after the UTF-8 byte-order mark,
// each later line after a '\n'. A column, from 1 and in bytes, is that
// plus the column less one.
s64 diag_line_start(String text, s32 line);

// The table of where each line of file `file` starts, line 1 first
// (Source_File.line_starts), made if it isn't yet. It's never empty: every
// text has a line 1. The pointer is good until the next diag_add_file,
// which may move the files.
const Array<s64> *diag_line_starts(Diagnostics *d, s32 file);

// diag_line_start in the text of file `file`, looked up in its table: once
// that is made, a line costs the same however far down the file it is, and
// thousands of errors don't each read the text from its start.
s64 diag_file_line_start(Diagnostics *d, s32 file, s32 line);

// Whether x comes before y: file by file in load order (Source_File.order),
// then line and column.
bool diag_comes_before(Diagnostics *d, Position x, Position y);

// Sorts the errors by file, in load order (Source_File.order), then line,
// then column, keeping the order of errors at the same place. Each stage
// reports in its own order (the lexer the whole file before the parser
// starts); rig sorts before printing.
void diag_sort(Diagnostics *d);

// Every error, in the list's order (the order reported, or diag_sort's once
// sorted), in the format above: its message, source line and caret, then
// its lines, then its context.
String diag_render(Arena *a, Diagnostics *d);

// diag_render, written to stderr, after stdout is flushed: what the #runs
// printed comes out first, as it came first, where both go to one pipe.
void diag_print(Diagnostics *d);

// Until called again with null: a process that ends before rig prints its
// diagnostics (exit() in a #run, spec 7.8) prints d's first, sorted, as
// diag_print does, from an atexit handler registered once, after calling
// d's at_exit, if it's set (Diagnostics.at_exit).
void diag_print_at_exit(Diagnostics *d);

// Whether that handler has begun: the process is ending, and what it prints
// is the last of the diagnostics.
bool diag_at_exit_began();

// Frees the messages, and the file list with each file's table of lines.
void diag_free(Diagnostics *d);
