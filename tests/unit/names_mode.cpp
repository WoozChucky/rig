// names_mode.cpp: bin/unit-tests --names FILE.rig [--dump], a program
// checked as an editor checks it, then the index of what every name
// written in it means (src/names.h) built and its invariants checked
// (issue #309). It lives in bin/unit-tests, beside --interpret, for the
// same reason: the runner has no compiler in it, and rig gets no command
// or flag for it.
//
// It loads and checks FILE as rig check does (driver.cpp's Compilation, in
// the same unity build), but in editor mode (Ast_File.editor), and prints
// the diagnostics as rig check prints them, on stderr: bin/run-tests holds
// it to exactly what it holds rig check to, on every program of tests/run
// and tests/errors, so the editor's check says what rig check says. A
// FILE not named .rig (source_named_rig), or a program that can't be loaded
// (FILE not read, Preload not found or not read, a project's rig.lock not
// right), is said as rig check says it, "rig: error: ...", and isn't
// indexed. Then it builds the index (names_build) and checks its
// invariants (names_check): a broken one is "unit-tests: names: PATH:L:C:
// WHAT" on stderr, and exit status 3. With --dump it writes the main
// file's names (names_dump) to stdout, which bin/run-tests holds to
// tests/names/NAME.names. It exits with 1 when the program has errors, or
// couldn't be loaded or was refused, as rig check does, and 0 otherwise; 2
// for a malformed line, with the usage.
//
// stdout and stderr are binary, so a dump has '\n' line endings on Windows
// too. The whole of it runs on the compiler's stack (main's
// os_run_on_stack), as rig check's checking does.

// The usage, on stderr, and exit status 2: a malformed command line.
static void names_mode_usage(Names_Mode *mode) {
    fprintf(stderr, "usage: unit-tests --names FILE.rig [--dump]\n");
    mode->status = 2;
}

static void names_mode(void *data) {
    Names_Mode *mode = (Names_Mode *)data;
    // The words after --names: FILE.rig and --dump, in any order, each
    // once; in UTF-8, as rig reads its own (main.cpp).
    Arena a = arena_make();
    Array<String> args = os_arguments(&a, mode->argc, mode->argv);
    String path = {};
    bool have_path = false, dump = false, malformed = false;
    for (s64 i = 2; i < args.count && !malformed; i++) {
        String word = args[i];
        bool is_option = word.count >= 2 && word.data[0] == '-' && word.data[1] == '-';
        if (string_eq(word, str("--dump")) && !dump) {
            dump = true;
        } else if (!is_option && !have_path) {
            path = word;
            have_path = true;
        } else {
            malformed = true;
        }
    }
    array_free(&args);  // the list, not the words: they're the arena's
    if (malformed || !have_path) {
        names_mode_usage(mode);
        arena_free(&a);
        return;
    }

    // rig check's steps (command_check), with the tree in editor mode from
    // the start (Compilation.editor), so the top-level #ifs' decider checks
    // in it too: a FILE not named .rig refused first.
    Compilation c = {};
    c.arena = &a;
    c.editor = true;
    if (!source_named_rig(path) || !compilation_load(&c, path, false, {})) {
        compilation_free(&c);
        arena_free(&a);
        mode->status = 1;
        return;
    }
    bool ok = compilation_check(&c);
    compilation_print(&c);

    Names n = {};
    names_build(&n, c.tree, &c.d);
    String why = {};
    if (!names_check(&n, c.tree, &why)) {
        fprintf(stderr, "unit-tests: names: " STR_FMT "\n", STR_ARG(why));
        mode->status = 3;
    } else {
        if (dump) {
            String names = names_dump(&a, &n, 0);
            fwrite(names.data, 1, (size_t)names.count, stdout);
            fflush(stdout);
        }
        mode->status = ok ? 0 : 1;
    }
    names_free(&n);
    check_kept_free(c.tree);
    compilation_free(&c);
    arena_free(&a);
}
