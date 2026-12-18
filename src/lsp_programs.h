// lsp_programs.h: the programs of rig lsp's workspace (issue #311). The
// server checks programs, not files: a file is checked as part of each
// program whose main file reaches it, by #load or #import. So before
// anything is checked it must know the programs, and that can't come from
// the checker, which needs a main file to start from. It comes from a scan:
// each .rig file under the workspace's folders is lexed with Rig's own
// lexer (so comments, nested block comments, strings and their escapes are
// read as the compiler reads them) for the little that decides which files
// are main files and how each program is checked, and nothing more:
// - `#load "PATH"`: the file load_path makes of it, absolute, wherever it
//   is in the file. In any #if branch too: a file some branch loads is no
//   main file, whichever branch the condition takes.
// - `#import "NAME"`: the name, when it's a module's as the compiler has
//   it (load.cpp's is_module_name: letters, digits and '_', a letter
//   first, and not `program`) and not Preload, which is always rig's: the
//   program's files it reaches are worked out from it (below).
// - `#import "Compiler"`: the file may make a build program (spec 7.9).
// - `main` then `::` at the top level: outside every brace but an #if's
//   branch at the top level (the `{` after `#if COND`, after `else`, or
//   after `else #if COND`). A `main` inside a procedure, a struct, a
//   comment or a string isn't one.
// - `#test`, anywhere: the file has tests.
// A file's project is project_find's (spec 10.1), looked for once per
// directory and kept until a rig.lock changes (Lsp_Projects). As a main
// file, it looks for its imports from its project's directory, but for a
// module.rig in DIR/modules/NAME/ with no rig.lock above it, which rig test
// makes a module of a program in DIR (spec 10.1): it looks for them in
// DIR/modules.
//
// An import reaches the file the compiler finds for it (load.cpp's
// module_find, asked of the disk), when that's a scanned file, in the
// project of the program's main file, which the compiler looks for every
// import of the program in, whichever of its files it's in: a file in a
// directory below the main file's, with no rig.lock above it, imports from
// the main file's modules/ too, and so do a module's other files, and a
// module with a rig.lock of its own (its own project's when it's a main
// file). So NAME is the project's own module, PROJECT/module.rig, when
// it's the lock's `module` line and that file is there, the exclude
// setting leaving it out or not; else PROJECT/modules/NAME/module.rig,
// when its directory is named NAME byte for byte (on Windows too); and so
// on, as module_find has it. Each file is on a side, as the compiler has
// it: the program's, or a library's, a lock line whose copy in modules/ it
// is (a direct line's, its vendor marker there or not); a library's file
// looks for its imports on its side, which sees only its own lock's names
// and rig's places, never the project's modules/. A module made later
// joins its importers' programs once it's scanned. A library's module in
// the cache, or rig's own, is no file of the project.
//
// The programs, from the scanned files (workspace_programs):
// - Each scanned file that no program's main file reaches, nor another
//   file of a cycle no other reaches, is a main file (a scan root). Its
//   program's files, its closure, are the files it reaches, at any depth,
//   itself included. Its mode, the way the child checks it, is `program`
//   when a file of its closure declares main; else `build` when one
//   imports Compiler; else `test` when one has #test procedures; else
//   `program`, which then says it has no main, as is true of a file
//   nothing loads. A root named module.rig that is its project's own
//   module, or PROJECT/modules/NAME/module.rig, is a `module`. Which files
//   a file reaches depends on the program it's in (its imports looked for
//   from the main file's project, on its side), so the roots are found
//   from the outside in (workspace_programs): what the project modules
//   and the main setting's files reach first, then the files no other
//   reaches, round by round. Each file of a cycle of #loads that no other
//   file reaches is a root, and its program holds the cycle.
// - Each project's own module (PROJECT/module.rig, its lock having a
//   `module` line) is a `module` program, whether a file imports it or not.
// - Each path of the main setting is a `program`, whatever the scan says.
// - An open .rig document the scan doesn't hold, a file under no workspace
//   folder or one the exclude setting leaves out, is a `program` of its own
//   while it's open, unless it's a library's (workspace_is_library), which
//   is never checked alone.
// They're listed in that order: the scan roots, by path; the project
// modules, by path; the main setting's, in its order; the open documents',
// in the order they were opened. A path listed already keeps its place
// (the main setting's making it a `program`). "By path" is by folder, in
// the workspace's order, then by the path relative to it, '/' between
// names, byte by byte: the same order on every system and in every locale.
//
// What the scan walks: each workspace folder, at any depth, but for a
// directory whose name starts with '.' (.git, .build, .vscode), one holding
// a .rig-vendor file (a vendored library, VENDOR_MARKER), rig's own module
// places and the cache directory when a folder holds them (Rig's own
// repository holds modules/, rig's second place for bin/rig): those are
// libraries, never the project's; and a directory one of the exclude
// setting's globs matches, which leaves out everything in it, as
// .gitignore and VS Code's files.exclude do (examples, **/node_modules, and
// tests/**, whose ** takes no name). It takes the .rig files (is_rig_file)
// but those the exclude setting's globs match, at most SCAN_MAX_FILES of
// them. It reads the disk only, on a thread of its own (scan_folders),
// which the server can stop at any time; the server then puts each open
// document's text in place of its file's (workspace_rescan_file), on its
// main thread, as it does for a single file that changes. Directories the
// editor says were made are walked the same way on that thread
// (walk_directories), at most WALK_MAX_DIRECTORIES of them, and taken in
// on the main thread (workspace_take_walk); one deleted is forgotten
// (workspace_forget_below), costing nothing when the workspace holds no
// file below it (workspace_held_below).

#pragma once

#include "base.h"
#include "load.h"

// How a program is checked: the words rig lsp-check takes.
enum Program_Mode {
    PROGRAM_MODE_PROGRAM,  // a program: rig check's
    PROGRAM_MODE_TEST,     // a test program: rig test's
    PROGRAM_MODE_MODULE,   // a module, checked as a library is
    PROGRAM_MODE_BUILD,    // a build program (spec 7.9)
};

// "program", "test", "module" or "build".
const char *program_mode_name(Program_Mode mode);

// The most .rig files a scan takes: it stops there, and says so in the log
// (rig lsp: stopped looking for .rig files at 10000). The files directories
// made bring in count too (workspace_walk_room).
const s64 SCAN_MAX_FILES = 10000;

// The most directories a walk of the directories made in one go lists
// (walk_directories): it stops there, and says so in the log (rig lsp:
// stopped looking in the directories made at 100000 directories).
const s64 WALK_MAX_DIRECTORIES = 100000;

// The projects found so far (project_find), each by the folded directory
// (os_fold_case) of the files it was looked for from, with project_find's
// failure when its lock can't be read: one project_find per directory, not
// one per file. Everything in an arena of its own.
struct Lsp_Projects;
Lsp_Projects *lsp_projects_make();
void lsp_projects_free(Lsp_Projects *projects);
// A rig.lock changed in `directory` (made, edited or deleted): every
// project found from it or a directory below it is looked for again.
void lsp_projects_forget(Lsp_Projects *projects, String directory);

// One scanned file: what decides the programs, read from its tokens.
struct Scanned_File {
    Arena arena;  // everything below
    String path;  // absolute, the host's separators
    String key;   // os_fold_case(path): two names of one file differing in case alone are one on Windows
    bool declares_main;     // main :: at the top level
    bool has_tests;         // #test
    bool imports_compiler;  // #import "Compiler"
    // The files its #loads name (load_path's, made absolute), there or not,
    // in the order written; on the heap.
    Array<String> loads;
    // The names its #imports name, a module's names but Preload, in the
    // order written; on the heap.
    Array<String> imports;
    // Where it looks for its imports as a main file: its project's
    // directory (DIR for a lock-less DIR/modules/NAME/module.rig, above).
    String project;
    bool project_module;  // it is its project's own module.rig
    bool modules_module;  // it is PROJECT/modules/NAME/module.rig
};

// Fills `f`, empty, from `text`, the file at `path` (absolute): its arena
// made here, `text` lexed (lex, with a Diagnostics and a scratch arena of
// its own, both freed before it returns, so its errors go nowhere), its
// project found through `projects`. Doesn't keep `text`.
void scan_text(Scanned_File *f, String path, String text, Lsp_Projects *projects);

// Frees what scan_text made; `f` is empty again.
void scanned_file_free(Scanned_File *f);

// Whether the exclude setting's `glob` matches `relative`, a path from a
// workspace folder: `*` is any run of characters within one name, `**` a
// whole name of its own any number of names, none included, `?` one
// character; anything else itself. Names are separated by '/', and with
// `windows` by '\' too, in either; empty names are dropped. With `windows`
// the case doesn't count, as Windows' names' doesn't: on Windows every
// letter's, folded as os_fold_case folds names (ä as Ä); on another system
// (a test of Windows' rules) the ASCII letters' alone.
bool lsp_glob_match(String glob, String relative, bool windows);

// What scan_folders or walk_directories found: the files, on the heap,
// each with its own arena; how many directories it walked (listed), and in
// how many milliseconds; whether it stopped at its most files, at its most
// directories, or because it was told to; and the projects it found them
// through, which workspace_take_scan takes over (workspace_take_walk frees
// them).
struct Scan_Result {
    Array<Scanned_File *> files;
    s64 directories;
    s64 milliseconds;
    bool capped;
    bool directories_capped;
    bool stopped;
    Lsp_Projects *projects;
};

// Scans `folders` (absolute) from the disk, as above, leaving out what
// `exclude`'s globs match and the directories `places` and `cache` name
// (rig's own modules and the cache, either may be empty), taking at most
// `max_files` files (the workspace's max_files). It reads only its
// arguments, which the caller copies for it, and makes its own projects, so
// it can run on any thread. A file that can't be read is scanned as an
// empty text: its program's check says why it can't be. When `stop` isn't
// null, another thread may set *stop to nonzero (an atomic store, with
// __atomic_store_n) for it to stop, at the next directory it would list or
// file it would read: it then gives what it found so far, `stopped` set.
// The memory it holds as it walks is what it has found and has left to
// walk, never what it has walked past.
void scan_folders(Array<String> folders, Array<String> exclude, const Module_Places *places, String cache,
                  s64 max_files, const s32 *stop, Scan_Result *out);

// Walks `directories`, each in the workspace folder of the same place in
// `folders` (or that folder itself), as scan_folders walks a folder, on any
// thread: at most `room` files (workspace_walk_room) and `max_directories`
// directories (0 for no limit) in all, `stop` as scan_folders'.
void walk_directories(Array<String> directories, Array<String> folders, Array<String> exclude,
                      const Module_Places *places, String cache, s64 room, s64 max_directories, const s32 *stop,
                      Scan_Result *out);

// Walks `directories` (absolute), each whole, as scan_folders walks a
// folder but with no exclude globs (rename's walk of a project, which reads
// the files the exclude setting leaves out too): at most `room` files and
// `max_directories` directories (0 for no limit), counting apart those one
// of `exclude`'s globs matches, relative to the one of `folders` that
// holds it, and those below one, at most `max_directories` of them too.
// Those are listed for their .rig files all the same: an excluded tree with
// no .rig file in it, a web front end's node_modules, doesn't take from
// the rest's count, but one bigger than the cap stops the walk as well.
void walk_project(Array<String> directories, Array<String> folders, Array<String> exclude,
                  const Module_Places *places, String cache, s64 room, s64 max_directories, Scan_Result *out);

// Frees a Scan_Result the workspace didn't take (its files and projects).
void scan_result_free(Scan_Result *r);

// A program of the workspace.
struct Lsp_Program {
    s64 id;     // its own while its mode, its main file's key and `alone` stay the same
    String main;  // its main file, absolute
    String key;   // os_fold_case(main)
    Program_Mode mode;
    // Its closure's keys: its main file's, then those it reaches, at any
    // depth, among the scanned files.
    Array<String> files;
    // An open document the scan doesn't hold, checked alone: a file under
    // no workspace folder, or one the exclude setting leaves out. Its
    // diagnostics are its main file's alone (the design's section 4): what
    // its check finds in the files it loads isn't the workspace's to show.
    bool alone;
};

// The workspace: its scanned files and its programs. Owned by the server's
// main thread.
struct Lsp_Workspace {
    // The folders, the main setting's paths (absolute) and the exclude
    // setting's globs: views of the caller's arrays, which it keeps alive
    // and sets again when they change.
    Array<String> folders;
    Array<String> mains;
    Array<String> exclude;
    // The scanned files by key. base.h's Table can't remove a key: a file
    // that's gone keeps it with a null value, which every walk skips. Each
    // key is copied into `keys`, since a file's own arena goes when it's
    // scanned again.
    Table<Scanned_File *> files;
    Arena keys;
    // How many of them there are, and how many each directory holds, at any
    // depth, by its folded path (os_fold_case; a key in `keys`), up to the
    // root: a directory deleted below which it holds none costs nothing.
    s64 held;
    Table<s64> below;
    // The most files it holds: SCAN_MAX_FILES (the tests set fewer).
    s64 max_files;
    Lsp_Projects *projects;
    // The programs (workspace_programs), in programs_arena, made anew each
    // time they're worked out.
    Array<Lsp_Program> programs;
    Arena programs_arena;
    s64 next_id;  // the id the next new program gets, from 1
    // Rig's own module places and the cache directory (empty when there's
    // none), in `arena`: what the scan leaves out, and what
    // workspace_is_library tells by.
    Module_Places places;
    String cache;
    Arena arena;
};

// An empty workspace, with this rig's module places, the cache directory
// and no projects found yet.
void workspace_make(Lsp_Workspace *w);
void workspace_free(Lsp_Workspace *w);

// Takes the scan's files and projects in place of the workspace's, which
// are freed; *r is left empty.
void workspace_take_scan(Lsp_Workspace *w, Scan_Result *r);

// Whether the scan would take the file at `path`: a .rig file under a
// folder, below no directory the walk leaves out or doesn't enter (a link
// to one, which it never follows, or one an exclude glob matches), and no
// exclude glob's.
bool workspace_takes(Lsp_Workspace *w, String path);

// Whether the directory at `directory`, which the editor says was made, or
// renamed so (it tells of a directory, not of each file in it), is walked
// (walk_directories): it's there, a directory, and the scan would walk it
// (workspace_takes' rules), a workspace folder itself included. *folder is
// then the folder holding it, a view of the workspace's.
bool workspace_walks(Lsp_Workspace *w, String directory, String *folder);

// Whether `directory` is below a workspace folder, in or at a directory the
// scan leaves out (workspace_takes' rules): nothing it holds is scanned.
bool workspace_leaves_out(Lsp_Workspace *w, String directory);

// How many scanned files the workspace holds below `directory`, at any
// depth. Asked of a table: nothing is walked.
s64 workspace_held_below(Lsp_Workspace *w, String directory);

// How many files a walk of `directories` (none below another) may take:
// the workspace's max_files less the files it holds but those below them,
// which the walk finds again.
s64 workspace_walk_room(Lsp_Workspace *w, Array<String> directories);

// Takes a walk of `directories` into the workspace: its files in place of
// those it scanned before, the projects found from those directories or
// below them looked for again (a rig.lock may have come with them), the
// walk's own freed; *r is left empty.
void workspace_take_walk(Lsp_Workspace *w, Array<String> directories, Scan_Result *r);

// The directory at `directory` was deleted, or renamed: every scanned file
// below it is taken away, and the projects below it forgotten. Nothing is
// read from the disk. False, having done nothing, when the workspace holds
// no file below it.
bool workspace_forget_below(Lsp_Workspace *w, String directory);

// Scans the file at `path` again: from `text`, when it `exists`; else
// takes it away. A path the scan wouldn't take (workspace_takes) is
// ignored, as the scan ignores it. A file the workspace holds keeps the
// path it holds it by: on Windows `path` may spell it in another case.
void workspace_rescan_file(Lsp_Workspace *w, String path, String text, bool exists);

// The rig.lock at `lock_path` changed: the projects of its directory and
// below are looked for again, and every scanned file there is read again
// from the disk (an open document's text the caller puts back).
void workspace_lock_changed(Lsp_Workspace *w, String lock_path);

// Works out the programs again (above) from the scanned files, the main
// setting and `open_paths`, the open documents' paths (absolute, in the
// order they were opened). True when anything changed: a program, its
// files or their order; *added and *removed then hold the ids of the
// programs that came and went (one whose mode, main file or `alone`
// changed both went and came, with a new id).
bool workspace_programs(Lsp_Workspace *w, Array<String> open_paths, Array<s64> *added, Array<s64> *removed);

// The ids of the programs whose closure holds `path`, in the programs'
// order, added to *ids.
void workspace_programs_of(Lsp_Workspace *w, String path, Array<s64> *ids);

// Whether `path` is a library's file, never checked alone: under rig's own
// module places or the cache directory, or in a vendored library's copy
// (a directory holding a .rig-vendor file, above it).
bool workspace_is_library(Lsp_Workspace *w, String path);
