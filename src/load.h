// load.h: reading a program's files (issue #112).
//
// A program can be several files: `#load "world/map.rig";` at the top level
// of one names another, whose declarations join those of the file that
// loads it, in its scope (spec 2.13, below). The parser only records each
// #load (Ast_Load); the loader takes the main file's text, as the driver
// read it, reads every file the program loads, but those whose texts the
// caller may give in place of the files' (rig check --stdin-for, rig
// lsp-check's overlays, below), and parses them all into one tree
// (parse_into), for the checker to check as it would one file.
//
// The rules:
// - A #load's path is relative to the directory of the file holding it, as
//   that file's path names it; an absolute path stays as it is (load_path,
//   base.h). The result is the path messages name the file by:
//   src/main.rig's #load "world/map.rig" is src/world/map.rig.
// - Each file is read once, however it's named: a file is known by the
//   system's id for it (os_file_id), not by its path's text, so ./b.rig,
//   sub/../b.rig, a link to b.rig, and B.RIG on Windows are all b.rig. A
//   file with no id (one that isn't there, the main file under rig check
//   --stdin, say) is known by its path made absolute instead, its case
//   folded on Windows (os_fold_case): Ä.RIG is ä.rig there too. A file
//   loading one already loaded, the main file included, loads nothing: a
//   cycle of loads is harmless, and no error. A file that can't be read is
//   reported at its first #load alone.
// - A file can be given with its text, in place of what's on disk (rig
//   check --stdin-for: an editor's text, not yet saved). It's known by the
//   same identity, so wherever the program loads it, however it's named,
//   the main file included, that text is its text, taken where a file on
//   disk would be read: first of all for the main file, right after it for
//   Preload (below), at its first #load for any other. It needn't exist,
//   and it keeps the name it would have on disk: for the main file the path
//   the caller gives, for Preload its absolute path, for any other the one
//   its first #load gives it.
// - Any number of files can be given with their texts the same way, an
//   editor's unsaved ones (rig lsp-check: Load_Options.overlay_paths): each
//   is known by its identity as the --stdin-for file is, and its text is
//   taken in the same places. The --stdin-for file comes first, then the
//   given files in their order, so a file given twice has the first text.
//   One the program never reaches is ignored, and nothing says so: an
//   editor gives every file it has open, whichever program it's in.
// - A workspace of a build program (spec 7.9) may have further files after
//   its main file, which its program's loading is given with their texts,
//   read by the driver. They come right after the main file and Preload, in
//   the order given, as if the main file #loaded each of them first,
//   keeping the names they're given, and each is known by the same
//   identity as any file.
// - The files are read in this order: the main file, Preload, the further
//   files, then each loaded file in the order its first #load was met, each
//   file's #loads followed in that same order: a queue, not a recursion, so
//   a chain of loads of any length takes no more stack than one file. It's
//   the order of the files in Diagnostics.files, which Position.file
//   numbers. The load order (spec 2.13), which errors sort file by file in
//   (diag_sort), differs: Preload comes first there, before the main file,
//   and top-level #ifs can change it further (below).
// Errors, at the #load's string, in the file holding it; each stops only
// that #load, and the loading goes on, the tree recording that a file is
// missing (Ast_File.lost_a_file), so the checker doesn't report the names
// it may have declared as unknown, or main as missing:
//   a #load path can't be empty
//   a #load path can't contain a zero byte  (the system's paths end at one)
//   'src/x.txt' isn't a .rig file           (the file isn't read)
//   cannot read 'src/x.rig': MESSAGE        (MESSAGE the system's, os_error_message)
//
// A program has a project (spec 10.1, Project): the directory of the
// nearest rig.lock above its main file, the main file's own directory when
// there's none. A workspace of a build program (spec 7.9) is given its
// build program's instead (Load_Options.project). The lock is read before
// anything else (project_read_lock): one that can't be read, or isn't one
// this rig reads, stops the loading as a missing Preload does (below), the
// tree saying why (Ast_File.load_failure):
//   LOCK:LINE: MESSAGE         (LOCK the lock's absolute path; project_read_lock's messages)
//   cannot read 'LOCK': MESSAGE
//
// `#import "json";` (spec 2.14) loads a module: the module NAME is the
// first of these that is there (module_find): the project's own module,
// PROJECT/module.rig, when its lock's `module NAME` line names NAME; then
// PROJECT/modules/NAME/module.rig; then, when the lock has a dependency
// line for NAME (issue #253, spec 10.9), the module.rig of its tree in the
// cache (cache.h), CACHE/sha256-HEX/module.rig, trusted by its directory's
// name, nothing hashed; then NAME/module.rig in the first of the places
// beside rig that has it (Module_Places, module_lookup). That's the
// program's side's lookup: the program's files, its own module's, its
// modules/' and rig's own modules'. A library's files, a locked library's
// tree or its copy in PROJECT/modules/NAME, look at the lock's names alone
// (its copy first, then the cache) and at the places, so a library builds
// the same in any project; which side a file is on is its scope's
// (Loading.scope_library). A lock line with `via` may be imported only by
// the libraries whose own locks have it as a direct line, and by the
// library itself (lock_import_allowed); to every other importer it's
// invisible, its lookup going on as if the lock hadn't the line, and only
// when that finds nothing is the line's refusal said. Preload is always
// rig's own, looked for in the places alone. A module's name is
// letters, digits and '_', a letter first, so it's never a path; nor is it
// program, the name messages give the program's own scope. It's matched as
// written, on Windows too. The file found is named by its absolute path,
// and from there it's a #load of that path: the same identity, so a module
// imported twice (Preload, which every program imports, below, and imports
// again with #import "Preload"; is the usual case), or imported and
// #loaded by a path, is read once, under the name of whichever reached it
// first; its own #loads relative to it; the same error when it can't be
// read. Its errors, at the #import's string, each also losing the file:
//   '../x' isn't a module's name
//   'program' isn't a module's name: it names the program's own scope
//   there's no module 'Nope' (looked in DIR1, DIR2 and DIR3)   (every place looked, module_find)
//   'json' (v0.1.0) isn't in the cache; run rig fetch          (a locked tree not fetched, module_find)
//   'json' (v0.1.0) has no module.rig in the cache, at CACHE/sha256-HEX
//   'json' (v0.1.0) is a link in the cache, at CACHE/sha256-HEX; delete it and run rig fetch
//   'json' (v0.1.0) isn't a directory in the cache, at CACHE/sha256-HEX; delete it and run rig fetch
//   'json' (v0.1.0) is in rig.lock, but there's no cache directory: ...   (cache_directory's reason)
//   'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly
//   'utf8' is json's dependency, not sneaky's                (a library's #import, in its file)
// (those two only when nothing else of the name is found, and also at a
// #load of a via library's module.rig the holder may not import, below;
// the second is the library's own lock's `cannot read 'PATH': MESSAGE` or
// `LOCK:LINE: MESSAGE` when that lock can't be read: lock_import_allowed)
//   modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0
//   modules/greet's .rig-vendor isn't rig vendor's marker of greet; move modules/greet away, then run rig vendor
// (a copy rig vendor made of a line's other tree, or whose marker isn't the
// line's, where it would be the line's library: vendored_copy)
// A build never fetches, nor opens a connection: a library that isn't in
// the cache is fetched by rig fetch, which the message says. A cached
// tree's files are outside the places, so they're no files of rig's own
// modules (in_module, below) and may declare no #compiler procedure, as a
// project's modules may not.
//
// Each file belongs to one scope (spec 2.14, Ast_Scope): the program's, or
// a module's. The main file and a workspace's further files are the
// program's; a module's module.rig is its module's, which is made when the
// file is first reached, named after the module (a project's own module by
// its lock's line), Preload's being the tree's preload_scope; and any other
// file is the scope of the load that first reads it, its holder's. A #load
// whose file is, by its identity, the module.rig that module_find gives for
// the name of the directory holding it, asked from the side of the #load's
// holder as its #import would be, or the project's own module, is an
// #import of that module: `#load "modules/json/module.rig";` imports json.
// A #load of the module.rig of a locked library the holder's side may not
// import (lock_import_allowed), by its identity its copy rig vendor made in
// the project's modules/ or its tree's in the cache, is refused with that
// #import's message, as the #load would put the library's file in the
// holder's scope (module_loaded); and a #load of the copy rig vendor made
// of a line it may import, when the copy is another tree's
// (vendored_copy), is refused with the stale copy's message, as its
// #import is, so the old files aren't built.
// Each #import records the scope it imports (Ast_Load.imports): the
// program's when the module.rig is the main file or a further file, which
// then takes the module's name (Ast_Scope.imported_as). A file that a
// load from another scope reaches once it's read is an error at that
// load's string, which fails, losing the file, so the names its scope
// would have seen aren't reported as unknown:
//   'PATH' is loaded by both json and the program; a file belongs to one module
// PATH the file's absolute path, the scope that has it named first. A #load
// naming json's module.rig under another directory's name (on Windows in
// another case, or through a link) is a plain #load, so a later #import of
// json reaching that file is the error too ("both the program and json"),
// as the #load is when it's the later one. Files are read in the order
// below, so the main file's #load reads a file before a module the main
// file imports is parsed, whatever their order in it.
//
// Every program imports the module Preload (spec 2.14), with no #import:
// what the language itself refers to. The loader looks for it in the places
// (module_find), and reads its module.rig right after the main file, before
// a workspace's further files, so it's file 1, named by its absolute path,
// unless it's the main file itself (below). Its scope is the first
// module's, scopes[1], since it's reached right after the main file, or the
// program's, when it's the main file. From there it's known by its identity
// as any file is: an #import "Preload"; or a #load of its path reads
// nothing more, a further file that is it adds nothing, and a main file
// that is it reads nothing more. Read second, it's placed first in load
// order, before the main file (below), with every file it reaches, so its
// declarations come first and win a clash: any other scope declaring a
// name Preload makes public is told so at its own declaration, naming
// Preload's (checker.h), and every use of the name, in any scope, finds
// Preload's. When the places have no Preload, or its module.rig can't be
// read, the loading stops before anything is parsed, with only the main
// file registered, and the tree says why (Ast_File.load_failure), which the
// driver says as rig: error: MESSAGE, status 1. No #import names Preload,
// so there's no string to report it at:
//   there's no module 'Preload' (looked in DIR1 and DIR2)   (an #import's words)
//   cannot read 'PATH': MESSAGE                             (PATH absolute, MESSAGE the system's)
// Load_Options.no_preload leaves Preload out: for the tests of the other
// rules, whose places have none.
//
// A file whose absolute path is inside one of the places, at any depth, is
// one of rig's own modules' files, whether an #import reached it or a
// #load did, the main file included (Source_File.in_module); a project's
// modules, outside the places, are not. Only such a file may declare
// #compiler procedures (spec 7.9), which the checker says. On Windows the
// case of the path doesn't count there, as it doesn't in a file's name.
//
// A program that reaches the Compiler module's module.rig (the one
// module_lookup finds for "Compiler" in the places), by an #import or by a
// #load of any spelling of its path, the main file or a workspace's further
// file being that file included, is recorded as reaching it
// (Ast_File.reaches_compiler), at the #import or #load that first named it
// (compiler_pos), or at the file's own 1:1 when it's the main file or a
// further file. The further files are added before any #load is followed,
// so when one of them is the module, a main file's #import of it doesn't
// count as first. Without a procedure called main, such a program is a
// build program (ast_is_build_program, spec 7.9): it builds others, and
// isn't an executable itself.
//
// A top-level #if (spec 4.9) is decided here, between loading and checking,
// once every file outside every #if is read (the queue above). The files are
// walked in load order, from Preload, and every file it reaches, then the
// main file and the further files, each file's top-level #loads, #imports
// and #ifs in source order: a #load places the file it names after the files
// placed so far, unless it's placed already, and an #if is decided where it
// is met, by a decider (check_decider_new, checker.h) made at the first one,
// which knows the declarations read before it: those outside every #if, the
// base. The taken branch's declarations then join the tree, as if written in
// place of the #if. Its #loads and #imports are followed there, by the rules
// above, and the files they reach are read at once, with the files those
// load in turn (their own top-level #ifs decided when the walk reaches
// them). Its nested #ifs are decided in their turn, in source order. The
// branches not taken, and every branch of a chain whose condition had an
// error, are left as they are: nothing in them is declared or read, so a
// file one of them names that isn't there is no error. A condition with an
// error leaves the program lacking what its branches may have declared, as a
// failed #load does (Ast_File.lost_a_file).
//
// The walk's order is the load order (spec 2.13): the one the program would
// have with only its taken branches written. Each file's place in it is its
// order (Source_File.order, Ast_File.order), which the errors sort by and
// the tree's lists are put in (ast_sort_declarations), so the declarations,
// the top-level #runs and the errors come file by file in it. It differs
// from the reading order in Preload's place, read right after the main file
// and placed before it with the files it reaches, and when a taken branch's
// #load comes before a #load outside every #if: main.rig's
// `#if true { #load "b.rig"; }` before its `#load "a.rig";` places b before
// a, though a is read first. A file keeps what the reading order gave it,
// though: its index (Position.file), its name (a file loaded both in a
// branch and outside every #if, by two spellings, is named by the #load read
// first), and the place where "cannot read" is said; and the program keeps
// the #import or #load read first that named the Compiler module
// (Ast_File.compiler_pos).
//
// Build programs are recognised once the #ifs are decided: an #import
// "Compiler" in a branch not taken isn't read, so it doesn't reach the
// module, and a main there isn't declared.
//
// The file given with its text (rig check --stdin-for) may be one that only
// a branch not taken loads: not part of the program on this system, so
// never reached, though the program names it. The loader tells the two
// apart for the driver, which says so (spec 10.1): it resolves the #loads
// and #imports of each branch not taken, the arms of a decided chain other
// than the taken one, and every branch of the #ifs inside such a branch,
// at any depth, never decided, as it would follow them (the same paths,
// the same identity), but reads nothing and says nothing, so a load naming
// no file is no error there either. One that names the file sets
// stdin_for_not_taken. The branches of a chain whose condition had an
// error, at any depth inside them, aren't "not taken": the condition
// decided nothing, so a load there naming the file sets stdin_for_undecided
// instead, and the driver checks the program, whose errors (the
// condition's) are what's to be said. A file that only a file loaded in a
// branch not taken loads is neither: that file isn't read, so its loads
// aren't known.
//
// The same walk tells an editor which files those branches name, the ones
// the program may not check (rig lsp-check, Load_Options.not_taken_loads):
// the file each #load of those branches names, not taken or undecided
// alike, resolved the same way, then made absolute. An #import's module
// isn't among them: a module is no file of the program's own. Nothing is
// read there either, so a file may be named that isn't there, or twice, or
// one the program reads all the same (loaded outside those branches too).

#pragma once

#include "parser.h"

// rig's own places, where #import looks for a module after the project's
// (module_find, spec 2.14), and where Preload alone is looked for, in
// order: <rig's directory>/modules, a release archive's, beside rig; then
// <rig's directory>/../modules, the repository's, bin/ beside modules/.
// Each absolute, with the host's separators (path_absolute).
struct Module_Places {
    String places[2];
};

// The places of the rig running (os_executable_directory), in the arena.
Module_Places module_places(Arena *a);

// The module NAME's module.rig: the first place with an entry named exactly
// NAME (os_list_directory: case counts on Windows too) whose module.rig
// exists; {} when there is none. NAME must be a module's name (letters,
// digits and '_', a letter first), which the caller checked. The path is
// the place, then NAME, then module.rig, each after the host's separator,
// in the arena.
String module_lookup(Arena *a, const Module_Places *places, String name);

// One dependency line of a project's rig.lock (spec 10.9): the library the
// lock calls `name`, fetched from `url` at `tag`, whose files have the tree
// hash `checksum` (archive.h), so its tree is CACHE/checksum (cache.h).
struct Lock_Dependency {
    String name, url, tag, checksum;  // checksum: "sha256-" and 64 lowercase hex digits
    // The direct dependencies whose libraries need it, at any depth, when
    // it's no direct one: the libraries that may import it, those whose own
    // locks have it as a direct line (lock_import_allowed), are among the
    // ones they reach. Empty for a direct one.
    Array<String> via;
    s64 line;                         // its line in the lock, from 1, for messages
    bool gitea;                       // the line has `gitea` after its URL: a Gitea or Forgejo server's,
                                      // which rig get --gitea writes (#254, package.h's host_archive_url)
};

// A locked library's own rig.lock, as lock_import_allowed reads it from the
// library's files: whether it's read yet, the names of its direct lines,
// the only lines it may import of the project's via lines but its own (a
// view, never grown), or why it can't be read.
struct Library_Lock {
    bool read;
    Array<String> names;
    String failure;
};

// A program's project (spec 10.1): the directory of the nearest rig.lock
// above its main file, or the main file's own directory. All absolute, the
// host's separators.
struct Project {
    String directory;
    String lock_path;   // its rig.lock; empty when there is none
    String own_module;  // the lock's `module NAME`; empty when there is none
    // The lock's dependency lines, in the lock's order. A view in the arena,
    // as its via lists are: never grown or freed.
    Array<Lock_Dependency> dependencies;
    // Where their trees are: the cache's directory (cache.h), absolute,
    // which load_program finds once when there are dependencies; or, when
    // there's none, cache_failure says why (cache_directory's *why). Both
    // empty when the lock has no dependencies, and nothing looks there.
    String cache;
    String cache_failure;
    // Each library's own lock, by its index in dependencies, read once,
    // when lock_import_allowed first needs it, into the arena of that ask;
    // or null, when each ask reads it again. load_program sets it on its
    // own copy of the project, whose asks are all in its loading arena.
    Library_Lock *library_locks;
};

// Finds the project of the main file at `path` (from the directory rig
// runs in), reading the lock found (project_read_lock). False with *why,
// "LOCK:LINE: MESSAGE" (spec 10.1), in the arena.
//
// The main file's path is made absolute by its text (path_absolute), so it
// needn't exist, nor its directory (rig check --stdin); the walk then starts
// at its directory (project_find_in). With no lock on the way, the project
// is the main file's directory, with no lock and no own module, and the
// answer is true.
bool project_find(Arena *a, String path, Project *project, String *why);

// The project of a command run in `directory` (rig fetch, rig get), or of
// a main file there (project_find): from `directory`, made absolute from
// the directory rig runs in, up to the root, the first directory holding a
// regular file named rig.lock is the project's (os_is_file: a directory of
// that name doesn't count), its lock read (project_read_lock). The walk
// ends at the root, which is its own parent (path_absolute keeps ".." at
// the root there): C:\ or \\server\share on Windows, / on Linux. With no
// lock on the way, the project is `directory` itself, with no lock, and
// the answer is true. A lock that can't be read is "cannot read 'LOCK':
// MESSAGE", with the system's reason and no line; one that isn't right is
// project_read_lock's message. False with *why, in the arena.
bool project_find_in(Arena *a, String directory, Project *project, String *why);

// Reads lock file `text` (from `lock_path`) into project->own_module and
// project->dependencies; false with *why as above.
//
// The format (spec 10.1, 10.9), a line at a time, a line ending at "\n" or
// "\r\n", its words separated by runs of spaces and tabs (a "\r" among
// them counts as one), a UTF-8 byte-order mark at the very start skipped,
// as the lexer skips one: blank lines, and lines whose first word starts
// with '#', are skipped; the first other line is `rig.lock 1`, the format;
// when the next such line's first word is `module`, and it hasn't a
// dependency's four words, or six with via (each one more with the gitea
// marker, below), its second starting with https:// or file:// as a URL
// does (a library may be named module; `module shapes # mine` is a module
// line still, and wrong), its second is the project's own module's name,
// which must be a module's (letters, digits and '_', a letter first, not
// program), and not Preload: Preload is always rig's (module_find), so a
// project's own module named so would be no module. A project's own Basic
// or Compiler takes the place of rig's, and is no mistake.
//
// Every line after those is a dependency's (Lock_Dependency), in any order
// (rig get writes them sorted by name, but a hand edit or a merge may not
// have): NAME URL TAG CHECKSUM, then optionally `via` and the names of the
// libraries that need it, joined by commas with no space. A line may have
// `gitea` after its URL, the marker of a Gitea or Forgejo server's
// (Lock_Dependency.gitea): it has it when it has five words or more, its
// third is gitea and its fifth a checksum; otherwise its third word is its
// tag, so a tag named gitea still reads. Which hosts are Gitea's is the
// fetching's to judge (package.h), never a build's. NAME is a module's
// name, the one #import gives, and neither Preload, which is always rig's,
// nor the project's own module's, which would make it unreachable; a
// lock's own Basic takes rig's place, as a project's modules/Basic does.
// URL starts with https:// or file://, and is kept as written, judged when
// it's fetched (package.h), never by a build. TAG is a tag's name
// (lock_tag_is_valid). CHECKSUM is "sha256-" and 64 lowercase hex digits,
// as the tree hash writes it (archive.h). Each `via` name is a module's. A
// name is in the lock once, in any case: no two names differ in their
// letters' case alone (lock_names_differ_in_case_alone), on every host, so
// a lock reads the same on all of them. A library is in it once too: no
// two lines have one URL, written alike, at one tag, or one checksum.
//
// The messages, LINE the line's number from 1:
//   LOCK:1: expected 'rig.lock 1', the lock file's format   (at 1 when it has no other line)
//   LOCK:LINE: rig.lock format 2 isn't one this rig reads; it reads 1
//   LOCK:LINE: expected 'module NAME'                       (module with no name, or more, not a dependency's)
//   LOCK:LINE: 'x-y' isn't a module's name                  (the module line's, a dependency's or a via name)
//   LOCK:LINE: 'program' isn't a module's name: it names the program's own scope
//   LOCK:LINE: 'Preload' isn't a name for the project's own module: Preload is always rig's
//   LOCK:LINE: a module line comes right after 'rig.lock 1'
//   LOCK:LINE: expected a dependency, NAME URL TAG CHECKSUM, as in 'json https://github.com/WoozChucky/rig-json
//              v0.1.0 sha256-…'   (one line: too few words or too many, a fifth that isn't via, via with no list)
//   LOCK:LINE: 'Preload' is always rig's, so no dependency can be named so
//   LOCK:LINE: 'shapes' is the project's own module, so no dependency can be named so
//   LOCK:LINE: 'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs
//   LOCK:LINE: 'gitea' marks a Gitea or Forgejo server's https:// URL, not a file:// one
//   LOCK:LINE: the line's URL isn't UTF-8                   (or tag; neither shown, as it can't be)
//   LOCK:LINE: 'a..b' isn't a tag's name
//   LOCK:LINE: 'sha256-AB' isn't a checksum; a checksum is sha256- and 64 lowercase hex digits
//   LOCK:LINE: via's list 'a,,b' has an empty name; its names are joined by ','
//   LOCK:LINE: 'json' is in rig.lock twice; it's first at line 3
//   LOCK:LINE: 'LIB' differs from 'lib', at line 3, only in case; names in a lock must differ in more, as
//              Windows holds modules/LIB and modules/lib as one
//   LOCK:LINE: 'j2' is file://x at v1, which is 'json' at line 3; a library has one name in a project
//   LOCK:LINE: 'j2' has the files of 'json', at line 3, its checksum the same; a library has one name in a project
// The words are shown as load_shown_name shows a name. own_module and the
// dependencies are copied into the arena; *why is in it. The VS Code
// extension's lock reader (editors/vscode/libraries.js) is a copy of this,
// check by check and message by message: a change here goes there too.
bool project_read_lock(Arena *a, String lock_path, String text, Project *project, String *why);

// Whether `tag` is a tag's name, by git's rules for a ref's (git
// check-ref-format), so every tag a repository can have is one, and none
// that git refuses: not empty; no "..", no control character, space or any
// of ~ ^ : ? * [ \; no "@{", and not "@" alone; no '/' first or last, and
// no "//"; no '.' last; no segment, between '/'s, starting with '.' or
// ending in ".lock". It may hold '/' (release/1.0): a file:// URL's archive
// is then in a subdirectory (spec 10.9).
bool lock_tag_is_valid(String tag);

// module_find's importer for a file on the program's side: the program's
// own files, its own module's, those of its modules/ that the lock doesn't
// name, and rig's own modules'. A locked library's files are its index in
// Project.dependencies instead.
const s64 IMPORTER_PROGRAM = -1;

// The file rig vendor writes in each copy it makes, PROJECT/modules/NAME/
// .rig-vendor (spec 10.9; package.h's vendor_marker): what tells its
// copies from the project's own modules, for rig vendor and for a build
// (module_find). It isn't a .rig file, so no build compiles it. Its one
// line starts with VENDOR_MARKER_START, a comment's '#', so a person who
// opens it reads what it is, then what made it.
const char *const VENDOR_MARKER = ".rig-vendor";
const char *const VENDOR_MARKER_START = "# made by rig vendor; ";

// Reads a marker's text into *line (its name, URL, tag and checksum, in
// the arena; no via, no gitea). False for a text that isn't one: anything
// but that one line, VENDOR_MARKER_START then four words each one space
// apart, the checksum a lock's (sha256- and 64 lowercase hex digits), in
// UTF-8. Its line break may be "\r\n", as git may check it out on
// Windows, or missing.
bool vendor_marker_read(Arena *a, String text, Lock_Dependency *line);

// What PROJECT/modules/NAME, in the project at `project_directory`, is to
// the lock line NAME, `line`, by its marker (VENDOR_MARKER):
enum Vendored_Copy {
    VENDORED_NONE,     // no marker there: no copy rig vendor made, a module of the project's own if anything
    VENDORED_CURRENT,  // rig vendor's copy of the line: its marker has the line's name and checksum
    VENDORED_STALE,    // a marker that hasn't: rig vendor's copy of another tree, or one that isn't the line's
};

// vendored_copy: which Vendored_Copy PROJECT/modules/NAME is, `line`
// NAME's line; for VENDORED_STALE, *stale says so, in the arena, as a
// build's error at the #import (module_find) and rig get's and rig
// remove's note (package.h) say it, a copy of another tag
//   modules/greet is rig vendor's copy of greet v0.1.0; run rig vendor to copy v0.2.0
// of another tree at the line's tag (a tag that moved, a mirror's files),
//   modules/greet is rig vendor's copy of greet v0.1.0 at sha256-OLD; run rig vendor to copy v0.1.0 at sha256-NEW
// a marker that isn't one, or names another library
//   modules/greet's .rig-vendor isn't rig vendor's marker of greet; move modules/greet away, then run rig vendor
// or one that can't be read, `cannot read 'PATH': MESSAGE`. Only the
// marker is read: its files aren't hashed, as a tree in the cache isn't,
// so a build stays as quick as with the cache; rig vendor checks them.
// Its URL isn't compared either: a copy is known by its checksum, as rig
// vendor knows it (vendored already).
Vendored_Copy vendored_copy(Arena *a, String project_directory, const Lock_Dependency *line, String *stale);

// Whether `importer` (IMPORTER_PROGRAM, or a library's index in
// project->dependencies) may #import `dependency`, a line of project's lock
// (spec 2.14); false with *why, the message, in the arena.
//
// A direct line, with no via, may be imported by anyone. A via line is the
// libraries' that need it, and only theirs: a library may import it when
// its own rig.lock has a direct line of its name, one its own build lets it
// import, so a library means in every project what its own lock says, and
// so may the library itself, its own project's own module, whose lock never
// has a line of its own name. Its lock's via lines it may not import, as in
// its own project. The libraries that may are among those the line's via
// names reach, as rig get puts
// every line of a library's own lock in the project's (package.h's
// lock_resolve), so the line's via itself grants nothing: utf8, whose lock
// names bytes, may import bytes (via json), while chess, under json too,
// whose lock doesn't, may not. The library's lock is read from its files
// as module_find takes them, its copy in PROJECT/modules/NAME or its tree
// in the cache (Project.library_locks keeps it): none there, or no lock in
// them, grants nothing; one that can't be read, or isn't right, grants
// nothing either, and is *why, `cannot read 'PATH': MESSAGE` or
// project_read_lock's `LOCK:LINE: MESSAGE`. The program's side never may,
// which keeps a program from leaning on a library it didn't choose and
// that a later rig get or rig remove may take away. A line the importer
// may not import is invisible to it (module_find), so the message is said
// only when nothing else of the name is found. The messages, naming every
// via name in the line's order ("json's", "json's and chess's", "a's, b's
// and c's"):
//   'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly
//   'utf8' is json's dependency, not sneaky's
// URL and TAG the line's, as the lock has them, `--gitea ` before the URL
// when the line is marked, so the command gets the same library.
bool lock_import_allowed(Arena *a, const Project *project, s64 importer, const Lock_Dependency *dependency,
                         String *why);

// The names of the via list `via` as the messages of a via line name its
// owners, in the arena: each with 's, in the list's order, the last two
// joined by " and ", the others by ", ": "json's", "json's and chess's",
// "a's, b's and c's" (lock_import_allowed's messages, and rig remove's of a
// via line, package.h).
String lock_via_owners(Arena *a, Array<String> via);

// The line of `lines` named `name`, or null: a lock's line of a name.
const Lock_Dependency *lock_line_named(Array<Lock_Dependency> lines, String name);

// Whether two module names (ASCII letters, digits and '_') differ in their
// letters' case alone, as lib and LIB do: names no lock may hold together
// (project_read_lock), since rig vendor would copy both into one directory
// of modules/ on Windows, whose names' case doesn't count. Equal names
// don't: they're one name.
bool lock_names_differ_in_case_alone(String x, String y);

// Module NAME's module.rig for a file of a program of `project` (spec
// 2.14), the file's side being `importer` (IMPORTER_PROGRAM, or the index
// in project->dependencies of the library whose file holds the #import);
// {} when none, *looked then holding every place looked, in order, each
// once, for the message, or *why saying why a locked module can't be used,
// or why nothing was found when a via line of NAME the importer may not
// import (lock_import_allowed) is in the lock. When `library` isn't null,
// *library is the side of the module found: the index of the lock line
// whose copy or tree it is, or IMPORTER_PROGRAM for any other module (the
// project's own, one of its modules/, rig's).
//
// A via line of NAME that the importer may not import is invisible to it:
// the lookup goes on as it would with no line of NAME, so the program's
// own modules/NAME, or rig's NAME, is found, and a library's dependency
// named Basic takes rig's Basic from no one but the libraries whose own
// locks name it.
// Only when that finds nothing is lock_import_allowed's message *why. A
// copy of that line in the project's modules/, one holding rig vendor's
// marker (VENDOR_MARKER), is the line's library, so it's passed over, not
// taken for the program's own.
//
// From a library: when the lock has a dependency named NAME that the
// library may import, PROJECT/modules/NAME/module.rig, the line's copy
// kept in the project, then its tree in the cache, as below. A copy of a
// direct line is the line's whether rig vendor made it or not, as it's
// the program's NAME too; one of a via line only when it holds the
// marker: without one, it's the program's own module, which the program
// sees in place of the line it may not import. Otherwise PROJECT/rig.lock,
// then the places' alone, *looked getting those three. Never the project's
// own module, nor the rest of its modules/: a library's #import means what
// its own lock says, in any project, and a project's modules/Basic doesn't
// replace rig's for its libraries.
//
// From the program's side, in order: PROJECT/module.rig, when the lock's
// own module is NAME; then PROJECT/modules/NAME/module.rig, the
// directory's name matched byte for byte, as module_lookup matches it;
// then, when the lock has a dependency named NAME, CACHE/CHECKSUM/
// module.rig (cache_tree_path), trusted by its directory's name: nothing
// is hashed, and nothing fetched; then the places' (module_lookup's rule).
// Preload is looked for in the places alone: it's what the language itself
// refers to, so a project may not replace it, and every program, a
// workspace's included, has the same one. *looked gets each place looked
// in, in that order, up to the one that has the module: first
// PROJECT/module.rig, when the lock names NAME but the file isn't there;
// then PROJECT/modules; then PROJECT/rig.lock, the lock's path, when it
// has dependency lines; then each of the places. A place whose text is an
// earlier one's (its case folded on Windows: a project at the repository's
// root has rig's second place for its modules) is left out, and searched
// once. Its strings are in the arena, which the result is in too. A
// project with no directory (a zeroed one) has no places of its own. NAME
// must be a module's name, which the caller checked.
//
// A dependency named NAME, that the importer may import, whose tree can't
// be used ends the search, with {} and *why, in the arena, the caller
// saying it in place of "there's no module" (load.h's messages): with no
// cache directory (project->cache empty), "'json' (v0.1.0) is in rig.lock,
// but " and project->cache_failure; with no tree there, "... isn't in the
// cache; run rig fetch"; with a link there, never followed, "... is a link
// in the cache, at TREE; delete it and run rig fetch"; with anything else
// that isn't a directory there, a file, "... isn't a directory in the
// cache, at TREE; delete it and run rig fetch"; with a tree but no
// module.rig in it, "... has no module.rig in the cache, at TREE". *why is
// left as it is otherwise.
String module_find(Arena *a, const Project *project, const Module_Places *places, String name, s64 importer,
                   Array<String> *looked, String *why, s64 *library = nullptr);

// What load_program may be given besides the main file, each optional.
struct Load_Options {
    // A file whose text is stdin_text instead of what's on disk (rig check
    // --stdin-for), when not empty: load_program says how it's found.
    String stdin_for;
    String stdin_text;
    bool *stdin_for_reached;       // when given, set to whether the program reached stdin_for
    bool *stdin_for_not_taken;     // when given, set to whether a #load or an #import in a branch not
                                   // taken (the rules above) names stdin_for
    bool *stdin_for_undecided;     // when given, set to whether one in a branch of a chain whose
                                   // condition failed, at any depth inside it, names stdin_for
    // Files whose texts are given, an editor's unsaved ones (rig lsp-check):
    // overlay_texts[i] is read in place of overlay_paths[i] wherever the
    // program loads or imports it, as stdin_for's is (Preload's module.rig
    // included), a file that isn't on disk too. Paths are known as #load
    // knows a file. One the program never reaches is ignored. stdin_for,
    // when given too, comes first.
    Array<String> overlay_paths;
    Array<String> overlay_texts;
    // When given: each #load of an #if branch not taken, resolved, absolute,
    // in the tree's arena, whether or not the program reads it elsewhere
    // (rig lsp-check's unchecked files are those it doesn't); the array is
    // the caller's, which frees it. The branches of a chain whose condition
    // failed count too (the rules above).
    Array<String> *not_taken_loads;
    const Module_Places *modules;  // rig's places: where #import looks after the project
                                   // (module_find), the only places Preload is looked for in, and
                                   // where rig's own modules' files are (in_module); null:
                                   // module_places(), rig's own
    // A workspace's further files (spec 7.9), loaded right after the main
    // file and Preload, before the main file's #loads, in this order, as if
    // it #loaded each first; named by their paths as given. more_texts holds
    // their texts, read by the caller, one for each.
    Array<String> more_files;
    Array<String> more_texts;
    System system;  // what OS is (Ast_File.system); SYSTEM_NONE, the default: the host's. For tests.
    bool no_preload;  // the program doesn't import Preload: for the tests of the loader's other rules, whose places
                      // have none; rig never sets it
    const Project *project;  // null: project_find on the main file's path
    Project *project_found;  // when given, set to the project used (the one given or found),
                             // its strings in the tree's arena
    String cache;            // the cache directory (cache.h) of a project whose lock has
                             // dependencies, absolute: for tests, which never use the
                             // user's own; empty: cache_directory()'s
    bool editor;  // the tree is in editor mode (Ast_File.editor) from the start, the decider's
                  // checking with it; only an editor's paths set it
};

// Lexes and parses `text`, the main file, named `path` (which need not
// exist: rig check --stdin reads the text from standard input, and its path
// only names it and says where its #loads are), then Preload, then every
// file it #loads or #imports, transitively, each once, into one tree,
// deciding the top-level #ifs on the way (above): every file's declarations,
// broken ones included, and the taken branches', in load order, Preload's
// first. Every file is registered with `d` (diag_add_file), located from the
// directory rig runs in (diag_locate_file, os_current_directory), and marked
// when it's one of rig's own modules' files (Source_File.in_module), the
// main file first. Errors go to `d`; the tree is returned even with errors,
// never null, so the checker still runs and reports what it finds in the
// rest. A Preload that can't be found or read, or a project's rig.lock that
// can't be read or isn't right, is no error in `d`: the tree is returned
// with nothing parsed, only the main file registered, and its load_failure
// saying why (above), for the caller to say. The tree also says which scope
// each file is in (Ast_File.scopes, file_scope, preload_scope). The tree and
// the texts read are in the arena; the files' paths are copied into `d`
// (diag_add_file), so they last as long as it does; each file's tokens are
// freed once it's parsed.
//
// The options (Load_Options), when given: with stdin_for (when not empty),
// a file whose text is stdin_text instead of what's on disk, wherever the
// program loads it, the main file included (then `text` is unused). It
// needn't exist. It keeps the name its #load gives it (load_path), or
// `path` for the main file. stdin_text, as `text`, isn't copied: the tree's
// names and `d` point into it, so the caller keeps it alive as long as
// both. *stdin_for_reached, when given, says whether the program reached
// it; *stdin_for_not_taken and *stdin_for_undecided, when given, whether a
// load in a branch not taken names it, and one in a branch of a failed
// chain (above). overlay_paths, with their texts in overlay_texts, one for
// each, are files whose texts are given the same way, after stdin_for
// (above); the texts, as stdin_text, aren't copied. *not_taken_loads, when
// given, gets the files the #loads of the branches not taken and of the
// failed chains name (above). modules, when given, are the places #import
// looks in after the project (module_find), the only ones Preload is
// looked for in, and the ones that say which files are rig's own modules'
// (in_module), in place of rig's own (module_places): the tests' own
// modules. more_files, with their texts in more_texts, are added right
// after the main file and Preload, as if the main file #loaded each first
// (a workspace's further files); the texts, as `text`, aren't copied.
// system, when not SYSTEM_NONE, is the system the program is built for,
// what OS is (Ast_File.system), so a test can load a program for either
// system on any host. no_preload leaves Preload out, for a test whose
// places have none.
// project, when given, is the program's project, in place of the one its
// main file's path finds (a workspace's, its build program's), and its lock
// isn't read again, nor its cache looked for again: a workspace uses its
// build program's. When the project's lock has dependencies and its cache
// isn't known yet, it's found once, before anything is read:
// options->cache when not empty, else cache_directory()'s, or why there's
// none (Project.cache, cache_failure), which only an #import of a locked
// module says. *project_found, when given, is set to the one used, its
// cache with it, for the driver to give the workspaces. editor makes the
// tree in editor mode (Ast_File.editor), so the decider keeps for an editor
// what it checks, as check() does.
Ast_File *load_program(Arena *a, Diagnostics *d, String path, String text, const Load_Options *options = nullptr);

// Whether paths a and b, each from the directory rig runs in, name one file
// by the loader's rules: the same id (os_file_id) when both have one, else,
// when neither has, the same path made absolute with its case folded
// (os_fold_case). A path with an id never names the same file as one
// without. rig check --stdin-for asks it before reading anything, to know
// whether the file it's given is the main file, which needn't exist then.
bool load_same_file(String a, String b);

// `name` as a message shows it, in the arena: each zero byte written \0, as
// the string had it, since the message's text would end at one. The
// loader's messages show an #import's name so, and the Compiler module's
// and rig build's the names and paths a build program gives.
String load_shown_name(Arena *a, String name);
