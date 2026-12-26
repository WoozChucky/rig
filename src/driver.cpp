// driver.cpp: rig build, every stage in order, of a program's files as they
// are on disk, and rig check, the stages up to the diagnostics, of the same
// files or with one file's text read from standard input instead, an
// editor's text not yet saved (command_check, at the end).
//
// Each of them is a compilation (Compilation), taken through its steps in
// order: load, which decides the top-level #ifs once the files outside
// every #if are read, and reads the files their taken branches load (spec
// 4.9, load.h); check; run the top-level #runs (rig build only); lower (rig
// build of an ordinary program only); each step's diagnostics printed when
// it fails. bin/unit-tests --interpret takes the same steps
// (tests/unit/interpret_mode.cpp).
//
// rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize]
// [--quiet] [--link FILE]... [--dynamic NAME]... reads the file (by default
// build.rig in the current directory), once OUTPUT is known not to name a
// directory (out/, ., ..) and each --link file to be readable, then Preload,
// the module every program imports (spec 2.14), then the files they #load
// and the modules they #import, lexes, parses and checks them, and stops
// there with the diagnostics on stderr if anything was wrong (exit 1); a
// Preload it can't find or read stops it before anything is parsed, said
// alone ("rig: error: ...", compilation_load), and so does rig check. Once
// an ordinary program has checked with no errors, rig build stops if its
// executable's path is a directory already (exit 1), only a directory
// itself: a link to one is left to the linker. Then it finds the files of
// every C library the program declares (#library, #system_library,
// #system_framework: spec 7.6) and chooses each static or dynamic, --dynamic asking for dynamic ones
// (choose_linking), and stops when one isn't found or its dynamic file can't
// be linked as it is (a diagnostic), a --dynamic word is a mistake, or two
// libraries would be copied as one name (exit 1). It stops there too when a
// file it would write would destroy another (written_clash): the executable
// or the object written over a file the program links, a library's or a
// --link file, or a library's copy over the executable or its PDB (exit 1).
// Otherwise it lowers the program (without the bounds checks of a[i] with
// --no-bounds-checks, spec 8.5). Lowering finds errors of its own, a call of
// a #compiler procedure the program would make (spec 7.9), printed as the
// others are, and then rig stops there too, writing no object (exit 1).
// Preload's __runtime_error is no such error: each call of it is a panic.
// Otherwise it makes the executable's directory if it isn't there, with
// every directory above it that's missing, and stops when it can't (exit 1),
// before anything is written. Then it has LLVM write the object file
// .build/NAME.obj (Windows) or .build/NAME.o (Linux) in the current directory,
// the module put through LLVM's O2 pipeline first with --optimize (spec 10.2),
// and unoptimised without it, and links it, then each --link file in the order
// given (an object or a static library of the user's: C the program's foreign
// procedures call, spec 10.1), then the program's libraries in the order
// declared (on Windows a static library by its path and a DLL through the
// import library rig makes of it, in .build/imports; on Linux a static library,
// a shared library whose SONAME isn't its file name and a system library by its
// path, and any other shared library (no SONAME, or that name) by name, as its
// copy in .build/libs/K), into OUTPUT, by default NAME.exe or NAME in the
// current directory, NAME being FILE.rig's name (the main file's) without its
// directory and .rig, and copies each dynamic library of the program's own next
// to it (exit 0, or 1 when a copy fails). A procedure's frame or a program too
// large for the system (spec 9.4) is an error found while the object is
// written, or by the link, whose executable is then removed: printed as the
// others are, but for a program its C makes too large, which has no place
// (exit 1).
//
// The checker runs the program's expression #runs while it checks, where it
// first needs their values (spec 7.8), in rig check too: what they print
// goes to its stdout, and one that fails is an error like any other. rig
// build then runs the top-level #runs, for their effect, once the whole
// program has checked with no errors; rig check never does. All of them run
// in a compile-time world of their own, made before the checker starts and
// freed once the runs are done, so the program's module, lowered after,
// starts from the globals' written values. The diagnostics are printed
// after every run, so a failed top-level run's error comes out with the
// rest; a run that ends the compiler (C's exit) has them printed first.
//
// A build program (spec 7.9) is a program that reaches the Compiler module
// and declares no procedure called main (ast_is_build_program): it builds
// others, and is no executable itself. rig build checks it as any program,
// refuses -o, --no-bounds-checks, --optimize and --dynamic for it, since its
// build options decide what they would, and --link, which no workspace can
// take yet (exit 2), and runs its top-level #runs, which make workspaces
// through the Compiler module's procedures (compiler_module.h). A
// workspace's libraries are chosen by the default rule and its build
// options' dynamic names, judged as --dynamic's words are, and one whose
// program, PDB, library copy or object would replace a file an earlier
// workspace that built wrote, its program, PDB or a library copy (but the
// same library copied there again), fails before its top-level #runs run; so
// does one whose program or object would be written over a file it links, or
// a copy over its own program or PDB, as rig build's program would. A build
// program that made none is an error, at its #import "Compiler" (or the
// #load that reached the module), and so is each workspace with no files, at
// the call that made it (exit 1). Then each workspace with files is built,
// in the order they were made, as a compilation of its own, from its files
// to its executable, with the build options it was given (build_workspace):
// its own globals, #runs and diagnostics, printed when it ends. Its files,
// its .build and its executable are relative to the build program's
// directory, not the current one; one whose executable's path is a directory
// already fails before it is loaded, so that is said even of one whose
// program would be a build program. One that fails doesn't stop the others,
// but rig exits 1; any other workspace whose program is itself a build
// program is an error in the build program, at the call that made it, after
// its files' own errors, a #load that failed, say.
//
// A rig build that succeeds ends with its report (spec 10.1,
// build_report.h), on stdout, after everything the #runs printed: each
// phase's time, the total, and the lines compiled, a block for the program,
// or for the build program and then each workspace, and for a build
// program the whole build's time last. Each phase is measured once, around
// it, on a clock that only goes forward (os_nanoseconds; Compilation says
// where). --quiet leaves the report out. A build that fails prints none,
// even when some workspaces were built, and rig check and interpret mode,
// which take the same steps but not build(), print none either.
//
// The checker runs even when the parser found errors, so a syntax error in
// one procedure and a type error in another are reported in one build. A
// declaration the parser gave up on stays in the tree as a broken entry, its
// name alone, which the checker takes as declared and says nothing about
// (checker.h): so it doesn't report the name as unknown, or main as
// missing, because of the syntax error. A #load that failed is the same:
// the tree records that a file is missing (Ast_File.lost_a_file), and the
// checker reports no name as unknown, nor main as missing, because of it.
//
// The object file is named after the main source file alone, so two builds
// in one directory of files with the same name in different directories
// (a/hello.rig, b/hello.rig) share .build/hello.o: one at a time, they're
// fine; at the same time, one could link the other's object.

#include "build_report.h"
#include "compiler_module.h"
#include "library.h"
#include "link.h"
#include "load.h"

// "src/hello.rig" -> "hello"; either slash. A name that is only ".rig" stays
// as it is, rather than becoming nothing.
String program_name(String path) {
    s64 start = 0;
    for (s64 i = 0; i < path.count; i++) {
        if (path.data[i] == '/' || path.data[i] == '\\') start = i + 1;
    }
    String name = string_slice(path, start, path.count - start);
    if (name.count > 4 && is_rig_file(name)) name.count -= 4;
    return name;
}

// The executable's path: `output` when given (from -o, or a workspace's
// output_name), else NAME, with .exe on Windows. On Windows an output whose
// file name has no extension gets .exe. Windows would run the file whatever
// its name, but the command line and Explorer only find and run programs by
// their extension (the PATHEXT variable lists them), so without .exe typing
// its name fails.
String executable_path(Arena *a, String output, String name, Target t) {
    bool windows = t == TARGET_WINDOWS_X64;
    if (!output.count) return string_printf(a, STR_FMT "%s", STR_ARG(name), windows ? ".exe" : "");
    if (!windows) return output;
    for (s64 i = output.count - 1; i >= 0 && output.data[i] != '/' && output.data[i] != '\\'; i--) {
        if (output.data[i] == '.') return output;
    }
    return string_printf(a, STR_FMT ".exe", STR_ARG(output));
}

// One compilation, from its files to its diagnostics: rig build's (an
// ordinary program's, a build program's, or one of its workspaces'), rig
// check's, and interpret mode's. Its steps, in order: compilation_load is
// false when nothing could be loaded (said), and the loader's errors, if
// any, are in d, which compilation_check counts; compilation_check and
// compilation_run are false when there are errors so far, and
// compilation_lower is null, those errors to be printed by
// compilation_print. Zeroed, with `arena` set, it's ready for the first;
// compilation_free ends it, after any step.
//
// The tree, the texts and the module live in the arena; the rest is the
// compilation's own, freed by compilation_free. The loader lexes and parses
// the main file, Preload and every file they #load or #import into the one
// tree, and registers each with d: messages name a file by its path as
// given (a loaded one's from the file that loads it, an imported one's and
// Preload's absolute, load.h), the debug information by its absolute path,
// from the directory rig runs in (ir_lower). #import looks in the program's
// project first (its own module, its modules/, then the libraries its
// rig.lock names, in the cache), then in rig's own places, and Preload in
// those places alone (module_find); a Preload not found there, or not
// read, or a project's rig.lock that can't be read or isn't right, stops
// the loading before anything is parsed (Ast_File.load_failure).
//
// From compilation_check until compilation_end_runs, a #run's code may end
// the process (C's exit), and the diagnostics found by then are printed as
// it ends (diag_print_at_exit). The compile-time world, where the checker
// runs the expression #runs (spec 7.8), and compilation_run the top-level
// ones, is freed before the program is lowered: the program's module is
// its own, its globals untouched by the runs. A #run's code may call the
// Compiler module's procedures (spec 7.9), which the world hands to
// compiler_module_call with the compilation's Build_State: in a build
// program they make its workspaces, and in any other create_workspace
// fails.
//
// Each step puts its phase's time in `times`, for rig build's report
// (build_report.h), read once around the step on the monotonic clock
// (os_nanoseconds): compilation_load loading's, and the lines read;
// compilation_check checking, less the expression #runs' time, which
// compilation_end_runs takes from the world as #run's, the top-level runs'
// with it; compilation_lower lowering; emit_and_link LLVM's three parts and
// linking, which compilation_choose_linking's choosing of the libraries is
// part of. The total is the caller's (build_steps, build_workspace).
struct Compilation {
    Arena *arena;
    Diagnostics d;
    Ast_File *tree;
    Build_State build;    // its calls of the Compiler module (compiler_module_call)
    Compile_Time *world;  // from compilation_check until compilation_end_runs
    Build_Times times;
    // The program's project (load.h, spec 10.1): a workspace's is its build
    // program's, given (spec 7.9), so its files' own rig.lock, if they have
    // one, doesn't count; null for any other program, whose main file's
    // path finds its own. `project` is the one used, in the arena, which a
    // build program gives its workspaces.
    const Project *given_project;
    Project project;
    // The tree is made in editor mode (Load_Options.editor): only an
    // editor's paths set it (rig lsp-check, bin/unit-tests --names); false
    // for rig build, rig test and rig check.
    bool editor;
    // Files whose texts are given in place of the disk's, an editor's
    // unsaved ones (Load_Options.overlay_paths, overlay_texts): only rig
    // lsp-check sets them. Both arrays are the caller's; the texts, as the
    // main file's, aren't copied, so the caller keeps them alive as long as
    // the tree and d.
    Array<String> overlay_paths;
    Array<String> overlay_texts;
    // When given, the files the #loads of the #if branches not taken name
    // (Load_Options.not_taken_loads): only rig lsp-check sets it, for the
    // files the program may not check. The array is the caller's.
    Array<String> *not_taken_loads;
};

// Loads the program whose main file, named `path`, holds `text`, read by
// the caller, into c->tree (load_program, with `options` when given). The
// loader's errors are in c->d, to be printed with the checker's.
static void compilation_load_text(Compilation *c, String path, String text, const Load_Options *options) {
    c->build.program_path = path;
    c->tree = load_program(c->arena, &c->d, path, text, options);
}

// Reads the main file (the file at `path`, or with from_stdin standard
// input, named `path` all the same), and stdin_for's text, and loads
// (compilation_load_text). False when nothing could be loaded: the main file
// or standard input couldn't be read, Preload, which every program imports,
// couldn't be found or read, or the project's rig.lock couldn't be read or
// isn't right (Ast_File.load_failure, load.h), or the program doesn't reach
// stdin_for (unless a failed #if's branch names it, below), said on stderr
// ("rig: error: ...").
//
// stdin_for, when not empty, is the file whose text is read from standard
// input once the main file has been read (rig check --stdin-for): one the
// program #loads, never the main file (command_check runs that as --stdin),
// and it needn't exist. The loader puts that text in its place wherever the
// program loads it (load.h). A program that never loads it isn't checked:
// rig says so alone, exit 1, since the loader's errors, if any, are about a
// program the file isn't part of, and an editor checking that file must not
// take a clean exit as its program's verdict. It says which of two ways:
// the program doesn't load the file at all, or loads it only in an #if
// branch not taken on this system (spec 4.9), which the editor tells apart
// (the file is part of the program on another system: no other main file
// is to be tried). But when a branch of an #if whose condition had an error
// names the file, the program is checked all the same: no branch was
// decided, so the file may well be the program's, and the condition's
// error is what's to be said (exit 1, as for any error).
//
// text, when given, is the main file's text, which isn't read: a main file
// that isn't on disk (rig test of a module, command_test).
//
// c->overlay_paths, with their texts, are an editor's unsaved files (rig
// lsp-check), whose texts the loader takes in place of the disk's wherever
// the program loads them (load.h); one it never loads is no error.
// c->not_taken_loads, when given, gets the files the #loads of the #if
// branches not taken name (load.h).
//
// more_files, when given, are a workspace's further files (spec 7.9),
// named as add_build_file resolved them: each is read as the main file is,
// after it, and one that can't be read is said in the same words. The
// loader puts them right after the main file (load.h).
//
// The program's project is c->given_project when there's one (a
// workspace's), else the one its main file's path finds; the one used is
// kept in c->project (Load_Options.project, project_found).
static bool compilation_load(Compilation *c, String path, bool from_stdin, String stdin_for,
                             Array<String> more_files = {}, const String *given_text = nullptr) {
    s64 start = os_nanoseconds();
    Arena *a = c->arena;
    String text = {};
    if (given_text) text = *given_text;
    bool read = given_text || (from_stdin ? os_read_stdin(a, &text) : os_read_file(a, path, &text));
    if (!read) {
        if (from_stdin) {
            fprintf(stderr, "rig: error: cannot read standard input: " STR_FMT "\n", STR_ARG(os_error_message(a)));
        } else {
            fprintf(stderr, "rig: error: cannot read '" STR_FMT "': " STR_FMT "\n", STR_ARG(path),
                    STR_ARG(os_error_message(a)));
        }
        return false;
    }
    // Read after the main file, so a main file that can't be read is said
    // first, and an editor's text isn't waited for in vain.
    String stdin_text = {};
    if (stdin_for.count && !os_read_stdin(a, &stdin_text)) {
        fprintf(stderr, "rig: error: cannot read standard input: " STR_FMT "\n", STR_ARG(os_error_message(a)));
        return false;
    }
    Array<String> more_texts = {};
    for (s64 i = 0; i < more_files.count; i++) {
        String more_text = {};
        if (!os_read_file(a, more_files[i], &more_text)) {
            fprintf(stderr, "rig: error: cannot read '" STR_FMT "': " STR_FMT "\n", STR_ARG(more_files[i]),
                    STR_ARG(os_error_message(a)));
            array_free(&more_texts);
            return false;
        }
        array_add(&more_texts, more_text);
    }
    bool reached = false, not_taken = false, undecided = false;
    Load_Options options = {};
    options.stdin_for = stdin_for;
    options.stdin_text = stdin_text;
    options.stdin_for_reached = &reached;
    options.stdin_for_not_taken = &not_taken;
    options.stdin_for_undecided = &undecided;
    options.overlay_paths = c->overlay_paths;
    options.overlay_texts = c->overlay_texts;
    options.not_taken_loads = c->not_taken_loads;
    options.more_files = more_files;
    options.more_texts = more_texts;
    options.project = c->given_project;
    options.project_found = &c->project;
    options.editor = c->editor;
    compilation_load_text(c, path, text, &options);
    array_free(&more_texts);
    // Loading ends here: what's below only decides whether to stop, and a
    // build that stops prints no report.
    c->times.phases[PHASE_LOADING] = os_nanoseconds() - start;
    c->times.lines = program_lines(&c->d);
    // No Preload to be found or read, or a project's rig.lock that can't be
    // read or isn't right: the loader stopped before parsing anything, so
    // nothing is to be checked, and what it says about stdin_for would be
    // about a program it never read.
    if (c->tree->load_failure.count) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(c->tree->load_failure));
        return false;
    }
    if (stdin_for.count && !reached && !undecided) {
        if (not_taken) {
            fprintf(stderr, "rig: error: '" STR_FMT "' loads '" STR_FMT "' only in an #if branch not taken\n",
                    STR_ARG(path), STR_ARG(stdin_for));
        } else {
            fprintf(stderr, "rig: error: '" STR_FMT "' doesn't load '" STR_FMT "'\n", STR_ARG(path),
                    STR_ARG(stdin_for));
        }
        return false;
    }
    return true;
}

// Checks the program, in a compile-time world of its own whose #compiler
// calls compiler_module_call answers on c->build, a build program's or not
// as the tree says (ast_is_build_program). From here, a #run's exit() prints
// the diagnostics found so far as it ends the process (diag_print_at_exit).
// The expression #runs run while it checks, and their time is #run's, not
// checking's: the world is new, so all it has run by the end is theirs.
static bool compilation_check(Compilation *c) {
    s64 start = os_nanoseconds();
    diag_print_at_exit(&c->d);
    c->world = compile_time_new(&c->d);
    c->build.is_build_program = ast_is_build_program(c->tree);
    compile_time_set_compiler(c->world, compiler_module_call, &c->build);
    check(c->tree, c->arena, &c->d, c->world);
    c->times.phases[PHASE_CHECKING] = os_nanoseconds() - start - compile_time_nanoseconds(c->world);
    return c->d.error_count == 0;
}

// Runs the top-level #runs, for their effect (spec 7.8), once the program
// has checked with no errors. A build program's make its workspaces.
static bool compilation_run(Compilation *c) {
    compile_time_run_top_level(c->world, c->tree);
    return c->d.error_count == 0;
}

// The runs are over: an exit() no longer prints the diagnostics, and the
// compile-time world is freed, its runs' time, expression and top-level
// #runs' and #modify blocks', taken first as #run's. Nothing when there's
// no world.
static void compilation_end_runs(Compilation *c) {
    if (!c->world) return;
    c->times.phases[PHASE_RUN] = compile_time_nanoseconds(c->world);
    diag_print_at_exit(nullptr);
    compile_time_free(c->world);
    c->world = nullptr;
}

// Lowers the checked program, its indexes bounds-checked when bounds_checks
// is set. Null when lowering found errors of its own, the calls of
// #compiler procedures the program would make (spec 7.9), which are then
// in c->d. Preload's __runtime_error's calls aren't errors: each is a
// panic. Lowered while d still holds the files' paths, which a runtime
// error's message names, and their absolute paths and directories, which
// the debug information does; the module keeps its own copies.
static Ir_Module *compilation_lower(Compilation *c, bool bounds_checks) {
    s64 errors = c->d.error_count;
    s64 start = os_nanoseconds();
    Ir_Module *module = ir_lower(c->tree, &c->d, c->arena, bounds_checks);
    c->times.phases[PHASE_LOWERING] = os_nanoseconds() - start;
    return c->d.error_count == errors ? module : nullptr;
}

// Prints the diagnostics found so far, if any, to stderr, then empties the
// list, so the next print has only those found after; error_count stays.
// Into source order first, file by file in load order: for each file the
// lexer reported the whole file before the parser began, and the parser
// before the loader's errors about its #loads; the checker came after every
// file, and reports every signature before any body.
static void compilation_print(Compilation *c) {
    if (!c->d.messages.count) return;
    diag_sort(&c->d);
    diag_print(&c->d);
    c->d.messages.count = 0;
}

// Ends the runs if they haven't ended (compilation_end_runs), and frees the
// diagnostics and the Build_State; the arena is the caller's.
static void compilation_free(Compilation *c) {
    compilation_end_runs(c);
    build_state_free(&c->build);
    diag_free(&c->d);
}

// ---------------------------------------------------------------------------
// The program's libraries (spec 7.6, 10.6): found, chosen static or dynamic,
// and put in link order, before the top-level #runs run.

// A library the program declares, as choose_linking finds it.
struct Declared_Library {
    Ast_Library *decl;
    String scope;  // its file's scope's name: "program", or its module's
    Library_Files files;
    bool dynamic;  // chosen dynamic
};

// The name of the scope file `file` is in: "program", or its module's
// (Ast_Scope.name); "program" in a tree no loader made, which has no scopes.
static String scope_name(Ast_File *tree, s32 file) {
    s32 scope = ast_scope_of(tree, file);
    return scope < tree->scopes.count ? tree->scopes[scope].name : str("program");
}

// Whether the word `word`, a --dynamic word or a workspace's dynamic name,
// names the library `name` declared in the scope `scope`: NAME names a
// library of that name in any scope, and MODULE.NAME the one in MODULE's,
// `program` being the program's own.
static bool dynamic_word_names(String word, String scope, String name) {
    for (s64 i = 0; i < word.count; i++) {
        if (word.data[i] != '.') continue;
        String after = string_slice(word, i + 1, word.count - i - 1);
        return string_eq(string_slice(word, 0, i), scope) && string_eq(after, name);
    }
    return string_eq(word, name);
}

// Whether a library `word` names is declared in a branch of some top-level
// #if of the files read, taken or not (a branch not taken declares it for
// another system), at any depth: so one command line, or one build
// program's dynamic names, serves every system.
// The branches are walked as checker.cpp's index_branches walks them,
// the nested #ifs through a worklist and an else #if chain along a loop. A
// file only a branch not taken would load isn't read, so what it declares
// isn't known.
static bool branch_declares_library(Ast_File *tree, String word) {
    Array<Ast_If_Directive *> work = {};
    for (s64 i = 0; i < tree->ifs.count; i++) array_add(&work, tree->ifs[i]);
    bool found = false;
    while (work.count && !found) {
        Ast *part = array_pop(&work);
        while (part && !found) {
            Ast_Block *block = nullptr;
            if (part->kind == AST_IF_DIRECTIVE) {
                block = ((Ast_If_Directive *)part)->then_block;
                part = ((Ast_If_Directive *)part)->else_part;
            } else {
                block = (Ast_Block *)part;
                part = nullptr;
            }
            for (s64 i = 0; i < block->statements.count && !found; i++) {
                Ast *s = block->statements[i];
                if (s->kind == AST_IF_DIRECTIVE) array_add(&work, (Ast_If_Directive *)s);
                if (s->kind != AST_LIBRARY) continue;
                found = dynamic_word_names(word, scope_name(tree, s->pos.file), ((Ast_Library *)s)->name);
            }
        }
    }
    array_free(&work);
    return found;
}

// Whether two names a library would be copied as are one file's name next
// to the program: under Windows' rules, whose names' case doesn't matter,
// in any case. Those names are ASCII, as choose_linking refuses any other
// first (is_ascii), so folding the ASCII letters is all it takes, on
// either host.
static bool same_copied_name(const Library_Host *host, String x, String y) {
    if (!host->windows) return string_eq(x, y);
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        u8 cx = x.data[i], cy = y.data[i];
        if (cx >= 'A' && cx <= 'Z') cx = (u8)(cx - 'A' + 'a');
        if (cy >= 'A' && cy <= 'Z') cy = (u8)(cy - 'A' + 'a');
        if (cx != cy) return false;
    }
    return true;
}

// The name a dynamic library is copied next to the program as (spec
// 10.6): under Windows' rules its DLL's own name, STEM.dll, which its
// import library names (link_windows.cpp); under Linux's the SONAME of its
// .so, the name the program asks the loader for, or else, having none, its
// file name, which -l:FILE records then (link.cpp). A SONAME is given as
// it is, one that is no file's name too (is_file_name), for choose_linking
// to refuse. A .so that can't be read is named by its file: the linker
// says what's wrong with it. The .so is read whole into an arena of its
// own, freed once its SONAME is copied out, so a large one's bytes aren't
// kept in `a` through the rest of the build. Under macOS's rules it is the
// dylib's file name, which the program finds it by through its rpath when
// the dylib's install name is @rpath/FILE; *install_name is then that
// name, or empty when the dylib has none or can't be read (the linker
// says what's wrong), for choose_linking to refuse any other.
static String copied_name(Arena *a, const Library_Host *host, String file, String *install_name) {
    *install_name = {};
    String name = path_last_name(file, HOST_IS_WINDOWS);
    if (host->windows) return name;
    Arena scratch = arena_make();
    String bytes = {}, soname = {};
    bool named = false;
    if (host->macos) {
        if (os_read_file(&scratch, file, &bytes) && macho_install_name(&scratch, bytes, &soname, &named) && named) {
            *install_name = string_copy(a, soname);
        }
    } else if (os_read_file(&scratch, file, &bytes) && elf_soname(&scratch, bytes, &soname, &named) && named) {
        name = string_copy(a, soname);
    }
    arena_free(&scratch);
    return name;
}

// Whether `name` is a file's name, one a copy next to the program can
// have: not empty, nor "." or "..", and holding no '/'. A SONAME needn't
// be one: ld.lld records any as the name the program needs, and the
// loader takes one holding a '/' for a path from the directory the
// program runs in, so a copy by that name would go elsewhere, outside the
// program's directory with "..", and the program wouldn't find it there.
static bool is_file_name(String name) {
    if (!name.count || string_eq(name, str(".")) || string_eq(name, str(".."))) return false;
    for (s64 i = 0; i < name.count; i++) {
        if (name.data[i] == '/') return false;
    }
    return true;
}

// Whether every byte of `name` is ASCII. Windows' loader reads the names
// of the DLLs a program imports in the system's ANSI code page, not as
// UTF-8, the import library's, so a DLL whose name isn't ASCII isn't found
// when the program starts, though it links and a #run loads it (by
// LoadLibraryExW, which takes the name as it is).
static bool is_ascii(String name) {
    for (s64 i = 0; i < name.count; i++) {
        if ((u8)name.data[i] >= 0x80) return false;
    }
    return true;
}

// "two", "three" and so on, for a count in a message.
static String count_word(Arena *a, s64 n) {
    const char *words[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
    return n >= 0 && n < 10 ? str(words[n]) : string_printf(a, "%lld", (long long)n);
}

// The words choose_linking judges: rig build's --dynamic words, or a
// workspace's Build_Options.dynamic names (spec 7.9), which only changes
// how a mistake names them and names the workspace before a mistake.
struct Dynamic_Words {
    Array<String> words;
    bool of_workspace;  // a workspace's build option, not --dynamic
    String workspace;   // that workspace's name, as given (shown by load_shown_name)
};

// The word `word` of `dynamic` as a mistake names it: --dynamic W, as the
// command line gave it, or a workspace's dynamic 'W', as its build option
// holds it, shown by load_shown_name, as a zero byte would end the message.
static String dynamic_word_shown(Arena *a, Dynamic_Words dynamic, String word) {
    if (!dynamic.of_workspace) return string_printf(a, "--dynamic " STR_FMT, STR_ARG(word));
    return string_printf(a, "dynamic '" STR_FMT "'", STR_ARG(load_shown_name(a, word)));
}

// The word SCOPE.WORD a two-scopes mistake suggests: --dynamic SCOPE.WORD,
// or, for a workspace, 'SCOPE.WORD', a name its build option could hold.
static String dynamic_choice_shown(Arena *a, Dynamic_Words dynamic, String scope, String word) {
    if (!dynamic.of_workspace) return string_printf(a, "--dynamic " STR_FMT "." STR_FMT, STR_ARG(scope), STR_ARG(word));
    return string_printf(a, "'" STR_FMT "." STR_FMT "'", STR_ARG(scope), STR_ARG(load_shown_name(a, word)));
}

// The program's libraries, chosen static or dynamic by the words in
// `dynamic`: rig build's --dynamic words, or a workspace's build options'
// dynamic names, judged alike. Not static, and in no header, as
// program_name isn't: the unit tests reach it through the unity build
// (tests/unit/unit.cpp includes src/all.cpp).
//
// Every library the checked program declares in the files it read, in
// its taken branches, used or not, is looked for (library_find,
// system_library_find, system_framework_find), from the directory rig runs in: its static file
// may serve #foreign libc procedures, and its module declares what its C
// needs of the system. One not found is a diagnostic in d at its string:
//   there's no library 'lib/raylib' (looked for lib/raylib.lib and lib/raylib.dll)
//   there's no dynamic library 'lib/fast' (looked for lib/fast.dll); #library,dynamic links only a dynamic one
//   there's no library 'lib/raylib': lib/raylib.lib is an import library, and lib/raylib.dll isn't there
//   there's no system library 'opengl33' (looked for C:\WINDOWS\system32\opengl33.dll)
//   there's no system framework 'Coco' (looked for SDK/System/Library/Frameworks/Coco.framework/Coco.tbd)
// and then nothing more is chosen. Under Linux's rules a libBASE.so that
// isn't ELF is no dynamic file (library_find), and the messages say so:
//   there's no library 'lib/greet': lib/libgreet.so isn't an ELF shared library, and lib/libgreet.a isn't there
//   there's no dynamic library 'lib/fast': lib/libfast.so isn't an ELF shared library; #library,dynamic links only a dynamic one
//
// A library is static when it has a static file, else dynamic; a
// #library,dynamic or system one is always dynamic. Each word, a --dynamic
// word or a workspace's dynamic name, in order, makes dynamic: `all`,
// every library with a dynamic file (one without stays static); NAME,
// every library of that name in any scope, unless they're in two scopes or
// more, which is a mistake; MODULE.NAME, the one in MODULE's scope
// (program's for the program's own). A word that names nothing is a
// mistake too, unless some top-level #if's branch of the files read
// declares such a library (branch_declares_library): then it's taken, for
// another system's command line or build, and changes nothing.
// The same word twice, or `all` beside others, is no mistake. A library a
// word names that has no dynamic file is a mistake. A mistake is said in
// *error, the first word's, alone, without "rig: error: ":
//   --dynamic rayblib names no library of the program
//   --dynamic shared names libraries of two modules, a and b; write --dynamic a.shared or --dynamic b.shared
//   --dynamic shared names libraries of two scopes, the program and a; write --dynamic program.shared or --dynamic a.shared
//   --dynamic greet: greet has no dynamic library (looked for lib/greet.dll)
//   --dynamic greet: greet has no dynamic library (lib/libgreet.so isn't an ELF shared library)
// A workspace's are the same, but for the word, shown as its build option
// holds it (dynamic_word_shown), and the names suggested, with the
// workspace named first, since the mistake is its build program's, and
// its own program is where the libraries are. The workspace's name and
// the word are shown by load_shown_name, a zero byte as \0:
//   workspace 'game': dynamic 'rayblib' names no library of the program
//   workspace 'game': dynamic 'shared' names libraries of two modules, a and b; write 'a.shared' or 'b.shared'
//   workspace 'game': dynamic 'greet': greet has no dynamic library (looked for lib/greet.dll)
//
// *libraries gets the libraries in declaration order, file by file in
// load order (ast_declarations), each file once (load_same_file): two
// declarations of one file are one library on the line, as the first one
// is chosen. A dynamic library that isn't the system's is copied next to
// the program, as copied_name names it; two different files that would
// be copied as one name are a mistake too:
//   two libraries would be copied beside the program as 'libgreet.so': A and B
// A and B named as messages name their files. A workspace's clash names
// the workspace first, as its words' mistakes do, since a build program's
// workspaces may each have one:
//   workspace 'game': two libraries would be copied beside the program as 'libgreet.so': A and B
// Two more are diagnostics at the library's string, as they're the file's,
// a workspace's like every other diagnostic of its program, with no
// workspace named, as the string says where: under Linux's rules a SONAME
// that isn't a file's name (is_file_name), and under Windows' a dynamic
// library's DLL, the system's too, whose name isn't ASCII (is_ascii), each
// such library's said:
//   lib/libgreet.so has the SONAME '../escaped.so', which isn't a file's name
//   lib/ärger.dll can't be linked dynamically: Windows finds a program's DLLs by ASCII names only
// False on a diagnostic or a mistake; *libraries, the caller's to free, is
// then empty. Windows' import libraries aren't made here: link_executable
// makes them.
bool choose_linking(Arena *a, Ast_File *tree, Diagnostics *d, const Library_Host *host, Dynamic_Words dynamic,
                    Array<Link_Library> *libraries, String *error) {
    *libraries = {};
    *error = {};
    Array<Declared_Library> declared = {};
    String current = os_current_directory(a);
    Array<Ast *> declarations = ast_declarations(tree);
    bool found_all = true;
    for (s64 i = 0; i < declarations.count; i++) {
        if (declarations[i]->kind != AST_LIBRARY) continue;
        Declared_Library l = {};
        l.decl = (Ast_Library *)declarations[i];
        l.scope = scope_name(tree, l.decl->pos.file);
        Library_Files *f = &l.files;
        const char *kind = l.decl->is_framework ? "framework" : "library";
        if (l.decl->is_system && host->macos && !host->sdk.count && host->sdk_error.count) {
            diag_error(d, l.decl->path_pos, "there's no system %s '" STR_FMT "': " STR_FMT, kind,
                       STR_ARG(l.decl->path), STR_ARG(host->sdk_error));
        } else if (l.decl->is_system) {
            if (l.decl->is_framework) {
                system_framework_find(a, host, l.decl->path, f);
            } else {
                system_library_find(a, host, l.decl->path, f);
            }
            if (!f->dynamic_file.count) {
                diag_error(d, l.decl->path_pos, "there's no system %s '" STR_FMT "' (looked for " STR_FMT ")", kind,
                           STR_ARG(l.decl->path),
                           STR_ARG(library_looked_text(a, host, f, !l.decl->is_framework)));
            }
        } else {
            library_find(a, host, l.decl->written_base, current, f);
            if (l.decl->is_dynamic && f->not_elf) {
                diag_error(d, l.decl->path_pos,
                           "there's no dynamic library '" STR_FMT "': " STR_FMT
                           " isn't an ELF shared library; #library,dynamic links only a dynamic one",
                           STR_ARG(l.decl->written_base), STR_ARG(f->looked[1]));
            } else if (l.decl->is_dynamic && !f->dynamic_file.count) {
                diag_error(d, l.decl->path_pos,
                           "there's no dynamic library '" STR_FMT "' (looked for " STR_FMT
                           "); #library,dynamic links only a dynamic one",
                           STR_ARG(l.decl->written_base), STR_ARG(f->looked[1]));
            } else if (!f->static_file.count && !f->dynamic_file.count && f->import_library) {
                diag_error(d, l.decl->path_pos,
                           "there's no library '" STR_FMT "': " STR_FMT " is an import library, and " STR_FMT
                           " isn't there",
                           STR_ARG(l.decl->written_base), STR_ARG(f->looked[0]), STR_ARG(f->looked[1]));
            } else if (!f->static_file.count && f->not_elf) {
                diag_error(d, l.decl->path_pos,
                           "there's no library '" STR_FMT "': " STR_FMT " isn't an ELF shared library, and " STR_FMT
                           " isn't there",
                           STR_ARG(l.decl->written_base), STR_ARG(f->looked[1]), STR_ARG(f->looked[0]));
            } else if (!f->static_file.count && !f->dynamic_file.count) {
                diag_error(d, l.decl->path_pos, "there's no library '" STR_FMT "' (looked for " STR_FMT ")",
                           STR_ARG(l.decl->written_base), STR_ARG(library_looked_text(a, host, f, false)));
            }
        }
        if (!f->dynamic_file.count && !f->static_file.count) found_all = false;
        if (l.decl->is_dynamic && !f->dynamic_file.count) found_all = false;
        l.dynamic = l.decl->is_system || l.decl->is_dynamic || !f->static_file.count;
        array_add(&declared, l);
    }
    array_free(&declarations);

    bool ok = found_all;
    for (s64 w = 0; ok && w < dynamic.words.count; w++) {
        String word = dynamic.words[w];
        if (string_eq(word, str("all"))) {
            for (s64 i = 0; i < declared.count; i++) {
                if (declared[i].files.dynamic_file.count) declared[i].dynamic = true;
            }
            continue;
        }
        // The scopes of the libraries the word names, each once.
        Array<String> scopes = {};
        for (s64 i = 0; i < declared.count; i++) {
            if (!dynamic_word_names(word, declared[i].scope, declared[i].decl->name)) continue;
            bool known = false;
            for (s64 j = 0; j < scopes.count; j++) known = known || string_eq(scopes[j], declared[i].scope);
            if (!known) array_add(&scopes, declared[i].scope);
        }
        String word_shown = dynamic_word_shown(a, dynamic, word);
        if (!scopes.count && !branch_declares_library(tree, word)) {
            *error = string_printf(a, STR_FMT " names no library of the program", STR_ARG(word_shown));
            ok = false;
        } else if (scopes.count > 1) {
            // Modules', or scopes' when the program, which is no module,
            // is one of them, named "the program".
            Array<String> names = {}, choices = {};
            const char *kind = "modules";
            for (s64 j = 0; j < scopes.count; j++) {
                bool program = string_eq(scopes[j], str("program"));
                if (program) kind = "scopes";
                array_add(&names, program ? str("the program") : scopes[j]);
                array_add(&choices, dynamic_choice_shown(a, dynamic, scopes[j], word));
            }
            *error = string_printf(a, STR_FMT " names libraries of " STR_FMT " %s, " STR_FMT "; write " STR_FMT,
                                   STR_ARG(word_shown), STR_ARG(count_word(a, scopes.count)), kind,
                                   STR_ARG(string_list(a, names, " and ")), STR_ARG(string_list(a, choices, " or ")));
            array_free(&names);
            array_free(&choices);
            ok = false;
        }
        array_free(&scopes);
        for (s64 i = 0; ok && i < declared.count; i++) {
            Declared_Library *l = &declared[i];
            if (!dynamic_word_names(word, l->scope, l->decl->name)) continue;
            if (!l->files.dynamic_file.count) {
                const char *why = l->files.not_elf ? " isn't an ELF shared library" : "";
                *error = string_printf(a, STR_FMT ": " STR_FMT " has no dynamic library (%s" STR_FMT "%s)",
                                       STR_ARG(word_shown), STR_ARG(l->decl->name),
                                       l->files.not_elf ? "" : "looked for ", STR_ARG(l->files.looked[1]), why);
                ok = false;
            }
            l->dynamic = true;
        }
    }

    // The link line, each file once, and the names shown for a copy clash.
    // A dynamic file that can't be linked is said at its string, and the
    // rest are still looked at, so each such file is said, as each library
    // not found is; it's left off the line, so a clash is only ever between
    // files that can be.
    Array<String> shown = {};
    bool files_ok = true;
    for (s64 i = 0; ok && i < declared.count; i++) {
        Declared_Library *l = &declared[i];
        Link_Library link = {};
        link.dynamic = l->dynamic;
        link.system = l->decl->is_system;
        link.file = l->dynamic ? l->files.dynamic_file : l->files.static_file;
        bool linked = false;
        for (s64 j = 0; j < libraries->count && !linked; j++) {
            linked = load_same_file((*libraries)[j].file, link.file);
        }
        if (linked) continue;
        String shown_file = link.system ? l->files.looked[0] : l->files.looked[l->dynamic ? 1 : 0];
        String install_name = {};
        if (link.dynamic && !link.system) link.copy_as = copied_name(a, host, link.file, &install_name);
        // macOS: the program records the dylib's install name and asks the
        // loader for it; only @rpath/FILE is found beside the program, by
        // its rpath, @executable_path.
        String rpath_name = string_printf(a, "@rpath/" STR_FMT, STR_ARG(link.copy_as));
        if (link.dynamic && !link.system && host->macos && install_name.count &&
            !string_eq(install_name, rpath_name)) {
            diag_error(d, l->decl->path_pos,
                       STR_FMT " has the install name '" STR_FMT "', not " STR_FMT
                       "; set it with install_name_tool -id",
                       STR_ARG(shown_file), STR_ARG(install_name), STR_ARG(rpath_name));
            files_ok = false;
            continue;
        }
        if (link.dynamic && !link.system && !host->windows && !host->macos && !is_file_name(link.copy_as)) {
            diag_error(d, l->decl->path_pos, STR_FMT " has the SONAME '" STR_FMT "', which isn't a file's name",
                       STR_ARG(shown_file), STR_ARG(link.copy_as));
            files_ok = false;
            continue;
        }
        if (link.dynamic && host->windows && !is_ascii(path_last_name(link.file, HOST_IS_WINDOWS))) {
            diag_error(d, l->decl->path_pos,
                       STR_FMT " can't be linked dynamically: Windows finds a program's DLLs by ASCII names only",
                       STR_ARG(shown_file));
            files_ok = false;
            continue;
        }
        for (s64 j = 0; j < libraries->count && link.copy_as.count; j++) {
            if (!same_copied_name(host, (*libraries)[j].copy_as, link.copy_as)) continue;
            *error = string_printf(a, "two libraries would be copied beside the program as '" STR_FMT "': " STR_FMT
                                      " and " STR_FMT,
                                   STR_ARG(link.copy_as), STR_ARG(shown[j]), STR_ARG(l->files.looked[1]));
            ok = false;
            break;
        }
        array_add(libraries, link);
        array_add(&shown, shown_file);
    }
    ok = ok && files_ok;
    array_free(&shown);
    for (s64 i = 0; i < declared.count; i++) array_free(&declared[i].files.looked);
    array_free(&declared);
    if (!ok) array_free(libraries);
    // A workspace's mistake, a word's or a copy clash, names the workspace
    // first: a word's mistake is its build program's, not its program's,
    // and a build program's workspaces may each have a clash.
    if (error->count && dynamic.of_workspace) {
        *error = string_printf(a, "workspace '" STR_FMT "': " STR_FMT, STR_ARG(load_shown_name(a, dynamic.workspace)),
                               STR_ARG(*error));
    }
    return ok;
}

// Chooses c's libraries, its checked program's, as rig build links them
// (choose_linking, with the words `dynamic`: rig build's --dynamic words or
// a workspace's dynamic names), into *libraries, the caller's to free, and
// its time is linking's (rig build's report). A library not found is
// printed as the diagnostics are, and a mistake in the words or a copy
// clash as "rig: error: ...", after what the expression #runs printed;
// false then.
static bool compilation_choose_linking(Compilation *c, Dynamic_Words dynamic, Array<Link_Library> *libraries) {
    s64 start = os_nanoseconds();
    s64 errors = c->d.error_count;
    Library_Host host = library_host_rules(c->arena);
    String error = {};
    bool ok = choose_linking(c->arena, c->tree, &c->d, &host, dynamic, libraries, &error);
    array_free(&host.linux_directories);
    c->times.phases[PHASE_LINKING] += os_nanoseconds() - start;
    if (ok) return true;
    if (c->d.error_count > errors) {
        compilation_print(c);
    } else {
        fflush(stdout);
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
    }
    return false;
}

// The object file's extension on target t, as rig build names the object
// after the main file: .obj on Windows, .o on Linux.
static const char *object_extension(Target t) {
    return t == TARGET_WINDOWS_X64 ? ".obj" : ".o";
}

// The object file rig writes for the program named `name`
// (program_name's; for rig test's, with -test after it): .build/NAME.obj
// on Windows, .build/NAME.o on Linux, from the current directory.
static String object_path(Arena *a, String name) {
    return string_printf(a, ".build/" STR_FMT "%s", STR_ARG(name), object_extension(target_host()));
}

// Writes `bytes` as the file `target`, a library's copy next to the
// program. On Linux they're written beside it first and then renamed over
// it (os_replace_file), as ld.lld writes the executable, so a copy an
// earlier build left becomes another file and is never rewritten in
// place: a program still running from that build has it mapped, and would
// crash with its code changed under it. The file beside it is removed when
// the rename fails. On Windows a DLL a running program has loaded can't be
// written over or replaced at all, so it's written in place, and that
// fails at once. False on failure, os_error_message saying why.
static bool write_library_copy(Arena *a, String target, String bytes) {
    if (HOST_IS_WINDOWS) return os_write_file(target, bytes);
    String partial = string_printf(a, STR_FMT ".partial-%llu", STR_ARG(target), (unsigned long long)os_process_id());
    if (os_write_file(partial, bytes) && os_replace_file(partial, target)) return true;
    os_remove_tree(partial);  // which, succeeding, leaves os_error_message as it was
    return false;
}

// The path a library is copied to as `copy_as` beside the program
// `executable`: the executable's path up to its last name, the separator
// after it kept, then copy_as.
static String library_copy_target(Arena *a, String executable, String copy_as) {
    String name = path_last_name(executable, HOST_IS_WINDOWS);
    String directory = string_slice(executable, 0, executable.count - name.count);
    return string_printf(a, STR_FMT STR_FMT, STR_ARG(directory), STR_ARG(copy_as));
}

// Copies each of `libraries` that has a copy_as next to the program
// `executable`, by that name (library_copy_target), its bytes as they are,
// where the program finds it when it runs (spec 10.6), each as
// write_library_copy writes it, into the executable's directory, which
// emit_and_link has made by then. A copy whose target is the library's own
// file is skipped, as load_same_file knows it: the program built into its
// library's directory, on Windows, or on Linux when the library is copied
// as its file's name, having no other SONAME. False when a copy fails, said
// in *error, without "rig: error: ": "cannot copy 'A' to 'B': MESSAGE".
static bool copy_libraries(Arena *a, Array<Link_Library> libraries, String executable, String *error) {
    for (s64 i = 0; i < libraries.count; i++) {
        const Link_Library *l = &libraries[i];
        if (!l->copy_as.count) continue;
        String target = library_copy_target(a, executable, l->copy_as);
        if (load_same_file(l->file, target) && os_file_exists(target)) continue;
        // Read into an arena of its own, freed once written, as copied_name's.
        Arena scratch = arena_make();
        String bytes = {};
        bool copied = os_read_file(&scratch, l->file, &bytes) && write_library_copy(&scratch, target, bytes);
        if (!copied) {
            *error = string_printf(a, "cannot copy '" STR_FMT "' to '" STR_FMT "': " STR_FMT, STR_ARG(l->file),
                                   STR_ARG(target), STR_ARG(os_error_message(a)));
        }
        arena_free(&scratch);
        if (!copied) return false;
    }
    return true;
}

// Makes the directory the program `executable` is written into if it
// isn't there, with every directory above it that's missing, as mkdir -p
// makes one (spec 10.1, 7.9); true when it's there then, false with the
// system's reason (os_error_message) when it couldn't be made. The
// directory is the executable's path up to its last name, the separator
// after it kept, and nothing when it has no directory. One that's there is
// never asked for, so a root ("/", "C:\", "\\?\C:\", "\" or
// "\\server\share\"), which Windows refuses to make ("Access is denied"),
// isn't. A link to a directory is taken for one: on Linux
// os_make_directory follows it (stat), and a dangling one can't be made
// ("Not a directory"); on Windows it reads the link's own attributes, so a
// dangling directory link or junction counts as a directory too, and the
// linker then says it can't write the program. The separator is kept for
// Windows, which drops the spaces and dots ending a path's last name, not
// a name's that a separator follows: the linker writes "d /prog.exe" into
// "d ", which "d /" names and "d " alone doesn't (it would be "d"). Linux's
// mkdir takes a name with a '/' after it as it takes the name.
// A name a separator follows does lose one '.' ending it on Windows,
// "nodir./prog" being "nodir\prog", for rig and the linker alike, but only
// while the path is shorter than MAX_PATH: a longer one LLVM opens as \\?\
// and its absolute path, which keeps the dot, so the linker writes into
// "lp." where rig, whose paths Windows reads as it reads any, made "lp";
// the link then fails, leaving "lp". That corner isn't covered: matching
// LLVM would mean following its length rule for each file it opens, the
// program's temporary and then the program, whose paths differ in length.
static bool make_executable_directory(String executable) {
    s64 end = executable.count - path_last_name(executable, HOST_IS_WINDOWS).count;
    String directory = string_slice(executable, 0, end);
    return !directory.count || os_file_kind(directory) == FILE_KIND_DIRECTORY || os_make_directories(directory);
}

// The size in memory of the Windows program in the file `path`, its PE
// header's SizeOfImage; 0 when it isn't one.
static s64 windows_image_size(String path) {
    s64 size = 0;
    os_read_file_parts(path, [](void *context, String part) {
        // The headers are in the first part: MS-DOS's, whose bytes 0x3c on
        // say where the PE header is, "PE\0\0", and 80 bytes into that
        // the size.
        u32 at = 0, image = 0;
        if (part.count >= 0x40 && memcmp(part.data, "MZ", 2) == 0) memcpy(&at, part.data + 0x3c, 4);
        if (at && (s64)at + 84 <= part.count && memcmp(part.data + at, "PE\0\0", 4) == 0) {
            memcpy(&image, part.data + at + 80, 4);
        }
        *(s64 *)context = image;
        return false;
    }, &size);
    return size;
}

// Whether the program, linked or not, takes more memory than its target
// lets one (target_memory_limit), where llvm_emit_object couldn't tell from
// the program's own variables:
// - A Windows program lld-link wrote says what it takes, its code and any C
//   objects' variables included.
// - On Linux the linker fails with "relocation R_X86_64_PC32 out of range:
//   2147526838 is not in ..." when code can't reach a variable, one after
//   gigabytes of zeroed ones. It says so for a C object's too, so only when
//   most of the reach is the program's own data is it taken for the
//   program's. (On macOS it says so only from 16 GiB, not from the 4 GiB
//   code reaches, so llvm_emit_object counts the zeroed ones there.)
static bool outgrown(Arena *a, Ir_Module *m, Target t, String executable, bool linked, String error) {
    if (linked) return t == TARGET_WINDOWS_X64 && windows_image_size(executable) > target_memory_limit(t);
    s64 size = 0;
    for (s64 i = 0; i < m->globals.count; i++) {
        if (!m->globals[i].is_removed) size += m->globals[i].size;
    }
    return size > target_memory_limit(t) / 2 && strstr(string_cstr(a, error), "out of range: ");
}

// c's checked and run program, lowered (compilation_lower) with
// bounds_checks, written by LLVM, optimised with `optimize` (spec 10.2), to
// the object file `object` in the directory `objects`, made if it isn't
// there, and linked into the executable `executable`, with the objects and
// static libraries of `links` after it, in their order (rig build's
// --link: spec 10.1, 10.6), then the program's `libraries`, as
// choose_linking chose them, Windows' import libraries made in
// objects/imports; the dynamic ones it ships are then copied next to the
// executable (copy_libraries). Returns the exit code. Lowering's errors are
// printed as diagnostics, and nothing is written; those of a program that
// takes more memory than it can (llvm_emit_object, outgrown) are too, and
// make no executable. The rest are said as "rig: error: ...", that of a
// program too large only by its C objects' variables too, as it has no
// place, and a copy that failed with `workspace` before it, empty for rig
// build's program, "workspace 'NAME': " for a workspace's, as a build
// program's workspaces may each copy libraries. c->times gets LLVM's parts'
// times (Llvm_Times) and linking's, the copies' included, added to
// choosing's, and says it was lowered, and optimised when it was.
//
// The executable's directory is made (make_executable_directory) once the
// program has lowered, so a build with errors found before then makes none
// (that a program is too large is found after it), and before `objects`, so
// one that can't be made ("rig: error: cannot create 'DIR': MESSAGE", DIR
// being path_directory's) leaves nothing written; every file written after
// it, the program, its PDB and the libraries' copies, has its directory
// then.
static int emit_and_link(Compilation *c, bool bounds_checks, bool optimize, String objects, String object,
                         Array<String> links, Array<Link_Library> libraries, String executable, String workspace) {
    // stdout is buffered when it's a pipe: what the #runs printed comes out
    // before any error said here, as diag_print has it.
    fflush(stdout);
    Arena *a = c->arena;
    Ir_Module *module = compilation_lower(c, bounds_checks);
    if (!module) {
        compilation_print(c);
        return 1;
    }

    if (!make_executable_directory(executable)) {
        fprintf(stderr, "rig: error: cannot create '" STR_FMT "': " STR_FMT "\n",
                STR_ARG(path_directory(executable, HOST_IS_WINDOWS)), STR_ARG(os_error_message(a)));
        return 1;
    }
    Target target = target_host();
    if (!os_make_directory(objects)) {
        fprintf(stderr, "rig: error: cannot create '" STR_FMT "': " STR_FMT "\n", STR_ARG(objects),
                STR_ARG(os_error_message(a)));
        return 1;
    }
    String error = {};
    Llvm_Times llvm = {};
    s64 errors = c->d.error_count;
    bool emitted = llvm_emit_object(module, target, object, optimize, a, &error, &llvm, &c->d);
    c->times.lowered = true;
    c->times.optimised = optimize;
    c->times.phases[PHASE_LLVM_MODULE] = llvm.module;
    c->times.phases[PHASE_OPTIMISING] = llvm.optimising;
    c->times.phases[PHASE_OBJECT] = llvm.object;
    if (c->d.error_count > errors) {
        compilation_print(c);
        return 1;
    }
    if (!emitted) {
        // The object that can't be written, or LLVM's reason to make none.
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        return 1;
    }
    // Each --link file is given by its absolute path (os_absolute_path), the
    // same file, which no linker takes for an option or a response file of
    // its own, as it would a name starting with '-' or '@' (lld-link a '/'
    // too: /debug).
    Array<String> object_files = {};
    array_add(&object_files, object);
    for (s64 i = 0; i < links.count; i++) array_add(&object_files, os_absolute_path(a, links[i]));
    s64 start = os_nanoseconds();
    bool linked = link_executable(a, target, object_files, libraries, objects, executable, &error);
    array_free(&object_files);
    if (outgrown(a, module, target, executable, linked, error)) {
        c->times.phases[PHASE_LINKING] += os_nanoseconds() - start;
        if (linked) os_remove_tree(executable);
        llvm_say_too_big(module, target, a, &error, &c->d);
        if (c->d.error_count == errors) fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        compilation_print(c);
        return 1;
    }
    if (!linked) {
        c->times.phases[PHASE_LINKING] += os_nanoseconds() - start;
        // The linker's own output, or what's missing, then rig's verdict.
        fwrite(error.data, 1, (size_t)error.count, stderr);
        if (error.count && error.data[error.count - 1] != '\n') fputc('\n', stderr);
        fprintf(stderr, "rig: error: linking failed\n");
        return 1;
    }
    bool copied = copy_libraries(a, libraries, executable, &error);
    c->times.phases[PHASE_LINKING] += os_nanoseconds() - start;
    if (!copied) fprintf(stderr, "rig: error: " STR_FMT STR_FMT "\n", STR_ARG(workspace), STR_ARG(error));
    return copied ? 0 : 1;
}

// An ordinary program, checked and run, emitted and linked (emit_and_link)
// in the current directory: its object .build/NAME.obj or .build/NAME.o
// (object_path), then the files of `links`, then its `libraries`, into
// `executable`, the path build_steps gave it (executable_path: -o's OUTPUT,
// by default NAME.exe or NAME); returns the exit code. The object is named
// after `name`, the program's.
static int build_executable(Compilation *c, String name, String executable, bool bounds_checks, bool optimize,
                            Array<String> links, Array<Link_Library> libraries) {
    String object = object_path(c->arena, name);
    // Optimised only when --optimize asked for it (spec 10.2).
    return emit_and_link(c, bounds_checks, optimize, str(".build"), object, links, libraries, executable, {});
}

// What a file a program writes is (spec 7.9, 10.1): its executable, its
// PDB beside it on Windows, a copy of one of its libraries beside it, or
// its object in .build.
enum Written_Kind { WRITTEN_PROGRAM, WRITTEN_PDB, WRITTEN_DSYM, WRITTEN_COPY, WRITTEN_OBJECT };

// A file a program writes (program_writes). A workspace's are kept once it
// has built, in the build program's arena while the workspaces are built,
// so that no later workspace writes over them (written_clash), all but its
// object: that is rig's own scratch file, which harms nothing replaced,
// and two workspaces whose first files have one name share one object, one
// after the other.
struct Written_File {
    Written_Kind kind;
    String path;       // as the program writes it: the executable, link_pdb_path's or link_dsym_path's,
                       // library_copy_target's, the object
    String file;       // a copy's library file, absolute; {} for the others
    String workspace;  // the workspace's name, as given; {} until it is kept
};

// Kind k as a message says it: "program", "PDB", "dSYM", "library copy" or
// "object".
static const char *written_kind_name(Written_Kind k) {
    if (k == WRITTEN_PROGRAM) return "program";
    if (k == WRITTEN_PDB) return "PDB";
    if (k == WRITTEN_DSYM) return "dSYM";
    if (k == WRITTEN_OBJECT) return "object";
    return "library copy";
}

// Whether a file of kind k is written into whatever file is at its path,
// through a link there, and into a file that has other names too (a hard
// link), rather than as a new file put at that name: LLVM opens the object
// and writes it in place (LLVMTargetMachineEmitToFile), and so does
// write_library_copy on Windows (os_write_file), and dsymutil writes into
// the directory a link at the .dSYM's name leads to. The linkers write the
// program, and lld-link the PDB, beside the path and rename that over it,
// as write_library_copy does on Linux, so a link at the path is replaced,
// and the file it led to, or the file another name has, is left as it was.
static bool written_through(Written_Kind k) {
    return k == WRITTEN_OBJECT || k == WRITTEN_DSYM || (k == WRITTEN_COPY && HOST_IS_WINDOWS);
}

// The files a program written as `executable` for target t, linking
// `libraries` as choose_linking chose them, with its object at `object`,
// writes, in this order: the executable; on Windows its PDB, named as the
// linker names it (link_pdb_path), and on macOS its .dSYM (link_dsym_path),
// a directory; each library's copy beside it
// (library_copy_target), in the libraries' order, leaving out those that
// copy_libraries skips, by the same test, a copy whose target is its
// library's own file (load_same_file, the file being there): the program
// built into the library's directory, or linking an earlier workspace's
// copy where it is; and the object, written before the rest but listed
// last, so that a clash of the program's is said before one of the
// object's (written_clash). The array is the caller's to free; the paths
// it makes are in `a`.
static Array<Written_File> program_writes(Arena *a, String executable, String object, Array<Link_Library> libraries,
                                          Target t) {
    Array<Written_File> list = {};
    array_add(&list, {WRITTEN_PROGRAM, executable, {}, {}});
    if (t == TARGET_WINDOWS_X64) array_add(&list, {WRITTEN_PDB, link_pdb_path(a, executable), {}, {}});
    if (t == TARGET_MACOS_ARM64) array_add(&list, {WRITTEN_DSYM, link_dsym_path(a, executable), {}, {}});
    for (s64 i = 0; i < libraries.count; i++) {
        const Link_Library *l = &libraries[i];
        if (!l->copy_as.count) continue;
        String target = library_copy_target(a, executable, l->copy_as);
        if (load_same_file(l->file, target) && os_file_exists(target)) continue;
        array_add(&list, {WRITTEN_COPY, target, l->file, {}});
    }
    array_add(&list, {WRITTEN_OBJECT, object, {}, {}});
    return list;
}

// The file `path` leads to, an absolute path in its own form
// (os_absolute_path: on Linux with its ".." left in), as the path that
// reaches it with every link on the way followed, its last name's too, in
// the arena; or, while it isn't there, where it would be. Its longest
// leading part that is there is followed by the system (os_real_path); the
// names after it, which make_executable_directory makes as directories,
// are added by their text, each ".." taking away the name before it, and
// the path so far followed again wherever it is there, as after a ".." the
// names can be ones that are, a link too. So on Linux, with alias a link
// to out, alias/new/../x is out/x before alias/new is made, as the system
// takes it once it is, new/../alias/x is out/x too, and with inner a link
// to out/in, inner/../x is out/x, not x.
static String written_place(Arena *a, String path) {
    u64 id[3];
    if (os_file_id(path, id)) return os_real_path(a, path);
    String directory = path_directory(path, HOST_IS_WINDOWS);
    if (!directory.count || string_eq(directory, path)) return path;
    String name = path_last_name(path, HOST_IS_WINDOWS);
    String place = written_place(a, directory);
    if (!name.count || string_eq(name, str("."))) return place;
    if (string_eq(name, str(".."))) place = path_directory(place, HOST_IS_WINDOWS);
    else place = path_join(a, place, name);
    return os_file_id(place, id) ? os_real_path(a, place) : place;
}

// A name in a directory, as same_written_path compares two: the directory
// with every link on the way to it followed (written_place), and by its
// id when it's there (os_file_id), and the name, both case folded
// (os_fold_case). By the id, a directory that two spellings the system
// takes for two paths reach is one: on Windows a share's,
// \\localhost\C$\out, and C:\out.
struct Written_Place {
    String directory;
    String name;
    u64 id[3];
    bool has_id;
};

// The place of the file at `path`, from the directory rig runs in: with
// `follow`, of the file it leads to (written_place), a link at its last
// name followed too, as a reader opens it; without, of that name itself, a
// link there being what a file renamed over it replaces. A name that is
// there and is no link is the same either way, found as the system finds
// it (os_real_path), on Windows by its long name for an 8.3 one, say.
// Whether the last name is a link is asked of it in its directory, the
// directory found first (written_place), made or not: on Linux
// out/new/../latest can't be looked at while out/new isn't made, though
// latest, a link, is there, and make_executable_directory makes out/new
// before the path is written.
static Written_Place written_place_of(Arena *a, String path, bool follow) {
    String absolute = os_absolute_path(a, path);
    String place = {};
    if (!follow && !path_names_directory(absolute, HOST_IS_WINDOWS)) {
        String directory = written_place(a, path_directory(absolute, HOST_IS_WINDOWS));
        String named = path_join(a, directory, path_last_name(absolute, HOST_IS_WINDOWS));
        if (os_file_kind(named) == FILE_KIND_LINK) place = named;
    }
    if (!place.count) place = written_place(a, absolute);
    Written_Place p = {};
    String directory = path_directory(place, HOST_IS_WINDOWS);
    p.has_id = os_file_id(directory, p.id);
    p.directory = os_fold_case(a, directory);
    // The name alone, folded as its own volume folds names, not as the
    // volume rig runs from does.
    p.name = os_fold_case_as(a, path_last_name(place, HOST_IS_WINDOWS), os_folds_case(place));
    return p;
}

// Whether places p and q are one: one name, in directories of one id, or,
// when either has none, of one path.
static bool same_place(const Written_Place &p, const Written_Place &q) {
    if (!string_eq(p.name, q.name)) return false;
    if (p.has_id && q.has_id) return memcmp(p.id, q.id, sizeof p.id) == 0;
    return string_eq(p.directory, q.directory);
}

// Whether the file x, each path from the directory rig runs in, would be
// written over the file y, written through x's path when `through`
// (written_through) and otherwise as a new file renamed over that name. With
// `followed`, y's place is the file its path leads to, a link at its last name
// followed (written_place_of), as a reader opens it: y is a file that is there
// and must stay, one the program links, or the bytes an earlier workspace
// wrote. Without, it is y's name itself, a link there not followed: one of the
// program's own, written by rename before x is, or the name by which an earlier
// workspace's program is run or loads a library copy (written_clash asks both
// of an earlier workspace's files). x is written over y when x's own name is
// y's place; or, written through, when the file x leads to is y's place, or,
// `followed`, has y's file id (os_file_id), as another name of y's file, a hard
// link, does, which no path's text knows. So a program written at out/latest, a
// link to out/one, replaces the link and leaves out/one as it was, while an
// object written there writes out/one; and a program written at another name of
// a file it links, a hard link, leaves that file as it was, while an object
// written there writes into it. A link at x's last name that leads nowhere is
// no file's name, and a file written through it lands where nothing is: on no
// kept file, but it could on one of the program's own written before it, a
// Windows copy written through a link to where the program will be, which isn't
// covered. Where a path's directories aren't there yet, its place is where it
// will be once they are made (written_place): on Linux, which walks every name
// of a path, out/new/../x has no id while out/new isn't made, though out/x is
// there, and make_executable_directory makes out/new before the linker writes
// out/new/../x, which is out/x.
static bool same_written_path(Arena *a, String x, bool through, String y, bool followed) {
    Written_Place there = written_place_of(a, y, followed);
    if (same_place(written_place_of(a, x, false), there)) return true;
    if (!through) return false;
    if (same_place(written_place_of(a, x, true), there)) return true;
    u64 id_x[3], id_y[3];
    return followed && os_file_id(x, id_x) && os_file_id(y, id_y) && memcmp(id_x, id_y, sizeof id_x) == 0;
}

// Whether a file of `own`, those a program will write (program_writes),
// would be written over a file it mustn't (same_written_path, each file
// written as written_through says). The first such is said in *error,
// without "rig: error: " and, for a workspace, its name, the checks in
// this order:
//   - its program or its object over a file of `linked`, the files it
//     links (its libraries' files and, for rig build and rig test, its
//     --link files): the object, written first, would write over the
//     file before the linker reads it, and the linker would replace it
//     with the program once it has read it, the file destroyed either
//     way:
//       the program would be written to 'lib/shared.dll', which is a file it links
//       the program's object would be written to '.build/helper.o', which is a file it links
//   - one of its copies over its own program, PDB or dSYM, which copy_libraries
//     would replace once the linker had written them:
//       the library copy 'out/shared.dll' would replace the program
//       the library copy 'out/shared.dll' would replace the program's PDB
//     (no library is copied by a PDB's name, so only on Windows, where a
//     copy is written through a link, out/shared.dll being one to
//     game.pdb, say);
//   - any of its files, in their order, over one of `earlier`, the files
//     the workspaces built before it wrote, in theirs, an earlier program
//     then being gone or loading the wrong library, said with both kinds
//     (written_kind_name), E being the earlier workspace's name:
//       its library copy 'out/libshared.so' would replace the program of workspace 'E'
//     An earlier file is both its name, by which its program is run or
//     loads it, and the file that name leads to, which holds its bytes:
//     two places when it was written through a link at its name, a
//     Windows copy at out/shared.dll, a link to out/real.dll, say. A file
//     over either is a clash: its name (for one written by rename) or the
//     file it is written into (for one written through) being either
//     place. So a program at out/shared.dll is refused, though it would
//     replace only the link, and so is one at out/real.dll. A file the
//     program links is only the file its name leads to: a program written
//     at a --link file's link, which it replaces, harms nothing.
//     A program over a program is a clash even when the two would be the
//     same, two workspaces of one first file and no output name: two
//     workspaces making one output is a mistake. A copy over a copy is
//     none when both are of one library file (load_same_file), its copy
//     there being the one the earlier program loads; of different files
//     it is said naming both, A being the earlier workspace's:
//       two libraries would be copied as 'out/libgreet.so': A, by workspace 'E', and B
// So two workspaces with one output name are said by their programs, not
// their PDBs. Its object over its own other files isn't asked about: they
// are written after it, and replace only rig's scratch file.
static bool written_clash(Arena *a, Array<Written_File> earlier, Array<Written_File> own, Array<String> linked,
                          String *error) {
    for (s64 i = 0; i < own.count; i++) {
        Written_Kind kind = own[i].kind;
        if (kind != WRITTEN_PROGRAM && kind != WRITTEN_OBJECT) continue;
        for (s64 j = 0; j < linked.count; j++) {
            if (!same_written_path(a, own[i].path, written_through(kind), linked[j], true)) continue;
            *error = string_printf(a, "the program%s would be written to '" STR_FMT "', which is a file it links",
                                   kind == WRITTEN_OBJECT ? "'s object" : "", STR_ARG(own[i].path));
            return true;
        }
    }
    for (s64 i = 0; i < own.count; i++) {
        if (own[i].kind != WRITTEN_COPY) continue;
        for (s64 j = 0; j < own.count; j++) {
            if (own[j].kind != WRITTEN_PROGRAM && own[j].kind != WRITTEN_PDB && own[j].kind != WRITTEN_DSYM) continue;
            if (!same_written_path(a, own[i].path, written_through(WRITTEN_COPY), own[j].path, false)) continue;
            *error = string_printf(a, "the library copy '" STR_FMT "' would replace the program%s",
                                   STR_ARG(own[i].path),
                                   own[j].kind == WRITTEN_PDB    ? "'s PDB"
                                   : own[j].kind == WRITTEN_DSYM ? "'s dSYM"
                                                                 : "");
            return true;
        }
    }
    for (s64 i = 0; i < own.count; i++) {
        const Written_File *mine = &own[i];
        for (s64 j = 0; j < earlier.count; j++) {
            const Written_File *theirs = &earlier[j];
            bool through = written_through(mine->kind);
            if (!same_written_path(a, mine->path, through, theirs->path, true) &&
                !same_written_path(a, mine->path, through, theirs->path, false)) {
                continue;
            }
            bool copies = mine->kind == WRITTEN_COPY && theirs->kind == WRITTEN_COPY;
            if (copies && load_same_file(mine->file, theirs->file)) continue;
            // load_shown_name: a zero byte would end the message.
            String workspace = load_shown_name(a, theirs->workspace);
            if (copies) {
                *error = string_printf(a, "two libraries would be copied as '" STR_FMT "': " STR_FMT
                                          ", by workspace '" STR_FMT "', and " STR_FMT,
                                       STR_ARG(mine->path), STR_ARG(theirs->file), STR_ARG(workspace),
                                       STR_ARG(mine->file));
            } else {
                *error = string_printf(a, "its %s '" STR_FMT "' would replace the %s of workspace '" STR_FMT "'",
                                       written_kind_name(mine->kind), STR_ARG(mine->path),
                                       written_kind_name(theirs->kind), STR_ARG(workspace));
            }
            return true;
        }
    }
    return false;
}

// Whether a program of rig build's or rig test's, written as `executable`
// with its object `object`, linking `libraries` and the --link files
// `links` as given, would write one of its files over another or over a
// file it links (written_clash; no workspace came before it). When it
// would, it is said, "rig: error: " before written_clash's words, after
// what the expression #runs printed: stdout is buffered when it's a pipe.
static bool program_clash(Arena *a, String executable, String object, Array<Link_Library> libraries,
                          Array<String> links) {
    Array<Written_File> own = program_writes(a, executable, object, libraries, target_host());
    Array<String> linked = {};
    for (s64 i = 0; i < libraries.count; i++) array_add(&linked, libraries[i].file);
    for (s64 i = 0; i < links.count; i++) array_add(&linked, links[i]);
    String error = {};
    bool clash = written_clash(a, {}, own, linked, &error);
    array_free(&linked);
    array_free(&own);
    if (clash) {
        fflush(stdout);
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
    }
    return clash;
}

// Workspace w's steps on c, its own compilation, in order (build_workspace);
// true when it built, c left for the caller to free. `written` holds the
// files the workspaces built before it wrote (written_clash), and gets its
// own once it has built, in the build program's arena.
static bool workspace_steps(Compilation *build, Build_Workspace *w, Compilation *c, Array<Written_File> *written) {
    // Its paths are relative to the build program's directory, which
    // load_path takes from the build program's main file's path, as a #load
    // in that file would be. load.cpp's HOST_IS_WINDOWS: the files are the
    // host's.
    Arena *a = c->arena;
    Target target = target_host();
    String program = build->build.program_path;
    String name = program_name(w->files[0]);
    String objects = load_path(a, program, str(".build"), HOST_IS_WINDOWS);
    String object = load_path(a, program, object_path(a, name), HOST_IS_WINDOWS);
    // An output name is taken as -o takes one, and the first file's name as
    // rig build takes the main file's: on Windows each gets .exe as there.
    String executable = w->output_name.count
                            ? executable_path(a, load_path(a, program, w->output_name, HOST_IS_WINDOWS), {}, target)
                            : executable_path(a, {}, load_path(a, program, name, HOST_IS_WINDOWS), target);
    // An executable that would be a directory is refused before anything
    // is loaded, as a program's is once it has checked, so a workspace
    // whose program turns out to be a build program gets this refusal, not
    // the build program's error below. Only a directory itself
    // (os_file_kind, which doesn't follow links): a link to one at that
    // path is left to the linker, which says it can't write the program.
    if (os_file_kind(executable) == FILE_KIND_DIRECTORY) {
        fprintf(stderr, "rig: error: the program would be written to '" STR_FMT "', which is a directory\n",
                STR_ARG(executable));
        return false;
    }

    // The files after the first, a view of w's list that the loader only
    // reads.
    Array<String> more_files = {w->files.data + 1, w->files.count - 1, w->files.count - 1};
    // Its modules are found from the build program's project, wherever its
    // files are (spec 7.9).
    c->given_project = &build->project;
    if (!compilation_load(c, w->files[0], false, {}, more_files)) return false;
    if (ast_is_build_program(c->tree)) {
        // Its files' own errors first, the loader's and the parser's: a
        // #load that failed may be why it has no main.
        compilation_print(c);
        // load_shown_name: a zero byte would end the message.
        diag_error(&build->d, w->made_at, "workspace '" STR_FMT "' is a build program; a workspace builds an "
                                          "ordinary program",
                   STR_ARG(load_shown_name(c->arena, w->name)));
        compilation_print(build);
        return false;
    }
    if (!compilation_check(c)) {
        compilation_print(c);
        return false;
    }
    // Its libraries are chosen as rig build's are, its build options'
    // dynamic naming those to link dynamically, judged here as --dynamic's
    // words are: a mistake fails the workspace before its top-level #runs
    // run, said with its name. Its dynamic libraries are copied beside its
    // executable (emit_and_link), as a program's are. Then the files it
    // will write, its program, its PDB, its copies and its object
    // (program_writes), are checked against the files it links, against
    // each other, and against those the workspaces built before it wrote
    // (written_clash): one that would be written over another fails it
    // here too, before its #runs, so nothing of it is written.
    Array<Link_Library> libraries = {};
    if (!compilation_choose_linking(c, {w->dynamic, true, w->name}, &libraries)) return false;
    String shown = load_shown_name(a, w->name);
    Array<Written_File> own = program_writes(a, executable, object, libraries, target);
    Array<String> linked = {};
    for (s64 i = 0; i < libraries.count; i++) array_add(&linked, libraries[i].file);
    String error = {};
    bool clash = written_clash(a, *written, own, linked, &error);
    array_free(&linked);
    if (clash) {
        fflush(stdout);
        fprintf(stderr, "rig: error: workspace '" STR_FMT "': " STR_FMT "\n", STR_ARG(shown), STR_ARG(error));
        array_free(&own);
        array_free(&libraries);
        return false;
    }
    if (!compilation_run(c)) {
        compilation_print(c);
        array_free(&own);
        array_free(&libraries);
        return false;
    }
    compilation_end_runs(c);
    String workspace = string_printf(a, "workspace '" STR_FMT "': ", STR_ARG(shown));
    bool built =
        emit_and_link(c, w->bounds_checks, w->optimize, objects, object, {}, libraries, executable, workspace) == 0;
    // Its files are kept only once it has built, all but its object (rig's
    // scratch file): those of a workspace that failed, at its link or its
    // copy after the link included, may be replaced by a later one's.
    for (s64 i = 0; built && i < own.count; i++) {
        if (own[i].kind == WRITTEN_OBJECT) continue;
        Written_File kept = own[i];
        kept.path = string_copy(build->arena, own[i].path);
        kept.file = string_copy(build->arena, own[i].file);
        kept.workspace = w->name;
        array_add(written, kept);
    }
    array_free(&own);
    array_free(&libraries);
    return built;
}

// Workspace w of the build program in `build`, compiled and linked as a
// compilation of its own (spec 7.9), in an arena of its own: its files,
// diagnostics, compile-time world, globals and #runs are its own, shared
// with neither the build program nor another workspace. Its first file is
// its main file, and the others are loaded right after it (load.h). Its
// paths are relative to the build program's directory: its files, as
// add_build_file resolved them; its object, in that directory's .build,
// named after its first file as rig build names one; and its executable,
// in that directory, named output_name, or after its first file when that's
// empty, its directory made if it isn't there (emit_and_link). An
// executable whose path is a directory already is refused before its
// files are loaded ("rig: error: the program would be written to 'PATH',
// which is a directory"), the path as load_path joins it, and the
// workspace fails, whatever its files hold. Its own diagnostics are
// printed when its compilation ends. A program that is itself a build
// program, its executable no directory, is an error in `build`'s
// diagnostics instead, at the create_workspace call that made it, printed
// right then, after the errors loading its files found, and isn't checked.
// `written` holds the files the workspaces built before it wrote, and gets
// its own (workspace_steps). True when it built. `block` gets its
// part of rig build's report, titled "workspace 'NAME'" in `build`'s
// arena: its compilation's times, and its total, from here to its end.
static bool build_workspace(Compilation *build, Build_Workspace *w, Array<Written_File> *written,
                            Report_Block *block) {
    s64 start = os_nanoseconds();
    // stdout is buffered when it's a pipe: what the build program's and the
    // earlier workspaces' #runs printed comes out before this one's
    // executable is refused as a directory or a file of it that can't be
    // read is said, as diag_print has it.
    fflush(stdout);
    Arena arena = arena_make();
    Compilation c = {};
    c.arena = &arena;
    bool built = workspace_steps(build, w, &c, written);
    compilation_free(&c);
    arena_free(&arena);
    // load_shown_name, as the build program's messages show a name.
    String name = load_shown_name(build->arena, w->name);
    block->title = string_printf(build->arena, "workspace '" STR_FMT "'", STR_ARG(name));
    block->times = c.times;
    block->times.total = os_nanoseconds() - start;
    return built;
}

// A build program's workspaces, once its top-level #runs are done (spec
// 7.9); returns the exit code. A build program that made none has nothing
// to build: the error is at the #import or #load that reached the Compiler
// module. Each workspace with no files gets its error, at the
// create_workspace call that made it, and these are printed together. Then
// each workspace with files is built (build_workspace), in the order they
// were made, whether one before it failed or not, one whose program, PDB,
// library copy or object would replace a file the workspaces built before
// it wrote failing (written_clash); the exit code is 1 when anything failed.
// `report` gets a block for each workspace built.
static int build_workspaces(Compilation *c, Array<Report_Block> *report) {
    Build_State *s = &c->build;
    if (!s->workspaces.count) {
        diag_error(&c->d, c->tree->compiler_pos, "the build program created no workspace");
        compilation_print(c);
        return 1;
    }
    for (s64 i = 0; i < s->workspaces.count; i++) {
        Build_Workspace *w = &s->workspaces[i];
        // load_shown_name: a zero byte would end the message.
        if (!w->files.count) {
            diag_error(&c->d, w->made_at, "workspace '" STR_FMT "' has no files",
                       STR_ARG(load_shown_name(c->arena, w->name)));
        }
    }
    compilation_print(c);
    bool failed = c->d.error_count > 0;
    Array<Written_File> written = {};
    for (s64 i = 0; i < s->workspaces.count; i++) {
        Build_Workspace *w = &s->workspaces[i];
        if (!w->files.count) continue;
        Report_Block block = {};
        if (build_workspace(c, w, &written, &block)) {
            array_add(report, block);
        } else {
            failed = true;
        }
    }
    array_free(&written);
    return failed ? 1 : 0;
}

// rig build's steps on c, in order; returns the exit code, c left for the
// caller to free. A program with errors has them printed, exit 1, whatever
// the command line says. A build program (spec 7.9) then refuses -o,
// --no-bounds-checks, --optimize and --dynamic, since its build options
// decide what they would (a workspace's libraries are chosen by the default
// rule and its build options' dynamic names), and --link, since its
// workspaces have no way to be given one yet (exit 2, said for the first of
// them given alone, in the order -o, --no-bounds-checks, --optimize, --link,
// --dynamic), before anything runs. An ordinary program whose executable,
// `output` or by default NAME.exe or NAME (executable_path), is a directory
// already is refused there too (exit 1), before its top-level #runs run,
// rather than the linker failing on it once the program has compiled: only a
// directory itself (os_file_kind, which doesn't follow links), as a link to
// one at that path is left to the linker, which says it can't write the
// program. Its libraries are then found and chosen static or dynamic, by the
// --dynamic words in `dynamic` (compilation_choose_linking): one not found
// or whose dynamic file can't be linked as it is, a --dynamic mistake, or
// two libraries that would be copied as one name, stops the build before
// its top-level #runs run (exit 1); an executable or an object that would
// be written over a file it links, or a library copy that would be written
// over the executable or its PDB, stops it there too (program_clash). A
// failed top-level #run stops the build there (exit 1): no workspace is
// built. `report` gets the program's block of rig build's report, titled
// `path`, its total from here to its executable written; or a build
// program's, its total from here to its #runs' end, and then each
// workspace's (build_workspaces).
static int build_steps(Compilation *c, String path, String output, bool bounds_checks, bool optimize,
                       Array<String> links, Array<String> dynamic, Array<Report_Block> *report) {
    s64 start = os_nanoseconds();
    if (!compilation_load(c, path, false, {})) return 1;
    if (!compilation_check(c)) {
        compilation_print(c);
        return 1;
    }
    bool build_program = c->build.is_build_program;
    if (build_program && (output.count || !bounds_checks || optimize || links.count || dynamic.count)) {
        compilation_end_runs(c);
        // stdout is buffered when it's a pipe: what the expression #runs
        // printed while checking comes out before the refusal, as
        // diag_print has it.
        fflush(stdout);
        if (output.count) {
            fprintf(stderr, "rig: error: -o can't be used with a build program; its build options set the output\n");
        } else if (!bounds_checks) {
            fprintf(stderr, "rig: error: --no-bounds-checks can't be used with a build program; its build options "
                            "set the bounds checks\n");
        } else if (optimize) {
            fprintf(stderr, "rig: error: --optimize can't be used with a build program; its build options set "
                            "optimize\n");
        } else if (links.count) {
            fprintf(stderr, "rig: error: --link can't be used with a build program, for now\n");
        } else {
            fprintf(stderr, "rig: error: --dynamic can't be used with a build program; its build options choose "
                            "the dynamic libraries\n");
        }
        return 2;
    }
    // An ordinary program's executable, -o's or its default name, once it's
    // known to be one: a build program's default name is never written, so
    // a build/ directory beside build.rig is no clash. A directory itself,
    // not a link to one, as above.
    String executable = {};
    if (!build_program) {
        executable = executable_path(c->arena, output, program_name(path), target_host());
        if (os_file_kind(executable) == FILE_KIND_DIRECTORY) {
            compilation_end_runs(c);
            // As above: what the expression #runs printed comes out first.
            fflush(stdout);
            fprintf(stderr, "rig: error: the program would be written to '" STR_FMT "', which is a directory\n",
                    STR_ARG(executable));
            return 1;
        }
    }
    Array<Link_Library> libraries = {};
    if (!build_program && !compilation_choose_linking(c, {dynamic, false, {}}, &libraries)) return 1;
    // The files it will write against those it links and each other.
    if (!build_program &&
        program_clash(c->arena, executable, object_path(c->arena, program_name(path)), libraries, links)) {
        array_free(&libraries);
        return 1;
    }
    if (!compilation_run(c)) {
        compilation_print(c);
        array_free(&libraries);
        return 1;
    }
    compilation_end_runs(c);
    if (build_program) {
        c->times.total = os_nanoseconds() - start;
        array_add(report, {path, c->times});
        return build_workspaces(c, report);
    }
    int status = build_executable(c, program_name(path), executable, bounds_checks, optimize, links, libraries);
    array_free(&libraries);
    c->times.total = os_nanoseconds() - start;
    array_add(report, {path, c->times});
    return status;
}

// rig build's work; returns the exit code. `output` may be {}: the default,
// `links` empty: no file but the program's object to link, and `dynamic`
// empty: no library asked for dynamically. A build that succeeds ends with
// its report (build_report.h) on stdout, unless `quiet`: after everything
// the #runs printed, every workspace's included, and, for a build program,
// with the whole build's time last (the all line), from here to its end.
static int build(Arena *a, String path, String output, bool bounds_checks, bool optimize, bool quiet,
                 Array<String> links, Array<String> dynamic) {
    s64 start = os_nanoseconds();
    Compilation c = {};
    c.arena = a;
    Array<Report_Block> report = {};
    int status = build_steps(&c, path, output, bounds_checks, optimize, links, dynamic, &report);
    if (status == 0 && !quiet) {
        String text = build_report_text(a, report, os_nanoseconds() - start);
        fwrite(text.data, 1, (size_t)text.count, stdout);
        fflush(stdout);
    }
    array_free(&report);
    compilation_free(&c);
    return status;
}

// Whether the source file's name, as given to rig build or rig check, ends
// in .rig; when it doesn't, says so. Both commands refuse such a name (exit
// 1, as for any other error rig names): a Rig program's files are .rig
// files, and another file given by mistake (hello.out for hello.rig) would
// otherwise get a page of syntax errors, or with build, a program named
// after it.
static bool source_named_rig(String path) {
    if (is_rig_file(path)) return true;
    fprintf(stderr, "rig: error: '" STR_FMT "' isn't a .rig file\n", STR_ARG(path));
    return false;
}

// Whether each --link file can be read, as rig build and rig test ask before
// the program is read; says the first that can't.
static bool links_readable(Arena *a, Array<String> links) {
    for (s64 i = 0; i < links.count; i++) {
        if (!os_file_readable(links[i])) {
            fprintf(stderr, "rig: error: cannot read '" STR_FMT "': " STR_FMT "\n", STR_ARG(links[i]),
                    STR_ARG(os_error_message(a)));
            return false;
        }
    }
    return true;
}

// rig build's command line: the words after "build", [FILE.rig] [-o OUTPUT]
// [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... [--dynamic
// NAME]..., in any order; --quiet leaves out the report (build), and a build
// program may be given it, as it isn't a build option. Each --link names an
// object file or a static library to link into the program after its own
// object, in the order given (emit_and_link; spec 10.1, 10.6), any number of
// times, the same file twice included, as the linker takes it. Each
// --dynamic names a library, or `all`, to link dynamically (choose_linking),
// any number of times, the same word twice included: whether the program has
// such a library is known only once it has checked. Returns the exit code;
// 2 with the usage for a malformed line (two files, -o, --link or
// --dynamic with no name or an empty one, -o twice, --no-bounds-checks
// twice, --optimize twice, --quiet twice, or rig check's --stdin-for
// anywhere, -o's, --link's and --dynamic's names included: a build is of the
// files on disk, and the word is a mistake for rig check, not a file's
// name). With no file, it builds build.rig in the current directory, the
// build program's usual name (spec 7.9), and says when there's none (exit
// 1). A source not ending in .rig is refused (source_named_rig), and so is
// an output ending in .rig: it's a mistake for the source's name, and the
// linker would overwrite the source with the program. So is an output that
// names a directory, its last name none, "." or "..", or on Windows only
// dots and spaces, a dot among them (path_names_directory: out/, out\ and
// out/... on Windows, .): it names no file to write the program to, and
// isn't taken for "into that directory". Then each --link file must be one
// rig can read (exit 1 at the first that isn't, said as a main file that
// can't be read is), before the program is read: a mistyped name is said at
// once, not after the program has been compiled for nothing.
int command_build(Arena *a, Array<String> words, void (*print_usage)()) {
    for (s64 i = 0; i < words.count; i++) {
        if (string_eq(words[i], str("--stdin-for"))) {
            print_usage();
            return 2;
        }
    }
    String path = {}, output = {};
    bool have_path = false, have_output = false, bounds_checks = true, optimize = false, quiet = false;
    // The --link files and the --dynamic names, in the arena, which
    // outlives the build: views, never grown or freed, of room for as many
    // as there are --link and --dynamic words.
    s64 link_words = 0, dynamic_words = 0;
    for (s64 i = 0; i < words.count; i++) {
        if (string_eq(words[i], str("--link"))) link_words++;
        if (string_eq(words[i], str("--dynamic"))) dynamic_words++;
    }
    Array<String> links = {arena_new_array<String>(a, link_words ? link_words : 1), 0, link_words};
    Array<String> dynamic = {arena_new_array<String>(a, dynamic_words ? dynamic_words : 1), 0, dynamic_words};
    for (s64 i = 0; i < words.count; i++) {
        if (string_eq(words[i], str("--link")) || string_eq(words[i], str("--dynamic"))) {
            if (i + 1 >= words.count || words[i + 1].count == 0) {
                print_usage();
                return 2;
            }
            Array<String> *list = string_eq(words[i], str("--link")) ? &links : &dynamic;
            list->data[list->count++] = words[++i];
        } else if (string_eq(words[i], str("--no-bounds-checks"))) {
            if (!bounds_checks) {
                print_usage();
                return 2;
            }
            bounds_checks = false;
        } else if (string_eq(words[i], str("--optimize"))) {
            if (optimize) {
                print_usage();
                return 2;
            }
            optimize = true;
        } else if (string_eq(words[i], str("--quiet"))) {
            if (quiet) {
                print_usage();
                return 2;
            }
            quiet = true;
        } else if (string_eq(words[i], str("-o"))) {
            if (i + 1 >= words.count || have_output || words[i + 1].count == 0) {
                print_usage();
                return 2;
            }
            output = words[++i];
            have_output = true;
        } else if (!have_path) {
            path = words[i];
            have_path = true;
        } else {
            print_usage();
            return 2;
        }
    }
    if (!have_path) {
        if (!os_file_exists(str("build.rig"))) {
            fprintf(stderr, "rig: error: no file given and no build.rig in the current directory\n");
            return 1;
        }
        path = str("build.rig");
    }
    if (!source_named_rig(path)) return 1;
    if (is_rig_file(output)) {
        fprintf(stderr, "rig: error: the output '" STR_FMT "' ends in .rig; is it the source file?\n", STR_ARG(output));
        return 1;
    }
    if (have_output && path_names_directory(output, HOST_IS_WINDOWS)) {
        fprintf(stderr, "rig: error: the output '" STR_FMT "' names a directory, not a file\n", STR_ARG(output));
        return 1;
    }
    // Opened, not read: the linker reads it. os_file_readable says why a
    // file can't be read as os_read_file does, a directory's included, as
    // for the main file.
    if (!links_readable(a, links)) return 1;
    return build(a, path, output, bounds_checks, optimize, quiet, links, dynamic);
}

// rig check's command line: the words after "check", FILE.rig [--stdin |
// --stdin-for FILE.rig], in any order. Returns the exit code: 1 if the
// program has errors (printed as rig build prints them), can't be read,
// doesn't load the --stdin-for file or loads it only in an #if branch not
// taken, or a file isn't named .rig (as rig build refuses it,
// source_named_rig: the main file's name first, then the --stdin-for
// one's), else 0; 2 for a malformed line (no file, two files, --stdin
// twice, --stdin-for with no name or an empty one, twice, or with --stdin,
// or -o: check writes nothing, so there is no output to name, nor
// --no-bounds-checks or --optimize: it is the program's, which is never
// lowered, not a #run's code's, nor --quiet: check prints no report to leave
// out, nor --link or --dynamic: check links nothing), with the usage. The
// word after --stdin-for is its file whatever it is, as -o's is its output:
// in --stdin-for --stdin, the file is named --stdin, which isn't a .rig
// file.
//
// It runs rig build's first steps, loading and checking (Compilation), and
// stops: the program isn't lowered, LLVM and the linker aren't involved,
// and rig check itself writes no file or .build directory. The expression
// #runs do run, in the compile-time world (spec 7.8), though the top-level
// ones never do (they are checked, and what they reach, but not run). A
// build program (spec 7.9) needs no main, and its expression #runs may make
// workspaces, but none is built, and the errors about them, which come
// after the top-level #runs, are rig build's alone. An expression #run's code
// may print, take any time, or do whatever C lets it, which is why the
// editor limits a check's time. Else it is quick to run on every
// keystroke, which is what an editor does with it:
// - --stdin reads the source from standard input, so the editor can send
//   what's on screen, saved or not, and FILE.rig is then the name the
//   diagnostics give it and the file whose directory its #loads are found
//   from (it needn't exist);
// - --stdin-for FILE.rig checks the program whose main file is the first
//   FILE.rig, as on disk but for the --stdin-for file, whose text is read
//   from standard input instead, wherever the program #loads it, however
//   its #load names it (load.h). That's what the editor sends for a file
//   the program loads: checked alone, it would be missing main and the
//   names the other files declare. It needn't exist either, and the
//   diagnostics name it as its #load does. A file the program loads only
//   in an #if branch not taken on this system isn't part of it here, and
//   isn't checked: rig says so alone, in words of its own, as it does for
//   a file the program doesn't load, and the editor then shows nothing
//   for the file (spec 4.9; compilation_load). When it is the main file
//   (load_same_file, asked before anything is read, since the main file
//   needn't exist then either), this is --stdin.
int command_check(Arena *a, Array<String> words, void (*print_usage)()) {
    String path = {}, stdin_for = {};
    bool have_path = false, from_stdin = false, have_stdin_for = false;
    for (s64 i = 0; i < words.count; i++) {
        if (string_eq(words[i], str("--stdin-for"))) {
            if (i + 1 >= words.count || have_stdin_for || from_stdin || words[i + 1].count == 0) {
                print_usage();
                return 2;
            }
            stdin_for = words[++i];
            have_stdin_for = true;
        } else if (string_eq(words[i], str("--stdin")) && !from_stdin && !have_stdin_for) {
            from_stdin = true;
        } else if (string_eq(words[i], str("--stdin")) || string_eq(words[i], str("-o")) ||
                   string_eq(words[i], str("--no-bounds-checks")) || string_eq(words[i], str("--optimize")) ||
                   string_eq(words[i], str("--quiet")) || string_eq(words[i], str("--link")) ||
                   string_eq(words[i], str("--dynamic")) || have_path) {
            print_usage();
            return 2;
        } else {
            path = words[i];
            have_path = true;
        }
    }
    if (!have_path) {
        print_usage();
        return 2;
    }
    if (!source_named_rig(path)) return 1;
    if (have_stdin_for && !source_named_rig(stdin_for)) return 1;
    if (have_stdin_for && load_same_file(path, stdin_for)) {
        from_stdin = true;
        stdin_for = {};
    }
    // The loader's errors are printed with the checker's, unless the
    // program couldn't be loaded, which compilation_load said alone.
    Compilation c = {};
    c.arena = a;
    bool ok = compilation_load(&c, path, from_stdin, stdin_for);
    if (ok) {
        ok = compilation_check(&c);
        compilation_print(&c);
    }
    compilation_free(&c);
    return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------
// rig test (spec 10.1, 7.14): the tests of a program or a module, built into
// a program of their own, run, and its status given.

// What rig test is asked to test: a main file on disk (`path`), or a
// module, whose main file `path` isn't on disk but holds `text`, an import
// of the module.
struct Test_Target {
    String path;         // the main file's, as given; a module's, PROJECT/rig-test-NAME.rig
    String text;         // a module's main file's
    bool is_module;
    String module_name;  // NAME
    String module_file;  // the module.rig given, as given
    Project project;     // a module's, which loads the program too
};

// The module the directory `dir` names, tested as the program `#import
// "NAME";` (spec 10.1), in *target. NAME is the lock's `module` line when
// `dir` is the project's own module's, else the directory's own name; the
// project is the one around dir's module.rig (project_find), so its own
// #imports find what they would. False when dir has no module.rig, or is a
// project root whose lock names no module (said, "rig: error: ...").
// rig lsp-check makes a module's program with it too (lsp_check.cpp).
static bool test_target_of_module(Arena *a, String given, String dir, Test_Target *target) {
    String file = path_join(a, dir, str("module.rig"));
    if (!os_is_file(file)) {
        fprintf(stderr, "rig: error: '" STR_FMT "' has no module.rig\n", STR_ARG(given));
        return false;
    }
    String why = {};
    if (!project_find(a, file, &target->project, &why)) {
        fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(why));
        return false;
    }
    String name = {};
    if (!target->project.lock_path.count) {
        // No rig.lock on the way: the directory's own name is the module's,
        // and a directory in a `modules` directory (rig's own, say) is found
        // from the project around that, as an import of it would find it.
        String full = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
        while (full.count > 1 && (full.data[full.count - 1] == '/' || full.data[full.count - 1] == '\\')) full.count--;
        name = path_last_name(full, HOST_IS_WINDOWS);
        String parent = path_directory(full, HOST_IS_WINDOWS);
        while (parent.count > 1 && (parent.data[parent.count - 1] == '/' || parent.data[parent.count - 1] == '\\')) {
            parent.count--;
        }
        if (parent.count && string_eq(path_last_name(parent, HOST_IS_WINDOWS), str("modules"))) {
            String root = path_directory(parent, HOST_IS_WINDOWS);
            while (root.count > 1 && (root.data[root.count - 1] == '/' || root.data[root.count - 1] == '\\')) root.count--;
            if (root.count) target->project.directory = root;
        }
    } else if (load_same_file(file, path_join(a, target->project.directory, str("module.rig")))) {
        if (!target->project.own_module.count) {
            fprintf(stderr, "rig: error: " STR_FMT "'s rig.lock names no module: add a 'module NAME' line to test it\n",
                    STR_ARG(given));
            return false;
        }
        name = target->project.own_module;
    } else {
        String full = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
        while (full.count > 1 && (full.data[full.count - 1] == '/' || full.data[full.count - 1] == '\\')) full.count--;
        name = path_last_name(full, HOST_IS_WINDOWS);
    }
    target->is_module = true;
    target->module_name = name;
    target->module_file = file;
    target->path = path_join(a, target->project.directory, string_printf(a, "rig-test-" STR_FMT ".rig", STR_ARG(name)));
    target->text = string_printf(a, "#import \"" STR_FMT "\";\n", STR_ARG(name));
    return true;
}

// Whether the module that `#import "NAME";` found in c's program is the
// module.rig `target` was given, by the loader's rules (load_same_file): a
// name finds one module (spec 2.14), so a directory that another place
// shadows, or a vendored copy, isn't what the name tests. Said when it isn't
// ("rig: error: ..."), with where the name's module is. rig lsp-check
// asks it of a module's program too (lsp_check.cpp).
static bool test_module_is_given(Compilation *c, const Test_Target *target, String given, s32 *scope) {
    Ast_File *tree = c->tree;
    for (s64 i = 1; i < tree->scopes.count; i++) {
        const Ast_Scope *s = &tree->scopes[i];
        if (!string_eq(s->name, target->module_name) || s->module_file < 0) continue;
        String found = c->d.files[s->module_file].path;
        if (load_same_file(found, target->module_file)) {
            if (s->library) {
                fprintf(stderr, "rig: error: '" STR_FMT "' is the library '" STR_FMT "' (rig.lock): rig test tests the project's own modules\n",
                        STR_ARG(given), STR_ARG(target->module_name));
                return false;
            }
            *scope = (s32)i;
            return true;
        }
        fprintf(stderr, "rig: error: '" STR_FMT "' isn't the module '" STR_FMT "' this project finds; that is '" STR_FMT "'\n",
                STR_ARG(given), STR_ARG(target->module_name), STR_ARG(path_directory(found, HOST_IS_WINDOWS)));
        return false;
    }
    return true;  // not found: the loader's error is the one to say
}

// rig test's steps on c, in order, for `target`, its tests filtered by
// `filter` (when given): the program is loaded as rig build loads it, a
// build program refused, the tests collected (test_collect), and, when
// there are any, the made main added (test_add_main); the program checked,
// and, with tests, built to .build/NAME-test (NAME the main file's, or the
// module's), and run in the current directory with the filter as its only
// argument; its status is rig test's (0, 1, 101). It writes to rig's own
// stdout and stderr as it goes (os_run_attached). A load error stops it as
// rig build's does, and so does a program with errors (1), tests or not.
// No tests: said once it has checked, nothing is built, status 0. A
// Testing that test_add_main couldn't use leaves the checker's error, or,
// if it finds none, status 1. A file it would write over one it mustn't,
// its object over a --link file, say, stops it before its top-level #runs
// run (program_clash), status 1.
static int test_steps(Compilation *c, const Test_Target *target, String given, String filter, bool have_filter,
                      bool bounds_checks, bool optimize, Array<String> links, Array<String> dynamic) {
    Arena *a = c->arena;
    if (target->is_module) c->given_project = &target->project;
    if (!compilation_load(c, target->path, false, {}, {}, target->is_module ? &target->text : nullptr)) return 1;
    s32 only_scope = -1;  // a module's: its tests alone
    if (target->is_module && !test_module_is_given(c, target, given, &only_scope)) return 1;
    // A build program (spec 7.9) builds other programs and is none itself:
    // made into a test program, its #runs couldn't make its workspaces, and
    // nothing would build them. Asked before the made main is added, which
    // would make it an ordinary program (ast_is_build_program); not when
    // the loader found errors, which may be why it has no main, and which
    // the check below says instead.
    if (!target->is_module && !c->d.error_count && ast_is_build_program(c->tree)) {
        fprintf(stderr, "rig: error: '" STR_FMT "' is a build program; rig test tests programs and modules\n",
                STR_ARG(given));
        return 1;
    }
    Array<Test_Entry> tests = test_collect(c->tree, &c->project, &c->d, a, only_scope);
    bool any = tests.count > 0;
    // The checker asks rig test's program for no main, made or not (spec
    // 7.4). With no tests it is checked as rig build checks it, its own main
    // where it starts, so that a program with errors is said to have them
    // (1), not to have no tests.
    c->tree->test_program = true;
    bool made = any && test_add_main(c->tree, tests, &c->d, a);
    array_free(&tests);
    if (!compilation_check(c)) {
        compilation_print(c);
        return 1;
    }
    if (!any) {
        if (target->is_module) {
            printf("rig test: no tests in module " STR_FMT "\n", STR_ARG(target->module_name));
        } else {
            printf("rig test: no tests in " STR_FMT "'s program\n", STR_ARG(target->path));
        }
        fflush(stdout);
        return 0;
    }
    if (!made) return 1;
    String name = target->is_module ? target->module_name : program_name(target->path);
    String test_name = string_printf(a, STR_FMT "-test", STR_ARG(name));
    String executable = executable_path(a, {}, string_printf(a, ".build/" STR_FMT, STR_ARG(test_name)), target_host());
    Array<Link_Library> libraries = {};
    if (!compilation_choose_linking(c, {dynamic, false, {}}, &libraries)) return 1;
    // Its files against those it links and each other, as rig build's: a
    // --link file in .build, the object's name, say.
    if (program_clash(a, executable, object_path(a, test_name), libraries, links)) {
        array_free(&libraries);
        return 1;
    }
    if (!compilation_run(c)) {
        compilation_print(c);
        array_free(&libraries);
        return 1;
    }
    compilation_end_runs(c);
    int status = build_executable(c, test_name, executable, bounds_checks, optimize, links, libraries);
    array_free(&libraries);
    if (status != 0) return status;

    Array<String> argv = {};
    array_add(&argv, os_absolute_path(a, executable));
    if (have_filter) array_add(&argv, filter);
    // Attached to rig's own stdout and stderr, so each test's name is seen
    // as it's written: the one a hang or a crash stops at (spec 10.1).
    s32 exit_code = 0;
    bool started = os_run_attached(a, argv, &exit_code);
    array_free(&argv);
    if (!started) {
        fprintf(stderr, "rig: error: cannot run '" STR_FMT "': " STR_FMT "\n", STR_ARG(executable),
                STR_ARG(os_error_message(a)));
        return 1;
    }
    return exit_code;
}

// rig test's command line: the words after "test", TARGET [FILTER]
// [--no-bounds-checks] [--optimize] [--link FILE]... [--dynamic NAME]..., as
// rig build takes the last four. TARGET is a .rig file, a program's main
// file, or a directory with a module.rig, or such a module.rig: that module,
// tested through an import of it (test_target_of_module). The filter is any
// other word not starting with '-', once, and goes to the test program as it
// is. Returns the exit code; 2 with the usage for a malformed line (no
// target, a second filter, --no-bounds-checks or --optimize twice, --link or
// --dynamic with no name or an empty one, or any other word starting with
// '-', --stdin-for or --verbose say, which no target or filter does), and 2
// with a message of its own for -o and --quiet, which a test has no use for:
// the program is written to .build, and rig test prints no report. Then each
// --link file must be readable (exit 1). A target that is neither a .rig
// file nor a directory is refused (1). The rest is test_steps.
int command_test(Arena *a, Array<String> words, void (*print_usage)()) {
    String target_word = {}, filter = {};
    bool have_target = false, have_filter = false, bounds_checks = true, optimize = false;
    Array<String> links = {}, dynamic = {};
    int status = 0;
    for (s64 i = 0; i < words.count && !status; i++) {
        String word = words[i];
        if (string_eq(word, str("-o")) || string_eq(word, str("--quiet"))) {
            fprintf(stderr, "rig: error: rig test takes no " STR_FMT "\n", STR_ARG(word));
            status = 2;
        } else if (string_eq(word, str("--link")) || string_eq(word, str("--dynamic"))) {
            if (i + 1 >= words.count || words[i + 1].count == 0) {
                print_usage();
                status = 2;
            } else {
                array_add(string_eq(word, str("--link")) ? &links : &dynamic, words[++i]);
            }
        } else if (string_eq(word, str("--no-bounds-checks")) && bounds_checks) {
            bounds_checks = false;
        } else if (string_eq(word, str("--optimize")) && !optimize) {
            optimize = true;
        } else if (word.count && word.data[0] == '-') {
            // --no-bounds-checks or --optimize twice, or a word that is no
            // option of rig test's, rig check's --stdin-for, say, or a
            // misspelt one: never a target or a filter, which would only
            // hide the mistake.
            print_usage();
            status = 2;
        } else if (!have_target) {
            target_word = word;
            have_target = true;
        } else if (!have_filter) {
            filter = word;
            have_filter = true;
        } else {
            print_usage();
            status = 2;
        }
    }
    if (!status && !have_target) {
        print_usage();
        status = 2;
    }
    if (!status && !links_readable(a, links)) status = 1;
    Test_Target target = {};
    if (!status) {
        String name = path_last_name(target_word, HOST_IS_WINDOWS);
        if (is_rig_file(target_word) && !string_eq(name, str("module.rig"))) {
            target.path = target_word;
        } else if (string_eq(name, str("module.rig"))) {
            String dir = path_directory(target_word, HOST_IS_WINDOWS);
            if (!test_target_of_module(a, target_word, dir.count ? dir : str("."), &target)) status = 1;
        } else if (os_file_kind(target_word) == FILE_KIND_DIRECTORY) {
            if (!test_target_of_module(a, target_word, target_word, &target)) status = 1;
        } else {
            fprintf(stderr, "rig: error: '" STR_FMT "' isn't a .rig file or a directory\n", STR_ARG(target_word));
            status = 1;
        }
    }
    if (!status) {
        Compilation c = {};
        c.arena = a;
        status = test_steps(&c, &target, target_word, filter, have_filter, bounds_checks, optimize, links, dynamic);
        compilation_free(&c);
    }
    array_free(&links);
    array_free(&dynamic);
    return status;
}
