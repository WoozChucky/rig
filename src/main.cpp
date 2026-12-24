// main.cpp: the rig command and its subcommands.

#include "bindings.h"
#include "lsp.h"
#include "lsp_check.h"
#include "package.h"
#include "version.h"

static void print_usage() {
    fprintf(stderr,
            "usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... "
            "[--dynamic NAME]...\n"
            "       rig test FILE.rig|DIR [FILTER] [--no-bounds-checks] [--optimize] [--link FILE]... "
            "[--dynamic NAME]...\n"
            "       rig check FILE.rig [--stdin | --stdin-for FILE.rig]\n"
            "       rig lsp [--stdio]\n"
            "       rig get [--gitea] URL@TAG [as NAME]\n"
            "       rig fetch [--verify]\n"
            "       rig remove NAME\n"
            "       rig vendor\n"
            "       rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]\n"
            "       rig version [--verbose]\n");
}

// rig version [--verbose]: which Rig this is, from the stamp the build
// scripts gave the build (version.h): its version, the commit it was built
// from and the LLVM linked into it, on one line; with --verbose, each part
// on a line of its own as well, with the target and the kind of build.
// Anything else after "version" is a malformed command line: 2, with the
// usage.
static int command_version(Arena *a, Array<String> words) {
    bool verbose = words.count == 1 && string_eq(words[0], str("--verbose"));
    if (words.count > 0 && !verbose) {
        print_usage();
        return 2;
    }
    Build_Stamp stamp = build_stamp();
    String llvm = llvm_version(a);
    if (verbose) {
        String text = version_verbose(a, stamp, llvm, target_triple(target_host()));
        printf(STR_FMT, STR_ARG(text));
    } else {
        printf(STR_FMT "\n", STR_ARG(version_line(a, stamp, llvm)));
    }
    return 0;
}

// What main's thread hands the thread the compiler works on, and back.
struct Command {
    Array<String> args;  // the arguments, argv[0] included
    int status;          // the exit status
};

// Runs the subcommand the arguments name, on the compiler's stack
// (RIG_STACK_SIZE, os_run_on_stack).
static void run_command(void *data) {
    Command *command = (Command *)data;
    Array<String> args = command->args;
    Arena a = arena_make();
    int status = 2;
    if (args.count >= 2 && string_eq(args[1], str("version"))) {
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_version(&a, words);
    } else if (args.count >= 2 && string_eq(args[1], str("build"))) {
        // A view of args, not an array of its own: never grown or freed.
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_build(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("test"))) {
        // rig test: the tests of a program or a module, built and run
        // (driver.cpp).
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_test(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("check"))) {
        // rig check: rig build without the build, only the diagnostics
        // (driver.cpp).
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_check(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("lsp"))) {
        // rig lsp: the language server, over stdin and stdout (lsp.cpp).
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_lsp(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("lsp-check"))) {
        // rig lsp-check: rig lsp's child, which checks a program for it
        // and writes the program's index (lsp_check.cpp). Not in the
        // usage: it's no command for people (spec 10.1).
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_lsp_check(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("get"))) {
        // rig get: a library into the project's rig.lock, and its tree
        // into the cache (package.cpp).
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_get(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("fetch"))) {
        // rig fetch: the project's libraries into the cache (package.cpp).
        // It and rig get are the only commands that fetch anything.
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_fetch(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("remove"))) {
        // rig remove: a direct dependency out of the project's rig.lock,
        // with the lines nothing needs then (package.cpp). It reads the
        // cache alone, and fetches nothing.
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_remove(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("vendor"))) {
        // rig vendor: copies of the project's libraries, from the cache,
        // into its modules directory (package.cpp). It fetches nothing.
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_vendor(&a, words, print_usage);
    } else if (args.count >= 2 && string_eq(args[1], str("bindings"))) {
        // rig bindings: a C header's declarations as Rig, read through
        // libclang (bindings.cpp). The only command that loads libclang,
        // from beside rig: every other one works without it.
        Array<String> words = {args.data + 2, args.count - 2, args.count - 2};
        status = command_bindings(&a, words, print_usage);
    } else {
        print_usage();
    }
    arena_free(&a);
    command->status = status;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    // Rig writes UTF-8 (source lines in diagnostics, paths); the console
    // shows it as such instead of in its own code page. The code page is
    // the console's, not rig's: it's put back when main returns, or every
    // program run after rig in that window would get UTF-8 too. (Running
    // out of memory, a #run's exit and os_end_with end rig without coming
    // back here; that's rare enough.)
    UINT console_code_page = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
#endif
    Arena a = arena_make();
    Command command = {os_arguments(&a, argc, argv), 2};
    // The compiler recurses a level at a time (MAX_DEPTH, ast.h): it works
    // on a stack of RIG_STACK_SIZE, the same on every system, not on the
    // main thread's, 1 MB on Windows.
    if (!os_run_on_stack(RIG_STACK_SIZE, run_command, &command)) {
        fprintf(stderr, "rig: can't start the compiler's thread: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
        command.status = 1;
    }
    int status = command.status;
    array_free(&command.args);
    arena_free(&a);
#ifdef _WIN32
    if (console_code_page) SetConsoleOutputCP(console_code_page);  // 0: no console
#endif
    os_end_if_c_was_left(status);
    return status;
}
