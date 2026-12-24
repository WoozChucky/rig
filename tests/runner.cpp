// runner.cpp: bin/run-tests, the end-to-end tests. Run from the repository's
// root: bin/run-tests [-j N | --jobs N] [--only TEXT]... [RIG], RIG being
// bin/rig by default, N how many tests may run at once (below), as many as
// the machine has processors by default. With --only, only the tests whose
// names, as their PASS or FAIL lines show them, contain one of the TEXTs
// run, case and all (on Windows a '\' matches a '/'), with the earlier
// tests they need; the summary then ends with "(--only TEXT; N not run)",
// and a TEXT that matches no test is refused before any test runs.
//
// tests/run/NAME.rig is built with `RIG build tests/run/NAME.rig -o
// .build/tests/NAME`, followed by the words of NAME.flags when there is one
// (`--no-bounds-checks`; words separated by spaces, tabs or line breaks,
// on any number of lines: add_flags), then --quiet, and run, with the
// lines of NAME.args after its path when there is one (its command-line
// arguments, spec 7.4: one a line, as UTF-8 text, an empty line an empty
// argument, so none holds a line break: add_args), and the bytes of
// NAME.in on its standard input when there is one, the null device when
// there isn't (run_program); its stdout must equal
// NAME.out, its exit code the number in NAME.exit (0 when there's none),
// and its stderr NAME.err (a runtime error's message, say), or be empty
// when there's no NAME.err. What rig build itself prints to stdout, what
// the program's top-level #runs print while compiling (spec 7.8), must
// equal NAME.build.out, or be empty when there's none: --quiet leaves out
// the report of its phases' times (spec 10.1), which differ from one run
// to the next, so a .build.out holds none. A program prints while
// compiling only from its top-level #runs: rig check runs its expression
// #runs too, and must print nothing (add_check_tests); it reads no NAME.args,
// as no program runs.
// A program with C of its own has a NAME.c, which the runner builds with
// the pinned clang (in $RIG_LLVM_DIR/bin, or else deps/llvm-windows/bin or
// deps/llvm-linux/bin) into .build/tests/NAME_c.obj or .o (a project
// test's into its own directory under .build/tests/projects), given to rig
// build after the flags as `--link .build/tests/NAME_c.obj`; a build that
// fails fails the test, with clang's or the linker's output (build_test_c).
// On Windows the program's newlines are normalised first, since C's
// text-mode streams write \r\n for each \n: every \r\n in its stdout and
// stderr becomes \n (normalise_newlines). The rest is compared byte for
// byte. .out and .err aren't normalised; .gitattributes keeps them LF.
// Before any test the runner makes .build/tests, where the tests write
// what they make. At its start the runner sets RIG_BASIC_TEST=set by
// bin/run-tests, RIG_BASIC_TEST_EMPTY to "", RIG_BASIC_TEST_UTF8 to
// 日本 café and RIG_BASIC_TEST_日本 to x in its own environment, which
// every program it runs inherits, compiled and interpreted, so
// tests/run/basic_environment reads a variable whose value it knows, one
// set to "", one whose value is outside ASCII and one whose name is (and
// passes only under the runner). It also empties .build/tests/cache and
// sets RIG_CACHE to it, absolute, so every program it runs uses that cache
// of libraries' trees (src/cache.h, spec 10.9), never the user's own; on
// Windows in UTF-16, as the variables outside ASCII are.
//
// Before any of those tests, though, come the test archives
// (pack_test_archives), reported as one test. Each directory
// tests/archives/LIB/TAG holds a library's files as its tag's archive holds
// them, and is packed, with tests/archive_writer.cpp, into
// .build/tests/archives/LIB/TAG.tar.gz, as git archive packs a tag: a pax
// global header whose comment is 40 zeros (a commit's id), a top directory
// LIB-TAG/, the directories, and the files, in their paths' byte order, gzip
// of stored blocks. The bytes of tests/archives are pinned by the checksums
// the tests expect (each computed with the sha256sum recipe of spec 10.9;
// .gitattributes keeps them LF), so a change there changes those. The runner
// makes a few archives of its own as well: greetings-tampered/v0.1.0.tar.gz,
// greetings v0.1.0 with "Howdy, " for "Hello, ", whose checksum isn't
// v0.1.0's; rig-my-lib/v1.0.0.tar.gz, rig-shout's files under a URL whose
// name, my-lib, isn't a module's, for rig get to refuse;
// json-badsum/v0.1.0.tar.gz, json v0.1.0 whose own lock has utf8's line at
// a checksum no archive has (NO_TREE), for rig get to refuse once it
// fetches utf8; json-unreachable/v0.1.0.tar.gz, json v0.1.0 whose own lock
// has utf8's line at v9.9.9, a tag utf8 has no archive of;
// bytes-badlock/v1.0.0.tar.gz, bytes v1.0.0 whose own lock has a third
// line named x-y, which isn't a module's name; and in bad/, TAG.tar.gz for
// each of the tar reader's refusals of an entry (src/archive.h) and a few
// of a whole archive's (a header's checksum, data cut short, no tar, a
// base-256 size, no gzip, a wrong CRC-32), each with the reason rig must
// give (pack_bad_archives), and no_module.tar.gz, a tree with no
// module.rig.
//
// After the compiled tests/run programs, every program of tests/run again,
// interpreted: `bin/unit-tests --interpret tests/run/NAME.rig`, with the
// words of NAME.flags after it, then, when there is a NAME.c, `--c-library`
// and the library built from it, .build/tests/NAME_c.dll or libNAME_c.so,
// linked by the linker beside RIG, and then, when there is a NAME.args, `--`
// and its lines, which interpret mode passes to main after the file's path,
// as the compiled program's are after its own (spec 10.8), and NAME.in on
// its standard input as the compiled program has it, runs it on the
// compiler's IR interpreter (tests/unit/interpret_mode.cpp; the runner has no
// compiler in it), which must give what the compiled program gives, held to
// the same NAME.out, NAME.exit and NAME.err (or nothing on stderr), its
// newlines normalised alike (interpreted_test).
// Interpret mode runs the top-level #runs too, before main, so its stdout
// is NAME.build.out followed by NAME.out. It is reported as `interpreted
// tests/run/NAME`. A program the interpreter can't run, one that hands C a
// Rig procedure (qsort_callback), has a NAME.interp.err instead: its
// stderr must be that, its exit code 101, and its stdout what it printed
// before it stopped, its NAME.build.out, then the first lines of NAME.out,
// whole, and one at least (its NAME.exit is the compiled run's).
// The interpreter is always bin/unit-tests's, whatever RIG is given.
//
// Then every program of tests/run and tests/errors checked by
// `bin/unit-tests --names tests/DIR/NAME.rig` (tests/unit/names_mode.cpp),
// which checks it as rig check does but in the editor's mode, then builds
// the index of what every name written in it means (src/names.h) and checks
// that index's invariants: its exit code and stderr must be exactly what
// the rig check tests below hold rig check's to (a NAME.check.err
// included), and its stdout empty (names_run_test, names_error_test),
// reported as `names tests/DIR/NAME`. And each tests/names/NAME.rig, not
// those in its subdirectories, which the programs load, with --dump: its
// stdout, the names written in the program and what each means, must be
// NAME.names, \n line endings and all, its stderr empty and its exit 0
// (add_names_dump_tests), reported as `names tests/names/NAME`; modules.rig
// once more with --dump before it, as `names tests/names/modules (--dump
// first)`. And --names's command line, malformed or
// naming a file it can't check (NAMES_LINE_CASES), reported as
// `names: CASE`.
//
// Then C of the runner's own, built as a NAME.c is: rig build of a program
// given three objects and two static libraries with --link, each linked,
// in the order given, an object's name starting with '-', '@' or '/'
// (link_order_test), twice, the libraries in either order; rig build of a
// program whose #run calls a --link file's function, which the interpreter
// can't find (link_not_at_compile_time_test); rig test of a program whose
// test calls a --link file's function (link_for_rig_test_test); on
// Windows, rig build of a program given C compiled hosted against the
// Windows SDK's headers, not as a NAME.c is (sdk_compile_command), which
// defines the functions of the printf family it calls and the options
// functions as COMDATs, as the runtime's are: it links though the program
// calls functions of the family the C doesn't define, and C and the
// program share one set of options, which the start-up sets
// (sdk_stdio_test), twice, the C as an object and inside a static library;
// on Windows too, rig build of a program given C compiled with clang-cl's
// defaults, /GS on, and assembly shaped as cl.exe /GS compiles C, with its
// frames' handlers (gs_program), run once for each scenario: its functions
// pass their stack cookie checks, an exception passing their frames too,
// and a smashed cookie, or a failed range check, ends the program at once,
// with 0xC0000409, nothing printed after it, and __fastfail given the
// check's own code, which the runner reads as the program's debugger
// (gs_run_test, fast_fail_code); and run twice, each run with a cookie of
// its own (gs_cookie_test); of one whose C's TLS callback puts the default
// back in the cookie before the start-up, which sets it again, each run
// to its own (gs_init_test); of one whose C brings its own cookie and
// check, and of one whose C brings its own load configuration, each
// linked beside the runtime's parts (gs_own_parts_test); of one without C,
// which has a load configuration and no TLS directory
// (plain_directories_test); and of one given C with a TLS callback and no
// thread-local variable, which the system calls once for the process's
// start, and once each for a thread's start and end (tls_callbacks_test).
// Then, on either system, bin/unit-tests --interpret of one whose #run
// calls a --c-library's C, compiled with the stack protector, that smashes
// its cookie, which ends the compiler, on Windows at once, with
// 0xC0000409, on Linux through glibc's abort, what the #run printed before
// kept (c_stack_cookie_test); of one given two --c-library libraries,
// searched after the C library, in the order given (c_libraries_test),
// twice too; and of one whose #run calls a --c-library's C that overflows
// its stack (c_stack_overflow_test).
// Then rig check, and bin/unit-tests --interpret, of a program with a type
// error whose #run calls a library that ends the process with its C
// runtime's exit: the diagnostics found so far are printed, after what the
// run and the library printed, and the status is the library's
// (library_exit_test); then both again with the library's exit called from
// its comparison function, which the #run gives to qsort.
//
// Then four fixed cases: rig build without -o from another directory
// (default_output_test), a runtime error's order after the program's
// output when stdout and stderr are one pipe (merged_output_test),
// Basic's print_error lines, and the standard error of a command run by
// run_command_with_output, in order with the program's output when stdout
// and stderr are one pipe too, compiled and interpreted
// (print_error_order_test), and a command run by run_command reading the
// program's standard input, compiled and interpreted
// (command_input_test). On Windows a fifth: run_command_with_output's
// shell, %COMSPEC%'s or cmd.exe when it is unset or empty (comspec_test);
// on Linux a fifth: run_command_with_output's whole output when a signal
// stops its read (interrupted_read_test).
//
// tests/errors/NAME.rig must fail to build: rig exits 1, its stderr equals
// NAME.err, its stdout is empty (none prints from a top-level #run), and it
// writes neither an object file nor a program. It's built without --quiet,
// as are the fixed cases below whose build fails, so an empty stdout also
// shows that a build that fails prints no report. A build program (spec 7.9)
// there is named build_*.rig, and built without -o, which rig refuses for
// one; it must not make tests/errors/.build either, where its workspaces'
// objects would go. In a .err, and in tests/build's expected.err (below),
// @NO_SUCH_FILE@ stands for the system's reason a file that isn't there, in
// a directory that is, can't be read, which differs between systems and
// languages (no_such_file_message asks the system).
//
// rig names a module's file (spec 2.14) by its absolute path, so in a .err,
// .interp.err, .check.err or tests/build's expected.err (below), @MODULES@
// stands for <RIG's directory>/../modules, the repository's modules/, and
// @BIN_MODULES@ for <RIG's directory>/modules, each absolute: the places rig
// looks for a module in. Before comparing, the runner puts the placeholders
// in place of the places in what was printed (bin/unit-tests's places for an
// interpreted run), and on Windows makes each '\' in the rest of such a path
// '/', so `@MODULES@/Basic/array.rig:27:23:` serves both hosts
// (with_module_placeholders). The tests assume the repository's layout, bin/
// beside modules/. @PROJECT@ likewise stands for the program's project
// directory (spec 10.1), absolute, where its own modules are, as rig names
// their files and a project's rig.lock: tests/run's, tests/errors' or a
// tests/projects/NAME's (below), as none of them has a rig.lock above it but
// tests/projects/NAME's own, or, for a tests/build case, its copy under
// .build/tests/build/NAME (build_directory_test), and for a tests/libraries
// case its copy under .build/tests/libraries/NAME (library_case_test); and
// @CACHE@ for the runner's cache (above), absolute, where a locked library's
// files are, named by their absolute paths; the longest of the four that
// matches is the one put in place.
//
// Only the NAME.rig files directly in tests/run, tests/errors, tests/debug
// (below) and tests/names (above) are programs: their subdirectories,
// load/, hold the files the programs #load, and modules/ the modules of
// their project, the directory itself, which they #import (spec 2.14),
// never named Basic, Preload or Compiler, which would take the place of
// rig's own for every program there; neither is built on its own.
//
// After tests/errors, tests/build: each subdirectory NAME holding a
// build.rig is a build program's case (spec 7.9), with the files of the
// programs its workspaces build, at any depth (build_directory_test). It's
// copied to .build/tests/build/NAME, emptied first, and `RIG build --quiet`
// runs there with no file, so rig builds the copy's build.rig and writes
// its programs and their .build there, never in tests/. rig's exit code
// must be the number in NAME/expected.exit (0 when there's none), its
// stdout NAME/expected.build.out (what the top-level #runs print while
// compiling, the build program's and then each workspace's, and no report:
// --quiet, as for tests/run), and its stderr NAME/expected.err, or the
// host's NAME/expected.windows.err, expected.linux.err or expected.macos.err
// (its placeholders as above), each empty when there's none.
// NAME/expected.programs names the executables rig must build, one a line,
// without the host's suffix (.exe on Windows): each is run in the copy, and
// must exit 0, write nothing to stderr, and print NAME/PROGRAM.out. Without
// expected.programs rig must build nothing, so make no .build in the copy.
// NAME/expected.absent names files, one a line, relative to the copy, that
// rig must not make, as named, with the host's executable suffix, or with
// its object file's (.obj or .o): a failed workspace's program and object.
// rig is never given -o there, and none of it is interpreted:
// bin/unit-tests --interpret refuses a build program.
//
// After tests/build, tests/test: each subdirectory NAME is a project, a
// case of rig test (spec 10.1), copied to .build/tests/test/NAME (emptied
// first), where `RIG test WORDS...` runs, WORDS the line in NAME/args split
// as a shell splits it (spaces, and double quotes holding a word with spaces
// in it; rig_test_case). Its exit code, stdout and stderr must be those of
// NAME/expected.exit (0 when there's none), expected.out and expected.err
// (empty when there's none; @MODULES@ and @PROJECT@ as in a .err, @PROJECT@
// being the copy). NAME/expected.built names executables rig test must have
// written in the copy's .build, one a line, without the host's suffix; a
// case without one must leave no .build in the copy. A case with no
// rig.lock of its own runs only when no directory above the copy has one
// (expect_no_lock_above), which rig would take for its project's. Each is
// reported as tests/test/NAME. Then rig test of a test that never ends,
// stopped once it runs, whose test program must end too
// (rig_test_stopped_test); on Windows one whose test program handles a
// Ctrl+Break sent to rig and to it (rig_test_break_test); and `rig test
// modules/Testing`, Testing's own tests (testing_own_tests_test); then
// each tests/network/NAME.rig, the Network module's tests, run as `rig test
// tests/network/NAME.rig` from the root: it passes when rig test exits with
// 0 and writes nothing to stderr, and is reported as tests/network/NAME. Its
// output isn't compared, since a test's skips differ from one system to the
// other (module_test). Then tests/encoding's, the Encoding module's,
// tests/dynamic's, the Dynamic module's, and tests/threads's, the Threads
// module's, the same way.
//
// After tests/test, tests/projects: each subdirectory NAME is a project,
// with its rig.lock, and the modules it needs, its own module.rig when the
// lock names one and those in NAME/modules (spec 10.1, 2.14); a test that
// shadows rig's own Basic lives there. NAME/tests/P.rig
// is a program as tests/run's are, its expectation files beside it, built
// to .build/tests/projects/NAME/P, then interpreted and checked as they are;
// NAME/errors/P.rig is a program with errors as tests/errors' are, built
// and checked as they are. @PROJECT@ in their expectations is NAME's
// absolute path. Each is reported as tests/projects/NAME/tests/P (or
// errors/P), with "interpreted " or "rig check " before it
// (add_project_tests). A NAME/tests/P.rig with a debugger script, P.gdb,
// P.lldb and P.cdb, each with its .expect, is also run under the host's debugger once
// it's built, as a tests/debug program is (below), reported as
// tests/projects/NAME/tests/P under gdb (or lldb, or cdb), and skipped as those are
// without the debugger; @CACHE@ in its expectations stands for the
// runner's cache, as @ROOT@ does for the repository's root, so a locked
// library's frame names its file there (add_project_debug_tests). A project
// with a NAME/fetch.out is fetched before its programs run: `RIG fetch`
// runs in NAME, and must exit 0, say nothing on stderr, and print
// NAME/fetch.out, reported as tests/projects/NAME: rig fetch
// (project_fetch_test). Its lock names the test archives by a
// relative file:// URL, file://../../../.build/tests/archives/LIB, so it
// works from the repository's layout alone; @CACHE@ stands for the
// runner's cache, where its libraries' files are. Every project shares
// that cache, so a library is fetched by the first project that names it,
// and a second one's fetch.out wouldn't list it. A project without a
// fetch.out isn't fetched: modules_before_lock's lock names a tree no
// archive holds, on purpose. fetched_from_github has no fetch.out, tests/
// or errors/, so nothing here builds it: its programs need the network,
// and only the network cases (below) build them.
//
// After tests/projects, tests/libraries: each subdirectory NAME is a program
// with C libraries of its own (#library, spec 7.6), its main.rig, any
// modules/, and the C its libraries are built from (library_case_test). It's
// copied to .build/tests/libraries/NAME (emptied first). A case whose
// program calls its C through bindings rig bindings writes (spec 10.10) has
// NAME/bindings: each line, `[windows:|linux:|macos:] WORDS...`, is
// `RIG bindings WORDS...` run in the copy first, on that host alone when it
// has the prefix, as a header whose bindings differ between the systems is bound
// on each into a file of its own (bindings_per_platform); it must exit 0
// and print nothing, and the file after its -o, written over the copy's,
// must be the one NAME commits at that path, @VERSION@ in it standing for
// the VERSION file's line, so the program is built with the bindings
// written now, which are the ones committed (case_bindings_test). Then
// `RIG check main.rig` runs there before any library is built, which must
// print NAME/expected.check.err (or the host's, expected.windows.check.err,
// expected.linux.check.err or expected.macos.check.err, which macOS looks
// for before Linux's) and exit 1, or print nothing and exit 0: a
// check needs no library's files, but the dynamic one an expression #run
// calls into (run_constant). Then each line of NAME/libraries,
// `PATH KIND SOURCE.c [soname=NAME] [stack-protector]`, PATH and SOURCE
// relative to the case, is built with the pinned clang, -g, and the linker
// beside RIG (build_case_library): KIND static into PATH.lib or
// DIR/libBASE.a, dynamic into PATH.dll (with its PDB, and /noimplib, linked
// with RIG's rig_runtime.lib too, last, for a DLL's stack protector and
// thread-local storage, as a test's own C's library is) or DIR/libBASE.so
// (-soname NAME with soname=, which Windows and macOS ignore; libBASE.dylib
// on macOS), both into both, and
// implib as dynamic but leaving the DLL's import library, PATH.lib, beside
// it, as Visual Studio's linker does. A line that says stack-protector
// has its C compiled with the stack protector (-fstack-protector-strong,
// what clang-cl's /GS turns on).
// Then each line I of NAME/builds, `[windows:|linux:|macos:] FLAGS... :
// COPIED...`, those for this host alone (line_is_for_host), counted from 0, is
// `RIG build main.rig -o out/I/main FLAGS... --quiet` in the copy
// (case_build_test), or without that -o when FLAGS give one, `-o PROGRAM`. rig
// makes the program's directory, out/I or PROGRAM's, when it isn't there. The
// build must exit 0, print NAME/expected.build.out and nothing on stderr, and
// leave next to the program the dynamic libraries COPIED names by their base
// names (greet: greet.dll on Windows, the soname= of its line or else
// libgreet.so on Linux, libgreet.dylib on macOS) and no other library; the program, run by its
// absolute path from the repository's root, so only its own directory can hold
// its libraries, must print NAME/expected.out and exit with NAME/expected.exit
// (0 without one). A case with a debugger script, NAME/debug.gdb,
// NAME/debug.lldb and NAME/debug.cdb (one for each host's debugger, as a tests/debug program's),
// then has each build's program run under the host's debugger, as the
// debugger tests below run theirs, with the absolute paths of the script and
// the program, and what it prints must hold NAME/debug.gdb.expect (or
// debug.lldb.expect, or debug.cdb.expect), and also, on its own, the build's
// NAME/debug.I.gdb.expect (or as those) when there's one, I
// being the build's line in `builds`, from 0, for what tells the builds
// apart (case_debug_test); a debugger that can't be started skips that step,
// SKIP and counted, but the rest of the case is tested. A case with an error
// file, NAME/expected.err or the host's expected.windows.err,
// expected.linux.err or expected.macos.err, has one build, which must exit
// 1, print it on stderr (@PROJECT@ being the copy, absolute, @NO_SUCH_FILE@ as in a .err, and
// @WRITE_DIRECTORY@ the system's reason a directory can't be written as a
// file, write_directory_message) and nothing on stdout, and make no program,
// unless the error is a copy beside it that failed ("rig: error: cannot copy
// ...", or a workspace's, "rig: error: workspace 'NAME': cannot copy ..."),
// which comes once the program is linked. A case without one is then
// interpreted (case_interpreted_test): `UNIT_TESTS --interpret main.rig` in
// the copy, its #runs and main calling the libraries' functions through
// their dynamic files, must print NAME/expected.build.out then
// NAME/expected.out, nothing on stderr, and exit as the program does; or,
// with NAME/expected.interp.err or the host's expected.windows.interp.err or
// expected.linux.interp.err (a library with no dynamic file,
// static_needs_system's), stop with that on stderr and exit 101, having
// printed the start of what it would. A case whose program is a build
// program (spec 7.9) has NAME/build.rig in place of main.rig: rig check and
// rig build take build.rig, rig build with no -o, which it refuses for a
// build program, the workspace's output_name making out/I/main instead; and
// it isn't interpreted. Each case is reported as tests/libraries/NAME.
//
// After tests/libraries, tests/bindings: each subdirectory NAME is a C
// header, NAME/header.h, which rig bindings (spec 10.10) writes as Rig
// (bindings_case_test). It's copied to .build/tests/bindings/NAME (emptied
// first), and `RIG bindings header.h -o out.rig --library NAME` runs there,
// with `--options options` when the case has an options file, and `--`
// then the words of the first line of NAME/args when it has one
// (-nostdlibinc). The case absolute_path gives the header and the options
// file by their absolute paths instead, and runs from .build/tests/bindings
// with -o absolute_path/out.rig, so where it runs and how the header and
// the options file are named change nothing it writes. A case with
// NAME/expected.rig, or the host's, expected.windows.rig or
// expected.linux.rig, for a header whose bindings differ between the
// systems (a long, an enum with a value from 0x80000000 up), must exit 0,
// print nothing, and write out.rig as it is, byte for byte, @VERSION@ in it
// standing for the VERSION file's line, the version rig bindings writes;
// then it runs again, over an out.rig of other bytes, and must write the
// same bytes. A case with NAME/expected.err, or the host's, runs over an
// out.rig the runner writes first, and must exit 1, print it on stderr and
// nothing on stdout (@PROJECT@ being the copy, absolute, @NO_SUCH_FILE@ as
// in a .err), and leave that out.rig as it was, and no out.rig.tmp-PID, the
// file it writes before renaming it: a struct whose layout Rig can't make
// (layout_packed), say. A case may have a .rig on one system and a .err on
// the other, as bitfield_shared_unit and empty_struct have. A case with a
// NAME/c_headers file, whose header includes the C library's headers
// (system_types' <stdio.h>), is a SKIP, counted in the summary, on a Linux
// without them, libc6-dev's /usr/include (CI's debian:stable-slim run).
// Each case is reported as tests/bindings/NAME. Then
// bindings_write_failure_test: an output rig bindings can't write.
//
// Then raylib (add_raylib_tests), the module that ships with rig (spec
// 10.11). Its three committed bindings files,
// modules/raylib/raylib_windows.rig, raylib_linux.rig and raylib_macos.rig,
// are written again on any host, as the module's README says to, each for its own system
// with clang's --target (raylib_bindings_test): `RIG bindings RAYLIB_H -o
// .build/tests/raylib/FILE --library raylib --options OPTIONS --
// -nostdlibinc --target=TARGET`, the module's raylib.h and raylib.options
// named by their absolute paths. rig
// bindings must exit 0, print nothing, and write the committed file byte for
// byte, but for the version on its first line, which the release commit
// changes (same_but_bindings_version). Each is reported as
// `modules/raylib/FILE is what rig bindings writes`, after the check's own
// check (raylib_bindings_check_test), reported as `the bindings check passes
// a version alone and fails any other byte`: a copy of raylib_linux.rig with
// another version passes it, and one with a byte changed in its clang
// arguments, in its first line before or after the version, or in its
// bindings fails it. Then examples/'s programs (examples_test), reported as
// `examples/'s programs check`: `RIG check examples/NAME.rig` must print
// nothing and exit 0 for each, the message naming the first that doesn't.
// They're checked, never run, as raylib_window's window stays open until
// it's closed. Then bench/'s programs (bench_test), reported as `bench/'s
// programs check`: `RIG check bench/NAME.rig` likewise for each, the
// benchmarks' driver and their Rig sides, never run, and then `RIG test
// bench/bench.rig`, the driver's tests, which must exit 0 and write nothing
// to stderr. Then raylib_scope_test, reported as `raylib's system
// libraries are the module's own`: `RIG check
// .build/tests/raylib/scope.rig`, a program that imports raylib and names
// the host's gdi32, X11 or Cocoa, must exit 1 and say the name is unknown.
// Then raylib_basic_pi_test, reported as `raylib's PI and Basic's clash, and R.PI
// names raylib's`: the module's README's programs, checked, one using PI
// with Basic and raylib imported, which must exit 1 and name both PIs, and
// its fix, R.PI with raylib imported by name as well, which must check. On
// Linux, system_library_here's own check, reported as `a system library is a
// file, not a dangling link or a directory`: it finds libplain.so and the
// link libnumbered.so.6, but not dangling links or directories of those
// names, nor a libNAME.so.N whose N isn't digits alone; and
// mesa_unavailable's, reported as `Mesa is libGLX_mesa.so.0 and
// dri/swrast_dri.so`: it finds Mesa in .build/tests/mesa_here with both
// files and not with either alone.
// Then tests/raylib's programs, raylib called from the module itself, each
// named in RAYLIB_PROGRAMS, so a new one is added there, and reported as
// tests/raylib/NAME (raylib_program_test). The libraries get read first:
// modules/raylib/lib/raylib.dll must import exactly gdi32, winmm, user32,
// shell32, ucrtbase and kernel32, and libraylib.so's SONAME must be
// libraylib.so.620, needing exactly libX11.so.6, libm.so.6 and libc.so.6.
// Then `RIG check tests/raylib/NAME.rig` must print nothing and exit 0, and
// it's built twice, `RIG build tests/raylib/NAME.rig -o
// .build/tests/raylib/NAME/KIND/NAME --quiet`, KIND static and then dynamic,
// with --dynamic raylib, each directory emptied and made first: each must
// print nothing and exit 0, leave beside the program no .dll or .so but,
// with --dynamic raylib, raylib.dll, libraylib.so.620 or libraylib.dylib,
// and link to what it should (on Windows the static program imports none but raylib.dll's six,
// the dynamic one raylib.dll, and besides it none but ucrtbase and kernel32;
// on Linux the dynamic one needs libraylib.so.620 and the static one no
// libraylib, and both need libGL.so.1 and libX11.so.6, which module.rig
// declares; on macOS both need its five frameworks, and only the dynamic
// one @rpath/libraylib.dylib, and that one, moved elsewhere with its dylib,
// runs as well). Each program, run by its absolute path, and `UNIT_TESTS
// --interpret tests/raylib/NAME.rig` must print NAME.out, nothing on stderr,
// and exit 0; each that doesn't is said, the others run all the same. With a
// debugger script, NAME.gdb, NAME.lldb and NAME.cdb, both builds then run
// under the host's debugger as a tests/debug program does, below, held to
// the script's .expect. A program that opens a window
// (`window`, which draws into a render texture and the screen and reads
// their pixels back) isn't interpreted, as the window would open in
// bin/unit-tests. Except on macOS, it draws on a software OpenGL, Mesa's
// llvmpipe, which each tests/raylib program's job asks for, for its own
// programs alone
// (GALLIUM_DRIVER=llvmpipe, and on Linux LIBGL_ALWAYS_SOFTWARE=1 and
// __GLX_VENDOR_LIBRARY_NAME=mesa too, which has glvnd's libGL load Mesa's
// OpenGL whatever the X server's is; and on both
// MESA_SHADER_CACHE_DISABLE=true, so Mesa writes no shader cache in the
// user's home), and fails when its renderer is another; on Windows Mesa's
// opengl32.dll and libgallium_wgl.dll, from RIG_MESA_DIR or else
// deps/mesa-windows, where scripts/get_mesa.bat puts them, are copied next
// to each build before it runs. A program needs the host's two files of
// raylib's library in modules/raylib/lib, which a checkout has once
// scripts/get_raylib.bat or get_raylib.sh has built them, and on Linux
// libX11 and libGL, found as rig finds a #system_library (spec 10.6); a
// window also needs, on Linux, an X server, which DISPLAY names (Xvfb's
// under xvfb-run, or WSLg's), and Mesa's libGLX_mesa.so.0 and
// dri/swrast_dri.so, on Windows Mesa's two files, and on macOS, where it
// draws with the Mac's own OpenGL, a display that's awake
// (display_unavailable).
// Without them it's said as SKIP, with the reason (naming the get_raylib or
// get_mesa script when it's their files that are missing), and counted,
// unless RIG_RAYLIB_TESTS is "required", when it fails with that reason
// (raylib_gate). A window on a Mac with no OpenGL drawn by a GPU, a virtual
// one, is a SKIP even then: raylib can't open one there.
//
// Then the lock cases (add_lock_tests), each in a fresh
// .build/tests/lock/CASE with its own cache, CASE/cache, which RIG_CACHE
// names for the case's programs alone (every other test's is still the
// runner's), each reported by its name. They write their own rig.lock, most naming the test archives by
// absolute file:// URLs (file://ARCHIVES/LIB, ARCHIVES being
// .build/tests/archives, absolute, with '/' and a space as %20), and check
// rig fetch's stdout, stderr and exit status exactly, and, in most, what
// the cache holds after it: the sha256-* trees fetched, and no .partial-*
// directory. An archive's path in a message is absolute with the host's
// separators, a URL as the lock writes it.
// fetch_fills_the_cache: a build before rig fetch says each import's library
// isn't in the cache; rig fetch fetches both in the lock's order; the build
// then works, and a second rig fetch does nothing.
// fetch_from_a_subdirectory: rig fetch in app/sub finds app/rig.lock, whose
// relative file:// URL is from app. fetch_from_a_directory_with_a_space: a
// mirror under "mirror dir é", a cache under "cache dir é", and the project
// under "app dir é", the mirror named by an absolute URL, then by a
// relative one.
// fetch_checksum_mismatch: greetings-tampered under v0.1.0's checksum is
// refused, nothing stored. fetch_refuses_bad_archives: a line for each bad
// archive, each refused in the lock's order, nothing stored.
// fetch_missing_archive: a tag with no archive. fetch_unknown_host: a line
// of a host rig doesn't know without the gitea marker, and one of a host it
// knows with it, are refused in a lock line's words, and a marked line of
// another host is fetched, from 127.0.0.1:1, which refuses the connection.
// fetch_without_a_lock: no rig.lock in the directory or above it (the
// repository's root has none, and the case isn't run when a directory
// above it has one, as a get case with no lock isn't,
// expect_no_lock_above). fetch_verify: rig fetch --verify fetches a tree
// the cache doesn't hold, then says it's verified;
// edited in the cache, the tree builds as edited, trusted by its name, and
// rig fetch leaves it; rig fetch --verify then says it changed, exits 1,
// and leaves it as it is. fetch_verify_link (Linux): a link in a tree is
// refused by rig fetch --verify, and left. fetch_bad_lock: a lock that
// isn't right is said by rig fetch as rig build says it. fetch_bad_url: a
// file:// URL with a bad escape. fetch_cannot_install: RIG_CACHE names a
// regular file, so the tree can't be installed; the file is left.
// fetch_without_a_cache_directory: with no variable naming a cache, a lock
// with a dependency line is refused, and one with none does nothing.
// fetch_long_paths: a library whose file is past 300 characters below its
// tree, past Windows' 260 in the cache, got, fetched, verified and built.
// fetch_with_a_relative_cache: a relative RIG_CACHE is refused by rig
// fetch, rig get and a build alike.
// The get cases run rig get in CASE or a directory below it, most giving
// it the test archives' directory as it is, with '/' (archives_get_url),
// and check its output, the cache, and the rig.lock it leaves, byte for
// byte, with no rig.lock.partial-PID beside it.
// get_creates_the_lock: with no lock above it, rig get makes one, and a
// program builds with the library. get_names: by the library's own lock, by
// its URL without rig-, and by as NAME, which is refused for a library the
// lock has under another name, its directory spelled as the lock spells it
// or otherwise. get_updates: another tag replaces the line in its place,
// realigned, and the same again writes nothing, even to a lock that isn't
// aligned. get_refusals: each of rig get's refusals, with nothing written,
// neither a lock nor a tree. get_unknown_host: an https:// URL of a host rig
// doesn't know says to use --gitea, keeping an `as NAME`, but not when the
// lock's line of it is marked already, and a marked line of a host rig
// knows isn't taken for --gitea. get_gitea_on_a_known_host: --gitea with a
// host rig knows, or with a file:// URL, is refused. get_no_connection:
// rig get --gitea of a repository on 127.0.0.1:1, typed in its lock form
// and not, says the archive's URL and the refused connection, and writes
// nothing. build_and_check_stay_offline: a lock naming a github.com
// library the cache doesn't hold, which rig build and rig check say isn't
// in the cache, fetching nothing. get_keeps_a_hand_written_lock: a CRLF
// lock with comments, its lines out of order, comes out sorted and
// aligned, the rest as it was. get_from_a_subdirectory: rig get in
// app/sub writes app/rig.lock, a relative file:// URL being app's, as
// typed, and the same directory's absolute URL is the same library.
// get_from_a_directory_with_a_space: rig get's side of
// fetch_from_a_directory_with_a_space, the mirror's directory typed as it
// is (on Windows with '\'), and written in the lock as a URL is.
// get_cannot_install and get_without_a_cache_directory: rig get's side of
// fetch_cannot_install and fetch_without_a_cache_directory, the lock left
// as it was. get_cannot_write_the_lock: a lock that can't be replaced (on
// Linux a link to a file whose name leaves no room for .partial-PID, on
// Windows a rig.lock held open) is left as it was, no rig.lock.partial-PID
// beside it, the tree kept. get_an_empty_lock: an empty rig.lock is written
// as a new one. get_through_a_linked_lock (Linux): a rig.lock that is a
// link stays one, the file it reaches written, its mode kept.
// Then the cases of libraries' own locks (issue #255), the first five
// getting json first in an app with no lock (get_json), which adds json
// and, via it, utf8 and bytes, the lines its lock reaches:
// get_follows_dependencies, the lock, the cache, and a program calling
// through json into utf8 and bytes; get_adds_to_via, chess v1.1.0, which
// needs that utf8, joins their via, bytes' through utf8's own lock;
// get_conflict, chess v1.0.0, which needs utf8 v2.0.0, is a clash, nothing
// written, neither the lock nor a tree; get_settles_by_direct, a direct
// utf8 v2.0.0 settles it, said as kept, chess v1.0.0 then added and the
// program built with utf8 2.0.0; get_direct_of_a_via, utf8 at json's tag
// made direct, bytes then via json and utf8, and again nothing written.
// Then get_fetches_what_the_cache_lacks, a lock of json's lines and an
// empty cache, whose trees rig get of chess fetches to read their locks,
// and installs; get_dependency_checksum, json-badsum got as json, whose
// lock gives utf8 a checksum its archive hasn't, refused naming that lock,
// nothing written; get_dependency_unreachable, json-unreachable got as
// json, whose lock names a tag utf8 has no archive of, refused as rig fetch
// says it, nothing written; get_direct_line_checksum, a lock whose json
// line has a checksum json's archive hasn't, refused naming rig.lock;
// get_reads_a_cached_lock_that_isnt_right, a cached tree's hand-made lock,
// refused at its path in the cache, and get_fetches_a_lock_that_isnt_right,
// bytes-badlock's, refused at its archive's; get_drops_what_nothing_needs,
// chess v1.1.0 then v1.0.0, which moves utf8 and removes bytes; and
// fetch_with_via_lines, rig fetch of json's lines, via ones as direct
// ones. Then rig remove's: remove_direct_and_its_dependencies, json
// removed after it was got, with utf8 and bytes, which nothing needs then,
// the lock's header left and the cache untouched;
// remove_keeps_what_another_needs, json removed beside chess v1.1.0, utf8
// and bytes staying via chess; remove_a_direct_one_another_needs, a direct
// utf8 that json needs too removed, staying via json;
// remove_a_direct_one_that_settled_a_tag, a direct utf8 v2.0.0 that kept
// json's v1.2.0 out of the lock and the cache, whose removal is refused,
// naming the rig get that fetches v1.2.0, which rig fetch can't, and once
// that's run, removed, utf8 staying via json at v1.2.0; and
// remove_writes_nothing_on_refusal, a via line, a name the lock hasn't, a
// direct line whose tree an empty cache lacks, and a direct utf8 settling
// a clash, each refused with the lock as it was. Then rig vendor's:
// vendor_copies_every_line, json's three trees copied into app/modules
// after rig get of json, each byte for byte with its .rig-vendor marker,
// the lock as it was, the program built with an empty cache from the
// copies alone, and its #import "utf8" still refused; vendor_again, each
// copy left as vendored already, then rig get moving utf8 to v2.0.0, which
// says utf8's copy is v1.2.0's, a build refusing that copy, and rig vendor
// replacing it; vendor_refusals, a modules/json of the project's own, a
// copy edited since, a tree the cache lacks, a tree edited in the cache,
// and no lock, each refused with nothing written in modules/, not even
// chess's copy, a line before the refused one; vendor_cannot_write, a copy
// that can't be replaced (on Linux a read-only modules/, on Windows a file
// of the old copy held open), left as it was with no .partial-* or .old-*
// beside it, then replaced once it can be;
// vendor_without_a_cache_directory, no cache variable set, each copy there
// already left, then a line to copy refused as no cache directory;
// remove_leaves_a_vendored_copy, rig remove json naming the three copies
// rig vendor made, which it leaves; get_notes_vendored_copies, rig get of
// chess v1.0.0 after rig vendor of chess v1.1.0's lines, naming the copy
// of bytes, which went, and those of chess and utf8, of their old trees;
// and get_refuses_names_in_another_case, rig get as LIB beside lib
// refused, and rig vendor of a lock with both refused as it's read.
// Existing get cases whose lock has a direct line no archive holds, at
// NO_TREE, first make CACHE/NO_TREE, an empty tree with no lock, since rig
// get now reads every direct line's own lock (get_updates,
// get_keeps_a_hand_written_lock). The cases that run rig with no lock
// aren't run when a directory above them has one (expect_no_lock_above).
// Every case so far stays on the machine: the https:// URLs they fetch are
// refused before a connection, or are 127.0.0.1's.
//
// Then the network cases, lock cases too, which fetch over HTTPS from
// github.com, each rig given NETWORK_TIMEOUT. They run only when
// RIG_NETWORK_TESTS is "required", as on CI's Linux runs and the release's,
// and are otherwise each said as SKIP and counted, as a debugger test is
// without a debugger, so a run on a machine with no network passes. They
// reach only the repositories of rig-json and rig-utf8, the libraries in
// repositories of their own (github.com, and codeload.github.com through
// its redirect): v0.1.0 of each, whose checksums RIG_JSON_V010 and
// RIG_UTF8_V010 pin, as tests/projects/fetched_from_github/rig.lock does,
// and a tag rig-json hasn't.
// network_get_rig_json: rig get of rig-json in a project with no lock adds
// json and utf8 via json, writing that lock's lines; then, offline, that
// directory's main.rig builds from the cache and prints its main.out,
// imports_utf8.rig is refused, as utf8 is json's, and, with utf8's tree
// taken from the cache, main.rig is refused too. network_fetch_rig_json:
// rig fetch of that lock fills an empty cache with both trees, main.rig
// builds and runs the same, and a second rig fetch does nothing.
// network_missing_tag: a tag rig-json hasn't, said with the URL that
// answered 404 (codeload's). network_untrusted_ca (Linux): with
// SSL_CERT_FILE naming tests/net/untrusted-ca.pem, github.com's
// certificate isn't trusted, for either line of that lock.
//
// Then a few fixed cases: tests/build/optimised_c's copies of tests/run's
// programs, the same byte for byte (optimised_copies_test), rig build
// sub/build.rig from its parent (a build program's files, objects and
// programs are relative to its own directory, build_program_elsewhere_test),
// tests/build/options again, where the optimised workspace's object must be
// smaller than the unoptimised one's (optimised_object_test),
// tests/build/workspace_errors with stdout and stderr in one pipe, a
// workspace's errors before the next one's #run's output, and
// tests/build/workspace_unreadable so, the build program's #run output before
// a workspace's file that can't be read is said
// (workspace_output_order_test), tests/build/options once more, where the
// workspaces whose bounds checks are left on by default, unoptimised and
// optimised, stop at their index past the end, and the one optimised with
// bounds_checks false at its failing assert (checked_workspace_test), rig
// build --optimize of a file, whose report has an optimising line
// (optimize_flag_test), with --no-bounds-checks, its index past the end
// unchecked (optimize_unchecked_test), and alone, still checked
// (optimize_checked_test), rig test --optimize, whose test program's object
// is smaller (test_optimize_object_test), rig build's report, without
// --quiet, checked by its shape, its times adding up and its lines counted:
// of tests/run/hello.rig, its lines and Preload's (hello_report_test), of
// tests/run/run_slow.rig, whose slow constant's #run
// is counted once, in #run and not in checking too (slow_run_report_test), of
// tests/run/basic_string.rig, whose Basic makes checking and lowering take
// measurable time (basic_report_test), of tests/build/two_workspaces, after
// what its #runs print, the build program's block, each workspace's, then all
// (build_program_report_test), and of tests/build/options, whose optimised
// workspaces have an optimising line (optimised_report_test), no report from
// tests/build/workspace_failures, which fails though a workspace of it built
// (failed_workspace_report_test), nor from tests/build/exit_fails and
// tests/build/workspace_exit, whose #runs end rig with exit()
// (exit_report_test), bin/unit-tests --interpret of two programs that call a
// #compiler procedure, at run time and in a constant's #run (each refused as
// rig build refuses it, with nothing run), of a build program with errors
// (said as rig build says them), and of one without (which it refuses on
// stderr before its top-level #runs: there's no main to run), rig build of a
// build program with -o, --no-bounds-checks, --optimize, --link, --dynamic or
// two of them (refused on stderr before its top-level #runs, the first one's
// refusal alone, in that order, but after its errors), a failed top-level
// #run's error after the runs' output, and after a later run's exit(), when
// stdout and stderr are one pipe (run_output_order_test), rig check's output
// of a constant's #run and of a #modify block before its diagnostics, in one
// pipe (check_run_output_test), a .build/ or an object file rig can't write, a
// workspace's .build/ that it can't make, said after what the workspace's #run
// printed when both are in one pipe (workspace_unwritable_test), paths joined
// in the separator of the path they're joined to: a missing library's in a
// module's (library_separators_test), a #load's file as #caller_location names
// it (caller_location_separators_test) and a workspace's object as rig's
// message names it (workspace_separators_test), rig build -o, and a
// workspace's output_name, into directories that aren't there, which rig makes
// (output_directory_made_test; on Windows "d /e /prog", its spaces kept,
// output_directory_spaced_test), an output that names a directory (out/, .,
// out/.., and on Windows out\ and out/...), refused before the program is read
// (output_names_directory_test), an executable whose path is a directory
// already, -o's, the default name's or a workspace's output_name's, refused
// once the program has checked, and a build program beside a directory of its
// own default name, which builds (output_taken_test; on Windows, -o taken
// beside a directory taken, which builds taken.exe,
// output_beside_directory_test), an executable that would be written over a
// file it links, a --link file or its library's, and rig build's or rig test's
// object over a --link file, refused before its top-level #runs run, the file
// kept (output_linked_test), an executable written at a link to a --link file,
// a hard link or on Linux a symbolic one, also spelled through a directory not
// made yet, which replaces the link and builds, the file kept
// (output_link_replaced_test), and an output directory that
// can't be made, under a file or on Linux through a link to nothing, said with
// nothing written, and none made for a program with errors, a top-level #run
// that fails or an error lowering finds (output_directory_not_made_test), rig
// check (alone, and with --stdin-for a file it doesn't load), rig build and
// bin/unit-tests --interpret of tests/run/hello.rig by copies of rig and
// bin/unit-tests in .build/tests/no-preload/bin, with no modules/ beside them
// or above: each says there's no module 'Preload', alone on stderr (not that
// the program doesn't load the --stdin-for file), exit 1, and the build makes
// nothing, and rig check by such a copy of a main file that isn't there says
// that file can't be read instead, and rig bindings by one with libclang
// beside it says there's no Preload, writing nothing (no_preload_test), rig
// build of tests/run/hello.rig by a copy of rig in .build/tests/no-runtime/bin
// with Preload beside it but not the linker nor Rig's runtime: it names the
// missing linker and says how to get it back, then that linking failed, exit
// 1, and makes no program (no_runtime_test), a copy of rig in
// .build/tests/no-libclang/bin with all of that beside it but libclang, and
// none the loader could find instead (PATH on Windows, LD_LIBRARY_PATH on
// Linux): rig version, build, check and fetch work, and rig bindings names the
// libclang it can't load, exit 1, while each mistake of its command line and
// files is said as ever, before libclang is loaded, then the same with a text
// file in libclang's place (no_libclang_test), the command line's mistakes,
// and rig version's output, by its shape (version_test: it names the commit
// rig was built from).
//
// Then rig lsp, the language server, by sessions (add_lsp_session_tests):
// each tests/lsp/session/NAME.in holds a client's messages, which rig lsp is
// given on its stdin, each framed with its Content-Length header, and must
// answer with the messages whose bodies are NAME.out's lines, then exit
// with NAME.exit's status (0 without one), reported as `lsp session
// tests/lsp/session/NAME` (@SESSIONS@ in both stands for the file: URI of
// tests/lsp/session, whose folders hold the sessions' Rig files, and
// @MODULES@ for rig's own modules', and a session waits for rig lsp's
// checks with rig/idle, which rig lsp answers once nothing is left to
// check); then the framing's own cases, input no .in can hold, a header
// that isn't right among them (LSP_FRAME_CASES), and a message bigger
// than rig lsp reads at a time (lsp_big_message_test) and, on Linux, an
// editor that closes rig lsp's stdout (lsp_editor_gone_test), each
// reported as `lsp: CASE`.
//
// Then rig lsp-check, the server's checker, by its indexes
// (add_lsp_index_tests): each tests/lsp/index/NAME.in is its input, a JSON
// object whose main file and overlays' paths are relative to
// tests/lsp/index, which the runner makes absolute, with the host's
// separators, before giving it to rig lsp-check on its stdin, run in
// tests/lsp/index as the server runs it in a workspace folder. Its exit
// status must be NAME.exit's (0 without one) and its stderr NAME.err's, or
// empty without one, compared line by line once both are sorted, since C
// runtimes flush what a #run printed in either order. With 0, its stdout
// must be one JSON object, the index, which rig lsp must read as one
// (lsp_index_read: every id and range in bounds, every word known), and
// which the runner checks and dumps (lsp_index_dump): each file's hash
// must be hash_string's of the text it read, its overlay's or the
// disk's, and the dump, a line for each entry, its places as PATH:L:C
// converted back from the index's offsets, must be NAME.out, or, for an
// index that differs by system, NAME.windows.out or NAME.linux.out, the
// host's; with any other, its stdout must be empty. Each
// is reported as `lsp index tests/lsp/index/NAME`.
//
// Then rig check on every program of tests/run and tests/errors (not
// tests/build's), from a file and from stdin under the file's name, a loaded
// file's text from stdin within its program (--stdin-for: one the program
// doesn't load, or loads only in an #if branch not taken, is said to be so;
// Preload's module.rig, which every program reaches, is checked within
// tests/run/hello.rig, check_stdin_for_preload_test), and its own command
// line (add_check_tests). A program of tests/run must check with nothing to
// say, exit 0; one of tests/errors exit 1 and print its NAME.err, unless it
// has a NAME.check.err: what rig check prints instead, for a program whose
// errors only rig build finds (a top-level #run that fails, which checking
// never runs, or a #compiler call, which only lowering finds). An empty one
// means exit 0 with nothing on stderr. Then rig lsp-check on each of those
// programs too, from the repository's root as rig check runs, so its
// messages name the files as rig check's do: trusted, its index's
// diagnostics, each shown as rig check's first line of a message, PATH:L:C:
// error: MESSAGE, must be the head lines of what rig check prints (none for
// tests/run), its stderr empty, and rig lsp must read its index as one;
// or, for a program whose #run calls exit(), which gives no index, its
// exit status and stderr rig check's
// (lsp_index_error_test, lsp_index_run_test). Untrusted, of those that
// answered trusted, its diagnostics must be among the trusted ones: a check
// that runs no compile-time code says nothing the program doesn't have
// (lsp_index_untrusted_test). Trusted or not, like rig check, it writes
// nothing.
//
// Then the specification's examples (add_spec_tests): every ```rig block of
// docs/rig-spec.md but a file= one (below; its section 1.4 says so too),
// written to .build/tests/spec/LINE/example.rig, LINE being its opening
// fence's, and built or checked in that directory, so that its messages
// name example.rig on every host, and that directory is its project. The
// .rig files, the modules/ and the rig.lock an earlier run left there are
// removed first. The words after `rig` in the fence's info string give
// its kind:
//   ```rig                a program, built and run: it exits with 0, writes
//                         nothing to stderr, and its stdout is its output
//                         block, or nothing when it has none;
//   ```rig exit=N         the same, exiting with N (0 to 255);
//   ```rig runtime-error  stopped by a runtime error: exit code 101 and its
//                         output block on stderr (stdout isn't compared:
//                         the prose says what it prints first);
//   ```rig error          rejected: rig build exits with 1, its stderr is
//                         the output block, the example's directory, which
//                         a project module's file is named from, written
//                         PROJECT there (with '/' after it on Windows too),
//                         and it writes no object or program;
//   ```rig fragment       top-level declarations: with `main :: () {}`
//                         added, rig check exits with 0 and says nothing;
//   ```rig file=NAME.rig  no example, but a file of the next one's program
//                         (a ```rig block of any other kind, whatever comes
//                         between): written as NAME.rig beside its
//                         example.rig, which can #load it (spec 2.13). NAME
//                         is ASCII letters, digits, '_', '-' and '.', and
//                         neither example nor a Windows device's (NUL);
//                         several blocks may come before one example, each
//                         with its own NAME. file=modules/M/F.rig (each
//                         directory and F as NAME is, none "." or "..",
//                         at any depth below modules/M) is a file of the
//                         example's project's module M, which it can
//                         #import (spec 2.14), and file=rig.lock its
//                         project's lock (spec 10.1), each written there,
//                         under the example's directory, with the
//                         directories on the way. One with no example after it
//                         fails the run. One with another word is a file=
//                         block still, so it takes no output block and
//                         drops none of the file= blocks before it, but it
//                         fails, isn't written, and the example that
//                         #loads it fails too.
// An example's output block is the first ```text block after it before the
// next heading or ```rig block (a fragment has none); the two error kinds
// need one. Any other word in the info string fails the example, as does a
// block never closed. Each is reported as docs/rig-spec.md:LINE; a file=
// block only when it's wrong. The specification's "\r\n"s are read as
// "\n", on every host.
//
// Last, the debugger tests: tests/debug/NAME.rig is built as a program of
// tests/run is (to .build/tests/NAME), then run under the host's debugger
// with a script of its commands, and what the debugger prints must hold
// the expectations, NAME.gdb.expect, NAME.lldb.expect or NAME.cdb.expect
// (debug_test):
//   Linux:   gdb -batch -nx -x tests/debug/NAME.gdb .build/tests/NAME
//   macOS:   xcrun lldb --batch --no-lldbinit
//                -O "settings set interpreter.stop-command-source-on-error false"
//                -s tests/debug/NAME.lldb .build/tests/NAME
//   Windows: cdb -lines -y ROOT\.build\tests -c "$<ROOT\tests\debug\NAME.cdb"
//                ROOT\.build\tests\NAME.exe
// cdb is $RIG_CDB when that's set, and otherwise the Windows SDK's, at
// C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe; it needs
// the program's absolute path, and -y makes it look for the PDB beside the
// program only (never on Microsoft's symbol server), and a DLL's by the
// path the DLL records. The debugger's stdout and stderr are one stream,
// the program's output mixed in.
//
// An expectation file holds one piece of text a line, which must appear, in
// the order given, inside lines of the output: each piece after the one before
// it, later in the same line or in a line after. A piece never spans lines. A
// line starting with '!' is a piece the debugger must not print at all: the
// rest of the line must appear nowhere in the output (a warning that mustn't
// come back, a value that mustn't be shown). Empty lines are ignored (a file
// of nothing else, or of only '!' lines, which would pass whatever the
// debugger printed, is an error, and so is a '!' with nothing after it but
// blanks, which would forbid nothing), and @ROOT@ stands for the repository's
// root, absolute, with the host's separators (C:\dev\rig, /home/me/rig), and
// @CACHE@ for the runner's cache, with them too, where a locked library's
// files are (a tests/projects program's script, above). The
// first piece missing, or forbidden and there, fails the test, which prints it
// and the whole output. Expectations name procedures, the file's name with
// line numbers, and source text, never addresses or offsets, which change with
// the code; nor breakpoint numbers (gdb says "Breakpoint 2.1," for the first
// place of a breakpoint that has two).
//
// A test needs a script for the host's debugger; one without is an error.
// A debugger that can't be started (not installed) skips each test, SKIP
// in the output and in the summary's count, unless RIG_DEBUGGER_TESTS is
// "required", as on CI: then it fails. Installing them: on Debian and
// Ubuntu, `sudo apt install gdb`; on Windows, the Windows SDK's "Debugging
// Tools for Windows" (an option of its installer, or of Visual Studio's);
// on macOS, lldb comes with the Command Line Tools rig needs anyway, but may
// start programs only with the system's developer mode on, `sudo
// DevToolsSecurity -enable`: with it off lldb would wait for a password at
// the screen, so the tests are skipped, saying so (debugger_unavailable).
//
// An .lldb script names each command in full, and goes on after one that
// fails, as gdb's does (the setting above). `breakpoint set --shlib NAME`
// keeps a breakpoint by a procedure's name to the program: the system's
// libraries have a `make` and a `pick` of their own. A generic instance or
// an operator is found by --func-regex, its whole name escaped
// ("^pick\\(T = int\\)$"): Xcode 15's lldb takes the parentheses in --name for
// a C++ signature. A frame shows such a name without what's in them, so a
// script asks for it, image lookup --address `$pc`. A script says `process
// kill` before it runs a program that hasn't ended again: `run` alone kills
// it too, but none of the script after it is read. `expression --` numbers
// its results from $0. Its values print alike in every lldb, but not the
// words of its errors ("use of undeclared identifier" is in all), so an
// expectation keeps to few of those.
//
// cdb sets a breakpoint on a line only when the line's code is in one
// piece ("Ambiguous symbol error" otherwise), so a .cdb script never breaks
// at a `for`, `while` or `if` line (their tests, steps and jumps are
// pieces apart from each other; but a switch's `if` holds only its value,
// a tagged union's switch's stores of each `it`'s slot, the dispatch, and
// the no-case failure of a #complete or tagged union's switch without
// `case;` laid out right after it, one piece, where a script can break),
// nor at a line holding a runtime check (an
// index, a division, a checked cast, a field through a pointer), whose
// failure block is a second piece, nor at a line of deferred code that runs
// at more than one way out of its block (a copy per way out, pieces apart),
// nor at a line of a generic procedure's body that has code in several
// instances (one piece per instance); a script breaks in each with `bm
// NAME!max*` instead, or pins the refusal, as generics.cdb does.
// gdb, Visual Studio and VS Code take any line, but gdb stops at a deferred
// line's first copy only, unless the line is in a block of the deferred
// code that declares a variable itself (gdb keeps one place of a line per
// lexical block, and LLVM writes one only for such a scope; CONTRIBUTING.md
// has an example); a script reaches the other copies by stepping.
// Every .cdb script starts with `l+t` (step by source line), `l+s`
// and `l+l` (show the source line at each stop), and ends with `q`; it
// never uses `.lines`, which with -lines turns the line information off.
// cdb's `k` names a caller's line by its return address, the code after
// the call, where gdb names the call's own line: after a call whose result
// isn't used, or goes straight into the variable its line declares (issue
// #274), that is the next line's code, so break_at_allocation's
// .cdb.expect has `@ 26`, `@ 28` and `@ 31` where its .gdb.expect has the
// calls at 25, 27 and 30. gdb's `finish` stops at that return address too,
// so it shows such a call's caller at the next line (aggregates.gdb.expect).
//
// Every program, rig included, gets TIMEOUT seconds, an interpreted one
// INTERPRETED_TIMEOUT; one that takes longer is killed and its test fails,
// so a hang can't stall the run. (On Linux that puts each program in a
// process group of its own, which Ctrl-C in the terminal doesn't reach:
// stopping the runner leaves the program it was running to end by
// itself.)
//
// On Windows the C runtime writes "\r\n" for "\n" on text-mode stdout and
// stderr, rig's own and the programs', so the runner reads "\r\n" as "\n"
// there before comparing.
//
// Each test is a job (jobs.h), with the name its PASS or FAIL line shows
// and a group (tests/run, interpreted, rig check, lock, one-off, ...). main
// fills one list with them, in the order above, through the add_*
// functions, which list each directory and make what its tests share
// before any test runs; then run_jobs runs the list on -j threads and
// prints each test's lines whole, in the list's order, whatever the order
// the tests end in. So the output is the same at any -j, and -j 1 runs
// every test on the main thread, one after another, as the runner always
// did. A job is alone unless it is put in the pool: it runs with nothing
// else running, so it may change the process's environment, limits or
// error mode, start a process with inherited handles, or end one by its
// id. A variable a job sets with variable_set is set for that job's
// programs alone, and only until it ends, whether it's alone or not
// (job_variable_set, os_child_environment). A job in the pool holds keys
// for what it writes that another may too (object:NAME, when rig builds
// NAME.rig from the root and writes .build/NAME.obj there), and needs the
// earlier jobs whose work it reads: the test archives' job, the first,
// before every job that fetches from them. In the pool are tests/run's
// programs, compiled and interpreted, and tests/errors', each holding its
// program's keys (hold_program_keys), the names tests of tests/run and
// tests/errors, which write nothing, the rig check and rig lsp-check
// sweeps of both, each holding object:NAME, each untrusted lsp-check
// needing its program's trusted one, tests/debug's programs, each
// holding object:NAME, the projects' programs, each build and run,
// interpreted run and errors' build holding its keys as tests/run's do,
// each rig check and debugger run object:NAME, a debugger run needing its
// program's compiled run, each project's fetch needing the fetch before it
// and its programs needing its fetch, and the tests that run rig in a
// directory of their own, which hold no key: the spec's examples, one
// whose rig.lock names a file:// URL needing the projects' last fetch,
// tests/build, tests/test, tests/libraries and tests/bindings, the lock
// cases but the network ones, each needing the archives' job, and the lsp
// sessions and indexes, which write nothing; and tests/network's tests,
// each holding object:NAME-test and, on Windows, root-libraries, and,
// with the network lock cases, tests/network, so one runs at a time, and
// tests/encoding's, tests/dynamic's and tests/threads's, each holding
// object:NAME-test. On Windows two keys that differ in their ASCII letters'
// case alone are one (job_hold). Each job runs in an arena of its own, freed once its lines
// are printed; what one leaves for later jobs (lsp_index_trusted,
// bad_archives, the memoised builds of fltused_object and gs_program) is
// copied into runner_arena, under runner_lock. With --only the list is cut
// before it runs to the jobs whose names contain one of its texts and the
// jobs they need, transitively, in the same order (job_list_only): the
// needs above are all a job needs, so a test chosen alone runs as it does
// in a full run, after what it needs.
//
// A unity build of its own: just the parts of the compiler it needs (the
// containers, the operating system layer with its threads and locks, and
// JSON, with archive.cpp for its utf8_put), not LLVM.

#include "../src/common.cpp"
#include "../src/base.cpp"
// lsp_os.h's threads, locks and processor count, for the jobs (jobs.h),
// each host's after its os_*.cpp, whose static helpers it calls.
#ifdef _WIN32
#include "../src/os_windows.cpp"
#include "../src/lsp_os_windows.cpp"
#include <direct.h>  // _rmdir
#else
#include "../src/os_linux.cpp"
#include "../src/lsp_os_linux.cpp"
#ifdef __APPLE__
#include <dlfcn.h>  // dlopen, for macos_displays_unavailable
#endif
#include <sys/resource.h>  // getrlimit and setrlimit, for c_stack_overflow_test
#endif
#include "jobs.cpp"
#include "pending.h"  // tests/macos-pending, on macOS
#include "archive_writer.cpp"  // the test archives (pack_test_archives)
#include "../src/bindings.h"    // LIBCLANG_FILE, the libclang no_libclang_test leaves out
// rig lsp-check's input and index (add_lsp_index_tests): JSON, and
// archive.cpp before it for its utf8_put, which writes a \u escape's
// character; then the index read into memory as rig lsp reads it
// (lsp_index.h), which every index the tests make must pass. All need only
// what is included above.
#include "../src/archive.cpp"
#include "../src/json.cpp"
#include "../src/lsp_index.cpp"

// The host's suffixes of an executable and an object file, and its
// debugger, whose name is a debugger script's suffix (NAME.cdb, NAME.gdb, NAME.lldb):
// the debugger tests' and the tests/libraries cases' (both in the header).
#ifdef _WIN32
static const char *EXE = ".exe";
static const char *OBJ = ".obj";
static const char *DYNAMIC_EXTENSION = ".dll";  // a dynamic library's
static const char *DEBUGGER = "cdb";
#else
static const char *EXE = "";
static const char *OBJ = ".o";
static const char *DYNAMIC_EXTENSION = HOST_IS_MACOS ? ".dylib" : ".so";  // a dynamic library's
static const char *DEBUGGER = HOST_IS_MACOS ? "lldb" : "gdb";
#endif

// Seconds any one program may take, but an interpreted one
// (INTERPRETED_TIMEOUT). Each takes well under one.
static const s32 TIMEOUT = 60;

// Seconds a program of tests/run may take interpreted. An interpreted
// program runs many times slower than a compiled one, and the loops of
// loop_aggregates and loop_locals run 10 million times; in an -O0 build of
// bin/unit-tests the slower, loop_aggregates, takes about 7 seconds (under 3
// at -O2).
static const s32 INTERPRETED_TIMEOUT = 300;

// Seconds rig may take in a network case (add_lock_tests): a fetch from
// github.com takes a second or two, but a slow link or a slow host may
// stretch it. rig's own limits (30 seconds to connect, 60 without data,
// spec 9.4) stop one request that stalls; this is a backstop past them, as
// each redirect's request has limits of its own (github.com's answer and
// then codeload.github.com's could stall for more than this together), and
// an answer that keeps trickling in has no limit of time.
static const s32 NETWORK_TIMEOUT = 120;

// s with every "\r\n" made "\n".
static String without_carriage_returns(Arena *a, String s) {
    u8 *out = (u8 *)arena_alloc(a, s.count ? s.count : 1, 1);
    s64 n = 0;
    for (s64 i = 0; i < s.count; i++) {
        if (s.data[i] == '\r' && i + 1 < s.count && s.data[i + 1] == '\n') continue;
        out[n++] = s.data[i];
    }
    return {out, n};
}

// Only Windows has \r\n to remove; elsewhere s comes back as it is, and the
// arena goes unused.
static String normalise_newlines([[maybe_unused]] Arena *a, String s) {
#ifdef _WIN32
    return without_carriage_returns(a, s);
#else
    return s;
#endif
}

static bool starts_with(String s, const char *prefix) {
    s64 n = (s64)strlen(prefix);
    return s.count >= n && memcmp(s.data, prefix, (size_t)n) == 0;
}

static bool ends_with(String s, const char *suffix) {
    s64 n = (s64)strlen(suffix);
    return s.count >= n && memcmp(s.data + s.count - n, suffix, (size_t)n) == 0;
}

// s with every `from` replaced by `to`.
static String replace_all(Arena *a, String s, const char *from, String to) {
    s64 n = (s64)strlen(from);
    String out = string_printf(a, "");
    s64 start = 0;
    for (s64 i = 0; i + n <= s.count;) {
        if (memcmp(s.data + i, from, (size_t)n) == 0) {
            out = string_printf(a, STR_FMT STR_FMT STR_FMT, STR_ARG(out), STR_ARG(string_slice(s, start, i - start)),
                                STR_ARG(to));
            i += n;
            start = i;
        } else {
            i++;
        }
    }
    return string_printf(a, STR_FMT STR_FMT, STR_ARG(out), STR_ARG(string_slice(s, start, s.count - start)));
}

// The places rig looks for a module in (src/load.h's Module_Places): RIG's
// rig_modules (<RIG's directory>/../modules, the repository's) and
// rig_bin_modules (<RIG's directory>/modules, a release archive's); and the
// same pair for bin/unit-tests, whose loader the interpreted runs use. main
// sets them.
// A module's file is named by its absolute path, which differs from one
// checkout to the next, so the runner puts @MODULES@ and @BIN_MODULES@ in
// their place before comparing a stderr with an expectation file
// (with_module_placeholders).
static String rig_modules;
static String rig_bin_modules;
static String unit_tests_modules;
static String unit_tests_bin_modules;

// The places of the program at `program`, a path from here, as rig makes
// its own (module_places): modules beside it, then modules above it, each
// made absolute from the directory the runner runs in.
static void module_places_of(Arena *a, String program, String *modules, String *bin_modules) {
    String here = os_current_directory(a);
    *bin_modules = path_absolute(a, here, load_path(a, program, str("modules"), HOST_IS_WINDOWS), HOST_IS_WINDOWS);
    *modules = path_absolute(a, here, load_path(a, program, str("../modules"), HOST_IS_WINDOWS), HOST_IS_WINDOWS);
}

// The cache every program the runner starts uses (src/cache.h), but a lock
// case's, which have their own: main empties .build/tests/cache and sets
// RIG_CACHE to it, absolute, so no test reads or fills the user's own
// cache. @CACHE@ stands for it in expectations (with_module_placeholders).
static String runner_cache;

// `text` with each place's text made its placeholder, @MODULES@ or
// @BIN_MODULES@, the program's project directory's, `project`, made
// @PROJECT@ (src/load.h: absolute, as rig names a project module's files
// and the project's rig.lock), and the runner's cache's, runner_cache, made
// @CACHE@ (a cached module's files are named by their absolute paths there).
// Where two match, the longest is taken, so a project that holds a place
// (the repository's root holds modules/) leaves the place's own
// placeholder, and the cache, under .build/tests, never reads as a project
// above it. On Windows the rest of that path, up to the first ':', '\'',
// ')', space or line break, has each '\' made '/', so one expectation
// serves both hosts:
// @MODULES@/Basic/array.rig:27:23: runtime error: ...
static String with_module_placeholders(Arena *a, String text, String modules, String bin_modules, String project) {
    String places[4] = {bin_modules, modules, project, runner_cache};
    const char *holders[4] = {"@BIN_MODULES@", "@MODULES@", "@PROJECT@", "@CACHE@"};
    Array<u8> out = {};
    for (s64 i = 0; i < text.count;) {
        s64 found = -1;
        for (s64 k = 0; k < 4; k++) {
            String place = places[k];
            if (place.count && i + place.count <= text.count &&
                memcmp(text.data + i, place.data, (size_t)place.count) == 0 &&
                (found < 0 || place.count > places[found].count)) {
                found = k;
            }
        }
        if (found < 0) {
            array_add(&out, text.data[i++]);
            continue;
        }
        for (const char *c = holders[found]; *c; c++) array_add(&out, (u8)*c);
        i += places[found].count;
        if (HOST_IS_WINDOWS) {
            for (; i < text.count; i++) {
                u8 c = text.data[i];
                if (c == ':' || c == '\'' || c == ')' || c == ' ' || c == '\n' || c == '\r') break;
                array_add(&out, c == '\\' ? (u8)'/' : c);
            }
        }
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    return result;
}

// A directory of programs: tests/run and tests/errors, and a project's
// tests/ and errors/ (tests/projects, below). `dir` holds each NAME.rig
// with its expectation files, `out` gets the programs built (NAME.exe or
// NAME), and `project` is the programs' project directory (src/load.h),
// absolute, what @PROJECT@ stands for: the directory itself for tests/run
// and tests/errors, which have no rig.lock above them, and NAME for
// tests/projects/NAME. main sets RUN_PROGRAMS and ERROR_PROGRAMS.
struct Program_Dir {
    String dir;
    String out;
    String project;
};
static Program_Dir RUN_PROGRAMS;
static Program_Dir ERROR_PROGRAMS;

// The directory `dir`, a path from here, as a Program_Dir whose programs
// go to `out` and whose project is `project`, made absolute from here.
static Program_Dir program_dir(Arena *a, String dir, String out, String project) {
    return {dir, out, path_absolute(a, os_current_directory(a), project, HOST_IS_WINDOWS)};
}

// Line `index` (from 0) of s, without its "\n"; {} past the end.
static String line_of(String s, s64 index, bool *exists) {
    s64 start = 0;
    for (s64 i = 0; i < index; i++) {
        while (start < s.count && s.data[start] != '\n') start++;
        if (start >= s.count) {
            *exists = false;
            return {};
        }
        start++;
    }
    *exists = start < s.count;
    s64 end = start;
    while (end < s.count && s.data[end] != '\n') end++;
    return string_slice(s, start, end - start);
}

// Where `needle` first occurs in `haystack` from `from` on, or -1.
static s64 find_from(String haystack, s64 from, String needle) {
    for (s64 i = from; i + needle.count <= haystack.count; i++) {
        if (memcmp(haystack.data + i, needle.data, (size_t)needle.count) == 0) return i;
    }
    return -1;
}

// Says where `got` first differs from `expected`, line by line.
static String first_difference(Arena *a, const char *what, String expected, String got) {
    for (s64 i = 0;; i++) {
        bool e_exists = false, g_exists = false;
        String e = line_of(expected, i, &e_exists), g = line_of(got, i, &g_exists);
        if (!e_exists && !g_exists) break;
        if (e_exists != g_exists || !string_eq(e, g)) {
            return string_printf(a, "%s line %lld: expected %s" STR_FMT "%s, got %s" STR_FMT "%s", what, (long long)(i + 1),
                                 e_exists ? "\"" : "", STR_ARG(e_exists ? e : str("nothing")), e_exists ? "\"" : "",
                                 g_exists ? "\"" : "", STR_ARG(g_exists ? g : str("nothing")), g_exists ? "\"" : "");
        }
    }
    // Same lines, different bytes: a missing or extra final newline.
    return string_printf(a, "%s differs at its end (a final newline?)", what);
}

// An exit code as people know it. Windows reports a crash as an NTSTATUS,
// such as 0xC00000FD for a stack overflow, which in decimal is a meaningless
// -1073741571.
static String exit_code_text(Arena *a, s32 code) {
#ifdef _WIN32
    if (code < 0 || code > 255) return string_printf(a, "0x%08X", (unsigned)code);
#endif
    return string_printf(a, "%d", code);
}

// What a program wrote to stderr, for a failure's message: nothing if it
// wrote nothing.
static String with_stderr(Arena *a, String why, String err) {
    if (!err.count) return why;
    return string_printf(a, STR_FMT "; its stderr:\n" STR_FMT, STR_ARG(why), STR_ARG(err));
}

// Why a program took too long: `seconds` were up, and, when the program
// itself had ended by then (ended_first), that another process held its
// output open.
static String took_too_long(Arena *a, String program, s32 seconds, const Process_Result *result) {
    return string_printf(a, STR_FMT " took longer than %d seconds%s", STR_ARG(program), seconds,
                         result->ended_first ? " (it had ended, but another process held its output open)" : "");
}

// Runs argv in `directory` ({} for this one), with its stderr's newlines
// normalised and its stdout as written; false with `why` set when it
// couldn't start or took longer than `seconds`.
static bool run_as_written(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result,
                           String *why) {
    if (!os_run_for(a, argv, directory, seconds, result)) {
        *why = string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(argv[0]), STR_ARG(os_error_message(a)));
        return false;
    }
    result->err = normalise_newlines(a, result->err);
    if (result->timed_out) {
        *why = with_stderr(a, took_too_long(a, argv[0], seconds, result), result->err);
        return false;
    }
    return true;
}

// run_as_written, with its stdout's newlines normalised too.
static bool run_within(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result,
                       String *why) {
    if (!run_as_written(a, argv, directory, seconds, result, why)) return false;
    result->out = normalise_newlines(a, result->out);
    return true;
}

// run_within TIMEOUT seconds, as every program but an interpreted one.
static bool run(Arena *a, Array<String> argv, String directory, Process_Result *result, String *why) {
    return run_within(a, argv, directory, TIMEOUT, result, why);
}

// run(), with `input` on the program's stdin; or run_within(), given its
// seconds.
static bool run_with_input(Arena *a, Array<String> argv, String directory, String input, Process_Result *result,
                           String *why, s32 seconds = TIMEOUT) {
    if (!os_run_with_input(a, argv, directory, seconds, input, result)) {
        *why = string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(argv[0]), STR_ARG(os_error_message(a)));
        return false;
    }
    result->out = normalise_newlines(a, result->out);
    result->err = normalise_newlines(a, result->err);
    if (result->timed_out) {
        *why = with_stderr(a, took_too_long(a, argv[0], seconds, result), result->err);
        return false;
    }
    return true;
}

// An environment variable as it was before a case unset it, to be put
// back after it: as the case's programs had it (variable_saved).
struct Saved_Variable {
    const char *name;
    bool set;
    String value;
};

// Sets environment variable `name` to `value`, or unsets it when `value`
// is null. In a job, for the programs that job starts from now until it
// ends, and no other's (job_variable_set), so a job in the pool may set
// one; the runner's own environment is left as it is. Outside any job, in
// main before the first runs, the runner's own (on Windows in UTF-16),
// which every program inherits.
static void variable_set(Arena *a, const char *name, const char *value) {
    if (job_running()) {
        job_variable_set(str(name), value ? str(value) : String{}, !value);
        return;
    }
#ifdef _WIN32
    SetEnvironmentVariableW(to_wide(a, str(name)), value ? to_wide(a, str(value)) : nullptr);
#else
    (void)a;
    if (value) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

// Environment variable `name` as the programs the running job starts have
// it now (job_variable), to be put back with variable_set after the job
// changes it.
static Saved_Variable variable_saved(Arena *a, const char *name) {
    Saved_Variable saved = {name, false, {}};
    saved.set = job_variable(a, str(name), &saved.value);
    return saved;
}

// Puts back a variable variable_saved saved, as it was.
static void variable_restore(Arena *a, const Saved_Variable *saved) {
    variable_set(a, saved->name, saved->set ? string_cstr(a, saved->value) : nullptr);
}

// rig build DIR/NAME.rig -o PROGRAM (OUT/NAME[.exe] for a Program_Dir's
// program, OUT its output directory)
static Array<String> build_command(Arena *a, String rig, const char *dir, String name, String program) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, string_printf(a, "%s/" STR_FMT ".rig", dir, STR_ARG(name)));
    array_add(&argv, str("-o"));
    array_add(&argv, program);
    return argv;
}

// DIR/NAME.SUFFIX, a program's expectation file (or its flags, arguments
// or source), for DIR a Program_Dir's.
static String program_file(Arena *a, const Program_Dir *place, String name, const char *suffix) {
    return string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(place->dir), STR_ARG(name), suffix);
}

// The words of DIR/NAME.flags (tests/run's, a project's tests/), added to a
// command line: rig build's, or bin/unit-tests --interpret's for the
// interpreted pass. Split at spaces, tabs and line breaks (a \r\n's \r
// too). No file, no words.
static void add_flags(Arena *a, Array<String> *argv, const Program_Dir *place, String name) {
    String text = {};
    if (!os_read_file(a, program_file(a, place, name, ".flags"), &text)) return;
    s64 start = 0;
    for (s64 i = 0; i <= text.count; i++) {
        bool space = i == text.count || text.data[i] == ' ' || text.data[i] == '\t' || text.data[i] == '\r' ||
                     text.data[i] == '\n';
        if (!space) continue;
        if (i > start) array_add(argv, string_slice(text, start, i - start));
        start = i + 1;
    }
}

// The lines of DIR/NAME.args, the program's command-line arguments
// (spec 7.4), added to a command line: after the compiled program's path,
// or, with after_dashes, after `--` on bin/unit-tests --interpret's, which
// passes the words after it to main as they are (spec 10.8). One argument
// a line, as UTF-8 text: the file's bytes split at each \n, the piece
// after the last \n left out when it is empty, so a lone \n is one empty
// argument, an empty file none, and no argument holds a line break. A \r
// is an argument's own byte: .gitattributes keeps the file LF. A UTF-8
// byte order mark (EF BB BF) at the file's start, which some editors
// write, is left out, so the first argument doesn't start with it. No
// file, nothing added, not even the `--`.
static void add_args(Arena *a, Array<String> *argv, const Program_Dir *place, String name, bool after_dashes) {
    String text = {};
    if (!os_read_file(a, program_file(a, place, name, ".args"), &text)) return;
    if (starts_with(text, "\xEF\xBB\xBF")) text = string_slice(text, 3, text.count - 3);
    if (after_dashes) array_add(argv, str("--"));
    s64 start = 0;
    for (s64 i = 0; i < text.count; i++) {
        if (text.data[i] != '\n') continue;
        array_add(argv, string_slice(text, start, i - start));
        start = i + 1;
    }
    if (start < text.count) array_add(argv, string_slice(text, start, text.count - start));
}

// Runs rig build's command line `argv` (which it frees) in `directory` ({}
// for this one), which must write `program` (a path from this one). {} when
// it did, otherwise why not. With `out`, what rig build wrote to stdout is
// put there (what the program's top-level #runs printed while compiling).
static String build_program(Arena *a, Array<String> argv, String directory, String program, String *out = nullptr) {
    // The last run's program, gone: if rig wrote this one somewhere else, it
    // mustn't be found and run in its place.
    remove(string_cstr(a, program));
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, directory, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    if (!os_file_exists(program)) return string_printf(a, "rig build exited with 0 but wrote no " STR_FMT, STR_ARG(program));
    if (out) *out = built.out;
    return {};
}

// DIR/NAME.build.out, what rig build must print to stdout: what the
// program's top-level #runs print while compiling. Nothing when there's
// none.
static String read_build_out(Arena *a, const Program_Dir *place, String name) {
    String text = {};
    if (!os_read_file(a, program_file(a, place, name, ".build.out"), &text)) return {};
    return text;
}

// The exit code in the file at `path`, a number and nothing else but the
// line break ("three" isn't 0), in *expected_exit; 0 when there's no such
// file. {} when it's read, otherwise what's wrong.
static String read_exit_file(Arena *a, String path, s32 *expected_exit) {
    *expected_exit = 0;
    String exit_text = {};
    if (!os_read_file(a, path, &exit_text)) return {};
    const char *text = string_cstr(a, exit_text);
    char *end = nullptr;
    long value = strtol(text, &end, 10);
    while (*end == '\r' || *end == '\n') end++;
    if (end == text || *end) return string_printf(a, "the " STR_FMT " file doesn't hold a number", STR_ARG(path));
    *expected_exit = (s32)value;
    return {};
}

// DIR/NAME's .out, and the number in its .exit (0 when there's none). {}
// when they're read, otherwise what's wrong.
static String read_expected(Arena *a, const Program_Dir *place, String name, String *expected_out,
                            s32 *expected_exit) {
    if (!os_read_file(a, program_file(a, place, name, ".out"), expected_out)) return str("no .out file");
    return read_exit_file(a, program_file(a, place, name, ".exit"), expected_exit);
}

// A run of DIR/NAME, compiled or interpreted, held to its .out, .exit and
// .err; its stdout to `before` then the .out (an interpreted run prints its
// .build.out first, as it compiles). {} when it passes, otherwise why not.
static String held_to_expected(Arena *a, const Program_Dir *place, String name, Process_Result *ran,
                               String before = {}) {
    String expected_out = {};
    s32 expected_exit = 0;
    String why = read_expected(a, place, name, &expected_out, &expected_exit);
    if (why.count) return why;
    if (before.count) expected_out = string_printf(a, STR_FMT STR_FMT, STR_ARG(before), STR_ARG(expected_out));
    if (!string_eq(ran->out, expected_out)) {
        return with_stderr(a, first_difference(a, "stdout", expected_out, ran->out), ran->err);
    }
    if (ran->exit_code != expected_exit) {
        return with_stderr(a,
                           string_printf(a, "exit code " STR_FMT ", expected %d",
                                         STR_ARG(exit_code_text(a, ran->exit_code)), expected_exit),
                           ran->err);
    }
    // A program's .err, when it has one, is what it must write to stderr: a
    // runtime error's message, say. Without one it must write nothing.
    String expected_err = {};
    if (os_read_file(a, program_file(a, place, name, ".err"), &expected_err)) {
        if (!string_eq(ran->err, expected_err)) return first_difference(a, "stderr", expected_err, ran->err);
    } else if (ran->err.count) {
        return with_stderr(a, str("the program wrote to stderr"), ran->err);
    }
    return {};
}

// --- A test's own C ----------------------------------------------------------
//
// tests/run/NAME.c (a project's tests/NAME.c), when there is one, is C
// of the test's own that its program calls (c_by_value, c_callbacks),
// built with the pinned clang, the
// one the build scripts build Rig with, never another installed: so what
// Rig passes C is held to what that C compiler does. It includes no header,
// and is compiled -ffreestanding, so it needs nothing of a C library's
// development files, on any system. Once with RIG_TEST_EXPORT empty, into
// an object the compiled run links (rig build --link); once with
// RIG_TEST_EXPORT __declspec(dllexport) on Windows (an export in the
// object would give the program an export table) and empty on Linux, into
// a dynamic library the interpreted run loads (bin/unit-tests --interpret
// --c-library), linked by the linker beside rig, the one rig links with. On
// Windows the library has no C runtime of its own (/noentry
// /nodefaultlib), only a one-line _fltused, which every object using
// floating point names, and what is beside rig: the import libraries,
// then rig_runtime.lib, whose stack protector and thread-local storage
// objects a DLL's C may need (spec 10.6). Only the names still undefined
// take a member of rig_runtime.lib, so what the DLLs export, __chkstk
// among it, comes from them, and the _fltused, given first, keeps out the
// start-up's object, which has one too but names main, which a DLL has
// none of. So no test's library C may need anything else of that object
// either: the printf and scanf families (whose options it has), and
// atexit, at_quick_exit and _onexit.

#ifdef _WIN32
// The pinned bin has no clang.exe: clang++.exe, given -x c, compiles C.
static const char *CLANG = "clang++.exe";
static const char *LLVM_DEPS = "deps/llvm-windows";
#elif defined(__APPLE__)
static const char *CLANG = "clang";
static const char *LLVM_DEPS = "deps/llvm-macos";
#else
static const char *CLANG = "clang";
static const char *LLVM_DEPS = "deps/llvm-linux";
#endif

// rig, as the runner was given it: the test's C library is linked by the
// linker beside it, with the import libraries and, on Windows,
// rig_runtime.lib beside it (c_library), for the interpreted run too,
// whose tests are given bin/unit-tests.
static String runner_rig;

// bin/unit-tests, whatever rig is given: the interpreter and --names that
// the interpreted and names tests run, and the helper modes of others.
static String runner_unit_tests;

// The runner's own arena, for what lives the whole run: main's setup, the
// job list's names and data, and what a job leaves for later ones (the
// header's), which a job allocates only under runner_lock, as other jobs
// may be allocating at the same time. Everything else a job allocates goes
// in its own arena, freed once its lines are printed.
static Arena runner_arena;
static Lsp_Lock *runner_lock;

// --- Jobs --------------------------------------------------------------------
//
// See the header. A test is added to the list as a job (add_test), whose
// run calls the test, with runner_rig, runner_unit_tests and the job's data
// and number, and reports what it gives (job_report).

// tests/macos-pending's lines (pending.h), read on macOS before the tests
// run, in runner_arena; empty elsewhere. Jobs mark them seen under
// runner_lock.
static Array<Pending_Entry> runner_pending;

// One test's result, into its job: PASS NAME, or FAIL NAME and the reason
// indented on the next line, counted. On macOS a failing test that
// tests/macos-pending lists is PENDING NAME instead, with the reason's
// first line, and a passing one it lists fails: the list is to lose it.
static void job_report(Job *job, String why) {
    lsp_lock(runner_lock);
    Pending_Outcome outcome = pending_outcome(&runner_pending, str("test"), job->name, why.count > 0);
    lsp_unlock(runner_lock);
    if (outcome == PENDING_STILL_FAILING) {
        s64 first = 0;
        while (first < why.count && why.data[first] != '\n') first++;
        job_print(job, "PENDING " STR_FMT "\n  " STR_FMT "\n", STR_ARG(job->name), STR_ARG(string_slice(why, 0, first)));
        job->pending++;
    } else if (outcome == PENDING_NOW_PASSES) {
        job_print(job, "FAIL " STR_FMT "\n  is in %s but passes: take it off the list\n", STR_ARG(job->name),
                  PENDING_FILE);
        job->failed++;
    } else if (why.count) {
        job_print(job, "FAIL " STR_FMT "\n  " STR_FMT "\n", STR_ARG(job->name), STR_ARG(why));
        job->failed++;
    } else {
        job_print(job, "PASS " STR_FMT "\n", STR_ARG(job->name));
        job->passed++;
    }
}

// A SKIP line, SKIP and `text` (what is skipped and why), counted.
static void job_skip(Job *job, String text) {
    job_print(job, "SKIP " STR_FMT "\n", STR_ARG(text));
    job->skipped++;
}

// Adds a test to the list, reported as `name` (in runner_arena, or a
// constant), in `group`: `run` reports it, given `data` and `number`. Alone,
// as every job is until it is put in the pool. Gives its index.
static s64 add_test(Job_List *list, String name, const char *group, void (*run)(Job *job, Arena *a),
                    const void *data = nullptr, s64 number = 0) {
    return job_add(list, name, group, run, data, number);
}

static s64 add_test(Job_List *list, const char *name, const char *group, void (*run)(Job *job, Arena *a),
                    const void *data = nullptr, s64 number = 0) {
    return job_add(list, str(name), group, run, data, number);
}

// A test that fails with `why`, known before any test runs: a directory
// that can't be listed, say, reported where its tests would have been.
static s64 add_failure(Job_List *list, String name, const char *group, String why) {
    String *kept = arena_new<String>(&runner_arena);
    *kept = why;
    return add_test(list, name, group, [](Job *job, Arena *) { job_report(job, *(const String *)job->data); }, kept);
}

// `s` kept in runner_arena, for a job's data: a program's name, say.
static const String *kept_string(String s) {
    String *kept = arena_new<String>(&runner_arena);
    *kept = s;
    return kept;
}

// The pinned clang: in $RIG_LLVM_DIR/bin, where the build scripts take
// LLVM from when it's set, or else in the repository's deps (LLVM_DEPS).
// {} when neither has it.
static String find_clang(Arena *a) {
    const char *llvm = getenv("RIG_LLVM_DIR");
    if (llvm && *llvm) {
        String clang = string_printf(a, "%s/bin/%s", llvm, CLANG);
        if (os_file_exists(clang)) return clang;
    }
    String clang = string_printf(a, "%s/bin/%s", LLVM_DEPS, CLANG);
    return os_file_exists(clang) ? clang : String{};
}

// Runs one step of building a test's C, `what` (clang, the linker), with
// argv, which it frees. {} when it exits 0, otherwise why not, with what
// the step wrote (lld-link says its errors on stdout).
static String c_build_step(Arena *a, const char *what, Array<String> argv) {
    Process_Result r = {};
    String why = {};
    bool started = run(a, argv, {}, &r, &why);
    array_free(&argv);
    if (!started) return why;
    if (r.exit_code == 0) return {};
    String said = string_printf(a, STR_FMT STR_FMT, STR_ARG(r.out), STR_ARG(r.err));
    return with_stderr(a, string_printf(a, "%s exited with " STR_FMT, what, STR_ARG(exit_code_text(a, r.exit_code))),
                       said);
}

// clang's command line for the C at `source`, into `object`: C17 at -O2,
// freestanding, every warning an error, RIG_TEST_EXPORT defined as
// `exported`; on Windows for the target rig builds for, with the unwind
// information C has there (.pdata), which -ffreestanding leaves out and
// without which an exception can't pass through C's frames to the crash
// hook's filter (c_stack_overflow_test); and position independent when
// `pic` (a Linux shared library's).
static Array<String> c_compile_command(Arena *a, String clang, String source, const char *exported, bool pic,
                                       String object) {
    Array<String> argv = {};
    array_add(&argv, clang);
    const char *flags[] = {"-x", "c", "-std=c17", "-O2", "-ffreestanding", "-Wall", "-Werror"};
    for (const char *flag : flags) array_add(&argv, str(flag));
#ifdef _WIN32
    array_add(&argv, str("--target=x86_64-pc-windows-msvc"));
    array_add(&argv, str("-fasynchronous-unwind-tables"));
#elif defined(__APPLE__)
    // The oldest macOS rig's programs run on, as they're linked for, so
    // ld64.lld doesn't warn of an object built for a newer one.
    array_add(&argv, str("--target=arm64-apple-macosx14.0"));
#endif
    if (pic) array_add(&argv, str("-fPIC"));
    array_add(&argv, string_printf(a, "-DRIG_TEST_EXPORT=%s", exported));
    array_add(&argv, str("-c"));
    array_add(&argv, source);
    array_add(&argv, str("-o"));
    array_add(&argv, object);
    return argv;
}

#ifdef _WIN32
// .build/tests/c_fltused.obj, the DLLs' _fltused, compiled the first time
// one is needed and then kept for the run: its path, or {} with *why set
// (every later call says the same). Built once, under runner_lock, by
// whichever job needs it first, the others waiting for it; the reason it
// failed is kept in runner_arena, as the job's own arena goes.
static String fltused_object(Arena *a, String clang, String *why) {
    static String object, failure;
    static bool built = false;
    lsp_lock(runner_lock);
    if (!built) {
        built = true;
        String source = str(".build/tests/c_fltused.c");
        String said = {};
        if (!os_write_file(source, str("int _fltused = 0x9875;\n"))) {
            said = string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(source),
                                 STR_ARG(os_error_message(a)));
        } else {
            String path = str(".build/tests/c_fltused.obj");
            said = c_build_step(a, "clang", c_compile_command(a, clang, source, "", false, path));
            if (!said.count) object = path;
        }
        failure = string_copy(&runner_arena, said);
    }
    *why = failure;
    String result = object;
    lsp_unlock(runner_lock);
    return result;
}
#endif

#ifdef __APPLE__
// The SDK's path and version, as xcrun gives them, asked the first time a
// test needs them and kept for the run, as rig asks once (link_macos.cpp):
// {} with both set, otherwise why not (every later call says the same).
static String macos_sdk_for_tests(Arena *a, String *sdk, String *version) {
    static String kept_sdk, kept_version, failure;
    static bool asked = false;
    lsp_lock(runner_lock);
    if (!asked) {
        asked = true;
        const char *questions[] = {"--show-sdk-path", "--show-sdk-version"};
        String answers[2] = {};
        for (int i = 0; i < 2 && !failure.count; i++) {
            Array<String> argv = {};
            array_add(&argv, str("/usr/bin/xcrun"));
            array_add(&argv, str(questions[i]));
            Process_Result r = {};
            String why = {};
            if (!run(a, argv, {}, &r, &why)) {
                failure = string_copy(&runner_arena, why);
            } else if (r.exit_code != 0 || r.out.count < 2) {
                failure = string_copy(&runner_arena, with_stderr(a, str("xcrun found no SDK"), r.err));
            } else {
                answers[i] = string_copy(&runner_arena, string_slice(r.out, 0, r.out.count - 1));
            }
            array_free(&argv);
        }
        kept_sdk = answers[0];
        kept_version = answers[1];
    }
    *sdk = kept_sdk;
    *version = kept_version;
    String result = failure;
    lsp_unlock(runner_lock);
    return result;
}

// The object `object` linked into the dylib `library` by ld64.lld, the
// linker beside rig, against libSystem, with the install name `install_name`,
// by which a program linked with it finds it. {} when it's made, otherwise
// why not.
static String link_dylib(Arena *a, String rig, String object, String install_name, String library) {
    String sdk = {}, version = {};
    String why = macos_sdk_for_tests(a, &sdk, &version);
    if (why.count) return why;
    Array<String> argv = {};
    array_add(&argv, load_path(a, rig, str("ld64.lld"), HOST_IS_WINDOWS));
    const char *flags[] = {"-dylib", "-arch", "arm64", "-platform_version", "macos", "14.0"};
    for (const char *flag : flags) array_add(&argv, str(flag));
    array_add(&argv, version);
    array_add(&argv, str("-syslibroot"));
    array_add(&argv, sdk);
    array_add(&argv, str("-install_name"));
    array_add(&argv, install_name);
    array_add(&argv, str("-o"));
    array_add(&argv, library);
    array_add(&argv, object);
    array_add(&argv, str("-lSystem"));
    return c_build_step(a, "ld64.lld", argv);
}
#endif

// The pinned clang (find_clang) in *clang, to build the C at `source` with.
// {} when there is one, otherwise why not.
static String clang_for(Arena *a, String source, String *clang) {
    *clang = find_clang(a);
    if (clang->count) return {};
    return string_printf(a, "no %s to build " STR_FMT " with in $RIG_LLVM_DIR/bin or %s/bin", CLANG, STR_ARG(source),
                         LLVM_DEPS);
}

// The C at `source` built into the dynamic library `library`, by way of the
// object `compiled`, for bin/unit-tests --interpret's --c-library, linked
// by the linker beside rig; compiled with the stack protector when
// `stack_protector` (-fstack-protector-strong, what clang-cl's /GS turns
// on). On Windows the DLL is linked with rig_runtime.lib too, after the
// import libraries, for its stack protector and thread-local storage. {}
// when it's built, otherwise why not (which step failed, with what it
// wrote).
static String c_library(Arena *a, String rig, String clang, String source, String compiled, String library,
                        bool stack_protector) {
#ifdef _WIN32
    Array<String> argv = {};
    Array<String> compile = c_compile_command(a, clang, source, "__declspec(dllexport)", false, compiled);
    if (stack_protector) array_add(&compile, str("-fstack-protector-strong"));
    String why = c_build_step(a, "clang", compile);
    if (why.count) return why;
    String fltused = fltused_object(a, clang, &why);
    if (why.count) return why;
    array_add(&argv, load_path(a, rig, str("lld-link.exe"), HOST_IS_WINDOWS));
    const char *flags[] = {"/nologo", "/dll", "/noentry", "/nodefaultlib"};
    for (const char *flag : flags) array_add(&argv, str(flag));
    array_add(&argv, string_printf(a, "/out:" STR_FMT, STR_ARG(library)));
    array_add(&argv, compiled);
    array_add(&argv, fltused);
    array_add(&argv, load_path(a, rig, str("ucrtbase.lib"), HOST_IS_WINDOWS));
    array_add(&argv, load_path(a, rig, str("kernel32.lib"), HOST_IS_WINDOWS));
    array_add(&argv, load_path(a, rig, str("rig_runtime.lib"), HOST_IS_WINDOWS));
    return c_build_step(a, "lld-link", argv);
#else
    Array<String> compile = c_compile_command(a, clang, source, "", true, compiled);
    if (stack_protector) array_add(&compile, str("-fstack-protector-strong"));
    String why = c_build_step(a, "clang", compile);
    if (why.count) return why;
#ifdef __APPLE__
    // It's loaded by its path, never linked with, so any install name does.
    return link_dylib(a, rig, compiled, library, library);
#else
    Array<String> argv = {};
    array_add(&argv, load_path(a, rig, str("ld.lld"), HOST_IS_WINDOWS));
    array_add(&argv, str("-shared"));
    array_add(&argv, str("-o"));
    array_add(&argv, library);
    array_add(&argv, compiled);
    return c_build_step(a, "ld.lld", argv);
#endif
#endif
}

// Builds DIR/NAME.c (tests/run's, a project's tests/), when there is one,
// with the pinned clang: into *object, OUT/NAME_c.obj or .o, for rig
// build's --link, when object isn't null; into *library, OUT/NAME_c.dll or
// libNAME_c.so (.dylib on macOS), for bin/unit-tests --interpret's --c-library, when library
// isn't null (by way of NAME_c_library.obj or .o). Each run of the test
// builds what it needs, so a failed build fails both, each with the
// reason. False when there's no NAME.c ({} in why) or a step failed (why
// says which, with what it wrote).
static bool build_test_c(Arena *a, String rig, const Program_Dir *place, String name, String *object,
                         String *library, String *why) {
    *why = {};
    String source = program_file(a, place, name, ".c");
    if (!os_file_exists(source)) return false;
    String clang = {};
    *why = clang_for(a, source, &clang);
    if (why->count) return false;
    if (object) {
        *object = string_printf(a, STR_FMT "/" STR_FMT "_c%s", STR_ARG(place->out), STR_ARG(name), OBJ);
        *why = c_build_step(a, "clang", c_compile_command(a, clang, source, "", false, *object));
        if (why->count) return false;
    }
    if (library) {
        String compiled =
            string_printf(a, STR_FMT "/" STR_FMT "_c_library%s", STR_ARG(place->out), STR_ARG(name), OBJ);
#ifdef _WIN32
        *library = string_printf(a, STR_FMT "/" STR_FMT "_c.dll", STR_ARG(place->out), STR_ARG(name));
#else
        *library =
            string_printf(a, STR_FMT "/lib" STR_FMT "_c%s", STR_ARG(place->out), STR_ARG(name), DYNAMIC_EXTENSION);
#endif
        *why = c_library(a, rig, clang, source, compiled, *library, false);
        if (why->count) return false;
    }
    return true;
}

// The static library `archive` holding the objects `objects`, for rig
// build's --link. On Windows lld-link /lib makes it, the linker beside rig.
// On Linux the runner writes it, as the pinned LLVM has no ar: an ar
// archive ("!<arch>\n", then each member's 60-byte header, its name, a
// date, owner, group and mode no linker reads, and its size, then its
// bytes, padded to an even length), with no symbol index, which ld.lld
// doesn't need: it reads the members' symbols itself. {} when it's made,
// otherwise why not.
static String c_archive(Arena *a, String rig, Array<String> objects, String archive) {
#ifdef _WIN32
    Array<String> argv = {};
    array_add(&argv, load_path(a, rig, str("lld-link.exe"), HOST_IS_WINDOWS));
    array_add(&argv, str("/lib"));
    array_add(&argv, str("/nologo"));
    array_add(&argv, string_printf(a, "/out:" STR_FMT, STR_ARG(archive)));
    for (s64 i = 0; i < objects.count; i++) array_add(&argv, objects[i]);
    return c_build_step(a, "lld-link /lib", argv);
#elif defined(__APPLE__)
    // Apple's ar, with an index (s), which ld64.lld needs an archive to
    // have; one written before is replaced, not added to.
    (void)rig;
    remove(string_cstr(a, archive));
    Array<String> argv = {};
    array_add(&argv, str("/usr/bin/ar"));
    array_add(&argv, str("rcs"));
    array_add(&argv, archive);
    for (s64 i = 0; i < objects.count; i++) array_add(&argv, objects[i]);
    return c_build_step(a, "ar", argv);
#else
    (void)rig;
    // Each member's header and bytes, read first, for the archive's size.
    String *headers = arena_new_array<String>(a, objects.count);
    String *members = arena_new_array<String>(a, objects.count);
    s64 count = 8;
    for (s64 i = 0; i < objects.count; i++) {
        if (!os_read_file(a, objects[i], &members[i])) {
            return string_printf(a, "couldn't read " STR_FMT ": " STR_FMT, STR_ARG(objects[i]),
                                 STR_ARG(os_error_message(a)));
        }
        const char *name = string_cstr(a, string_printf(a, "member%lld.o/", (long long)i));
        headers[i] = string_printf(a, "%-16s%-12s%-6s%-6s%-8s%-10lld`\n", name, "0", "0", "0", "644",
                                   (long long)members[i].count);
        count += headers[i].count + members[i].count + members[i].count % 2;
    }
    // Copied, not printed: an object's bytes hold zeros, where %.*s stops.
    u8 *data = (u8 *)arena_alloc(a, (u64)count, 1);
    memcpy(data, "!<arch>\n", 8);
    s64 at = 8;
    for (s64 i = 0; i < objects.count; i++) {
        memcpy(data + at, headers[i].data, (size_t)headers[i].count);
        at += headers[i].count;
        memcpy(data + at, members[i].data, (size_t)members[i].count);
        at += members[i].count;
        if (members[i].count % 2) data[at++] = '\n';
    }
    if (!os_write_file(archive, String{data, count})) {
        return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(archive), STR_ARG(os_error_message(a)));
    }
    return {};
#endif
}

// Runs a program of DIR, compiled or interpreted, within `seconds`: with
// the bytes of DIR/NAME.in on its stdin, as they are, when there is one
// (.gitattributes keeps them as committed), and otherwise with the null
// device there, as every program the runner starts has, so it reads the
// end at once.
static bool run_program(Arena *a, Array<String> argv, const Program_Dir *place, String name, s32 seconds,
                        Process_Result *result, String *why) {
    String input = {};
    if (os_read_file(a, program_file(a, place, name, ".in"), &input)) {
        return run_with_input(a, argv, {}, input, result, why, seconds);
    }
    return run_within(a, argv, {}, seconds, result, why);
}

// A program of DIR (tests/run, a project's tests/) that must build, with
// --quiet, into OUT/NAME, printing its .build.out (nothing without one),
// run with its .args (add_args) and print its .out. With a DIR/NAME.c, its
// object (build_test_c) is linked in, --link after the flags. {} when it
// passes, otherwise why not.
static String run_test(Arena *a, String rig, const Program_Dir *place, String name) {
    String program = string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(place->out), STR_ARG(name), EXE);
    String object = {}, built_why = {};
    bool has_c = build_test_c(a, rig, place, name, &object, nullptr, &built_why);
    if (built_why.count) return built_why;
    Array<String> argv = build_command(a, rig, string_cstr(a, place->dir), name, program);
    add_flags(a, &argv, place, name);
    if (has_c) {
        array_add(&argv, str("--link"));
        array_add(&argv, object);
    }
    // No report: what rig build prints is the top-level #runs' alone.
    array_add(&argv, str("--quiet"));
    String build_out = {};
    String why = build_program(a, argv, {}, program, &build_out);
    if (why.count) return why;
    String expected_build_out = read_build_out(a, place, name);
    if (!string_eq(build_out, expected_build_out)) {
        return first_difference(a, "rig build's stdout", expected_build_out, build_out);
    }

    Array<String> command = {};
    array_add(&command, program);
    add_args(a, &command, place, name, false);
    Process_Result ran = {};
    bool started = run_program(a, command, place, name, TIMEOUT, &ran, &why);
    array_free(&command);
    if (!started) return why;
    // A runtime error in a module names its file as rig found it.
    ran.err = with_module_placeholders(a, ran.err, rig_modules, rig_bin_modules, place->project);
    return held_to_expected(a, place, name, &ran);
}

// A program of DIR interpreted by `unit_tests`, bin/unit-tests
// --interpret, given the same .args after `--` (add_args), which must give
// what the compiled program gives, its .build.out first (its top-level
// #runs print it before main starts); or, with a NAME.interp.err, stop
// with that on stderr and 101, having printed its .build.out and the first
// lines of its .out, one at least. With a DIR/NAME.c, its library
// (build_test_c) is loaded, --c-library before the `--`. {} when it
// passes, otherwise why not.
static String interpreted_test(Arena *a, String unit_tests, const Program_Dir *place, String name) {
    String library = {}, built_why = {};
    bool has_c = build_test_c(a, runner_rig, place, name, nullptr, &library, &built_why);
    if (built_why.count) return built_why;
    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--interpret"));
    array_add(&argv, program_file(a, place, name, ".rig"));
    add_flags(a, &argv, place, name);
    if (has_c) {
        array_add(&argv, str("--c-library"));
        array_add(&argv, library);
    }
    add_args(a, &argv, place, name, true);
    Process_Result ran = {};
    String why = {};
    bool started = run_program(a, argv, place, name, INTERPRETED_TIMEOUT, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    // A module's file named as bin/unit-tests's loader found it.
    ran.err = with_module_placeholders(a, ran.err, unit_tests_modules, unit_tests_bin_modules, place->project);

    String build_out = read_build_out(a, place, name);
    String refusal = {};
    if (!os_read_file(a, program_file(a, place, name, ".interp.err"), &refusal)) {
        return held_to_expected(a, place, name, &ran, build_out);
    }
    if (!string_eq(ran.err, refusal)) return first_difference(a, "stderr", refusal, ran.err);
    if (ran.exit_code != 101) {
        return string_printf(a, "exit code " STR_FMT ", expected 101", STR_ARG(exit_code_text(a, ran.exit_code)));
    }
    // The .out alone: the .exit read with it is the compiled run's, and the
    // refusal's status is always 101.
    String expected_out = {};
    s32 unused_exit = 0;
    String unread = read_expected(a, place, name, &expected_out, &unused_exit);
    if (unread.count) return unread;
    // A program that prints nothing compiled would leave the check below
    // nothing to hold its stdout to.
    if (!expected_out.count) return str("its .out is empty: a program with a .interp.err must print a line first");
    // What it printed before it stopped: the .build.out, whole, then the
    // .out's whole lines, from its first, through the one stdout ends in.
    // So a stdout that ends inside a line, or that goes on past the whole
    // .out, differs from them: the program's output before the refusal
    // must come out. One byte of the .out at least, so a stdout that stops
    // after the .build.out is held to the .out's whole first line.
    String whole = string_printf(a, STR_FMT STR_FMT, STR_ARG(build_out), STR_ARG(expected_out));
    s64 end = ran.out.count > build_out.count ? ran.out.count : build_out.count + 1;
    if (end > whole.count) end = whole.count;
    while (end < whole.count && whole.data[end - 1] != '\n') end++;
    String start = string_slice(whole, 0, end);
    if (!string_eq(ran.out, start)) {
        return first_difference(a, "stdout (the .build.out, then the start of the .out)", start, ran.out);
    }
    return {};
}

// `text` written to .build/tests/c-link/NAME, for link_order_test,
// link_not_at_compile_time_test, link_for_rig_test_test, sdk_stdio_test,
// gs_program, gs_init_test, gs_own_parts_test, plain_directories_test,
// tls_callbacks_test, c_stack_cookie_test, c_libraries_test,
// c_stack_overflow_test and library_exit_test: its path, or {} with *why
// set.
static String c_link_file(Arena *a, const char *name, const char *text, String *why) {
    os_make_directory(str(".build/tests/c-link"));
    String path = string_printf(a, ".build/tests/c-link/%s", name);
    if (os_write_file(path, str(text))) return path;
    *why = string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(path), STR_ARG(os_error_message(a)));
    return {};
}

// rig build, in .build/tests/c-link, of a program calling C in five
// --link files: three objects, then two static libraries (c_archive). The
// objects are -first.obj (.o on Linux), whose rig_test_link_first gives
// x * 10, @second.obj, whose rig_test_link_second gives x * 100, and
// third.obj, whose rig_test_link_third gives x * 1000, named by its path
// from the root, starting with '/' (on Windows the current drive's root,
// without its letter). The libraries are one.lib and two.lib (.a), each
// with a member whose rig_test_link_which gives 1 and 2, and another whose
// rig_test_link_only_one or rig_test_link_only_two, which no other file
// has, gives 11 or 22. The program prints first(4), second(5), third(6),
// which(), only_one() and only_two(): 40 500 6000, the first library's
// which, as the linker takes a symbol from the first archive that has it
// and leaves the others (and the member with the other which with them):
// 1, or 2 when `reversed` gives two first, then 11 and 22, from each
// library, whichever comes last. So every --link reaches the linker, a
// static library's too, in the order given (spec 10.1), each object's
// named by a word the linker would read as something else were rig to
// give it as it is: an option ('-', and lld-link's '/') or a file of more
// arguments ('@').
static String link_order_test(Arena *a, String rig, bool reversed) {
    String why = {};
    String first_c = c_link_file(a, "first.c", "int rig_test_link_first(int x) { return x * 10; }\n", &why);
    String second_c = c_link_file(a, "second.c", "int rig_test_link_second(int x) { return x * 100; }\n", &why);
    String third_c = c_link_file(a, "third.c", "int rig_test_link_third(int x) { return x * 1000; }\n", &why);
    String one_c = c_link_file(a, "one.c", "int rig_test_link_which(void) { return 1; }\n", &why);
    String one_only_c = c_link_file(a, "one_only.c", "int rig_test_link_only_one(void) { return 11; }\n", &why);
    String two_c = c_link_file(a, "two.c", "int rig_test_link_which(void) { return 2; }\n", &why);
    String two_only_c = c_link_file(a, "two_only.c", "int rig_test_link_only_two(void) { return 22; }\n", &why);
    c_link_file(a, "order.rig",
                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                "rig_test_link_first :: (x: s32) -> s32 #foreign libc;\n"
                "rig_test_link_second :: (x: s32) -> s32 #foreign libc;\n"
                "rig_test_link_third :: (x: s32) -> s32 #foreign libc;\n"
                "rig_test_link_which :: () -> s32 #foreign libc;\n"
                "rig_test_link_only_one :: () -> s32 #foreign libc;\n"
                "rig_test_link_only_two :: () -> s32 #foreign libc;\n"
                "main :: () {\n"
                "    printf(\"%d %d %d %d %d %d\\n\", rig_test_link_first(4), rig_test_link_second(5),\n"
                "           rig_test_link_third(6), rig_test_link_which(), rig_test_link_only_one(),\n"
                "           rig_test_link_only_two());\n"
                "}\n",
                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, first_c, &clang);
    if (why.count) return why;
#ifdef _WIN32
    const char *library = ".lib";
#else
    const char *library = ".a";
#endif
    // Each file's name as rig, run in .build/tests/c-link, is given it, and
    // its path from here, for clang and c_archive.
    const char *dir = ".build/tests/c-link";
    String first = string_printf(a, "-first%s", OBJ);
    String second = string_printf(a, "@second%s", OBJ);
    String third_path = string_printf(a, "%s/third%s", dir, OBJ);
    // third's path from the root: on Windows its absolute path without the
    // drive's letter and ':', and with '/' for every '\'.
    String third = os_absolute_path(a, third_path);
#ifdef _WIN32
    if (third.count > 2 && third.data[1] == ':') third = string_slice(third, 2, third.count - 2);
    u8 *slashed = (u8 *)arena_alloc(a, (u64)third.count, 1);
    for (s64 i = 0; i < third.count; i++) slashed[i] = third.data[i] == '\\' ? '/' : third.data[i];
    third = {slashed, third.count};
#endif
    String one = string_printf(a, "one%s", library);
    String two = string_printf(a, "two%s", library);
    String one_objects[] = {string_printf(a, "%s/one%s", dir, OBJ), string_printf(a, "%s/one_only%s", dir, OBJ)};
    String two_objects[] = {string_printf(a, "%s/two%s", dir, OBJ), string_printf(a, "%s/two_only%s", dir, OBJ)};
    String first_path = string_printf(a, "%s/" STR_FMT, dir, STR_ARG(first));
    String second_path = string_printf(a, "%s/" STR_FMT, dir, STR_ARG(second));
    why = c_build_step(a, "clang", c_compile_command(a, clang, first_c, "", false, first_path));
    if (!why.count) why = c_build_step(a, "clang", c_compile_command(a, clang, second_c, "", false, second_path));
    if (!why.count) why = c_build_step(a, "clang", c_compile_command(a, clang, third_c, "", false, third_path));
    if (!why.count) why = c_build_step(a, "clang", c_compile_command(a, clang, one_c, "", false, one_objects[0]));
    if (!why.count) why = c_build_step(a, "clang", c_compile_command(a, clang, one_only_c, "", false, one_objects[1]));
    if (!why.count) why = c_build_step(a, "clang", c_compile_command(a, clang, two_c, "", false, two_objects[0]));
    if (!why.count) why = c_build_step(a, "clang", c_compile_command(a, clang, two_only_c, "", false, two_objects[1]));
    if (!why.count) why = c_archive(a, rig, {one_objects, 2, 2}, string_printf(a, "%s/" STR_FMT, dir, STR_ARG(one)));
    if (!why.count) why = c_archive(a, rig, {two_objects, 2, 2}, string_printf(a, "%s/" STR_FMT, dir, STR_ARG(two)));
    if (why.count) return why;

    String executable = string_printf(a, "order%s", EXE);
    String program = string_printf(a, "%s/" STR_FMT, dir, STR_ARG(executable));
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("order.rig"));
    array_add(&argv, str("-o"));
    array_add(&argv, executable);
    array_add(&argv, str("--quiet"));
    String links[] = {first, second, third, reversed ? two : one, reversed ? one : two};
    for (String link : links) {
        array_add(&argv, str("--link"));
        array_add(&argv, link);
    }
    why = build_program(a, argv, str(dir), program);
    if (why.count) return why;
    Array<String> command = {};
    array_add(&command, program);
    Process_Result ran = {};
    bool started = run(a, command, {}, &ran, &why);
    array_free(&command);
    if (!started) return why;
    String expected = str(reversed ? "40 500 6000 2 11 22\n" : "40 500 6000 1 11 22\n");
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != 0 || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(code)), ran.err);
    }
    return {};
}

// rig build, in .build/tests/c-link, of a program whose constant is a
// #run of rig_test_link_first, from the object first_run.obj it is given
// with --link: the #run, in the compiler's interpreter, can't call it
// (spec 7.6, 10.1: a --link file never reaches the interpreter), so rig
// says so and stops, status 1, and links nothing.
static String link_not_at_compile_time_test(Arena *a, String rig) {
    String why = {};
    String c = c_link_file(a, "first_run.c", "int rig_test_link_first(int x) { return x * 10; }\n", &why);
    c_link_file(a, "at_run.rig",
                "rig_test_link_first :: (x: s32) -> s32 #foreign libc;\n"
                "X :: #run rig_test_link_first(4);\n"
                "main :: () { }\n",
                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, c, &clang);
    if (why.count) return why;
    String object = string_printf(a, "first_run%s", OBJ);
    why = c_build_step(a, "clang",
                       c_compile_command(a, clang, c, "", false, string_printf(a, ".build/tests/c-link/" STR_FMT,
                                                                                STR_ARG(object))));
    if (why.count) return why;
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("at_run.rig"));
    array_add(&argv, str("--quiet"));
    array_add(&argv, str("--link"));
    array_add(&argv, object);
    Process_Result ran = {};
    bool started = run(a, argv, str(".build/tests/c-link"), &ran, &why);
    array_free(&argv);
    if (!started) return why;
    String expected = str("at_run.rig:2:6: error: #run failed: runtime error: 'rig_test_link_first' isn't in the C "
                          "library at compile time\n"
                          "    X :: #run rig_test_link_first(4);\n"
                          "         ^\n"
                          "    in #run (at_run.rig:2:6)\n");
    if (!string_eq(ran.err, expected)) return first_difference(a, "stderr", expected, ran.err);
    if (ran.exit_code != 1 || ran.out.count) {
        return string_printf(a, "exit code " STR_FMT " and %lld bytes on stdout, expected 1 and none",
                             STR_ARG(exit_code_text(a, ran.exit_code)), (long long)ran.out.count);
    }
    return {};
}

// rig test, in .build/tests/c-link, of a program whose test calls
// rig_test_link_for_test, from the object for_test.obj (.o on Linux) given
// with --link: the test program links it, as rig build's program would
// (spec 10.1), and the test passes. {} when it does, otherwise why not.
static String link_for_rig_test_test(Arena *a, String rig) {
    String why = {};
    String c = c_link_file(a, "for_test.c", "int rig_test_link_for_test(int x) { return x * 3; }\n", &why);
    c_link_file(a, "linked_test.rig",
                "#import \"Testing\";\n"
                "rig_test_link_for_test :: (x: s32) -> s32 #foreign libc;\n"
                "test_linked :: (t: *Test_State) #test { expect_equal(t, rig_test_link_for_test(14), 42); }\n"
                "main :: () { }\n",
                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, c, &clang);
    if (why.count) return why;
    String object = string_printf(a, "for_test%s", OBJ);
    why = c_build_step(a, "clang",
                       c_compile_command(a, clang, c, "", false, string_printf(a, ".build/tests/c-link/" STR_FMT,
                                                                                STR_ARG(object))));
    if (why.count) return why;
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("test"));
    array_add(&argv, str("linked_test.rig"));
    array_add(&argv, str("--link"));
    array_add(&argv, object);
    Process_Result ran = {};
    bool started = run(a, argv, str(".build/tests/c-link"), &ran, &why);
    array_free(&argv);
    if (!started) return why;
    if (ran.exit_code != 0 || ran.err.count) {
        return with_stderr(a, string_printf(a, "rig test exited with " STR_FMT, STR_ARG(exit_code_text(a, ran.exit_code))),
                           ran.err);
    }
    String expected = str("test_linked ... PASS (1 check)\n\n1 passed, 0 failed, 0 skipped\n");
    if (!string_eq(ran.out, expected)) return first_difference(a, "stdout", expected, ran.out);
    return {};
}

#ifdef _WIN32
// clang's command line for C built against the Windows SDK's headers: the
// C at `source` into `object`, C17 at -O2, every warning an error, for the
// target rig builds for. scripts\get_raylib.bat compiles raylib against the
// same headers, with flags of its own. Hosted, unlike a test's own C
// (c_compile_command): it includes stdio.h, whose inline functions define
// each function of the printf and scanf families it calls, and the options
// function each reads, in the object. A hosted compile has the unwind
// information C has on Windows by default, and its object exports nothing.
static Array<String> sdk_compile_command(String clang, String source, String object) {
    Array<String> argv = {};
    array_add(&argv, clang);
    const char *flags[] = {"-x", "c", "--target=x86_64-pc-windows-msvc", "-std=c17", "-O2", "-Wall", "-Werror", "-c"};
    for (const char *flag : flags) array_add(&argv, str(flag));
    array_add(&argv, source);
    array_add(&argv, str("-o"));
    array_add(&argv, object);
    return argv;
}

// rig build, in .build/tests/c-link, of a program calling printf, sprintf
// and sscanf and C compiled against the Windows SDK's headers
// (sdk_compile_command), which calls printf, snprintf, swscanf and sscanf
// too: sdk_stdio.obj, given with --link, or, when `archived`, the static
// library sdk_stdio.lib holding it (c_archive). The object defines printf,
// snprintf, swscanf, sscanf, __local_stdio_printf_options and
// __local_stdio_scanf_options itself, as COMDATs of selection "any". The
// program's sprintf, which the object doesn't define, takes the runtime's
// windows_stdio.obj, and its 219 functions, into the program too, and so
// the runtime's printf, snprintf, swscanf and sscanf beside the object's:
// the link must keep one copy of each name, not stop with a duplicate
// symbol (spec 10.6).
// The program prints %.0f and %e of 2.5, by its printf and sprintf and by
// C's printf and snprintf, three times: as it starts, after C turns on
// _CRT_INTERNAL_PRINTF_LEGACY_THREE_DIGIT_EXPONENTS (16) through its
// __local_stdio_printf_options, and after Rig turns it off again through
// the same function, declared #foreign. %.0f of 2.5 is 2 each time,
// rounded to even: the start-up set the options a C program starts with
// through whichever copy of the function the linker kept. And %e's
// exponent has three digits on both sides exactly while the bit is on: C
// and the program share one set of options, whichever copy of each
// function each side's call reaches. Then C's swscanf reads a wide
// format's %s as a wide string: the start-up set the scanf family's options
// through the copy of __local_stdio_scanf_options the linker kept too.
// Last, the program's sscanf and C's read two numbers each.
static String sdk_stdio_test(Arena *a, String rig, bool archived) {
    String why = {};
    String c = c_link_file(a, "sdk_stdio.c",
                           "#define _CRT_SECURE_NO_WARNINGS\n"
                           "#include <stdio.h>\n"
                           "\n"
                           "// x by C's printf and snprintf, under the options the program shares.\n"
                           "void rig_test_sdk_print(double x) {\n"
                           "    char text[32];\n"
                           "    int n = snprintf(text, sizeof text, \"%.0f %e\", x, x);\n"
                           "    printf(\"C printf: %.0f %e\\n\", x, x);\n"
                           "    printf(\"C snprintf: %s %d\\n\", text, n);\n"
                           "}\n"
                           "\n"
                           "// A change C makes to the options, which Rig's printf must see too:\n"
                           "// %e's exponent written with three digits.\n"
                           "void rig_test_sdk_three_digit_exponents(void) {\n"
                           "    *__local_stdio_printf_options() |=\n"
                           "        _CRT_INTERNAL_PRINTF_LEGACY_THREE_DIGIT_EXPONENTS;\n"
                           "}\n"
                           "\n"
                           "// What C's swscanf reads a wide format's %s as: a wide string under\n"
                           "// _CRT_INTERNAL_SCANF_LEGACY_WIDE_SPECIFIERS, which the start-up sets,\n"
                           "// narrow bytes without it.\n"
                           "void rig_test_sdk_wide_scan(void) {\n"
                           "    wchar_t text[8] = {0};\n"
                           "    swscanf(L\"abc\", L\"%s\", text);\n"
                           "    printf(\"C swscanf: %s\\n\", text[1] == L'b' ? \"wide\" : \"narrow\");\n"
                           "}\n"
                           "\n"
                           "// The two numbers C's sscanf reads from `text`, as one: a * 100 + b.\n"
                           "int rig_test_sdk_scan(const char *text) {\n"
                           "    int a = 0, b = 0;\n"
                           "    sscanf(text, \"%d %d\", &a, &b);\n"
                           "    return a * 100 + b;\n"
                           "}\n",
                           &why);
    c_link_file(a, "sdk_stdio.rig",
                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                "sprintf :: (buffer: *u8, format: *u8, ..) -> s32 #foreign libc;\n"
                "sscanf :: (text: *u8, format: *u8, ..) -> s32 #foreign libc;\n"
                "__local_stdio_printf_options :: () -> *u64 #foreign libc;\n"
                "rig_test_sdk_print :: (x: float64) #foreign libc;\n"
                "rig_test_sdk_three_digit_exponents :: () #foreign libc;\n"
                "rig_test_sdk_wide_scan :: () #foreign libc;\n"
                "rig_test_sdk_scan :: (text: *u8) -> s32 #foreign libc;\n"
                "show :: () {\n"
                "    printf(\"Rig printf: %.0f %e\\n\", 2.5, 2.5);\n"
                "    buffer : [32]u8;\n"
                "    n := sprintf(buffer.data, \"%.0f %e\", 2.5, 2.5);\n"
                "    printf(\"Rig sprintf: %s %d\\n\", buffer.data, n);\n"
                "    rig_test_sdk_print(2.5);\n"
                "}\n"
                "main :: () {\n"
                "    show();\n"
                "    rig_test_sdk_three_digit_exponents();\n"
                "    show();\n"
                "    options := __local_stdio_printf_options();\n"
                "    options.* &= ~cast(u64) 16;\n"
                "    show();\n"
                "    rig_test_sdk_wide_scan();\n"
                "    a : s32 = 0;\n"
                "    b : s32 = 0;\n"
                "    sscanf(\"12 34\", \"%d %d\", *a, *b);\n"
                "    printf(\"Rig sscanf: %d %d\\n\", a, b);\n"
                "    printf(\"C sscanf: %d\\n\", rig_test_sdk_scan(\"12 34\"));\n"
                "}\n",
                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, c, &clang);
    if (why.count) return why;
    const char *dir = ".build/tests/c-link";
    String object = str("sdk_stdio.obj");
    String object_path = string_printf(a, "%s/" STR_FMT, dir, STR_ARG(object));
    why = c_build_step(a, "clang", sdk_compile_command(clang, c, object_path));
    if (why.count) return why;
    String link = object;
    if (archived) {
        link = str("sdk_stdio.lib");
        why = c_archive(a, rig, {&object_path, 1, 1}, string_printf(a, "%s/" STR_FMT, dir, STR_ARG(link)));
        if (why.count) return why;
    }

    String executable = str(archived ? "sdk_stdio_lib.exe" : "sdk_stdio.exe");
    String program = string_printf(a, "%s/" STR_FMT, dir, STR_ARG(executable));
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("sdk_stdio.rig"));
    array_add(&argv, str("-o"));
    array_add(&argv, executable);
    array_add(&argv, str("--quiet"));
    array_add(&argv, str("--link"));
    array_add(&argv, link);
    why = build_program(a, argv, str(dir), program);
    if (why.count) return why;
    Array<String> command = {};
    array_add(&command, program);
    Process_Result ran = {};
    bool started = run(a, command, {}, &ran, &why);
    array_free(&command);
    if (!started) return why;
    String expected = str("Rig printf: 2 2.500000e+00\n"
                          "Rig sprintf: 2 2.500000e+00 14\n"
                          "C printf: 2 2.500000e+00\n"
                          "C snprintf: 2 2.500000e+00 14\n"
                          "Rig printf: 2 2.500000e+000\n"
                          "Rig sprintf: 2 2.500000e+000 15\n"
                          "C printf: 2 2.500000e+000\n"
                          "C snprintf: 2 2.500000e+000 15\n"
                          "Rig printf: 2 2.500000e+00\n"
                          "Rig sprintf: 2 2.500000e+00 14\n"
                          "C printf: 2 2.500000e+00\n"
                          "C snprintf: 2 2.500000e+00 14\n"
                          "C swscanf: wide\n"
                          "Rig sscanf: 12 34\n"
                          "C sscanf: 1234\n");
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != 0 || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(code)), ran.err);
    }
    return {};
}
#endif

#ifdef _WIN32
// rig build, in .build/tests/c-link, of gs.exe, a program calling C that
// checks stack cookies (spec 10.6), for gs_run_test and gs_cookie_test:
// built the first time one needs it and then kept for the run, as
// fltused_object keeps its object. Its path in *program, and {} when it's
// built, otherwise why not (every later call says the same). Nothing of
// Visual Studio's is used: three files, each given with --link, are built
// by the pinned clang alone.
//   - gs_clang_cl.obj, C compiled as clang-cl compiles it by default, /GS
//     on (clang's -fstack-protector-strong), so a function with an array
//     keeps a copy of __security_cookie in its frame and calls
//     __security_check_cookie with it before it returns.
//     rig_test_gs_sum(n) fills its array of 64 with 0 to n - 1, through a
//     function never inlined, and gives their sum: n = 80 smashes its
//     cookie. rig_test_gs_cookie gives the cookie, and
//     rig_test_gs_init_cookie says whether __security_init_cookie keeps a
//     cookie that is set and sets one that is still the default,
//     0x2B992DDFA232, to 48 bits of its own, neither 0 nor the default.
//   - gs_cl_shaped.obj, assembly shaped as cl.exe /O2 compiles C under its
//     default /GS, for what only cl.exe's code calls: __GSHandlerCheck,
//     the language handler of each frame with a cookie, which checks it as
//     an exception passes the frame, in cl.exe's three shapes (a plain
//     frame, one with a frame pointer, and one aligned to 64 bytes, its
//     cookie above the aligned base or below it);
//     __GSHandlerCheck_SEH, a __try's, which checks it and then has
//     ucrtbase.dll's __C_specific_handler find the __except, or run the
//     __finally as the exception unwinds the frame, in a frame with one
//     __try and in one with two, whose cookie's data follows both; and
//     __report_rangecheckfailure, which cl.exe calls when an index it
//     checks is outside its array. Each frame keeps a function's result in
//     rax, or xmm0, across __security_check_cookie, as cl.exe's do, and
//     can flip a bit of its cookie, a smash: the low one, or, in two of
//     them, bit 40, which a check of the low 32 bits alone would miss.
//   - gs_driver.obj, a test's own C (c_compile_command), with no stack
//     protector. It raises an exception through those frames and catches
//     it outside them, in a __try whose filter has its __except handle it;
//     when the frame's cookie was smashed, that filter first prints "outer
//     filter ran", flushed. It gives the cl.exe __try its filter, which
//     prints "filter ran", flushed. It calls each check that ends the
//     program in a __try with __except (1). And it asks the system whether
//     the runtime's functions have unwind information.
// gs.rig runs the scenario its argument names (gs_run_test): "ok", the
// checks passing, "cookie", the cookie in hex, or a smash, which registers
// an exit handler that prints "exit handler ran", prints "before",
// flushed, and "unflushed", left in stdout's buffer, smashes a cookie (or
// calls the range check with an index outside it), and then would print
// "after". A failed check that ended the program by way of exit would run
// the handler and flush "unflushed"; one that raised an exception would
// be caught by an __except and print "after"; and one that let the
// cl.exe __try's filter, or the filter outside a smashed frame, run before
// it would print "filter ran" or "outer filter ran".
// clang-cl, as cl.exe does, adds the flags in the CL and _CL_ environment
// variables to its command line: CL=/GS- would turn off the protector this
// tests. So both are unset for clang-cl, and put back after, for the
// building job's programs alone (variable_set).
static String gs_program_build(Arena *a, String rig, String *program) {
    String why = {};
    String clang_cl_c =
        c_link_file(a, "gs_clang_cl.c",
                    "// clang-cl's defaults: /GS is on, so each function with an array gets a cookie.\n"
                    "extern unsigned long long __security_cookie;\n"
                    "void __security_init_cookie(void);\n"
                    "\n"
                    "// 0 to n - 1 into b, past its end when n is larger. Never inlined, so\n"
                    "// the caller's array stays in its frame.\n"
                    "__declspec(noinline) static void fill(volatile char *b, int n) {\n"
                    "    for (int i = 0; i < n; i++) b[i] = (char)i;\n"
                    "}\n"
                    "\n"
                    "// The sum of 0 to n - 1, by way of an array of 64, whose frame's\n"
                    "// cookie is checked before it returns: n = 80 smashes it.\n"
                    "int rig_test_gs_sum(int n) {\n"
                    "    char b[64];\n"
                    "    fill(b, n);\n"
                    "    int sum = 0;\n"
                    "    for (int i = 0; i < n && i < 64; i++) sum += b[i];\n"
                    "    return sum;\n"
                    "}\n"
                    "\n"
                    "unsigned long long rig_test_gs_cookie(void) {\n"
                    "    return __security_cookie;\n"
                    "}\n"
                    "\n"
                    "// 1 when __security_init_cookie keeps the cookie, which is set, and\n"
                    "// sets the default one to 48 bits of its own, neither 0 nor the\n"
                    "// default. The program's cookie is put back before this returns: no\n"
                    "// frame holds a copy of it meanwhile, as this function has no array,\n"
                    "// and so no cookie, and its callers, Rig's and the start-up, none.\n"
                    "int rig_test_gs_init_cookie(void) {\n"
                    "    unsigned long long first = __security_cookie;\n"
                    "    __security_init_cookie();\n"
                    "    int kept = __security_cookie == first;\n"
                    "    __security_cookie = 0x2B992DDFA232ull;\n"
                    "    __security_init_cookie();\n"
                    "    unsigned long long set = __security_cookie;\n"
                    "    __security_cookie = first;\n"
                    "    return kept && set != 0x2B992DDFA232ull && set != 0 && (set >> 48) == 0;\n"
                    "}\n",
                    &why);
    String cl_shaped_s = c_link_file(
        a, "gs_cl_shaped.s",
        "# Shaped as cl.exe /O2 compiles C under its default /GS: each frame\n"
        "# keeps __security_cookie XORed with its stack pointer (or its frame\n"
        "# pointer) and checks it before it returns, and names __GSHandlerCheck,\n"
        "# or __GSHandlerCheck_SEH with a __try, as its language handler, whose\n"
        "# data says where the cookie is. So Rig's runtime's handlers are tested\n"
        "# without Visual Studio. A nonzero smash flips a bit of the cookie\n"
        "# before f is called, as an overrun would change it: its low bit, or,\n"
        "# in rig_test_cl_frame and rig_test_cl_try, bit 40, which a check of\n"
        "# the low 32 bits alone would miss.\n"
        "    .text\n"
        "\n"
        "# int rig_test_cl_frame(int (*f)(void), int smash): a plain frame. Its\n"
        "# handler data is the cookie's offset from the frame. f's result stays\n"
        "# in eax across the check.\n"
        "    .globl rig_test_cl_frame\n"
        "    .def rig_test_cl_frame; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_frame\n"
        "rig_test_cl_frame:\n"
        "    subq $0x58, %rsp\n"
        "    .seh_stackalloc 0x58\n"
        "    .seh_endprologue\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, 0x48(%rsp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    btcq $40, 0x48(%rsp)\n"
        "1:  callq *%rcx\n"
        "    movq 0x48(%rsp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0x58, %rsp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 0x48\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# double rig_test_cl_frame_double(double (*f)(void)): the same frame,\n"
        "# f's result staying in xmm0 across the check.\n"
        "    .globl rig_test_cl_frame_double\n"
        "    .def rig_test_cl_frame_double; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_frame_double\n"
        "rig_test_cl_frame_double:\n"
        "    subq $0x58, %rsp\n"
        "    .seh_stackalloc 0x58\n"
        "    .seh_endprologue\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, 0x48(%rsp)\n"
        "    callq *%rcx\n"
        "    movq 0x48(%rsp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0x58, %rsp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 0x48\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# int rig_test_cl_framed(int (*f)(void), int smash): a frame with rbp as\n"
        "# its frame pointer, 0x20 above the stack pointer, as a function with\n"
        "# _alloca has. The cookie is XORed with rbp, at 0x28(%rbp); the frame\n"
        "# the handler is given is rbp - 0x20, so the data is 0x48 again.\n"
        "    .globl rig_test_cl_framed\n"
        "    .def rig_test_cl_framed; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_framed\n"
        "rig_test_cl_framed:\n"
        "    pushq %rbp\n"
        "    .seh_pushreg %rbp\n"
        "    subq $0x50, %rsp\n"
        "    .seh_stackalloc 0x50\n"
        "    leaq 0x20(%rsp), %rbp\n"
        "    .seh_setframe %rbp, 0x20\n"
        "    .seh_endprologue\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rbp, %rax\n"
        "    movq %rax, 0x28(%rbp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    xorq $1, 0x28(%rbp)\n"
        "1:  callq *%rcx\n"
        "    movq 0x28(%rbp), %rcx\n"
        "    xorq %rbp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    leaq 0x30(%rbp), %rsp\n"
        "    popq %rbp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 0x48\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# int rig_test_cl_aligned(int (*f)(void), int smash): a frame with a\n"
        "# local aligned to 64 bytes, reached through rbp, which isn't a frame\n"
        "# pointer the unwind information names. The cookie is XORed with rsp,\n"
        "# at 0x40(%rbp). The data is 0x40 with flag 4, alignment, then where\n"
        "# rbp is from the frame before it is aligned, 0x60, and the alignment.\n"
        "    .globl rig_test_cl_aligned\n"
        "    .def rig_test_cl_aligned; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_aligned\n"
        "rig_test_cl_aligned:\n"
        "    pushq %rbp\n"
        "    .seh_pushreg %rbp\n"
        "    subq $0xb0, %rsp\n"
        "    .seh_stackalloc 0xb0\n"
        "    .seh_endprologue\n"
        "    leaq 0x60(%rsp), %rbp\n"
        "    andq $-0x40, %rbp\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, 0x40(%rbp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    xorq $1, 0x40(%rbp)\n"
        "1:  callq *%rcx\n"
        "    movq 0x40(%rbp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0xb0, %rsp\n"
        "    popq %rbp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 0x44, 0x60, 0x40\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# int rig_test_cl_aligned_below(int (*f)(void), int smash): the same\n"
        "# shape, rbp 0x80 above the stack pointer before it is aligned, with\n"
        "# the cookie below it, at -0x10(%rbp). The offset is signed, as in\n"
        "# Visual Studio's handler: -0x10 with flag 4, 0xfffffff4.\n"
        "    .globl rig_test_cl_aligned_below\n"
        "    .def rig_test_cl_aligned_below; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_aligned_below\n"
        "rig_test_cl_aligned_below:\n"
        "    pushq %rbp\n"
        "    .seh_pushreg %rbp\n"
        "    subq $0xb0, %rsp\n"
        "    .seh_stackalloc 0xb0\n"
        "    .seh_endprologue\n"
        "    leaq 0x80(%rsp), %rbp\n"
        "    andq $-0x40, %rbp\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, -0x10(%rbp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    xorq $1, -0x10(%rbp)\n"
        "1:  callq *%rcx\n"
        "    movq -0x10(%rbp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0xb0, %rsp\n"
        "    popq %rbp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 0xfffffff4, 0x80, 0x40\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# int rig_test_cl_try(int (*f)(void), int smash, int inside): a frame\n"
        "# with a __try, whose __except, its filter rig_test_cl_filter, gives -1.\n"
        "# With inside, f is called in the __try, and the nop after the call\n"
        "# keeps its return address, the frame's ControlPc, which\n"
        "# __C_specific_handler looks up in the scope table, inside the scope;\n"
        "# otherwise f is called after it. The data is the scope table, one\n"
        "# scope (its start, its end, its filter and the __except's start), then\n"
        "# 0x70 with flag 1: __C_specific_handler is called while an exception\n"
        "# is dispatched, not while it unwinds.\n"
        "    .globl rig_test_cl_try\n"
        "    .def rig_test_cl_try; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_try\n"
        "rig_test_cl_try:\n"
        "    subq $0x88, %rsp\n"
        "    .seh_stackalloc 0x88\n"
        "    .seh_endprologue\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, 0x70(%rsp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    btcq $40, 0x70(%rsp)\n"
        "1:  testl %r8d, %r8d\n"
        "    je 2f\n"
        ".Ltry_begin:\n"
        "    callq *%rcx\n"
        "    nop\n"
        ".Ltry_end:\n"
        "    jmp 3f\n"
        "2:  callq *%rcx\n"
        "    jmp 3f\n"
        ".Lexcept:\n"
        "    movl $-1, %eax\n"
        "3:  movq 0x70(%rsp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0x88, %rsp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck_SEH, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 1\n"
        "    .long .Ltry_begin@IMGREL\n"
        "    .long .Ltry_end@IMGREL\n"
        "    .long rig_test_cl_filter@IMGREL\n"
        "    .long .Lexcept@IMGREL\n"
        "    .long 0x71\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# int rig_test_cl_try_second(int (*f)(void), int smash): the same\n"
        "# frame with two __try blocks, one after the other, whose __except\n"
        "# gives -1. The first one's body is a nop, so f is never called from\n"
        "# it; f is called in the second. The data is the scope table, two\n"
        "# scopes, the first one's first, then 0x70 with flag 1, as\n"
        "# rig_test_cl_try's: so the cookie's data is found after every scope.\n"
        "    .globl rig_test_cl_try_second\n"
        "    .def rig_test_cl_try_second; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_try_second\n"
        "rig_test_cl_try_second:\n"
        "    subq $0x88, %rsp\n"
        "    .seh_stackalloc 0x88\n"
        "    .seh_endprologue\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, 0x70(%rsp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    xorq $1, 0x70(%rsp)\n"
        "1:\n"
        ".Ltry_first_begin:\n"
        "    nop\n"
        ".Ltry_first_end:\n"
        "    nop\n"
        ".Ltry_second_begin:\n"
        "    callq *%rcx\n"
        "    nop\n"
        ".Ltry_second_end:\n"
        "    jmp 3f\n"
        ".Lexcept_second:\n"
        "    movl $-1, %eax\n"
        "3:  movq 0x70(%rsp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0x88, %rsp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck_SEH, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 2\n"
        "    .long .Ltry_first_begin@IMGREL\n"
        "    .long .Ltry_first_end@IMGREL\n"
        "    .long rig_test_cl_filter@IMGREL\n"
        "    .long .Lexcept_second@IMGREL\n"
        "    .long .Ltry_second_begin@IMGREL\n"
        "    .long .Ltry_second_end@IMGREL\n"
        "    .long rig_test_cl_filter@IMGREL\n"
        "    .long .Lexcept_second@IMGREL\n"
        "    .long 0x71\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# int rig_test_cl_finally(int (*f)(void), int smash): a frame with a\n"
        "# __try whose __finally sets rig_test_finally_ran. f is called in the\n"
        "# __try, the nop after the call keeping its return address inside the\n"
        "# scope. The __finally's body is copied after the __try, for when f\n"
        "# returns, and is a function of its own, .Lfinally, for when an\n"
        "# exception unwinds the frame. The data is the scope table, one scope\n"
        "# (its start, its end, that function, and 0, as it has no __except),\n"
        "# then 0x62 with flag 2: __C_specific_handler is called while an\n"
        "# exception unwinds, to run the __finally, not while it is dispatched.\n"
        "    .globl rig_test_cl_finally\n"
        "    .def rig_test_cl_finally; .scl 2; .type 32; .endef\n"
        "    .seh_proc rig_test_cl_finally\n"
        "rig_test_cl_finally:\n"
        "    subq $0x78, %rsp\n"
        "    .seh_stackalloc 0x78\n"
        "    .seh_endprologue\n"
        "    movq __security_cookie(%rip), %rax\n"
        "    xorq %rsp, %rax\n"
        "    movq %rax, 0x60(%rsp)\n"
        "    testl %edx, %edx\n"
        "    je 1f\n"
        "    xorq $1, 0x60(%rsp)\n"
        "1:\n"
        ".Lfinally_begin:\n"
        "    callq *%rcx\n"
        "    nop\n"
        ".Lfinally_end:\n"
        "    movl $1, rig_test_finally_ran(%rip)\n"
        "    movq 0x60(%rsp), %rcx\n"
        "    xorq %rsp, %rcx\n"
        "    callq __security_check_cookie\n"
        "    addq $0x78, %rsp\n"
        "    retq\n"
        "    .seh_handler __GSHandlerCheck_SEH, @unwind, @except\n"
        "    .seh_handlerdata\n"
        "    .long 1\n"
        "    .long .Lfinally_begin@IMGREL\n"
        "    .long .Lfinally_end@IMGREL\n"
        "    .long .Lfinally@IMGREL\n"
        "    .long 0\n"
        "    .long 0x62\n"
        "    .text\n"
        "    .seh_endproc\n"
        "\n"
        "# The __finally, which __C_specific_handler calls as an exception\n"
        "# unwinds rig_test_cl_finally's frame, given that the frame ends\n"
        "# abnormally and where it is.\n"
        ".Lfinally:\n"
        "    movl $1, rig_test_finally_ran(%rip)\n"
        "    retq\n"
        "\n"
        "# int rig_test_cl_range(int i): i, checked against an array of 16, as\n"
        "# cl.exe checks an index it can't prove in bounds.\n"
        "    .globl rig_test_cl_range\n"
        "    .def rig_test_cl_range; .scl 2; .type 32; .endef\n"
        "rig_test_cl_range:\n"
        "    cmpl $16, %ecx\n"
        "    jae 1f\n"
        "    movl %ecx, %eax\n"
        "    retq\n"
        "1:  jmp __report_rangecheckfailure\n",
        &why);
    String driver_c =
        c_link_file(a, "gs_driver.c",
                    "// kernel32's.\n"
                    "void RaiseException(unsigned long code, unsigned long flags, unsigned long count,\n"
                    "                    const unsigned long long *arguments);\n"
                    "\n"
                    "int rig_test_cl_frame(int (*f)(void), int smash);\n"
                    "double rig_test_cl_frame_double(double (*f)(void));\n"
                    "int rig_test_cl_framed(int (*f)(void), int smash);\n"
                    "int rig_test_cl_aligned(int (*f)(void), int smash);\n"
                    "int rig_test_cl_aligned_below(int (*f)(void), int smash);\n"
                    "int rig_test_cl_try(int (*f)(void), int smash, int inside);\n"
                    "int rig_test_cl_try_second(int (*f)(void), int smash);\n"
                    "int rig_test_cl_finally(int (*f)(void), int smash);\n"
                    "int rig_test_cl_range(int i);\n"
                    "int rig_test_gs_sum(int n);\n"
                    "\n"
                    "// The C library's.\n"
                    "int printf(const char *format, ...);\n"
                    "int fflush(void *stream);\n"
                    "\n"
                    "// Set by rig_test_cl_finally's __finally.\n"
                    "int rig_test_finally_ran;\n"
                    "\n"
                    "// kernel32's: the entry of the image's .pdata whose function holds pc,\n"
                    "// or 0 when none does, a function without unwind information.\n"
                    "void *RtlLookupFunctionEntry(unsigned long long pc, unsigned long long *image_base, void *history);\n"
                    "\n"
                    "// The runtime's.\n"
                    "void __security_init_cookie(void);\n"
                    "void __security_check_cookie(unsigned long long cookie);\n"
                    "int __GSHandlerCheck(void *record, void *frame, void *context, void *dc);\n"
                    "int __GSHandlerCheck_SEH(void *record, void *frame, void *context, void *dc);\n"
                    "\n"
                    "static int raise_it(void) {\n"
                    "    RaiseException(0xE0000001, 0, 0, 0);\n"
                    "    return 0;\n"
                    "}\n"
                    "\n"
                    "static int forty_two(void) {\n"
                    "    return 42;\n"
                    "}\n"
                    "\n"
                    "static double two_and_a_half(void) {\n"
                    "    return 2.5;\n"
                    "}\n"
                    "\n"
                    "int rig_test_cl_value(void) {\n"
                    "    return rig_test_cl_frame(forty_two, 0);\n"
                    "}\n"
                    "\n"
                    "double rig_test_cl_value_double(void) {\n"
                    "    return rig_test_cl_frame_double(two_and_a_half);\n"
                    "}\n"
                    "\n"
                    "// rig_test_through's filter, which has its __except handle the\n"
                    "// exception. With smash it says it ran, flushed, which it never may:\n"
                    "// the smashed frame's cookie is checked as the exception is\n"
                    "// dispatched, before a filter outside the frame runs.\n"
                    "static int outer_filter(int smash) {\n"
                    "    if (smash) {\n"
                    "        printf(\"outer filter ran\\n\");\n"
                    "        fflush(0);\n"
                    "    }\n"
                    "    return 1;\n"
                    "}\n"
                    "\n"
                    "// 1 when an exception raised in a cl.exe frame of the shape asked for\n"
                    "// (0 plain, 1 with a frame pointer, 2 aligned, 3 with a __try it\n"
                    "// passes, 4 aligned with its cookie below the aligned base, 5 with a\n"
                    "// __try and __finally) is caught here, outside it; 0 when none is.\n"
                    "int rig_test_through(int shape, int smash) {\n"
                    "    __try {\n"
                    "        if (shape == 0) {\n"
                    "            rig_test_cl_frame(raise_it, smash);\n"
                    "        } else if (shape == 1) {\n"
                    "            rig_test_cl_framed(raise_it, smash);\n"
                    "        } else if (shape == 2) {\n"
                    "            rig_test_cl_aligned(raise_it, smash);\n"
                    "        } else if (shape == 3) {\n"
                    "            rig_test_cl_try(raise_it, smash, 0);\n"
                    "        } else if (shape == 4) {\n"
                    "            rig_test_cl_aligned_below(raise_it, smash);\n"
                    "        } else {\n"
                    "            rig_test_cl_finally(raise_it, smash);\n"
                    "        }\n"
                    "        return 0;\n"
                    "    } __except (outer_filter(smash)) {\n"
                    "        return 1;\n"
                    "    }\n"
                    "}\n"
                    "\n"
                    "// 1 when an exception raised in a cl.exe frame with a __try and\n"
                    "// __finally is caught here, outside it, and the __finally ran as the\n"
                    "// exception unwound the frame; 0 otherwise.\n"
                    "int rig_test_cl_unwound(void) {\n"
                    "    rig_test_finally_ran = 0;\n"
                    "    return rig_test_through(5, 0) == 1 && rig_test_finally_ran == 1;\n"
                    "}\n"
                    "\n"
                    "// 1 when each of the runtime's /GS functions that has a frame has\n"
                    "// unwind information, so the system, and a debugger, can walk the\n"
                    "// stack through it.\n"
                    "int rig_test_gs_unwind_info(void) {\n"
                    "    unsigned long long base;\n"
                    "    return RtlLookupFunctionEntry((unsigned long long)__security_init_cookie, &base, 0) &&\n"
                    "           RtlLookupFunctionEntry((unsigned long long)__security_check_cookie, &base, 0) &&\n"
                    "           RtlLookupFunctionEntry((unsigned long long)__GSHandlerCheck, &base, 0) &&\n"
                    "           RtlLookupFunctionEntry((unsigned long long)__GSHandlerCheck_SEH, &base, 0);\n"
                    "}\n"
                    "\n"
                    "// rig_test_cl_try's filter, which __C_specific_handler calls with the\n"
                    "// exception's pointers and the frame as the exception is dispatched:\n"
                    "// it says it ran, flushed, so that a program ended at once after it\n"
                    "// shows it, and has the __except handle the exception.\n"
                    "int rig_test_cl_filter(void *pointers, void *frame) {\n"
                    "    (void)pointers;\n"
                    "    (void)frame;\n"
                    "    printf(\"filter ran\\n\");\n"
                    "    fflush(0);\n"
                    "    return 1;\n"
                    "}\n"
                    "\n"
                    "// -1 when the cl.exe frame's own __except handles an exception raised\n"
                    "// inside its __try (with second, the second __try of a frame with\n"
                    "// two); 1 when it is caught here instead. With smash, the frame's\n"
                    "// cookie is checked before its filter runs.\n"
                    "int rig_test_cl_handled(int smash, int second) {\n"
                    "    __try {\n"
                    "        if (second) return rig_test_cl_try_second(raise_it, smash);\n"
                    "        return rig_test_cl_try(raise_it, smash, 1);\n"
                    "    } __except (1) {\n"
                    "        return 1;\n"
                    "    }\n"
                    "}\n"
                    "\n"
                    "// rig_test_cl_range(i) and rig_test_gs_sum(n) in a __try whose\n"
                    "// __except (1) handles an exception their check raises, as a\n"
                    "// program's own may: 1 when one is caught, 0 when they return. A\n"
                    "// failed check ends the program at once all the same.\n"
                    "int rig_test_cl_range_guarded(int i) {\n"
                    "    __try {\n"
                    "        rig_test_cl_range(i);\n"
                    "        return 0;\n"
                    "    } __except (1) {\n"
                    "        return 1;\n"
                    "    }\n"
                    "}\n"
                    "\n"
                    "int rig_test_gs_sum_guarded(int n) {\n"
                    "    __try {\n"
                    "        rig_test_gs_sum(n);\n"
                    "        return 0;\n"
                    "    } __except (1) {\n"
                    "        return 1;\n"
                    "    }\n"
                    "}\n",
                    &why);
    c_link_file(a, "gs.rig",
                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                "fflush :: (stream: *void) -> s32 #foreign libc;\n"
                "rig_test_gs_sum :: (n: s32) -> s32 #foreign libc;\n"
                "rig_test_gs_cookie :: () -> u64 #foreign libc;\n"
                "rig_test_gs_init_cookie :: () -> s32 #foreign libc;\n"
                "rig_test_cl_value :: () -> s32 #foreign libc;\n"
                "rig_test_cl_value_double :: () -> float64 #foreign libc;\n"
                "rig_test_through :: (shape: s32, smash: s32) -> s32 #foreign libc;\n"
                "rig_test_cl_handled :: (smash: s32, second: s32) -> s32 #foreign libc;\n"
                "rig_test_cl_unwound :: () -> s32 #foreign libc;\n"
                "rig_test_gs_unwind_info :: () -> s32 #foreign libc;\n"
                "rig_test_cl_range :: (i: s32) -> s32 #foreign libc;\n"
                "rig_test_cl_range_guarded :: (i: s32) -> s32 #foreign libc;\n"
                "rig_test_gs_sum_guarded :: (n: s32) -> s32 #foreign libc;\n"
                "atexit :: (f: () #c_call) -> s32 #foreign libc;\n"
                "\n"
                "exit_handler :: () #c_call {\n"
                "    printf(\"exit handler ran\\n\");\n"
                "    fflush(null);\n"
                "}\n"
                "\n"
                "yes :: (b: bool) -> *u8 { if b { return \"yes\"; } return \"no\"; }\n"
                "caught :: (shape: s32) -> *u8 { if rig_test_through(shape, 0) == 1 { return \"caught\"; } "
                "return \"missed\"; }\n"
                "handled :: (second: s32) -> *u8 {\n"
                "    r := rig_test_cl_handled(0, second);\n"
                "    if r == -1 { return \"handled\"; }\n"
                "    if r == 1 { return \"caught\"; }\n"
                "    return \"missed\";\n"
                "}\n"
                "\n"
                "main :: () {\n"
                "    scenario := __command_line_arguments[1];\n"
                "    if scenario == \"ok\" {\n"
                "        printf(\"clang-cl /GS: sum %d\\n\", rig_test_gs_sum(10));\n"
                "        cookie := rig_test_gs_cookie();\n"
                "        printf(\"the stack cookie is set: %s\\n\", yes(cookie != 0x2B992DDFA232 && cookie != 0));\n"
                "        printf(\"__security_init_cookie keeps a set cookie and sets a default one: %s\\n\",\n"
                "               yes(rig_test_gs_init_cookie() == 1));\n"
                "        printf(\"cl.exe frame: %d and %g come back through the check\\n\", rig_test_cl_value(),\n"
                "               rig_test_cl_value_double());\n"
                "        printf(\"cl.exe frame: an exception passes it: %s\\n\", caught(0));\n"
                "        printf(\"cl.exe frame with a frame pointer: an exception passes it: %s\\n\", caught(1));\n"
                "        printf(\"cl.exe frame aligned to 64 bytes: an exception passes it: %s\\n\", caught(2));\n"
                "        printf(\"cl.exe frame with its cookie below the aligned base: an exception passes it: %s\\n\",\n"
                "               caught(4));\n"
                "        printf(\"cl.exe __try: an exception inside it: %s\\n\", handled(0));\n"
                "        printf(\"cl.exe __try: an exception passing it: %s\\n\", caught(3));\n"
                "        printf(\"cl.exe frame with two __try blocks: an exception inside the second: %s\\n\",\n"
                "               handled(1));\n"
                "        printf(\"cl.exe __try/__finally: an exception passing it runs the __finally: %s\\n\",\n"
                "               yes(rig_test_cl_unwound() == 1));\n"
                "        printf(\"cl.exe range check: %d\\n\", rig_test_cl_range(3));\n"
                "        printf(\"the runtime's /GS functions have unwind information: %s\\n\",\n"
                "               yes(rig_test_gs_unwind_info() == 1));\n"
                "        return;\n"
                "    }\n"
                "    if scenario == \"cookie\" {\n"
                "        printf(\"%llx\\n\", rig_test_gs_cookie());\n"
                "        return;\n"
                "    }\n"
                "    atexit(exit_handler);\n"
                "    printf(\"before\\n\");\n"
                "    fflush(null);\n"
                "    printf(\"unflushed\\n\");\n"
                "    if scenario == \"smash_c\" {\n"
                "        rig_test_gs_sum_guarded(80);\n"
                "    } else if scenario == \"smash_frame\" {\n"
                "        rig_test_through(0, 1);\n"
                "    } else if scenario == \"smash_framed\" {\n"
                "        rig_test_through(1, 1);\n"
                "    } else if scenario == \"smash_aligned\" {\n"
                "        rig_test_through(2, 1);\n"
                "    } else if scenario == \"smash_try\" {\n"
                "        rig_test_through(3, 1);\n"
                "    } else if scenario == \"smash_try_inside\" {\n"
                "        rig_test_cl_handled(1, 0);\n"
                "    } else if scenario == \"smash_try_second\" {\n"
                "        rig_test_cl_handled(1, 1);\n"
                "    } else if scenario == \"smash_aligned_below\" {\n"
                "        rig_test_through(4, 1);\n"
                "    } else if scenario == \"smash_finally\" {\n"
                "        rig_test_through(5, 1);\n"
                "    } else if scenario == \"range\" {\n"
                "        rig_test_cl_range_guarded(16);\n"
                "    }\n"
                "    printf(\"after\\n\");\n"
                "}\n",
                &why);
    String clang = {};
    if (!why.count) why = clang_for(a, clang_cl_c, &clang);
    const char *dir = ".build/tests/c-link";
    String clang_cl_object = str(".build/tests/c-link/gs_clang_cl.obj");
    if (!why.count) {
        Array<String> argv = {};
        array_add(&argv, clang);
        const char *flags[] = {"--driver-mode=cl", "-nologo", "-c", "-O2", "-TC"};
        for (const char *flag : flags) array_add(&argv, str(flag));
        array_add(&argv, clang_cl_c);
        array_add(&argv, string_printf(a, "-Fo" STR_FMT, STR_ARG(clang_cl_object)));
        Saved_Variable saved[2] = {variable_saved(a, "CL"), variable_saved(a, "_CL_")};
        for (const Saved_Variable &variable : saved) variable_set(a, variable.name, nullptr);
        why = c_build_step(a, "clang-cl", argv);
        for (const Saved_Variable &variable : saved) variable_restore(a, &variable);
    }
    if (!why.count) {
        Array<String> argv = {};
        array_add(&argv, clang);
        const char *flags[] = {"--target=x86_64-pc-windows-msvc", "-x", "assembler", "-c"};
        for (const char *flag : flags) array_add(&argv, str(flag));
        array_add(&argv, cl_shaped_s);
        array_add(&argv, str("-o"));
        array_add(&argv, str(".build/tests/c-link/gs_cl_shaped.obj"));
        why = c_build_step(a, "clang", argv);
    }
    if (!why.count) {
        why = c_build_step(a, "clang",
                           c_compile_command(a, clang, driver_c, "", false, str(".build/tests/c-link/gs_driver.obj")));
    }
    if (!why.count) {
        String path = string_printf(a, "%s/gs.exe", dir);
        Array<String> argv = {};
        array_add(&argv, rig);
        const char *words[] = {"build", "gs.rig", "-o", "gs.exe", "--quiet", "--link", "gs_clang_cl.obj",
                               "--link", "gs_cl_shaped.obj", "--link", "gs_driver.obj"};
        for (const char *word : words) array_add(&argv, str(word));
        why = build_program(a, argv, str(dir), path);
        if (!why.count) *program = path;
    }
    return why;
}

// gs.exe, built the first time a test needs it (gs_program_build) and then
// kept for the run, under runner_lock, its path and the reason it failed in
// runner_arena, as the first job's own arena goes.
static String gs_program(Arena *a, String rig, String *program) {
    static String built_program, failure;
    static bool built = false;
    lsp_lock(runner_lock);
    if (!built) {
        built = true;
        String path = {};
        String why = gs_program_build(a, rig, &path);
        built_program = string_copy(&runner_arena, path);
        failure = string_copy(&runner_arena, why);
    }
    *program = built_program;
    String result = failure;
    lsp_unlock(runner_lock);
    return result;
}

// `program` SCENARIO run as a debuggee of the runner's own
// (DEBUG_ONLY_THIS_PROCESS), its standard streams NUL, for the code its
// failed check gave __fastfail: the system reports a fail-fast to the
// process's debugger as exception 0xC0000409, STATUS_STACK_BUFFER_OVERRUN,
// whose first parameter is the code, before it ends the process with that
// status. Every exception goes back to the program unhandled, as if no
// debugger were there, but a breakpoint, such as the one the system stops
// a new debuggee at, which is passed over. {} with *code set when the
// program ends with 0xC0000409 after reporting one, otherwise why not.
static String fast_fail_code(Arena *a, String program, const char *scenario, u64 *code) {
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
    HANDLE null_device = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                     OPEN_EXISTING, 0, nullptr);
    if (null_device == INVALID_HANDLE_VALUE) return str("couldn't open NUL");
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = startup.hStdOutput = startup.hStdError = null_device;
    String path = os_absolute_path(a, program);
    Array<u8> line = {};
    append_quoted(&line, path);
    array_add(&line, (u8)' ');
    for (const char *c = scenario; *c; c++) array_add(&line, (u8)*c);
    wchar_t *command_line = to_wide(a, {line.data, line.count});
    array_free(&line);
    PROCESS_INFORMATION process = {};
    BOOL started = CreateProcessW(to_wide(a, path), command_line, nullptr, nullptr, TRUE, DEBUG_ONLY_THIS_PROCESS,
                                  nullptr, nullptr, &startup, &process);
    CloseHandle(null_device);
    if (!started) {
        return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(program), STR_ARG(os_error_message(a)));
    }
    CloseHandle(process.hThread);
    bool reported = false, timed_out = false;
    DWORD status = 0;
    u64 deadline = GetTickCount64() + (u64)TIMEOUT * 1000;
    for (;;) {
        DEBUG_EVENT event = {};
        if (!WaitForDebugEvent(&event, 1000)) {
            if (!timed_out && GetTickCount64() > deadline) {
                timed_out = true;
                TerminateProcess(process.hProcess, 1);
            }
            continue;
        }
        DWORD answer = DBG_CONTINUE;
        if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && event.u.CreateProcessInfo.hFile) {
            CloseHandle(event.u.CreateProcessInfo.hFile);
        } else if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && event.u.LoadDll.hFile) {
            CloseHandle(event.u.LoadDll.hFile);
        } else if (event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
            const EXCEPTION_RECORD &record = event.u.Exception.ExceptionRecord;
            if (record.ExceptionCode == 0xC0000409 && record.NumberParameters >= 1 && !reported) {
                *code = (u64)record.ExceptionInformation[0];
                reported = true;
            }
            // Breakpoints, the system's first among them, are passed over.
            if (record.ExceptionCode != EXCEPTION_BREAKPOINT) answer = DBG_EXCEPTION_NOT_HANDLED;
        }
        bool ended = event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT;
        if (ended) status = event.u.ExitProcess.dwExitCode;
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, answer);
        if (ended) break;
    }
    CloseHandle(process.hProcess);
    if (timed_out) return string_printf(a, STR_FMT " took longer than %d seconds", STR_ARG(program), TIMEOUT);
    if (!reported) return str("no fail-fast was reported to the debugger");
    if (status != 0xC0000409) {
        return string_printf(a, "exit code " STR_FMT " after the fail-fast, expected 0xC0000409",
                             STR_ARG(exit_code_text(a, (s32)status)));
    }
    return {};
}

// gs.exe SCENARIO (gs_program): its stdout must be `expected` and its exit
// status `status`, with nothing on stderr; and, when `fast_fail` isn't 0,
// run again under the runner's own debugger, the code its __fastfail gave
// must be `fast_fail` (fast_fail_code): FAST_FAIL_STACK_COOKIE_CHECK_FAILURE,
// 2, for a smashed cookie, and FAST_FAIL_RANGE_CHECK_FAILURE, 8, for a
// failed range check, which give the same status. {} when they are,
// otherwise what differs.
static String gs_run_test(Arena *a, String rig, const char *scenario, const char *expected, s32 status,
                          u64 fast_fail = 0) {
    String program = {};
    String why = gs_program(a, rig, &program);
    if (why.count) return why;
    Array<String> argv = {};
    array_add(&argv, program);
    array_add(&argv, str(scenario));
    Process_Result ran = {};
    bool started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, str(expected))) return first_difference(a, "stdout", str(expected), out);
    if (ran.exit_code != status || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a,
                           string_printf(a, "exit code " STR_FMT ", expected " STR_FMT, STR_ARG(code),
                                         STR_ARG(exit_code_text(a, status))),
                           ran.err);
    }
    if (fast_fail) {
        u64 code = 0;
        why = fast_fail_code(a, program, scenario, &code);
        if (why.count) return string_printf(a, "under the runner's debugger: " STR_FMT, STR_ARG(why));
        if (code != fast_fail) {
            return string_printf(a, "__fastfail's code was %llu, expected %llu", (unsigned long long)code,
                                 (unsigned long long)fast_fail);
        }
    }
    return {};
}

// What gs.exe ok prints (gs_program): rig_test_gs_sum(10)'s 0 to 9 summed
// through its protected array; the cookie neither the default nor 0, as
// Windows' loader or the start-up set it; __security_init_cookie keeping
// it and setting a default one; 42, from eax, and 2.5, from xmm0, kept
// across the check of a cl.exe frame; an exception passing each of cl.exe's
// three frames, and an aligned one whose cookie is below its aligned base,
// its cookie checked, and caught outside it; one raised inside the __try
// handled by its own __except, its filter saying it ran, and one passing
// it caught outside it; one raised inside the second of two __try blocks
// handled by its __except the same way; one passing a __try with a
// __finally running the __finally; an index inside the range check's
// array given back; and the runtime's /GS functions with a frame, the
// handlers among them, having unwind information.
static const char *GS_OK =
    "clang-cl /GS: sum 45\n"
    "the stack cookie is set: yes\n"
    "__security_init_cookie keeps a set cookie and sets a default one: yes\n"
    "cl.exe frame: 42 and 2.5 come back through the check\n"
    "cl.exe frame: an exception passes it: caught\n"
    "cl.exe frame with a frame pointer: an exception passes it: caught\n"
    "cl.exe frame aligned to 64 bytes: an exception passes it: caught\n"
    "cl.exe frame with its cookie below the aligned base: an exception passes it: caught\n"
    "filter ran\n"
    "cl.exe __try: an exception inside it: handled\n"
    "cl.exe __try: an exception passing it: caught\n"
    "filter ran\n"
    "cl.exe frame with two __try blocks: an exception inside the second: handled\n"
    "cl.exe __try/__finally: an exception passing it runs the __finally: yes\n"
    "cl.exe range check: 3\n"
    "the runtime's /GS functions have unwind information: yes\n";

// `program` run twice, given `scenario` when it isn't null: each run must
// exit with 0, print nothing on stderr, and print `first`, then its
// cookie, one line of hex, which must be neither the default,
// 2b992ddfa232, nor what the other run printed. {} when they are,
// otherwise why not.
static String cookie_runs_test(Arena *a, String program, const char *scenario, const char *first) {
    String why = {};
    String cookies[2] = {};
    for (s32 i = 0; i < 2; i++) {
        Array<String> argv = {};
        array_add(&argv, program);
        if (scenario) array_add(&argv, str(scenario));
        Process_Result ran = {};
        bool started = run(a, argv, {}, &ran, &why);
        array_free(&argv);
        if (!started) return why;
        if (ran.exit_code != 0 || ran.err.count) {
            String code = exit_code_text(a, ran.exit_code);
            return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(code)), ran.err);
        }
        String out = normalise_newlines(a, ran.out);
        String lead = str(first);
        if (out.count < lead.count || !string_eq(string_slice(out, 0, lead.count), lead)) {
            return first_difference(a, "stdout's start", lead, out);
        }
        out = string_slice(out, lead.count, out.count - lead.count);
        bool hex = out.count > 1 && out.count <= 17 && out.data[out.count - 1] == '\n';
        for (s64 j = 0; hex && j < out.count - 1; j++) {
            char c = out.data[j];
            hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        }
        if (!hex) return string_printf(a, "expected a line of hex, got \"" STR_FMT "\"", STR_ARG(out));
        cookies[i] = string_slice(out, 0, out.count - 1);
        if (string_eq(cookies[i], str("2b992ddfa232"))) return str("the cookie is the default, 2b992ddfa232");
    }
    if (string_eq(cookies[0], cookies[1])) {
        return string_printf(a, "both runs had the cookie " STR_FMT, STR_ARG(cookies[0]));
    }
    return {};
}

// gs.exe cookie twice (gs_program, cookie_runs_test): each run prints its
// cookie, which must be neither the default nor the other run's. So each
// run has a cookie of its own, set before main.
static String gs_cookie_test(Arena *a, String rig) {
    String program = {};
    String why = gs_program(a, rig, &program);
    if (why.count) return why;
    return cookie_runs_test(a, program, "cookie", "");
}

// The RVAs of the PE32+ file at `path`'s thread-local storage directory
// and load configuration (pe_directories, below imported_dlls).
static bool pe_directories(Arena *a, String path, u32 *tls, u32 *load_config);

// rig build, in .build/tests/c-link, of `name`.exe from `name`.rig and the
// objects `objects` (--link). Its path in *program; {} when it's built,
// otherwise why not.
static String build_c_link_program(Arena *a, String rig, const char *name, Array<String> objects, String *program) {
    const char *dir = ".build/tests/c-link";
    *program = string_printf(a, "%s/%s.exe", dir, name);
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, string_printf(a, "%s.rig", name));
    array_add(&argv, str("-o"));
    array_add(&argv, string_printf(a, "%s.exe", name));
    array_add(&argv, str("--quiet"));
    for (s64 i = 0; i < objects.count; i++) {
        array_add(&argv, str("--link"));
        array_add(&argv, objects[i]);
    }
    return build_program(a, argv, str(dir), *program);
}

// `program`, run with no argument, must print `expected`, exit with 0 and
// write nothing on stderr. {} when it does, otherwise what differs.
static String c_link_program_prints(Arena *a, String program, String expected) {
    String why = {};
    Array<String> argv = {};
    array_add(&argv, program);
    Process_Result ran = {};
    bool started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != 0 || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(code)), ran.err);
    }
    return {};
}

// rig build, in .build/tests/c-link, of gs_init.exe, given C with a TLS
// callback that, as the process starts, before the program's entry point,
// notes the runtime's cookie and puts the default back in it, so that
// only the start-up's __security_init_cookie can set it again before main.
// It prints whether the cookie the callback saw was set, by the system,
// through the runtime's load configuration, then the cookie main sees, run
// twice (cookie_runs_test): neither the default nor the other run's. So
// the start-up calls __security_init_cookie, and it sets a cookie of each
// run's own. {} when it does, otherwise why not.
static String gs_init_test(Arena *a, String rig) {
    String why = {};
    String init_c = c_link_file(
        a, "gs_init.c",
        "// Rig's runtime's cookie, and the value it has until it is set.\n"
        "extern unsigned long long __security_cookie;\n"
        "#define DEFAULT_COOKIE 0x2B992DDFA232ull\n"
        "#define DLL_PROCESS_ATTACH 1\n"
        "\n"
        "// The cookie as the callback found it.\n"
        "static unsigned long long seen;\n"
        "\n"
        "static void on_tls(void *module, unsigned long reason, void *reserved) {\n"
        "    (void)module;\n"
        "    (void)reserved;\n"
        "    if (reason != DLL_PROCESS_ATTACH) return;\n"
        "    seen = __security_cookie;\n"
        "    __security_cookie = DEFAULT_COOKIE;\n"
        "}\n"
        "\n"
        "#pragma section(\".CRT$XLB\", read)\n"
        "__declspec(allocate(\".CRT$XLB\")) void (*rig_test_reset_cookie)(void *, unsigned long, void *) = on_tls;\n"
        "#pragma comment(linker, \"/include:_tls_used\")\n"
        "#pragma comment(linker, \"/include:rig_test_reset_cookie\")\n"
        "\n"
        "int rig_test_system_set_cookie(void) {\n"
        "    return seen != DEFAULT_COOKIE && seen != 0;\n"
        "}\n"
        "\n"
        "unsigned long long rig_test_cookie(void) {\n"
        "    return __security_cookie;\n"
        "}\n",
        &why);
    c_link_file(a, "gs_init.rig",
                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                "rig_test_system_set_cookie :: () -> s32 #foreign libc;\n"
                "rig_test_cookie :: () -> u64 #foreign libc;\n"
                "yes :: (b: bool) -> *u8 { if b { return \"yes\"; } return \"no\"; }\n"
                "main :: () {\n"
                "    printf(\"the system set the cookie before the TLS callback: %s\\n\",\n"
                "           yes(rig_test_system_set_cookie() == 1));\n"
                "    printf(\"%llx\\n\", rig_test_cookie());\n"
                "}\n",
                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, init_c, &clang);
    if (why.count) return why;
    String object = str(".build/tests/c-link/gs_init.obj");
    why = c_build_step(a, "clang", c_compile_command(a, clang, init_c, "", false, object));
    if (why.count) return why;
    Array<String> objects = {};
    array_add(&objects, str("gs_init.obj"));
    String program = {};
    why = build_c_link_program(a, rig, "gs_init", objects, &program);
    array_free(&objects);
    if (why.count) return why;
    return cookie_runs_test(a, program, nullptr, "the system set the cookie before the TLS callback: yes\n");
}

// rig build, in .build/tests/c-link, of a program given C compiled with
// the stack protector (-fstack-protector-strong) that brings a part of the
// stack protector of its own, as C linked without Visual Studio's
// libraries often does. With `load_config`, its own load configuration,
// _load_config_used, naming the runtime's cookie: the program prints its
// protected function's sum, 45, and that the cookie is set. Otherwise its
// own cookie, 0x1234, and check, which counts its calls given a cookie
// that isn't the cookie and ends nothing: it prints the sum, how many
// calls its check counted when the C called it with a cookie that isn't
// the cookie, 1 (the runtime's check would have ended the program), its
// cookie, kept by the system and by the start-up's __security_init_cookie,
// as it isn't the default, and whether the runtime's load configuration
// names it, which the C reads. Either links beside the runtime's parts,
// which collided with it when they were one object (spec 10.6). The
// program with its own cookie has the runtime's load configuration, as
// every program has, and no thread-local storage directory, having no
// thread-local storage (pe_directories). {} when all holds, otherwise why
// not.
static String gs_own_parts_test(Arena *a, String rig, bool load_config) {
    const char *name = load_config ? "gs_own_load_config" : "gs_own_cookie";
    const char *own =
        load_config
            ? "// The runtime's cookie, named by a load configuration of the C's own\n"
              "// (winnt.h's IMAGE_LOAD_CONFIG_DIRECTORY64 up to SEHandlerCount): its\n"
              "// Size and SecurityCookie given, every other field 0.\n"
              "extern unsigned long long __security_cookie;\n"
              "typedef struct {\n"
              "    unsigned Size;\n"
              "    unsigned char before_cookie[84];\n"
              "    unsigned long long *SecurityCookie;\n"
              "    unsigned long long after_cookie[2];\n"
              "} Load_Config;\n"
              "_Static_assert(sizeof(Load_Config) == 112, \"the load configuration up to SEHandlerCount\");\n"
              "const Load_Config _load_config_used = {.Size = sizeof(Load_Config), .SecurityCookie = "
              "&__security_cookie};\n"
            : "// A cookie and a check of the C's own: the check counts its calls\n"
              "// given a cookie that isn't the cookie, whether or not the\n"
              "// protected function's own comparison comes first.\n"
              "unsigned long long __security_cookie = 0x1234;\n"
              "static int checks;\n"
              "void __security_check_cookie(unsigned long long cookie) {\n"
              "    if (cookie != __security_cookie) checks++;\n"
              "}\n"
              "\n"
              "// The check called with a cookie that isn't the cookie: the calls\n"
              "// counted, as the C's own check returns.\n"
              "int rig_test_own_checks(void) {\n"
              "    __security_check_cookie(__security_cookie ^ 1);\n"
              "    return checks;\n"
              "}\n"
              "\n"
              "// The runtime's load configuration (winnt.h's\n"
              "// IMAGE_LOAD_CONFIG_DIRECTORY64 up to SEHandlerCount), its\n"
              "// SecurityCookie at 88.\n"
              "typedef struct {\n"
              "    unsigned Size;\n"
              "    unsigned char before_cookie[84];\n"
              "    unsigned long long *SecurityCookie;\n"
              "    unsigned long long after_cookie[2];\n"
              "} Load_Config;\n"
              "extern const Load_Config _load_config_used;\n"
              "\n"
              "int rig_test_own_named(void) {\n"
              "    return _load_config_used.SecurityCookie == &__security_cookie;\n"
              "}\n";
    String why = {};
    String source = c_link_file(
        a, string_cstr(a, string_printf(a, "%s.c", name)),
        string_cstr(a, string_printf(a,
                                     "%s"
                                     "\n"
                                     "// 0 to n - 1 into b. Never inlined, so the caller's array stays in\n"
                                     "// its frame, which keeps a copy of the cookie.\n"
                                     "__attribute__((noinline)) static void fill(volatile char *b, int n) {\n"
                                     "    for (int i = 0; i < n; i++) b[i] = (char)i;\n"
                                     "}\n"
                                     "\n"
                                     "int rig_test_own_sum(int n) {\n"
                                     "    char b[64];\n"
                                     "    fill(b, n);\n"
                                     "    int sum = 0;\n"
                                     "    for (int i = 0; i < n && i < 64; i++) sum += b[i];\n"
                                     "    return sum;\n"
                                     "}\n"
                                     "\n"
                                     "unsigned long long rig_test_own_cookie(void) {\n"
                                     "    return __security_cookie;\n"
                                     "}\n",
                                     own)),
        &why);
    const char *main_rig =
        load_config
            ? "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
              "rig_test_own_sum :: (n: s32) -> s32 #foreign libc;\n"
              "rig_test_own_cookie :: () -> u64 #foreign libc;\n"
              "yes :: (b: bool) -> *u8 { if b { return \"yes\"; } return \"no\"; }\n"
              "main :: () {\n"
              "    sum := rig_test_own_sum(10);\n"
              "    cookie := rig_test_own_cookie();\n"
              "    printf(\"own load configuration: sum %d, the cookie is set: %s\\n\", sum,\n"
              "           yes(cookie != 0x2B992DDFA232 && cookie != 0));\n"
              "}\n"
            : "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
              "rig_test_own_sum :: (n: s32) -> s32 #foreign libc;\n"
              "rig_test_own_checks :: () -> s32 #foreign libc;\n"
              "rig_test_own_cookie :: () -> u64 #foreign libc;\n"
              "rig_test_own_named :: () -> s32 #foreign libc;\n"
              "yes :: (b: bool) -> *u8 { if b { return \"yes\"; } return \"no\"; }\n"
              "main :: () {\n"
              "    sum := rig_test_own_sum(10);\n"
              "    printf(\"own cookie and check: sum %d, checks %d, cookie %llx\\n\", sum, rig_test_own_checks(),\n"
              "           rig_test_own_cookie());\n"
              "    printf(\"the load configuration names it: %s\\n\", yes(rig_test_own_named() == 1));\n"
              "}\n";
    c_link_file(a, string_cstr(a, string_printf(a, "%s.rig", name)), main_rig, &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, source, &clang);
    if (why.count) return why;
    String object = string_printf(a, ".build/tests/c-link/%s.obj", name);
    Array<String> compile = c_compile_command(a, clang, source, "", false, object);
    array_add(&compile, str("-fstack-protector-strong"));
    why = c_build_step(a, "clang", compile);
    if (why.count) return why;
    Array<String> objects = {};
    array_add(&objects, string_printf(a, "%s.obj", name));
    String program = {};
    why = build_c_link_program(a, rig, name, objects, &program);
    array_free(&objects);
    if (why.count) return why;
    why = c_link_program_prints(a, program,
                                str(load_config ? "own load configuration: sum 45, the cookie is set: yes\n"
                                                : "own cookie and check: sum 45, checks 1, cookie 1234\n"
                                                  "the load configuration names it: yes\n"));
    if (why.count || load_config) return why;
    u32 tls = 0, load = 0;
    if (!pe_directories(a, program, &tls, &load)) return string_printf(a, "couldn't read " STR_FMT, STR_ARG(program));
    if (!load) return str("it has no load configuration");
    if (tls) return str("it has a thread-local storage directory, with no thread-local storage");
    return {};
}

// rig build, in .build/tests/c-link, of plain.exe, a program with no C of
// its own: it has the runtime's load configuration, which the linker takes
// for every program, so the system sets the cookie as it loads the
// program, and no thread-local storage directory, as nothing names one
// (pe_directories). {} when so, otherwise why not.
static String plain_directories_test(Arena *a, String rig) {
    String why = {};
    c_link_file(a, "plain.rig", "main :: () {}\n", &why);
    if (why.count) return why;
    String program = {};
    why = build_c_link_program(a, rig, "plain", {}, &program);
    if (why.count) return why;
    u32 tls = 0, load = 0;
    if (!pe_directories(a, program, &tls, &load)) return string_printf(a, "couldn't read " STR_FMT, STR_ARG(program));
    if (!load) return str("it has no load configuration");
    if (tls) return str("it has a thread-local storage directory");
    return {};
}

// rig build, in .build/tests/c-link, of a program given C with a TLS
// callback, tls_callbacks.obj (--link), put as Visual Studio's users put
// one: a pointer to it in a .CRT$XLB section, between the runtime's
// __xl_a and __xl_z, kept by /include, as is _tls_used, the runtime's
// thread-local storage directory, since the C has no thread-local variable
// that would name _tls_index and so take it. The callback counts the
// process's start, and a thread's start and end on the thread the C
// starts, suspended until its id is stored: Windows' loader may start
// worker threads of its own, whose calls it leaves out. A second pointer,
// to a function that counts every call, is in .CRT$XLZZ, after the
// runtime's .CRT$XLZ. The program prints process * 1000 + attach * 100 +
// detach * 10, plus 1 when the second function was called, which must be
// 1110: the system called the callback once for each, so the directory
// names the array, and the array, whose first entry is the runtime's null
// __xl_a, starts after it; and it never called the second, so the
// runtime's null __xl_z ends the array before it. {} when it does,
// otherwise why not.
static String tls_callbacks_test(Arena *a, String rig) {
    String why = {};
    String callbacks_c = c_link_file(
        a, "tls_callbacks.c",
        "void *CreateThread(void *attributes, unsigned long long stack_size, unsigned long (*start)(void *),\n"
        "                   void *parameter, unsigned long flags, unsigned long *id);\n"
        "unsigned long ResumeThread(void *thread);\n"
        "unsigned long WaitForSingleObject(void *handle, unsigned long milliseconds);\n"
        "int CloseHandle(void *handle);\n"
        "unsigned long GetCurrentThreadId(void);\n"
        "\n"
        "#define CREATE_SUSPENDED 4\n"
        "#define DLL_PROCESS_ATTACH 1\n"
        "#define DLL_THREAD_ATTACH 2\n"
        "#define DLL_THREAD_DETACH 3\n"
        "\n"
        "// The thread whose start and end are counted, and the counts; stray,\n"
        "// the calls of past_end.\n"
        "static volatile unsigned long watched;\n"
        "static volatile int process, attach, detach, stray;\n"
        "\n"
        "static void on_tls(void *module, unsigned long reason, void *reserved) {\n"
        "    (void)module;\n"
        "    (void)reserved;\n"
        "    if (reason == DLL_PROCESS_ATTACH) process++;\n"
        "    if (reason == DLL_THREAD_ATTACH && GetCurrentThreadId() == watched) attach++;\n"
        "    if (reason == DLL_THREAD_DETACH && GetCurrentThreadId() == watched) detach++;\n"
        "}\n"
        "\n"
        "// The callback, in the array the system calls, as Visual Studio's\n"
        "// users put one: the pointer and _tls_used kept by /include.\n"
        "#pragma section(\".CRT$XLB\", read)\n"
        "__declspec(allocate(\".CRT$XLB\")) void (*rig_test_tls_callback)(void *, unsigned long, void *) = on_tls;\n"
        "#pragma comment(linker, \"/include:_tls_used\")\n"
        "#pragma comment(linker, \"/include:rig_test_tls_callback\")\n"
        "\n"
        "// A pointer past the array's end, in .CRT$XLZZ, which comes after\n"
        "// .CRT$XLZ: the system calls past_end only when no null __xl_z ends\n"
        "// the array before it.\n"
        "static void past_end(void *module, unsigned long reason, void *reserved) {\n"
        "    (void)module;\n"
        "    (void)reason;\n"
        "    (void)reserved;\n"
        "    stray++;\n"
        "}\n"
        "#pragma section(\".CRT$XLZZ\", read)\n"
        "__declspec(allocate(\".CRT$XLZZ\")) void (*rig_test_past_end)(void *, unsigned long, void *) = past_end;\n"
        "#pragma comment(linker, \"/include:rig_test_past_end\")\n"
        "\n"
        "static unsigned long thread_start(void *parameter) {\n"
        "    (void)parameter;\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "// Starts a thread, suspended until its id is stored, waits for it to\n"
        "// end, and gives process * 1000 + attach * 100 + detach * 10, plus 1\n"
        "// when past_end was called.\n"
        "int rig_test_tls_callbacks(void) {\n"
        "    unsigned long id = 0;\n"
        "    void *thread = CreateThread(0, 0, thread_start, 0, CREATE_SUSPENDED, &id);\n"
        "    if (!thread) return -1;\n"
        "    watched = id;\n"
        "    ResumeThread(thread);\n"
        "    WaitForSingleObject(thread, 0xFFFFFFFF);\n"
        "    CloseHandle(thread);\n"
        "    return process * 1000 + attach * 100 + detach * 10 + (stray != 0);\n"
        "}\n",
        &why);
    c_link_file(a, "tls_callbacks.rig",
                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                "rig_test_tls_callbacks :: () -> s32 #foreign libc;\n"
                "main :: () {\n"
                "    printf(\"TLS callbacks: %d\\n\", rig_test_tls_callbacks());\n"
                "}\n",
                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, callbacks_c, &clang);
    if (why.count) return why;
    why = c_build_step(
        a, "clang", c_compile_command(a, clang, callbacks_c, "", false, str(".build/tests/c-link/tls_callbacks.obj")));
    if (why.count) return why;
    const char *dir = ".build/tests/c-link";
    String program = string_printf(a, "%s/tls_callbacks.exe", dir);
    Array<String> argv = {};
    array_add(&argv, rig);
    const char *words[] = {"build",   "tls_callbacks.rig", "-o", "tls_callbacks.exe",
                           "--quiet", "--link",            "tls_callbacks.obj"};
    for (const char *word : words) array_add(&argv, str(word));
    why = build_program(a, argv, str(dir), program);
    if (why.count) return why;

    Array<String> command = {};
    array_add(&command, program);
    Process_Result ran = {};
    bool started = run(a, command, {}, &ran, &why);
    array_free(&command);
    if (!started) return why;
    String expected = str("TLS callbacks: 1110\n");
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != 0 || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(code)), ran.err);
    }
    return {};
}

#endif

// bin/unit-tests --interpret of a program whose top-level #run prints
// "kept" and then calls C compiled with the stack protector that overruns
// an array of 64 by 16 bytes, smashing its frame's cookie, in a
// --c-library library, .build/tests/c-link/smash.dll or libsmash.so (.dylib on macOS)
// (c_library), "lost" never printed (spec 10.8). On Windows the DLL is
// linked with rig_runtime.lib, so it has a cookie of its own that the
// system set as the compiler loaded it, and the check ends the compiler
// at once, as it ends a program (spec 10.6): status 0xC0000409, nothing
// on stderr. "kept" comes out, as the compiler's stdout is flushed before
// a call of a library's C (os_before_c_call), as in c_stack_overflow_test.
// On Linux the check is glibc's __stack_chk_fail, which writes "*** stack
// smashing detected ***" on stderr and calls abort, a crash, before which
// the compiler's streams are flushed: "kept" comes out there too, and the
// status is SIGABRT's, the core dump turned off as in
// c_stack_overflow_test. On macOS the check is libSystem's
// __stack_chk_fail, which ends the process with SIGABRT too, but says
// nothing on stderr and runs no handler, so nothing is flushed: stdout is
// empty.
static String c_stack_cookie_test(Arena *a, String unit_tests) {
    String why = {};
    String smash_c = c_link_file(a, "smash.c",
                                 "// 0 to n - 1 into b, past its end when n is larger. Never inlined,\n"
                                 "// so the caller's array stays in its frame.\n"
                                 "__attribute__((noinline)) static void fill(volatile char *b, int n) {\n"
                                 "    for (int i = 0; i < n; i++) b[i] = (char)i;\n"
                                 "}\n"
                                 "\n"
                                 "// The sum of 0 to n - 1, by way of an array of 64, whose frame's\n"
                                 "// cookie is checked before it returns: n = 80 smashes it.\n"
                                 "RIG_TEST_EXPORT int rig_test_smash(int n) {\n"
                                 "    char b[64];\n"
                                 "    fill(b, n);\n"
                                 "    int sum = 0;\n"
                                 "    for (int i = 0; i < n && i < 64; i++) sum += b[i];\n"
                                 "    return sum;\n"
                                 "}\n",
                                 &why);
    String source = c_link_file(a, "smash.rig",
                                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                "rig_test_smash :: (n: s32) -> s32 #foreign libc;\n"
                                "#run {\n"
                                "    printf(\"kept\\n\");\n"
                                "    rig_test_smash(80);\n"
                                "    printf(\"lost\\n\");\n"
                                "}\n"
                                "main :: () {}\n",
                                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, smash_c, &clang);
    if (why.count) return why;
    String library =
        string_printf(a, ".build/tests/c-link/%ssmash%s", HOST_IS_WINDOWS ? "" : "lib", DYNAMIC_EXTENSION);
    why = c_library(a, runner_rig, clang, smash_c, string_printf(a, ".build/tests/c-link/smash%s", OBJ), library,
                    true);
    if (why.count) return why;

    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--interpret"));
    array_add(&argv, source);
    array_add(&argv, str("--c-library"));
    array_add(&argv, library);
#ifndef _WIN32
    struct rlimit core = {};
    getrlimit(RLIMIT_CORE, &core);
    struct rlimit no_core = {0, core.rlim_max};
    setrlimit(RLIMIT_CORE, &no_core);
#endif
    Process_Result ran = {};
    bool started = run_within(a, argv, {}, INTERPRETED_TIMEOUT, &ran, &why);
#ifndef _WIN32
    setrlimit(RLIMIT_CORE, &core);
#endif
    array_free(&argv);
    if (!started) return why;
    String expected = str(HOST_IS_MACOS ? "" : "kept\n");
#ifdef _WIN32
    s32 status = (s32)0xC0000409;
    bool err_ok = ran.err.count == 0;
#elif defined(__APPLE__)
    s32 status = 128 + SIGABRT;
    bool err_ok = ran.err.count == 0;
#else
    s32 status = 128 + SIGABRT;
    bool err_ok = starts_with(ran.err, "*** stack smashing detected ***");
#endif
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != status || !err_ok) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a,
                           string_printf(a, "exit code " STR_FMT ", expected " STR_FMT "%s", STR_ARG(code),
                                         STR_ARG(exit_code_text(a, status)),
                                         HOST_IS_WINDOWS || HOST_IS_MACOS
                                             ? ", and nothing on stderr"
                                             : ", and \"*** stack smashing detected ***\" on stderr"),
                           ran.err);
    }
    return {};
}

// bin/unit-tests --interpret of a program calling C in two --c-library
// libraries, .build/tests/c-link/library_one.dll and library_two.dll (.so
// on Linux, .dylib on macOS), each with a rig_test_link_which of its own, giving 1 and 2, a
// function no other has, rig_test_link_only_one or rig_test_link_only_two,
// giving 11 or 22, and a function the C library has too, giving 999 for
// any text: kernel32.dll's lstrlenA on Windows, libc's strlen on Linux.
// The program prints that function's length of "abc", which(), only_one()
// and only_two(): 3, the C library's, which a library can't shadow, the
// first library's which: 1, or 2 when `reversed` loads library_two first,
// then 11 and 22, from each library, whichever is loaded last. So the C
// library is searched first, then each library in the order given (spec
// 10.8, interp_add_c_library).
static String c_libraries_test(Arena *a, String unit_tests, bool reversed) {
#ifdef _WIN32
    const char *shadow = "RIG_TEST_EXPORT int lstrlenA(const char *s) { (void)s; return 999; }\n";
    const char *length = "length :: (s: *u8) -> s32 #foreign libc \"lstrlenA\";\n";
#else
    const char *shadow = "RIG_TEST_EXPORT unsigned long strlen(const char *s) { (void)s; return 999; }\n";
    const char *length = "length :: (s: *u8) -> u64 #foreign libc \"strlen\";\n";
#endif
    String why = {};
    String one_c = c_link_file(
        a, "library_one.c",
        string_cstr(a, string_printf(a,
                                     "RIG_TEST_EXPORT int rig_test_link_which(void) { return 1; }\n"
                                     "RIG_TEST_EXPORT int rig_test_link_only_one(void) { return 11; }\n%s",
                                     shadow)),
        &why);
    String two_c = c_link_file(
        a, "library_two.c",
        string_cstr(a, string_printf(a,
                                     "RIG_TEST_EXPORT int rig_test_link_which(void) { return 2; }\n"
                                     "RIG_TEST_EXPORT int rig_test_link_only_two(void) { return 22; }\n%s",
                                     shadow)),
        &why);
    String source = c_link_file(
        a, "libraries.rig",
        string_cstr(a, string_printf(a,
                                     "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                     "%s"
                                     "rig_test_link_which :: () -> s32 #foreign libc;\n"
                                     "rig_test_link_only_one :: () -> s32 #foreign libc;\n"
                                     "rig_test_link_only_two :: () -> s32 #foreign libc;\n"
                                     "main :: () {\n"
                                     "    printf(\"%%d %%d %%d %%d\\n\", cast(s32) length(\"abc\"), "
                                     "rig_test_link_which(), rig_test_link_only_one(), rig_test_link_only_two());\n"
                                     "}\n",
                                     length)),
        &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, one_c, &clang);
    if (why.count) return why;
    String one = string_printf(a, ".build/tests/c-link/library_one%s", DYNAMIC_EXTENSION);
    String two = string_printf(a, ".build/tests/c-link/library_two%s", DYNAMIC_EXTENSION);
    why = c_library(a, runner_rig, clang, one_c, string_printf(a, ".build/tests/c-link/library_one%s", OBJ), one,
                    false);
    if (!why.count) {
        why = c_library(a, runner_rig, clang, two_c, string_printf(a, ".build/tests/c-link/library_two%s", OBJ), two,
                        false);
    }
    if (why.count) return why;

    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--interpret"));
    array_add(&argv, source);
    array_add(&argv, str("--c-library"));
    array_add(&argv, reversed ? two : one);
    array_add(&argv, str("--c-library"));
    array_add(&argv, reversed ? one : two);
    Process_Result ran = {};
    bool started = run_within(a, argv, {}, INTERPRETED_TIMEOUT, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    String expected = str(reversed ? "3 2 11 22\n" : "3 1 11 22\n");
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != 0 || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(code)), ran.err);
    }
    return {};
}

// bin/unit-tests --interpret of a program whose top-level #run prints
// "kept" and then calls C that recurses until its stack runs out, in a
// --c-library library, .build/tests/c-link/recurse.dll (librecurse.so on
// Linux, librecurse.dylib on macOS): a volatile local read after each call keeps every frame, so no
// optimisation makes it a loop. The process dies of the overflow, with the
// status it has with no crash hook (os_flush_streams_on_crash), and never
// prints "lost". On Windows "kept" comes out whatever the hook's filter
// does: rig_test_recurse is a --c-library DLL's function, not the
// compiler's own copy, so the compiler's stdout is flushed before the call
// (os_before_c_call). What the Windows half pins is the status, the
// overflow's, 0xC00000FD: the filter runs in what is left of the stack
// past its guard page, flushing C's streams, and a filter that faulted
// again there would give another status. On Linux the hook's handler has
// no stack to run on, so the process dies of SIGSEGV with nothing flushed:
// stdout is empty (spec 10.8). On macOS it is the same, but for the status:
// a process whose handler has no stack to run on is ended with SIGILL
// there, whichever signal it was for. No core file lands in the repository there:
// the child inherits a soft core limit of 0, put back once it ends.
static String c_stack_overflow_test(Arena *a, String unit_tests) {
    String why = {};
    String recurse_c = c_link_file(a, "recurse.c",
                                   "RIG_TEST_EXPORT long long rig_test_recurse(volatile long long n) {\n"
                                   "    volatile char frame[256];\n"
                                   "    frame[0] = (char)n;\n"
                                   "    if (n == 0) return frame[0];\n"
                                   "    return rig_test_recurse(n + 1) + frame[0];\n"
                                   "}\n",
                                   &why);
    String source = c_link_file(a, "recurse.rig",
                                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                "rig_test_recurse :: (n: s64) -> s64 #foreign libc;\n"
                                "#run {\n"
                                "    printf(\"kept\\n\");\n"
                                "    n := rig_test_recurse(1);\n"
                                "    printf(\"lost\\n\");\n"
                                "}\n"
                                "main :: () {}\n",
                                &why);
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, recurse_c, &clang);
    if (why.count) return why;
    String library =
        string_printf(a, ".build/tests/c-link/%srecurse%s", HOST_IS_WINDOWS ? "" : "lib", DYNAMIC_EXTENSION);
    why = c_library(a, runner_rig, clang, recurse_c, string_printf(a, ".build/tests/c-link/recurse%s", OBJ), library,
                    false);
    if (why.count) return why;

    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--interpret"));
    array_add(&argv, source);
    array_add(&argv, str("--c-library"));
    array_add(&argv, library);
#ifndef _WIN32
    struct rlimit core = {};
    getrlimit(RLIMIT_CORE, &core);
    struct rlimit no_core = {0, core.rlim_max};
    setrlimit(RLIMIT_CORE, &no_core);
#endif
    Process_Result ran = {};
    bool started = run_within(a, argv, {}, INTERPRETED_TIMEOUT, &ran, &why);
#ifndef _WIN32
    setrlimit(RLIMIT_CORE, &core);
#endif
    array_free(&argv);
    if (!started) return why;
#ifdef _WIN32
    String expected = str("kept\n");
    s32 status = (s32)0xC00000FD;
#else
    String expected = {};
    s32 status = 128 + (HOST_IS_MACOS ? SIGILL : SIGSEGV);
#endif
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout", expected, out);
    if (ran.exit_code != status || ran.err.count) {
        String code = exit_code_text(a, ran.exit_code);
        return with_stderr(a,
                           string_printf(a, "exit code " STR_FMT ", expected " STR_FMT, STR_ARG(code),
                                         STR_ARG(exit_code_text(a, status))),
                           ran.err);
    }
    return {};
}

// rig check, or bin/unit-tests --interpret when `interpreted`, of a program
// with a type error whose constant's #run prints "p" and then calls a
// library's rig_test_leave, which puts its line, "bye", and ends the
// process with the C runtime's exit(4): the library's own exit, not the
// compiler's copy a `libc` exit would be. With `compared`, the #run instead
// gives the library's rig_test_compare_leave to C's qsort, which calls it:
// the comparison puts "compare bye" and calls exit(5). On Windows that
// qsort is the compiler's own copy, so the library's C runs, and ends the
// compiler, with no call of C outside the compiler's own copies before it,
// and "p" is still in the compiler's stdout buffer. The library is
// .build/tests/c-link/leave.dll (libleave.so on Linux, libleave.dylib on macOS), which the program
// names with #library "leave", relative to its own directory. Its stdout
// and stderr are one pipe, which must hold "p", the library's line, then
// the type error, the diagnostics found so far, and the status must be the
// library's, as with the compiler's own exit (spec 7.8). On Windows the
// library's exit is ucrtbase.dll's, which the compiler's static C runtime
// doesn't share: the compiler has its exit work run there too, from when
// it loads the library (os_load_library); on Linux both are glibc's.
static String library_exit_test(Arena *a, String program, bool interpreted, bool compared) {
    String why = {};
    String leave_c = c_link_file(a, "leave.c",
                                 "int puts(const char *line);\n"
                                 "void exit(int status);\n"
                                 "RIG_TEST_EXPORT void rig_test_leave(const char *line, int status) {\n"
                                 "    puts(line);\n"
                                 "    exit(status);\n"
                                 "}\n"
                                 "RIG_TEST_EXPORT int rig_test_compare_leave(const void *x, const void *y) {\n"
                                 "    (void)x;\n"
                                 "    (void)y;\n"
                                 "    puts(\"compare bye\");\n"
                                 "    exit(5);\n"
                                 "    return 0;\n"
                                 "}\n",
                                 &why);
    String source = {};
    if (compared) {
        source = c_link_file(a, "leave_compare.rig",
                             "leave :: #library \"leave\";\n"
                             "rig_test_compare_leave :: (x: *void, y: *void) -> s32 #foreign leave;\n"
                             "qsort :: (base: *void, count: u64, size: u64, compare: (x: *void, y: *void) -> s32 "
                             "#c_call) #foreign libc;\n"
                             "bad: int = \"x\";\n"
                             "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                             "f :: () -> s32 {\n"
                             "    numbers := int.[3, 1, 2];\n"
                             "    printf(\"p\\n\");\n"
                             "    qsort(numbers.data, 3, 8, rig_test_compare_leave);\n"
                             "    return 0;\n"
                             "}\n"
                             "X :: #run f();\n"
                             "main :: () {}\n",
                             &why);
    } else {
        source = c_link_file(a, "leave.rig",
                             "leave :: #library \"leave\";\n"
                             "rig_test_leave :: (line: *u8, status: s32) #foreign leave;\n"
                             "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                             "bad: int = \"x\";\n"
                             "f :: () -> s32 { printf(\"p\\n\"); rig_test_leave(\"bye\", 4); return 0; }\n"
                             "X :: #run f();\n"
                             "main :: () {}\n",
                             &why);
    }
    if (why.count) return why;
    String clang = {};
    why = clang_for(a, leave_c, &clang);
    if (why.count) return why;
    String library =
        string_printf(a, ".build/tests/c-link/%sleave%s", HOST_IS_WINDOWS ? "" : "lib", DYNAMIC_EXTENSION);
    why = c_library(a, runner_rig, clang, leave_c, string_printf(a, ".build/tests/c-link/leave%s", OBJ), library,
                    false);
    if (why.count) return why;

    Array<String> argv = {};
    array_add(&argv, program);
    array_add(&argv, str(interpreted ? "--interpret" : "check"));
    array_add(&argv, source);
    Process_Result ran = {};
    bool started = os_run_merged(a, argv, {}, interpreted ? INTERPRETED_TIMEOUT : TIMEOUT, &ran);
    array_free(&argv);
    if (!started) {
        return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(program), STR_ARG(os_error_message(a)));
    }
    if (ran.timed_out) return string_printf(a, STR_FMT " took longer than it may", STR_ARG(program));
    int status = compared ? 5 : 4;
    String expected = string_printf(a,
                                    "p\n"
                                    "%s\n" STR_FMT ":4:12: error: a value of type 'string' doesn't convert to "
                                    "'int' implicitly\n"
                                    "    bad: int = \"x\";\n"
                                    "               ^\n",
                                    compared ? "compare bye" : "bye", STR_ARG(source));
    String out = normalise_newlines(a, ran.out);
    if (!string_eq(out, expected)) return first_difference(a, "stdout and stderr", expected, out);
    if (ran.exit_code != status) {
        return string_printf(a, "exit code " STR_FMT ", expected %d", STR_ARG(exit_code_text(a, ran.exit_code)),
                             status);
    }
    return {};
}

// The system's reason a file that isn't there, in a directory that is,
// can't be read: what @NO_SUCH_FILE@ stands for in a tests/errors .err. It
// is the system's words, in its language ("No such file or directory" on
// Linux, "The system cannot find the file specified" on Windows in
// English), so the runner asks the system, by reading such a file itself,
// as rig would. If that file is there after all, the result is a note
// saying so, which then shows in the failing test's difference.
static String no_such_file_message(Arena *a) {
    const char *missing = "tests/errors/load/no-such-file.rig";
    String text = {};
    if (os_read_file(a, str(missing), &text)) return string_printf(a, "(%s is there)", missing);
    return os_error_message(a);
}

// The system's reason a directory can't be read as a file (os.h's
// os_read_file: "Is a directory" on Linux, on Windows in English "The
// specified operation is not supported on a directory"), asked of the
// system, as no_such_file_message asks: what @DIRECTORY@ stands for in a
// command case's stderr.
static String directory_message(Arena *a) {
    String text = {};
    if (os_read_file(a, str("tests/run"), &text)) return str("(tests/run is read as a file)");
    return os_error_message(a);
}

// The system's reason a directory can't be written as a file (os.h's
// os_write_file: "Is a directory" on Linux, on Windows in English "Access
// is denied."), asked of the system as directory_message asks, by writing
// .build/tests, which is there by the time a tests/libraries case runs:
// what @WRITE_DIRECTORY@ stands for in a tests/libraries error file.
static String write_directory_message(Arena *a) {
    if (os_write_file(str(".build/tests"), {})) return str("(.build/tests is written as a file)");
    return os_error_message(a);
}

// DIR/NAME.err (tests/errors', a project's errors/), which the program must
// print, its @NO_SUCH_FILE@ replaced (no_such_file_message); false when
// there's none.
static bool read_expected_errors(Arena *a, const Program_Dir *place, String name, String *expected) {
    if (!os_read_file(a, program_file(a, place, name, ".err"), expected)) return false;
    *expected = replace_all(a, *expected, "@NO_SUCH_FILE@", no_such_file_message(a));
    return true;
}

// Copies the directory `from` to `to`, which is made if it isn't there,
// every file in it at any depth, byte for byte. False when something
// couldn't be read or written (os_error_message says why).
static bool copy_tree(Arena *a, String from, String to) {
    if (!os_make_directory(to)) return false;
    Array<String> names = {};
    bool ok = os_list_directory(a, from, &names);
    for (s64 i = 0; ok && i < names.count; i++) {
        String source = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(from), STR_ARG(names[i]));
        String target = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(to), STR_ARG(names[i]));
        // os_read_file reads no directory, so what it can't read is one.
        String text = {};
        ok = os_read_file(a, source, &text) ? os_write_file(target, text) : copy_tree(a, source, target);
    }
    array_free(&names);
    return ok;
}

// Copies the program at `from` to `to`, byte for byte, and on Linux makes
// it executable (chmod 0755), as os_write_file's files aren't: a copy of
// bin/rig or bin/unit-tests that runs from another directory (LLVM is
// linked in statically, so the copy starts with nothing beside it; it
// finds its modules, and rig its linker, from its own directory, which
// no_preload_test leaves without them). The bytes, tens of megabytes, go
// in an arena of their own, freed here, not in `a`. False when it can't be
// read or written
// (os_error_message says why; chmod's error is kept as the os layer keeps
// its own, by os_fail).
static bool copy_program(Arena *a, String from, String to) {
    Arena bytes_arena = arena_make();
    String bytes = {};
    bool ok = os_read_file(&bytes_arena, from, &bytes) && os_write_file(to, bytes);
    arena_free(&bytes_arena);
#ifndef _WIN32
    if (ok) ok = chmod(string_cstr(a, to), 0755) == 0 || os_fail();
#else
    (void)a;
#endif
    return ok;
}

// Empties and removes DIR/.build, whatever an earlier run left there. (The
// other system's files too, when Windows and WSL share the tree.)
static bool remove_nested_build(Arena *a, String dir) {
    String nested_build = string_printf(a, STR_FMT "/.build", STR_ARG(dir));
    os_remove_tree(nested_build);
    return !os_file_exists(nested_build);
}

// A program of DIR (tests/errors, a project's errors/) that must fail to
// build, with its .err on stderr and nothing on stdout, and leave nothing
// behind: no OUT/NAME. A build program, named build_*.rig, is built
// without -o, which rig refuses for one (spec 7.9); it would build its
// workspaces' objects in DIR/.build, beside it, which mustn't appear.
static String error_test(Arena *a, String rig, const Program_Dir *place, String name) {
    String why = {};
    String expected = {};
    if (!read_expected_errors(a, place, name, &expected)) return str("no .err file");
    String program = string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(place->out), STR_ARG(name), EXE);
    String object = string_printf(a, ".build/" STR_FMT "%s", STR_ARG(name), OBJ);
    String nested_build = string_printf(a, STR_FMT "/.build", STR_ARG(place->dir));
    remove(string_cstr(a, program));
    remove(string_cstr(a, object));
    bool build_program = starts_with(name, "build_");
    if (build_program && !remove_nested_build(a, place->dir)) {
        return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(nested_build));
    }
    Array<String> argv = build_command(a, rig, string_cstr(a, place->dir), name, program);
    if (build_program) argv.count -= 2;  // without -o PROGRAM
    Process_Result built = {};
    bool started = run(a, argv, {}, &built, &why);
    array_free(&argv);
    if (!started) return why;
    built.err = with_module_placeholders(a, built.err, rig_modules, rig_bin_modules, place->project);
    if (built.exit_code != 1) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, built.exit_code))),
            built.err);
    }
    if (!string_eq(built.err, expected)) return first_difference(a, "stderr", expected, built.err);
    // Nothing on stdout, as there's no .build.out here: so a top-level #run
    // that prints, run when it mustn't be (the program has errors), shows.
    if (built.out.count) return first_difference(a, "rig build's stdout", {}, built.out);
    if (os_file_exists(object)) return string_printf(a, "rig build failed but wrote " STR_FMT, STR_ARG(object));
    if (os_file_exists(program)) return string_printf(a, "rig build failed but wrote " STR_FMT, STR_ARG(program));
    if (build_program && os_file_exists(nested_build)) {
        return string_printf(a, "rig build failed but made " STR_FMT, STR_ARG(nested_build));
    }
    return {};
}

// bin/unit-tests --interpret of tests/errors/NAME.rig, a program with errors
// interpret mode must find as rig build does: one that calls a #compiler
// procedure (spec 7.9) and checks clean but calls it at run time, which
// only lowering finds; one whose constant's #run calls it while checking,
// which the Compiler module refuses as rig build's does; or a build program
// with errors, which are said as any program's are, not its refusal as a
// build program. It must print the program's .err, as rig build does, exit
// 1, and run nothing, so print nothing on stdout. {} when it does,
// otherwise why not.
static String interpreted_error_test(Arena *a, String unit_tests, const char *program) {
    String name = str(program);
    String expected = {};
    if (!read_expected_errors(a, &ERROR_PROGRAMS, name, &expected)) return str("no .err file");
    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--interpret"));
    array_add(&argv, program_file(a, &ERROR_PROGRAMS, name, ".rig"));
    Process_Result ran = {};
    String why = {};
    bool started = run_within(a, argv, {}, INTERPRETED_TIMEOUT, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    ran.err = with_module_placeholders(a, ran.err, unit_tests_modules, unit_tests_bin_modules, ERROR_PROGRAMS.project);
    if (ran.exit_code != 1) {
        return with_stderr(a, string_printf(a, "exit code " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, ran.exit_code))),
                           ran.err);
    }
    if (!string_eq(ran.err, expected)) return first_difference(a, "stderr", expected, ran.err);
    if (ran.out.count) return first_difference(a, "stdout", {}, ran.out);
    return {};
}

// A build program (spec 7.9) whose top-level #run prints a line, which a
// refusal must come before, so a run that ran shows on stdout. Its
// expression #run prints a line too, PRINTED_WHILE_CHECKING, as the checker
// runs it, before any refusal, so that line must come before the refusal's
// message. It's written here, in .build/tests, as a tests/errors program
// mustn't print.
static const char *PRINTING_BUILD_PROGRAM = ".build/tests/printing_build_program.rig";
static const char *PRINTED_WHILE_CHECKING = "checked\n";

// The file build_program_options_test gives a build program with --link:
// an empty one, which rig can read, as every --link file must be before
// the program is read, and never links, as it refuses the build program
// first.
static const char *NOT_LINKED = ".build/tests/not_linked.o";

// Writes PRINTING_BUILD_PROGRAM: {} when it's written, otherwise why not.
static String write_printing_build_program(Arena *a) {
    String text = str("#import \"Compiler\";\n"
                      "puts :: (s: *u8) -> s32 #foreign libc;\n"
                      "N :: #run puts(\"checked\");\n"
                      "#run { puts(\"a top-level #run ran\"); }\n");
    if (!os_write_file(str(PRINTING_BUILD_PROGRAM), text)) {
        return string_printf(a, "couldn't write %s", PRINTING_BUILD_PROGRAM);
    }
    return {};
}

// argv run again, within `seconds`, with its stdout and stderr apart, once
// the run with them in one pipe has shown their order: it must exit with
// `status`, print `expected_out` and write `expected_err` to stderr, so a
// refusal on stdout, which one pipe can't tell apart, fails. {} when it
// does, otherwise why not.
static String separate_streams_test(Arena *a, Array<String> argv, s32 seconds, s32 status, String expected_out,
                                    String expected_err) {
    Process_Result ran = {};
    String why = {};
    if (!run_within(a, argv, {}, seconds, &ran, &why)) return why;
    if (ran.exit_code != status) {
        return with_stderr(a,
                           string_printf(a, "exit code " STR_FMT ", expected %d", STR_ARG(exit_code_text(a, ran.exit_code)),
                                         status),
                           ran.err);
    }
    if (!string_eq(ran.err, expected_err)) return first_difference(a, "stderr", expected_err, ran.err);
    if (!string_eq(ran.out, expected_out)) return first_difference(a, "stdout", expected_out, ran.out);
    return {};
}

// bin/unit-tests --interpret of a build program (spec 7.9), which has no
// main to run: once it has checked, it must refuse it, exit 1, before its
// top-level #run runs. Its stdout and stderr in one pipe must be the line
// its expression #run printed while checking, then the refusal; and apart,
// stdout that line alone and stderr the refusal alone
// (separate_streams_test). {} when it does, otherwise why not.
static String interpreted_build_program_test(Arena *a, String unit_tests) {
    String why = write_printing_build_program(a);
    if (why.count) return why;
    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--interpret"));
    array_add(&argv, str(PRINTING_BUILD_PROGRAM));
    Process_Result ran = {};
    bool started = os_run_merged(a, argv, {}, INTERPRETED_TIMEOUT, &ran);
    if (!started) {
        array_free(&argv);
        return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(unit_tests), STR_ARG(os_error_message(a)));
    }
    if (ran.timed_out) {
        array_free(&argv);
        return string_printf(a, "bin/unit-tests took longer than %d seconds", INTERPRETED_TIMEOUT);
    }
    ran.out = normalise_newlines(a, ran.out);
    String refusal = str("unit-tests: error: a build program can't be interpreted\n");
    String expected = string_printf(a, "%s" STR_FMT, PRINTED_WHILE_CHECKING, STR_ARG(refusal));
    if (!string_eq(ran.out, expected)) {
        why = first_difference(a, "stdout and stderr", expected, ran.out);
    } else if (ran.exit_code != 1) {
        why = string_printf(a, "exit code " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, ran.exit_code)));
    } else {
        why = separate_streams_test(a, argv, INTERPRETED_TIMEOUT, 1, str(PRINTED_WHILE_CHECKING), refusal);
    }
    array_free(&argv);
    return why;
}

// rig build of a build program (spec 7.9) with -o .build/tests/output (when
// `output`), then --no-bounds-checks (when `no_bounds_checks`), then
// --optimize (when `optimize`), then --link NOT_LINKED (when `link`), then
// --dynamic NAME (when `dynamic`): its build options decide what -o,
// --no-bounds-checks, --optimize and --dynamic would, and
// a workspace can't be given an object to link yet, so rig refuses them,
// once the program has checked. PRINTING_BUILD_PROGRAM, which checks
// clean, must be refused before its top-level #run runs, exit 2: its
// stdout and stderr in one pipe are the line its expression #run printed
// while checking, then the first given's refusal: -o's, else
// --no-bounds-checks', else --optimize's, else --link's, else --dynamic's. With `has_errors`,
// tests/errors/build_type_error.rig's errors come first, and alone: its
// .err, exit 1, and no refusal after. Apart, stdout must be what was
// printed while checking alone and stderr the rest (separate_streams_test).
// Either way rig writes no program. {} when it does, otherwise why not.
static String build_program_options_test(Arena *a, String rig, bool has_errors, bool output, bool no_bounds_checks,
                                         bool link = false, bool dynamic = false, bool optimize = false) {
    String source = str("tests/errors/build_type_error.rig");
    String expected_out = {}, expected_err = {};
    s32 status = 1;
    if (has_errors) {
        if (!read_expected_errors(a, &ERROR_PROGRAMS, str("build_type_error"), &expected_err)) {
            return str("no .err file");
        }
    } else {
        String why = write_printing_build_program(a);
        if (why.count) return why;
        source = str(PRINTING_BUILD_PROGRAM);
        expected_out = str(PRINTED_WHILE_CHECKING);
        expected_err = str(output             ? "rig: error: -o can't be used with a build program; its build options "
                                                "set the output\n"
                           : no_bounds_checks ? "rig: error: --no-bounds-checks can't be used with a build program; "
                                                "its build options set the bounds checks\n"
                           : optimize         ? "rig: error: --optimize can't be used with a build program; its build "
                                                "options set optimize\n"
                           : link             ? "rig: error: --link can't be used with a build program, for now\n"
                                              : "rig: error: --dynamic can't be used with a build program; its "
                                                "build options choose the dynamic libraries\n");
        status = 2;
    }
    String expected = string_printf(a, STR_FMT STR_FMT, STR_ARG(expected_out), STR_ARG(expected_err));
    String program = string_printf(a, ".build/tests/output%s", EXE);
    remove(string_cstr(a, program));
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, source);
    if (output) {
        array_add(&argv, str("-o"));
        array_add(&argv, str(".build/tests/output"));
    }
    if (no_bounds_checks) array_add(&argv, str("--no-bounds-checks"));
    if (optimize) array_add(&argv, str("--optimize"));
    if (link) {
        // A file that can be read, as --link's must be before anything is
        // loaded; never linked, as the build program is refused.
        if (!os_write_file(str(NOT_LINKED), {})) {
            array_free(&argv);
            return string_printf(a, "couldn't write %s: " STR_FMT, NOT_LINKED, STR_ARG(os_error_message(a)));
        }
        array_add(&argv, str("--link"));
        array_add(&argv, str(NOT_LINKED));
    }
    if (dynamic) {
        // A name of no library: the refusal comes before it would be
        // judged.
        array_add(&argv, str("--dynamic"));
        array_add(&argv, str("rayblib"));
    }
    Process_Result built = {};
    bool started = os_run_merged(a, argv, {}, TIMEOUT, &built);
    if (!started) {
        array_free(&argv);
        return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    }
    if (built.timed_out) {
        array_free(&argv);
        return string_printf(a, "rig build took longer than %d seconds", TIMEOUT);
    }
    built.out = normalise_newlines(a, built.out);
    String why = {};
    if (!string_eq(built.out, expected)) {
        why = first_difference(a, "stdout and stderr", expected, built.out);
    } else if (built.exit_code != status) {
        why = string_printf(a, "rig build exited with " STR_FMT ", expected %d", STR_ARG(exit_code_text(a, built.exit_code)),
                            status);
    } else {
        why = separate_streams_test(a, argv, TIMEOUT, status, expected_out, expected_err);
    }
    array_free(&argv);
    if (why.count) return why;
    if (os_file_exists(program)) return string_printf(a, "rig build wrote " STR_FMT, STR_ARG(program));
    return {};
}

static String built_program_test(Arena *a, String program, String directory, String out_file);

// rig build of `source`, copied into `dir` (made if need be) as NAME.rig
// and built there, with `flags` after the program's name, not quiet: its
// object, in dir's own .build, can't then be written by another test
// building the same file at the same time. The program is `dir`/NAME (with
// the host's suffix). rig must exit 0, and, when `optimised`, its report
// must have an optimising line, and otherwise none. {} when it does,
// otherwise why not.
static String build_flagged(Arena *a, String rig, String source, String dir, String name, const char *flags[],
                            s64 flag_count, bool optimised) {
    String text = {};
    if (!os_read_file(a, source, &text)) return string_printf(a, "can't read " STR_FMT, STR_ARG(source));
    String copy = string_printf(a, STR_FMT "/" STR_FMT ".rig", STR_ARG(dir), STR_ARG(name));
    if (!os_make_directories(dir) || !os_write_file(copy, text)) {
        return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(copy), STR_ARG(os_error_message(a)));
    }
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, string_printf(a, STR_FMT ".rig", STR_ARG(name)));
    array_add(&argv, str("-o"));
    array_add(&argv, name);
    for (s64 i = 0; i < flag_count; i++) array_add(&argv, str(flags[i]));
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, dir, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))), built.err);
    }
    bool has_line = find_from(built.out, 0, str(" optimising ")) >= 0;
    if (has_line != optimised) {
        return with_stderr(a, string_printf(a, "the report %s an optimising line", optimised ? "has no" : "has"),
                           built.out);
    }
    return {};
}

// tests/run/hello.rig built with --optimize in .build/tests/optimize-flag:
// its report has an optimising line, and its program prints what hello.out
// holds; then built without it, the report has none.
static String optimize_flag_test(Arena *a, String rig) {
    String dir = str(".build/tests/optimize-flag");
    String optimised = string_printf(a, STR_FMT "/optimised%s", STR_ARG(dir), EXE);
    const char *flags[] = {"--optimize"};
    String why = build_flagged(a, rig, str("tests/run/hello.rig"), dir, str("optimised"), flags, 1, true);
    if (why.count) return why;
    why = built_program_test(a, optimised, {}, str("tests/run/hello.out"));
    if (why.count) return why;
    return build_flagged(a, rig, str("tests/run/hello.rig"), dir, str("plain"), flags, 0, false);
}

// tests/build/options/past_the_end.rig built with --optimize and
// --no-bounds-checks in .build/tests/optimize-unchecked: its index one past
// the end isn't checked, as in the workspace of the same options
// (checked_workspace_test), so it prints what past_the_end.out holds.
static String optimize_unchecked_test(Arena *a, String rig) {
    String dir = str(".build/tests/optimize-unchecked");
    String program = string_printf(a, STR_FMT "/unchecked%s", STR_ARG(dir), EXE);
    const char *flags[] = {"--optimize", "--no-bounds-checks"};
    String why =
        build_flagged(a, rig, str("tests/build/options/past_the_end.rig"), dir, str("unchecked"), flags, 2, true);
    if (why.count) return why;
    return built_program_test(a, program, {}, str("tests/build/options/past_the_end.out"));
}

static String expect_result(Arena *a, const char *what, const Process_Result *r, s32 exit_code, String out,
                            String err);

// tests/build/options/checked.rig built with --optimize alone in
// .build/tests/optimize-checked: --optimize keeps the bounds checks, as a
// workspace's optimize does (checked_workspace_test's checked_fast), so its
// index one past the end stops it: exit 101, nothing on stdout, and
// checked.err on stderr. {} when it does, otherwise why not.
static String optimize_checked_test(Arena *a, String rig) {
    String dir = str(".build/tests/optimize-checked");
    const char *flags[] = {"--optimize"};
    String why = build_flagged(a, rig, str("tests/build/options/checked.rig"), dir, str("checked"), flags, 1, true);
    if (why.count) return why;
    String expected_err = {};
    if (!os_read_file(a, str("tests/build/options/checked.err"), &expected_err)) {
        return str("can't read tests/build/options/checked.err");
    }
    Array<String> command = {};
    array_add(&command, string_printf(a, STR_FMT "/checked%s", STR_ARG(dir), EXE));
    Process_Result ran = {};
    bool started = run(a, command, dir, &ran, &why);
    array_free(&command);
    if (!started) return why;
    return expect_result(a, "checked, built with --optimize", &ran, 101, {}, expected_err);
}

// tests/test/optimize/main.rig tested by `RIG test main.rig` in
// .build/tests/test-optimize/plain, and by `RIG test main.rig --optimize` in
// .build/tests/test-optimize/optimised: each must exit 0, write nothing to
// stderr and print the case's expected.out, and the optimised test
// program's object, .build/main-test.obj (main-test.o on Linux), must be
// smaller than the plain one's by a tenth at least, as LLVM's O2 pipeline
// makes it. The case's own run can't tell a rig test that drops --optimize
// from one that keeps it; this can. {} when it all holds, otherwise why
// not.
static String test_optimize_object_test(Arena *a, String rig) {
    String source = str("tests/test/optimize");
    String text = {}, expected_out = {};
    if (!os_read_file(a, string_printf(a, STR_FMT "/main.rig", STR_ARG(source)), &text) ||
        !os_read_file(a, string_printf(a, STR_FMT "/expected.out", STR_ARG(source)), &expected_out)) {
        return string_printf(a, "can't read " STR_FMT "'s main.rig and expected.out", STR_ARG(source));
    }
    const char *kinds[] = {"plain", "optimised"};
    String objects[2] = {};
    for (int i = 0; i < 2; i++) {
        String dir = string_printf(a, ".build/tests/test-optimize/%s", kinds[i]);
        os_remove_tree(dir);
        String copy = string_printf(a, STR_FMT "/main.rig", STR_ARG(dir));
        if (!os_make_directories(dir) || !os_write_file(copy, text)) {
            return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(copy),
                                 STR_ARG(os_error_message(a)));
        }
        Array<String> argv = {};
        array_add(&argv, rig);
        array_add(&argv, str("test"));
        array_add(&argv, str("main.rig"));
        if (i == 1) array_add(&argv, str("--optimize"));
        Process_Result ran = {};
        String why = {};
        bool started = run(a, argv, dir, &ran, &why);
        array_free(&argv);
        if (!started) return why;
        why = expect_result(a, i == 1 ? "rig test --optimize" : "rig test", &ran, 0, expected_out, {});
        if (why.count) return why;
        String object = string_printf(a, STR_FMT "/.build/main-test%s", STR_ARG(dir), OBJ);
        if (!os_read_file(a, object, &objects[i])) return string_printf(a, "can't read " STR_FMT, STR_ARG(object));
    }
    if (objects[1].count * 10 > objects[0].count * 9) {
        return string_printf(a, "rig test --optimize's object is %lld bytes and rig test's %lld: is it optimised?",
                             (long long)objects[1].count, (long long)objects[0].count);
    }
    return {};
}

// Runs the program at `program` (a path from here) in `directory`: it must
// exit 0, write nothing to stderr, and print what the file at `out_file`
// holds. {} when it does, otherwise why not.
static String built_program_test(Arena *a, String program, String directory, String out_file) {
    String expected_out = {};
    if (!os_read_file(a, out_file, &expected_out)) return string_printf(a, "can't read " STR_FMT, STR_ARG(out_file));
    if (!os_file_exists(program)) return string_printf(a, "rig build wrote no " STR_FMT, STR_ARG(program));
    Array<String> command = {};
    array_add(&command, program);
    Process_Result ran = {};
    String why = {};
    bool started = run(a, command, directory, &ran, &why);
    array_free(&command);
    if (!started) return why;
    if (ran.exit_code != 0) {
        return with_stderr(a,
                           string_printf(a, STR_FMT " exited with " STR_FMT, STR_ARG(program),
                                         STR_ARG(exit_code_text(a, ran.exit_code))),
                           ran.err);
    }
    if (ran.err.count) return with_stderr(a, string_printf(a, STR_FMT " wrote to stderr", STR_ARG(program)), ran.err);
    if (!string_eq(ran.out, expected_out)) {
        return first_difference(a, string_cstr(a, string_printf(a, STR_FMT "'s stdout", STR_ARG(program))),
                                expected_out, ran.out);
    }
    return {};
}

// `RIG build`, with no file, in `dir`, a copy of tests/build/NAME made
// there (emptied first), its stdout and stderr in one pipe when `merged`,
// and with --quiet when `quiet`, so a build that succeeds prints no report
// after what its #runs print. False, with why not, when it couldn't be
// copied, or rig couldn't be run or took too long.
static bool build_copy(Arena *a, String rig, String name, String dir, bool merged, Process_Result *built,
                       String *why, bool quiet = true) {
    String source = string_printf(a, "tests/build/" STR_FMT, STR_ARG(name));
    os_remove_tree(dir);
    if (os_file_exists(dir)) {
        *why = string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
        return false;
    }
    if (!copy_tree(a, source, dir)) {
        *why = string_printf(a, "couldn't copy " STR_FMT " to " STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
        return false;
    }
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    if (quiet) array_add(&argv, str("--quiet"));
    if (!merged) {
        bool started = run(a, argv, dir, built, why);
        array_free(&argv);
        return started;
    }
    bool started = os_run_merged(a, argv, dir, TIMEOUT, built);
    array_free(&argv);
    if (!started) {
        *why = string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
        return false;
    }
    if (built->timed_out) {
        *why = string_printf(a, "rig build took longer than %d seconds", TIMEOUT);
        return false;
    }
    return true;
}

// The names in `list`, one a line, a \r\n's \r dropped, empty lines
// skipped: a tests/build case's expected.programs or expected.absent. The
// array is the caller's to free.
static Array<String> names_in(String list) {
    Array<String> names = {};
    for (s64 start = 0, i = 0; i <= list.count; i++) {
        if (i < list.count && list.data[i] != '\n') continue;
        String name = string_slice(list, start, i - start);
        start = i + 1;
        if (name.count && name.data[name.count - 1] == '\r') name.count--;
        if (name.count) array_add(&names, name);
    }
    return names;
}

static bool read_case_expectation(Arena *a, String source, const char *what, String *expected);

// A case of tests/build: the directory tests/build/NAME, holding build.rig,
// copied to .build/tests/build/NAME (emptied first), where `RIG build
// --quiet` runs with no file. Its exit code, stdout and stderr must be NAME's
// expected.exit, expected.build.out and expected.err, or the host's
// (read_case_expectation; 0 and nothing without them;
// the error file's @NO_SUCH_FILE@ replaced, no_such_file_message), and
// no file expected.absent names, one a line, may be in the copy, as named,
// with the host's executable suffix, or with its object file's: what a
// workspace that failed must not have written. Each program
// expected.programs names, one a line, with the host's suffix added, must be
// there, and run as built_program_test runs it, printing NAME/PROGRAM.out.
// Without expected.programs, rig must make no .build in the copy: it built
// nothing. {} when it all holds, otherwise why not.
static String build_directory_test(Arena *a, String rig, String name) {
    String source = string_printf(a, "tests/build/" STR_FMT, STR_ARG(name));
    String dir = string_printf(a, ".build/tests/build/" STR_FMT, STR_ARG(name));
    s32 expected_exit = 0;
    String why = read_exit_file(a, string_printf(a, STR_FMT "/expected.exit", STR_ARG(source)), &expected_exit);
    if (why.count) return why;
    String expected_out = {}, expected_err = {}, programs = {}, absent = {};
    os_read_file(a, string_printf(a, STR_FMT "/expected.build.out", STR_ARG(source)), &expected_out);
    if (read_case_expectation(a, source, "err", &expected_err)) {
        expected_err = replace_all(a, expected_err, "@NO_SUCH_FILE@", no_such_file_message(a));
    }
    bool has_programs = os_read_file(a, string_printf(a, STR_FMT "/expected.programs", STR_ARG(source)), &programs);
    os_read_file(a, string_printf(a, STR_FMT "/expected.absent", STR_ARG(source)), &absent);

    Process_Result built = {};
    if (!build_copy(a, rig, name, dir, false, &built, &why)) return why;
    // The copy, which holds its rig.lock or none above it, is its build
    // program's project.
    String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    built.err = with_module_placeholders(a, built.err, rig_modules, rig_bin_modules, project);
    if (built.exit_code != expected_exit) {
        return with_stderr(a,
                           string_printf(a, "rig build exited with " STR_FMT ", expected %d",
                                         STR_ARG(exit_code_text(a, built.exit_code)), expected_exit),
                           built.err);
    }
    if (!string_eq(built.err, expected_err)) return first_difference(a, "stderr", expected_err, built.err);
    if (!string_eq(built.out, expected_out)) return first_difference(a, "rig build's stdout", expected_out, built.out);
    why = {};
    Array<String> absent_names = names_in(absent);
    for (s64 i = 0; i < absent_names.count && !why.count; i++) {
        const char *suffixes[] = {"", EXE, OBJ};
        for (const char *suffix : suffixes) {
            String path = string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(dir), STR_ARG(absent_names[i]), suffix);
            if (os_file_exists(path)) {
                why = string_printf(a, "rig build made " STR_FMT ", which expected.absent names", STR_ARG(path));
                break;
            }
        }
    }
    array_free(&absent_names);
    if (why.count) return why;
    if (!has_programs) {
        String nested_build = string_printf(a, STR_FMT "/.build", STR_ARG(dir));
        if (os_file_exists(nested_build)) {
            return string_printf(a, "rig build made " STR_FMT ", but there's no expected.programs",
                                 STR_ARG(nested_build));
        }
        return {};
    }
    Array<String> program_names = names_in(programs);
    for (s64 i = 0; i < program_names.count && !why.count; i++) {
        String program = program_names[i];
        why = built_program_test(a, string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(dir), STR_ARG(program), EXE),
                                 dir, string_printf(a, STR_FMT "/" STR_FMT ".out", STR_ARG(source), STR_ARG(program)));
    }
    array_free(&program_names);
    return why;
}

// The words of `line` as a shell splits them: at spaces and tabs, a double
// quote starting a word, or in one, holding spaces up to the next quote.
// The array is the caller's to free.
static Array<String> shell_words(Arena *a, String line) {
    Array<String> words = {};
    Array<u8> word = {};
    bool in_word = false, quoted = false;
    for (s64 i = 0; i < line.count; i++) {
        u8 c = line.data[i];
        if (c == '"') {
            quoted = !quoted;
            in_word = true;
        } else if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
            if (in_word) array_add(&words, string_copy(a, {word.data, word.count}));
            word.count = 0;
            in_word = false;
        } else {
            array_add(&word, c);
            in_word = true;
        }
    }
    if (in_word) array_add(&words, string_copy(a, {word.data, word.count}));
    array_free(&word);
    return words;
}

static String expect_no_lock_above(Arena *a, String dir);

// A case of tests/test: the directory tests/test/NAME, copied to
// .build/tests/test/NAME (emptied first), where `RIG test` runs with the
// words of NAME/args. Its exit code, stdout and stderr must be NAME's
// expected.exit, expected.out and expected.err, and each executable
// expected.built names, one a line, with the host's suffix added, must be in
// the copy's .build; with no expected.built, the copy must have no .build. A case with no rig.lock of its own, a module's
// directory tested without one say, isn't run when a directory above the
// copy has one (expect_no_lock_above): rig would find that one, and the
// case would test another project. {} when it all holds, otherwise why not.
static String rig_test_case(Arena *a, String rig, String name) {
    String source = string_printf(a, "tests/test/" STR_FMT, STR_ARG(name));
    String dir = string_printf(a, ".build/tests/test/" STR_FMT, STR_ARG(name));
    s32 expected_exit = 0;
    String why = read_exit_file(a, string_printf(a, STR_FMT "/expected.exit", STR_ARG(source)), &expected_exit);
    if (why.count) return why;
    String words = {}, expected_out = {}, expected_err = {}, built = {};
    if (!os_read_file(a, string_printf(a, STR_FMT "/args", STR_ARG(source)), &words)) return str("no args file");
    os_read_file(a, string_printf(a, STR_FMT "/expected.out", STR_ARG(source)), &expected_out);
    os_read_file(a, string_printf(a, STR_FMT "/expected.err", STR_ARG(source)), &expected_err);
    os_read_file(a, string_printf(a, STR_FMT "/expected.built", STR_ARG(source)), &built);
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    if (!copy_tree(a, source, dir)) {
        return string_printf(a, "couldn't copy " STR_FMT " to " STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    if (!os_file_exists(string_printf(a, STR_FMT "/rig.lock", STR_ARG(source)))) {
        why = expect_no_lock_above(a, dir);
        if (why.count) return why;
    }
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("test"));
    Array<String> case_words = shell_words(a, words);
    for (s64 i = 0; i < case_words.count; i++) array_add(&argv, case_words[i]);
    array_free(&case_words);
    Process_Result ran = {};
    bool started = run(a, argv, dir, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    ran.out = with_module_placeholders(a, ran.out, rig_modules, rig_bin_modules, project);
    ran.err = with_module_placeholders(a, ran.err, rig_modules, rig_bin_modules, project);
    if (ran.exit_code != expected_exit) {
        return with_stderr(a,
                           string_printf(a, "rig test exited with " STR_FMT ", expected %d",
                                         STR_ARG(exit_code_text(a, ran.exit_code)), expected_exit),
                           ran.err);
    }
    if (!string_eq(ran.err, expected_err)) return first_difference(a, "stderr", expected_err, ran.err);
    if (!string_eq(ran.out, expected_out)) return first_difference(a, "stdout", expected_out, ran.out);
    Array<String> executables = names_in(built);
    for (s64 i = 0; i < executables.count && !why.count; i++) {
        String path = string_printf(a, STR_FMT "/.build/" STR_FMT "%s", STR_ARG(dir), STR_ARG(executables[i]), EXE);
        if (!os_file_exists(path)) why = string_printf(a, "rig test didn't write " STR_FMT, STR_ARG(path));
    }
    // With nothing expected built, nothing is: no tests, a refused target
    // or a program with errors leaves no .build (spec 10.1).
    String build = string_printf(a, STR_FMT "/.build", STR_ARG(dir));
    if (!why.count && !executables.count && os_file_exists(build)) {
        why = string_printf(a, "rig test made " STR_FMT ", and the case has no expected.built", STR_ARG(build));
    }
    array_free(&executables);
    return why;
}

// `RIG build SUB/build.rig --quiet` run in `dir`, SUB a copy of
// tests/build/NAME made there: rig must exit 0, write nothing to stderr,
// and print NAME's expected.build.out (nothing when there's none). {} when
// it does, otherwise why not.
static String build_elsewhere(Arena *a, String rig, String dir, String name, String sub) {
    String source = string_printf(a, "tests/build/" STR_FMT, STR_ARG(name));
    String copy = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(sub));
    if (!copy_tree(a, source, copy)) {
        return string_printf(a, "couldn't copy " STR_FMT " to " STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(copy),
                             STR_ARG(os_error_message(a)));
    }
    String expected_out = {};
    os_read_file(a, string_printf(a, STR_FMT "/expected.build.out", STR_ARG(source)), &expected_out);
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, string_printf(a, STR_FMT "/build.rig", STR_ARG(sub)));
    array_add(&argv, str("--quiet"));
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, dir, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    if (built.err.count) return with_stderr(a, str("rig build wrote to stderr"), built.err);
    if (!string_eq(built.out, expected_out)) return first_difference(a, "rig build's stdout", expected_out, built.out);
    return {};
}

// Build programs outside the directory rig runs in (spec 7.9), built in
// .build/tests/elsewhere (emptied first) by build_elsewhere:
// tests/build/load_across_files copied to sub, and tests/build/two_workspaces
// to two. Their files, their .build and their programs are all relative to
// their own directories, never to the one rig runs in: sub/game, named by
// its output_name, runs as built_program_test runs it, printing game.out,
// and its object is sub/.build/main.obj (main.o on Linux), its first file's
// name; two/counter, named after its first file, and two/hello run too,
// printing counter.out and hello.out. Neither game, counter, hello nor
// .build appears beside sub and two. {} when it all holds, otherwise why
// not.
static String build_program_elsewhere_test(Arena *a, String rig) {
    String dir = str(".build/tests/elsewhere");
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    if (!os_make_directory(dir)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    String why = build_elsewhere(a, rig, dir, str("load_across_files"), str("sub"));
    if (why.count) return why;
    why = build_elsewhere(a, rig, dir, str("two_workspaces"), str("two"));
    if (why.count) return why;
    String sub = string_printf(a, STR_FMT "/sub", STR_ARG(dir));
    String two = string_printf(a, STR_FMT "/two", STR_ARG(dir));
    why = built_program_test(a, string_printf(a, STR_FMT "/game%s", STR_ARG(sub), EXE), dir,
                             str("tests/build/load_across_files/game.out"));
    if (why.count) return why;
    String object = string_printf(a, STR_FMT "/.build/main%s", STR_ARG(sub), OBJ);
    if (!os_file_exists(object)) return string_printf(a, "no " STR_FMT, STR_ARG(object));
    why = built_program_test(a, string_printf(a, STR_FMT "/counter%s", STR_ARG(two), EXE), dir,
                             str("tests/build/two_workspaces/counter.out"));
    if (why.count) return why;
    why = built_program_test(a, string_printf(a, STR_FMT "/hello%s", STR_ARG(two), EXE), dir,
                             str("tests/build/two_workspaces/hello.out"));
    if (why.count) return why;
    String strays[] = {string_printf(a, STR_FMT "/game%s", STR_ARG(dir), EXE),
                       string_printf(a, STR_FMT "/counter%s", STR_ARG(dir), EXE),
                       string_printf(a, STR_FMT "/hello%s", STR_ARG(dir), EXE),
                       string_printf(a, STR_FMT "/.build", STR_ARG(dir))};
    for (String stray : strays) {
        if (os_file_exists(stray)) return string_printf(a, "rig build wrote " STR_FMT, STR_ARG(stray));
    }
    return {};
}

// tests/build/options's checked and checked_fast workspaces build the same
// code, checked.rig, unoptimised and optimised (spec 10.2), and stop the
// same way, so only their objects tell them apart. Built in
// .build/tests/optimised (build_copy), checked_fast's,
// .build/checked_fast.obj (checked_fast.o on Linux), must be smaller than
// checked's, .build/checked.obj, by a tenth at least, as LLVM's O2
// pipeline makes it: its index is known while compiling, so its main is
// the failed check's call alone, with no array in a stack slot. (sums.rig's
// optimised object is no measure: its data is known only at run time, and
// what the optimiser adds to run its loops fast, and to tell a debugger
// where its locals are, nearly makes up for what it takes away.) {}
// when it is, otherwise why not.
static String optimised_object_test(Arena *a, String rig) {
    String dir = str(".build/tests/optimised");
    Process_Result built = {};
    String why = {};
    if (!build_copy(a, rig, str("options"), dir, false, &built, &why)) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    String plain_path = string_printf(a, STR_FMT "/.build/checked%s", STR_ARG(dir), OBJ);
    String fast_path = string_printf(a, STR_FMT "/.build/checked_fast%s", STR_ARG(dir), OBJ);
    String plain = {}, fast = {};
    if (!os_read_file(a, plain_path, &plain)) return string_printf(a, "can't read " STR_FMT, STR_ARG(plain_path));
    if (!os_read_file(a, fast_path, &fast)) return string_printf(a, "can't read " STR_FMT, STR_ARG(fast_path));
    if (fast.count * 10 > plain.count * 9) {
        return string_printf(a, STR_FMT " is %lld bytes and " STR_FMT " %lld: is it optimised?", STR_ARG(fast_path),
                             (long long)fast.count, STR_ARG(plain_path), (long long)plain.count);
    }
    return {};
}

// tests/build/options built in .build/tests/checked (build_copy): its
// checked workspace, built with the default build options, has its indexes
// bounds-checked (spec 10.2), and so has its checked_fast workspace, the
// same program optimised, so both programs, checked and checked_fast, stop
// at its index one past the end: exit 101, nothing on stdout, and
// checked.err on stderr. Its asserted workspace, built optimised and with
// bounds_checks false, still checks its assert (Basic's, spec 8.1), and
// stops so too, with asserted.err. {} when they do, otherwise why not.
static String checked_workspace_test(Arena *a, String rig) {
    String dir = str(".build/tests/checked");
    Process_Result built = {};
    String why = {};
    if (!build_copy(a, rig, str("options"), dir, false, &built, &why)) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    struct Stopped {
        const char *name;
        const char *err;  // what it writes to stderr, in tests/build/options
    };
    const Stopped stopped[] = {
        {"checked", "checked.err"},
        {"checked_fast", "checked.err"},
        {"asserted", "asserted.err"},
    };
    for (const Stopped &s : stopped) {
        String err_path = string_printf(a, "tests/build/options/%s", s.err);
        String expected_err = {};
        if (!os_read_file(a, err_path, &expected_err)) {
            return string_printf(a, "can't read " STR_FMT, STR_ARG(err_path));
        }
        String program = string_printf(a, STR_FMT "/%s%s", STR_ARG(dir), s.name, EXE);
        if (!os_file_exists(program)) return string_printf(a, "rig build wrote no " STR_FMT, STR_ARG(program));
        Array<String> command = {};
        array_add(&command, program);
        Process_Result ran = {};
        bool started = run(a, command, dir, &ran, &why);
        array_free(&command);
        if (!started) return why;
        if (ran.exit_code != 101) {
            return with_stderr(a,
                               string_printf(a, STR_FMT " exited with " STR_FMT ", expected 101", STR_ARG(program),
                                             STR_ARG(exit_code_text(a, ran.exit_code))),
                               ran.err);
        }
        if (!string_eq(ran.err, expected_err)) return first_difference(a, "stderr", expected_err, ran.err);
        if (ran.out.count) {
            return first_difference(a, string_cstr(a, string_printf(a, STR_FMT "'s stdout", STR_ARG(program))), {},
                                    ran.out);
        }
    }
    return {};
}

// tests/build/NAME built in .build/tests/workspace-order/NAME (build_copy,
// without --quiet: the build fails, so no report comes out among the
// rest), rig's stdout and stderr in one pipe: each compilation's output,
// what its #runs print and its diagnostics, comes out when it ends, before
// the next workspace is compiled, and so does a workspace's file that can't
// be read.
// With errors_first, NAME's expected.err comes out before its
// expected.build.out: workspace_errors's, where the build program's error
// about its empty workspace, then the broken and failing workspaces', and
// then its error about the nested workspace, a build program, printed
// right then, come before what the fine workspace's top-level #run prints. Otherwise after it:
// workspace_unreadable's, where what the build program's #run prints comes
// before the workspaces' files that can't be read are said. stdout is a
// pipe, so C buffers it, and rig flushes it before writing to stderr. Exit
// 1. {} when it all holds, otherwise why not.
static String workspace_output_order_test(Arena *a, String rig, String name, bool errors_first) {
    String source = string_printf(a, "tests/build/" STR_FMT, STR_ARG(name));
    String err = {}, out = {};
    if (!os_read_file(a, string_printf(a, STR_FMT "/expected.err", STR_ARG(source)), &err) ||
        !os_read_file(a, string_printf(a, STR_FMT "/expected.build.out", STR_ARG(source)), &out)) {
        return string_printf(a, "can't read " STR_FMT "'s expected.err or expected.build.out", STR_ARG(source));
    }
    err = replace_all(a, err, "@NO_SUCH_FILE@", no_such_file_message(a));
    String expected = errors_first ? string_printf(a, STR_FMT STR_FMT, STR_ARG(err), STR_ARG(out))
                                   : string_printf(a, STR_FMT STR_FMT, STR_ARG(out), STR_ARG(err));
    Process_Result built = {};
    String why = {};
    os_make_directory(str(".build/tests/workspace-order"));
    String dir = string_printf(a, ".build/tests/workspace-order/" STR_FMT, STR_ARG(name));
    if (!build_copy(a, rig, name, dir, true, &built, &why, false)) return why;
    built.out = normalise_newlines(a, built.out);
    if (!string_eq(built.out, expected)) return first_difference(a, "stdout and stderr", expected, built.out);
    if (built.exit_code != 1) {
        return string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, built.exit_code)));
    }
    return {};
}

// rig build ../../../tests/run/hello.rig, run in .build/tests/DIR_NAME.
static bool build_hello_in(Arena *a, String rig, String dir, Process_Result *built, String *why) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("../../../tests/run/hello.rig"));
    bool started = run(a, argv, dir, built, why);
    array_free(&argv);
    return started;
}

// rig build without -o, run from another directory, with no .build/ there:
// rig must create .build/ and write the object in it, and the program beside
// it, both in the directory it runs in.
static String default_output_test(Arena *a, String rig) {
    String dir = str(".build/tests/default-output");
    os_make_directory(dir);
    String program = string_printf(a, STR_FMT "/hello%s", STR_ARG(dir), EXE);
    String object = string_printf(a, STR_FMT "/.build/hello%s", STR_ARG(dir), OBJ);
    // Whatever an earlier run left, gone, so rig has to make it all again.
    remove(string_cstr(a, program));
    if (!remove_nested_build(a, dir)) return str("couldn't remove the last run's .build/");

    Process_Result built = {};
    String why = {};
    if (!build_hello_in(a, rig, dir, &built, &why)) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    if (!os_file_exists(object)) return string_printf(a, "no " STR_FMT, STR_ARG(object));
    if (!os_file_exists(program)) return string_printf(a, "no " STR_FMT, STR_ARG(program));

    Array<String> hello = {};
    array_add(&hello, program);
    Process_Result ran = {};
    bool started = run(a, hello, {}, &ran, &why);
    array_free(&hello);
    if (!started) return why;
    if (!string_eq(ran.out, str("Hello, World!\n"))) return first_difference(a, "stdout", str("Hello, World!\n"), ran.out);
    return {};
}

// tests/run/division_by_zero, run with its stdout and stderr in one pipe, as
// `prog 2>&1 | less` or a CI log has them: the line it printed before the
// runtime error must come out first, then the error. stdout is a pipe, so
// C buffers it, and the runtime flushes it before writing the message. Its
// .out and then its .err, in one stream.
static String merged_output_test(Arena *a, String rig) {
    String name = str("division_by_zero");
    String program = string_printf(a, ".build/tests/merged-output%s", EXE);
    remove(string_cstr(a, program));
    Array<String> argv = build_command(a, rig, "tests/run", name, program);
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, {}, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    String out = {}, err = {};
    if (!os_read_file(a, str("tests/run/division_by_zero.out"), &out) ||
        !os_read_file(a, str("tests/run/division_by_zero.err"), &err)) {
        return str("can't read division_by_zero's .out or .err");
    }
    String expected = string_printf(a, STR_FMT STR_FMT, STR_ARG(out), STR_ARG(err));

    Array<String> command = {};
    array_add(&command, program);
    Process_Result ran = {};
    started = os_run_merged(a, command, {}, TIMEOUT, &ran);
    array_free(&command);
    if (!started) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(program), STR_ARG(os_error_message(a)));
    if (ran.timed_out) return string_printf(a, STR_FMT " took longer than %d seconds", STR_ARG(program), TIMEOUT);
    ran.out = normalise_newlines(a, ran.out);
    if (!string_eq(ran.out, expected)) return first_difference(a, "stdout and stderr", expected, ran.out);
    if (ran.exit_code != 101) return string_printf(a, "exit code " STR_FMT ", expected 101", STR_ARG(exit_code_text(a, ran.exit_code)));
    return {};
}

// Basic's print_error and print_error_string between lines printed to
// standard output, then a command run by run_command_with_output that
// writes to standard error, with stdout and stderr in one pipe: each line
// must come out where it was written. stdout is a pipe, so C buffers it,
// and Basic flushes C's streams before it writes to standard error, as the
// runtime does before a runtime error, and before it runs the command. The
// program is written here, in .build/tests, and run compiled and then
// interpreted (bin/unit-tests --interpret), each exiting 0 with the same
// six lines.
static String print_error_order_test(Arena *a, String rig, String unit_tests) {
    String name = str("print_error_order");
    String source = string_printf(a, ".build/tests/" STR_FMT ".rig", STR_ARG(name));
    String text = str("#import \"Basic\";\n"
                      "main :: () {\n"
                      "    print_line(\"out 1\");\n"
                      "    print_error(\"err {}\\n\", 1);\n"
                      "    print_line(\"out 2\");\n"
                      "    print_error_string(\"err 2\\n\");\n"
                      "    print_line(\"out 3\");\n"
                      "    run_command_with_output(\"1>&2 echo err 3\", HEAP_ALLOCATOR);\n"
                      "}\n");
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String expected = str("out 1\nerr 1\nout 2\nerr 2\nout 3\nerr 3\n");

    String program = string_printf(a, ".build/tests/" STR_FMT "%s", STR_ARG(name), EXE);
    remove(string_cstr(a, program));
    Array<String> argv = build_command(a, rig, ".build/tests", name, program);
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, {}, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }

    for (s32 interpreted = 0; interpreted < 2; interpreted++) {
        Array<String> command = {};
        if (interpreted) {
            array_add(&command, unit_tests);
            array_add(&command, str("--interpret"));
            array_add(&command, source);
        } else {
            array_add(&command, program);
        }
        s32 timeout = interpreted ? INTERPRETED_TIMEOUT : TIMEOUT;
        const char *how = interpreted ? "interpreted" : "compiled";
        Process_Result ran = {};
        started = os_run_merged(a, command, {}, timeout, &ran);
        array_free(&command);
        if (!started) {
            return string_printf(a, "couldn't run it %s: " STR_FMT, how, STR_ARG(os_error_message(a)));
        }
        if (ran.timed_out) return string_printf(a, "it took longer than %d seconds %s", timeout, how);
        ran.out = normalise_newlines(a, ran.out);
        if (!string_eq(ran.out, expected)) {
            return first_difference(a, string_cstr(a, string_printf(a, "stdout and stderr, %s", how)), expected,
                                    ran.out);
        }
        if (ran.exit_code != 0) {
            return string_printf(a, "exit code " STR_FMT " %s, expected 0", STR_ARG(exit_code_text(a, ran.exit_code)), how);
        }
    }
    return {};
}

// A command run by Basic's run_command that reads a line from its standard
// input, which is the program's own: the runner gives the program the line
// hello, and the command must echo it back between brackets, after the
// line the program printed before it. cmd.exe's set /p reads the line, and
// sh's read. The program is written here, in .build/tests, and run
// compiled and then interpreted (bin/unit-tests --interpret), each exiting
// 0 with the same three lines.
static String command_input_test(Arena *a, String rig, String unit_tests) {
    String name = str("command_input");
    String source = string_printf(a, ".build/tests/" STR_FMT ".rig", STR_ARG(name));
    String text = str("#import \"Basic\";\n"
                      "main :: () {\n"
                      "    print_line(\"before the command\");\n"
                      "    #if OS == .WINDOWS {\n"
                      "        status := run_command(\"set /p LINE=& call echo [%LINE%]\", HEAP_ALLOCATOR);\n"
                      "    } else {\n"
                      "        status := run_command(\"read line; echo \\\"[$line]\\\"\", HEAP_ALLOCATOR);\n"
                      "    }\n"
                      "    print(\"status {}\\n\", status);\n"
                      "}\n");
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String expected = str("before the command\n[hello]\nstatus 0\n");

    String program = string_printf(a, ".build/tests/" STR_FMT "%s", STR_ARG(name), EXE);
    String why = build_program(a, build_command(a, rig, ".build/tests", name, program), {}, program);
    if (why.count) return why;

#ifdef _WIN32
    // cmd.exe expands %LINE% when it reads the line, before set /p runs, so
    // a LINE the runner was started with would be echoed in place of hello:
    // it is unset for the two runs and put back afterwards.
    static wchar_t saved[32768];
    DWORD saved_length = GetEnvironmentVariableW(L"LINE", saved, 32768);
    SetEnvironmentVariableW(L"LINE", nullptr);
#endif
    for (s32 interpreted = 0; interpreted < 2; interpreted++) {
        Array<String> command = {};
        if (interpreted) {
            array_add(&command, unit_tests);
            array_add(&command, str("--interpret"));
            array_add(&command, source);
        } else {
            array_add(&command, program);
        }
        s32 timeout = interpreted ? INTERPRETED_TIMEOUT : TIMEOUT;
        const char *how = interpreted ? "interpreted" : "compiled";
        Process_Result ran = {};
        bool started = os_run_with_input(a, command, {}, timeout, str("hello\n"), &ran);
        array_free(&command);
        if (!started) {
            why = string_printf(a, "couldn't run it %s: " STR_FMT, how, STR_ARG(os_error_message(a)));
            break;
        }
        if (ran.timed_out) {
            why = string_printf(a, "it took longer than %d seconds %s", timeout, how);
            break;
        }
        ran.out = normalise_newlines(a, ran.out);
        if (!string_eq(ran.out, expected)) {
            why = with_stderr(
                a, first_difference(a, string_cstr(a, string_printf(a, "stdout, %s", how)), expected, ran.out),
                ran.err);
            break;
        }
        if (ran.exit_code != 0) {
            why = with_stderr(
                a, string_printf(a, "exit code " STR_FMT " %s, expected 0", STR_ARG(exit_code_text(a, ran.exit_code)), how),
                ran.err);
            break;
        }
    }
#ifdef _WIN32
    SetEnvironmentVariableW(L"LINE", saved_length > 0 && saved_length < 32768 ? saved : nullptr);
#endif
    return why;
}

#ifdef _WIN32
// The shell Basic's run_command_with_output starts on Windows: the one
// %COMSPEC% names, or cmd.exe when it is unset or empty. A program that
// captures "echo hi& exit 3" is run with COMSPEC unset, set to "", and set
// to a copy of cmd.exe in a directory whose name has a space, each of which
// must give hi\r\n and 3; and with COMSPEC naming a shell that isn't there,
// which must give no output and -1. Beside that directory is a file named
// as its first word, .exe added, which isn't a program: were the path not
// in quotes, CreateProcessW would try it first, as it tries each word of an
// unquoted path in turn, and fail. The runner's own COMSPEC is put back
// afterwards, and the copy, its directory and the file deleted. Compiled
// only: interpret mode runs the same Basic.
static String comspec_test(Arena *a, String rig) {
    String name = str("comspec");
    String source = string_printf(a, ".build/tests/" STR_FMT ".rig", STR_ARG(name));
    String text = str("#import \"Basic\";\n"
                      "main :: () {\n"
                      "    output, status := run_command_with_output(\"echo hi& exit 3\", HEAP_ALLOCATOR);\n"
                      "    print(\"{} {}\\n\", output == \"hi\\r\\n\", status);\n"
                      "}\n");
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String program = string_printf(a, ".build/tests/" STR_FMT "%s", STR_ARG(name), EXE);
    String why = build_program(a, build_command(a, rig, ".build/tests", name, program), {}, program);
    if (why.count) return why;

    String shell_directory = str(".build/tests/shell copy");
    const wchar_t *shell_copy = L".build\\tests\\shell copy\\cmd.exe";
    String decoy = str(".build/tests/shell.exe");
    wchar_t system_shell[MAX_PATH + 16];
    UINT length = GetSystemDirectoryW(system_shell, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return str("couldn't find the system's directory");
    wcscpy(system_shell + length, L"\\cmd.exe");
    // A failure from here on still reaches the deletions at the end, so
    // that no copy of cmd.exe is left behind.
    os_make_directory(shell_directory);
    if (!CopyFileW(system_shell, shell_copy, FALSE)) {
        why = str("couldn't copy cmd.exe");
    } else if (!os_write_file(decoy, str("not a program\n"))) {
        why = string_printf(a, "couldn't write " STR_FMT, STR_ARG(decoy));
    }

    static wchar_t saved[32768];
    DWORD saved_length = GetEnvironmentVariableW(L"COMSPEC", saved, 32768);
    struct Case {
        const wchar_t *value;  // null: unset
        const char *what;
        const char *expected;
    };
    Case cases[] = {
        {nullptr, "unset", "true 3\n"},
        {L"", "set to \"\"", "true 3\n"},
        {shell_copy, "a path with a space", "true 3\n"},
        {L".build\\tests\\no such shell.exe", "a shell that isn't there", "false -1\n"},
    };
    for (const Case &c : cases) {
        if (why.count) break;
        SetEnvironmentVariableW(L"COMSPEC", c.value);
        Array<String> command = {};
        array_add(&command, program);
        Process_Result ran = {};
        bool started = run(a, command, {}, &ran, &why);
        array_free(&command);
        if (!started) break;
        if (!string_eq(ran.out, str(c.expected))) {
            why = with_stderr(a,
                              first_difference(a, string_cstr(a, string_printf(a, "stdout, COMSPEC %s", c.what)),
                                               str(c.expected), ran.out),
                              ran.err);
            break;
        }
        if (ran.exit_code != 0) {
            why = with_stderr(a,
                              string_printf(a, "exit code " STR_FMT " with COMSPEC %s, expected 0",
                                            STR_ARG(exit_code_text(a, ran.exit_code)), c.what),
                              ran.err);
            break;
        }
    }
    SetEnvironmentVariableW(L"COMSPEC", saved_length > 0 && saved_length < 32768 ? saved : nullptr);
    DeleteFileW(shell_copy);
    _rmdir(string_cstr(a, shell_directory));
    remove(string_cstr(a, decoy));
    return why;
}
#endif

#ifndef _WIN32
// run_command_with_output's read of the pipe, stopped by a signal: the
// program installs a SIGALRM handler with sigaction, without SA_RESTART,
// and a timer that fires 100 ms later, while the command still sleeps its
// half second, so the read gives -1 with EINTR before the command writes.
// Basic must read again, and give the whole output and the command's
// status 0. Then the same program interpreted, where C can't call the
// handler, a Rig procedure (spec 10.8): the signal, sent to the process,
// comes on the compiler's main thread, outside every C call of the
// program's, so the process ends with a line that says so. Linux only, as
// Windows has no signals that stop a read.
static String interrupted_read_test(Arena *a, String rig, String unit_tests) {
    String name = str("interrupted_read");
    String source = string_printf(a, ".build/tests/" STR_FMT ".rig", STR_ARG(name));
    String text = str("#import \"Basic\";\n"
                      "C_Sigaction :: struct { handler: (signal: s32) #c_call; mask: [16]u64; flags: s32; pad: s32;"
                      " restorer: *void; }\n"
                      "C_Timer :: struct { interval_seconds: s64; interval_microseconds: s64; seconds: s64;"
                      " microseconds: s64; }\n"
                      "sigaction :: (signal: s32, action: *C_Sigaction, old: *C_Sigaction) -> s32 #foreign libc;\n"
                      "setitimer :: (which: s32, value: *C_Timer, old: *C_Timer) -> s32 #foreign libc;\n"
                      "alarms := 0;\n"
                      "on_alarm :: (signal: s32) #c_call { alarms += 1; }\n"
                      "main :: () {\n"
                      "    action : C_Sigaction;\n"
                      "    action.handler = on_alarm;\n"
                      "    timer : C_Timer;\n"
                      "    timer.microseconds = 100000;\n"
                      "    if sigaction(14, *action, null) != 0 || setitimer(0, *timer, null) != 0 {\n"
                      "        print_line(\"no alarm\");\n"
                      "        return;\n"
                      "    }\n"
                      "    output, status := run_command_with_output(\"sleep 0.5; echo done\", HEAP_ALLOCATOR);\n"
                      "    print(\"[{}] {} {}\\n\", output, status, alarms);\n"
                      "}\n");
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String expected = str("[done\n] 0 1\n");

    String program = string_printf(a, ".build/tests/" STR_FMT, STR_ARG(name));
    remove(string_cstr(a, program));
    Array<String> argv = build_command(a, rig, ".build/tests", name, program);
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, {}, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }

    Array<String> command = {};
    array_add(&command, program);
    Process_Result ran = {};
    started = os_run_merged(a, command, {}, TIMEOUT, &ran);
    array_free(&command);
    if (!started) return string_printf(a, "couldn't run it: " STR_FMT, STR_ARG(os_error_message(a)));
    if (ran.timed_out) return string_printf(a, "it took longer than %d seconds", TIMEOUT);
    if (!string_eq(ran.out, expected)) return first_difference(a, "stdout and stderr", expected, ran.out);
    if (ran.exit_code != 0) {
        return string_printf(a, "exit code " STR_FMT ", expected 0", STR_ARG(exit_code_text(a, ran.exit_code)));
    }

    Array<String> interpreted = {};
    array_add(&interpreted, unit_tests);
    array_add(&interpreted, str("--interpret"));
    array_add(&interpreted, source);
    started = os_run_merged(a, interpreted, {}, INTERPRETED_TIMEOUT, &ran);
    array_free(&interpreted);
    if (!started) return string_printf(a, "couldn't interpret it: " STR_FMT, STR_ARG(os_error_message(a)));
    if (ran.timed_out) return string_printf(a, "interpreted, it took longer than %d seconds", INTERPRETED_TIMEOUT);
    expected = str("rig: error: C called a Rig procedure on another thread, from a signal, or as the compiler ended; "
                   "a Rig procedure can't be passed to C at compile time, for now\n");
    if (!string_eq(ran.out, expected)) return first_difference(a, "interpreted, stdout and stderr", expected, ran.out);
    if (ran.exit_code != 1) {
        return string_printf(a, "interpreted, exit code " STR_FMT ", expected 1",
                             STR_ARG(exit_code_text(a, ran.exit_code)));
    }
    return {};
}
#endif

// rig build of a program whose top-level #runs print and then fail, its
// stdout and stderr in one pipe: what the runs printed must come out first,
// then the diagnostics, which rig prints after the runs (driver.cpp), or with
// `exits`, as a last run that prints a line and calls exit(3) ends rig
// (diag_print_at_exit). stdout is a pipe, so C buffers it, and rig flushes
// it before writing them. The program is written here, in .build/tests, as
// a tests/errors program mustn't print.
static String run_output_order_test(Arena *a, String rig, bool exits) {
    String name = exits ? str("run_output_order_exit") : str("run_output_order");
    String source = string_printf(a, ".build/tests/" STR_FMT ".rig", STR_ARG(name));
    String text = string_printf(a,
                                "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                "exit :: (status: s32) #foreign libc;\n"
                                "#run { puts(\"the first run's line\"); a : [1]int; i := 2; a[i] = 0; }\n"
                                "%s"
                                "main :: () { }\n",
                                exits ? "#run { puts(\"before exit\"); exit(3); }\n" : "");
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String expected = string_printf(
        a,
        "the first run's line\n"
        "%s" STR_FMT ":3:1: error: #run failed: runtime error: index 2 is out of bounds (count 1)\n"
        "    #run { puts(\"the first run's line\"); a : [1]int; i := 2; a[i] = 0; }\n"
        "    ^\n"
        "    in #run (" STR_FMT ":3:59)\n",
        exits ? "before exit\n" : "", STR_ARG(source), STR_ARG(source));

    String program = string_printf(a, ".build/tests/" STR_FMT "%s", STR_ARG(name), EXE);
    Array<String> argv = build_command(a, rig, ".build/tests", name, program);
    Process_Result built = {};
    bool started = os_run_merged(a, argv, {}, TIMEOUT, &built);
    array_free(&argv);
    if (!started) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    if (built.timed_out) return string_printf(a, "rig build took longer than %d seconds", TIMEOUT);
    built.out = normalise_newlines(a, built.out);
    if (!string_eq(built.out, expected)) return first_difference(a, "stdout and stderr", expected, built.out);
    s32 status = exits ? 3 : 1;
    if (built.exit_code != status) {
        return string_printf(a, "rig build exited with " STR_FMT ", expected %d", STR_ARG(exit_code_text(a, built.exit_code)),
                             status);
    }
    return {};
}

// rig build where .build/ is a file, so rig can't create the directory, or
// where the object file's name is a directory, so it can't write it: rig
// must say which path, exit with 1, and print nothing on stdout, no report
// of the phases it did finish.
static String unwritable_test(Arena *a, String rig, bool object_blocked) {
    String dir = object_blocked ? str(".build/tests/object-is-a-directory") : str(".build/tests/build-is-a-file");
    os_make_directory(dir);
    if (!remove_nested_build(a, dir)) return str("couldn't remove the last run's .build/");
    String nested_build = string_printf(a, STR_FMT "/.build", STR_ARG(dir));
    const char *expected = nullptr;
    if (object_blocked) {
        String object = string_printf(a, STR_FMT "/hello%s", STR_ARG(nested_build), OBJ);
        if (!os_make_directory(nested_build) || !os_make_directory(object)) {
            return string_printf(a, "couldn't make " STR_FMT, STR_ARG(object));
        }
        expected = *EXE ? "rig: error: cannot write '.build/hello.obj': " : "rig: error: cannot write '.build/hello.o': ";
    } else {
        if (!os_write_file(nested_build, str("a file, not a directory\n"))) return str("couldn't write .build as a file");
        expected = "rig: error: cannot create '.build': ";
    }

    Process_Result built = {};
    String why = {};
    if (!build_hello_in(a, rig, dir, &built, &why)) return why;
    if (built.exit_code != 1) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, built.exit_code))),
            built.err);
    }
    if (!starts_with(built.err, expected)) {
        return string_printf(a, "stderr: expected \"%s...\", got \"" STR_FMT "\"", expected, STR_ARG(built.err));
    }
    if (built.out.count) return first_difference(a, "rig build's stdout", {}, built.out);
    return {};
}

// rig build sub/build.rig, run in .build/tests/objects-blocked (emptied
// first), where sub/.build is a file: the build program's workspace, whose
// top-level #run prints a line, can't have its object written, since its
// .build is relative to the build program's directory (spec 7.9). Its
// stdout and stderr in one pipe must be that line, then rig's error naming
// sub/.build, and nothing after it (no report), and rig must exit 1. stdout
// is a pipe, so C buffers it, and rig flushes it before saying the error.
// The files are written here, as a case of tests/build has no .build file
// and its stderr has no reason in it, which is the system's.
static String workspace_unwritable_test(Arena *a, String rig) {
    String dir = str(".build/tests/objects-blocked");
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    String sub = string_printf(a, STR_FMT "/sub", STR_ARG(dir));
    if (!os_make_directory(dir) || !os_make_directory(sub)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(sub), STR_ARG(os_error_message(a)));
    }
    String build_program = string_printf(a, STR_FMT "/build.rig", STR_ARG(sub));
    String program = string_printf(a, STR_FMT "/blocked.rig", STR_ARG(sub));
    String nested_build = string_printf(a, STR_FMT "/.build", STR_ARG(sub));
    if (!os_write_file(build_program, str("#import \"Compiler\";\n"
                                          "\n"
                                          "#run {\n"
                                          "    w := create_workspace(\"blocked\");\n"
                                          "    add_build_file(w, \"blocked.rig\");\n"
                                          "}\n")) ||
        !os_write_file(program, str("puts :: (s: *u8) -> s32 #foreign libc;\n"
                                    "\n"
                                    "#run puts(\"compiling\");\n"
                                    "\n"
                                    "main :: () { }\n")) ||
        !os_write_file(nested_build, str("a file, not a directory\n"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT, STR_ARG(sub));
    }
    const char *expected = "compiling\nrig: error: cannot create 'sub/.build': ";

    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("sub/build.rig"));
    Process_Result built = {};
    bool started = os_run_merged(a, argv, dir, TIMEOUT, &built);
    array_free(&argv);
    if (!started) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    if (built.timed_out) return string_printf(a, "rig build took longer than %d seconds", TIMEOUT);
    built.out = normalise_newlines(a, built.out);
    bool third_line = false;
    line_of(built.out, 2, &third_line);
    if (!starts_with(built.out, expected) || third_line) {
        return string_printf(a, "stdout and stderr: expected \"%s...\" and no line after it, got \"" STR_FMT "\"", expected,
                             STR_ARG(built.out));
    }
    if (built.exit_code != 1) {
        return string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, built.exit_code)));
    }
    return {};
}

// `command` ("check", "stdin-for", "build" or "interpret" of
// tests/run/hello.rig, or "missing" or "bindings", below) by copies of rig
// and bin/unit-tests in .build/tests/no-preload/bin, with no modules/ beside
// them or above: the error, alone, status 1, nothing on stdout, and for
// build no .build/ nor program made. A broken installation, rig without its
// modules: every program imports Preload (spec 2.14), so rig says it can't
// find it, in the words of an #import's (with the copy's two places, made
// placeholders as for any program's), before anything is checked, built or
// run, and before what --stdin-for's file is to the program. Only the
// program the command runs is copied: rig for check, stdin-for, build and
// bindings, bin/unit-tests for interpret.
//
// "missing" is rig check of a main file that isn't there: Preload is looked
// for once the main file is read (spec 10.1), so the main file that can't
// be read is said, alone, not the missing Preload.
//
// "bindings" is rig bindings h.h -o o.rig --library lib, of a header with a
// struct, with libclang copied beside rig: the header is read, but the
// check that loads the bindings as Rig finds no Preload, and says so, as
// rig build would; no o.rig is written. libclang is left in the copy's
// directory, which the other commands never load.
static String no_preload_test(Arena *a, String rig, String unit_tests, const char *command) {
    bool interpreted = strcmp(command, "interpret") == 0;
    bool missing = strcmp(command, "missing") == 0;
    bool bindings = strcmp(command, "bindings") == 0;
    const char *name = interpreted ? "unit-tests" : "rig";
    String dir = str(".build/tests/no-preload");
    String bin = string_printf(a, STR_FMT "/bin", STR_ARG(dir));
    String copy = string_printf(a, STR_FMT "/%s%s", STR_ARG(bin), name, EXE);
    os_make_directory(dir);
    os_make_directory(bin);
    if (!copy_program(a, interpreted ? unit_tests : rig, copy)) {
        return string_printf(a, "couldn't copy %s to " STR_FMT ": " STR_FMT, name, STR_ARG(copy),
                             STR_ARG(os_error_message(a)));
    }
    // Neither of the copy's places is there, nor anything an earlier run
    // left, so the copy finds no Preload, and a build that went on would
    // have to make everything again.
    String program = string_printf(a, STR_FMT "/hello%s", STR_ARG(dir), EXE);
    String gone[3] = {string_printf(a, STR_FMT "/modules", STR_ARG(bin)),
                      string_printf(a, STR_FMT "/modules", STR_ARG(dir)), program};
    for (String path : gone) {
        os_remove_tree(path);
        if (os_file_exists(path)) return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(path));
    }
    if (!remove_nested_build(a, dir)) return str("couldn't remove the last run's .build/");
    String output = string_printf(a, STR_FMT "/o.rig", STR_ARG(dir));
    if (bindings) {
        String rig_dir = string_slice(rig, 0, rig.count - path_last_name(rig, HOST_IS_WINDOWS).count);
        String from = string_printf(a, STR_FMT "%s", STR_ARG(rig_dir), LIBCLANG_FILE);
        String to = string_printf(a, STR_FMT "/%s", STR_ARG(bin), LIBCLANG_FILE);
        if (!copy_program(a, from, to)) {
            return string_printf(a, "couldn't copy " STR_FMT ": " STR_FMT, STR_ARG(from), STR_ARG(os_error_message(a)));
        }
        String header = string_printf(a, STR_FMT "/h.h", STR_ARG(dir));
        if (!os_write_file(header, str("struct P { char c; int i; };\nvoid f(struct P p);\n"))) {
            return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(header), STR_ARG(os_error_message(a)));
        }
        remove(string_cstr(a, output));
        if (os_file_exists(output)) return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(output));
    }

    // "stdin-for" is rig check hello.rig --stdin-for nope.rig, nothing on
    // stdin: a file the program doesn't load, which the loader, stopping at
    // the missing Preload, never got as far as looking for. The missing
    // Preload is said, not that the program doesn't load the file.
    bool stdin_for = strcmp(command, "stdin-for") == 0;
    Array<String> argv = {};
    array_add(&argv, copy);
    if (bindings) {
        const char *words[] = {"bindings", "h.h", "-o", "o.rig", "--library", "lib"};
        for (const char *word : words) array_add(&argv, str(word));
    } else {
        array_add(&argv, interpreted ? str("--interpret") : stdin_for || missing ? str("check") : str(command));
        array_add(&argv, missing ? str("../../../tests/missing.rig") : str("../../../tests/run/hello.rig"));
    }
    Process_Result r = {};
    String why = {};
    bool started;
    if (stdin_for) {
        array_add(&argv, str("--stdin-for"));
        array_add(&argv, str("../../../tests/run/nope.rig"));
        started = run_with_input(a, argv, dir, {}, &r, &why);
    } else {
        started = run(a, argv, dir, &r, &why);
    }
    array_free(&argv);
    if (!started) return why;
    String modules = {}, bin_modules = {};
    module_places_of(a, copy, &modules, &bin_modules);
    r.err = with_module_placeholders(a, r.err, modules, bin_modules, RUN_PROGRAMS.project);
    String expected = string_printf(
        a, "%s: error: there's no module 'Preload' (looked in @BIN_MODULES@ and @MODULES@)\n", name);
    if (missing) expected = str("rig: error: cannot read '../../../tests/missing.rig': ");
    String what = interpreted ? str("unit-tests --interpret")
                  : stdin_for ? str("rig check --stdin-for")
                  : missing   ? str("rig check of a missing file")
                  : bindings  ? str("rig bindings")
                              : string_printf(a, "rig %s", command);
    if (r.exit_code != 1) {
        return with_stderr(a,
                           string_printf(a, STR_FMT " exited with " STR_FMT ", expected 1", STR_ARG(what),
                                         STR_ARG(exit_code_text(a, r.exit_code))),
                           r.err);
    }
    if (r.out.count) {
        return string_printf(a, STR_FMT " wrote to stdout: \"" STR_FMT "\"", STR_ARG(what), STR_ARG(r.out));
    }
    if (missing) {
        // The OS's words follow, on the one line.
        s64 line_end = 0;
        while (line_end < r.err.count && r.err.data[line_end] != '\n') line_end++;
        if (!starts_with(r.err, string_cstr(a, expected)) || line_end + 1 != r.err.count) {
            return string_printf(a, "stderr: expected \"" STR_FMT "...\" alone, got \"" STR_FMT "\"",
                                 STR_ARG(expected), STR_ARG(r.err));
        }
    } else if (!string_eq(r.err, expected)) {
        return first_difference(a, "stderr", expected, r.err);
    }
    String made[3] = {string_printf(a, STR_FMT "/.build", STR_ARG(dir)), program, output};
    for (String path : made) {
        if (os_file_exists(path)) return string_printf(a, STR_FMT " made " STR_FMT, STR_ARG(what), STR_ARG(path));
    }
    return {};
}

// rig build of tests/run/hello.rig by a copy of rig in
// .build/tests/no-runtime/bin, with Preload's module.rig in modules/ beside
// it but neither the linker nor Rig's runtime: a broken installation, or a
// build that didn't finish. rig checks for its own files before linking
// (link.cpp's check_rig_files), so it names the linker, the first of them,
// by its path in the copy's directory, and says how to get it back, where
// the linker's own error would be that it couldn't run; then that linking
// failed. Status 1, nothing on stdout, and no program made.
static String no_runtime_test(Arena *a, String rig) {
    String dir = str(".build/tests/no-runtime");
    String bin = string_printf(a, STR_FMT "/bin", STR_ARG(dir));
    String copy = string_printf(a, STR_FMT "/rig%s", STR_ARG(bin), EXE);
    String preload = string_printf(a, STR_FMT "/modules/Preload", STR_ARG(bin));
    os_make_directory(dir);
    os_make_directory(bin);
    os_make_directory(string_printf(a, STR_FMT "/modules", STR_ARG(bin)));
    os_make_directory(preload);
    if (!copy_program(a, rig, copy)) {
        return string_printf(a, "couldn't copy rig to " STR_FMT ": " STR_FMT, STR_ARG(copy), STR_ARG(os_error_message(a)));
    }
    String modules = {}, bin_modules = {};
    module_places_of(a, rig, &modules, &bin_modules);
    String text = {};
    String from = string_printf(a, STR_FMT "/Preload/module.rig", STR_ARG(modules));
    if (!os_read_file(a, from, &text) || !os_write_file(string_printf(a, STR_FMT "/module.rig", STR_ARG(preload)), text)) {
        return string_printf(a, "couldn't copy " STR_FMT ": " STR_FMT, STR_ARG(from), STR_ARG(os_error_message(a)));
    }
    String program = string_printf(a, STR_FMT "/hello%s", STR_ARG(dir), EXE);
    remove(string_cstr(a, program));
    if (os_file_exists(program)) return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(program));
    if (!remove_nested_build(a, dir)) return str("couldn't remove the last run's .build/");

    Array<String> argv = {};
    array_add(&argv, copy);
    array_add(&argv, str("build"));
    array_add(&argv, str("../../../tests/run/hello.rig"));
    Process_Result r = {};
    String why = {};
    bool started = run(a, argv, dir, &r, &why);
    array_free(&argv);
    if (!started) return why;
    // The copy's directory, as rig has it: its module places' (the
    // runner's own copy of them, as no_preload_test reads them) without
    // their last name, modules.
    module_places_of(a, copy, &modules, &bin_modules);
    String copy_dir = string_slice(bin_modules, 0, bin_modules.count - (s64)strlen("/modules"));
#ifdef _WIN32
    const char *linker = "\\lld-link.exe", *script = "build.bat";
#elif defined(__APPLE__)
    const char *linker = "/ld64.lld", *script = "build.sh";
#else
    const char *linker = "/ld.lld", *script = "build.sh";
#endif
    String expected = string_printf(a,
                                    STR_FMT "%s wasn't found; rebuild Rig with %s, which puts it beside rig, or "
                                            "install Rig again\nrig: error: linking failed\n",
                                    STR_ARG(copy_dir), linker, script);
    if (r.exit_code != 1) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, r.exit_code))),
            r.err);
    }
    if (r.out.count) return string_printf(a, "rig build wrote to stdout: \"" STR_FMT "\"", STR_ARG(r.out));
    if (!string_eq(r.err, expected)) return first_difference(a, "stderr", expected, r.err);
    if (os_file_exists(program)) return string_printf(a, "rig build made " STR_FMT, STR_ARG(program));
    return {};
}

// A copy of rig in .build/tests/no-libclang/bin, with everything an
// installation has beside it but libclang and clang's headers: its linker,
// its runtime's files and modules/. libclang is loaded by rig bindings
// alone (spec 10.10), so without it rig version, rig build of
// tests/run/hello.rig, whose program prints hello.out, rig check of it and
// a package command, rig fetch of a lock with nothing in it, work as ever;
// rig bindings then says, status 1 and nothing on stdout, which file it
// couldn't load, by its absolute path in the copy's directory, with the
// system's reason, os_load_library's, asked here of the same path (for a
// file that isn't there), and how to get it back, and writes no output.
// Each mistake of rig bindings' command line and files is still said, its
// own message and status, and not libclang's, since they are judged before
// libclang is loaded: no words, the usage, status 2; then an output not
// ending in .rig, a library named as Preload's (read from beside the
// copy), a header that isn't there, an options file that isn't and one
// with a line that isn't an option, status 1. With `broken`, a text file is
// where libclang would be, and the reason is the system's for a file that
// isn't a library; only rig bindings is run, with a right command line.
// no_libclang_test runs it.
static String no_libclang_case(Arena *a, String rig, bool broken) {
    String dir = str(".build/tests/no-libclang");
    String bin = string_printf(a, STR_FMT "/bin", STR_ARG(dir));
    String copy = string_printf(a, STR_FMT "/rig%s", STR_ARG(bin), EXE);
    os_make_directory(dir);
    os_remove_tree(bin);
    if (os_file_exists(bin)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(bin));
    os_make_directory(bin);
    if (!copy_program(a, rig, copy)) {
        return string_printf(a, "couldn't copy rig to " STR_FMT ": " STR_FMT, STR_ARG(copy), STR_ARG(os_error_message(a)));
    }
    // What build.bat or build.sh puts beside rig, libclang (LIBCLANG_FILE)
    // and clang/ aside.
    String rig_dir = string_slice(rig, 0, rig.count - path_last_name(rig, HOST_IS_WINDOWS).count);
#ifdef _WIN32
    const char *beside[] = {"lld-link.exe", "rig_runtime.lib", "ucrtbase.lib", "kernel32.lib"};
#elif defined(__APPLE__)
    const char *beside[] = {"ld64.lld"};
#else
    const char *beside[] = {"ld.lld", "rig_runtime.o"};
#endif
    for (const char *name : beside) {
        String from = string_printf(a, STR_FMT "%s", STR_ARG(rig_dir), name);
        String to = string_printf(a, STR_FMT "/%s", STR_ARG(bin), name);
        if (!copy_program(a, from, to)) {
            return string_printf(a, "couldn't copy " STR_FMT ": " STR_FMT, STR_ARG(from), STR_ARG(os_error_message(a)));
        }
    }
    String modules = {}, bin_modules = {};
    module_places_of(a, rig, &modules, &bin_modules);
    if (!copy_tree(a, modules, string_printf(a, STR_FMT "/modules", STR_ARG(bin)))) {
        return string_printf(a, "couldn't copy " STR_FMT ": " STR_FMT, STR_ARG(modules), STR_ARG(os_error_message(a)));
    }
    // The copy's directory, as rig has it (os_executable_directory): its
    // module places' without their last name, modules.
    module_places_of(a, copy, &modules, &bin_modules);
    String copy_dir = string_slice(bin_modules, 0, bin_modules.count - (s64)strlen("/modules"));
    const char *script = HOST_IS_WINDOWS ? "build.bat" : "build.sh";
    String library = path_join(a, copy_dir, str(LIBCLANG_FILE));
    if (broken && !os_write_file(library, str("not a library\n"))) {
        return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(library), STR_ARG(os_error_message(a)));
    }
    // The system's reason, as rig will say it.
    void *handle = nullptr;
    String reason = {};
    if (os_load_library(a, library, &handle, &reason)) {
        return string_printf(a, STR_FMT " loads, so it can't stand for a missing or broken libclang", STR_ARG(library));
    }
    String header = string_printf(a, STR_FMT "/h.h", STR_ARG(dir));
    String output = string_printf(a, STR_FMT "/o.rig", STR_ARG(dir));
    if (!os_write_file(header, str("int f(void);\n"))) {
        return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(header), STR_ARG(os_error_message(a)));
    }
    String bad_options = string_printf(a, STR_FMT "/bad.options", STR_ARG(dir));
    if (!os_write_file(bad_options, str("skp X\n"))) {
        return string_printf(a, "couldn't write " STR_FMT ": " STR_FMT, STR_ARG(bad_options),
                             STR_ARG(os_error_message(a)));
    }
    remove(string_cstr(a, output));
    if (os_file_exists(output)) return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(output));

    Process_Result r = {};
    String why = {};
    Array<String> argv = {};
    if (!broken) {
        // rig version, rig build and rig check, none of which loads libclang.
        String program = string_printf(a, STR_FMT "/hello%s", STR_ARG(dir), EXE);
        remove(string_cstr(a, program));
        if (os_file_exists(program)) return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(program));
        if (!remove_nested_build(a, dir)) return str("couldn't remove the last run's .build/");
        const char *commands[][2] = {{"version", nullptr}, {"build", "../../../tests/run/hello.rig"},
                                     {"check", "../../../tests/run/hello.rig"}};
        for (const auto &command : commands) {
            argv.count = 0;
            array_add(&argv, copy);
            for (const char *word : command) {
                if (word) array_add(&argv, str(word));
            }
            if (!run(a, argv, dir, &r, &why)) {
                array_free(&argv);
                return why;
            }
            if (r.exit_code != 0) {
                array_free(&argv);
                return with_stderr(a,
                                   string_printf(a, "rig %s exited with " STR_FMT ", expected 0", command[0],
                                                 STR_ARG(exit_code_text(a, r.exit_code))),
                                   r.err);
            }
        }
        argv.count = 0;
        array_add(&argv, program);
        bool started = run(a, argv, {}, &r, &why);
        if (!started) {
            array_free(&argv);
            return why;
        }
        String expected_out = {};
        if (!os_read_file(a, str("tests/run/hello.out"), &expected_out)) {
            array_free(&argv);
            return string_printf(a, "couldn't read tests/run/hello.out: " STR_FMT, STR_ARG(os_error_message(a)));
        }
        array_free(&argv);
        if (r.exit_code != 0) {
            return with_stderr(
                a, string_printf(a, "hello exited with " STR_FMT ", expected 0", STR_ARG(exit_code_text(a, r.exit_code))),
                r.err);
        }
        if (!string_eq(r.out, expected_out)) return first_difference(a, "hello's stdout", expected_out, r.out);
        // A package command, rig fetch of a lock with nothing in it, which
        // needs no network: status 0, saying nothing, as with libclang.
        String project = string_printf(a, STR_FMT "/project", STR_ARG(dir));
        if (!os_make_directories(project) ||
            !os_write_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(project)), str("rig.lock 1\n"))) {
            return string_printf(a, "couldn't write " STR_FMT "/rig.lock: " STR_FMT, STR_ARG(project),
                                 STR_ARG(os_error_message(a)));
        }
        argv.count = 0;
        array_add(&argv, copy);
        array_add(&argv, str("fetch"));
        started = run(a, argv, project, &r, &why);
        array_free(&argv);
        if (!started) return why;
        if (r.exit_code != 0) {
            return with_stderr(
                a, string_printf(a, "rig fetch exited with " STR_FMT ", expected 0", STR_ARG(exit_code_text(a, r.exit_code))),
                r.err);
        }
        if (r.out.count || r.err.count) {
            return string_printf(a, "rig fetch said \"" STR_FMT STR_FMT "\", expected nothing", STR_ARG(r.out),
                                 STR_ARG(r.err));
        }
    }

    argv.count = 0;
    array_add(&argv, copy);
    array_add(&argv, str("bindings"));
    array_add(&argv, str("h.h"));
    array_add(&argv, str("-o"));
    array_add(&argv, str("o.rig"));
    array_add(&argv, str("--library"));
    array_add(&argv, str("x"));
    bool started = run(a, argv, dir, &r, &why);
    array_free(&argv);
    if (!started) return why;
    String expected = string_printf(a,
                                    "rig: error: rig bindings needs libclang, and " STR_FMT " can't be loaded: " STR_FMT
                                    "; rebuild Rig with %s, which puts it beside rig, or install Rig again\n",
                                    STR_ARG(library), STR_ARG(reason), script);
    if (r.exit_code != 1) {
        return with_stderr(
            a, string_printf(a, "rig bindings exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, r.exit_code))),
            r.err);
    }
    if (r.out.count) return string_printf(a, "rig bindings wrote to stdout: \"" STR_FMT "\"", STR_ARG(r.out));
    if (!string_eq(r.err, expected)) return first_difference(a, "stderr", expected, r.err);
    if (os_file_exists(output)) return string_printf(a, "rig bindings wrote " STR_FMT, STR_ARG(output));
    if (broken) return {};

    // The mistakes said before libclang is loaded, each with its own
    // message, the start of stderr, as COMMAND_CASES' are.
    struct Before_Libclang {
        const char *args[8];  // after "bindings", up to the first nullptr
        s32 exit_code;
        const char *err_start;
    };
    const Before_Libclang mistakes[] = {
        {{nullptr}, 2, "usage: "},
        {{"h.h", "-o", "o.h", "--library", "x"}, 1, "rig: error: the output 'o.h' doesn't end in .rig\n"},
        {{"h.h", "-o", "o.rig", "--library", "Any"}, 1, "rig: error: --library Any is declared by Preload; "},
        {{"nothing.h", "-o", "o.rig", "--library", "x"}, 1, "rig: error: cannot read 'nothing.h': "},
        {{"h.h", "-o", "o.rig", "--library", "x", "--options", "missing.options"},
         1,
         "rig: error: cannot read 'missing.options': "},
        {{"h.h", "-o", "o.rig", "--library", "x", "--options", "bad.options"},
         1,
         "rig: error: bad.options:1: unknown option 'skp'"},
    };
    for (const Before_Libclang &m : mistakes) {
        argv.count = 0;
        array_add(&argv, copy);
        array_add(&argv, str("bindings"));
        String line = str("rig bindings");  // the command, as the failure names it
        for (const char *word : m.args) {
            if (!word) break;
            array_add(&argv, str(word));
            line = string_printf(a, STR_FMT " %s", STR_ARG(line), word);
        }
        started = run(a, argv, dir, &r, &why);
        array_free(&argv);
        if (!started) return why;
        if (r.exit_code != m.exit_code) {
            return with_stderr(a,
                               string_printf(a, STR_FMT " exited with " STR_FMT ", expected %d", STR_ARG(line),
                                             STR_ARG(exit_code_text(a, r.exit_code)), m.exit_code),
                               r.err);
        }
        if (r.out.count) {
            return string_printf(a, STR_FMT " wrote to stdout: \"" STR_FMT "\"", STR_ARG(line), STR_ARG(r.out));
        }
        if (!starts_with(r.err, m.err_start)) {
            return string_printf(a, STR_FMT ": stderr doesn't start with \"%s\": \"" STR_FMT "\"", STR_ARG(line),
                                 m.err_start, STR_ARG(r.err));
        }
    }
    return {};
}

// no_libclang_case with no libclang but the copy's to be found: the
// system's own directory alone on PATH on Windows, whose loader looks for
// a DLL that rig imports on PATH too (a libclang.dll of an LLVM installed
// there would let a rig that imports libclang start), and no
// LD_LIBRARY_PATH on Linux. The variable is put back after.
static String no_libclang_test(Arena *a, String rig, bool broken) {
#ifdef _WIN32
    Saved_Variable saved = variable_saved(a, "PATH");
    const char *value = string_cstr(a, os_system_directory(a));
#else
    Saved_Variable saved = variable_saved(a, "LD_LIBRARY_PATH");
    const char *value = nullptr;
#endif
    variable_set(a, saved.name, value);
    String why = no_libclang_case(a, rig, broken);
    variable_restore(a, &saved);
    return why;
}

// rig's command line, right and wrong: each case's arguments after rig, and
// what it must do.
struct Command_Case {
    const char *what;
    const char *args[9];  // up to the first nullptr
    s32 exit_code;
    const char *err_start;  // what stderr must start with, its @DIRECTORY@ replaced (directory_message)
};

// rig's usage, whole, every command's line, as spec 10.1 gives it: what a
// malformed command line prints.
#define WHOLE_USAGE                                                                                      \
    "usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... " \
    "[--dynamic NAME]...\n"                                                                                  \
    "       rig test FILE.rig|DIR [FILTER] [--no-bounds-checks] [--optimize] [--link FILE]... "             \
    "[--dynamic NAME]...\n"                                                                                  \
    "       rig check FILE.rig [--stdin | --stdin-for FILE.rig]\n"                                                     \
    "       rig lsp [--stdio]\n"                                                                                       \
    "       rig get [--gitea] URL@TAG [as NAME]\n"                                                                     \
    "       rig fetch [--verify]\n"                                                                                    \
    "       rig remove NAME\n"                                                                                         \
    "       rig vendor\n"                                                                                              \
    "       rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]\n"                     \
    "       rig version [--verbose]\n"

static const Command_Case COMMAND_CASES[] = {
    {"no command",
     {nullptr},
     2,
     "usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... "
     "[--dynamic NAME]...\n"},
    {"an unknown command",
     {"frob"},
     2,
     "usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... "
     "[--dynamic NAME]...\n"},
    // Run in the repository's root, which has no build.rig.
    {"rig build with no file", {"build"}, 1, "rig: error: no file given and no build.rig in the current directory\n"},
    {"--no-bounds-checks twice", {"build", "tests/run/hello.rig", "--no-bounds-checks", "--no-bounds-checks"}, 2,
     "usage: "},
    {"--no-bounds-checks with no file",
     {"build", "--no-bounds-checks"},
     1,
     "rig: error: no file given and no build.rig in the current directory\n"},
    {"rig check with --no-bounds-checks", {"check", "--no-bounds-checks", "tests/run/hello.rig"}, 2, "usage: "},
    {"--optimize twice", {"build", "tests/run/hello.rig", "--optimize", "--optimize"}, 2, WHOLE_USAGE},
    {"rig check with --optimize", {"check", "--optimize", "tests/run/hello.rig"}, 2, "usage: "},
    {"--quiet twice", {"build", "tests/run/hello.rig", "--quiet", "--quiet"}, 2, "usage: "},
    {"rig build with two files", {"build", "tests/run/hello.rig", "tests/run/hello.rig"}, 2, "usage: "},
    {"-o with no name", {"build", "tests/run/hello.rig", "-o"}, 2, "usage: "},
    {"-o with an empty name", {"build", "tests/run/hello.rig", "-o", ""}, 2, "usage: "},
    {"-o twice", {"build", "tests/run/hello.rig", "-o", ".build/tests/a", "-o", ".build/tests/b"}, 2, "usage: "},
    {"rig version with an unknown option", {"version", "--frob"}, 2, "usage: "},
    {"rig version with a word after it", {"version", "build"}, 2, "usage: "},
    {"rig version --verbose twice", {"version", "--verbose", "--verbose"}, 2, "usage: "},
    {"a file that isn't there", {"build", "tests/missing.rig"}, 1, "rig: error: cannot read 'tests/missing.rig': "},
    {"--link with no file", {"build", "tests/run/hello.rig", "--link"}, 2, "usage: "},
    {"--link with an empty name", {"build", "tests/run/hello.rig", "--link", ""}, 2, "usage: "},
    // The word after --link is its name, whatever it is: --quiet there is
    // a file to read, not the option, and --stdin-for is still refused.
    {"--link of --quiet",
     {"build", "tests/run/hello.rig", "--link", "--quiet"},
     1,
     "rig: error: cannot read '--quiet': "},
    {"--link of --stdin-for", {"build", "tests/run/hello.rig", "--link", "--stdin-for"}, 2, "usage: "},
    {"--link of a file that isn't there",
     {"build", "tests/run/hello.rig", "--link", "tests/missing.o"},
     1,
     "rig: error: cannot read 'tests/missing.o': "},
    {"--link of a directory", {"build", "tests/run/hello.rig", "--link", "tests/run"}, 1,
     "rig: error: cannot read 'tests/run': @DIRECTORY@\n"},
    // Named with a trailing separator, it's still a directory, with the same
    // reason (Windows' CreateFileW would say the path wasn't found).
    {"--link of a directory with a trailing '/'", {"build", "tests/run/hello.rig", "--link", "tests/run/"}, 1,
     "rig: error: cannot read 'tests/run/': @DIRECTORY@\n"},
#ifdef _WIN32
    {"--link of a directory with a trailing '\\'", {"build", "tests/run/hello.rig", "--link", "tests\\run\\"}, 1,
     "rig: error: cannot read 'tests\\run\\': @DIRECTORY@\n"},
#endif
    // Each --link file is checked, in the order given: the first that
    // can't be read is said.
    {"--link twice, the second of a file that isn't there",
     {"build", "tests/run/hello.rig", "--link", "tests/run/hello.rig", "--link", "tests/missing.o"},
     1,
     "rig: error: cannot read 'tests/missing.o': "},
    {"--link twice, of two files that aren't there",
     {"build", "tests/run/hello.rig", "--link", "tests/missing1.o", "--link", "tests/missing2.o"},
     1,
     "rig: error: cannot read 'tests/missing1.o': "},
    // The files to link are checked before anything of the program is read.
    {"--link of a file that isn't there, before the main file",
     {"build", "tests/missing.rig", "--link", "tests/missing.o"},
     1,
     "rig: error: cannot read 'tests/missing.o': "},
    {"--dynamic with no name", {"build", "tests/run/hello.rig", "--dynamic"}, 2, "usage: "},
    {"--dynamic with an empty name", {"build", "tests/run/hello.rig", "--dynamic", ""}, 2, "usage: "},
    // The word after --dynamic is its name, whatever it is, but
    // --stdin-for is still refused.
    {"--dynamic of --stdin-for", {"build", "tests/run/hello.rig", "--dynamic", "--stdin-for"}, 2, "usage: "},
    // A name is known to be no library's only once the program has
    // checked: said alone, with nothing built.
    {"--dynamic of a name of no library",
     {"build", "tests/run/hello.rig", "-o", ".build/tests/no_library", "--dynamic", "rayblib"},
     1,
     "rig: error: --dynamic rayblib names no library of the program\n"},
    // A path written in a file is joined to that file's directory in the
    // separator that ends the directory (issue #285), so a file named with
    // '/' names its library and loaded files with '/', and on Windows one
    // named with '\' names them with '\' only, never "lib/nowhere" after a
    // '\'. Compared as rig prints them: tests/libraries' placeholders would
    // read the two alike.
    {"a missing #library of a file named with '/': its path keeps '/'",
     {"build", "tests/libraries/missing_library/main.rig", "-o", ".build/tests/missing_library_slashes"},
     1,
     "tests/libraries/missing_library/main.rig:4:21: error: there's no library "
     "'tests/libraries/missing_library/lib/nowhere' (looked for tests/libraries/missing_library/lib/"},
#ifdef _WIN32
    {"a missing #library of a file named with '\\': its path has '\\' only",
     {"build", "tests\\libraries\\missing_library\\main.rig", "-o", ".build/tests/missing_library_backslashes"},
     1,
     "tests\\libraries\\missing_library\\main.rig:4:21: error: there's no library "
     "'tests\\libraries\\missing_library\\lib\\nowhere' (looked for tests\\libraries\\missing_library\\lib\\nowhere.lib "
     "and tests\\libraries\\missing_library\\lib\\nowhere.dll)\n"},
    {"a missing #load of a file named with '\\': its path has '\\' only",
     {"check", "tests\\errors\\load_missing.rig"},
     1,
     "tests\\errors\\load_missing.rig:7:7: error: cannot read 'tests\\errors\\load\\nope.rig': "},
#endif
    // The whole usage, every command's line, as spec 10.1 gives it.
    {"rig fetch with a word after it", {"fetch", "extra"}, 2, WHOLE_USAGE},
    // rig test's command line is judged before anything is loaded, so none
    // of these builds or runs a test program.
    {"rig test with no target", {"test"}, 2, WHOLE_USAGE},
    {"rig test with a second filter", {"test", "tests/test/pass/main.rig", "add", "min"}, 2, WHOLE_USAGE},
    {"rig test with --optimize twice", {"test", "tests/test/pass/main.rig", "--optimize", "--optimize"}, 2,
     WHOLE_USAGE},
    {"rig test with -o", {"test", "tests/test/pass/main.rig", "-o", ".build/tests/test_o"}, 2,
     "rig: error: rig test takes no -o\n"},
    {"rig test with --quiet", {"test", "tests/test/pass/main.rig", "--quiet"}, 2,
     "rig: error: rig test takes no --quiet\n"},
    // A word starting with '-' that is no option of rig test's is neither
    // the target nor the filter.
    {"rig test with rig check's --stdin", {"test", "--stdin"}, 2, WHOLE_USAGE},
    {"rig test with an unknown option for the filter", {"test", "tests/test/pass/main.rig", "--verbose"}, 2,
     WHOLE_USAGE},
    {"rig test of a target that is neither a .rig file nor a directory",
     {"test", "VERSION"},
     1,
     "rig: error: 'VERSION' isn't a .rig file or a directory\n"},
    {"rig fetch --verify twice", {"fetch", "--verify", "--verify"}, 2, "usage: "},
    {"rig fetch with an unknown option", {"fetch", "--frob"}, 2, "usage: "},
    // rig remove takes one name, judged before any lock is read.
    {"rig remove with no name", {"remove"}, 2, "usage: "},
    {"rig remove with two names", {"remove", "a", "b"}, 2, "usage: "},
    // rig vendor takes no word, judged before any lock is read.
    {"rig vendor with a word after it", {"vendor", "x"}, 2, "usage: "},
    // rig get's command line is judged before anything is read or written,
    // so none of these makes a rig.lock in the repository's root.
    {"rig get with no URL", {"get"}, 2, "usage: "},
    {"rig get with as and no name", {"get", "X@1", "as"}, 2, "usage: "},
    {"rig get with a word after the name", {"get", "X@1", "as", "n", "extra"}, 2, "usage: "},
    {"rig get with a word that isn't as", {"get", "X@1", "frob"}, 2, "usage: "},
    // --gitea comes only before the URL, and once.
    {"rig get --gitea with no URL", {"get", "--gitea"}, 2, "usage: "},
    {"rig get with --gitea after the URL", {"get", "X@1", "--gitea"}, 2, "usage: "},
    {"rig get with --gitea twice", {"get", "--gitea", "--gitea", "X@1"}, 2, "usage: "},
    {"rig get --gitea twice with no URL", {"get", "--gitea", "--gitea"}, 2, "usage: "},
    {"an output ending in .rig",
     {"build", "tests/run/hello.rig", "-o", ".build/tests/output.RIG"},
     1,
     "rig: error: the output '.build/tests/output.RIG' ends in .rig; is it the source file?\n"},
    // rig bindings' command line is judged before libclang is loaded, so
    // none of these needs it; its outputs are under .build/tests, and none
    // is written.
    {"rig bindings with no word", {"bindings"}, 2, WHOLE_USAGE},
    {"rig bindings with no --library", {"bindings", "h.h", "-o", ".build/tests/b.rig"}, 2, WHOLE_USAGE},
    {"rig bindings with --library twice",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "x", "--library", "y"},
     2,
     WHOLE_USAGE},
    {"rig bindings with -o and no name", {"bindings", "h.h", "--library", "x", "-o"}, 2, WHOLE_USAGE},
    {"rig bindings with two headers", {"bindings", "a.h", "b.h", "-o", ".build/tests/b.rig", "--library", "x"}, 2,
     "usage: "},
    {"rig bindings with an unknown option",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "x", "--frob"},
     2,
     "usage: "},
    {"rig bindings with an output not ending in .rig",
     {"bindings", "h.h", "-o", ".build/tests/b.h", "--library", "x"},
     1,
     "rig: error: the output '.build/tests/b.h' doesn't end in .rig\n"},
    {"rig bindings with a library that isn't a name",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "my lib"},
     1,
     "rig: error: --library 'my lib' isn't a name; it's the name of the library the bindings call, as in --library "
     "raylib\n"},
    {"rig bindings with a library starting with a digit",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "2d"},
     1,
     "rig: error: --library '2d' isn't a name; it's the name of the library the bindings call, as in --library "
     "raylib\n"},
    {"rig bindings with a library with a letter outside ASCII",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "caf\xC3\xA9"},
     1,
     "rig: error: --library 'caf\xC3\xA9' isn't a name; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named main",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "main"},
     1,
     "rig: error: --library main is where a Rig program starts; it's the name of the library the bindings call, as "
     "in --library raylib\n"},
    {"rig bindings with a library starting with __rig_",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "__rig_lib"},
     1,
     "rig: error: --library __rig_lib starts with __rig_, as the compiler's own names do; it's the name of the "
     "library the bindings call, as in --library raylib\n"},
    {"rig bindings with a library named as a keyword",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "context"},
     1,
     "rig: error: --library context is a Rig keyword; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named as a built-in type",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "u8"},
     1,
     "rig: error: --library u8 is Rig's own type; it's the name of the library the bindings call, as in --library "
     "raylib\n"},
    {"rig bindings with a library named as a predeclared constant",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "OS"},
     1,
     "rig: error: --library OS is predeclared in Rig; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named as a resizable array's procedure",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "array_add"},
     1,
     "rig: error: --library array_add is predeclared in Rig; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named size_of",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "size_of"},
     1,
     "rig: error: --library size_of is predeclared in Rig; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named type_info",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "type_info"},
     1,
     "rig: error: --library type_info is predeclared in Rig; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named as Preload's struct",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "Any"},
     1,
     "rig: error: --library Any is declared by Preload; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with a library named as Preload's helper",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "__malloc"},
     1,
     "rig: error: --library __malloc is declared by Preload; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings with the library libc",
     {"bindings", "h.h", "-o", ".build/tests/b.rig", "--library", "libc"},
     1,
     "rig: error: --library libc is the C library's name; it's the name of the library the bindings call, as in "
     "--library raylib\n"},
    {"rig bindings of a header that isn't there",
     {"bindings", "nothing.h", "-o", ".build/tests/b.rig", "--library", "x"},
     1,
     "rig: error: cannot read 'nothing.h': "},
    {"rig bindings of a header that is a directory",
     {"bindings", "tests/run", "-o", ".build/tests/b.rig", "--library", "x"},
     1,
     "rig: error: cannot read 'tests/run': @DIRECTORY@\n"},
    {"rig bindings with an options file that isn't there",
     {"bindings", "VERSION", "-o", ".build/tests/b.rig", "--library", "x", "--options", "tests/missing.options"},
     1,
     "rig: error: cannot read 'tests/missing.options': "},
    // Two mistakes: the first in the order the spec gives is said alone,
    // the output's name, the library's, the header, then the options file.
    {"rig bindings with a bad output and a bad library: the output said",
     {"bindings", "h.h", "-o", ".build/tests/b.h", "--library", "my lib"},
     1,
     "rig: error: the output '.build/tests/b.h' doesn't end in .rig\n"},
    {"rig bindings with a bad library and a missing header: the library said",
     {"bindings", "nothing.h", "-o", ".build/tests/b.rig", "--library", "my lib"},
     1,
     "rig: error: --library 'my lib' isn't a name; "},
    {"rig bindings with a missing header and options file: the header said",
     {"bindings", "nothing.h", "-o", ".build/tests/b.rig", "--library", "x", "--options", "tests/missing.options"},
     1,
     "rig: error: cannot read 'nothing.h': "},
    // With all of that right, bin/rig loads the libclang beside it, which
    // build.bat and build.sh put there, and clang reads the header, here a
    // file that isn't C (the repository's VERSION, a number): clang's error
    // as clang prints it, then rig's, status 1.
    {"rig bindings loads the libclang beside it",
     {"bindings", "VERSION", "-o", ".build/tests/b.rig", "--library", "x", "--", "-DX"},
     1,
     "VERSION:1:1: error: expected identifier or '('\n"
     "rig: error: clang couldn't read VERSION (above); no bindings were written\n"},
    // A word after -- that clang doesn't know is clang's error; words it
    // refuses before reading anything (-o without its file) are rig's.
    {"rig bindings with a word clang doesn't know",
     {"bindings", "VERSION", "-o", ".build/tests/b.rig", "--library", "x", "--", "-frobnicate"},
     1,
     "error: unknown argument: '-frobnicate'\n"
     "VERSION:1:1: error: expected identifier or '('\n"
     "rig: error: clang couldn't read VERSION (above); no bindings were written\n"},
    {"rig bindings with a command line clang refuses",
     {"bindings", "VERSION", "-o", ".build/tests/b.rig", "--library", "x", "--", "-o"},
     1,
     "rig: error: clang couldn't read VERSION with the arguments after --; no bindings were written\n"},
    // An output ending in .RIG, as any case of .rig, and a library's name
    // starting with '_' and holding digits pass their checks too.
    {"rig bindings with an output ending in .RIG",
     {"bindings", "VERSION", "-o", ".build/tests/b.RIG", "--library", "x"},
     1,
     "VERSION:1:1: error: expected identifier or '('\n"
     "rig: error: clang couldn't read VERSION (above); no bindings were written\n"},
    {"rig bindings with a library starting with _ and holding digits",
     {"bindings", "VERSION", "-o", ".build/tests/b.rig", "--library", "_raylib5"},
     1,
     "VERSION:1:1: error: expected identifier or '('\n"
     "rig: error: clang couldn't read VERSION (above); no bindings were written\n"},
    // rig lsp takes nothing but --stdio, once (its sessions are
    // add_lsp_session_tests').
    {"rig lsp with a file", {"lsp", "main.rig", nullptr}, 2, WHOLE_USAGE},
    {"rig lsp --stdio twice", {"lsp", "--stdio", "--stdio", nullptr}, 2, WHOLE_USAGE},
    // rig lsp-check takes nothing (its input is on stdin,
    // add_lsp_index_tests').
    {"rig lsp-check with a word", {"lsp-check", "main.rig", nullptr}, 2, WHOLE_USAGE},
};

// One case of COMMAND_CASES or CHECK_CASES: runs rig with the case's
// arguments and fails unless it exits with the case's code, its stderr
// starting with the case's text, having written no file it shouldn't.
//
// It looks for two kinds of file. .build/tests/output.RIG is the output some
// cases name, which rig must refuse before writing it. And the program
// CHECK_CASES' "-o --stdin-for" case would build in the repository's root if
// rig took --stdin-for for -o's name: that case can't aim it into
// .build/tests, as the others aim theirs, since the word is the name. On
// Windows the linker writes a PDB beside it, there too, and on macOS there
// is its .dSYM, a directory. Each is removed before the case runs, so a last
// run's doesn't count; writing one fails the case, and the ones in the root
// are removed again, so none is left there.
static String command_test(Arena *a, String rig, const Command_Case *c) {
    remove(".build/tests/output.RIG");  // what the last case must not write
#ifdef _WIN32
    const char *strays[] = {"--stdin-for.exe", "--stdin-for.pdb"};
#else
    const char *strays[] = {"--stdin-for", "--stdin-for.dSYM"};
#endif
    for (const char *stray : strays) os_remove_tree(str(stray));
    Array<String> argv = {};
    array_add(&argv, rig);
    for (s64 i = 0; i < 9 && c->args[i]; i++) array_add(&argv, str(c->args[i]));
    Process_Result result = {};
    String why = {};
    bool started = run(a, argv, {}, &result, &why);
    array_free(&argv);
    if (!started) return why;
    String wrote = {};
    for (const char *stray : strays) {
        if (!os_file_exists(str(stray))) continue;
        os_remove_tree(str(stray));
        wrote = wrote.count ? string_printf(a, STR_FMT " and %s", STR_ARG(wrote), stray) : str(stray);
    }
    if (wrote.count) return string_printf(a, "rig wrote " STR_FMT, STR_ARG(wrote));
    if (result.exit_code != c->exit_code) {
        return with_stderr(a,
                           string_printf(a, "rig exited with " STR_FMT ", expected %d",
                                         STR_ARG(exit_code_text(a, result.exit_code)), c->exit_code),
                           result.err);
    }
    String start = replace_all(a, str(c->err_start), "@DIRECTORY@", directory_message(a));
    if (!starts_with(result.err, string_cstr(a, start))) {
        return string_printf(a, "stderr: expected \"" STR_FMT "...\", got \"" STR_FMT "\"", STR_ARG(start),
                             STR_ARG(result.err));
    }
    if (os_file_exists(str(".build/tests/output.RIG"))) return str("rig wrote .build/tests/output.RIG");
    return {};
}

// --- rig version -------------------------------------------------------------
//
// What rig version prints names the commit rig was built from, its date and
// whether the checkout was dirty, which change with every commit: it's
// checked by its shape, piece by piece, never against a hash. The version
// must be the VERSION file's, and the LLVM version three numbers (the unit
// tests check it against LLVMGetVersion; the runner has no LLVM).

// A place in a line being read.
struct Cursor {
    String s;
    s64 at;
};

// Takes `text` if it comes next.
static bool take(Cursor *c, String text) {
    if (c->s.count - c->at < text.count || memcmp(c->s.data + c->at, text.data, (size_t)text.count) != 0) return false;
    c->at += text.count;
    return true;
}

static bool take(Cursor *c, const char *text) { return take(c, str(text)); }

// Takes `n` characters that are all in `set` (n = -1: as many as there are,
// at least one); {} without them.
static String take_run(Cursor *c, const char *set, s64 n) {
    s64 start = c->at;
    while (c->at < c->s.count && c->s.data[c->at] && strchr(set, c->s.data[c->at]) && c->at - start != n) c->at++;
    s64 count = c->at - start;
    if (count == 0 || (n >= 0 && count != n)) {
        c->at = start;
        return {};
    }
    return string_slice(c->s, start, count);
}

static const char *HEX = "0123456789abcdef";
static const char *DIGITS = "0123456789";

// A commit's hash of `digits` hex digits, or "unknown"; {} for neither.
static String take_hash(Cursor *c, s64 digits) {
    if (take(c, "unknown")) return str("unknown");
    return take_run(c, HEX, digits);
}

// "2026-11-13", or "unknown"; {} for neither.
static String take_date(Cursor *c) {
    if (take(c, "unknown")) return str("unknown");
    s64 start = c->at;
    if (take_run(c, DIGITS, 4).count && take(c, "-") && take_run(c, DIGITS, 2).count && take(c, "-") &&
        take_run(c, DIGITS, 2).count) {
        return string_slice(c->s, start, c->at - start);
    }
    c->at = start;
    return {};
}

// "23.1.5"; {} for anything else.
static String take_version(Cursor *c) {
    s64 start = c->at;
    if (take_run(c, DIGITS, -1).count && take(c, ".") && take_run(c, DIGITS, -1).count && take(c, ".") &&
        take_run(c, DIGITS, -1).count) {
        return string_slice(c->s, start, c->at - start);
    }
    c->at = start;
    return {};
}

// rig version's line, as read by version_line_why.
struct Version_Line {
    String hash;  // 12 hex digits or "unknown"
    bool dirty;
    String date;
    String llvm;
};

// Why `line` isn't "rig VERSION (HASH[-dirty] DATE) LLVM X.Y.Z", or {} when
// it is, with its parts in *v.
static String version_line_why(Arena *a, String line, String version, Version_Line *v) {
    Cursor c = {line, 0};
    if (!take(&c, "rig ") || !take(&c, version) || !take(&c, " (")) {
        return string_printf(a, "doesn't start with \"rig " STR_FMT " (\"", STR_ARG(version));
    }
    v->hash = take_hash(&c, 12);
    if (!v->hash.count) return str("has no commit (12 hex digits, or unknown) after \"(\"");
    v->dirty = take(&c, "-dirty");
    if (!take(&c, " ") || !(v->date = take_date(&c)).count) return str("has no date (YYYY-MM-DD, or unknown)");
    if (!take(&c, ") LLVM ") || !(v->llvm = take_version(&c)).count) {
        return str("has no \") LLVM X.Y.Z\" after the date");
    }
    if (c.at != line.count) return str("has more after LLVM's version");
    if (string_eq(v->hash, str("unknown")) && (v->dirty || !string_eq(v->date, str("unknown")))) {
        return str("has an unknown commit that is dirty or has a date");
    }
    return {};
}

// Takes "NAME: " and the rest of the line in `lines` from *index on, the
// value; {} when line *index isn't one of NAME's.
static String take_field(String lines, s64 *index, const char *name) {
    bool exists = false;
    String line = line_of(lines, (*index)++, &exists);
    Cursor c = {line, 0};
    if (!exists || !take(&c, name) || !take(&c, ": ")) return {};
    return string_slice(line, c.at, line.count - c.at);
}

// rig version, or rig version --verbose: exit 0, nothing on stderr, and
// stdout the line (version_line_why), then for --verbose its parts.
static String version_test(Arena *a, String rig, bool verbose) {
    String text = {};
    if (!os_read_file(a, str("VERSION"), &text)) return str("can't read VERSION");
    s64 n = 0;
    while (n < text.count && text.data[n] != '\n' && text.data[n] != '\r') n++;
    String version = string_slice(text, 0, n);

    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("version"));
    if (verbose) array_add(&argv, str("--verbose"));
    Process_Result result = {};
    String why = {};
    bool started = run(a, argv, {}, &result, &why);
    array_free(&argv);
    if (!started) return why;
    if (result.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig exited with " STR_FMT, STR_ARG(exit_code_text(a, result.exit_code))),
                           result.err);
    }
    if (result.err.count) return with_stderr(a, str("rig wrote to stderr"), result.err);
    if (!ends_with(result.out, "\n")) return str("stdout doesn't end in a newline");

    bool exists = false;
    String line = line_of(result.out, 0, &exists);
    Version_Line v = {};
    why = version_line_why(a, line, version, &v);
    if (why.count) return string_printf(a, "\"" STR_FMT "\" " STR_FMT, STR_ARG(line), STR_ARG(why));
    s64 index = 1;
    if (verbose) {
        // Each part again, in full, agreeing with the line.
        String commit = take_field(result.out, &index, "commit");
        Cursor c = {commit, 0};
        bool known = !string_eq(v.hash, str("unknown"));
        bool full = known ? take_run(&c, HEX, 40).count && starts_with(commit, string_cstr(a, v.hash))
                          : take(&c, "unknown");
        if (!full || c.at != commit.count) {
            return str("line 2 isn't \"commit: \" and the line's commit in full (40 hex digits, or unknown)");
        }
        if (!string_eq(take_field(result.out, &index, "dirty"), str(v.dirty ? "yes" : "no"))) {
            return string_printf(a, "line 3 isn't \"dirty: %s\"", v.dirty ? "yes" : "no");
        }
        if (!string_eq(take_field(result.out, &index, "date"), v.date)) {
            return str("line 4 isn't \"date: \" and the line's date");
        }
        if (!string_eq(take_field(result.out, &index, "llvm"), v.llvm)) {
            return str("line 5 isn't \"llvm: \" and the line's LLVM version");
        }
#ifdef _WIN32
        const char *target = "x86_64-pc-windows-msvc";
#elif defined(__APPLE__)
        const char *target = "arm64-apple-macosx14.0";
#else
        const char *target = "x86_64-pc-linux-gnu";
#endif
        if (!string_eq(take_field(result.out, &index, "target"), str(target))) {
            return string_printf(a, "line 6 isn't \"target: %s\"", target);
        }
        String build = take_field(result.out, &index, "build");
        if (!string_eq(build, str("debug")) && !string_eq(build, str("release"))) {
            return str("line 7 isn't \"build: debug\" or \"build: release\"");
        }
    }
    line_of(result.out, index, &exists);
    if (exists) return string_printf(a, "stdout has more than %lld lines", (long long)index);
    return {};
}

// --- rig lsp's sessions ------------------------------------------------------
//
// rig lsp (spec 10.1) reads messages on its stdin and writes messages on its
// stdout, each a Content-Length header and a JSON body, so it's tested by
// sessions: tests/lsp/session/NAME.in, the client's messages, one a line
// (empty lines and lines starting with // skipped), given to rig lsp at once
// on its stdin, each framed (lsp_frames), the input then ending; NAME.out,
// the bodies of the messages it must write, one a line, in order; NAME.exit,
// its exit status, when it isn't 0. In a .out @VERSION@ stands for the
// VERSION file's line, and in both @SESSIONS@ for the file: URI of
// tests/lsp/session, absolute, @WORKSPACE@ for @SESSIONS@/workspace's, and
// @MODULES@ for the file: URI of rig_modules, rig's own modules, where a
// go to definition into Basic lands.
// A session with Rig files of its own keeps them in a folder beside its
// .in, @SESSIONS@/FOLDER, which holds the files of that session (or of the
// few that share them) alone, so adding a session changes no other. Since
// rig lsp is given every message at once, a session that waits for its
// checks says so with rig/idle, which rig lsp answers once nothing is
// scanned, checked or waits to be, every message after it handled after
// that answer. Its stderr, the log, isn't compared. rig lsp is run through
// os_run_with_input, not run_with_input, which makes \r\n \n: a header's
// lines end in \r\n.

static String version_file_line(Arena *a);

// The file: URI of `path`, an absolute path of this host's, as an editor
// gives it: file:///C:/x/a%20b on Windows, file:///home/x/a%20b on Linux,
// every byte but the unreserved ones (A-Z a-z 0-9 - . _ ~), the separators
// and a drive's ':' percent-encoded, and a drive's letter upper-case, as
// rig lsp writes the URIs it makes from paths (lsp_uri_from_path), so those
// of the files its checks name match the sessions' own. Written here rather
// than taken from rig's own (src/lsp_text.cpp), which the sessions test.
static String lsp_file_uri(Arena *a, String path) {
    static const char HEX[] = "0123456789ABCDEF";
    Array<u8> out = {};
    for (const char *c = HOST_IS_WINDOWS ? "file:///" : "file://"; *c; c++) array_add(&out, (u8)*c);
    bool drive = HOST_IS_WINDOWS && path.count >= 2 && path.data[1] == ':';
    for (s64 i = 0; i < path.count; i++) {
        u8 c = path.data[i];
        if (drive && i == 0 && c >= 'a' && c <= 'z') c = (u8)(c - 'a' + 'A');
        bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                          c == '.' || c == '_' || c == '~';
        if (HOST_IS_WINDOWS && c == '\\') {
            array_add(&out, '/');
        } else if (unreserved || c == '/' || (HOST_IS_WINDOWS && c == ':')) {
            array_add(&out, c);
        } else {
            array_add(&out, '%');
            array_add(&out, (u8)HEX[c >> 4]);
            array_add(&out, (u8)HEX[c & 15]);
        }
    }
    String uri = string_copy(a, {out.data, out.count});
    array_free(&out);
    return uri;
}

// Appends `message` to `out` framed as an editor frames it:
// "Content-Length: N\r\n\r\n", then its N bytes.
static void lsp_frame(Arena *a, Array<u8> *out, String message) {
    String header = string_printf(a, "Content-Length: %lld\r\n\r\n", (long long)message.count);
    for (s64 i = 0; i < header.count; i++) array_add(out, header.data[i]);
    for (s64 i = 0; i < message.count; i++) array_add(out, message.data[i]);
}

// A .in's messages, each line but the empty ones and the // comments framed
// (lsp_frame), one after the other: rig lsp's input.
static String lsp_frames(Arena *a, String in) {
    Array<u8> out = {};
    for (s64 start = 0; start < in.count;) {
        s64 end = start;
        while (end < in.count && in.data[end] != '\n') end++;
        String line = string_slice(in, start, end - start);
        if (line.count && line.data[line.count - 1] == '\r') line.count--;
        if (line.count && !starts_with(line, "//")) lsp_frame(a, &out, line);
        start = end + 1;
    }
    String input = string_copy(a, {out.data, out.count});
    array_free(&out);
    return input;
}

// The bodies of the messages rig lsp wrote, `out`, its stdout, a line each
// in *bodies. Each message must be "Content-Length: N\r\n\r\n", that header
// and no other, as rig lsp writes every one, then its N bytes. {} when they
// all are, else where the first that isn't starts.
static String lsp_bodies(Arena *a, String out, String *bodies) {
    Array<u8> lines = {};
    s64 at = 0;
    while (at < out.count) {
        s64 start = at;
        String rest = string_slice(out, at, out.count - at);
        bool framed = starts_with(rest, "Content-Length: ");
        s64 n = 0;
        if (framed) {
            at += 16;
            s64 digits = at;
            // At most 12 digits, so n can't overflow; more than the output
            // holds fails below anyway.
            while (at < out.count && at - digits < 12 && out.data[at] >= '0' && out.data[at] <= '9') {
                n = n * 10 + (out.data[at] - '0');
                at++;
            }
            framed = at > digits && starts_with(string_slice(out, at, out.count - at), "\r\n\r\n") &&
                     n <= out.count - (at + 4);
        }
        if (!framed) {
            array_free(&lines);
            return string_printf(a, "rig lsp wrote something that isn't a message at byte %lld", (long long)start);
        }
        at += 4;
        for (s64 i = 0; i < n; i++) array_add(&lines, out.data[at + i]);
        array_add(&lines, '\n');
        at += n;
    }
    *bodies = string_copy(a, {lines.data, lines.count});
    array_free(&lines);
    return {};
}

// Runs rig lsp with `word` after "lsp" (none when null) and `input` on its
// stdin, within TIMEOUT, and holds it to `expected`, the bodies of the
// messages it must write, a line each, and `expected_exit`. {} when it
// holds, else why not.
static String lsp_run_test(Arena *a, String rig, const char *word, String input, String expected,
                           s32 expected_exit) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("lsp"));
    if (word) array_add(&argv, str(word));
    Process_Result result = {};
    bool ran = os_run_with_input(a, argv, {}, TIMEOUT, input, &result);
    array_free(&argv);
    if (!ran) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    if (result.timed_out) {
        return with_stderr(a, string_printf(a, "rig lsp took longer than %d seconds", TIMEOUT), result.err);
    }
    String bodies = {};
    String why = lsp_bodies(a, result.out, &bodies);
    if (why.count) return with_stderr(a, why, result.err);
    if (!string_eq(bodies, expected)) {
        return with_stderr(a, first_difference(a, "the messages", expected, bodies), result.err);
    }
    if (result.exit_code != expected_exit) {
        return with_stderr(a,
                           string_printf(a, "rig lsp exited with " STR_FMT ", expected %d",
                                         STR_ARG(exit_code_text(a, result.exit_code)), expected_exit),
                           result.err);
    }
    return {};
}

// The session tests/lsp/session/NAME (above). {} when it holds, else why
// not.
static String lsp_session_test(Arena *a, String rig, String name) {
    String in = {}, expected = {};
    String base = string_printf(a, "tests/lsp/session/" STR_FMT, STR_ARG(name));
    if (!os_read_file(a, string_printf(a, STR_FMT ".in", STR_ARG(base)), &in)) return str("can't read its .in");
    if (!os_read_file(a, string_printf(a, STR_FMT ".out", STR_ARG(base)), &expected)) return str("no .out file");
    s32 expected_exit = 0;
    String why = read_exit_file(a, string_printf(a, STR_FMT ".exit", STR_ARG(base)), &expected_exit);
    if (why.count) return why;
    String folder = path_absolute(a, os_current_directory(a), str("tests/lsp/session"), HOST_IS_WINDOWS);
    String sessions = lsp_file_uri(a, folder);
    String workspace = string_printf(a, STR_FMT "/workspace", STR_ARG(sessions));
    String modules = lsp_file_uri(a, rig_modules);
    in = replace_all(a, in, "@WORKSPACE@", workspace);
    in = replace_all(a, in, "@SESSIONS@", sessions);
    in = replace_all(a, in, "@MODULES@", modules);
    expected = without_carriage_returns(a, expected);
    expected = replace_all(a, expected, "@VERSION@", version_file_line(a));
    expected = replace_all(a, expected, "@WORKSPACE@", workspace);
    expected = replace_all(a, expected, "@SESSIONS@", sessions);
    expected = replace_all(a, expected, "@MODULES@", modules);
    return lsp_run_test(a, rig, nullptr, lsp_frames(a, in), expected, expected_exit);
}

// Every session of tests/lsp/session, each reported as "lsp session
// tests/lsp/session/NAME", in the pool, holding no key: rig lsp runs from
// the root and reads the sessions' folders, and what its checks run, a
// #run's code, writes nothing.
static void add_lsp_session_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/lsp/session"), &names)) {
        add_failure(list, str("tests/lsp/session"), "lsp",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".in")) continue;
        String name = string_slice(names[i], 0, names[i].count - 3);
        s64 job = add_test(list, string_printf(a, "lsp session tests/lsp/session/" STR_FMT, STR_ARG(name)), "lsp",
                           [](Job *job, Arena *a) {
                               job_report(job, lsp_session_test(a, runner_rig, *(const String *)job->data));
                           },
                           kept_string(name));
        job_in_pool(list, job);
    }
    array_free(&names);
}

// The messages the framing's cases send and get: initialize, with no
// encoding offered, and its answer; shutdown and its answer; exit.
#define LSP_INITIALIZE \
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"processId\":null,\"rootUri\":null," \
    "\"capabilities\":{}}}"
#define LSP_INITIALIZE_RESULT                                                                                         \
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"capabilities\":{\"positionEncoding\":\"utf-16\","                    \
    "\"textDocumentSync\":{\"openClose\":true,\"change\":2,\"save\":{\"includeText\":false}},"                        \
    "\"hoverProvider\":true,\"definitionProvider\":true,\"typeDefinitionProvider\":true,"                             \
    "\"referencesProvider\":true,\"documentHighlightProvider\":true,\"documentSymbolProvider\":true,"                 \
    "\"workspaceSymbolProvider\":true,\"completionProvider\":{\"triggerCharacters\":[\".\",\"#\"],"                    \
    "\"resolveProvider\":true},\"signatureHelpProvider\":{\"triggerCharacters\":[\"(\",\",\"],"                       \
    "\"retriggerCharacters\":[\")\"]},\"inlayHintProvider\":true,\"renameProvider\":true,\"workspace\":"              \
    "{\"workspaceFolders\":{\"supported\":true,\"changeNotifications\":true}}},\"serverInfo\":{\"name\":\"rig lsp\"," \
    "\"version\":\"@VERSION@\"}}}"
#define LSP_SHUTDOWN "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"
#define LSP_SHUTDOWN_RESULT "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}"
#define LSP_EXIT "{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"

// A case of rig lsp's framing: input a session's .in can't hold, since
// lsp_frames frames each of its lines the one way.
struct Lsp_Frame_Case {
    const char *what;
    const char *word;         // after "lsp", or null
    const char *raw;          // the input's first bytes, as they are
    const char *messages[3];  // then these, each framed (lsp_frame), up to the first nullptr
    s32 exit_code;
    const char *bodies;  // the bodies of the messages rig lsp must write, a line each; @VERSION@ as in a .out
};

static const Lsp_Frame_Case LSP_FRAME_CASES[] = {
    // A header that isn't right ends rig lsp at once, with 1: it can't tell
    // where the next message starts.
    {"a header with no Content-Length", nullptr, "Content-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n{}",
     {nullptr}, 1, ""},
    {"a Content-Length that isn't a number", nullptr, "Content-Length: 1x\r\n\r\n{}", {nullptr}, 1, ""},
    {"the input ends inside a message", nullptr, "Content-Length: 10\r\n\r\n{}", {nullptr}, 1, ""},
    {"a header line without ':'", nullptr, "Content-Length: 2\r\nnonsense\r\n\r\n{}", {nullptr}, 1, ""},
    // At the broken header, not at the input's end: the exit after it, which
    // would end rig lsp with 0 after the shutdown, is never read. 107 and
    // 44: LSP_INITIALIZE's and LSP_SHUTDOWN's bytes.
    {"a broken header after a shutdown",
     nullptr,
     "Content-Length: 107\r\n\r\n" LSP_INITIALIZE "Content-Length: 44\r\n\r\n" LSP_SHUTDOWN "Content-Length: 1x\r\n\r\n",
     {LSP_EXIT, nullptr},
     1,
     LSP_INITIALIZE_RESULT "\n" LSP_SHUTDOWN_RESULT "\n"},
    // exit ends rig lsp: the request after it isn't answered.
    {"a request after exit",
     nullptr,
     "",
     {LSP_INITIALIZE, LSP_EXIT, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"textDocument/hover\",\"params\":{}}"},
     1,
     LSP_INITIALIZE_RESULT "\n"},
    // 107: LSP_INITIALIZE's bytes.
    {"headers in any case, with Content-Type, then shutdown and exit",
     nullptr,
     "content-length: 107\r\nContent-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n" LSP_INITIALIZE,
     {LSP_SHUTDOWN, LSP_EXIT, nullptr},
     0,
     LSP_INITIALIZE_RESULT "\n" LSP_SHUTDOWN_RESULT "\n"},
    {"rig lsp --stdio",
     "--stdio",
     "",
     {LSP_INITIALIZE, LSP_SHUTDOWN, LSP_EXIT},
     0,
     LSP_INITIALIZE_RESULT "\n" LSP_SHUTDOWN_RESULT "\n"},
    // A byte that isn't UTF-8 in a string is read as U+FFFD: the didOpen is
    // taken, and nothing is answered to it. A session's .in can't hold one,
    // being text. 107: LSP_INITIALIZE's bytes.
    {"a didOpen whose text has a byte that isn't UTF-8",
     nullptr,
     "Content-Length: 107\r\n\r\n" LSP_INITIALIZE,
     {"{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":"
      "\"untitled:Untitled-1\",\"languageId\":\"rig\",\"version\":1,\"text\":\"a\xff" "b\"}}}",
      LSP_SHUTDOWN, LSP_EXIT},
     0,
     LSP_INITIALIZE_RESULT "\n" LSP_SHUTDOWN_RESULT "\n"},
};

// One of LSP_FRAME_CASES. {} when it holds, else why not.
static String lsp_frame_test(Arena *a, String rig, const Lsp_Frame_Case *c) {
    Array<u8> input = {};
    for (const char *b = c->raw; *b; b++) array_add(&input, (u8)*b);
    for (s64 i = 0; i < 3 && c->messages[i]; i++) lsp_frame(a, &input, str(c->messages[i]));
    String in = string_copy(a, {input.data, input.count});
    array_free(&input);
    String expected = replace_all(a, str(c->bodies), "@VERSION@", version_file_line(a));
    return lsp_run_test(a, rig, c->word, in, expected, c->exit_code);
}

// A message bigger than the 64 KiB rig lsp reads at a time: a didOpen of a
// text of LSP_BIG_TEXT bytes, between initialize and shutdown, so the
// reader's buffer grows and the message comes in several reads. The
// answers are only initialize's and shutdown's: one that comes broken
// would be answered with an error, or end rig lsp. {} when it holds, else
// why not.
const s64 LSP_BIG_TEXT = 200000;

static String lsp_big_message_test(Arena *a, String rig) {
    Array<u8> text = {};
    for (s64 i = 0; i < LSP_BIG_TEXT; i++) array_add(&text, (u8)(i % 80 == 79 ? ' ' : 'x'));
    String open = string_printf(a,
                                "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                                "{\"uri\":\"untitled:Untitled-1\",\"languageId\":\"rig\",\"version\":1,\"text\":\"" STR_FMT
                                "\"}}}",
                                (int)text.count, (const char *)text.data);
    array_free(&text);
    Array<u8> input = {};
    lsp_frame(a, &input, str(LSP_INITIALIZE));
    lsp_frame(a, &input, open);
    lsp_frame(a, &input, str(LSP_SHUTDOWN));
    lsp_frame(a, &input, str(LSP_EXIT));
    String in = string_copy(a, {input.data, input.count});
    array_free(&input);
    String expected =
        replace_all(a, str(LSP_INITIALIZE_RESULT "\n" LSP_SHUTDOWN_RESULT "\n"), "@VERSION@", version_file_line(a));
    return lsp_run_test(a, rig, nullptr, in, expected, 0);
}

#ifndef _WIN32
// An editor that goes, closing rig lsp's stdout, ends it through the write
// that fails (EPIPE), which it logs, with status 1: rig lsp ignores
// SIGPIPE, which would end it at once (141), its rig lsp-check children
// left running. rig lsp starts with SIGPIPE's default action, as from a
// shell, and a stdout no one reads from; it's given an initialize, whose
// answer it can't write. Linux only: Windows has no SIGPIPE. {} when it
// holds, else why not.
static String lsp_editor_gone_test(Arena *a, String rig) {
    Array<u8> input = {};
    lsp_frame(a, &input, str(LSP_INITIALIZE));
    const char *path = string_cstr(a, rig);
    // Each pipe closed on exec, so no other program the runner starts holds
    // an end of it; the child's dup2s clear the flag on its own copies.
    int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
    bool piped = os_pipe2(in, O_CLOEXEC) == 0 && os_pipe2(out, O_CLOEXEC) == 0 && os_pipe2(err, O_CLOEXEC) == 0;
    if (out[0] >= 0) close(out[0]);  // before rig lsp starts, so no write of its can succeed
    pid_t pid = piped ? fork() : -1;
    if (pid == 0) {
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(err[1], 2);
        close(in[0]);
        close(in[1]);
        close(out[1]);
        close(err[0]);
        close(err[1]);
        signal(SIGPIPE, SIG_DFL);
        execl(path, path, "lsp", (char *)nullptr);
        _exit(127);
    }
    // The runner keeps its ends: in[1] and err[0].
    if (in[0] >= 0) close(in[0]);
    if (out[1] >= 0) close(out[1]);
    if (err[1] >= 0) close(err[1]);
    if (pid < 0) {
        if (in[1] >= 0) close(in[1]);
        if (err[0] >= 0) close(err[0]);
        array_free(&input);
        return str("couldn't start rig lsp: no pipes or no fork");
    }
    // Its input, then its end; rig lsp may be gone already, and the write
    // then fails with EPIPE: the runner ignores SIGPIPE (main).
    for (s64 at = 0; at < input.count;) {
        ssize_t n = write(in[1], input.data + at, (size_t)(input.count - at));
        if (n <= 0) break;
        at += n;
    }
    close(in[1]);
    array_free(&input);
    // Its stderr, to its end or until TIMEOUT.
    Array<u8> log = {};
    s64 until = (s64)time(nullptr) + TIMEOUT;
    bool late = false;
    for (;;) {
        s64 left = until - (s64)time(nullptr);
        struct pollfd p = {err[0], POLLIN, 0};
        if (left <= 0 || poll(&p, 1, (int)(left * 1000)) == 0) {
            late = true;
            kill(pid, SIGKILL);
            break;
        }
        u8 chunk[4096];
        ssize_t n = read(err[0], chunk, sizeof chunk);
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; i++) array_add(&log, chunk[i]);
    }
    close(err[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    String err_text = string_copy(a, {log.data, log.count});
    array_free(&log);
    if (late) return with_stderr(a, string_printf(a, "rig lsp took longer than %d seconds", TIMEOUT), err_text);
    s32 code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    if (code != 1) {
        return with_stderr(a, string_printf(a, "rig lsp exited with %d, expected 1", (int)code), err_text);
    }
    String gone = str("rig lsp: can't write a message to stdout: the editor has gone, so rig lsp ends\n");
    if (find_from(err_text, 0, gone) < 0) {
        return with_stderr(a, str("rig lsp didn't log that the editor has gone"), err_text);
    }
    return {};
}
#endif

// --- rig lsp-check's indexes -------------------------------------------------
//
// rig lsp-check (src/lsp_check.h) reads one JSON object, its input, and
// writes one, the index of the program it checked, whose places are byte
// offsets into the files' texts. So a test is its input, NAME.in, and the
// index dumped (lsp_index_dump), NAME.out: a line for each entry, places
// as PATH:L:C, Rig's lines and columns, so a .out reads as a program's
// messages do, and the conversion from offsets is tested on the way.

// Whether rig lsp reads `index` as an index (lsp_index_read: every id and
// range in it in bounds, every word one it knows): false with *why,
// "rig lsp would refuse the index: WHY", when it wouldn't.
static bool lsp_index_decodes(Arena *a, const Json *index, String *why) {
    Lsp_Index *decoded = nullptr;
    String refused = {};
    if (lsp_index_read(a, index, &decoded, &refused)) {
        lsp_index_free(decoded);
        return true;
    }
    *why = string_printf(a, "rig lsp would refuse the index: " STR_FMT, STR_ARG(refused));
    return false;
}

// A file of an index, as its dump shows it.
struct Lsp_Dump_File {
    String shown;  // its path from tests/lsp/index, '/' between names; <MODULE> for a read-only module's
                   // module.rig, <MODULE>/NAME for its other files
    String text;   // the text it was checked with, its overlay's or the disk's; none for a made file
    bool project;
    bool made;
    String module;  // its module's name, empty for the program's
};

// A declaration of an index, as a dump shows it.
struct Lsp_Dump_Declaration {
    s64 file, at;
    s64 line, col;  // at's
    String name;
    String shown;  // a project file's PATH:L:C; a read-only one's <MODULE.NAME>
};

// A scope of an index, as a dump shows it: its file and its start, L:C.
struct Lsp_Dump_Scope {
    s64 file;
    String start;
};

// The groups of a dump's lines, in their order.
enum Lsp_Index_Group {
    LSP_INDEX_FILE,
    LSP_INDEX_DIAGNOSTIC,
    LSP_INDEX_STRING,
    LSP_INDEX_DECLARATION,
    LSP_INDEX_REFERENCE,
    LSP_INDEX_SCOPE,
    LSP_INDEX_TYPE,
    LSP_INDEX_CALL,
    LSP_INDEX_UNCHECKED,
    LSP_INDEX_UNCHECKED_FILE,
    LSP_INDEX_MODULE,
};

// One line of a dump, with what it's sorted by: its group, then its
// place's file as shown, line and column, then its text.
struct Lsp_Index_Line {
    Lsp_Index_Group group;
    String path;
    s64 line, col;
    String text;
};

// Each group's word, which starts its lines, by Lsp_Index_Group.
static const char *const LSP_INDEX_GROUPS[] = {"file",      "diagnostic", "string", "declaration",
                                               "reference", "scope",      "type",   "call",
                                               "unchecked", "unchecked-file", "module"};

// Whether x's line comes before y's.
static bool lsp_index_before(const Lsp_Index_Line &x, const Lsp_Index_Line &y) {
    if (x.group != y.group) return x.group < y.group;
    s64 common = x.path.count < y.path.count ? x.path.count : y.path.count;
    int order = common ? memcmp(x.path.data, y.path.data, (size_t)common) : 0;
    if (order != 0) return order < 0;
    if (x.path.count != y.path.count) return x.path.count < y.path.count;
    if (x.line != y.line) return x.line < y.line;
    if (x.col != y.col) return x.col < y.col;
    common = x.text.count < y.text.count ? x.text.count : y.text.count;
    order = common ? memcmp(x.text.data, y.text.data, (size_t)common) : 0;
    return order != 0 ? order < 0 : x.text.count < y.text.count;
}

// Rig's line and column of byte `offset` in `text`, both from 1, columns
// in bytes: line 1 starts after a UTF-8 byte-order mark, each later line
// after a '\n' (as diag_line_start counts them, written again here, since
// the runner has no compiler in it).
static void lsp_index_line_col(String text, s64 offset, s64 *line, s64 *col) {
    s64 start = text.count >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    *line = 1;
    for (s64 i = start; i < offset && i < text.count; i++) {
        if (text.data[i] == '\n') {
            (*line)++;
            start = i + 1;
        }
    }
    *col = offset - start + 1;
}

// `path` as a dump shows it when it's under `directory`: from there, '/'
// between names; else empty.
static String lsp_index_relative(Arena *a, String path, String directory) {
    String folded = os_fold_case(a, path), folded_directory = os_fold_case(a, directory);
    s64 n = directory.count;
    if (folded.count != path.count || folded_directory.count != n || path.count <= n + 1 ||
        memcmp(folded.data, folded_directory.data, (size_t)n) != 0 ||
        (path.data[n] != '/' && path.data[n] != '\\')) {
        return {};
    }
    String relative = string_copy(a, string_slice(path, n + 1, path.count - n - 1));
    for (s64 i = 0; i < relative.count; i++) {
        if (relative.data[i] == '\\') ((u8 *)relative.data)[i] = '/';
    }
    return relative;
}

// The text of file `path`, named `what` ("files[3]"), as rig lsp-check
// read it, in *text: its overlay's when it has one, else the disk's, but
// for a made file, which is on no disk. Then why it can't be read, or why
// `hash` isn't its text's (hash_string), which nothing checks of a made
// file's; {} when it is.
static String lsp_index_text(Arena *a, String what, String path, String hash, bool made,
                             Array<String> overlay_paths, Array<String> overlay_texts, String *text) {
    bool has_text = false;
    for (s64 o = 0; o < overlay_paths.count && !has_text; o++) {
        if (string_eq(os_fold_case(a, overlay_paths[o]), os_fold_case(a, path))) {
            *text = overlay_texts[o];
            has_text = true;
        }
    }
    if (made) return {};
    if (!has_text && !os_read_file(a, path, text)) {
        return string_printf(a, STR_FMT ", " STR_FMT ", can't be read", STR_ARG(what), STR_ARG(path));
    }
    String own = string_printf(a, "%016llx", (unsigned long long)hash_string(*text));
    if (!string_eq(hash, own)) {
        return string_printf(a, STR_FMT ", " STR_FMT ", has the hash " STR_FMT ", but its text's is " STR_FMT,
                             STR_ARG(what), STR_ARG(path), STR_ARG(hash), STR_ARG(own));
    }
    return {};
}

// The place `at` of file `file` of `files`, as "PATH:L:C", in *shown; or
// why it's no place of a file the index holds.
static String lsp_index_place(Arena *a, Array<Lsp_Dump_File> files, s64 file, s64 at, String *shown, s64 *line,
                              s64 *col) {
    if (file < 0 || file >= files.count) return string_printf(a, "a place in file %lld, which isn't one", (long long)file);
    const Lsp_Dump_File *f = &files[file];
    if (f->made) return string_printf(a, "a place in " STR_FMT ", a made file", STR_ARG(f->shown));
    if (at < 0 || at > f->text.count) {
        return string_printf(a, "offset %lld, outside " STR_FMT "'s %lld bytes", (long long)at, STR_ARG(f->shown),
                             (long long)f->text.count);
    }
    lsp_index_line_col(f->text, at, line, col);
    *shown = string_printf(a, STR_FMT ":%lld:%lld", STR_ARG(f->shown), (long long)*line, (long long)*col);
    return {};
}

// The names of the modules `imports` (indexes of `modules`) holds, in
// *names: "A, B", or "-" for none. Or why they aren't modules.
static String lsp_index_module_names(Arena *a, const Json *modules, const Json *imports, String *names) {
    if (!imports || imports->kind != JSON_ARRAY) return str("not an array");
    *names = imports->count ? String{} : str("-");
    for (s64 i = 0; i < imports->count; i++) {
        s64 module = -1;
        String name = {};
        if (!modules || !json_s64(imports->items[i], &module) || module < 0 || module >= modules->count ||
            !json_string(json_get(modules->items[module], "name"), &name)) {
            return string_printf(a, "item %lld isn't one of 'modules'", (long long)i);
        }
        if (module == 0) name = str("program");
        *names = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(*names), i ? ", " : "", STR_ARG(name));
    }
    return {};
}

// A range [start, end] of file `file` of an index, the JSON array `range`,
// as "L:C-L:C" in *shown, its start's line and column in *line and *col.
// Or why it isn't one.
static String lsp_index_range(Arena *a, Array<Lsp_Dump_File> files, s64 file, const Json *range, String *shown,
                              s64 *line, s64 *col) {
    s64 start = -1, end = -1, end_line = 0, end_col = 0;
    String ignored = {};
    if (!range || range->kind != JSON_ARRAY || range->count != 2 || !json_s64(range->items[0], &start) ||
        !json_s64(range->items[1], &end)) {
        return str("its range isn't [start, end]");
    }
    if (end < start) return str("its range ends before it starts");
    String why = lsp_index_place(a, files, file, start, &ignored, line, col);
    if (!why.count) why = lsp_index_place(a, files, file, end, &ignored, &end_line, &end_col);
    if (!why.count) {
        *shown = string_printf(a, "%lld:%lld-%lld:%lld", (long long)*line, (long long)*col, (long long)end_line,
                               (long long)end_col);
    }
    return why;
}

// The declarations, references, strings, scopes, types, calls and unchecked
// ranges of `index` (lsp_check.h's) as a dump's lines, added to *lines:
// those of the project's files alone. Or why they aren't right.
static String lsp_index_names(Arena *a, const Json *index, Array<Lsp_Dump_File> files,
                              Array<Lsp_Index_Line> *lines) {
    const Json *declarations = json_get(index, "declarations");
    const Json *references = json_get(index, "references");
    const Json *strings = json_get(index, "strings");
    const Json *scopes_json = json_get(index, "scopes");
    const Json *types = json_get(index, "types");
    const Json *calls = json_get(index, "calls");
    const Json *unchecked = json_get(index, "unchecked");
    const Json *lists[] = {declarations, references, strings, scopes_json, types, calls, unchecked};
    for (const Json *list : lists) {
        if (!list || list->kind != JSON_ARRAY) {
            return str("the index lacks its declarations, references, strings, scopes, types, calls or unchecked");
        }
    }
    String why = {};
    Array<Lsp_Dump_Declaration> declared = {};
    Array<Lsp_Dump_Scope> scopes = {};
    // First what the lines name: each declaration's place, each scope's start.
    for (s64 i = 0; i < declarations->count && !why.count; i++) {
        const Json *d = declarations->items[i];
        Lsp_Dump_Declaration declaration = {};
        if (!json_string(json_get(d, "name"), &declaration.name) || !json_s64(json_get(d, "file"), &declaration.file) ||
            !json_s64(json_get(d, "at"), &declaration.at)) {
            why = string_printf(a, "declarations[%lld] lacks its name, file or place", (long long)i);
            break;
        }
        why = lsp_index_place(a, files, declaration.file, declaration.at, &declaration.shown, &declaration.line,
                              &declaration.col);
        if (why.count) {
            why = string_printf(a, "declarations[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        const Lsp_Dump_File *f = &files[declaration.file];
        String written = string_slice(f->text, declaration.at,
                                      declaration.at + declaration.name.count <= f->text.count ? declaration.name.count : 0);
        if (!string_eq(written, declaration.name)) {
            why = string_printf(a, "declarations[%lld], '" STR_FMT "', isn't written at " STR_FMT, (long long)i,
                                STR_ARG(declaration.name), STR_ARG(declaration.shown));
            break;
        }
        if (!f->project && f->module.count) {
            declaration.shown = string_printf(a, "<" STR_FMT "." STR_FMT ">", STR_ARG(f->module), STR_ARG(declaration.name));
        }
        array_add(&declared, declaration);
    }
    for (s64 i = 0; i < scopes_json->count && !why.count; i++) {
        const Json *s = scopes_json->items[i];
        Lsp_Dump_Scope scope = {};
        String range = {};
        s64 line = 0, col = 0;
        if (!json_s64(json_get(s, "file"), &scope.file)) {
            why = string_printf(a, "scopes[%lld] has no file", (long long)i);
        } else if (scope.file < 0 || scope.file >= files.count || !files[scope.file].project) {
            why = string_printf(a, "scopes[%lld] isn't in one of the project's files", (long long)i);
        } else {
            why = lsp_index_range(a, files, scope.file, json_get(s, "range"), &range, &line, &col);
            if (why.count) why = string_printf(a, "scopes[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
        }
        scope.start = string_printf(a, "%lld:%lld", (long long)line, (long long)col);
        array_add(&scopes, scope);
    }

    // The declarations, each checked, its range, comment and ids, but shown
    // only for the project's files.
    for (s64 i = 0; i < declarations->count && !why.count; i++) {
        const Json *d = declarations->items[i];
        const Lsp_Dump_Declaration *declaration = &declared[i];
        String kind = {}, display = {}, range = {};
        s64 line = 0, col = 0;
        if (!json_string(json_get(d, "kind"), &kind) || !json_string(json_get(d, "display"), &display)) {
            why = string_printf(a, "declarations[%lld] lacks its kind or display", (long long)i);
            break;
        }
        why = lsp_index_range(a, files, declaration->file, json_get(d, "range"), &range, &line, &col);
        if (why.count) {
            why = string_printf(a, "declarations[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        String text = string_printf(a, "%s " STR_FMT " " STR_FMT " " STR_FMT " " STR_FMT,
                                    LSP_INDEX_GROUPS[LSP_INDEX_DECLARATION], STR_ARG(declaration->shown),
                                    STR_ARG(declaration->name), STR_ARG(kind), STR_ARG(range));
        s64 scope = -1, type = -1;
        String visibility = {}, inferred = {};
        if (json_get(d, "scope")) {
            if (!json_s64(json_get(d, "scope"), &scope) || scope < 0 || scope >= scopes.count) {
                why = string_printf(a, "declarations[%lld]'s scope isn't one", (long long)i);
                break;
            }
            text = string_printf(a, STR_FMT " scope " STR_FMT, STR_ARG(text), STR_ARG(scopes[scope].start));
        }
        if (json_get(d, "visibility")) {
            json_string(json_get(d, "visibility"), &visibility);
            text = string_printf(a, STR_FMT " " STR_FMT, STR_ARG(text), STR_ARG(visibility));
        }
        text = string_printf(a, STR_FMT " \"" STR_FMT "\"", STR_ARG(text), STR_ARG(display));
        if (json_get(d, "comment")) {
            why = lsp_index_range(a, files, declaration->file, json_get(d, "comment"), &range, &line, &col);
            if (why.count) {
                why = string_printf(a, "declarations[%lld]'s comment: " STR_FMT, (long long)i, STR_ARG(why));
                break;
            }
            text = string_printf(a, STR_FMT " comment " STR_FMT, STR_ARG(text), STR_ARG(range));
        }
        if (json_get(d, "type_declaration")) {
            if (!json_s64(json_get(d, "type_declaration"), &type) || type < 0 || type >= declared.count) {
                why = string_printf(a, "declarations[%lld]'s type_declaration isn't one", (long long)i);
                break;
            }
            text = string_printf(a, STR_FMT " type " STR_FMT, STR_ARG(text), STR_ARG(declared[type].shown));
        }
        if (json_get(d, "inferred")) {
            json_string(json_get(d, "inferred"), &inferred);
            text = string_printf(a, STR_FMT " inferred \"" STR_FMT "\"", STR_ARG(text), STR_ARG(inferred));
        }
        const Json *members = json_get(d, "members");
        if (members && members->kind == JSON_ARRAY && members->count) {
            text = string_printf(a, STR_FMT " members ", STR_ARG(text));
            for (s64 m = 0; m < members->count && !why.count; m++) {
                s64 member = -1;
                if (!json_s64(members->items[m], &member) || member < 0 || member >= declared.count) {
                    why = string_printf(a, "declarations[%lld]'s members[%lld] isn't one", (long long)i, (long long)m);
                    break;
                }
                text = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(text), m ? "," : "", STR_ARG(declared[member].shown));
            }
        }
        const Json *parameters = json_get(d, "parameters");
        if (parameters && parameters->kind == JSON_ARRAY && parameters->count) {
            text = string_printf(a, STR_FMT " parameters ", STR_ARG(text));
            for (s64 p = 0; p < parameters->count; p++) {
                String parameter = {};
                json_string(parameters->items[p], &parameter);
                text = string_printf(a, STR_FMT "%s\"" STR_FMT "\"", STR_ARG(text), p ? ", " : "", STR_ARG(parameter));
            }
        }
        // "using" and "parameter_types" are written only where they hold.
        if (json_get(d, "using")) {
            bool is_using = false;
            if (!json_bool(json_get(d, "using"), &is_using) || !is_using) {
                why = string_printf(a, "declarations[%lld]'s using isn't true", (long long)i);
                break;
            }
            text = string_printf(a, STR_FMT " using", STR_ARG(text));
        }
        String result = {};
        if (json_string(json_get(d, "result"), &result)) {
            text = string_printf(a, STR_FMT " result \"" STR_FMT "\"", STR_ARG(text), STR_ARG(result));
        }
        if (json_get(d, "result_declaration")) {
            if (!json_s64(json_get(d, "result_declaration"), &type) || type < 0 || type >= declared.count) {
                why = string_printf(a, "declarations[%lld]'s result_declaration isn't one", (long long)i);
                break;
            }
            text = string_printf(a, STR_FMT " result type " STR_FMT, STR_ARG(text), STR_ARG(declared[type].shown));
        }
        const Json *parameter_types = json_get(d, "parameter_types");
        if (parameter_types) {
            bool any = false;
            for (s64 p = 0; parameter_types->kind == JSON_ARRAY && p < parameter_types->count && !any; p++) {
                s64 parameter_type = -1;
                any = json_s64(parameter_types->items[p], &parameter_type) && parameter_type >= 0;
            }
            if (!any) {
                why = string_printf(a, "declarations[%lld]'s parameter_types isn't a list with one declaration",
                                    (long long)i);
                break;
            }
            text = string_printf(a, STR_FMT " parameter types ", STR_ARG(text));
            for (s64 p = 0; p < parameter_types->count && !why.count; p++) {
                s64 parameter_type = -1;
                if (!json_s64(parameter_types->items[p], &parameter_type) || parameter_type < -1 ||
                    parameter_type >= declared.count) {
                    why = string_printf(a, "declarations[%lld]'s parameter_types[%lld] isn't one or -1", (long long)i,
                                        (long long)p);
                    break;
                }
                text = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(text), p ? "," : "",
                                     STR_ARG(parameter_type >= 0 ? declared[parameter_type].shown : str("-")));
            }
        }
        // A read-only file's, checked all the same, isn't shown.
        if (!why.count && files[declaration->file].project) {
            array_add(lines, Lsp_Index_Line{LSP_INDEX_DECLARATION, files[declaration->file].shown, declaration->line,
                                            declaration->col, text});
        }
    }

    // The references and strings written in the project's files.
    for (s64 i = 0; i < references->count && !why.count; i++) {
        const Json *r = references->items[i];
        s64 file = -1, at = -1, length = -1, declaration = -1, flags = 0, line = 0, col = 0;
        String shown = {};
        if (!r || r->kind != JSON_ARRAY || r->count < 4 || r->count > 5 || !json_s64(r->items[0], &file) ||
            !json_s64(r->items[1], &at) || !json_s64(r->items[2], &length) ||
            !json_s64(r->items[3], &declaration) || (r->count == 5 && !json_s64(r->items[4], &flags)) ||
            declaration < 0 || declaration >= declared.count || (r->count == 5 && flags != 1)) {
            why = string_printf(a, "references[%lld] isn't [file, at, length, declaration, 1]", (long long)i);
            break;
        }
        why = lsp_index_place(a, files, file, at, &shown, &line, &col);
        if (why.count) {
            why = string_printf(a, "references[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        String written = at + length <= files[file].text.count ? string_slice(files[file].text, at, length) : String{};
        if (!string_eq(written, declared[declaration].name)) {
            why = string_printf(a, "references[%lld], at " STR_FMT ", isn't its declaration's name, '" STR_FMT "'",
                                (long long)i, STR_ARG(shown), STR_ARG(declared[declaration].name));
            break;
        }
        if (!files[file].project) continue;
        String text = string_printf(a, "%s " STR_FMT " -> " STR_FMT "%s", LSP_INDEX_GROUPS[LSP_INDEX_REFERENCE],
                                    STR_ARG(shown), STR_ARG(declared[declaration].shown), flags ? " dependent" : "");
        array_add(lines, Lsp_Index_Line{LSP_INDEX_REFERENCE, files[file].shown, line, col, text});
    }
    for (s64 i = 0; i < strings->count && !why.count; i++) {
        const Json *s = strings->items[i];
        s64 file = -1, at = -1, length = -1, target = -1, line = 0, col = 0, end_line = 0, end_col = 0;
        String shown = {}, ignored = {};
        if (!s || s->kind != JSON_ARRAY || s->count != 4 || !json_s64(s->items[0], &file) ||
            !json_s64(s->items[1], &at) || !json_s64(s->items[2], &length) ||
            !json_s64(s->items[3], &target) || length < 2 || target < 0 || target >= files.count) {
            why = string_printf(a, "strings[%lld] isn't [file, at, length, target]", (long long)i);
            break;
        }
        why = lsp_index_place(a, files, file, at, &shown, &line, &col);
        if (!why.count) why = lsp_index_place(a, files, file, at + length, &ignored, &end_line, &end_col);
        if (why.count) {
            why = string_printf(a, "strings[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        if (!files[file].project) continue;
        String text = string_printf(a, "%s " STR_FMT "-%lld:%lld -> " STR_FMT, LSP_INDEX_GROUPS[LSP_INDEX_STRING],
                                    STR_ARG(shown), (long long)end_line, (long long)end_col,
                                    STR_ARG(files[target].shown));
        array_add(lines, Lsp_Index_Line{LSP_INDEX_STRING, files[file].shown, line, col, text});
    }

    // The scopes, each with the declarations it holds.
    for (s64 i = 0; i < scopes_json->count && !why.count; i++) {
        const Json *s = scopes_json->items[i];
        String range = {};
        s64 parent = -1, line = 0, col = 0;
        why = lsp_index_range(a, files, scopes[i].file, json_get(s, "range"), &range, &line, &col);
        if (!why.count && (!json_s64(json_get(s, "parent"), &parent) || parent < -1 || parent >= i)) {
            why = str("its parent isn't a scope before it, or -1");
        }
        const Json *names = json_get(s, "names");
        if (!why.count && (!names || names->kind != JSON_ARRAY)) why = str("it has no names");
        if (why.count) {
            why = string_printf(a, "scopes[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        String text = string_printf(a, "%s " STR_FMT ":" STR_FMT " parent " STR_FMT, LSP_INDEX_GROUPS[LSP_INDEX_SCOPE],
                                    STR_ARG(files[scopes[i].file].shown), STR_ARG(range),
                                    STR_ARG(parent >= 0 ? scopes[parent].start : str("-")));
        for (s64 v = 0; v < names->count && !why.count; v++) {
            const Json *item = names->items[v];
            s64 declaration = -1, from = -1, from_line = 0, from_col = 0, at_line = 0, at_col = 0;
            String ignored = {};
            if (!item || item->kind != JSON_ARRAY || item->count != 2 || !json_s64(item->items[0], &declaration) ||
                !json_s64(item->items[1], &from) || declaration < 0 || declaration >= declared.count ||
                declared[declaration].file != scopes[i].file) {
                why = string_printf(a, "scopes[%lld].names[%lld] isn't [a declaration of its file, from]", (long long)i,
                                    (long long)v);
                break;
            }
            why = lsp_index_place(a, files, scopes[i].file, from, &ignored, &from_line, &from_col);
            if (!why.count) {
                why = lsp_index_place(a, files, scopes[i].file, declared[declaration].at, &ignored, &at_line, &at_col);
            }
            text = string_printf(a, STR_FMT "%s " STR_FMT " %lld:%lld from %lld:%lld", STR_ARG(text), v ? "," : "",
                                 STR_ARG(declared[declaration].name), (long long)at_line, (long long)at_col,
                                 (long long)from_line, (long long)from_col);
        }
        // Its implicit names, each [name, type, declaration or -1].
        const Json *implicit = json_get(s, "implicit");
        if (!why.count && implicit && (implicit->kind != JSON_ARRAY || !implicit->count)) {
            why = string_printf(a, "scopes[%lld].implicit isn't a list of one or more", (long long)i);
        }
        for (s64 v = 0; implicit && v < implicit->count && !why.count; v++) {
            const Json *item = implicit->items[v];
            String name = {}, type = {};
            s64 declaration = -1;
            if (!item || item->kind != JSON_ARRAY || item->count != 3 || !json_string(item->items[0], &name) ||
                !json_string(item->items[1], &type) || !json_s64(item->items[2], &declaration) || declaration < -1 ||
                declaration >= declared.count) {
                why = string_printf(a, "scopes[%lld].implicit[%lld] isn't [name, type, a declaration or -1]",
                                    (long long)i, (long long)v);
                break;
            }
            text = string_printf(a, STR_FMT "%s " STR_FMT " \"" STR_FMT "\"", STR_ARG(text), v ? "," : " implicit",
                                 STR_ARG(name), STR_ARG(type));
            if (declaration >= 0) {
                text = string_printf(a, STR_FMT " " STR_FMT, STR_ARG(text), STR_ARG(declared[declaration].shown));
            }
        }
        if (!why.count) array_add(lines, Lsp_Index_Line{LSP_INDEX_SCOPE, files[scopes[i].file].shown, line, col, text});
    }

    // The types, each [file, start, end, name], then its declaration when
    // the index has it, in one of the project's files.
    for (s64 i = 0; i < types->count && !why.count; i++) {
        const Json *t = types->items[i];
        s64 file = -1, declaration = -1, line = 0, col = 0;
        String name = {}, range = {};
        if (!t || t->kind != JSON_ARRAY || t->count < 4 || t->count > 5 || !json_s64(t->items[0], &file) ||
            !json_string(t->items[3], &name) || !name.count ||
            (t->count == 5 && (!json_s64(t->items[4], &declaration) || declaration < 0 ||
                               declaration >= declared.count))) {
            why = string_printf(a, "types[%lld] isn't [file, start, end, name, declaration]", (long long)i);
            break;
        }
        if (file < 0 || file >= files.count || !files[file].project) {
            why = string_printf(a, "types[%lld] isn't in one of the project's files", (long long)i);
            break;
        }
        // Its start and end, as a range is.
        Json pair = {};
        pair.kind = JSON_ARRAY;
        pair.items = t->items + 1;
        pair.count = 2;
        why = lsp_index_range(a, files, file, &pair, &range, &line, &col);
        if (why.count) {
            why = string_printf(a, "types[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        String text = string_printf(a, "%s " STR_FMT ":" STR_FMT " \"" STR_FMT "\"", LSP_INDEX_GROUPS[LSP_INDEX_TYPE],
                                    STR_ARG(files[file].shown), STR_ARG(range), STR_ARG(name));
        if (declaration >= 0) text = string_printf(a, STR_FMT " -> " STR_FMT, STR_ARG(text), STR_ARG(declared[declaration].shown));
        array_add(lines, Lsp_Index_Line{LSP_INDEX_TYPE, files[file].shown, line, col, text});
    }

    // The calls, each [file, open_paren, end, procedure, arguments], in one
    // of the project's files, each argument [start, end, parameter].
    for (s64 i = 0; i < calls->count && !why.count; i++) {
        const Json *k = calls->items[i];
        s64 file = -1, procedure = -1, line = 0, col = 0;
        String range = {};
        const Json *arguments = k && k->kind == JSON_ARRAY && k->count == 5 ? k->items[4] : nullptr;
        if (!arguments || arguments->kind != JSON_ARRAY || !json_s64(k->items[0], &file) ||
            !json_s64(k->items[3], &procedure) || procedure < 0 || procedure >= declared.count) {
            why = string_printf(a, "calls[%lld] isn't [file, open_paren, end, procedure, arguments]", (long long)i);
            break;
        }
        if (file < 0 || file >= files.count || !files[file].project) {
            why = string_printf(a, "calls[%lld] isn't in one of the project's files", (long long)i);
            break;
        }
        Json pair = {};
        pair.kind = JSON_ARRAY;
        pair.items = k->items + 1;
        pair.count = 2;
        why = lsp_index_range(a, files, file, &pair, &range, &line, &col);
        String text = string_printf(a, "%s " STR_FMT ":" STR_FMT " -> " STR_FMT, LSP_INDEX_GROUPS[LSP_INDEX_CALL],
                                    STR_ARG(files[file].shown), STR_ARG(range), STR_ARG(declared[procedure].shown));
        for (s64 g = 0; g < arguments->count && !why.count; g++) {
            const Json *argument = arguments->items[g];
            s64 parameter = -2, ignored_line = 0, ignored_col = 0;
            String shown = {};
            if (!argument || argument->kind != JSON_ARRAY || argument->count != 3 ||
                !json_s64(argument->items[2], &parameter) || parameter < -1) {
                why = string_printf(a, "arguments[%lld] isn't [start, end, parameter]", (long long)g);
                break;
            }
            pair.items = argument->items;
            why = lsp_index_range(a, files, file, &pair, &shown, &ignored_line, &ignored_col);
            text = string_printf(a, STR_FMT "%s" STR_FMT "=%lld", STR_ARG(text), g ? ", " : " args ", STR_ARG(shown),
                                 (long long)parameter);
        }
        if (why.count) {
            why = string_printf(a, "calls[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        array_add(lines, Lsp_Index_Line{LSP_INDEX_CALL, files[file].shown, line, col, text});
    }

    // The code never checked, each {file, range, why}: an #if's branch or
    // a generic's body, in one of the project's files.
    for (s64 i = 0; i < unchecked->count && !why.count; i++) {
        const Json *u = unchecked->items[i];
        s64 file = -1, line = 0, col = 0;
        String range = {}, reason = {};
        if (!json_s64(json_get(u, "file"), &file) || !json_string(json_get(u, "why"), &reason) ||
            !(string_eq(reason, str("if")) || string_eq(reason, str("generic")))) {
            why = string_printf(a, "unchecked[%lld] lacks its file, or its why isn't if or generic", (long long)i);
            break;
        }
        if (file < 0 || file >= files.count || !files[file].project) {
            why = string_printf(a, "unchecked[%lld] isn't in one of the project's files", (long long)i);
            break;
        }
        why = lsp_index_range(a, files, file, json_get(u, "range"), &range, &line, &col);
        if (why.count) {
            why = string_printf(a, "unchecked[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        String text = string_printf(a, "%s " STR_FMT ":" STR_FMT " " STR_FMT, LSP_INDEX_GROUPS[LSP_INDEX_UNCHECKED],
                                    STR_ARG(files[file].shown), STR_ARG(range), STR_ARG(reason));
        array_add(lines, Lsp_Index_Line{LSP_INDEX_UNCHECKED, files[file].shown, line, col, text});
    }
    array_free(&declared);
    array_free(&scopes);
    return why;
}

// The dump of `index`, rig lsp-check's answer for a program checked from
// `directory` (absolute) with `overlays`, the input's (absolute paths and
// their texts), in *dump: a line for each entry, grouped in
// LSP_INDEX_GROUPS' order, each group sorted by its places' files, lines
// and columns, then its text:
//
//   file PATH project [imports MODULE, ...]
//                                  each of the project's files, the modules
//                                  its own #imports import
//   file PATH made                 module mode's made main file
//   diagnostic PATH:L:C-L:C "MESSAGE" [related [PATH:L:C ]"LINE"]...
//   diagnostic "MESSAGE" ...       one at no place
//   string PATH:L:C-L:C -> FILE    a #load's or #import's string, the file
//                                  it names
//   declaration PATH:L:C NAME KIND L:C-L:C [scope L:C] [VISIBILITY] "DISPLAY"
//       [comment L:C-L:C] [type DECLARATION] [inferred "TYPE"]
//       [members DECLARATION,...] [parameters "TEXT", ...] [using]
//       [result "TYPE"] [result type DECLARATION]
//       [parameter types DECLARATION|-,...]
//                                  a declaration, at its name, its range, the
//                                  start of its scope, and the rest as the
//                                  index has them (lsp_check.h)
//   reference PATH:L:C -> DECLARATION [dependent]
//   scope PATH:L:C-L:C parent L:C|- [NAME L:C from L:C, ...]
//       [implicit NAME "TYPE"[ DECLARATION], ...]
//                                  a scope, the start of the one around it,
//                                  each name it holds, its place and where
//                                  it's visible from, and each implicit name,
//                                  its type and that type's declaration
//   type PATH:L:C-L:C "TYPE" [-> DECLARATION]
//                                  a call's or a member's type, and its
//                                  declaration when the index has it
//   call PATH:L:C-L:C -> DECLARATION [args L:C-L:C=PARAMETER, ...]
//                                  a call, from its '(' to its end, the
//                                  procedure called, and each argument
//                                  written, the parameter it fills (-1 for
//                                  none of its own: a '..' argument)
//   unchecked PATH:L:C-L:C if|generic
//                                  an #if's branch never checked, or the
//                                  body of a generic with no instance
//   unchecked-file PATH            a file only #if branches not taken load
//   module NAME imports MODULE, ...|-
//                                  the program's module ("program") and each
//                                  whose module.rig is the project's
//
// A DECLARATION is its name's place, PATH:L:C, or a read-only file's
// <MODULE.NAME>. A read-only file's own entries aren't shown, nor its
// module's, so a change to Preload or Basic changes no .out; but each is
// checked: its places in its file's text, a reference's text its
// declaration's name, its ids those of the index's entries. A type, a
// call and an unchecked range must be in one of the project's files. Each
// file's hash, an unchecked file's too, must be its text's (hash_string),
// the overlay's when it has one, else the disk's, but a made file's, which
// is on no disk (lsp_index_text). {} when the index is right, else what
// isn't.
static String lsp_index_dump(Arena *a, const Json *index, String directory, Array<String> overlay_paths,
                             Array<String> overlay_texts, String *dump) {
    if (!index || index->kind != JSON_OBJECT) return str("the index isn't a JSON object");
    bool loaded = false;
    if (!json_bool(json_get(index, "loaded"), &loaded)) return str("the index has no 'loaded'");
    const Json *files_json = json_get(index, "files");
    if (!files_json || files_json->kind != JSON_ARRAY) return str("the index has no 'files'");
    const Json *modules = json_get(index, "modules");
    if (loaded && (!modules || modules->kind != JSON_ARRAY)) return str("the index has no 'modules'");
    if (!loaded && modules) return str("an index not loaded has 'modules'");

    Array<Lsp_Dump_File> files = {};
    Array<Lsp_Index_Line> lines = {};
    String why = {};
    for (s64 i = 0; i < files_json->count && !why.count; i++) {
        const Json *f = files_json->items[i];
        Lsp_Dump_File file = {};
        String path = {}, hash = {};
        s64 module = -1;
        bool made = false;
        if (!json_string(json_get(f, "path"), &path) || !json_bool(json_get(f, "project"), &file.project) ||
            !json_string(json_get(f, "hash"), &hash)) {
            why = string_printf(a, "files[%lld] lacks its path, project or hash", (long long)i);
            break;
        }
        if (json_get(f, "made") && !(json_bool(json_get(f, "made"), &made) && made)) {
            why = string_printf(a, "files[%lld]'s 'made' isn't true", (long long)i);
            break;
        }
        file.made = made;
        if (loaded && !json_s64(json_get(f, "module"), &module)) {
            why = string_printf(a, "files[%lld] has no module", (long long)i);
            break;
        }
        why = lsp_index_text(a, string_printf(a, "files[%lld]", (long long)i), path, hash, made, overlay_paths,
                             overlay_texts, &file.text);
        if (why.count) break;
        file.shown = lsp_index_relative(a, path, directory);
        const Json *m = modules && module >= 0 && module < modules->count ? modules->items[module] : nullptr;
        if (loaded && !(m && json_string(json_get(m, "name"), &file.module))) {
            why = string_printf(a, "files[%lld]'s module isn't one of 'modules'", (long long)i);
            break;
        }
        if (!file.project && !made) {
            // A read-only file: by its module's name.
            String name = file.module;
            s64 module_file = -1;
            if (name.count) {
                json_s64(json_get(m, "file"), &module_file);
                String last = path;
                for (s64 c = path.count; c > 0; c--) {
                    if (path.data[c - 1] == '/' || path.data[c - 1] == '\\') {
                        last = string_slice(path, c, path.count - c);
                        break;
                    }
                }
                file.shown = module_file == i ? string_printf(a, "<" STR_FMT ">", STR_ARG(name))
                                              : string_printf(a, "<" STR_FMT ">/" STR_FMT, STR_ARG(name), STR_ARG(last));
            }
        }
        if (!file.shown.count) file.shown = path;
        array_add(&files, file);
        if (file.project || file.made) {
            String text = string_printf(a, "%s " STR_FMT " %s", LSP_INDEX_GROUPS[LSP_INDEX_FILE], STR_ARG(file.shown),
                                        file.made ? "made" : "project");
            const Json *imports = json_get(f, "imports");
            if (imports) {
                String names = {};
                why = lsp_index_module_names(a, modules, imports, &names);
                if (why.count || !imports->count) {
                    why = string_printf(a, "files[%lld]'s imports: " STR_FMT, (long long)i,
                                        STR_ARG(why.count ? why : str("empty, but written")));
                    break;
                }
                text = string_printf(a, STR_FMT " imports " STR_FMT, STR_ARG(text), STR_ARG(names));
            }
            array_add(&lines, Lsp_Index_Line{LSP_INDEX_FILE, file.shown, 0, 0, text});
        }
    }

    const Json *diagnostics = json_get(index, "diagnostics");
    if (!why.count && (!diagnostics || diagnostics->kind != JSON_ARRAY)) why = str("the index has no 'diagnostics'");
    for (s64 i = 0; !why.count && i < diagnostics->count; i++) {
        const Json *d = diagnostics->items[i];
        String message = {};
        if (!json_string(json_get(d, "message"), &message)) {
            why = string_printf(a, "diagnostics[%lld] has no message", (long long)i);
            break;
        }
        Lsp_Index_Line line = {LSP_INDEX_DIAGNOSTIC, {}, 0, 0, {}};
        String text = string_printf(a, "%s ", LSP_INDEX_GROUPS[LSP_INDEX_DIAGNOSTIC]);
        const Json *range = json_get(d, "range");
        if (json_get(d, "file") || range) {
            s64 file = -1, start = -1, end = -1, end_line = 0, end_col = 0;
            String shown = {}, ignored = {};
            if (!json_s64(json_get(d, "file"), &file) || !range || range->kind != JSON_ARRAY ||
                range->count != 2 || !json_s64(range->items[0], &start) || !json_s64(range->items[1], &end)) {
                why = string_printf(a, "diagnostics[%lld]'s file or range isn't right", (long long)i);
                break;
            }
            if (end < start) {
                why = string_printf(a, "diagnostics[%lld]'s range ends before it starts", (long long)i);
                break;
            }
            why = lsp_index_place(a, files, file, start, &shown, &line.line, &line.col);
            if (!why.count) why = lsp_index_place(a, files, file, end, &ignored, &end_line, &end_col);
            if (why.count) {
                why = string_printf(a, "diagnostics[%lld]: " STR_FMT, (long long)i, STR_ARG(why));
                break;
            }
            line.path = files[file].shown;
            text = string_printf(a, "%s " STR_FMT "-%lld:%lld ", LSP_INDEX_GROUPS[LSP_INDEX_DIAGNOSTIC], STR_ARG(shown),
                                 (long long)end_line, (long long)end_col);
        }
        text = string_printf(a, STR_FMT "\"" STR_FMT "\"", STR_ARG(text), STR_ARG(message));
        const Json *related = json_get(d, "related");
        for (s64 r = 0; related && related->kind == JSON_ARRAY && r < related->count && !why.count; r++) {
            const Json *item = related->items[r];
            String said = {}, shown = {};
            if (!json_string(json_get(item, "message"), &said)) {
                why = string_printf(a, "diagnostics[%lld].related[%lld] has no message", (long long)i, (long long)r);
                break;
            }
            if (json_get(item, "file")) {
                s64 file = -1, at = -1, l = 0, c = 0;
                if (!json_s64(json_get(item, "file"), &file) || !json_s64(json_get(item, "at"), &at)) {
                    why = string_printf(a, "diagnostics[%lld].related[%lld]'s place isn't right", (long long)i,
                                        (long long)r);
                    break;
                }
                why = lsp_index_place(a, files, file, at, &shown, &l, &c);
                if (why.count) break;
                shown = string_printf(a, STR_FMT " ", STR_ARG(shown));
            }
            text = string_printf(a, STR_FMT " related " STR_FMT "\"" STR_FMT "\"", STR_ARG(text), STR_ARG(shown),
                                 STR_ARG(said));
        }
        line.text = text;
        if (!why.count) array_add(&lines, line);
    }

    if (!why.count && loaded) why = lsp_index_names(a, index, files, &lines);
    // The files only #if branches not taken reach, each its hash checked as
    // a file's is.
    const Json *unchecked_files = json_get(index, "unchecked_files");
    if (!why.count && loaded && (!unchecked_files || unchecked_files->kind != JSON_ARRAY)) {
        why = str("the index has no 'unchecked_files'");
    }
    for (s64 i = 0; !why.count && loaded && i < unchecked_files->count; i++) {
        const Json *f = unchecked_files->items[i];
        String path = {}, hash = {}, text = {};
        if (!json_string(json_get(f, "path"), &path) || !json_string(json_get(f, "hash"), &hash)) {
            why = string_printf(a, "unchecked_files[%lld] lacks its path or hash", (long long)i);
            break;
        }
        why = lsp_index_text(a, string_printf(a, "unchecked_files[%lld]", (long long)i), path, hash, false,
                             overlay_paths, overlay_texts, &text);
        if (why.count) break;
        String shown = lsp_index_relative(a, path, directory);
        if (!shown.count) shown = path;
        String line = string_printf(a, "%s " STR_FMT, LSP_INDEX_GROUPS[LSP_INDEX_UNCHECKED_FILE], STR_ARG(shown));
        array_add(&lines, Lsp_Index_Line{LSP_INDEX_UNCHECKED_FILE, shown, 0, 0, line});
    }
    // The modules: the program's, and those whose module.rig is the
    // project's.
    s64 preload = -2;
    if (!why.count && loaded &&
        (!json_s64(json_get(index, "preload"), &preload) || preload < -1 || preload >= modules->count)) {
        why = str("the index's preload isn't one of its modules, or -1");
    }
    for (s64 i = 0; !why.count && loaded && i < modules->count; i++) {
        const Json *m = modules->items[i];
        s64 file = -2;
        String name = {}, imports = {};
        if (!json_string(json_get(m, "name"), &name) || !json_s64(json_get(m, "file"), &file) ||
            file < -1 || file >= files.count) {
            why = string_printf(a, "modules[%lld] lacks its name, or its file isn't right", (long long)i);
            break;
        }
        why = lsp_index_module_names(a, modules, json_get(m, "imports"), &imports);
        if (why.count) {
            why = string_printf(a, "modules[%lld]'s imports: " STR_FMT, (long long)i, STR_ARG(why));
            break;
        }
        if (i > 0 && (file < 0 || !files[file].project)) continue;
        String text = string_printf(a, "%s " STR_FMT " imports " STR_FMT, LSP_INDEX_GROUPS[LSP_INDEX_MODULE],
                                    STR_ARG(i == 0 ? str("program") : name), STR_ARG(imports));
        array_add(&lines, Lsp_Index_Line{LSP_INDEX_MODULE, {}, 0, 0, text});
    }

    if (!why.count) {
        // Into their order, by insertion: a dump has a few dozen lines.
        for (s64 i = 1; i < lines.count; i++) {
            Lsp_Index_Line x = lines[i];
            s64 j = i;
            while (j > 0 && lsp_index_before(x, lines[j - 1])) {
                lines[j] = lines[j - 1];
                j--;
            }
            lines[j] = x;
        }
        Array<u8> out = {};
        for (s64 i = 0; i < lines.count; i++) {
            for (s64 c = 0; c < lines[i].text.count; c++) array_add(&out, lines[i].text.data[c]);
            array_add(&out, '\n');
        }
        *dump = string_copy(a, {out.data, out.count});
        array_free(&out);
    }
    array_free(&files);
    array_free(&lines);
    return why;
}

// `text`'s lines, sorted, each ending in '\n' (a last one without its
// line break gets one).
static String sorted_lines(Arena *a, String text) {
    Array<String> lines = {};
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        array_add(&lines, string_slice(text, start, end - start));
        start = end + 1;
    }
    for (s64 i = 1; i < lines.count; i++) {
        String x = lines[i];
        s64 j = i;
        while (j > 0) {
            String y = lines[j - 1];
            s64 common = x.count < y.count ? x.count : y.count;
            int order = common ? memcmp(x.data, y.data, (size_t)common) : 0;
            if (order > 0 || (order == 0 && x.count >= y.count)) break;
            lines[j] = y;
            j--;
        }
        lines[j] = x;
    }
    Array<u8> out = {};
    for (s64 i = 0; i < lines.count; i++) {
        for (s64 c = 0; c < lines[i].count; c++) array_add(&out, lines[i].data[c]);
        array_add(&out, '\n');
    }
    String sorted = string_copy(a, {out.data, out.count});
    array_free(&out);
    array_free(&lines);
    return sorted;
}

// The test tests/lsp/index/NAME (the header's). {} when it holds, else
// why not.
static String lsp_index_test(Arena *a, String rig, String name) {
    String base = string_printf(a, "tests/lsp/index/" STR_FMT, STR_ARG(name));
    String in = {}, expected = {}, expected_err = {};
    if (!os_read_file(a, string_printf(a, STR_FMT ".in", STR_ARG(base)), &in)) return str("can't read its .in");
    s32 expected_exit = 0;
    String why = read_exit_file(a, string_printf(a, STR_FMT ".exit", STR_ARG(base)), &expected_exit);
    if (why.count) return why;
    // NAME.out, or for an index that differs by system, this one's.
    bool have_out = os_read_file(a, string_printf(a, STR_FMT ".out", STR_ARG(base)), &expected) ||
                    os_read_file(a, string_printf(a, STR_FMT ".%s.out", STR_ARG(base), HOST_IS_WINDOWS ? "windows" : "linux"),
                                 &expected);
    if (expected_exit == 0 && !have_out) return str("no .out file");
    if (expected_exit != 0 && have_out) return str("a .out file, but an exit status that isn't 0");
    os_read_file(a, string_printf(a, STR_FMT ".err", STR_ARG(base)), &expected_err);

    // The input, its paths made absolute: the main file's and the
    // overlays', each from tests/lsp/index.
    String directory = path_absolute(a, os_current_directory(a), str("tests/lsp/index"), HOST_IS_WINDOWS);
    Json *input = nullptr;
    if (!json_parse(a, in, &input, &why)) return string_printf(a, "its .in isn't JSON: " STR_FMT, STR_ARG(why));
    if (input->kind != JSON_OBJECT) return str("its .in isn't a JSON object");
    Array<String> overlay_paths = {}, overlay_texts = {};
    Json_Writer w = {};
    json_begin_object(&w);
    for (s64 i = 0; i < input->count; i++) {
        String key = input->members[i].key;
        const Json *value = input->members[i].value;
        json_write_key(&w, key);
        if (string_eq(key, str("main")) && value->kind == JSON_STRING) {
            json_write_string(&w, path_absolute(a, directory, value->text, HOST_IS_WINDOWS));
        } else if (string_eq(key, str("overlays")) && value->kind == JSON_OBJECT) {
            json_begin_object(&w);
            for (s64 o = 0; o < value->count; o++) {
                String path = path_absolute(a, directory, value->members[o].key, HOST_IS_WINDOWS);
                json_write_key(&w, path);
                json_write_json(&w, value->members[o].value);
                array_add(&overlay_paths, path);
                array_add(&overlay_texts, value->members[o].value->text);
            }
            json_end_object(&w);
        } else {
            json_write_json(&w, value);
        }
    }
    json_end_object(&w);
    String input_text = json_take(a, &w);

    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("lsp-check"));
    Process_Result result = {};
    bool ran = os_run_with_input(a, argv, directory, TIMEOUT, input_text, &result);
    array_free(&argv);
    if (!ran) {
        why = string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    } else if (result.timed_out) {
        why = with_stderr(a, string_printf(a, "rig lsp-check took longer than %d seconds", TIMEOUT), result.err);
    } else if (result.exit_code != expected_exit) {
        why = with_stderr(a,
                          string_printf(a, "rig lsp-check exited with " STR_FMT ", expected %d",
                                        STR_ARG(exit_code_text(a, result.exit_code)), expected_exit),
                          result.err);
    } else {
        String err = sorted_lines(a, normalise_newlines(a, result.err));
        String wanted_err = sorted_lines(a, without_carriage_returns(a, expected_err));
        if (!string_eq(err, wanted_err)) {
            why = first_difference(a, "stderr, its lines sorted", wanted_err, err);
        } else if (expected_exit != 0) {
            if (result.out.count) why = with_stderr(a, str("stdout isn't empty"), result.out);
        } else {
            Json *index = nullptr;
            String dump = {};
            if (!json_parse(a, result.out, &index, &why)) {
                why = string_printf(a, "stdout isn't JSON: " STR_FMT, STR_ARG(why));
            } else if (!lsp_index_decodes(a, index, &why)) {
                // rig lsp would refuse it: why is said.
            } else {
                why = lsp_index_dump(a, index, directory, overlay_paths, overlay_texts, &dump);
                if (!why.count && !string_eq(dump, without_carriage_returns(a, expected))) {
                    why = first_difference(a, "the index", without_carriage_returns(a, expected), dump);
                }
            }
        }
    }
    array_free(&overlay_paths);
    array_free(&overlay_texts);
    return why;
}

// Every test of tests/lsp/index, each reported as "lsp index
// tests/lsp/index/NAME", in the pool, holding no key: rig lsp-check runs
// in tests/lsp/index and writes nothing, as rig check doesn't.
static void add_lsp_index_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/lsp/index"), &names)) {
        add_failure(list, str("tests/lsp/index"), "lsp",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".in")) continue;
        String name = string_slice(names[i], 0, names[i].count - 3);
        s64 job = add_test(list, string_printf(a, "lsp index tests/lsp/index/" STR_FMT, STR_ARG(name)), "lsp",
                           [](Job *job, Arena *a) {
                               job_report(job, lsp_index_test(a, runner_rig, *(const String *)job->data));
                           },
                           kept_string(name));
        job_in_pool(list, job);
    }
    array_free(&names);
}

// --- rig build's report ------------------------------------------------------
//
// A rig build that succeeds ends with a report of where its time went (spec
// 10.1), unless it's given --quiet. Its times change from one run to the
// next, so it's checked by its shape, every time, line count and rate made
// a letter, and the times are held mostly to each other: a block's phases
// add up to no more than its total, and all's time is no less than its
// blocks' totals. A phase that always does real work, checking and lowering
// too in a program large enough, and every total, mustn't be 0.00 ms
// either. The line counts are known, and checked, block by block.

// The lines of `text` as rig counts a file's: one for each '\n', and one
// more when text follows the last.
static s64 text_lines(String text) {
    s64 lines = 0;
    for (s64 i = 0; i < text.count; i++) {
        if (text.data[i] == '\n') lines++;
    }
    if (text.count && text.data[text.count - 1] != '\n') lines++;
    return lines;
}

// The lines of the file at `path`, added to *lines. False when it can't be
// read.
static bool file_lines(Arena *a, String path, s64 *lines) {
    String text = {};
    if (!os_read_file(a, path, &text)) return false;
    *lines += text_lines(text);
    return true;
}

// The lines of modules/NAME's .rig files, every one of which its module.rig
// is or #loads, so a program that imports it loads them all (spec 2.14),
// added to *lines. False when one can't be listed or read.
static bool module_lines(Arena *a, const char *name, s64 *lines) {
    String dir = string_printf(a, "modules/%s", name);
    Array<String> names = {};
    bool ok = os_list_directory(a, dir, &names);
    for (s64 i = 0; ok && i < names.count; i++) {
        if (!ends_with(names[i], ".rig")) continue;
        ok = file_lines(a, string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(names[i])), lines);
    }
    array_free(&names);
    return ok;
}

// The number `digits` (all digits) is.
static s64 digits_value(String digits) {
    s64 value = 0;
    for (s64 i = 0; i < digits.count; i++) value = value * 10 + (digits.data[i] - '0');
    return value;
}

// Takes a time as the report prints it, "W.FF", and gives it in hundredths
// of a millisecond; -1, taking nothing, when there's none.
static s64 take_time(Cursor *c) {
    s64 start = c->at;
    String whole = take_run(c, DIGITS, -1);
    String hundredths = {};
    if (!whole.count || !take(c, ".") || !(hundredths = take_run(c, DIGITS, 2)).count) {
        c->at = start;
        return -1;
    }
    return digits_value(whole) * 100 + digits_value(hundredths);
}

// A report read back: `shape`, its text with every time "T" (a number
// followed by " ms", with the spaces before it, becomes " T"), every line
// count "L" and every rate "R"; `lines`, each total's and all's line count,
// in order; `runs`, each block's #run time, in hundredths of a millisecond,
// in order; `why`, {} when in every block the phases' times add up to no
// more than its total, give or take 0.01 ms a phase (the rounding), all's
// time is no less than the blocks' totals, give or take 0.01 ms a block,
// and no total, nor any loading, llvm module, optimising, object file or
// linking time, nor, for a large program (report_read's `large`), any
// checking or lowering time, is 0.00 ms (each reads files, or has LLVM or
// the linker, or the checker and lowerer over thousands of lines, do real
// work, taking far longer than the clock's step), else why not.
struct Read_Report {
    String shape;
    Array<s64> lines;  // the caller's to free
    Array<s64> runs;   // the caller's to free
    String why;
};

// Whether `phase` always takes measurable time (Read_Report's why): in a
// `large` program, checking and lowering do too.
static bool phase_takes_time(String phase, bool large) {
    if (large && (string_eq(phase, str("checking")) || string_eq(phase, str("lowering")))) return true;
    return string_eq(phase, str("loading")) || string_eq(phase, str("llvm module")) ||
           string_eq(phase, str("optimising")) || string_eq(phase, str("object file")) ||
           string_eq(phase, str("linking"));
}

// A line with a time is a phase's when it's indented and has nothing after
// " ms", a total's when it's indented and has its lines and rate after, and
// all's when it isn't indented; a line with no time is a block's title.
// `large`: the report's program is thousands of lines.
static Read_Report report_read(Arena *a, String text, bool large) {
    Read_Report r = {};
    r.shape = string_printf(a, "");
    String title = {};
    s64 phases_sum = 0, phases = 0, totals_sum = 0, blocks = 0;
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        String line = string_slice(text, start, end - start);
        String newline = str(end < text.count ? "\n" : "");
        start = end + 1;
        // The time: a run of spaces, the number, then " ms".
        s64 at = -1, time = -1;
        Cursor c = {line, 0};
        for (s64 i = 0; i < line.count && at < 0; i++) {
            if (line.data[i] != ' ' || (i > 0 && line.data[i - 1] == ' ')) continue;
            c.at = i;
            take_run(&c, " ", -1);
            time = take_time(&c);
            if (time >= 0 && take(&c, " ms")) at = i;
        }
        if (at < 0) {
            r.shape = string_printf(a, STR_FMT STR_FMT STR_FMT, STR_ARG(r.shape), STR_ARG(line), STR_ARG(newline));
            title = line;
            phases_sum = phases = 0;
            continue;
        }
        String shaped = string_printf(a, STR_FMT STR_FMT " T ms", STR_ARG(r.shape), STR_ARG(string_slice(line, 0, at)));
        s64 rest = c.at;
        String lines = {};
        bool counted = take(&c, "  ") && (lines = take_run(&c, DIGITS, -1)).count && take(&c, " lines, ") &&
                       take_run(&c, DIGITS, -1).count && take(&c, " lines/s") && c.at == line.count;
        if (counted) {
            r.shape = string_printf(a, STR_FMT "  L lines, R lines/s" STR_FMT, STR_ARG(shaped), STR_ARG(newline));
            array_add(&r.lines, digits_value(lines));
        } else {
            r.shape = string_printf(a, STR_FMT STR_FMT STR_FMT, STR_ARG(shaped),
                                    STR_ARG(string_slice(line, rest, line.count - rest)), STR_ARG(newline));
        }
        bool indented = starts_with(line, " ");
        // A phase's name: what's between the indent and the time.
        String name = indented ? string_slice(line, 2, at - 2) : String{};
        if (indented && !counted) {
            phases_sum += time;
            phases++;
            if (string_eq(name, str("#run"))) array_add(&r.runs, time);
            if (time == 0 && phase_takes_time(name, large) && !r.why.count) {
                r.why = string_printf(a, "'" STR_FMT "' of '" STR_FMT "' took 0.00 ms", STR_ARG(name), STR_ARG(title));
            }
        } else if (indented) {
            totals_sum += time;
            blocks++;
            if (phases_sum > time + phases && !r.why.count) {
                r.why = string_printf(a, "the phases of '" STR_FMT "' add up to %lld.%02lld ms, more than its total",
                                      STR_ARG(title), (long long)(phases_sum / 100), (long long)(phases_sum % 100));
            } else if (time == 0 && !r.why.count) {
                r.why = string_printf(a, "the total of '" STR_FMT "' is 0.00 ms", STR_ARG(title));
            }
        } else if (time + blocks < totals_sum && !r.why.count) {
            r.why = string_printf(a, "all took %lld.%02lld ms, less than its blocks' totals' %lld.%02lld ms",
                                  (long long)(time / 100), (long long)(time % 100), (long long)(totals_sum / 100),
                                  (long long)(totals_sum % 100));
        }
    }
    return r;
}

// The shape of a block (report_read's) for an ordinary program or a
// workspace titled `title`, with or without its optimising line.
static String program_block_shape(Arena *a, String title, bool optimised) {
    return string_printf(a,
                         STR_FMT "\n"
                                 "  loading T ms\n"
                                 "  checking T ms\n"
                                 "  #run T ms\n"
                                 "  lowering T ms\n"
                                 "  llvm module T ms\n"
                                 "%s"
                                 "  object file T ms\n"
                                 "  linking T ms\n"
                                 "  total T ms  L lines, R lines/s\n",
                         STR_ARG(title), optimised ? "  optimising T ms\n" : "");
}

// The shape of a build program's block, build.rig's (rig build with no
// file), which stops at #run, and of the all line that ends its report.
static const char *BUILD_PROGRAM_BLOCK_SHAPE = "build.rig\n"
                                               "  loading T ms\n"
                                               "  checking T ms\n"
                                               "  #run T ms\n"
                                               "  total T ms  L lines, R lines/s\n";
static const char *ALL_SHAPE = "all T ms  L lines, R lines/s\n";

// rig build tests/run/NAME.rig -o .build/tests/report-NAME, NAME a program
// that imports nothing, or, when `basic`, Basic alone: exit 0, nothing on
// stderr, and stdout the report alone: one block, every phase but
// optimising (rig build of a file is not optimised without --optimize),
// adding up, its #run time at least `least_run` hundredths of a millisecond,
// and its lines NAME.rig's and Preload's, which every program imports (spec
// 2.14), and Basic's when it imports it. Basic's thousands of lines make the program
// large (report_read's `large`). {} when it is, otherwise why not.
static String report_test(Arena *a, String rig, const char *name, s64 least_run, bool basic) {
    String source = string_printf(a, "tests/run/%s.rig", name);
    String output = string_printf(a, ".build/tests/report-%s", name);
    String program = string_printf(a, STR_FMT "%s", STR_ARG(output), EXE);
    remove(string_cstr(a, program));
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, source);
    array_add(&argv, str("-o"));
    array_add(&argv, output);
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, {}, &built, &why);
    array_free(&argv);
    if (!started) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    if (built.err.count) return with_stderr(a, str("rig build wrote to stderr"), built.err);
    if (!os_file_exists(program)) return string_printf(a, "rig build wrote no " STR_FMT, STR_ARG(program));
    s64 lines = 0;
    if (!file_lines(a, source, &lines) || !module_lines(a, "Preload", &lines) ||
        (basic && !module_lines(a, "Basic", &lines))) {
        return string_printf(a, "can't read " STR_FMT " or a module's files", STR_ARG(source));
    }
    Read_Report r = report_read(a, built.out, basic);
    String expected = program_block_shape(a, source, false);
    if (!string_eq(r.shape, expected)) {
        why = first_difference(a, "the report's shape", expected, r.shape);
    } else if (r.why.count) {
        why = r.why;
    } else if (r.runs[0] < least_run) {
        why = string_printf(a, "#run took %lld.%02lld ms, less than %lld.%02lld ms", (long long)(r.runs[0] / 100),
                            (long long)(r.runs[0] % 100), (long long)(least_run / 100), (long long)(least_run % 100));
    } else if (r.lines[0] != lines) {
        why = string_printf(a, "the report counts %lld lines, not %s.rig's and its modules' %lld",
                            (long long)r.lines[0], name, (long long)lines);
    }
    array_free(&r.lines);
    array_free(&r.runs);
    return why;
}

// tests/run/hello.rig's report: its #run took no time to speak of.
static String hello_report_test(Arena *a, String rig) {
    return report_test(a, rig, "hello", 0, false);
}

// tests/run/run_slow.rig's report: its constant's #run, run while checking,
// spins for a few milliseconds (more in a debug build), far longer than the
// phases' rounding or what the total has besides them. Its time is #run's,
// at least 1 ms, and not checking's too: counted twice, the phases would
// add up to more than the total by about the run's time.
static String slow_run_report_test(Arena *a, String rig) {
    return report_test(a, rig, "run_slow", 100, false);
}

// tests/run/basic_string.rig's report: it imports Basic, thousands of
// lines, which checking and lowering take a fraction of a millisecond or
// more over, so neither can be 0.00 ms: a phase whose time is never
// recorded would be.
static String basic_report_test(Arena *a, String rig) {
    return report_test(a, rig, "basic_string", 0, true);
}

// A workspace a build program's report has a block for, in order.
struct Report_Workspace {
    const char *name;
    bool optimised;
    const char *files[2];  // its build file and what that #loads, if anything
    const char *module;    // a module its files #import, Basic, if any
};

// The lines block `i` of tests/build/NAME's report counts, its own
// compilation's, added to *lines: block 0's, the build program's, are
// build.rig's and Compiler's, which it imports, and block i's after it
// workspace i - 1's files' and its module's; each has Preload's too, which
// every compilation imports (spec 2.14). False when a file can't be read.
static bool block_lines(Arena *a, const char *name, const Report_Workspace *workspaces, s64 i, s64 *lines) {
    if (!module_lines(a, "Preload", lines)) return false;
    if (i == 0) {
        return file_lines(a, string_printf(a, "tests/build/%s/build.rig", name), lines) &&
               module_lines(a, "Compiler", lines);
    }
    for (s64 f = 0; f < 2 && workspaces[i - 1].files[f]; f++) {
        String path = string_printf(a, "tests/build/%s/%s", name, workspaces[i - 1].files[f]);
        if (!file_lines(a, path, lines)) return false;
    }
    return !workspaces[i - 1].module || module_lines(a, workspaces[i - 1].module, lines);
}

// tests/build/NAME built in .build/tests/report-NAME (build_copy, without
// --quiet): exit 0, nothing on stderr, and stdout NAME's expected.build.out
// (nothing when there's none), then the report: the build program's block,
// each workspace's, `workspaces` in order, then all's line; its phases
// adding up, the build program's #run time not 0.00 ms (its top-level #runs
// make the workspaces), each block's lines its own files' (block_lines),
// and all's lines the blocks' summed. {} when it is, otherwise why not.
static String build_program_report(Arena *a, String rig, const char *name, const Report_Workspace *workspaces,
                                   s64 count) {
    String expected_out = {};
    os_read_file(a, string_printf(a, "tests/build/%s/expected.build.out", name), &expected_out);
    Process_Result built = {};
    String why = {};
    String dir = string_printf(a, ".build/tests/report-%s", name);
    if (!build_copy(a, rig, str(name), dir, false, &built, &why, false)) return why;
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    if (built.err.count) return with_stderr(a, str("rig build wrote to stderr"), built.err);
    String before = string_slice(built.out, 0, built.out.count < expected_out.count ? built.out.count : expected_out.count);
    if (!string_eq(before, expected_out)) {
        return first_difference(a, "rig build's stdout before the report", expected_out, before);
    }
    String expected = str(BUILD_PROGRAM_BLOCK_SHAPE);
    for (s64 i = 0; i < count; i++) {
        String title = string_printf(a, "workspace '%s'", workspaces[i].name);
        expected = string_printf(a, STR_FMT STR_FMT, STR_ARG(expected),
                                 STR_ARG(program_block_shape(a, title, workspaces[i].optimised)));
    }
    expected = string_printf(a, STR_FMT "%s", STR_ARG(expected), ALL_SHAPE);
    Read_Report r = report_read(a, string_slice(built.out, before.count, built.out.count - before.count), false);
    if (!string_eq(r.shape, expected)) {
        why = first_difference(a, "the report's shape", expected, r.shape);
    } else if (r.why.count) {
        why = r.why;
    } else if (r.runs[0] == 0) {
        why = str("the build program's #run took 0.00 ms");
    } else {
        s64 sum = 0;
        for (s64 i = 0; i + 1 < r.lines.count && !why.count; i++) {
            s64 lines = 0;
            String title = i ? string_printf(a, "workspace '%s'", workspaces[i - 1].name) : str("build.rig");
            if (!block_lines(a, name, workspaces, i, &lines)) {
                why = string_printf(a, "can't read the files of " STR_FMT, STR_ARG(title));
            } else if (r.lines[i] != lines) {
                why = string_printf(a, STR_FMT " counts %lld lines, not its files' %lld", STR_ARG(title),
                                    (long long)r.lines[i], (long long)lines);
            }
            sum += r.lines[i];
        }
        if (!why.count && r.lines[r.lines.count - 1] != sum) {
            why = string_printf(a, "all counts %lld lines, but its blocks %lld", (long long)r.lines[r.lines.count - 1],
                                (long long)sum);
        }
    }
    array_free(&r.lines);
    array_free(&r.runs);
    return why;
}

// tests/build/two_workspaces's report: the build program's own phases, up
// to #run, then greeter's and counter's, every phase but optimising, then
// all, after what the #runs printed.
static String build_program_report_test(Arena *a, String rig) {
    const Report_Workspace workspaces[] = {
        {"greeter", false, {"greeter.rig"}, nullptr},
        {"counter", false, {"src/counter.rig"}, nullptr},
    };
    return build_program_report(a, rig, "two_workspaces", workspaces, 2);
}

// tests/build/options's report: the workspaces built with optimize, fast,
// checked_fast and asserted, have their optimising line, and the others
// none.
static String optimised_report_test(Arena *a, String rig) {
    const Report_Workspace workspaces[] = {
        {"plain", false, {"sums.rig"}, nullptr},
        {"fast", true, {"fast.rig", "sums.rig"}, nullptr},
        {"unchecked", false, {"past_the_end.rig"}, nullptr},
        {"checked", false, {"checked.rig"}, nullptr},
        {"checked_fast", true, {"checked_fast.rig", "checked.rig"}, nullptr},
        {"asserted", true, {"asserted.rig"}, "Basic"},
    };
    return build_program_report(a, rig, "options", workspaces, 6);
}

// tests/build/workspace_failures built in .build/tests/report-failed
// (build_copy, without --quiet): two of its workspaces fail and the last,
// fine, builds, and rig exits 1 with nothing on stdout: a build that fails
// prints no report, whatever it built. {} when it does, otherwise why not.
static String failed_workspace_report_test(Arena *a, String rig) {
    Process_Result built = {};
    String why = {};
    String dir = str(".build/tests/report-failed");
    if (!build_copy(a, rig, str("workspace_failures"), dir, false, &built, &why, false)) return why;
    if (built.exit_code != 1) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, built.exit_code))),
            built.err);
    }
    String fine = string_printf(a, STR_FMT "/fine%s", STR_ARG(dir), EXE);
    if (!os_file_exists(fine)) return string_printf(a, "rig build wrote no " STR_FMT, STR_ARG(fine));
    if (built.out.count) return first_difference(a, "rig build's stdout", {}, built.out);
    return {};
}

// tests/build/exit_fails and tests/build/workspace_exit built in
// .build/tests/report-NAME (build_copy, without --quiet): a #run, the build
// program's and a workspace's, ends rig with exit(), and rig exits with the
// status it gave, its stdout what the runs printed (NAME's
// expected.build.out) and no report after it: the process ends inside the
// run. {} when it does, otherwise why not.
static String exit_report_test(Arena *a, String rig) {
    const char *names[] = {"exit_fails", "workspace_exit"};
    for (const char *name : names) {
        s32 expected_exit = 0;
        String why = read_exit_file(a, string_printf(a, "tests/build/%s/expected.exit", name), &expected_exit);
        if (why.count) return why;
        String expected_out = {};
        os_read_file(a, string_printf(a, "tests/build/%s/expected.build.out", name), &expected_out);
        Process_Result built = {};
        String dir = string_printf(a, ".build/tests/report-%s", name);
        if (!build_copy(a, rig, str(name), dir, false, &built, &why, false)) return why;
        if (built.exit_code != expected_exit) {
            return string_printf(a, "rig build of %s exited with " STR_FMT ", expected %d", name,
                                 STR_ARG(exit_code_text(a, built.exit_code)), expected_exit);
        }
        if (!string_eq(built.out, expected_out)) {
            return first_difference(a, string_cstr(a, string_printf(a, "%s's stdout", name)), expected_out, built.out);
        }
    }
    return {};
}

// A program of a directory of programs, for its job (add_directory): the
// program that tests it (rig, or bin/unit-tests), its directory, the test,
// and its name, NAME of DIR/NAME.rig.
struct Directory_Test {
    String program;
    const Program_Dir *place;
    String (*test)(Arena *a, String program, const Program_Dir *place, String name);
    String name;
};

// A Directory_Test in runner_arena, for a job's data.
static const Directory_Test *directory_test(String program, const Program_Dir *place,
                                            String (*test)(Arena *, String, const Program_Dir *, String), String name) {
    Directory_Test *t = arena_new<Directory_Test>(&runner_arena);
    *t = {program, place, test, name};
    return t;
}

// How the tests of a directory of programs run beside others
// (add_directory).
enum Directory_Jobs {
    // Each alone, as every job is until it has been checked.
    DIRECTORY_ALONE,
    // In the pool, holding no key: a test that writes nothing, as the names
    // tests (bin/unit-tests --names checks a program as rig check does,
    // which writes nothing).
    DIRECTORY_POOL,
    // In the pool, each holding its program's keys (hold_program_keys): a
    // test that builds the program from the root, or runs it, compiled or
    // interpreted.
    DIRECTORY_PROGRAMS,
    // In the pool, each holding object:NAME only: a check of the program
    // from the root (rig check, rig lsp-check), which writes nothing but
    // removes .build/NAME.obj first and fails if it, or NAME[.exe], is
    // there after (check_wrote), as a build of a program named NAME would
    // leave them. It runs no more than the program's expression #runs,
    // which write no file (a build program's may make a workspace, which
    // nothing builds), never the program itself, and links nothing.
    DIRECTORY_CHECKS,
};

// The programs that link a dynamic library from the root, DIR/NAME: on
// Windows rig build writes each DLL's import library in .build/imports, a
// system library's too (ntdll's here), named by K, its place on the link
// line, so the next such program's would take its place. On Linux only a
// dynamic library that isn't the system's is copied, into .build/libs/K
// the same way; a system library goes on the line by its path, so
// tests/run/system_library writes nothing there. Every job that links one
// from the root holds root-libraries: these programs', and on Windows
// tests/network's, whose rig test links ws2_32 (add_module_tests).
static const char *const ROOT_LIBRARY_PROGRAMS[] = {"tests/run/system_library"};

// The keys a job of DIR/NAME's program holds (jobs.h), for what it writes
// that another job's program may too:
// - object:NAME, always: rig builds DIR/NAME.rig from the root, writing
//   .build/NAME.obj or .o there, and the program, .build/tests/NAME[.exe]
//   for tests/run and tests/errors, may write files of its own name under
//   .build/tests (basic_file's, say), compiled or interpreted alike. A
//   program of the same name in another directory (tests/run's defer and
//   tests/debug's, say) builds the same object and program.
// - DIR/.build, for a build program (build_*.rig, spec 7.9): each empties
//   it first and fails if it appears (error_test).
// - root-libraries, for ROOT_LIBRARY_PROGRAMS.
static void hold_program_keys(Job_List *list, s64 job, const Program_Dir *place, String name) {
    Arena *a = &runner_arena;
    job_hold(list, job, string_printf(a, "object:" STR_FMT, STR_ARG(name)));
    if (starts_with(name, "build_")) job_hold(list, job, string_printf(a, STR_FMT "/.build", STR_ARG(place->dir)));
    String program = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(place->dir), STR_ARG(name));
    for (const char *linking : ROOT_LIBRARY_PROGRAMS) {
        if (string_eq(program, str(linking))) job_hold(list, job, str("root-libraries"));
    }
}

// Adds the tests of one directory of programs, `place`'s (in runner_arena,
// or a global), one for each NAME.rig, run with `program` (rig, or
// bin/unit-tests for the interpreted and names passes), each reported as
// `how` (empty, "interpreted ", "names ", "rig check ", "rig lsp-check " or
// "rig lsp-check untrusted ") and DIR/NAME, in `group`, alone or in the
// pool as `jobs` says.
static void add_directory(Job_List *list, String program, const char *how, const Program_Dir *place,
                          String (*test)(Arena *, String, const Program_Dir *, String), const char *group,
                          Directory_Jobs jobs) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, place->dir, &names)) {
        add_failure(list, string_printf(a, "%s" STR_FMT, how, STR_ARG(place->dir)), group,
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".rig")) continue;
        String name = string_slice(names[i], 0, names[i].count - 4);
        s64 job = add_test(list, string_printf(a, "%s" STR_FMT "/" STR_FMT, how, STR_ARG(place->dir), STR_ARG(name)),
                           group,
                           [](Job *job, Arena *a) {
                               const Directory_Test *t = (const Directory_Test *)job->data;
                               job_report(job, t->test(a, t->program, t->place, t->name));
                           },
                           directory_test(program, place, test, name));
        if (jobs != DIRECTORY_ALONE) job_in_pool(list, job);
        if (jobs == DIRECTORY_PROGRAMS) hold_program_keys(list, job, place, name);
        if (jobs == DIRECTORY_CHECKS) job_hold(list, job, string_printf(a, "object:" STR_FMT, STR_ARG(name)));
    }
    array_free(&names);
}

// Every case of tests/build (build_directory_test): each of its
// subdirectories that holds a build.rig, reported as tests/build/NAME. In
// the pool, holding no key: each runs rig, and the programs it builds, in
// its own copy, .build/tests/build/NAME, where rig writes all it writes.
static void add_build_directory_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/build"), &names)) {
        add_failure(list, str("tests/build"), "tests/build",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    os_make_directory(str(".build/tests/build"));
    for (s64 i = 0; i < names.count; i++) {
        if (!os_file_exists(string_printf(a, "tests/build/" STR_FMT "/build.rig", STR_ARG(names[i])))) continue;
        s64 job = add_test(list, string_printf(a, "tests/build/" STR_FMT, STR_ARG(names[i])), "tests/build",
                           [](Job *job, Arena *a) {
                               job_report(job, build_directory_test(a, runner_rig, *(const String *)job->data));
                           },
                           kept_string(names[i]));
        job_in_pool(list, job);
    }
    array_free(&names);
}

// Every case of tests/test (rig_test_case): each of its subdirectories,
// reported as tests/test/NAME. In the pool, holding no key: each runs rig
// test in its own copy, .build/tests/test/NAME, where it writes its .build,
// and no job writes a rig.lock above it, which the case looks for
// (expect_no_lock_above).
static void add_rig_test_cases(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/test"), &names)) {
        add_failure(list, str("tests/test"), "tests/test",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    os_make_directory(str(".build/tests/test"));
    for (s64 i = 0; i < names.count; i++) {
        s64 job = add_test(
            list, string_printf(a, "tests/test/" STR_FMT, STR_ARG(names[i])), "tests/test",
            [](Job *job, Arena *a) { job_report(job, rig_test_case(a, runner_rig, *(const String *)job->data)); },
            kept_string(names[i]));
        job_in_pool(list, job);
    }
    array_free(&names);
}

// `rig test modules/Testing`, from the repository's root: Testing's own
// tests, which make its checks fail on states of their own, run and pass.
// {} when they do, otherwise why not.
static String testing_own_tests_test(Arena *a, String rig) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("test"));
    array_add(&argv, str("modules/Testing"));
    Process_Result ran = {};
    String why = {};
    bool started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    if (ran.exit_code != 0 || ran.err.count) {
        return with_stderr(a, string_printf(a, "rig test exited with " STR_FMT, STR_ARG(exit_code_text(a, ran.exit_code))),
                           ran.err);
    }
    String expected = str("Testing.test_failing_checks ... PASS (12 checks)\n"
                          "Testing.test_values_differ ... PASS (11 checks)\n"
                          "\n"
                          "2 passed, 0 failed, 0 skipped\n");
    if (!string_eq(ran.out, expected)) return first_difference(a, "stdout", expected, ran.out);
    return {};
}

// DIR/NAME.rig, one of the tests of a module that ships with rig (path is
// DIR/NAME: tests/network's are Network's, tests/encoding's Encoding's,
// tests/dynamic's Dynamic's, tests/threads's Threads'), run as `rig test
// DIR/NAME.rig` from the repository's root and reported as DIR/NAME. It passes when rig test exits with 0 and writes nothing to
// stderr. What it prints isn't compared: a test skips where its system can't
// do what it checks, so the report differs from one system to the other. {}
// when it passes, otherwise why not.
static String module_test(Arena *a, String rig, String path) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("test"));
    array_add(&argv, string_printf(a, STR_FMT ".rig", STR_ARG(path)));
    Process_Result ran = {};
    String why = {};
    bool started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (started && (ran.exit_code != 0 || ran.err.count)) {
        why = with_stderr(
            a, string_printf(a, "rig test exited with " STR_FMT, STR_ARG(exit_code_text(a, ran.exit_code))), ran.err);
        // The test program reports on stdout, the checks that failed among it.
        if (ran.out.count) why = string_printf(a, STR_FMT "; its stdout:\n" STR_FMT, STR_ARG(why), STR_ARG(ran.out));
    }
    return why;
}

// Every DIR/NAME.rig (module_test). In the pool, each holding object:NAME-test,
// as rig test of NAME.rig from the root writes .build/NAME-test.obj and
// .build/NAME-test[.exe] there. Network's (of_network) hold two more:
// - on Windows root-libraries, as the Network module links ws2_32, a
//   system library, whose import library rig writes in .build/imports in
//   the root (ROOT_LIBRARY_PROGRAMS says why that's shared);
// - tests/network, which the network lock cases hold too, so they run one
//   at a time: they bind ports of the loopback the system picks, none
//   fixed, but time their waits, with bounds of a few seconds, which two
//   of them at once, competing for the loopback, could stretch.
static void add_module_tests(Job_List *list, const char *dir, bool of_network) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str(dir), &names)) {
        add_failure(list, str(dir), dir, string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".rig")) continue;
        String name = string_slice(names[i], 0, names[i].count - 4);
        String path = string_printf(a, "%s/" STR_FMT, dir, STR_ARG(name));
        s64 job =
            add_test(list, path, dir,
                     [](Job *job, Arena *a) { job_report(job, module_test(a, runner_rig, *(const String *)job->data)); },
                     kept_string(path));
        job_in_pool(list, job);
        job_hold(list, job, string_printf(a, "object:" STR_FMT "-test", STR_ARG(name)));
        if (!of_network) continue;
        if (HOST_IS_WINDOWS) job_hold(list, job, str("root-libraries"));
        job_hold(list, job, str("tests/network"));
    }
    array_free(&names);
}

// A test that writes its program's process id to pid.txt, a line, and then
// never ends: rig_test_stopped_test's.
static const char *HUNG_TEST =
    "#import \"Basic\";\n"
    "#import \"Testing\";\n"
    "\n"
    "#if OS == .WINDOWS {\n"
    "    process_id :: () -> u32 #foreign libc \"GetCurrentProcessId\";\n"
    "} else {\n"
    "    process_id :: () -> s32 #foreign libc \"getpid\";\n"
    "}\n"
    "\n"
    "test_hangs :: (t: *Test_State) #test {\n"
    "    write_entire_file(\"pid.txt\", tprint(\"{}\\n\", process_id()));\n"
    "    x := 0;\n"
    "    while true { x += 1; }\n"
    "}\n"
    "\n"
    "main :: () {}\n";

// Pauses for `milliseconds`.
static void pause_for(int milliseconds) {
#ifdef _WIN32
    Sleep((DWORD)milliseconds);
#else
    struct timespec pause = {milliseconds / 1000, (long)(milliseconds % 1000) * 1000000};
    nanosleep(&pause, nullptr);
#endif
}

// `rig test` of HUNG_TEST, in .build/tests/test_stopped, stopped once its
// test is running, as an editor stops a task or a CI its job: on Windows
// rig alone is ended (TerminateProcess), on Linux it's sent SIGTERM. The
// test program must end with it, within 10 seconds (spec 10.1), not run on
// forever, and rig must end too; on Linux by SIGTERM, which it passed on
// and which ended the program, so what started it sees it stopped (spec
// 10.1). rig's output goes to the null device. Whatever is left running
// when it fails is ended here, so a failure leaves nothing behind. {} when
// it holds, otherwise why not.
static String rig_test_stopped_test(Arena *a, String rig) {
    String dir = str(".build/tests/test_stopped");
    os_remove_tree(dir);
    if (!os_make_directories(dir)) return string_printf(a, "couldn't make " STR_FMT, STR_ARG(dir));
    String pid_file = string_printf(a, STR_FMT "/pid.txt", STR_ARG(dir));
    if (!os_write_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), str(HUNG_TEST))) {
        return string_printf(a, "couldn't write " STR_FMT "/main.rig", STR_ARG(dir));
    }
    String rig_path = os_absolute_path(a, rig);
#ifdef _WIN32
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
    HANDLE null_device = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                     OPEN_EXISTING, 0, nullptr);
    if (null_device == INVALID_HANDLE_VALUE) return str("couldn't open NUL");
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = startup.hStdOutput = startup.hStdError = null_device;
    Array<u8> line = {};
    append_quoted(&line, rig_path);
    for (const char *c = " test main.rig"; *c; c++) array_add(&line, (u8)*c);
    wchar_t *command_line = to_wide(a, {line.data, line.count});
    array_free(&line);
    PROCESS_INFORMATION process = {};
    BOOL started = CreateProcessW(to_wide(a, rig_path), command_line, nullptr, nullptr, TRUE, 0, nullptr,
                                  to_wide(a, dir), &startup, &process);
    CloseHandle(null_device);
    if (!started) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    CloseHandle(process.hThread);
    auto rig_running = [&]() { return WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT; };
    auto stop_rig = [&]() { TerminateProcess(process.hProcess, 1); };
    auto end_all = [&](u64 program) {
        TerminateProcess(process.hProcess, 1);
        HANDLE p = program ? OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD)program) : nullptr;
        if (p) {
            TerminateProcess(p, 1);
            CloseHandle(p);
        }
    };
#else
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    for (int fd = 0; fd < 3; fd++) posix_spawn_file_actions_addopen(&actions, fd, "/dev/null", O_RDWR, 0);
    posix_spawn_file_actions_addchdir_np(&actions, string_cstr(a, dir));
    // A process group of rig's own, which the test program joins, so that
    // end_all can end both; and, as os_run_*'s programs do, SIGPIPE's
    // default action, which the runner ignores (main), and no signal
    // blocked.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK |
                                                  OS_SPAWN_CLOEXEC_DEFAULT);
    posix_spawnattr_setpgroup(&attributes, 0);
    sigset_t no_signals, pipe_signal;
    sigemptyset(&no_signals);
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    posix_spawnattr_setsigmask(&attributes, &no_signals);
    posix_spawnattr_setsigdefault(&attributes, &pipe_signal);
    const char *cargv[] = {string_cstr(a, rig_path), "test", "main.rig", nullptr};
    pid_t rig_pid = 0;
    int spawn_error = posix_spawn(&rig_pid, cargv[0], &actions, &attributes, (char **)cargv, environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    if (spawn_error) return string_printf(a, "couldn't run " STR_FMT ": %s", STR_ARG(rig), strerror(spawn_error));
    int rig_status = 0;
    bool rig_ended = false;
    auto rig_running = [&]() {
        if (!rig_ended && waitpid(rig_pid, &rig_status, WNOHANG) == rig_pid) rig_ended = true;
        return !rig_ended;
    };
    auto stop_rig = [&]() { kill(rig_pid, SIGTERM); };
    auto end_all = [&](u64 program) {
        kill(-rig_pid, SIGKILL);
        if (program) kill((pid_t)program, SIGKILL);
        if (!rig_ended) waitpid(rig_pid, &rig_status, 0);
        rig_ended = true;
    };
#endif
    // The test program's id, once its test runs: rig has built it by then,
    // which takes a few seconds.
    u64 program = 0;
    String why = {};
    for (int waited = 0; !program && !why.count; waited += 50) {
        String text = {};
        if (os_read_file(a, pid_file, &text) && text.count && text.data[text.count - 1] == '\n') {
            for (s64 i = 0; i < text.count && text.data[i] >= '0' && text.data[i] <= '9'; i++) {
                program = program * 10 + (u64)(text.data[i] - '0');
            }
            if (!program) why = string_printf(a, "pid.txt holds no process id: " STR_FMT, STR_ARG(text));
        } else if (!rig_running()) {
            why = str("rig test ended before its test ran");
        } else if (waited >= TIMEOUT * 1000) {
            why = string_printf(a, "the test didn't run within %d seconds", TIMEOUT);
        } else {
            pause_for(50);
        }
    }
    if (!why.count) {
        stop_rig();
        // rig ends, and the program with it.
        int waited = 0;
        for (; waited < 10000 && (rig_running() || os_process_alive(program)); waited += 50) pause_for(50);
        if (os_process_alive(program)) {
            why = str("the test program ran on when rig test was stopped");
        } else if (rig_running()) {
            why = str("rig test ran on when it was stopped, though its test program had ended");
        }
#ifndef _WIN32
        else if (WIFEXITED(rig_status)) {
            why = string_printf(a, "rig test exited with %d, rather than end by the SIGTERM that ended its program",
                                WEXITSTATUS(rig_status));
        } else if (WIFSIGNALED(rig_status) && WTERMSIG(rig_status) != SIGTERM) {
            why = string_printf(a, "rig test ended by signal %d, rather than by the SIGTERM that ended its program",
                                WTERMSIG(rig_status));
        }
#endif
    }
    // Only after a failure, so a process id that has ended is never
    // used.
    if (why.count) end_all(program && os_process_alive(program) ? program : 0);
#ifdef _WIN32
    CloseHandle(process.hProcess);
#endif
    return why;
}

#ifdef _WIN32
// A test that ends with Ctrl+Break, which it sends to every process on its
// console, rig included, as Ctrl+Break or Ctrl+C at a terminal is sent;
// its own handler takes its time, then writes a line and ends the program
// with status 3: rig_test_break_test's.
static const char *BREAK_TEST =
    "#import \"Testing\";\n"
    "\n"
    "SetConsoleCtrlHandler :: (handler: (u32) -> s32 #c_call, add: s32) -> s32 #foreign libc;\n"
    "GenerateConsoleCtrlEvent :: (event: u32, group: u32) -> s32 #foreign libc;\n"
    "Sleep :: (milliseconds: u32) #foreign libc;\n"
    "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
    "fflush :: (file: *void) -> s32 #foreign libc;\n"
    "exit :: (status: s32) #foreign libc;\n"
    "\n"
    "on_break :: (event: u32) -> s32 #c_call {\n"
    "    Sleep(300);\n"
    "    printf(\"handler ran\\n\");\n"
    "    fflush(null);\n"
    "    exit(3);\n"
    "    return 1;\n"
    "}\n"
    "\n"
    "test_break :: (t: *Test_State) #test {\n"
    "    SetConsoleCtrlHandler(on_break, 1);\n"
    "    GenerateConsoleCtrlEvent(1, 0);  // CTRL_BREAK_EVENT, to the whole console\n"
    "    x := 0;\n"
    "    while true { x += 1; }\n"
    "}\n";

// `rig test` of BREAK_TEST, in .build/tests/test_break, in a console of its
// own, hidden, its output going to out.txt and err.txt there. The Ctrl+Break
// is the program's to handle: its handler must run to its end, and rig end
// when the program does, with its status, 3 (spec 10.1), rather than end at
// once, ending the program with it. Within TIMEOUT seconds, or rig is ended
// (and the program with it: it's in rig's job). {} when it holds,
// otherwise why not.
static String rig_test_break_test(Arena *a, String rig) {
    String dir = str(".build/tests/test_break");
    os_remove_tree(dir);
    if (!os_make_directories(dir)) return string_printf(a, "couldn't make " STR_FMT, STR_ARG(dir));
    if (!os_write_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), str(BREAK_TEST))) {
        return string_printf(a, "couldn't write " STR_FMT "/main.rig", STR_ARG(dir));
    }
    String out_path = string_printf(a, STR_FMT "/out.txt", STR_ARG(dir));
    String err_path = string_printf(a, STR_FMT "/err.txt", STR_ARG(dir));
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0,
                               nullptr);
    HANDLE out = CreateFileW(to_wide(a, out_path), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr);
    HANDLE err = CreateFileW(to_wide(a, err_path), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr);
    auto close_files = [&]() {
        HANDLE files[3] = {input, out, err};
        for (HANDLE h : files) {
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
    };
    if (input == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE || err == INVALID_HANDLE_VALUE) {
        close_files();
        return string_printf(a, "couldn't open NUL, or make " STR_FMT "'s out.txt and err.txt", STR_ARG(dir));
    }
    String rig_path = os_absolute_path(a, rig);
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdInput = input;
    startup.hStdOutput = out;
    startup.hStdError = err;
    Array<u8> line = {};
    append_quoted(&line, rig_path);
    for (const char *c = " test main.rig"; *c; c++) array_add(&line, (u8)*c);
    wchar_t *command_line = to_wide(a, {line.data, line.count});
    array_free(&line);
    PROCESS_INFORMATION process = {};
    BOOL started = CreateProcessW(to_wide(a, rig_path), command_line, nullptr, nullptr, TRUE, CREATE_NEW_CONSOLE,
                                  nullptr, to_wide(a, dir), &startup, &process);
    close_files();
    if (!started) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    CloseHandle(process.hThread);
    String why = {};
    if (WaitForSingleObject(process.hProcess, (DWORD)TIMEOUT * 1000) == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
        why = string_printf(a, "rig test didn't end within %d seconds", TIMEOUT);
    }
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    String got_out = {}, got_err = {};
    os_read_file(a, out_path, &got_out);
    os_read_file(a, err_path, &got_err);
    String expected = str("test_break ... handler ran\n");
    if (why.count) return with_stderr(a, why, got_err);
    if (code != 3) {
        return with_stderr(a,
                           string_printf(a, "rig test exited with " STR_FMT ", not the program's 3; its stdout: " STR_FMT,
                                         STR_ARG(exit_code_text(a, (s32)code)), STR_ARG(got_out)),
                           got_err);
    }
    if (got_err.count) return with_stderr(a, str("rig test wrote to stderr"), got_err);
    got_out = normalise_newlines(a, got_out);  // its C runtime writes \r\n
    if (!string_eq(got_out, expected)) return first_difference(a, "stdout", expected, got_out);
    return {};
}
#endif

// tests/build/optimised_c's programs, NAME.rig and NAME.out (but its
// build.rig), are copies of tests/run's, built optimised there: each must
// be the tests/run file of its name, byte for byte, so the two can't drift
// apart when tests/run's is changed. {} when they all are, otherwise the
// first that isn't, and how.
static String optimised_copies_test(Arena *a) {
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/build/optimised_c"), &names)) {
        return string_printf(a, "can't list tests/build/optimised_c: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = {};
    s64 copies = 0;
    for (s64 i = 0; i < names.count && !why.count; i++) {
        String name = names[i];
        bool rig = name.count > 4 && string_eq(string_slice(name, name.count - 4, 4), str(".rig"));
        bool out = name.count > 4 && string_eq(string_slice(name, name.count - 4, 4), str(".out"));
        if ((!rig && !out) || string_eq(name, str("build.rig"))) continue;
        copies++;
        String copy = {}, original = {};
        String copy_path = string_printf(a, "tests/build/optimised_c/" STR_FMT, STR_ARG(name));
        String original_path = string_printf(a, "tests/run/" STR_FMT, STR_ARG(name));
        if (!os_read_file(a, copy_path, &copy)) {
            why = string_printf(a, "can't read " STR_FMT, STR_ARG(copy_path));
        } else if (!os_read_file(a, original_path, &original)) {
            why = string_printf(a, STR_FMT " has no original: can't read " STR_FMT, STR_ARG(copy_path),
                                STR_ARG(original_path));
        } else if (!string_eq(copy, original)) {
            why = first_difference(a, string_cstr(a, copy_path), original, copy);
        }
    }
    array_free(&names);
    if (!why.count && copies == 0) why = str("tests/build/optimised_c has no copies to compare");
    return why;
}

// --- rig check ---------------------------------------------------------------
//
// rig check FILE.rig [--stdin | --stdin-for FILE.rig] does what rig build
// does up to the diagnostics and stops there: it must say exactly what rig
// build says about a program in tests/errors, nothing about one in
// tests/run, and write nothing, neither an object, a program nor a .build
// directory. With --stdin it reads the source from its standard input
// (what an editor has on screen, unsaved) and names it FILE.rig, which
// needn't exist, and whose directory the source's #loads are found from.
// rig check MAIN.rig --stdin-for FILE.rig checks the program MAIN.rig with
// stdin as the text of FILE.rig, a file it #loads (an editor's text of a
// loaded file, checked as part of its program): it must say what rig build
// would say if FILE.rig held that text, or that MAIN.rig doesn't load
// FILE.rig, or that it loads it only in an #if branch not taken on this
// system (spec 4.9).

// The directory where rig check is shown to write nothing, not even a
// .build (check_writes_nothing_test).
static const char *CHECK_DIR = ".build/tests/check";

// rig check FILE, or rig check FILE --stdin with `input` on stdin, in
// `directory` ({}: this one); false with `why` when it couldn't run.
static bool run_check(Arena *a, String rig, String file, bool from_stdin, String input, String directory,
                      Process_Result *result, String *why) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("check"));
    array_add(&argv, file);
    if (from_stdin) array_add(&argv, str("--stdin"));
    bool started = run_with_input(a, argv, directory, input, result, why);
    array_free(&argv);
    return started;
}

// rig check MAIN --stdin-for FILE, input on stdin, in `directory` ({}:
// this one); false with `why` when it couldn't run.
static bool run_check_for(Arena *a, String rig, String main, String file, String input, String directory,
                          Process_Result *result, String *why) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("check"));
    array_add(&argv, main);
    array_add(&argv, str("--stdin-for"));
    array_add(&argv, file);
    bool started = run_with_input(a, argv, directory, input, result, why);
    array_free(&argv);
    return started;
}

// rig check of a program whose constant's #run prints a line while it's
// checked, or, `modify`, whose generic's #modify block does (spec 7.12),
// and which has an error elsewhere: what the run printed is rig check's
// stdout, alone, and with stdout and stderr in one pipe it comes first,
// then the diagnostic, which rig prints once the check is done. The
// program is written here, in .build/tests, as a tests/errors program
// mustn't print.
static String check_run_output_test(Arena *a, String rig, bool modify) {
    String source = str(".build/tests/check_run_output.rig");
    String text = modify ? str("puts :: (s: *u8) -> s32 #foreign libc;\n"
                               "f :: (v: $T) #modify { puts(\"while checking\"); return true; } { }\n"
                               "g :: () { f(1); }\n"
                               "main :: () { x : int = \"text\"; }\n")
                         : str("puts :: (s: *u8) -> s32 #foreign libc;\n"
                               "say :: () -> int { puts(\"while checking\"); return 1; }\n"
                               "N :: #run say();\n"
                               "main :: () { x : int = \"text\"; }\n");
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String line = str("while checking\n");
    String expected = string_printf(a,
                                    STR_FMT STR_FMT ":4:24: error: a value of type 'string' doesn't convert to 'int' "
                                            "implicitly\n"
                                            "    main :: () { x : int = \"text\"; }\n"
                                            "                           ^\n",
                                    STR_ARG(line), STR_ARG(source));

    Process_Result checked = {};
    String why = {};
    if (!run_check(a, rig, source, false, {}, {}, &checked, &why)) return why;
    checked.out = normalise_newlines(a, checked.out);
    if (!string_eq(checked.out, line)) return first_difference(a, "stdout", line, checked.out);

    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("check"));
    array_add(&argv, source);
    Process_Result merged = {};
    bool started = os_run_merged(a, argv, {}, TIMEOUT, &merged);
    array_free(&argv);
    if (!started) return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    if (merged.timed_out) return string_printf(a, "rig check took longer than %d seconds", TIMEOUT);
    merged.out = normalise_newlines(a, merged.out);
    if (!string_eq(merged.out, expected)) return first_difference(a, "stdout and stderr", expected, merged.out);
    if (merged.exit_code != 1) {
        return string_printf(a, "rig check exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, merged.exit_code)));
    }
    return {};
}

// What's wrong with a check's result, or {}: its exit code, stdout and
// stderr against what they must be.
static String check_result(Arena *a, const char *what, Process_Result *r, s32 exit_code, String err) {
    if (r->exit_code != exit_code) {
        return with_stderr(a,
                           string_printf(a, "%s exited with " STR_FMT ", expected %d", what,
                                         STR_ARG(exit_code_text(a, r->exit_code)), exit_code),
                           r->err);
    }
    if (r->out.count) return string_printf(a, "%s wrote to stdout: \"" STR_FMT "\"", what, STR_ARG(r->out));
    if (!string_eq(r->err, err)) {
        return first_difference(a, string_cstr(a, string_printf(a, "%s's stderr", what)), err, r->err);
    }
    return {};
}

// What a check of tests/DIR/NAME.rig mustn't leave behind in the
// repository's root, where it runs: the object file rig build would write
// there, and the program.
static String check_wrote(Arena *a, String name) {
    String object = string_printf(a, ".build/" STR_FMT "%s", STR_ARG(name), OBJ);
    String program = string_printf(a, STR_FMT "%s", STR_ARG(name), EXE);
    if (os_file_exists(object)) return object;
    if (os_file_exists(program)) return program;
    return {};
}

// DIR/NAME.rig checked twice from the repository's root: by its path,
// and through --stdin, named by that path, as an editor checks the text it
// has on screen. Both must exit with `exit_code` and print `err`, and write
// nothing. The --stdin check runs where the file is named from too, since
// the files a program #loads are found from its name's directory
// (tests/run/ for tests/run/NAME.rig, whose #load "load/x.rig" is
// tests/run/load/x.rig). Here the text is the file's;
// check_stdin_of_another_text_test shows that it is stdin's under the name
// of a file that is there, and check_stdin_without_a_file_test under a name
// that isn't.
static String check_both_ways(Arena *a, String rig, const Program_Dir *place, String name, s32 exit_code,
                              String err) {
    String file = program_file(a, place, name, ".rig");
    String source = {};
    if (!os_read_file(a, file, &source)) return string_printf(a, "can't read " STR_FMT, STR_ARG(file));
    // rig build put an object here earlier; rig check mustn't make one.
    remove(string_cstr(a, string_printf(a, ".build/" STR_FMT "%s", STR_ARG(name), OBJ)));

    Process_Result r = {};
    String why = {};
    if (!run_check(a, rig, file, false, {}, {}, &r, &why)) return why;
    r.err = with_module_placeholders(a, r.err, rig_modules, rig_bin_modules, place->project);
    why = check_result(a, "rig check", &r, exit_code, err);
    if (why.count) return why;
    String wrote = check_wrote(a, name);
    if (wrote.count) return string_printf(a, "rig check wrote " STR_FMT, STR_ARG(wrote));

    if (!run_check(a, rig, file, true, source, {}, &r, &why)) return why;
    r.err = with_module_placeholders(a, r.err, rig_modules, rig_bin_modules, place->project);
    why = check_result(a, "rig check --stdin", &r, exit_code, err);
    if (why.count) return why;
    wrote = check_wrote(a, name);
    if (wrote.count) return string_printf(a, "rig check --stdin wrote " STR_FMT, STR_ARG(wrote));
    return {};
}

// A program of tests/errors (or a project's errors/): exit 1 and its .err,
// as rig build gives. But one whose errors only rig build finds (a
// top-level #run that fails, which rig check never runs, or a #compiler
// call, which only lowering finds) has a NAME.check.err, what rig check
// gives instead: exit 0 when it's empty, 1 otherwise, and it on stderr (its
// @NO_SUCH_FILE@ replaced too).
static String check_error_test(Arena *a, String rig, const Program_Dir *place, String name) {
    String expected = {};
    if (os_read_file(a, program_file(a, place, name, ".check.err"), &expected)) {
        expected = replace_all(a, expected, "@NO_SUCH_FILE@", no_such_file_message(a));
        return check_both_ways(a, rig, place, name, expected.count ? 1 : 0, expected);
    }
    if (!read_expected_errors(a, place, name, &expected)) return str("no .err file");
    return check_both_ways(a, rig, place, name, 1, expected);
}

// A program of tests/run (or a project's tests/): nothing to say, exit 0.
// Checking runs its expression #runs (which print nothing: rig check's
// stdout must be empty), never the program or its top-level runs, so one
// that fails when it runs still checks clean.
static String check_run_test(Arena *a, String rig, const Program_Dir *place, String name) {
    return check_both_ways(a, rig, place, name, 0, {});
}

// rig lsp-check over the programs rig check is held to (the header's): what
// a check from an editor says of a program must be what rig check says.

// What rig lsp-check said of a program: whether it answered with an index,
// and its diagnostics' heads (lsp_index_heads).
struct Lsp_Index_Said {
    bool answered;
    String heads;
};

// The trusted answers so far, by program file, for the untrusted test of
// the same program, which starts once it has ended (need_trusted_checks), to
// compare with.
// Read and written under runner_lock, its keys and heads in runner_arena.
static Table<Lsp_Index_Said> lsp_index_trusted;

// The first line of each of rig check's messages in `text`, which is what
// it prints (diag_render): each line that doesn't start with a space or a
// tab, the source line and caret under it and a message's further lines
// being indented. Each ends in '\n'.
static String message_heads(Arena *a, String text) {
    Array<u8> out = {};
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        if (end > start && text.data[start] != ' ' && text.data[start] != '\t') {
            for (s64 i = start; i < end; i++) array_add(&out, text.data[i]);
            array_add(&out, '\n');
        }
        start = end + 1;
    }
    String heads = string_copy(a, {out.data, out.count});
    array_free(&out);
    return heads;
}

// The diagnostics of `index`, rig lsp-check's answer for a program of
// `place` checked from the repository's root, as rig check's messages'
// first lines: "PATH:L:C: error: MESSAGE\n" each, in its order, PATH named
// as rig check names it: a file of the program's own module from the
// repository's root, '/' between names, as its #loads name it from the
// main file's path; a module's by its absolute path, as found; then each
// place's placeholder put in (with_module_placeholders), as the paths in
// the messages have it too. One at no place is "error: MESSAGE", which rig
// check never prints, so it never matches. Or why the index isn't right.
static String lsp_index_heads(Arena *a, const Json *index, const Program_Dir *place, String *heads) {
    const Json *files = json_get(index, "files");
    const Json *diagnostics = json_get(index, "diagnostics");
    if (!files || files->kind != JSON_ARRAY || !diagnostics || diagnostics->kind != JSON_ARRAY) {
        return str("the index lacks its files or diagnostics");
    }
    String here = os_current_directory(a);
    *heads = {};
    for (s64 i = 0; i < diagnostics->count; i++) {
        const Json *d = diagnostics->items[i];
        String message = {}, path = {}, text = {};
        s64 file = -1, module = -1, at = -1, line = 0, col = 0;
        if (!json_string(json_get(d, "message"), &message)) return string_printf(a, "diagnostics[%lld] has no message", (long long)i);
        const Json *range = json_get(d, "range");
        if (!json_get(d, "file")) {
            *heads = string_printf(a, STR_FMT "error: " STR_FMT "\n", STR_ARG(*heads), STR_ARG(message));
            continue;
        }
        if (!json_s64(json_get(d, "file"), &file) || file < 0 || file >= files->count || !range ||
            range->kind != JSON_ARRAY || range->count != 2 || !json_s64(range->items[0], &at) ||
            !json_string(json_get(files->items[file], "path"), &path) ||
            !json_s64(json_get(files->items[file], "module"), &module)) {
            return string_printf(a, "diagnostics[%lld]'s place isn't right", (long long)i);
        }
        if (!os_read_file(a, path, &text) || at < 0 || at > text.count) {
            return string_printf(a, "diagnostics[%lld] is at %lld, which isn't in " STR_FMT, (long long)i,
                                 (long long)at, STR_ARG(path));
        }
        lsp_index_line_col(text, at, &line, &col);
        String shown = module == 0 ? lsp_index_relative(a, path, here) : String{};
        if (!shown.count) shown = path;
        *heads = string_printf(a, STR_FMT STR_FMT ":%lld:%lld: error: " STR_FMT "\n", STR_ARG(*heads), STR_ARG(shown),
                               (long long)line, (long long)col, STR_ARG(message));
    }
    // The places' placeholders, in the modules' paths and in the messages.
    *heads = with_module_placeholders(a, *heads, rig_modules, rig_bin_modules, place->project);
    return {};
}

// rig lsp-check of DIR/NAME.rig, program mode, `trusted` or not (its
// run_compile_time_code), from the repository's root, as the server runs
// it in a workspace folder, in *said; or why it didn't run or its answer
// isn't right. One that gives no answer, exit not 0, has its exit status
// and its stderr, placeholders put in, in *result. All of it in `a`, the
// index and its parse tree too (lsp_index_check keeps only what's said).
static String lsp_index_check_in(Arena *a, String rig, const Program_Dir *place, String name, bool trusted,
                                 Lsp_Index_Said *said, Process_Result *result) {
    String here = os_current_directory(a);
    String file = program_file(a, place, name, ".rig");
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("main"));
    json_write_string(&w, path_absolute(a, here, file, HOST_IS_WINDOWS));
    json_write_key(&w, str("mode"));
    json_write_string(&w, str("program"));
    json_write_key(&w, str("run_compile_time_code"));
    json_write_bool(&w, trusted);
    json_write_key(&w, str("overlays"));
    json_begin_object(&w);
    json_end_object(&w);
    json_end_object(&w);
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("lsp-check"));
    String why = {};
    bool ran = run_with_input(a, argv, here, json_take(a, &w), result, &why);
    array_free(&argv);
    if (!ran) return why;
    result->err = with_module_placeholders(a, result->err, rig_modules, rig_bin_modules, place->project);
    *said = {};
    if (result->exit_code != 0) {
        if (result->out.count) return with_stderr(a, str("rig lsp-check gave no index, but wrote to stdout"), result->out);
        return {};
    }
    if (result->err.count) return with_stderr(a, str("rig lsp-check wrote to stderr"), result->err);
    Json *index = nullptr;
    if (!json_parse(a, result->out, &index, &why)) return string_printf(a, "stdout isn't JSON: " STR_FMT, STR_ARG(why));
    if (!lsp_index_decodes(a, index, &why)) return why;
    said->answered = true;
    return lsp_index_heads(a, index, place, &said->heads);
}

// lsp_index_check_in, run in an arena of its own, freed here, as an index
// and its parse tree are big (hundreds of megabytes over the sweeps) and
// dead once its heads are taken: only the heads, the stderr, why, and the
// stdout of one that gave no index are kept, in `a`. One that answered has
// no stdout in *result: its index is gone. Like rig check, it must write
// nothing (check_wrote): the server runs it on every pause in typing.
static String lsp_index_check(Arena *a, String rig, const Program_Dir *place, String name, bool trusted,
                              Lsp_Index_Said *said, Process_Result *result) {
    // rig build put an object here earlier; rig lsp-check mustn't make one.
    remove(string_cstr(a, string_printf(a, ".build/" STR_FMT "%s", STR_ARG(name), OBJ)));
    Arena scratch = arena_make();
    String why = string_copy(a, lsp_index_check_in(&scratch, rig, place, name, trusted, said, result));
    said->heads = string_copy(a, said->heads);
    result->err = string_copy(a, result->err);
    result->out = said->answered ? String{} : string_copy(a, result->out);
    arena_free(&scratch);
    if (why.count) return why;
    String wrote = check_wrote(a, name);
    if (wrote.count) return string_printf(a, "rig lsp-check wrote " STR_FMT, STR_ARG(wrote));
    return {};
}

// rig lsp-check of a program of `place`, trusted, held to `expected`, what
// rig check prints with exit status `exit_code`: its diagnostics' heads
// those of rig check's messages; or, with no index (a #run that calls
// exit()), rig check's exit status and stderr. Its answer is kept for the
// untrusted test (lsp_index_trusted).
static String lsp_index_held_to(Arena *a, String rig, const Program_Dir *place, String name, s32 exit_code,
                                String expected) {
    Lsp_Index_Said said = {};
    Process_Result r = {};
    String why = lsp_index_check(a, rig, place, name, true, &said, &r);
    if (why.count) return why;
    lsp_lock(runner_lock);
    Lsp_Index_Said kept = {said.answered, string_copy(&runner_arena, said.heads)};
    table_put(&lsp_index_trusted, string_copy(&runner_arena, program_file(a, place, name, ".rig")), kept);
    lsp_unlock(runner_lock);
    if (!said.answered) return check_result(a, "rig lsp-check, with no index,", &r, exit_code, expected);
    String wanted = message_heads(a, expected);
    if (!string_eq(said.heads, wanted)) return first_difference(a, "the index's diagnostics", wanted, said.heads);
    return {};
}

// A program of tests/errors, held to what check_error_test holds rig check
// to: its NAME.check.err when it has one, else its .err.
static String lsp_index_error_test(Arena *a, String rig, const Program_Dir *place, String name) {
    String expected = {};
    if (os_read_file(a, program_file(a, place, name, ".check.err"), &expected)) {
        expected = replace_all(a, expected, "@NO_SUCH_FILE@", no_such_file_message(a));
        return lsp_index_held_to(a, rig, place, name, expected.count ? 1 : 0, expected);
    }
    if (!read_expected_errors(a, place, name, &expected)) return str("no .err file");
    return lsp_index_held_to(a, rig, place, name, 1, expected);
}

// A program of tests/run, as check_run_test's: nothing to say.
static String lsp_index_run_test(Arena *a, String rig, const Program_Dir *place, String name) {
    return lsp_index_held_to(a, rig, place, name, 0, {});
}

// Adds each line of `heads` (lsp_index_heads', each ending in '\n') to
// *lines, without its '\n'.
static void add_head_lines(Array<String> *lines, String heads) {
    for (s64 start = 0; start < heads.count;) {
        s64 end = start;
        while (end < heads.count && heads.data[end] != '\n') end++;
        array_add(lines, string_slice(heads, start, end - start));
        start = end + 1;
    }
}

// A program checked untrusted (run_compile_time_code false), when it
// answered trusted: it answers too, each of its diagnostics one of the
// trusted ones, since a #run with no value and an instance refused say
// nothing more. Programs that gave no index trusted (a #run that calls
// exit()) pass: there is nothing to compare with.
static String lsp_index_untrusted_test(Arena *a, String rig, const Program_Dir *place, String name) {
    Lsp_Index_Said trusted = {}, untrusted = {};
    Process_Result r = {};
    String why = {};
    lsp_lock(runner_lock);
    Lsp_Index_Said *known = table_get(&lsp_index_trusted, program_file(a, place, name, ".rig"));
    if (known) trusted = *known;
    lsp_unlock(runner_lock);
    if (!known) {
        why = lsp_index_check(a, rig, place, name, true, &trusted, &r);
        if (why.count) return string_printf(a, "trusted: " STR_FMT, STR_ARG(why));
    }
    if (!trusted.answered) return {};
    why = lsp_index_check(a, rig, place, name, false, &untrusted, &r);
    if (why.count) return why;
    if (!untrusted.answered) {
        return with_stderr(a, string_printf(a, "rig lsp-check exited with " STR_FMT ", with no index",
                                            STR_ARG(exit_code_text(a, r.exit_code))),
                           r.err);
    }
    // Each head among the trusted ones, each of those taken once.
    Array<String> left = {}, heads = {};
    add_head_lines(&left, trusted.heads);
    add_head_lines(&heads, untrusted.heads);
    for (s64 h = 0; h < heads.count && !why.count; h++) {
        s64 found = -1;
        for (s64 i = 0; i < left.count && found < 0; i++) {
            if (string_eq(left[i], heads[h])) found = i;
        }
        if (found < 0) {
            why = string_printf(a, "untrusted, it says what it doesn't trusted: " STR_FMT, STR_ARG(heads[h]));
        } else {
            left[found] = {};
        }
    }
    array_free(&left);
    array_free(&heads);
    return why;
}

// The names tests (issue #309): bin/unit-tests --names
// (tests/unit/names_mode.cpp), which checks a program as rig check does, in
// the editor's mode, then builds its names index (src/names.h) and checks
// the index's invariants.

// `unit_tests` --names FILE, with --dump when `dump` (before FILE when
// `dump_first`), from the repository's root; false with `why` when it
// couldn't run. Its stdout is as written, a dump's line endings too
// (run_as_written). A module's file in its stderr is named by its
// placeholder (with_module_placeholders), as bin/unit-tests's loader found
// it, against `place`'s project.
static bool run_names(Arena *a, String unit_tests, String file, bool dump, const Program_Dir *place,
                      Process_Result *result, String *why, bool dump_first = false) {
    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--names"));
    if (dump && dump_first) array_add(&argv, str("--dump"));
    array_add(&argv, file);
    if (dump && !dump_first) array_add(&argv, str("--dump"));
    bool started = run_as_written(a, argv, {}, TIMEOUT, result, why);
    array_free(&argv);
    if (started) {
        result->err = with_module_placeholders(a, result->err, unit_tests_modules, unit_tests_bin_modules,
                                               place->project);
    }
    return started;
}

// A program of tests/errors checked by `unit_tests` --names: held to exactly
// what check_error_test holds rig check to, its NAME.check.err when it has
// one, else its .err, with exit 1 (0 for an empty .check.err) and nothing on
// stdout. So the editor's check says what rig check says, and the index is
// built, its invariants holding, for a program with errors too.
static String names_error_test(Arena *a, String unit_tests, const Program_Dir *place, String name) {
    String expected = {};
    s32 exit_code = 1;
    if (os_read_file(a, program_file(a, place, name, ".check.err"), &expected)) {
        expected = replace_all(a, expected, "@NO_SUCH_FILE@", no_such_file_message(a));
        exit_code = expected.count ? 1 : 0;
    } else if (!read_expected_errors(a, place, name, &expected)) {
        return str("no .err file");
    }
    Process_Result r = {};
    String why = {};
    if (!run_names(a, unit_tests, program_file(a, place, name, ".rig"), false, place, &r, &why)) return why;
    return check_result(a, "unit-tests --names", &r, exit_code, expected);
}

// A program of tests/run checked by `unit_tests` --names, as check_run_test
// checks it with rig check: nothing to say, exit 0, nothing on stdout.
static String names_run_test(Arena *a, String unit_tests, const Program_Dir *place, String name) {
    Process_Result r = {};
    String why = {};
    if (!run_names(a, unit_tests, program_file(a, place, name, ".rig"), false, place, &r, &why)) return why;
    return check_result(a, "unit-tests --names", &r, 0, {});
}

// tests/names/NAME.rig checked by `unit_tests` --names --dump (before the
// file when `dump_first`): its stdout, the names written in it, must be
// NAME.names, with \n line endings on Windows too, its stderr empty, and its
// exit 0.
static String names_dump_test(Arena *a, String unit_tests, const Program_Dir *place, String name, bool dump_first) {
    String expected = {};
    Process_Result r = {};
    String why = {};
    if (!os_read_file(a, program_file(a, place, name, ".names"), &expected)) return str("no .names file");
    if (!run_names(a, unit_tests, program_file(a, place, name, ".rig"), true, place, &r, &why, dump_first)) {
        return why;
    }
    if (r.exit_code != 0) {
        return with_stderr(a,
                           string_printf(a, "unit-tests --names exited with " STR_FMT ", expected 0",
                                         STR_ARG(exit_code_text(a, r.exit_code))),
                           r.err);
    }
    if (r.err.count) return string_printf(a, "unit-tests --names wrote to stderr: \"" STR_FMT "\"", STR_ARG(r.err));
    for (s64 i = 0; i < r.out.count; i++) {
        if (r.out.data[i] == '\r') return str("the dump has \\r\\n line endings");
    }
    if (!string_eq(r.out, expected)) return first_difference(a, "the names", expected, r.out);
    return {};
}

// Each program tests/names/NAME.rig (not those of its subdirectories, which
// the programs load and import) checked by names_dump_test, reported as
// names tests/names/NAME; and modules.rig with --dump before the file
// (--names takes them in any order), reported as names tests/names/modules
// (--dump first).
static void add_names_dump_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Program_Dir *place = arena_new<Program_Dir>(a);
    *place = program_dir(a, str("tests/names"), str(".build/tests"), str("tests/names"));
    Array<String> names = {};
    if (!os_list_directory(a, place->dir, &names)) {
        add_failure(list, str("names tests/names"), "names",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    // Each job's data is its Directory_Test (no test of its own: always
    // names_dump_test), and its number whether --dump comes first.
    auto dump = [](Job *job, Arena *a) {
        const Directory_Test *t = (const Directory_Test *)job->data;
        job_report(job, names_dump_test(a, t->program, t->place, t->name, job->number != 0));
    };
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".rig")) continue;
        String name = string_slice(names[i], 0, names[i].count - 4);
        add_test(list, string_printf(a, "names tests/names/" STR_FMT, STR_ARG(name)), "names", dump,
                 directory_test(runner_unit_tests, place, nullptr, name), 0);
    }
    array_free(&names);
    add_test(list, "names tests/names/modules (--dump first)", "names", dump,
             directory_test(runner_unit_tests, place, nullptr, str("modules")), 1);
}

// bin/unit-tests --names's command line, right and wrong: each case's
// words after --names, and what it must do, its stderr whole, its stdout
// empty, nothing indexed (the stderr's @NO_SUCH_FILE@ replaced,
// no_such_file_message).
struct Names_Line_Case {
    const char *what;
    const char *args[3];  // up to the first nullptr
    s32 exit_code;
    const char *err;
};

#define NAMES_USAGE "usage: unit-tests --names FILE.rig [--dump]\n"

// A malformed line (exit 2, the usage), then a file it can't check: as rig
// check says it (exit 1).
static const Names_Line_Case NAMES_LINE_CASES[] = {
    {"no file", {nullptr}, 2, NAMES_USAGE},
    {"--dump with no file", {"--dump", nullptr}, 2, NAMES_USAGE},
    {"two files", {"tests/names/links.rig", "tests/names/links.rig", nullptr}, 2, NAMES_USAGE},
    {"--dump twice", {"tests/names/links.rig", "--dump", "--dump"}, 2, NAMES_USAGE},
    {"an unknown option", {"tests/names/links.rig", "--verbose", nullptr}, 2, NAMES_USAGE},
    {"a file that isn't there",
     {"tests/names/no_such.rig", "--dump", nullptr},
     1,
     "rig: error: cannot read 'tests/names/no_such.rig': @NO_SUCH_FILE@\n"},
    {"a file not named .rig",
     {"tests/names/links.names", "--dump", nullptr},
     1,
     "rig: error: 'tests/names/links.names' isn't a .rig file\n"},
};

// One case of NAMES_LINE_CASES, reported as `names: CASE`.
static String names_line_test(Arena *a, String unit_tests, const Names_Line_Case *c) {
    Array<String> argv = {};
    array_add(&argv, unit_tests);
    array_add(&argv, str("--names"));
    for (s64 i = 0; i < 3 && c->args[i]; i++) array_add(&argv, str(c->args[i]));
    Process_Result r = {};
    String why = {};
    bool started = run(a, argv, {}, &r, &why);
    array_free(&argv);
    if (!started) return why;
    String err = replace_all(a, str(c->err), "@NO_SUCH_FILE@", no_such_file_message(a));
    return check_result(a, "unit-tests --names", &r, c->exit_code, err);
}

// rig check, run in CHECK_DIR, where add_check_tests removed any .build,
// leaves none: it never gets as far as writing an object. The --stdin
// checks of check_stdin_without_a_file_test and the --stdin-for ones of
// check_stdin_for_the_main_file_test under NOWHERE ran there before this
// one, so this covers them too.
static String check_writes_nothing_test(Arena *a, String rig) {
    String dir = str(CHECK_DIR);
    String program = string_printf(a, STR_FMT "/hello%s", STR_ARG(dir), EXE);
    remove(string_cstr(a, program));
    Process_Result r = {};
    String why = {};
    if (!run_check(a, rig, str("../../../tests/run/hello.rig"), false, {}, dir, &r, &why)) return why;
    why = check_result(a, "rig check", &r, 0, {});
    if (why.count) return why;
    String nested_build = string_printf(a, STR_FMT "/.build", STR_ARG(dir));
    if (os_file_exists(nested_build)) return string_printf(a, "rig check made " STR_FMT, STR_ARG(nested_build));
    if (os_file_exists(program)) return string_printf(a, "rig check wrote " STR_FMT, STR_ARG(program));
    return {};
}

// The name check_stdin_without_a_file_test checks a text under, in
// CHECK_DIR, where no such file is; a broken text, and what rig check says
// of it under that name. check_stdin_for_the_main_file_test checks them
// too.
static const char *NOWHERE = "tests/no-such-directory/typed.rig";
static const char *NOWHERE_BROKEN = "main :: () { putz(\"hi\"); }\n";
static const char *NOWHERE_BROKEN_ERR = "tests/no-such-directory/typed.rig:1:14: error: unknown identifier 'putz'\n"
                                        "    main :: () { putz(\"hi\"); }\n"
                                        "                 ^\n";

// --stdin with a name that isn't a file, in CHECK_DIR: the source is what
// came in, and the diagnostics name the file as given.
static String check_stdin_without_a_file_test(Arena *a, String rig) {
    String dir = str(CHECK_DIR);
    String file = str(NOWHERE);
    String there = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(file));
    if (os_file_exists(there)) return string_printf(a, STR_FMT " exists", STR_ARG(there));
    Process_Result r = {};
    String why = {};
    String hello = str("puts :: (s: *u8) -> s32 #foreign libc;\nmain :: () { puts(\"hi\"); }\n");
    if (!run_check(a, rig, file, true, hello, dir, &r, &why)) return why;
    why = check_result(a, "rig check --stdin", &r, 0, {});
    if (why.count) return why;

    if (!run_check(a, rig, file, true, str(NOWHERE_BROKEN), dir, &r, &why)) return why;
    return check_result(a, "rig check --stdin", &r, 1, str(NOWHERE_BROKEN_ERR));
}

// The text check_stdin_of_another_text_test checks under the name of
// tests/run/load_files.rig, and what rig check says of it there.
// check_stdin_for_the_main_file_test checks them too.
static const char *LOAD_FILES_TYPED = "#load \"load/print.rig\";\n"
                                      "newline :: () { putchar(10); }\n"
                                      "main :: () { print_line(7); putz(\"hi\"); }\n";
static const char *LOAD_FILES_TYPED_ERR = "tests/run/load_files.rig:3:29: error: unknown identifier 'putz'\n"
                                          "    main :: () { print_line(7); putz(\"hi\"); }\n"
                                          "                                ^\n";

// --stdin under the name of a file that is there, from the repository's
// root, with a text of its own: what an editor sends when the file on
// screen has changed since it was saved. The text is stdin's, not the
// file's: it declares newline, which load/print.rig uses, and calls putz,
// the one error, where tests/run/load_files.rig checks clean. Its #load is
// found from the name's directory, tests/run, and print.rig's #load of
// ../load_files.rig, the name, loads nothing: that's the main file, whose
// text is this one. Like every check, it writes nothing (check_wrote).
static String check_stdin_of_another_text_test(Arena *a, String rig) {
    String file = str("tests/run/load_files.rig");
    if (!os_file_exists(file)) return str("tests/run/load_files.rig isn't there");
    // rig build put an object here earlier (tests/run/load_files.rig); rig
    // check mustn't make one.
    remove(string_cstr(a, string_printf(a, ".build/load_files%s", OBJ)));
    Process_Result r = {};
    String why = {};
    if (!run_check(a, rig, file, true, str(LOAD_FILES_TYPED), {}, &r, &why)) return why;
    why = check_result(a, "rig check --stdin", &r, 1, str(LOAD_FILES_TYPED_ERR));
    if (why.count) return why;
    String wrote = check_wrote(a, str("load_files"));
    if (wrote.count) return string_printf(a, "rig check --stdin wrote " STR_FMT, STR_ARG(wrote));
    return {};
}

// --stdin-for a file the program loads, from the repository's root: what an
// editor sends for a loaded file on screen, checked as part of the program
// that loads it, here tests/run/load_runtime_error.rig, whose
// #load "load/divide.rig" is tests/run/load/divide.rig. With the file's own
// text the program checks clean; with b, divide's parameter, typed as c,
// the error is in that text, named as the #load names the file. It is
// however the command line spells the file, since the loader knows a file
// by its identity (load.h), not by its path's text. Like every check, it
// writes nothing (check_wrote).
static String check_stdin_for_a_loaded_file_test(Arena *a, String rig) {
    String main = str("tests/run/load_runtime_error.rig");
    String file = str("tests/run/load/divide.rig");
    String source = {};
    if (!os_read_file(a, file, &source)) return string_printf(a, "can't read " STR_FMT, STR_ARG(file));
    // rig build put an object here earlier; rig check mustn't make one.
    remove(string_cstr(a, string_printf(a, ".build/load_runtime_error%s", OBJ)));
    Process_Result r = {};
    String why = {};
    if (!run_check_for(a, rig, main, file, source, {}, &r, &why)) return why;
    why = check_result(a, "rig check --stdin-for", &r, 0, {});
    if (why.count) return why;
    String wrote = check_wrote(a, str("load_runtime_error"));
    if (wrote.count) return string_printf(a, "rig check --stdin-for wrote " STR_FMT, STR_ARG(wrote));

    String typed = replace_all(a, source, "a / b", str("a / c"));
    if (string_eq(typed, source)) return string_printf(a, STR_FMT " has no \"a / b\"", STR_ARG(file));
    String err = str("tests/run/load/divide.rig:3:16: error: unknown identifier 'c'\n"
                     "        return a / c;\n"
                     "                   ^\n");
    const char *spellings[] = {
        "tests/run/load/divide.rig",
        "tests/run/./load/divide.rig",
        "tests/run/load/../load/divide.rig",
#ifdef _WIN32
        "tests\\run\\LOAD\\Divide.rig",
#endif
    };
    for (const char *spelling : spellings) {
        if (!run_check_for(a, rig, main, str(spelling), typed, {}, &r, &why)) return why;
        why = check_result(a, string_cstr(a, string_printf(a, "rig check --stdin-for %s", spelling)), &r, 1, err);
        if (why.count) return why;
    }
    return {};
}

// --stdin-for a file the program loads that isn't there,
// tests/errors/load_missing.rig's load/nope.rig: the text stands for it,
// so it isn't reported as unread, and the names it declares are known.
// What's left of the .err is the errors no file could fix: those after its
// first, the cannot read's three lines.
static String check_stdin_for_a_missing_file_test(Arena *a, String rig) {
    String file = str("tests/errors/load/nope.rig");
    if (os_file_exists(file)) return string_printf(a, STR_FMT " exists", STR_ARG(file));
    String expected = {};
    if (!read_expected_errors(a, &ERROR_PROGRAMS, str("load_missing"), &expected)) {
        return str("no tests/errors/load_missing.err");
    }
    s64 start = 0;
    for (int lines = 0; lines < 3 && start < expected.count; start++) {
        if (expected.data[start] == '\n') lines++;
    }
    expected = string_slice(expected, start, expected.count - start);
    if (!starts_with(expected, "tests/errors/load_missing.rig:13:14: ")) {
        return str("tests/errors/load_missing.err's second error isn't at 13:14");
    }
    String text = str("Vec2 :: struct { x: int; y: int; }\n"
                      "make :: () -> Vec2 { v : Vec2; return v; }\n"
                      "show :: (v: Vec2, by: int) {}\n"
                      "scale :: 2;\n"
                      "count : int;\n");
    Process_Result r = {};
    String why = {};
    if (!run_check_for(a, rig, str("tests/errors/load_missing.rig"), file, text, {}, &r, &why)) return why;
    return check_result(a, "rig check --stdin-for", &r, 1, expected);
}

// --stdin-for the main file itself is --stdin: the text is the main
// file's. Its #loads are found from its name's directory, as with --stdin,
// and it needn't exist: in CHECK_DIR, NOWHERE isn't there, and it is
// checked, not reported as unread, however --stdin-for spells it (rig
// knows it is the main file by the loader's rules, load_same_file, before
// reading anything), with the diagnostics naming it as the main file's
// name does. The texts and what's said of them are
// check_stdin_of_another_text_test's and check_stdin_without_a_file_test's.
// Like every check, it writes nothing (check_wrote, and
// check_writes_nothing_test in CHECK_DIR).
static String check_stdin_for_the_main_file_test(Arena *a, String rig) {
    Process_Result r = {};
    String why = {};
    String main = str("tests/run/load_files.rig");
    // rig build put an object here earlier; rig check mustn't make one.
    remove(string_cstr(a, string_printf(a, ".build/load_files%s", OBJ)));
    if (!run_check_for(a, rig, main, str("tests/run/./load_files.rig"), str(LOAD_FILES_TYPED), {}, &r, &why)) {
        return why;
    }
    why = check_result(a, "rig check --stdin-for", &r, 1, str(LOAD_FILES_TYPED_ERR));
    if (why.count) return why;
    String wrote = check_wrote(a, str("load_files"));
    if (wrote.count) return string_printf(a, "rig check --stdin-for wrote " STR_FMT, STR_ARG(wrote));

    String dir = str(CHECK_DIR);
    String there = string_printf(a, STR_FMT "/%s", STR_ARG(dir), NOWHERE);
    if (os_file_exists(there)) return string_printf(a, STR_FMT " exists", STR_ARG(there));
    const char *spellings[] = {
        "tests/no-such-directory/typed.rig",
        "tests/no-such-directory/./typed.rig",
#ifdef _WIN32
        "tests\\no-such-directory\\TYPED.rig",
#endif
    };
    for (const char *spelling : spellings) {
        if (!run_check_for(a, rig, str(NOWHERE), str(spelling), str(NOWHERE_BROKEN), dir, &r, &why)) return why;
        why = check_result(a, string_cstr(a, string_printf(a, "rig check --stdin-for %s", spelling)), &r, 1,
                           str(NOWHERE_BROKEN_ERR));
        if (why.count) return why;
    }
    return {};
}

// --stdin-for a file the program never loads: rig says so, and that alone,
// exit 1. The program here, tests/errors/load_missing.rig, has errors of
// its own, the loader's cannot read among them, but they are about a
// program the file isn't part of, so none is printed, and it isn't checked.
static String check_stdin_for_a_file_not_loaded_test(Arena *a, String rig) {
    String main = str("tests/errors/load_missing.rig");
    String file = str("tests/run/load/divide.rig");
    String source = {};
    if (!os_read_file(a, file, &source)) return string_printf(a, "can't read " STR_FMT, STR_ARG(file));
    Process_Result r = {};
    String why = {};
    if (!run_check_for(a, rig, main, file, source, {}, &r, &why)) return why;
    return check_result(a, "rig check --stdin-for", &r, 1,
                        str("rig: error: 'tests/errors/load_missing.rig' doesn't load 'tests/run/load/divide.rig'\n"));
}

// --stdin-for a file the program loads only in an #if branch not taken on
// this system (spec 4.9): tests/run/if_load.rig loads load/if_windows.rig
// on Windows, load/if_linux.rig on Linux and load/if_macos.rig on macOS.
// Another system's file, with
// its own text, isn't part of the program here: rig says so, and that
// alone, exit 1, as for a file the program doesn't load, and the editor
// shows nothing for it. This system's file is checked as any loaded file.
// CHECK_CASES has the file loaded on no system, the same on each.
static String check_stdin_for_a_branch_not_taken_test(Arena *a, String rig) {
    String main = str("tests/run/if_load.rig");
#ifdef _WIN32
    String other = str("tests/run/load/if_linux.rig"), own = str("tests/run/load/if_windows.rig");
#elif defined(__APPLE__)
    String other = str("tests/run/load/if_linux.rig"), own = str("tests/run/load/if_macos.rig");
#else
    String other = str("tests/run/load/if_windows.rig"), own = str("tests/run/load/if_linux.rig");
#endif
    // rig build put an object here earlier; rig check mustn't make one.
    remove(string_cstr(a, string_printf(a, ".build/if_load%s", OBJ)));
    String source = {};
    if (!os_read_file(a, other, &source)) return string_printf(a, "can't read " STR_FMT, STR_ARG(other));
    Process_Result r = {};
    String why = {};
    if (!run_check_for(a, rig, main, other, source, {}, &r, &why)) return why;
    String err = string_printf(a, "rig: error: '" STR_FMT "' loads '" STR_FMT "' only in an #if branch not taken\n",
                               STR_ARG(main), STR_ARG(other));
    why = check_result(a, "rig check --stdin-for the other system's file", &r, 1, err);
    if (why.count) return why;

    if (!os_read_file(a, own, &source)) return string_printf(a, "can't read " STR_FMT, STR_ARG(own));
    if (!run_check_for(a, rig, main, own, source, {}, &r, &why)) return why;
    why = check_result(a, "rig check --stdin-for this system's file", &r, 0, {});
    if (why.count) return why;
    String wrote = check_wrote(a, str("if_load"));
    if (wrote.count) return string_printf(a, "rig check --stdin-for wrote " STR_FMT, STR_ARG(wrote));
    return {};
}

// --stdin-for with a main file that isn't there, and a standard input that
// stays open with nothing written to it, as an editor's whose write stalls:
// rig reads the main file first, so it says it cannot read it without
// waiting for standard input. Reading standard input first, it would wait
// until it's killed.
static String check_stdin_for_reads_the_main_file_first_test(Arena *a, String rig) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("check"));
    array_add(&argv, str("tests/missing.rig"));
    array_add(&argv, str("--stdin-for"));
    array_add(&argv, str("tests/run/load/divide.rig"));
    Process_Result r = {};
    bool started = os_run_with_stdin_open(a, argv, {}, TIMEOUT, &r);
    array_free(&argv);
    if (!started) {
        return string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(rig), STR_ARG(os_error_message(a)));
    }
    if (r.timed_out) return str("rig check --stdin-for waited for standard input before reading the main file");
    String err = normalise_newlines(a, r.err);
    if (r.exit_code != 1) {
        String exited = string_printf(a, "rig check --stdin-for exited with " STR_FMT ", expected 1",
                                      STR_ARG(exit_code_text(a, r.exit_code)));
        return with_stderr(a, exited, err);
    }
    if (r.out.count) return string_printf(a, "rig check --stdin-for wrote to stdout: \"" STR_FMT "\"", STR_ARG(r.out));
    const char *expected = "rig: error: cannot read 'tests/missing.rig': ";
    if (!starts_with(err, expected)) {
        return string_printf(a, "stderr: expected \"%s...\", got \"" STR_FMT "\"", expected, STR_ARG(err));
    }
    return {};
}

// rig check tests/run/hello.rig --stdin-for modules/Preload/module.rig: the
// editor's text for Preload, which every program reaches (spec 2.14), so
// editing Preload itself is checked within any program. Its own text checks
// clean; a text with a syntax error is told at Preload's line, named by its
// absolute path as any module's file is (@MODULES@ here).
static String check_stdin_for_preload_test(Arena *a, String rig) {
    String main = str("tests/run/hello.rig");
    String preload = str("modules/Preload/module.rig");
    String text = {};
    if (!os_read_file(a, preload, &text)) {
        return string_printf(a, "couldn't read " STR_FMT ": " STR_FMT, STR_ARG(preload), STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!run_check_for(a, rig, main, preload, text, {}, &r, &why)) return why;
    why = check_result(a, "rig check --stdin-for Preload's own text", &r, 0, {});
    if (why.count) return why;

    if (!run_check_for(a, rig, main, preload, str("N :: ;\n"), {}, &r, &why)) return why;
    r.err = with_module_placeholders(a, r.err, rig_modules, rig_bin_modules, RUN_PROGRAMS.project);
    return check_result(a, "rig check --stdin-for Preload with an error", &r, 1,
                        str("@MODULES@/Preload/module.rig:1:6: error: expected an expression, found ';'\n"
                            "    N :: ;\n"
                            "         ^\n"));
}

// rig check's command line, right and wrong, as COMMAND_CASES rig build's,
// and some of rig build's too: the rule the two share, that the source
// file's name ends in .rig, tested here for both; and rig build's refusal
// of rig check's --stdin-for, wherever it stands, which is about rig
// check's option.
static const Command_Case CHECK_CASES[] = {
    {"rig check with no file",
     {"check"},
     2,
     "usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... "
     "[--dynamic NAME]...\n"
     "       rig test FILE.rig|DIR [FILTER] [--no-bounds-checks] [--optimize] [--link FILE]... "
     "[--dynamic NAME]...\n"
     "       rig check FILE.rig [--stdin | --stdin-for FILE.rig]\n"},
    {"rig check with two files", {"check", "tests/run/hello.rig", "tests/run/hello.rig"}, 2, "usage: "},
    {"rig check with -o", {"check", "tests/run/hello.rig", "-o", ".build/tests/output.RIG"}, 2, "usage: "},
    // Each --link case notices what the others miss: were --link skipped
    // with the word after it, as rig build takes its name, the first would
    // check hello.rig and exit 0; were it skipped alone, the second would;
    // were it taken for the file, the third would say '--link' isn't a .rig
    // file and exit 1 (in the other two, a word beside it is a second file:
    // the usage either way).
    {"rig check with --link", {"check", "tests/run/hello.rig", "--link", "a.o"}, 2, "usage: "},
    {"rig check with --link before the file", {"check", "--link", "tests/run/hello.rig"}, 2, "usage: "},
    {"rig check with only --link", {"check", "--link"}, 2, "usage: "},
    // --dynamic likewise: check links nothing.
    {"rig check with --dynamic", {"check", "tests/run/hello.rig", "--dynamic", "a"}, 2, "usage: "},
    {"rig check with --dynamic before the file", {"check", "--dynamic", "tests/run/hello.rig"}, 2, "usage: "},
    // Each --quiet case notices what the other misses: were --quiet skipped,
    // the first would check hello.rig and exit 0; were it taken for the
    // file, the second would say '--quiet' isn't a .rig file and exit 1.
    {"rig check with --quiet", {"check", "tests/run/hello.rig", "--quiet"}, 2, "usage: "},
    {"rig check with only --quiet", {"check", "--quiet"}, 2, "usage: "},
    {"rig check with --stdin twice", {"check", "--stdin", "tests/run/hello.rig", "--stdin"}, 2, "usage: "},
    {"rig check of a file not ending in .rig",
     {"check", "tests/run/hello.out"},
     1,
     "rig: error: 'tests/run/hello.out' isn't a .rig file\n"},
    {"rig check --stdin with a name not ending in .rig",
     {"check", "--stdin", "typed.txt"},
     1,
     "rig: error: 'typed.txt' isn't a .rig file\n"},
    {"rig build of a file not ending in .rig",
     {"build", "tests/run/hello.out"},
     1,
     "rig: error: 'tests/run/hello.out' isn't a .rig file\n"},
    {"rig build of a file not ending in .rig, with -o",
     {"build", "tests/run/hello.out", "-o", ".build/tests/output.RIG"},
     1,
     "rig: error: 'tests/run/hello.out' isn't a .rig file\n"},
    {"rig check of a file that isn't there",
     {"check", "tests/missing.rig"},
     1,
     "rig: error: cannot read 'tests/missing.rig': "},
    {"--stdin-for with no name", {"check", "tests/run/load_runtime_error.rig", "--stdin-for"}, 2, "usage: "},
    {"--stdin-for without a main file", {"check", "--stdin-for", "tests/run/load/divide.rig"}, 2, "usage: "},
    {"--stdin-for with an empty name",
     {"check", "tests/run/load_runtime_error.rig", "--stdin-for", ""},
     2,
     "usage: "},
    {"--stdin-for twice",
     {"check", "tests/run/load_runtime_error.rig", "--stdin-for", "tests/run/load/divide.rig", "--stdin-for",
      "tests/run/load/divide.rig"},
     2,
     "usage: "},
    {"--stdin-for with --stdin",
     {"check", "tests/run/load_runtime_error.rig", "--stdin", "--stdin-for", "tests/run/load/divide.rig"},
     2,
     "usage: "},
    {"--stdin with --stdin-for",
     {"check", "tests/run/load_runtime_error.rig", "--stdin-for", "tests/run/load/divide.rig", "--stdin"},
     2,
     "usage: "},
    {"--stdin-for of a name not ending in .rig",
     {"check", "tests/run/load_runtime_error.rig", "--stdin-for", "tests/run/hello.out"},
     1,
     "rig: error: 'tests/run/hello.out' isn't a .rig file\n"},
    // rig reads standard input only once the main file is read, so that an
    // editor's text isn't waited for in vain; this doesn't show that order:
    // stdin is empty here, and rig reading it first would say the same.
    // check_stdin_for_reads_the_main_file_first_test shows it.
    {"--stdin-for with a main file that isn't there",
     {"check", "tests/missing.rig", "--stdin-for", "tests/run/load/divide.rig"},
     1,
     "rig: error: cannot read 'tests/missing.rig': "},
    {"--stdin-for of a file the program doesn't load",
     {"check", "tests/run/hello.rig", "--stdin-for", "tests/run/load/divide.rig"},
     1,
     "rig: error: 'tests/run/hello.rig' doesn't load 'tests/run/load/divide.rig'\n"},
    {"--stdin-for of a file loaded only in a branch taken on no system",
     {"check", "tests/run/if_load.rig", "--stdin-for", "tests/run/load/no_such_file.rig"},
     1,
     "rig: error: 'tests/run/if_load.rig' loads 'tests/run/load/no_such_file.rig' only in an #if branch not taken\n"},
    // A branch of a chain whose condition failed isn't "not taken": the
    // program is checked as any program with errors, and the condition's
    // error, in another file than the --stdin-for one, is said (spec 4.9).
    // load/if_failed.rig needn't exist, as no --stdin-for file need.
    {"--stdin-for of a file loaded only in a failed #if's branch: the program is checked",
     {"check", "tests/errors/if_failed_condition.rig", "--stdin-for", "tests/errors/load/if_failed.rig"},
     1,
     "tests/errors/if_failed_condition.rig:1:5: error: the condition of '#if' must be a bool, not 'int'\n"},
    // And it isn't "not taken" when a branch not taken names the file too:
    // the failed #if may still make it the program's, so its error wins.
    {"--stdin-for of a file loaded in a failed #if's branch and one not taken: the program is checked",
     {"check", "tests/errors/if_failed_and_not_taken.rig", "--stdin-for", "tests/errors/load/if_failed.rig"},
     1,
     "tests/errors/if_failed_and_not_taken.rig:4:5: error: the condition of '#if' must be a bool, not 'int'\n"},
    {"--stdin-for before the main file",
     {"check", "--stdin-for", "tests/run/load/divide.rig", "tests/run/hello.rig"},
     1,
     "rig: error: 'tests/run/hello.rig' doesn't load 'tests/run/load/divide.rig'\n"},
    {"--stdin-for --stdin names a file --stdin",
     {"check", "tests/run/hello.rig", "--stdin-for", "--stdin"},
     1,
     "rig: error: '--stdin' isn't a .rig file\n"},
    {"--stdin-for: the main file's name is judged first",
     {"check", "tests/run/hello.out", "--stdin-for", "tests/run/x.txt"},
     1,
     "rig: error: 'tests/run/hello.out' isn't a .rig file\n"},
    // Judged before anything is read: rig would otherwise say first that it
    // cannot read the main file.
    {"--stdin-for of a name not ending in .rig, with a main file that isn't there",
     {"check", "tests/missing.rig", "--stdin-for", "tests/run/x.txt"},
     1,
     "rig: error: 'tests/run/x.txt' isn't a .rig file\n"},
    {"rig build with --stdin-for",
     {"build", "tests/run/load_runtime_error.rig", "--stdin-for", "tests/run/load/divide.rig"},
     2,
     "usage: "},
    {"rig build --stdin-for alone", {"build", "--stdin-for"}, 2, "usage: "},
    {"rig build with -o --stdin-for", {"build", "tests/run/hello.rig", "-o", "--stdin-for"}, 2, "usage: "},
};

// Each untrusted rig lsp-check job, from `untrusted` to the list's end,
// "rig lsp-check untrusted DIR/NAME", needs the trusted one of the same
// program, "rig lsp-check DIR/NAME", among the jobs from `trusted` to
// `untrusted`: lsp_index_untrusted_test compares with what that one keeps in
// lsp_index_trusted, as when one ran after the other. One whose trusted job
// isn't there (its directory couldn't be listed the first time) needs none:
// its test checks trusted itself.
static void need_trusted_checks(Job_List *list, s64 trusted, s64 untrusted) {
    const char *trusted_how = "rig lsp-check ";
    const char *untrusted_how = "rig lsp-check untrusted ";
    // The trusted jobs by DIR/NAME, their names less trusted_how.
    Table<s64> by_program = {};
    for (s64 t = trusted; t < untrusted; t++) {
        String name = list->jobs[t].name;
        if (!starts_with(name, trusted_how)) continue;
        s64 how = (s64)strlen(trusted_how);
        table_put(&by_program, string_slice(name, how, name.count - how), t);
    }
    for (s64 j = untrusted; j < list->jobs.count; j++) {
        String name = list->jobs[j].name;
        if (!starts_with(name, untrusted_how)) continue;
        s64 how = (s64)strlen(untrusted_how);
        s64 *t = table_get(&by_program, string_slice(name, how, name.count - how));
        if (t) job_need(list, j, *t);
    }
    table_free(&by_program);
}

// Every rig check test, in this order. The last run's CHECK_DIR/.build goes
// before any test runs. The sweeps run in the pool, each untrusted
// lsp-check after its program's trusted one (need_trusted_checks); the rest
// alone.
static void add_check_tests(Job_List *list) {
    Arena *a = &runner_arena;
    String rig = runner_rig;
    os_make_directory(str(CHECK_DIR));
    if (!remove_nested_build(a, str(CHECK_DIR))) {
        add_failure(list, str("rig check"), "rig check",
                    str("couldn't remove the last run's .build/tests/check/.build"));
        return;
    }
    add_directory(list, rig, "rig check ", &RUN_PROGRAMS, check_run_test, "rig check", DIRECTORY_CHECKS);
    add_directory(list, rig, "rig check ", &ERROR_PROGRAMS, check_error_test, "rig check", DIRECTORY_CHECKS);
    s64 trusted = list->jobs.count;
    add_directory(list, rig, "rig lsp-check ", &RUN_PROGRAMS, lsp_index_run_test, "rig lsp-check", DIRECTORY_CHECKS);
    add_directory(list, rig, "rig lsp-check ", &ERROR_PROGRAMS, lsp_index_error_test, "rig lsp-check",
                  DIRECTORY_CHECKS);
    s64 untrusted = list->jobs.count;
    add_directory(list, rig, "rig lsp-check untrusted ", &RUN_PROGRAMS, lsp_index_untrusted_test, "rig lsp-check",
                  DIRECTORY_CHECKS);
    add_directory(list, rig, "rig lsp-check untrusted ", &ERROR_PROGRAMS, lsp_index_untrusted_test, "rig lsp-check",
                  DIRECTORY_CHECKS);
    need_trusted_checks(list, trusted, untrusted);
    add_test(list, "rig check --stdin of another text than the file's", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_of_another_text_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin of a file that isn't there", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_without_a_file_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for a loaded file", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_a_loaded_file_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for a file that isn't there", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_a_missing_file_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for the main file", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_the_main_file_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for a file the program doesn't load", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_a_file_not_loaded_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for a file only a branch not taken loads", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_a_branch_not_taken_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for reads the main file first", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_reads_the_main_file_first_test(a, runner_rig));
    });
    add_test(list, "rig check --stdin-for Preload's module.rig", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_stdin_for_preload_test(a, runner_rig));
    });
    add_test(list, "rig check writes nothing, not even .build", "rig check", [](Job *job, Arena *a) {
        job_report(job, check_writes_nothing_test(a, runner_rig));
    });
    for (const Command_Case &c : CHECK_CASES) {
        add_test(list, string_printf(a, "rig: %s", c.what), "rig check", [](Job *job, Arena *a) {
            job_report(job, command_test(a, runner_rig, (const Command_Case *)job->data));
        }, &c);
    }
}

// --- Projects ----------------------------------------------------------------
//
// tests/projects/NAME is a project (spec 10.1): a directory with a rig.lock,
// its own module and modules/, as a program's own directory has them. Its
// NAME/tests/*.rig are programs as tests/run's are, built (to
// .build/tests/projects/NAME), interpreted and checked; its
// NAME/errors/*.rig programs with errors, as tests/errors' are, built and
// checked. @PROJECT@ in their expectations stands for NAME's absolute path.

// Runs `RIG WORDS...` (up to the first nullptr) in `dir`, within `seconds`
// (run_within). False with *why when it couldn't be run.
static bool run_rig_within(Arena *a, String rig, String dir, s32 seconds, Process_Result *result, String *why,
                           const char *w1, const char *w2, const char *w3, const char *w4) {
    Array<String> argv = {};
    array_add(&argv, rig);
    const char *words[] = {w1, w2, w3, w4};
    for (const char *w : words) {
        if (!w) break;
        array_add(&argv, str(w));
    }
    bool started = run_within(a, argv, dir, seconds, result, why);
    array_free(&argv);
    return started;
}

// run_rig_within, in TIMEOUT seconds, as every case but a network one.
static bool run_rig_in(Arena *a, String rig, String dir, Process_Result *result, String *why, const char *w1,
                       const char *w2 = nullptr, const char *w3 = nullptr, const char *w4 = nullptr) {
    return run_rig_within(a, rig, dir, TIMEOUT, result, why, w1, w2, w3, w4);
}

// run_rig_within for a network case, in NETWORK_TIMEOUT seconds.
static bool run_rig_online(Arena *a, String rig, String dir, Process_Result *result, String *why, const char *w1,
                           const char *w2 = nullptr) {
    return run_rig_within(a, rig, dir, NETWORK_TIMEOUT, result, why, w1, w2, nullptr, nullptr);
}

// {} when `r` exited with `exit_code`, printed `out` and wrote `err` to
// stderr, exactly; otherwise how it didn't, `what` naming the command. A
// wrong exit code is said with all the program wrote, stdout included,
// where a test program says why it stopped.
static String expect_result(Arena *a, const char *what, const Process_Result *r, s32 exit_code, String out,
                            String err) {
    if (r->exit_code != exit_code) {
        String why = with_stderr(a,
                                 string_printf(a, "%s exited with " STR_FMT ", expected %d", what,
                                               STR_ARG(exit_code_text(a, r->exit_code)), exit_code),
                                 r->err);
        if (!r->out.count) return why;
        return string_printf(a, STR_FMT "; its stdout:\n" STR_FMT, STR_ARG(why), STR_ARG(r->out));
    }
    if (!string_eq(r->err, err)) {
        return first_difference(a, string_cstr(a, string_printf(a, "%s's stderr", what)), err, r->err);
    }
    if (!string_eq(r->out, out)) {
        return first_difference(a, string_cstr(a, string_printf(a, "%s's stdout", what)), out, r->out);
    }
    return {};
}

// expect_result's own check: a wrong exit code's message holds what the
// program wrote to each stream, and names neither when it wrote nothing.
static String expect_result_test(Arena *a) {
    Process_Result ran = {};
    ran.exit_code = 1;
    String why = expect_result(a, "it", &ran, 0, {}, {});
    if (!string_eq(why, str("it exited with 1, expected 0"))) {
        return string_printf(a, "a silent program's message is \"" STR_FMT "\"", STR_ARG(why));
    }
    ran.out = str("said\n");
    ran.err = str("warned\n");
    why = expect_result(a, "it", &ran, 0, {}, {});
    if (!string_eq(why, str("it exited with 1, expected 0; its stderr:\nwarned\n; its stdout:\nsaid\n"))) {
        return string_printf(a, "a talking program's message is \"" STR_FMT "\"", STR_ARG(why));
    }
    return {};
}

// `RIG fetch` in the project `project` (tests/projects/NAME), which has a
// fetch.out: it must exit 0, say nothing on stderr, and print fetch.out,
// the libraries it fetched into the runner's cache. {} when it did,
// otherwise why not.
static String project_fetch_test(Arena *a, String rig, String project) {
    String expected = {};
    os_read_file(a, string_printf(a, STR_FMT "/fetch.out", STR_ARG(project)), &expected);
    Process_Result fetched = {};
    String why = {};
    if (!run_rig_in(a, rig, project, &fetched, &why, "fetch")) return why;
    return expect_result(a, "rig fetch", &fetched, 0, expected, {});
}

// Defined with the debugger tests, below: a debugger script's expectations
// read and checked, and a built program run under the host's debugger.
static String read_debugger_expectations(Arena *a, String path, String *expected);
static String run_under_debugger(Arena *a, String script, String program, String expected, String also,
                                 bool *skipped);

// Whether the program `name` of `place` (a project's tests/) has a
// debugger script, for any host's debugger: NAME.gdb, NAME.lldb or NAME.cdb.
static bool has_debugger_script(Arena *a, const Program_Dir *place, String name) {
    return os_file_exists(string_printf(a, STR_FMT "/" STR_FMT ".gdb", STR_ARG(place->dir), STR_ARG(name))) ||
           os_file_exists(string_printf(a, STR_FMT "/" STR_FMT ".lldb", STR_ARG(place->dir), STR_ARG(name))) ||
           os_file_exists(string_printf(a, STR_FMT "/" STR_FMT ".cdb", STR_ARG(place->dir), STR_ARG(name)));
}

// The project program `name` of `place` (a project's tests/), which has a
// debugger script (has_debugger_script), built by run_test, run under the
// host's debugger with the host's script, NAME.gdb, NAME.lldb or NAME.cdb, what it
// prints held to the script's .expect, as a tests/debug program's is
// (run_under_debugger). {} when it holds, otherwise why not; with *skipped
// set when the debugger can't be started and isn't required.
static String project_debug_test(Arena *a, const Program_Dir *place, String name, bool *skipped) {
    *skipped = false;
    String script = string_printf(a, STR_FMT "/" STR_FMT ".%s", STR_ARG(place->dir), STR_ARG(name), DEBUGGER);
    if (!os_file_exists(script)) {
        return string_printf(a, "no " STR_FMT ": a debugger test needs a script for each host's debugger",
                             STR_ARG(script));
    }
    String expected = {};
    String why = read_debugger_expectations(a, string_printf(a, STR_FMT ".expect", STR_ARG(script)), &expected);
    if (why.count) return why;
    String program = string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(place->out), STR_ARG(name), EXE);
    if (!os_file_exists(program)) return string_printf(a, "no " STR_FMT ": its build failed", STR_ARG(program));
    String here = os_current_directory(a);
    return run_under_debugger(a, path_absolute(a, here, script, HOST_IS_WINDOWS),
                              path_absolute(a, here, program, HOST_IS_WINDOWS), expected, {}, skipped);
}

// Every program of `place`, a project's tests/, that has a debugger script
// (project_debug_test), each reported as tests/projects/NAME/tests/P under
// gdb (or cdb), or skipped, and counted, without the debugger. In the pool,
// each holding object:P, as P's other jobs do, and needing P's compiled
// run, among the jobs from `built` on, which builds the program it runs.
// An errors/P of the same project, whose test removes that program first,
// holds object:P too, and comes after it in the list: when P's compiled
// run ends both are ready, and the scheduler starts the lower one first
// (jobs.h), so the debugger runs the program before it's removed.
static void add_project_debug_tests(Job_List *list, const Program_Dir *place, s64 built) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, place->dir, &names)) return;  // add_directory said so
    s64 end = list->jobs.count;
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".rig")) continue;
        String name = string_slice(names[i], 0, names[i].count - 4);
        if (!has_debugger_script(a, place, name)) continue;
        s64 job = add_test(
            list, string_printf(a, STR_FMT "/" STR_FMT " under %s", STR_ARG(place->dir), STR_ARG(name), DEBUGGER),
            "tests/projects",
            [](Job *job, Arena *a) {
                const Directory_Test *t = (const Directory_Test *)job->data;
                bool skip = false;
                String why = project_debug_test(a, t->place, t->name, &skip);
                if (skip) {
                    job_skip(job, string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(job->name), STR_ARG(why)));
                } else {
                    job_report(job, why);
                }
            },
            directory_test({}, place, nullptr, name));
        job_in_pool(list, job);
        job_hold(list, job, string_printf(a, "object:" STR_FMT, STR_ARG(name)));
        String compiled = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(place->dir), STR_ARG(name));
        for (s64 j = built; j < end; j++) {
            if (string_eq(list->jobs[j].name, compiled)) job_need(list, job, j);
        }
    }
    array_free(&names);
}

// Every project's programs, each reported as tests/projects/NAME/tests/P
// (or errors/P), and as "interpreted " and "rig check " that, and a
// program with a debugger script under the debugger
// (add_project_debug_tests). A project with a fetch.out is fetched first
// (project_fetch_test), reported as tests/projects/NAME: rig fetch; one
// without isn't, as its lock may name a tree no archive holds on purpose
// (modules_before_lock). A fetch needs the test archives' job, `archives`,
// and the project's programs need its fetch.
//
// All in the pool. A program's build and run, its interpreted run and its
// errors' build hold its keys as tests/run's and tests/errors' do
// (hold_program_keys); its rig check and its debugger run hold object:P, as
// the rig check sweeps and tests/debug do: rig builds it from the root,
// writing .build/P.obj there, P being the program's file name, which
// another project's program, or tests/run's, may have too. Each fetch also
// needs the fetch before it: rig fetch prints only what it fetched into the
// runner's cache, which every project shares, so a fetch.out leaves out what
// an earlier project's fetch put there (own_basic_and_library's greet,
// locked's). The last fetch is returned, -1 when there's none: once it's
// done, every tree the projects fetch is in the runner's cache.
static s64 add_project_tests(Job_List *list, s64 archives) {
    Arena *a = &runner_arena;
    String rig = runner_rig;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/projects"), &names)) {
        add_failure(list, str("tests/projects"), "tests/projects",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return -1;
    }
    os_make_directory(str(".build/tests/projects"));
    s64 last_fetch = -1;
    for (s64 i = 0; i < names.count; i++) {
        String project = string_printf(a, "tests/projects/" STR_FMT, STR_ARG(names[i]));
        String out = string_printf(a, ".build/tests/projects/" STR_FMT, STR_ARG(names[i]));
        os_make_directory(out);
        String tests = string_printf(a, STR_FMT "/tests", STR_ARG(project));
        String errors = string_printf(a, STR_FMT "/errors", STR_ARG(project));
        s64 fetch = -1;
        if (os_file_exists(string_printf(a, STR_FMT "/fetch.out", STR_ARG(project)))) {
            fetch = add_test(list, string_printf(a, STR_FMT ": rig fetch", STR_ARG(project)), "tests/projects",
                             [](Job *job, Arena *a) {
                                 job_report(job, project_fetch_test(a, runner_rig, *(const String *)job->data));
                             },
                             kept_string(project));
            job_in_pool(list, fetch);
            job_need(list, fetch, archives);
            if (last_fetch >= 0) job_need(list, fetch, last_fetch);
            last_fetch = fetch;
        }
        s64 first = list->jobs.count;
        if (os_file_exists(tests)) {
            Program_Dir *place = arena_new<Program_Dir>(a);
            *place = program_dir(a, tests, out, project);
            s64 built = list->jobs.count;
            add_directory(list, rig, "", place, run_test, "tests/projects", DIRECTORY_PROGRAMS);
            add_project_debug_tests(list, place, built);
            add_directory(list, runner_unit_tests, "interpreted ", place, interpreted_test, "tests/projects",
                          DIRECTORY_PROGRAMS);
            add_directory(list, rig, "rig check ", place, check_run_test, "tests/projects", DIRECTORY_CHECKS);
        }
        if (os_file_exists(errors)) {
            Program_Dir *place = arena_new<Program_Dir>(a);
            *place = program_dir(a, errors, out, project);
            add_directory(list, rig, "", place, error_test, "tests/projects", DIRECTORY_PROGRAMS);
            add_directory(list, rig, "rig check ", place, check_error_test, "tests/projects", DIRECTORY_CHECKS);
        }
        if (fetch >= 0) {
            for (s64 j = first; j < list->jobs.count; j++) job_need(list, j, fetch);
        }
    }
    array_free(&names);
    return last_fetch;
}

// --- C libraries: tests/libraries --------------------------------------------
//
// See the header. A case is a directory tests/libraries/NAME, copied to
// .build/tests/libraries/NAME, where its C libraries are built and its
// program checked, built and run (library_case_test).

// One line of a case's `libraries` file, PATH KIND SOURCE.c [soname=NAME]
// [stack-protector]: the library's PATH as its #library writes it, without
// its extension or lib prefix, relative to the case; KIND static, dynamic,
// both or implib; its C, relative to the case; its SONAME, for a Linux .so,
// if any; and whether its C is compiled with the stack protector.
struct Case_Library {
    String path;
    String kind;
    String source;
    String soname;
    bool stack_protector;
};

// The words of `line`, split at spaces and tabs (a \r too), in a new
// array, the caller's to free.
static Array<String> line_words(String line) {
    Array<String> words = {};
    s64 start = 0;
    for (s64 i = 0; i <= line.count; i++) {
        bool space = i == line.count || line.data[i] == ' ' || line.data[i] == '\t' || line.data[i] == '\r';
        if (!space) continue;
        if (i > start) array_add(&words, string_slice(line, start, i - start));
        start = i + 1;
    }
    return words;
}

// Whether *line, of a case's `builds` or `bindings`, is for this system: one
// whose first word is windows:, linux: or macos: is for that one alone, and
// loses that word here; any other is for all three.
static bool line_is_for_host(String *line) {
    Array<String> words = line_words(*line);
    String first = words.count ? words[0] : String{};
    array_free(&words);
    const char *host = HOST_IS_WINDOWS ? "windows:" : HOST_IS_MACOS ? "macos:" : "linux:";
    bool prefixed = false;
    const char *systems[] = {"windows:", "linux:", "macos:"};
    for (const char *system : systems) prefixed = prefixed || string_eq(first, str(system));
    if (!prefixed) return true;
    if (!string_eq(first, str(host))) return false;
    s64 after = (s64)(first.data - line->data) + first.count;
    *line = string_slice(*line, after, line->count - after);
    return true;
}

// PATH's directory, with its '/', and its last name: lib/ and greet for
// lib/greet, nothing and greet for greet.
static void split_library_path(String path, String *directory, String *base) {
    s64 slash = path.count;
    while (slash > 0 && path.data[slash - 1] != '/') slash--;
    *directory = string_slice(path, 0, slash);
    *base = string_slice(path, slash, path.count - slash);
}

// The case's library `l`'s C compiled into `object`, under `dir`, the
// case's copy, with -g, so its frames show in a debugger: exported from a
// DLL when `exported` (Windows' __declspec(dllexport)), position
// independent when `pic` (a Linux .so's), and with the stack protector
// when its line asks for it (-fstack-protector-strong, what clang-cl's
// /GS turns on). {} when it's built, otherwise why not.
static String compile_case_c(Arena *a, String clang, String dir, const Case_Library *l, const char *exported,
                             bool pic, String object) {
    String source = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(l->source));
    Array<String> argv = c_compile_command(a, clang, source, exported, pic, object);
    array_add(&argv, str("-g"));
    if (l->stack_protector) array_add(&argv, str("-fstack-protector-strong"));
    return c_build_step(a, "clang", argv);
}

// The case's library `l` built in `dir`, the case's copy, with the pinned
// clang and the linker beside rig: static into PATH.lib (lld-link /lib) or
// DIR/libBASE.a (c_archive); dynamic into PATH.dll, linked with
// rig_runtime.lib after the import libraries, as c_library's DLLs are,
// with its PDB, PATH.pdb, and no import library but for implib, for which
// lld-link leaves PATH.lib beside it, as Visual Studio's linker does, or
// into DIR/libBASE.so (-soname NAME when the line gives one; Windows
// ignores it). PATH's directory is made when it isn't there. Each by way
// of its own object, PATH.static.obj or .o and PATH.dynamic.obj or .o. {}
// when it's built, otherwise why not.
static String build_case_library(Arena *a, String rig, String clang, String dir, const Case_Library *l) {
    String directory = {}, base = {};
    split_library_path(l->path, &directory, &base);
    String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(l->path));
    bool both = string_eq(l->kind, str("both"));
    bool implib = string_eq(l->kind, str("implib"));
    bool is_static = both || string_eq(l->kind, str("static"));
    bool is_dynamic = both || implib || string_eq(l->kind, str("dynamic"));
    if (!is_static && !is_dynamic) {
        return string_printf(a, "unknown kind '" STR_FMT "' of library " STR_FMT, STR_ARG(l->kind), STR_ARG(l->path));
    }
    // The library's directory, which its C needn't be in.
    String library_directory = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(directory));
    if (directory.count && !os_make_directories(library_directory)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(library_directory),
                             STR_ARG(os_error_message(a)));
    }
    if (is_static) {
        String object = string_printf(a, STR_FMT ".static%s", STR_ARG(path), OBJ);
        String why = compile_case_c(a, clang, dir, l, "", false, object);
        if (why.count) return why;
        Array<String> objects = {};
        array_add(&objects, object);
#ifdef _WIN32
        String archive = string_printf(a, STR_FMT ".lib", STR_ARG(path));
#else
        String archive = string_printf(a, STR_FMT "/" STR_FMT "lib" STR_FMT ".a", STR_ARG(dir), STR_ARG(directory),
                                       STR_ARG(base));
#endif
        why = c_archive(a, rig, objects, archive);
        array_free(&objects);
        if (why.count) return why;
    }
    if (is_dynamic) {
        String object = string_printf(a, STR_FMT ".dynamic%s", STR_ARG(path), OBJ);
#ifdef _WIN32
        String why = compile_case_c(a, clang, dir, l, "__declspec(dllexport)", false, object);
        if (why.count) return why;
        String fltused = fltused_object(a, clang, &why);
        if (why.count) return why;
        Array<String> argv = {};
        array_add(&argv, load_path(a, rig, str("lld-link.exe"), HOST_IS_WINDOWS));
        const char *flags[] = {"/nologo", "/dll", "/noentry", "/nodefaultlib", "/debug"};
        for (const char *flag : flags) array_add(&argv, str(flag));
        if (!implib) array_add(&argv, str("/noimplib"));
        array_add(&argv, string_printf(a, "/pdb:" STR_FMT ".pdb", STR_ARG(path)));
        array_add(&argv, string_printf(a, "/out:" STR_FMT ".dll", STR_ARG(path)));
        array_add(&argv, object);
        array_add(&argv, fltused);
        array_add(&argv, load_path(a, rig, str("ucrtbase.lib"), HOST_IS_WINDOWS));
        array_add(&argv, load_path(a, rig, str("kernel32.lib"), HOST_IS_WINDOWS));
        array_add(&argv, load_path(a, rig, str("rig_runtime.lib"), HOST_IS_WINDOWS));
        return c_build_step(a, "lld-link", argv);
#elif defined(__APPLE__)
        // A dylib whose install name is @rpath/libBASE.dylib, the one rig
        // copies beside a program (spec 7.6); soname= isn't macOS's.
        String why = compile_case_c(a, clang, dir, l, "", true, object);
        if (why.count) return why;
        String file = string_printf(a, "lib" STR_FMT ".dylib", STR_ARG(base));
        return link_dylib(a, rig, object, string_printf(a, "@rpath/" STR_FMT, STR_ARG(file)),
                          string_printf(a, STR_FMT "/" STR_FMT STR_FMT, STR_ARG(dir), STR_ARG(directory), STR_ARG(file)));
#else
        String why = compile_case_c(a, clang, dir, l, "", true, object);
        if (why.count) return why;
        Array<String> argv = {};
        array_add(&argv, load_path(a, rig, str("ld.lld"), HOST_IS_WINDOWS));
        array_add(&argv, str("-shared"));
        if (l->soname.count) {
            array_add(&argv, str("-soname"));
            array_add(&argv, l->soname);
        }
        array_add(&argv, str("-o"));
        array_add(&argv, string_printf(a, STR_FMT "/" STR_FMT "lib" STR_FMT ".so", STR_ARG(dir), STR_ARG(directory),
                                       STR_ARG(base)));
        array_add(&argv, object);
        return c_build_step(a, "ld.lld", argv);
#endif
    }
    return {};
}

// The VERSION file's line, without its line break: what @VERSION@ stands
// for in a bindings file a case commits, tests/bindings' expected .rig or a
// tests/libraries case's own, the version rig bindings writes in its first
// line (spec 10.10).
static String version_file_line(Arena *a) {
    String text = {};
    if (!os_read_file(a, str("VERSION"), &text)) return str("(no VERSION)");
    while (text.count && (text.data[text.count - 1] == '\n' || text.data[text.count - 1] == '\r')) text.count--;
    return text;
}

// The case's `bindings` file, run in `dir`, the case's copy, right after
// it's made: each line, `[windows:|linux:|macos:] WORDS...`, is `RIG bindings
// WORDS...` there, on that host alone when it has the prefix, since a
// header whose bindings differ between the systems is bound on each, into
// a file for each (spec 10.10). It must exit 0 and print nothing, and the
// file after its -o, which it writes over in the copy (a -o after the
// first --, a word for clang, isn't its), made other bytes before it runs,
// must then be the one the case commits at that path, read from `source`,
// @VERSION@ in it standing for the VERSION file's line. So the case's
// program is checked, built and run with the bindings rig bindings writes
// now, and they are the ones committed. {} when every line holds, or
// there's no bindings file, otherwise why not.
static String case_bindings_test(Arena *a, String rig, String source, String dir) {
    String text = {};
    if (!os_read_file(a, string_printf(a, STR_FMT "/bindings", STR_ARG(source)), &text)) return {};
    Array<String> lines = names_in(text);
    String why = {};
    s64 ran = 0;
    for (s64 i = 0; i < lines.count && !why.count; i++) {
        // Another system's line is still to name what it writes.
        bool here = line_is_for_host(&lines[i]);
        ran += here;
        Array<String> words = line_words(lines[i]);
        String output = {};
        for (s64 j = 0; j + 1 < words.count && !string_eq(words[j], str("--")); j++) {
            if (string_eq(words[j], str("-o"))) output = words[j + 1];
        }
        String what = string_printf(a, "rig bindings (" STR_FMT ")", STR_ARG(lines[i]));
        if (!output.count) {
            why = string_printf(a, "the bindings line '" STR_FMT "' has no -o OUT.rig", STR_ARG(lines[i]));
        } else if (here) {
            // The copy's file starts as other bytes, not the committed
            // ones copy_tree put there, so only a run that writes it
            // passes.
            String written_path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(output));
            if (!os_write_file(written_path, str("stale\n"))) {
                why = string_printf(a, "couldn't write over " STR_FMT ": " STR_FMT, STR_ARG(written_path),
                                    STR_ARG(os_error_message(a)));
                array_free(&words);
                break;
            }
            Array<String> argv = {};
            array_add(&argv, rig);
            array_add(&argv, str("bindings"));
            for (s64 j = 0; j < words.count; j++) array_add(&argv, words[j]);
            Process_Result r = {};
            if (run(a, argv, dir, &r, &why)) why = expect_result(a, string_cstr(a, what), &r, 0, {}, {});
            array_free(&argv);
            String committed = {}, written = {};
            String committed_path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(source), STR_ARG(output));
            if (!why.count && !os_read_file(a, committed_path, &committed)) {
                why = string_printf(a, "no " STR_FMT ", the bindings " STR_FMT " must write", STR_ARG(committed_path),
                                    STR_ARG(what));
            }
            if (!why.count && !os_read_file(a, written_path, &written)) {
                why = string_printf(a, STR_FMT " exited 0 but " STR_FMT " can't be read: " STR_FMT, STR_ARG(what),
                                    STR_ARG(output), STR_ARG(os_error_message(a)));
            }
            committed = replace_all(a, committed, "@VERSION@", version_file_line(a));
            if (!why.count && !string_eq(committed, written)) {
                why = first_difference(a, string_cstr(a, string_printf(a, STR_FMT " written by " STR_FMT,
                                                                       STR_ARG(output), STR_ARG(what))),
                                       committed, written);
            }
        }
        array_free(&words);
    }
    if (!why.count && lines.count && !ran) why = str("none of its bindings lines is for this system");
    array_free(&lines);
    return why;
}

// The case's `libraries` file read into *libraries, a line each (blank
// lines skipped). {} when it's read and right, or there's none, otherwise
// what's wrong.
static String read_case_libraries(Arena *a, String source, Array<Case_Library> *libraries) {
    String text = {};
    if (!os_read_file(a, string_printf(a, STR_FMT "/libraries", STR_ARG(source)), &text)) return {};
    Array<String> lines = names_in(text);
    String why = {};
    for (s64 i = 0; i < lines.count && !why.count; i++) {
        Array<String> words = line_words(lines[i]);
        Case_Library l = {};
        // After the three words, soname=NAME and stack-protector, each at
        // most once, in either order.
        bool has_soname = false;
        bool right = words.count >= 3;
        for (s64 j = 3; j < words.count && right; j++) {
            if (!has_soname && starts_with(words[j], "soname=")) {
                l.soname = string_slice(words[j], 7, words[j].count - 7);
                has_soname = true;
            } else if (!l.stack_protector && string_eq(words[j], str("stack-protector"))) {
                l.stack_protector = true;
            } else {
                right = false;
            }
        }
        if (!right) {
            why = string_printf(
                a, "the libraries line '" STR_FMT "' isn't PATH KIND SOURCE.c [soname=NAME] [stack-protector]",
                STR_ARG(lines[i]));
        }
        if (!why.count) {
            l.path = words[0];
            l.kind = words[1];
            l.source = words[2];
            array_add(libraries, l);
        }
        array_free(&words);
    }
    array_free(&lines);
    return why;
}

// The name library `base` (its PATH's last name) has when copied next to
// the program: BASE.dll on Windows; on Linux its soname= when its line has
// one, else libBASE.so; on macOS libBASE.dylib.
static String copied_library_name(Arena *a, Array<Case_Library> libraries, String base) {
#ifdef _WIN32
    (void)libraries;
    return string_printf(a, STR_FMT ".dll", STR_ARG(base));
#elif defined(__APPLE__)
    (void)libraries;
    return string_printf(a, "lib" STR_FMT ".dylib", STR_ARG(base));
#else
    for (s64 i = 0; i < libraries.count; i++) {
        String directory = {}, its_base = {};
        split_library_path(libraries[i].path, &directory, &its_base);
        if (string_eq(its_base, base) && libraries[i].soname.count) return libraries[i].soname;
    }
    return string_printf(a, "lib" STR_FMT ".so", STR_ARG(base));
#endif
}

// Whether `name` is a dynamic library's: NAME.dll on Windows; NAME.so or
// NAME.so.N on Linux; NAME.dylib on macOS.
static bool is_dynamic_library_name(String name) {
#ifdef _WIN32
    return ends_with(name, ".dll");
#elif defined(__APPLE__)
    return ends_with(name, ".dylib");
#else
    for (s64 i = 0; i + 3 <= name.count; i++) {
        if (memcmp(name.data + i, ".so", 3) == 0 && (i + 3 == name.count || name.data[i + 3] == '.')) return true;
    }
    return false;
#endif
}

// The case's expected.WHAT, `what` being err (its build's errors),
// check.err (rig check's) or interp.err (its interpreted run's), or else
// the host's, expected.windows.WHAT or expected.linux.WHAT, since a message
// naming a library's file names a .dll or a .so, in *expected; on macOS
// expected.macos.WHAT, for a .dylib, or else Linux's, which a message
// naming no library's file shares. False when it has none. A tests/build
// case's error file too, and a tests/bindings case's, `what` being rig (what
// rig bindings writes) or err: a header's bindings may differ between the
// systems, as long is 4 bytes on Windows and 8 on Linux.
static bool read_case_expectation(Arena *a, String source, const char *what, String *expected) {
    const char *host = HOST_IS_WINDOWS ? "windows" : "linux";
    return os_read_file(a, string_printf(a, STR_FMT "/expected.%s", STR_ARG(source), what), expected) ||
           (HOST_IS_MACOS &&
            os_read_file(a, string_printf(a, STR_FMT "/expected.macos.%s", STR_ARG(source), what), expected)) ||
           os_read_file(a, string_printf(a, STR_FMT "/expected.%s.%s", STR_ARG(source), host, what), expected);
}

// Build `index` of a case, its line of `builds`, FLAGS... : COPIED...: rig
// build main.rig -o out/INDEX/main FLAGS... --quiet in `dir`, the case's
// copy, without the -o when FLAGS have their own, -o PROGRAM, whose
// directory is then the program's (made by rig, as out/INDEX is). With an
// error file (`has_errors`, `expected_err`), rig must exit 1 with it on
// stderr, nothing on stdout, and make no program, but for a copy that
// failed, said once the program is linked. Otherwise it must exit 0, print
// expected.build.out (nothing without one) and nothing on stderr, leave next
// to the program the dynamic libraries COPIED names (copied_library_name)
// and no other, and the program, run by its absolute path from here, the
// repository's root, as nothing on PATH or LD_LIBRARY_PATH would find them,
// must print expected.out and exit with expected.exit. {} when all that
// holds, otherwise why not; *program_made is then the program's path, which
// the case's debugger script runs it under (case_debug_test), or {} for a
// case with an error file, which makes none.
//
// A case whose program is a build program (`build_program`, build.rig in
// place of main.rig) is built as rig build build.rig FLAGS... --quiet, with
// no -o, which rig refuses for one: its workspace's output_name is what
// makes out/INDEX/main.
static String case_build_test(Arena *a, String rig, String source, String dir, Array<Case_Library> libraries,
                              String line, s64 index, bool has_errors, String expected_err, bool build_program,
                              String *program_made) {
    *program_made = {};
    Array<String> words = line_words(line);
    s64 colon = 0;
    while (colon < words.count && !string_eq(words[colon], str(":"))) colon++;
    if (colon == words.count) {
        array_free(&words);
        return string_printf(a, "the builds line '" STR_FMT "' has no ':'", STR_ARG(line));
    }
    // The program, out/INDEX/main unless FLAGS name it with -o, and its
    // directory, which rig makes, where the copied libraries are listed.
    String program = string_printf(a, "out/%lld/main", (long long)index);
    bool named = false;
    for (s64 i = 0; i + 1 < colon; i++) {
        if (!string_eq(words[i], str("-o"))) continue;
        program = words[i + 1];
        named = true;
    }
    s64 slash = program.count;
    while (slash > 0 && program.data[slash - 1] != '/') slash--;
    String out_dir = dir;
    if (slash) {
        out_dir = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(string_slice(program, 0, slash - 1)));
    }
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str(build_program ? "build.rig" : "main.rig"));
    if (!named && !build_program) {
        array_add(&argv, str("-o"));
        array_add(&argv, program);
    }
    for (s64 i = 0; i < colon; i++) array_add(&argv, words[i]);
    array_add(&argv, str("--quiet"));
    Process_Result built = {};
    String why = {};
    bool started = run(a, argv, dir, &built, &why);
    array_free(&argv);
    String what = string_printf(a, "build %lld (" STR_FMT ")", (long long)index, STR_ARG(line));
    String executable = string_printf(a, STR_FMT "/" STR_FMT "%s", STR_ARG(dir), STR_ARG(program), EXE);
    String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    if (!started) {
        why = string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(what), STR_ARG(why));
    } else if (has_errors) {
        built.err = with_module_placeholders(a, built.err, rig_modules, rig_bin_modules, project);
        why = expect_result(a, string_cstr(a, what), &built, 1, {}, expected_err);
        // A copy beside the program fails once the program is linked: that
        // one error, a workspace's with its name first, leaves the program
        // made.
        bool copy_failed = starts_with(expected_err, "rig: error: cannot copy ") ||
                           (starts_with(expected_err, "rig: error: workspace '") &&
                            strstr(string_cstr(a, expected_err), "': cannot copy "));
        if (!why.count && !copy_failed && os_file_exists(executable)) {
            why = string_printf(a, STR_FMT " made " STR_FMT, STR_ARG(what), STR_ARG(executable));
        }
    } else {
        String expected_out = {};
        os_read_file(a, string_printf(a, STR_FMT "/expected.build.out", STR_ARG(source)), &expected_out);
        why = expect_result(a, string_cstr(a, what), &built, 0, expected_out, {});
    }
    // The dynamic libraries next to the program: those COPIED names, and
    // no other.
    Array<String> names = {};
    if (!why.count && !has_errors && os_list_directory(a, out_dir, &names)) {
        for (s64 i = colon + 1; i < words.count && !why.count; i++) {
            String copied = copied_library_name(a, libraries, words[i]);
            bool there = false;
            for (s64 j = 0; j < names.count; j++) there = there || string_eq(names[j], copied);
            if (!there) why = string_printf(a, STR_FMT " left no " STR_FMT " next to the program", STR_ARG(what), STR_ARG(copied));
        }
        for (s64 j = 0; j < names.count && !why.count; j++) {
            if (!is_dynamic_library_name(names[j])) continue;
            bool named = false;
            for (s64 i = colon + 1; i < words.count; i++) {
                named = named || string_eq(names[j], copied_library_name(a, libraries, words[i]));
            }
            if (!named) {
                why = string_printf(a, STR_FMT " left " STR_FMT " next to the program, which builds doesn't name",
                                    STR_ARG(what), STR_ARG(names[j]));
            }
        }
    }
    array_free(&names);
    array_free(&words);
    if (why.count || has_errors) return why;

    // The program, from here, by its absolute path.
    String expected_out = {};
    if (!os_read_file(a, string_printf(a, STR_FMT "/expected.out", STR_ARG(source)), &expected_out)) {
        return str("no expected.out");
    }
    s32 expected_exit = 0;
    why = read_exit_file(a, string_printf(a, STR_FMT "/expected.exit", STR_ARG(source)), &expected_exit);
    if (why.count) return why;
    Array<String> command = {};
    array_add(&command, path_absolute(a, os_current_directory(a), executable, HOST_IS_WINDOWS));
    Process_Result ran = {};
    started = run(a, command, {}, &ran, &why);
    array_free(&command);
    if (!started) return why;
    String ran_what = string_printf(a, "the program of " STR_FMT, STR_ARG(what));
    why = expect_result(a, string_cstr(a, ran_what), &ran, expected_exit, expected_out, {});
    if (!why.count) *program_made = executable;
    return why;
}

// Build `index`'s program, `program`, run under the host's debugger with
// the case's script, `script` (debug.cdb, debug.gdb or debug.lldb in `source`), what it
// prints held to `expected`, as a tests/debug program's is
// (run_under_debugger), and to the build's own expectations too when the
// case has them, debug.INDEX.cdb.expect or as the script is named: both
// paths are given absolute, as cdb needs the program's. {} when it holds,
// otherwise why not, naming the build; with *skipped set when the debugger
// can't be started and isn't required.
static String case_debug_test(Arena *a, String source, String script, String program, String expected, s64 index,
                              bool *skipped) {
    String own = {};
    String own_path = string_printf(a, STR_FMT "/debug.%lld.%s.expect", STR_ARG(source), (long long)index, DEBUGGER);
    if (os_file_exists(own_path)) {
        String why = read_debugger_expectations(a, own_path, &own);
        if (why.count) return why;
    }
    String here = os_current_directory(a);
    String why = run_under_debugger(a, path_absolute(a, here, script, HOST_IS_WINDOWS),
                                    path_absolute(a, here, program, HOST_IS_WINDOWS), expected, own, skipped);
    if (!why.count || *skipped) return why;
    return string_printf(a, "build %lld under %s: " STR_FMT, (long long)index, DEBUGGER, STR_ARG(why));
}

// A case without a build error file interpreted, once its C is built:
// UNIT_TESTS --interpret main.rig in `dir`, the case's copy, where its
// #runs and main call its libraries' functions through their dynamic files
// (spec 10.8). It must print expected.build.out, then expected.out, say
// nothing on stderr, and exit with expected.exit (0 without one). With an
// interpreted error file, expected.interp.err or the host's (its "looked
// for" names a .dll or a .so), it must instead stop with that on stderr
// (@PROJECT@ being the copy, absolute) and exit 101, having printed the
// start of expected.build.out then expected.out, as far as it got. {} when
// that holds, otherwise why not.
static String case_interpreted_test(Arena *a, String unit_tests, String source, String dir) {
    Array<String> argv = {};
    array_add(&argv, path_absolute(a, os_current_directory(a), unit_tests, HOST_IS_WINDOWS));
    array_add(&argv, str("--interpret"));
    array_add(&argv, str("main.rig"));
    Process_Result ran = {};
    String why = {};
    bool started = run_within(a, argv, dir, INTERPRETED_TIMEOUT, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    ran.err = with_module_placeholders(a, ran.err, unit_tests_modules, unit_tests_bin_modules, project);
    String build_out = {}, expected_out = {}, refusal = {};
    os_read_file(a, string_printf(a, STR_FMT "/expected.build.out", STR_ARG(source)), &build_out);
    if (!os_read_file(a, string_printf(a, STR_FMT "/expected.out", STR_ARG(source)), &expected_out)) {
        return str("no expected.out");
    }
    String whole = string_printf(a, STR_FMT STR_FMT, STR_ARG(build_out), STR_ARG(expected_out));
    if (!read_case_expectation(a, source, "interp.err", &refusal)) {
        s32 expected_exit = 0;
        why = read_exit_file(a, string_printf(a, STR_FMT "/expected.exit", STR_ARG(source)), &expected_exit);
        if (why.count) return why;
        return expect_result(a, "unit-tests --interpret main.rig", &ran, expected_exit, whole, {});
    }
    if (!string_eq(ran.err, refusal)) return first_difference(a, "the interpreted run's stderr", refusal, ran.err);
    if (ran.exit_code != 101) {
        return string_printf(a, "the interpreted run exited with " STR_FMT ", expected 101",
                             STR_ARG(exit_code_text(a, ran.exit_code)));
    }
    if (ran.out.count > whole.count || !string_eq(ran.out, string_slice(whole, 0, ran.out.count))) {
        return first_difference(a, "the interpreted run's stdout (the start of expected.build.out, then expected.out)",
                                whole, ran.out);
    }
    return {};
}

// A case of tests/libraries (see the header): copied to
// .build/tests/libraries/NAME (emptied first); its bindings written again
// there and compared with the committed ones (case_bindings_test), when it
// has a bindings file; rig check main.rig (or build.rig, a build program's
// case's) there before any of its C is built, which must print
// expected.check.err, or the host's (exit 1), or nothing (exit 0), so a
// check needs no library's files but the dynamic one an expression #run
// calls into; its libraries built
// (build_case_library); then each line of `builds` (case_build_test), a
// case with an error file having exactly one, each program then run under
// the host's debugger when the case has a debugger script
// (case_debug_test); then, for a case without one that isn't a build
// program's, its interpreted run (case_interpreted_test). {} when it all
// holds, otherwise why not. When the debugger can't be started and isn't
// required, a SKIP line goes in `job`'s text, counted, and the rest of the
// case is tested all the same.
static String library_case_test(Arena *a, Job *job, String rig, String unit_tests, String name) {
    bool debugger_skipped = false;
    String source = string_printf(a, "tests/libraries/" STR_FMT, STR_ARG(name));
    String dir = string_printf(a, ".build/tests/libraries/" STR_FMT, STR_ARG(name));

    // The debugger script, the host's of debug.cdb, debug.gdb and
    // debug.lldb, when the case has any: one without the host's is an error,
    // as a tests/debug program's is.
    String script = {}, expected_debug = {};
    if (os_file_exists(string_printf(a, STR_FMT "/debug.cdb", STR_ARG(source))) ||
        os_file_exists(string_printf(a, STR_FMT "/debug.gdb", STR_ARG(source))) ||
        os_file_exists(string_printf(a, STR_FMT "/debug.lldb", STR_ARG(source)))) {
        script = string_printf(a, STR_FMT "/debug.%s", STR_ARG(source), DEBUGGER);
        if (!os_file_exists(script)) {
            return string_printf(a, "no " STR_FMT ": a case with a debugger script needs one for each host's debugger",
                                 STR_ARG(script));
        }
        String why = read_debugger_expectations(a, string_printf(a, STR_FMT ".expect", STR_ARG(script)), &expected_debug);
        if (why.count) return why;
        String errors = {};
        if (read_case_expectation(a, source, "err", &errors)) {
            return str("a case with an error file makes no program to run under a debugger");
        }
    }

    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    if (!copy_tree(a, source, dir)) {
        return string_printf(a, "couldn't copy " STR_FMT " to " STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    bool build_program = os_file_exists(string_printf(a, STR_FMT "/build.rig", STR_ARG(source)));
    const char *main_file = build_program ? "build.rig" : "main.rig";

    // The case's bindings, written again over the committed ones in the
    // copy, which the program is then checked, built and run with.
    String why = case_bindings_test(a, rig, source, dir);
    if (why.count) return why;

    // rig check, before there's any library file to find.
    String expected_check = {};
    bool check_fails = read_case_expectation(a, source, "check.err", &expected_check);
    Process_Result checked = {};
    if (!run_rig_in(a, rig, dir, &checked, &why, "check", main_file)) return why;
    checked.err = with_module_placeholders(a, checked.err, rig_modules, rig_bin_modules, project);
    why = expect_result(a, string_cstr(a, string_printf(a, "rig check %s", main_file)), &checked,
                        check_fails ? 1 : 0, {}, expected_check);
    if (why.count) return why;

    // The libraries' C.
    Array<Case_Library> libraries = {};
    why = read_case_libraries(a, source, &libraries);
    String clang = {};
    if (!why.count && libraries.count) why = clang_for(a, str("its libraries' C"), &clang);
    for (s64 i = 0; i < libraries.count && !why.count; i++) {
        why = build_case_library(a, rig, clang, dir, &libraries[i]);
    }

    // The builds.
    String builds = {}, expected_err = {};
    bool has_errors = read_case_expectation(a, source, "err", &expected_err);
    if (!why.count && !os_read_file(a, string_printf(a, STR_FMT "/builds", STR_ARG(source)), &builds)) {
        why = str("no builds file");
    }
    if (!why.count) {
        expected_err = replace_all(a, expected_err, "@NO_SUCH_FILE@", no_such_file_message(a));
        expected_err = replace_all(a, expected_err, "@WRITE_DIRECTORY@", write_directory_message(a));
        // The lines for this system. A case with none, or with no lines at
        // all, would pass having built nothing.
        Array<String> lines = names_in(builds);
        s64 kept = 0;
        for (s64 i = 0; i < lines.count; i++) {
            if (line_is_for_host(&lines[i])) lines[kept++] = lines[i];
        }
        if (!kept) why = str(lines.count ? "none of its builds lines is for this system" : "its builds file is empty");
        lines.count = kept;
        if (!why.count && has_errors && lines.count != 1) why = str("a case with an error file has exactly one build");
        for (s64 i = 0; i < lines.count && !why.count; i++) {
            String program = {};
            why = case_build_test(a, rig, source, dir, libraries, lines[i], i, has_errors, expected_err, build_program,
                                  &program);
            if (!why.count && script.count && !debugger_skipped) {
                why = case_debug_test(a, source, script, program, expected_debug, i, &debugger_skipped);
                // No debugger: said once, and the case's other steps go on.
                if (debugger_skipped) {
                    job_skip(job, string_printf(a, "debug tests/libraries/" STR_FMT ": " STR_FMT, STR_ARG(name),
                                                STR_ARG(why)));
                    why = {};
                }
            }
        }
        array_free(&lines);
    }
    array_free(&libraries);
    if (!why.count && !has_errors && !build_program) why = case_interpreted_test(a, unit_tests, source, dir);
    return why;
}

// Every case of tests/libraries, each reported as tests/libraries/NAME; a
// case whose debugger couldn't be started (and isn't required) is also
// skipped, and counted, as a tests/debug program is. In the pool, holding
// no key: each builds its C, and runs rig, in its own copy,
// .build/tests/libraries/NAME, where rig writes its objects, import
// libraries and copies too; its programs, run from the root, write
// nothing; and the one object cases share, fltused_object's, is built once,
// under runner_lock.
static void add_library_case_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/libraries"), &names)) {
        add_failure(list, str("tests/libraries"), "tests/libraries",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    os_make_directories(str(".build/tests/libraries"));
    for (s64 i = 0; i < names.count; i++) {
        s64 job = add_test(list, string_printf(a, "tests/libraries/" STR_FMT, STR_ARG(names[i])), "tests/libraries",
                           [](Job *job, Arena *a) {
                               job_report(job, library_case_test(a, job, runner_rig, runner_unit_tests,
                                                                 *(const String *)job->data));
                           },
                           kept_string(names[i]));
        job_in_pool(list, job);
    }
    array_free(&names);
}

// --- tests/bindings: rig bindings' output --------------------------------
//
// See the header. Each case is a header, its optional options and args,
// and what rig bindings must write from it, or say.

// Whether `dir` holds a file whose name starts with `prefix`: what rig
// bindings writes before renaming it over its output, out.rig.tmp-PID,
// which a failure must not leave.
static bool directory_has_prefixed(Arena *a, String dir, const char *prefix) {
    Array<String> names = {};
    bool found = false;
    if (os_list_directory(a, dir, &names)) {
        for (s64 i = 0; i < names.count; i++) found = found || starts_with(names[i], prefix);
    }
    array_free(&names);
    return found;
}

// One case of tests/bindings: NAME is copied to .build/tests/bindings/NAME
// (emptied first), where `RIG bindings header.h -o out.rig --library NAME
// [--options options] [-- ARGS...]` runs, ARGS the words of NAME/args'
// first line. absolute_path gives the header and the options by their
// absolute paths (with \ on Windows) and runs from .build/tests/bindings,
// with -o NAME/out.rig, so its output must be the bytes the header and the
// options give from anywhere. With an expected .rig (the host's, or one
// for both), rig bindings must exit 0, print nothing, and write out.rig as
// it is, @VERSION@ being the VERSION file's line; then it runs again, over
// an out.rig of other bytes, and must write the same bytes as the first
// time. With an expected .err, it runs over an out.rig the runner writes
// first, and must exit 1, print nothing on stdout and that on stderr
// (@PROJECT@ being the copy, absolute, @NO_SUCH_FILE@ as in a tests/errors
// .err), and leave out.rig as it was, and none of the file it writes before
// renaming it. Either way the copy then holds the case's
// files and out.rig alone. {} when all that holds, otherwise why not.
static String bindings_case_test(Arena *a, String rig, String name) {
    String source = string_printf(a, "tests/bindings/" STR_FMT, STR_ARG(name));
    String parent = str(".build/tests/bindings");
    String dir = path_join(a, parent, name);
    String expected_rig = {}, expected_err = {};
    bool has_rig = read_case_expectation(a, source, "rig", &expected_rig);
    bool has_err = read_case_expectation(a, source, "err", &expected_err);
    if (has_rig == has_err) return str("a case has an expected .rig or an expected .err, and not both");

    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    if (!copy_tree(a, source, dir)) {
        return string_printf(a, "couldn't copy " STR_FMT " to " STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);

    // The command, run from the copy, or from its parent for absolute_path.
    bool absolute = string_eq(name, str("absolute_path"));
    String run_in = absolute ? parent : dir;
    String in_case = absolute ? string_printf(a, STR_FMT "/", STR_ARG(name)) : str("");
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("bindings"));
    array_add(&argv, absolute ? path_join(a, project, str("header.h")) : str("header.h"));
    array_add(&argv, str("-o"));
    array_add(&argv, string_printf(a, STR_FMT "out.rig", STR_ARG(in_case)));
    array_add(&argv, str("--library"));
    array_add(&argv, name);
    if (os_file_exists(string_printf(a, STR_FMT "/options", STR_ARG(source)))) {
        array_add(&argv, str("--options"));
        array_add(&argv, absolute ? path_join(a, project, str("options")) : str("options"));
    }
    String args = {};
    Array<String> words = {};
    if (os_read_file(a, string_printf(a, STR_FMT "/args", STR_ARG(source)), &args)) {
        s64 end = 0;
        while (end < args.count && args.data[end] != '\n') end++;
        words = line_words(string_slice(args, 0, end));
        array_add(&argv, str("--"));
        for (s64 i = 0; i < words.count; i++) array_add(&argv, words[i]);
    }
    String out_file = path_join(a, dir, str("out.rig"));
    String why = {};
    String first = {};
    for (s32 round = 0; round < (has_rig ? 2 : 1) && !why.count; round++) {
        // The second round's out.rig starts as other bytes, so the same
        // bytes after it are written again, over a file that is there; a
        // failure's out.rig is there before it runs, to be kept as it was.
        if ((round == 1 || has_err) && !os_write_file(out_file, str(has_err ? "kept\n" : "stale\n"))) {
            why = string_printf(a, "couldn't write over out.rig: " STR_FMT, STR_ARG(os_error_message(a)));
            break;
        }
        Process_Result r = {};
        if (!run(a, argv, run_in, &r, &why)) break;
        if (has_err) {
            String expected = replace_all(a, expected_err, "@PROJECT@", project);
            expected = replace_all(a, expected, "@NO_SUCH_FILE@", no_such_file_message(a));
            why = expect_result(a, "rig bindings", &r, 1, {}, expected);
            String kept = {};
            if (!why.count && (!os_read_file(a, out_file, &kept) || !string_eq(kept, str("kept\n")))) {
                why = str("rig bindings failed but didn't leave out.rig as it was");
            }
            if (!why.count && directory_has_prefixed(a, dir, "out.rig.tmp-")) {
                why = str("rig bindings failed and left its out.rig.tmp- file");
            }
            break;
        }
        why = expect_result(a, "rig bindings", &r, 0, {}, {});
        String written = {};
        if (!why.count && !os_read_file(a, out_file, &written)) {
            why = string_printf(a, "rig bindings exited 0 but out.rig can't be read: " STR_FMT,
                                STR_ARG(os_error_message(a)));
        }
        String expected = replace_all(a, expected_rig, "@VERSION@", version_file_line(a));
        if (!why.count && round == 0 && !string_eq(expected, written)) {
            why = first_difference(a, "out.rig", expected, written);
        } else if (!why.count && round == 0) {
            first = written;
        } else if (!why.count && !string_eq(first, written)) {
            why = first_difference(a, "out.rig written again", first, written);
        }
        if (!why.count && directory_has_prefixed(a, dir, "out.rig.tmp-")) {
            why = str("rig bindings left its out.rig.tmp- file");
        }
    }
    // The copy holds the case's files and out.rig, and nothing else: the
    // layout check's main file is never written (spec 10.10), nor anything
    // else beside the output.
    Array<String> copied = {}, left = {};
    if (!why.count && os_list_directory(a, source, &copied) && os_list_directory(a, dir, &left)) {
        array_add(&copied, str("out.rig"));
        for (s64 i = 0; i < left.count && !why.count; i++) {
            bool expected = false;
            for (s64 k = 0; k < copied.count; k++) expected = expected || string_eq(left[i], copied[k]);
            if (!expected) why = string_printf(a, "rig bindings left " STR_FMT " beside out.rig", STR_ARG(left[i]));
        }
    }
    array_free(&copied);
    array_free(&left);
    array_free(&words);
    array_free(&argv);
    return why;
}

// Whether the platform's C headers, which a header's #include <stdio.h>
// needs (spec 10.10), are here. On Windows they're the Windows SDK's, which
// building the tests needs, so always. On macOS they're the SDK's, which
// linking any program needs. On Linux they're the C library's, libc6-dev's
// /usr/include/stdio.h, which a system with glibc's shared libraries alone,
// as CI's debian:stable-slim container, hasn't. The unit tests ask the same
// (bindings_test_c_headers, test_bindings_clang.cpp).
static bool c_headers_present(Arena *a) {
#if defined(_WIN32)
    (void)a;
    return true;
#elif defined(__APPLE__)
    String sdk = {}, version = {};
    return !macos_sdk_for_tests(a, &sdk, &version).count &&
           os_file_exists(path_join(a, sdk, str("usr/include/stdio.h")));
#else
    (void)a;
    return os_file_exists(str("/usr/include/stdio.h"));
#endif
}

#ifdef __APPLE__
#define C_HEADERS_MISSING "no usr/include/stdio.h in a macOS SDK: Apple's Command Line Tools"
#else
#define C_HEADERS_MISSING "no /usr/include/stdio.h: libc6-dev"
#endif

// Every case of tests/bindings, each reported as tests/bindings/NAME. A
// case with a c_headers file reads the C library's headers, and is a SKIP,
// counted, on a host without them (c_headers_present). In the pool,
// holding no key: rig bindings writes only its output, out.rig, in the
// case's own copy, by way of a file beside it, absolute_path's too, which
// runs from the copies' parent.
static void add_bindings_case_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/bindings"), &names)) {
        add_failure(list, str("tests/bindings"), "tests/bindings",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    os_make_directories(str(".build/tests/bindings"));
    for (s64 i = 0; i < names.count; i++) {
        s64 job = add_test(list, string_printf(a, "tests/bindings/" STR_FMT, STR_ARG(names[i])), "tests/bindings",
                           [](Job *job, Arena *a) {
                               String name = *(const String *)job->data;
                               if (!c_headers_present(a) &&
                                   os_file_exists(
                                       string_printf(a, "tests/bindings/" STR_FMT "/c_headers", STR_ARG(name)))) {
                                   job_skip(job, string_printf(a,
                                                               STR_FMT ": the C library's headers aren't installed "
                                                                       "(" C_HEADERS_MISSING ")",
                                                               STR_ARG(job->name)));
                                   return;
                               }
                               job_report(job, bindings_case_test(a, runner_rig, name));
                           },
                           kept_string(names[i]));
        job_in_pool(list, job);
    }
    array_free(&names);
}

#ifdef __APPLE__
// rig bindings of a header that includes the C library's, which are in the
// macOS SDK (spec 10.10): found as xcrun finds it, for the oldest macOS
// Rig's programs run on, whatever the SDK's version and the environment
// say, since the bindings of one header are the same on every Mac; the
// user's words after -- win; another system's target reads none of the
// SDK's. Without an SDK the headers aren't found, and what to install is
// said after clang's error, unless the header was read for another system,
// while a header that needs none is bound as ever. {} when all that holds, otherwise why not.
static String bindings_macos_sdk_test(Arena *a, String rig) {
    String dir = str(".build/tests/bindings-sdk");
    os_remove_tree(dir);
    String system = string_printf(a, STR_FMT "/system.h", STR_ARG(dir));
    String own = string_printf(a, STR_FMT "/own.h", STR_ARG(dir));
    String output = string_printf(a, STR_FMT "/out.rig", STR_ARG(dir));
    if (!os_make_directories(dir) ||
        !os_write_file(system, str("#include <stdio.h>\n"
                                   "#define MINIMUM __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__\n"
                                   "int print_to(FILE *file);\n")) ||
        !os_write_file(own, str("#include <stddef.h>\nint count(size_t n);\n"))) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    struct Sdk_Case {
        const char *variable, *value;  // set for this run and those after it, when given
        const char *header;
        const char *words[2];  // after --
        const char *written;   // in what's written, exit 0 and nothing printed; null for exit 1
        const char *said;      // in stderr
        bool install;          // and what to install, after it
    };
    const char *not_found = "'stdio.h' file not found";
    const Sdk_Case cases[] = {
        {nullptr, nullptr, "system.h", {}, "MINIMUM :: 140000;\n", nullptr, false},
        {"SDKROOT", "/nonexistent", "system.h", {}, "MINIMUM :: 140000;\n", nullptr, false},
        {"MACOSX_DEPLOYMENT_TARGET", "13.0", "system.h", {}, "MINIMUM :: 140000;\n", nullptr, false},
        {nullptr, nullptr, "system.h", {"--target=arm64-apple-macos15.0"}, "MINIMUM :: 150000;\n", nullptr, false},
        {nullptr, nullptr, "system.h", {"-isysroot", "/nonexistent"}, nullptr, not_found, false},
        {nullptr, nullptr, "system.h", {"--target=x86_64-pc-linux-gnu"}, nullptr, not_found, false},
        {"DEVELOPER_DIR", "/nonexistent", "system.h", {}, nullptr, not_found, true},
        {nullptr, nullptr, "system.h", {"--target=x86_64-pc-linux-gnu"}, nullptr, not_found, false},
        {nullptr, nullptr, "own.h", {}, "count :: (n: u64) -> s32 #foreign lib;\n", nullptr, false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        const Sdk_Case &c = cases[i];
        if (c.variable) variable_set(a, c.variable, c.value);
        String header = string_printf(a, STR_FMT "/%s", STR_ARG(dir), c.header);
        os_remove_tree(output);
        Array<String> argv = {};
        array_add(&argv, rig);
        array_add(&argv, str("bindings"));
        array_add(&argv, header);
        array_add(&argv, str("-o"));
        array_add(&argv, output);
        array_add(&argv, str("--library"));
        array_add(&argv, str("lib"));
        if (c.words[0]) array_add(&argv, str("--"));
        for (const char *word : c.words) {
            if (word) array_add(&argv, str(word));
        }
        Process_Result r = {};
        String why = {};
        bool started = run(a, argv, {}, &r, &why);
        array_free(&argv);
        if (!started) return why;
        String what = string_printf(a, "run %d, rig bindings %s", (int)i + 1, c.header);
        if (r.exit_code != (c.written ? 0 : 1)) {
            return with_stderr(a,
                               string_printf(a, STR_FMT " exited with " STR_FMT ", expected %d", STR_ARG(what),
                                             STR_ARG(exit_code_text(a, r.exit_code)), c.written ? 0 : 1),
                               r.err);
        }
        if (r.out.count) return string_printf(a, STR_FMT " wrote to stdout: \"" STR_FMT "\"", STR_ARG(what), STR_ARG(r.out));
        if (c.written) {
            String text = {};
            if (r.err.count) return with_stderr(a, string_printf(a, STR_FMT " printed", STR_ARG(what)), r.err);
            if (!os_read_file(a, output, &text) || find_from(text, 0, str(c.written)) < 0) {
                return string_printf(a, STR_FMT " didn't write \"%s\": \"" STR_FMT "\"", STR_ARG(what), c.written,
                                     STR_ARG(text));
            }
            continue;
        }
        if (os_file_exists(output)) return string_printf(a, STR_FMT " wrote its output", STR_ARG(what));
        String line = string_printf(a, "rig: error: clang couldn't read " STR_FMT " (above); no bindings were written\n",
                                    STR_ARG(header));
        String install = str("rig: error: the C library's headers are in the macOS SDK, which rig didn't find; "
                             "install Apple's Command Line Tools with xcode-select --install (xcrun said: ");
        String both = string_printf(a, STR_FMT STR_FMT, STR_ARG(line), STR_ARG(install));
        if (find_from(r.err, 0, str(c.said)) < 0 || find_from(r.err, 0, c.install ? both : line) < 0 ||
            (find_from(r.err, 0, install) >= 0) != c.install) {
            return with_stderr(a, string_printf(a, STR_FMT " didn't say what it should", STR_ARG(what)), r.err);
        }
    }
    return {};
}
#endif

// rig bindings with an output it can't write (spec 10.10): in a directory
// that isn't there, where it can't write its file, and where a directory
// is, which its file can't be renamed over. Each is `rig: error: cannot
// write 'OUT': MESSAGE`, status 1, nothing on stdout; the second leaves
// what was there as it was, a file in it kept, and removes the file it
// wrote, OUT.tmp-PID. {} when all that holds, otherwise why not.
static String bindings_write_failure_test(Arena *a, String rig) {
    String dir = str(".build/tests/bindings-write");
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    String taken = string_printf(a, STR_FMT "/x.rig", STR_ARG(dir));
    String kept = string_printf(a, STR_FMT "/kept", STR_ARG(taken));
    if (!os_make_directories(taken) || !os_write_file(kept, str("kept\n"))) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(kept), STR_ARG(os_error_message(a)));
    }
    const String outputs[] = {string_printf(a, STR_FMT "/no-such-dir/x.rig", STR_ARG(dir)), taken};
    for (const String &output : outputs) {
        Array<String> argv = {};
        array_add(&argv, rig);
        array_add(&argv, str("bindings"));
        array_add(&argv, str("tests/bindings/absolute_path/header.h"));
        array_add(&argv, str("-o"));
        array_add(&argv, output);
        array_add(&argv, str("--library"));
        array_add(&argv, str("lib"));
        Process_Result r = {};
        String why = {};
        bool started = run(a, argv, {}, &r, &why);
        array_free(&argv);
        if (!started) return why;
        String what = string_printf(a, "rig bindings -o " STR_FMT, STR_ARG(output));
        if (r.exit_code != 1) {
            return with_stderr(a,
                               string_printf(a, STR_FMT " exited with " STR_FMT ", expected 1", STR_ARG(what),
                                             STR_ARG(exit_code_text(a, r.exit_code))),
                               r.err);
        }
        if (r.out.count) return string_printf(a, STR_FMT " wrote to stdout: \"" STR_FMT "\"", STR_ARG(what), STR_ARG(r.out));
        String start = string_printf(a, "rig: error: cannot write '" STR_FMT "': ", STR_ARG(output));
        if (!starts_with(r.err, string_cstr(a, start)) || r.err.count == start.count) {
            return string_printf(a, STR_FMT ": stderr doesn't start with \"" STR_FMT "MESSAGE\": \"" STR_FMT "\"",
                                 STR_ARG(what), STR_ARG(start), STR_ARG(r.err));
        }
    }
    String text = {};
    if (os_file_kind(taken) != FILE_KIND_DIRECTORY || !os_read_file(a, kept, &text) || !string_eq(text, str("kept\n"))) {
        return string_printf(a, "rig bindings changed " STR_FMT ", which it couldn't write over", STR_ARG(taken));
    }
    if (directory_has_prefixed(a, dir, "x.rig.tmp-")) return str("rig bindings left its x.rig.tmp- file");
    return {};
}

// --- raylib: the module that ships with rig ----------------------------------
//
// See the header. modules/raylib (spec 10.11) commits the bindings rig
// bindings wrote from raylib.h, one file for each system; they're checked
// here against what it writes now.

// Where the version is on the first line of a bindings file, `made by rig
// bindings VERSION: make them again ...` (spec 10.10): from just after
// "rig bindings " to the next ':', both on line 1. False when line 1 has
// no such text.
static bool bindings_version_at(String text, s64 *start, s64 *end) {
    s64 line_end = 0;
    while (line_end < text.count && text.data[line_end] != '\n') line_end++;
    String marker = str("rig bindings ");
    s64 at = find_from(string_slice(text, 0, line_end), 0, marker);
    if (at < 0) return false;
    s64 colon = at + marker.count;
    while (colon < line_end && text.data[colon] != ':') colon++;
    if (colon == line_end) return false;
    *start = at + marker.count;
    *end = colon;
    return true;
}

// Whether a bindings file rig bindings wrote, `written`, is the committed
// one, `committed`, byte for byte, but for the version on line 1
// (bindings_version_at). The committed files' first line names the version
// that wrote them, and the release commit changes VERSION, so a version
// alone mustn't fail the check; every other byte counts, the clang
// arguments and the options file's name on the lines below it included.
static bool same_but_bindings_version(String written, String committed) {
    s64 ws = 0, we = 0, cs = 0, ce = 0;
    if (!bindings_version_at(written, &ws, &we) || !bindings_version_at(committed, &cs, &ce)) {
        return string_eq(written, committed);
    }
    return string_eq(string_slice(written, 0, ws), string_slice(committed, 0, cs)) &&
           string_eq(string_slice(written, we, written.count - we), string_slice(committed, ce, committed.count - ce));
}

// Why `written`, a bindings file rig bindings wrote, isn't modules/raylib's
// committed `file`, `committed`: {} when it is, but for its version
// (same_but_bindings_version); otherwise the first line that differs, the
// committed version put in the written file's first line, so a version
// alone never reads as the difference, and how to write the files again.
static String bindings_difference(Arena *a, const char *file, String written, String committed) {
    if (same_but_bindings_version(written, committed)) return {};
    s64 ws = 0, we = 0, cs = 0, ce = 0;
    if (bindings_version_at(written, &ws, &we) && bindings_version_at(committed, &cs, &ce)) {
        written = string_printf(a, STR_FMT STR_FMT STR_FMT, STR_ARG(string_slice(written, 0, ws)),
                                STR_ARG(string_slice(committed, cs, ce - cs)),
                                STR_ARG(string_slice(written, we, written.count - we)));
    }
    String what = string_printf(a, "modules/raylib/%s", file);
    return string_printf(a, STR_FMT "; run the commands in modules/raylib/README.md",
                         STR_ARG(first_difference(a, string_cstr(a, what), written, committed)));
}

// One of modules/raylib's bindings files, `file`, written again for
// `target`, clang's name of its system, as the module's README says: `RIG
// bindings RAYLIB_H -o .build/tests/raylib/FILE --library raylib --options
// OPTIONS -- -nostdlibinc --target=TARGET`, the module's raylib.h and
// raylib.options named by their paths in rig_modules, which is absolute; the
// comment at the file's top names each by its last component alone
// (path_last_name), so it's the same as the README's commands, run in
// modules/raylib, write. The output's directory is made first, since rig
// bindings writes into no directory that isn't there, and last run's output
// is removed, so a file that isn't written can't pass. {} when rig bindings
// exits 0, prints nothing, and writes the committed file
// (same_but_bindings_version); otherwise why not, naming the first line that
// differs (bindings_difference).
static String raylib_bindings_test(Arena *a, String rig, const char *file, const char *target) {
    String dir = str(".build/tests/raylib");
    String output = string_printf(a, STR_FMT "/%s", STR_ARG(dir), file);
    if (!os_make_directories(dir)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    os_remove_tree(output);
    if (os_file_exists(output)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(output));
    String module = path_join(a, rig_modules, str("raylib"));
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("bindings"));
    array_add(&argv, path_join(a, module, str("raylib.h")));
    array_add(&argv, str("-o"));
    array_add(&argv, output);
    array_add(&argv, str("--library"));
    array_add(&argv, str("raylib"));
    array_add(&argv, str("--options"));
    array_add(&argv, path_join(a, module, str("raylib.options")));
    array_add(&argv, str("--"));
    array_add(&argv, str("-nostdlibinc"));
    array_add(&argv, string_printf(a, "--target=%s", target));
    Process_Result r = {};
    String why = {};
    bool started = run(a, argv, {}, &r, &why);
    array_free(&argv);
    if (!started) return why;
    why = expect_result(a, "rig bindings", &r, 0, {}, {});
    if (why.count) return why;
    String written = {}, committed = {};
    if (!os_read_file(a, output, &written)) {
        return string_printf(a, "rig bindings exited 0 but " STR_FMT " can't be read: " STR_FMT, STR_ARG(output),
                             STR_ARG(os_error_message(a)));
    }
    String committed_path = path_join(a, module, str(file));
    if (!os_read_file(a, committed_path, &committed)) {
        return string_printf(a, "can't read " STR_FMT, STR_ARG(committed_path));
    }
    return bindings_difference(a, file, written, committed);
}

// The bindings check's own check, which only a release or a stale file would
// reach otherwise: on copies of the committed raylib_linux.rig, a version
// alone changed on line 1 passes it, and a byte changed in the `// clang
// arguments:` line, in line 1 before the version (`Bindings of raylib.h`) or
// after it (`make them again`), or in the bindings fails it. With the
// version changed too, the header's name or the bindings' change is still
// the difference the message names, with how to write the files again.
static String raylib_bindings_check_test(Arena *a) {
    String path = path_join(a, path_join(a, rig_modules, str("raylib")), str("raylib_linux.rig"));
    String committed = {};
    if (!os_read_file(a, path, &committed)) return string_printf(a, "can't read " STR_FMT, STR_ARG(path));
    s64 vs = 0, ve = 0;
    if (!bindings_version_at(committed, &vs, &ve)) {
        return str("modules/raylib/raylib_linux.rig's first line names no version");
    }
    // A longer version and a shorter one than the committed file's, so the
    // bytes after it move: the check must find each file's version on its
    // own, never take the committed file's place of it for both.
    const char *versions[] = {"10.20.300", "1.0"};
    String versioned = {}, why = {};
    for (const char *version : versions) {
        if (strlen(version) == (size_t)(ve - vs)) {
            return string_printf(a, "version %s is as long as raylib_linux.rig's", version);
        }
        String copy = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(string_slice(committed, 0, vs)), version,
                                    STR_ARG(string_slice(committed, ve, committed.count - ve)));
        why = bindings_difference(a, "raylib_linux.rig", copy, committed);
        if (why.count) return string_printf(a, "with version %s on line 1: " STR_FMT, version, STR_ARG(why));
        if (!versioned.count) versioned = copy;
    }

    const char *arguments = "--target=x86_64-pc-linux-gnu";
    String argued = replace_all(a, committed, arguments, str("--target=x86_64-pc-linux-gnv"));
    if (string_eq(argued, committed)) return string_printf(a, "raylib_linux.rig has no %s", arguments);
    if (same_but_bindings_version(argued, committed)) return str("a changed clang arguments line passes");

    const char *words = "make them again";
    String misspelt = replace_all(a, committed, words, str("make them agian"));
    if (string_eq(misspelt, committed)) return string_printf(a, "raylib_linux.rig's first line has no \"%s\"", words);
    if (same_but_bindings_version(misspelt, committed)) return str("a changed byte after line 1's version passes");

    // Line 1 before the version counts too: with the version changed as
    // well, the header's name changed is the difference named, on line 1.
    const char *header = "Bindings of raylib.h";
    String renamed = replace_all(a, versioned, header, str("Bindings of raylib.g"));
    if (string_eq(renamed, versioned)) return string_printf(a, "raylib_linux.rig's first line has no \"%s\"", header);
    if (same_but_bindings_version(renamed, committed)) return str("a changed byte before line 1's version passes");
    bool exists = false;
    String first = line_of(committed, 0, &exists);
    String expected_first = string_printf(
        a, "modules/raylib/raylib_linux.rig line 1: expected \"" STR_FMT "\", got \"" STR_FMT "\"; run the commands in "
           "modules/raylib/README.md",
        STR_ARG(replace_all(a, first, header, str("Bindings of raylib.g"))), STR_ARG(first));
    why = bindings_difference(a, "raylib_linux.rig", renamed, committed);
    if (!string_eq(why, expected_first)) {
        return string_printf(a, "a changed header name's message is \"" STR_FMT "\", expected \"" STR_FMT "\"",
                             STR_ARG(why), STR_ARG(expected_first));
    }

    const char *line = "GetFileModTime :: (fileName: *u8) -> s64 #foreign raylib;";
    s64 at = find_from(committed, 0, str(line));
    if (at < 0) return string_printf(a, "raylib_linux.rig has no \"%s\"", line);
    String changed = replace_all(a, versioned, line, str("GetFileModTime :: (fileName: *u8) -> s32 #foreign raylib;"));
    if (same_but_bindings_version(changed, committed)) return str("a changed GetFileModTime passes");
    s64 number = 1;
    for (s64 i = 0; i < at; i++) number += committed.data[i] == '\n';
    String expected = string_printf(a,
                                    "modules/raylib/raylib_linux.rig line %lld: expected \"GetFileModTime :: (fileName: "
                                    "*u8) -> s32 #foreign raylib;\", got \"%s\"; run the commands in "
                                    "modules/raylib/README.md",
                                    (long long)number, line);
    why = bindings_difference(a, "raylib_linux.rig", changed, committed);
    if (!string_eq(why, expected)) {
        return string_printf(a, "a changed GetFileModTime's message is \"" STR_FMT "\", expected \"" STR_FMT "\"",
                             STR_ARG(why), STR_ARG(expected));
    }
    return {};
}

// Whether RIG_RAYLIB_TESTS says a raylib program that can't be tested here
// fails the tests (raylib_gate).
static bool raylib_required() {
    const char *value = getenv("RIG_RAYLIB_TESTS");
    return value && strcmp(value, "required") == 0;
}

// The host's files of raylib's library in modules/raylib/lib, the dynamic
// one first, and the script that builds them there in a checkout (git
// ignores lib/); and the name the dynamic one has when rig build
// --dynamic raylib copies it next to a program: its SONAME on Linux,
// raylib's API version (spec 10.11).
#ifdef _WIN32
static const char *RAYLIB_FILES[] = {"raylib.dll", "raylib.lib"};
static const char *RAYLIB_SCRIPT = "scripts\\get_raylib.bat";
static const char *RAYLIB_COPIED = "raylib.dll";
// The DLLs raylib.dll imports, exactly (raylib_library_test), and so all a
// raylib program linked statically may import (raylib_program_links_test):
// the system's and the C runtime's.
static const char *RAYLIB_DLL_IMPORTS[] = {"gdi32.dll",   "winmm.dll",    "user32.dll",
                                           "shell32.dll", "ucrtbase.dll", "kernel32.dll"};
#elif defined(__APPLE__)
static const char *RAYLIB_FILES[] = {"libraylib.dylib", "libraylib.a"};
static const char *RAYLIB_SCRIPT = "scripts/get_raylib.sh";
static const char *RAYLIB_COPIED = "libraylib.dylib";
// The frameworks module.rig declares, by the names libraylib.dylib and a
// raylib program need them by.
static const char *RAYLIB_FRAMEWORKS[] = {"/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa",
                                          "/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit",
                                          "/System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore",
                                          "/System/Library/Frameworks/CoreVideo.framework/Versions/A/CoreVideo",
                                          "/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL"};
#else
static const char *RAYLIB_FILES[] = {"libraylib.so", "libraylib.a"};
static const char *RAYLIB_SCRIPT = "scripts/get_raylib.sh";
static const char *RAYLIB_COPIED = "libraylib.so.620";
#endif

// How many elements the array `array` has, so a count passed beside it
// can't go stale when an element is added.
template <typename T, size_t N>
static constexpr s64 count_of(T (&)[N]) {
    return (s64)N;
}

// The little-endian u16, u32 or u64 at `at` in `bytes`, as a PE file's and
// an x86-64 ELF file's fields are, or 0 past its end; read byte by byte,
// whatever the host's order. Windows' checks read no u64. The same as
// tests/unit/test_link.cpp's, which the runner doesn't include.
static u64 le_u16(String bytes, u64 at) {
    if (at + 2 > (u64)bytes.count) return 0;
    return (u64)bytes.data[at] | (u64)bytes.data[at + 1] << 8;
}
static u64 le_u32(String bytes, u64 at) {
    if (at + 4 > (u64)bytes.count) return 0;
    return le_u16(bytes, at) | le_u16(bytes, at + 2) << 16;
}
[[maybe_unused]] static u64 le_u64(String bytes, u64 at) {
    if (at + 8 > (u64)bytes.count) return 0;
    return le_u32(bytes, at) | le_u32(bytes, at + 4) << 32;
}

// The zero-ended string at `at` in `bytes`, without its zero, or an empty
// one past its end: a DLL's name in a PE file, a library's in an ELF one.
[[maybe_unused]] static String zero_ended_string(String bytes, u64 at) {
    if (at >= (u64)bytes.count) return {};
    s64 count = 0;
    while ((s64)at + count < bytes.count && bytes.data[at + count]) count++;
    return {bytes.data + at, count};
}

#ifdef _WIN32
// The file offset of `rva` in a PE file whose section table, of `sections`
// 40-byte entries, is at `table`, or 0 when no section holds it: the
// section's file offset (at 20) plus how far past its virtual address (at
// 12) the RVA is, within the larger of its sizes in memory (at 8) and in
// the file (at 16). tests/unit/test_link.cpp's twin.
static u64 pe_offset_of(String bytes, u64 table, u32 sections, u32 rva) {
    for (u32 i = 0; i < sections; i++) {
        u64 section = table + 40 * (u64)i;
        u32 address = (u32)le_u32(bytes, section + 12);
        u32 size = (u32)le_u32(bytes, section + 8);
        if (size < le_u32(bytes, section + 16)) size = (u32)le_u32(bytes, section + 16);
        if (rva >= address && rva - address < size) return rva - address + le_u32(bytes, section + 20);
    }
    return 0;
}

// The names of the DLLs a PE32+ file, a program or a DLL, imports, in its
// import directory's order, read from the file's bytes, as
// tests/unit/test_link.cpp's imported_dlls reads them. The DOS header's
// e_lfanew (at 0x3C) is where the PE signature is; the 20-byte file header
// after it says how many sections there are and how long the optional
// header is, which follows it; the optional header's second data directory
// (at 120 in a PE32+ one) is the import directory, an RVA, which the
// section table, after the optional header, turns into a place in the file
// (pe_offset_of). The import directory is a list of 20-byte descriptors,
// each naming its DLL by the RVA at 12, up to one that is all zero. False
// when the file can't be read or isn't a PE32+ one.
static bool imported_dlls(Arena *a, String path, Array<String> *names) {
    String bytes = {};
    if (!os_read_file(a, path, &bytes)) return false;
    u64 pe = le_u32(bytes, 0x3C);
    if (le_u32(bytes, pe) != 0x00004550) return false;  // "PE\0\0"
    u32 sections = (u32)le_u16(bytes, pe + 6);
    u64 optional = pe + 24;
    if (le_u16(bytes, optional) != 0x20B) return false;  // PE32+
    u32 imports = (u32)le_u32(bytes, optional + 120);
    u64 table = optional + le_u16(bytes, pe + 20);
    u64 descriptor = imports ? pe_offset_of(bytes, table, sections, imports) : 0;
    while (descriptor && descriptor + 20 <= (u64)bytes.count) {
        u32 name = (u32)le_u32(bytes, descriptor + 12);
        if (!name) break;
        u64 at = pe_offset_of(bytes, table, sections, name);
        if (!at) break;
        array_add(names, zero_ended_string(bytes, at));
        descriptor += 20;
    }
    return true;
}

// The RVAs of the thread-local storage directory and the load
// configuration of the PE32+ file at `path` in *tls and *load_config, 0 for
// one it hasn't: the optional header's tenth and eleventh data directories
// (at 184 and 192), when its count of them (at 108) has them. False when
// the file can't be read or isn't a PE32+ one (imported_dlls).
static bool pe_directories(Arena *a, String path, u32 *tls, u32 *load_config) {
    *tls = *load_config = 0;
    String bytes = {};
    if (!os_read_file(a, path, &bytes)) return false;
    u64 pe = le_u32(bytes, 0x3C);
    if (le_u32(bytes, pe) != 0x00004550) return false;  // "PE\0\0"
    u64 optional = pe + 24;
    if (le_u16(bytes, optional) != 0x20B) return false;  // PE32+
    u64 directories = le_u32(bytes, optional + 108);
    if (directories > 9) *tls = (u32)le_u32(bytes, optional + 184);
    if (directories > 10) *load_config = (u32)le_u32(bytes, optional + 192);
    return true;
}

#else
#ifdef __APPLE__
// The install name of the dylib at `path` ({} for a program, which has
// none) and the libraries it needs, its own name not among them, as Apple's
// otool lists them: -D prints "PATH:" and the install name on a line of its
// own, and -L "PATH:" and then a line for each library, "\tNAME
// (compatibility version ...)", a dylib's own name first. {}, or why otool
// can't say, `what` being the file in the message.
static String macho_libraries(Arena *a, String path, const char *what, String *install_name, Array<String> *needed) {
    *install_name = {};
    const char *options[] = {"-D", "-L"};
    for (const char *option : options) {
        Array<String> argv = {};
        array_add(&argv, str("/usr/bin/otool"));
        array_add(&argv, str(option));
        array_add(&argv, path);
        Process_Result r = {};
        String why = {};
        bool started = run(a, argv, {}, &r, &why);
        array_free(&argv);
        if (!started) return why;
        if (r.exit_code != 0) {
            return string_printf(a, "otool %s can't read %s: " STR_FMT, option, what, STR_ARG(r.err));
        }
        s64 at = 0, line = 0;
        while (at < r.out.count) {
            s64 end = at;
            while (end < r.out.count && r.out.data[end] != '\n') end++;
            String text = string_slice(r.out, at, end - at);
            at = end + 1;
            if (line++ == 0) continue;  // "PATH:"
            if (option[1] == 'D') {
                *install_name = text;
                continue;
            }
            if (!starts_with(text, "\t")) continue;
            s64 name_end = 1;
            while (name_end < text.count && text.data[name_end] != ' ') name_end++;
            String name = string_slice(text, 1, name_end - 1);
            if (!string_eq(name, *install_name)) array_add(needed, name);
        }
    }
    return {};
}
#else
// The SONAME and the NEEDED names of the ELF file at `path`, a 64-bit
// little-endian one (x86-64's), in *soname ({} without one) and *needed,
// in the dynamic section's order: as src/library.cpp's elf_soname reads the
// SONAME, adding DT_NEEDED's entries. The program headers (where e_phoff,
// at 32, says, e_phnum of them, at 56, each e_phentsize bytes, at 54) give
// the dynamic section's place (PT_DYNAMIC's offset at 8 and size at 32),
// whose 16-byte entries, a tag and a value, end at DT_NULL. DT_STRTAB's
// value is the string table's address, which the PT_LOAD mapping it (its
// offset at 8, address at 16, size in the file at 32) turns into a place in
// the file; DT_SONAME's and DT_NEEDED's are names' places in that table.
// False when the file can't be read, isn't such an ELF file, or has no
// dynamic section or string table. The constants are named ELF_* as
// src/library.cpp names them, since <elf.h>, which a Linux build may
// include, has macros of the plain names.
static bool elf_dynamic_names(Arena *a, String path, String *soname, Array<String> *needed) {
    const u64 ELF_PT_LOAD = 1, ELF_PT_DYNAMIC = 2, ELF_DT_NULL = 0, ELF_DT_NEEDED = 1, ELF_DT_STRTAB = 5,
              ELF_DT_SONAME = 14;
    *soname = {};
    String bytes = {};
    if (!os_read_file(a, path, &bytes)) return false;
    if (bytes.count < 64 || memcmp(bytes.data, "\x7f" "ELF", 4) != 0 || bytes.data[4] != 2 || bytes.data[5] != 1) {
        return false;
    }
    u64 headers = le_u64(bytes, 32), header_size = le_u16(bytes, 54), header_count = le_u16(bytes, 56);
    if (headers > (u64)bytes.count || header_size < 56) return false;
    u64 dynamic = 0, dynamic_size = 0;
    for (u64 i = 0; i < header_count && !dynamic; i++) {
        u64 at = headers + header_size * i;
        if (le_u32(bytes, at) != ELF_PT_DYNAMIC) continue;
        dynamic = le_u64(bytes, at + 8);
        dynamic_size = le_u64(bytes, at + 32);
    }
    if (!dynamic || dynamic > (u64)bytes.count) return false;
    u64 strtab = 0, soname_at = 0;
    bool has_soname = false;
    Array<u64> needed_at = {};
    for (u64 entry = 0; entry + 16 <= dynamic_size && dynamic + entry + 16 <= (u64)bytes.count; entry += 16) {
        u64 tag = le_u64(bytes, dynamic + entry), value = le_u64(bytes, dynamic + entry + 8);
        if (tag == ELF_DT_NULL) break;
        if (tag == ELF_DT_STRTAB) strtab = value;
        if (tag == ELF_DT_NEEDED) array_add(&needed_at, value);
        if (tag == ELF_DT_SONAME) {
            soname_at = value;
            has_soname = true;
        }
    }
    u64 table = 0;
    for (u64 i = 0; i < header_count && !table; i++) {
        u64 at = headers + header_size * i;
        u64 offset = le_u64(bytes, at + 8), address = le_u64(bytes, at + 16), size = le_u64(bytes, at + 32);
        if (le_u32(bytes, at) != ELF_PT_LOAD || strtab < address || strtab - address >= size) continue;
        table = strtab - address + offset;
    }
    if (table && table < (u64)bytes.count) {
        // Each place is the file's at most, so the sums can't wrap.
        for (s64 i = 0; i < needed_at.count; i++) {
            if (needed_at[i] < (u64)bytes.count) array_add(needed, zero_ended_string(bytes, table + needed_at[i]));
        }
        if (has_soname && soname_at < (u64)bytes.count) *soname = zero_ended_string(bytes, table + soname_at);
    }
    array_free(&needed_at);
    return table != 0;
}

// Why the ELF file at `path`, `what` in the message, can't be read for its
// names (elf_dynamic_names), or {} when it can, its SONAME then in *soname
// and its NEEDED in *needed.
static String read_elf_names(Arena *a, String path, const char *what, String *soname, Array<String> *needed) {
    if (elf_dynamic_names(a, path, soname, needed)) return {};
    return string_printf(a, "%s can't be read as a 64-bit ELF file with a dynamic section", what);
}
#endif

// The directories glibc is looked for in, those of src/link.cpp's
// linux_libc_candidates (spec 10.6), where #system_library looks.
[[maybe_unused]] static const char *SYSTEM_LIBRARY_DIRECTORIES[] = {
    "/usr/lib/x86_64-linux-gnu", "/usr/lib64", "/usr/lib", "/lib/x86_64-linux-gnu", "/lib64"};

// Whether the library NAME is in one of the `count` `directories` as rig's
// #system_library finds it (src/library.h's system_library_find):
// libNAME.so, or libNAME.so.N, N digits alone, that is a file, a symbolic
// link being followed, so a dangling one or a directory by that name isn't
// the library. The runner doesn't include src/library.cpp, whose
// library_host_rules needs link.cpp, and with it the linker's functions,
// which the runner would leave unused.
static bool system_library_here(Arena *a, const char *name, const char *const *directories, s64 count) {
    String plain = string_printf(a, "lib%s.so", name);
    bool found = false;
    for (s64 d = 0; d < count && !found; d++) {
        String directory = str(directories[d]);
        Array<String> names = {};
        if (os_list_directory(a, directory, &names)) {
            for (s64 i = 0; i < names.count && !found; i++) {
                String n = names[i];
                if (n.count < plain.count || memcmp(n.data, plain.data, (size_t)plain.count) != 0) continue;
                bool numbered = n.count > plain.count + 1 && n.data[plain.count] == '.';
                for (s64 j = plain.count + 1; j < n.count && numbered; j++) {
                    numbered = n.data[j] >= '0' && n.data[j] <= '9';
                }
                found = (n.count == plain.count || numbered) && os_is_file(path_join(a, directory, n));
            }
        }
        array_free(&names);
    }
    return found;
}

// system_library_here's own check, in .build/tests/system_library_here: a
// file named libplain.so is found, and a link libnumbered.so.6 to the file
// libnumbered.so.6.0.1; a libgone.so and libgone.so.1 that are dangling
// links aren't, nor a libdir.so and libdir.so.2 that are directories, nor
// the files libversioned.so.1.7.0, libletters.so.x and libletters.so12,
// whose names past libNAME.so aren't '.' and digits alone (with no
// libversioned.so.1 beside it, as a libGL.so.1.7.0 can be), as rig's
// system_library_find takes none of those.
static String system_library_here_test(Arena *a) {
    const char *directory = ".build/tests/system_library_here";
    String dir = str(directory);
    os_remove_tree(dir);
    bool made = os_make_directories(path_join(a, dir, str("libdir.so"))) &&
                os_make_directories(path_join(a, dir, str("libdir.so.2"))) &&
                os_write_file(path_join(a, dir, str("libplain.so")), {}) &&
                os_write_file(path_join(a, dir, str("libnumbered.so.6.0.1")), {}) &&
                os_write_file(path_join(a, dir, str("libversioned.so.1.7.0")), {}) &&
                os_write_file(path_join(a, dir, str("libletters.so.x")), {}) &&
                os_write_file(path_join(a, dir, str("libletters.so12")), {});
    const char *links[][2] = {
        {"libnumbered.so.6", "libnumbered.so.6.0.1"}, {"libgone.so", "nowhere"}, {"libgone.so.1", "nowhere"}};
    for (s64 i = 0; i < 3 && made; i++) {
        made = symlink(links[i][1], string_cstr(a, path_join(a, dir, str(links[i][0])))) == 0;
    }
    if (!made) return string_printf(a, "couldn't make " STR_FMT "'s files", STR_ARG(dir));
    const char *found[] = {"plain", "numbered"}, *not_found[] = {"gone", "dir", "versioned", "letters"};
    for (const char *name : found) {
        if (!system_library_here(a, name, &directory, 1)) return string_printf(a, "lib%s isn't found", name);
    }
    for (const char *name : not_found) {
        if (system_library_here(a, name, &directory, 1)) return string_printf(a, "lib%s is found", name);
    }
    return {};
}

// Why Mesa can't draw a window here with llvmpipe, as raylib_variables_set
// asks it to, or {} when it can: glvnd's libGL, told to by
// __GLX_VENDOR_LIBRARY_NAME=mesa, loads Mesa's GLX, libGLX_mesa.so.0,
// which loads its software renderer, dri/swrast_dri.so (since Mesa 24.2 a
// stub, llvmpipe being in the libgallium libGLX_mesa needs), each a file
// in one of the `count` `directories`. Without them glvnd takes the X
// server's OpenGL, whose renderer isn't llvmpipe, and tests/raylib/window
// would fail on a machine that can't draw it, not be skipped.
static String mesa_unavailable(Arena *a, const char *const *directories, s64 count) {
    bool glx = false, swrast = false;
    for (s64 d = 0; d < count; d++) {
        String directory = str(directories[d]);
        glx = glx || os_is_file(path_join(a, directory, str("libGLX_mesa.so.0")));
        swrast = swrast || os_is_file(path_join(a, path_join(a, directory, str("dri")), str("swrast_dri.so")));
    }
    if (glx && swrast) return {};
    return str("there's no Mesa GLX here (libGLX_mesa.so.0 and dri/swrast_dri.so), whose llvmpipe draws the window; "
               "on Debian and Ubuntu: sudo apt install libglx-mesa0 libgl1-mesa-dri");
}

// mesa_unavailable's own check, in .build/tests/mesa_here: Mesa isn't
// found there with neither file, with libGLX_mesa.so.0 alone, or with
// dri/swrast_dri.so alone, and is with both.
static String mesa_unavailable_test(Arena *a) {
    const char *directory = ".build/tests/mesa_here";
    String dir = str(directory);
    String glx = path_join(a, dir, str("libGLX_mesa.so.0"));
    String swrast = path_join(a, path_join(a, dir, str("dri")), str("swrast_dri.so"));
    os_remove_tree(dir);
    if (!os_make_directories(path_join(a, dir, str("dri")))) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    if (!mesa_unavailable(a, &directory, 1).count) return str("Mesa is found with neither file");
    if (!os_write_file(swrast, {})) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(swrast));
    if (!mesa_unavailable(a, &directory, 1).count) return str("Mesa is found with dri/swrast_dri.so alone");
    if (!os_write_file(glx, {})) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(glx));
    if (mesa_unavailable(a, &directory, 1).count) return str("Mesa isn't found with both files");
    os_remove_tree(swrast);
    if (!mesa_unavailable(a, &directory, 1).count) return str("Mesa is found with libGLX_mesa.so.0 alone");
    return {};
}
#endif

// Why a raylib program can't be built and run here, or {} when it can:
// modules/raylib/lib (rig_modules') without the host's two files, which a
// checkout has only once scripts/get_raylib.bat or get_raylib.sh has built
// them, and the message names that script; and on Linux, a system without
// libX11 or libGL, as CI's debian:stable-slim run is, which a static
// raylib links (module.rig's #system_library) and a window loads. macOS has
// the frameworks always.
static String raylib_unavailable(Arena *a) {
    String lib = path_join(a, path_join(a, rig_modules, str("raylib")), str("lib"));
    for (const char *file : RAYLIB_FILES) {
        if (!os_is_file(path_join(a, lib, str(file)))) {
            return string_printf(a, "modules/raylib/lib has no %s; run %s", file, RAYLIB_SCRIPT);
        }
    }
#if !defined(_WIN32) && !defined(__APPLE__)
    const char *systems[] = {"X11", "GL"};
    for (const char *name : systems) {
        if (!system_library_here(a, name, SYSTEM_LIBRARY_DIRECTORIES, count_of(SYSTEM_LIBRARY_DIRECTORIES))) {
            return string_printf(a, "there's no system library '%s' here (raylib needs X11 and GL)", name);
        }
    }
#endif
    return {};
}

// Mesa's two files of its OpenGL for Windows, which scripts\get_mesa.bat
// puts in RIG_MESA_DIR or deps\mesa-windows: opengl32.dll, which Windows
// loads from a program's directory before System32's, opengl32.dll not
// being one of the DLLs it always takes from there (KnownDLLs), and
// libgallium_wgl.dll, its renderers, llvmpipe among them, which
// opengl32.dll loads from beside itself. Named on both hosts, as
// raylib_program_test copies them on either when it's given a directory.
static const char *MESA_FILES[] = {"opengl32.dll", "libgallium_wgl.dll"};

#ifdef __APPLE__
// Why no window can open on a Mac with `count` displays, asleep[i] whether
// each is asleep, or {} when one can: GLFW's InitWindow looks for a monitor
// and passes over a display that's asleep, so with none awake it fails. An
// SSH session has the displays of the user logged in at the screen, locked
// or not, and none with nobody logged in.
static String displays_unavailable(const bool *asleep, s64 count) {
    if (!count) return str("there's no display here: a window needs a user logged in at the Mac's screen");
    for (s64 i = 0; i < count; i++) {
        if (!asleep[i]) return {};
    }
    return str("every display is asleep; wake one and run the tests again, or set RIG_RAYLIB_TESTS=required, "
               "which wakes it");
}

// displays_unavailable's own check: no display, and every one asleep, are
// each said, and one awake is enough, whichever it is.
static String displays_unavailable_test() {
    bool asleep[] = {true, true}, second[] = {true, false}, first[] = {false, true};
    if (!starts_with(displays_unavailable(asleep, 0), "there's no display here")) {
        return str("no display isn't said");
    }
    for (s64 count = 1; count <= 2; count++) {
        if (!starts_with(displays_unavailable(asleep, count), "every display is asleep")) {
            return str("displays that are all asleep aren't said");
        }
    }
    if (displays_unavailable(first, 1).count) return str("one display, awake, isn't enough");
    if (displays_unavailable(first, 2).count) return str("the first of two displays awake isn't enough");
    if (displays_unavailable(second, 2).count) return str("the second of two displays awake isn't enough");
    return {};
}

// displays_unavailable of this Mac's displays as they are, asked of
// CoreGraphics, which is loaded here since the runner links only libSystem.
static String macos_displays_now(Arena *a) {
    void *graphics = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_LAZY);
    if (!graphics) return string_printf(a, "CoreGraphics can't be loaded: %s", dlerror());
    auto online = (s32 (*)(u32, u32 *, u32 *))dlsym(graphics, "CGGetOnlineDisplayList");
    auto is_asleep = (u32 (*)(u32))dlsym(graphics, "CGDisplayIsAsleep");
    if (!online || !is_asleep) return str("CoreGraphics has no CGGetOnlineDisplayList or CGDisplayIsAsleep");
    u32 displays[16] = {}, count = 0;
    s32 error = online(16, displays, &count);
    if (error) {
        return string_printf(a,
                             "CGGetOnlineDisplayList failed with %d; a window needs a user logged in at the Mac's "
                             "screen",
                             error);
    }
    bool asleep[16] = {};
    for (u32 i = 0; i < count; i++) asleep[i] = is_asleep(displays[i]) != 0;
    return displays_unavailable(asleep, count);
}

// macos_displays_now's answer; but when the raylib programs are required
// (raylib_required) and no display is awake, only once caffeinate has been
// asked to wake them, as a key press would, and has had 2 seconds to. It's
// done here, just before the window, as a locked Mac turns its display off
// again 30 seconds later whatever caffeinate was asked for, so a display
// woken before the tests start is asleep by the time the window opens.
static String macos_displays_unavailable(Arena *a) {
    String why = macos_displays_now(a);
    if (!why.count || !raylib_required()) return why;
    Array<String> argv = {};
    array_add(&argv, str("/usr/bin/caffeinate"));
    array_add(&argv, str("-u"));
    array_add(&argv, str("-t"));
    array_add(&argv, str("2"));
    Process_Result woken = {};
    String failed = {};
    bool started = run(a, argv, {}, &woken, &failed);
    array_free(&argv);
    if (!started) return string_printf(a, STR_FMT " (" STR_FMT ")", STR_ARG(why), STR_ARG(failed));
    return macos_displays_now(a);
}

// Why no raylib window can open on this Mac when it has no OpenGL of the
// kind `attributes` asks for (CGLChoosePixelFormat's, ended by 0), or {}.
// Only macOS's own answer that it has none counts, either no format or
// kCGLBadPixelFormat, as GitHub's virtual Macs give; with any other failure
// the window is tried, and fails for itself. OpenGL.framework is loaded
// here since the runner links only libSystem.
static String macos_opengl_unavailable(const s32 *attributes) {
    const s32 BAD_PIXEL_FORMAT = 10002;  // kCGLBadPixelFormat
    void *opengl = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY);
    if (!opengl) return {};
    auto choose = (s32 (*)(const s32 *, void **, s32 *))dlsym(opengl, "CGLChoosePixelFormat");
    auto destroy = (s32 (*)(void *))dlsym(opengl, "CGLDestroyPixelFormat");
    if (!choose || !destroy) return {};
    void *format = nullptr;
    s32 count = 0;
    s32 error = choose(attributes, &format, &count);
    if (format) destroy(format);
    if (format || (error && error != BAD_PIXEL_FORMAT)) return {};
    return str("this Mac has no OpenGL 3.2 drawn by a GPU, which raylib's window needs");
}

// What GLFW asks of macOS for raylib's window: OpenGL's 3.2 core profile
// (kCGLPFAOpenGLProfile, kCGLOGLPVersion_3_2_Core), drawn by the GPU
// (kCGLPFAAccelerated).
static const s32 MACOS_WINDOW_OPENGL[] = {73, 99, 0x3200, 0};

// macos_opengl_unavailable's own check: a renderer no Mac has
// (kCGLPFARendererID, 1) is said to be missing, and an attribute that isn't
// one, another failure, isn't.
static String macos_opengl_unavailable_test() {
    const s32 no_renderer[] = {70, 1, 0}, no_attribute[] = {9999, 0};
    if (!macos_opengl_unavailable(no_renderer).count) return str("a renderer no Mac has isn't said to be missing");
    if (macos_opengl_unavailable(no_attribute).count) return str("an unknown attribute is said to be no OpenGL");
    return {};
}
#endif

// Why a raylib program that opens a window can't open it here, or {} when
// it can, once raylib_unavailable has found nothing missing. On Linux the
// window needs an X server, which a non-empty DISPLAY names: Xvfb's under
// xvfb-run, as CI runs the tests, or WSLg's, which WSL sets itself, and
// the system's Mesa, whose llvmpipe draws its OpenGL (GALLIUM_DRIVER,
// LIBGL_ALWAYS_SOFTWARE and __GLX_VENDOR_LIBRARY_NAME, raylib_variables_set):
// libGLX_mesa.so.0 and dri/swrast_dri.so (mesa_unavailable); *mesa is {}.
// On Windows it needs Mesa's two files (MESA_FILES) in RIG_MESA_DIR, or
// else, when that's unset or empty, deps\mesa-windows, from the current
// directory, the checkout's root, as get_mesa.bat's default is: *mesa is
// then that directory, absolute, from which raylib_program_test copies them
// beside the program, so the window draws on the CPU however the machine's
// own OpenGL is, or whether it has one. On macOS, which draws with its own
// OpenGL, it needs a display that's awake (displays_unavailable).
static String display_unavailable(Arena *a, String *mesa) {
    *mesa = {};
#ifdef _WIN32
    String dir = {};
    if (!os_environment(a, str("RIG_MESA_DIR"), &dir) || !dir.count) dir = str("deps\\mesa-windows");
    dir = path_absolute(a, os_current_directory(a), dir, true);
    for (const char *file : MESA_FILES) {
        if (!os_is_file(path_join(a, dir, str(file)))) {
            return string_printf(a, "there's no Mesa in " STR_FMT "; run scripts\\get_mesa.bat", STR_ARG(dir));
        }
    }
    *mesa = dir;
#elif defined(__APPLE__)
    return macos_displays_unavailable(a);
#else
    const char *display = getenv("DISPLAY");
    if (!display || !*display) return str("DISPLAY isn't set; run the tests under xvfb-run");
    String why = mesa_unavailable(a, SYSTEM_LIBRARY_DIRECTORIES, count_of(SYSTEM_LIBRARY_DIRECTORIES));
    if (why.count) return why;
#endif
    return {};
}

// The raylib program tests/raylib/NAME, which can't be tested here for the
// reason `why` (raylib_unavailable, display_unavailable): a failure, `WHY
// (RIG_RAYLIB_TESTS is required)`, when RIG_RAYLIB_TESTS is "required";
// otherwise said as SKIP and counted, as a network case is without
// RIG_NETWORK_TESTS, so a checkout where get_raylib (or get_mesa) hasn't
// run passes.
static void raylib_gate(Arena *a, Job *job, const char *name, String why) {
    if (!raylib_required()) {
        job_skip(job, string_printf(a, "tests/raylib/%s: " STR_FMT, name, STR_ARG(why)));
        return;
    }
    job_report(job, string_printf(a, STR_FMT " (RIG_RAYLIB_TESTS is required)", STR_ARG(why)));
}

// Whether `name`, a library's name as a program or library names it, is
// `wanted`: on Windows with case ignored, as Windows finds a DLL whatever
// its case, so lld-link's KERNEL32.dll is kernel32.dll; on Linux exactly.
static bool same_library_name(String name, const char *wanted) {
    s64 n = (s64)strlen(wanted);
    if (name.count != n) return false;
    for (s64 i = 0; i < n; i++) {
        u8 c = name.data[i], w = (u8)wanted[i];
        if (HOST_IS_WINDOWS && c >= 'A' && c <= 'Z') c = (u8)(c - 'A' + 'a');
        if (HOST_IS_WINDOWS && w >= 'A' && w <= 'Z') w = (u8)(w - 'A' + 'a');
        if (c != w) return false;
    }
    return true;
}

// Why `names`, the libraries `what` links to (a PE file's imported DLLs, an
// ELF file's NEEDED), holds one not among the `count` of `allowed`, or
// lacks one of the first `required` of them; {} when it doesn't.
static String linked_names_test(Arena *a, Array<String> names, const char *what, const char *const *allowed, s64 count,
                                s64 required) {
    for (s64 i = 0; i < names.count; i++) {
        bool known = false;
        for (s64 k = 0; k < count; k++) known = known || same_library_name(names[i], allowed[k]);
        if (!known) return string_printf(a, "%s links to " STR_FMT, what, STR_ARG(names[i]));
    }
    for (s64 k = 0; k < required; k++) {
        bool there = false;
        for (s64 i = 0; i < names.count; i++) there = there || same_library_name(names[i], allowed[k]);
        if (!there) return string_printf(a, "%s doesn't link to %s", what, allowed[k]);
    }
    return {};
}

// Why the file at `path`, `what` in the message, a program or a library,
// links to a library not among the `count` of `allowed`, or doesn't link
// to each of the first `required` of them, or can't be read: the DLLs a PE
// file imports (imported_dlls), an ELF file's NEEDED (elf_dynamic_names).
// With `soname`, the ELF file's SONAME must be it. On macOS the names are
// otool's (macho_libraries), `soname` is the dylib's install name, and any
// other library of the system's is allowed, since Cocoa brings more, which
// ones being the SDK's to say. {} when none of that.
static String links_test(Arena *a, String path, const char *what, const char *const *allowed, s64 count,
                         s64 required, [[maybe_unused]] const char *soname) {
    Array<String> names = {};
    String why = {};
#ifdef _WIN32
    if (!imported_dlls(a, path, &names)) why = string_printf(a, "%s can't be read as a 64-bit Windows program", what);
#elif defined(__APPLE__)
    String install_name = {};
    Array<String> needed = {};
    why = macho_libraries(a, path, what, &install_name, &needed);
    if (!why.count && soname && !string_eq(install_name, str(soname))) {
        why = string_printf(a, "%s's install name is \"" STR_FMT "\", expected \"%s\"", what, STR_ARG(install_name),
                            soname);
    }
    for (s64 i = 0; i < needed.count; i++) {
        bool named = !starts_with(needed[i], "/System/Library/Frameworks/") && !starts_with(needed[i], "/usr/lib/");
        for (s64 k = 0; k < count; k++) named = named || string_eq(needed[i], str(allowed[k]));
        if (named) array_add(&names, needed[i]);
    }
    array_free(&needed);
#else
    String its_soname = {};
    why = read_elf_names(a, path, what, &its_soname, &names);
    if (!why.count && soname && !string_eq(its_soname, str(soname))) {
        why = string_printf(a, "%s's SONAME is \"" STR_FMT "\", expected \"%s\"", what, STR_ARG(its_soname), soname);
    }
#endif
    if (!why.count) why = linked_names_test(a, names, what, allowed, count, required);
    array_free(&names);
    return why;
}

// The library get_raylib built, read for what it links, so a broken build
// fails here and not only when someone looks: on Windows raylib.dll
// imports exactly gdi32, winmm, user32, shell32, ucrtbase and kernel32,
// the system's DLLs and the C runtime's, nothing of Visual Studio or the
// Windows SDK (spec 10.6), opengl32.dll being loaded by GLFW when a window
// opens; on Linux libraylib.so's SONAME is libraylib.so.620, and it needs
// exactly libX11.so.6, libm.so.6 and libc.so.6, libGL being loaded the same
// way; on macOS libraylib.dylib's install name is @rpath/libraylib.dylib,
// and it needs the five frameworks module.rig declares, and besides them
// only the system's. {} when that holds, otherwise why not.
static String raylib_library_test(Arena *a) {
    String lib = path_join(a, path_join(a, rig_modules, str("raylib")), str("lib"));
#ifdef _WIN32
    return links_test(a, path_join(a, lib, str("raylib.dll")), "modules/raylib/lib/raylib.dll", RAYLIB_DLL_IMPORTS,
                      count_of(RAYLIB_DLL_IMPORTS), count_of(RAYLIB_DLL_IMPORTS), nullptr);
#elif defined(__APPLE__)
    return links_test(a, path_join(a, lib, str("libraylib.dylib")), "modules/raylib/lib/libraylib.dylib",
                      RAYLIB_FRAMEWORKS, count_of(RAYLIB_FRAMEWORKS), count_of(RAYLIB_FRAMEWORKS),
                      "@rpath/libraylib.dylib");
#else
    const char *system[] = {"libX11.so.6", "libm.so.6", "libc.so.6"};
    return links_test(a, path_join(a, lib, str("libraylib.so")), "modules/raylib/lib/libraylib.so", system,
                      count_of(system), count_of(system), RAYLIB_COPIED);
#endif
}

// Why `program`, a raylib program's build, `what` in the message, links to
// what it mustn't, or not to what it must, or {}. Windows: linked
// statically, it imports none but raylib.dll's own (RAYLIB_DLL_IMPORTS),
// so nothing of Visual Studio or the Windows SDK; with --dynamic raylib,
// raylib.dll, and besides it none but the C runtime's ucrtbase and
// kernel32. Linux: linked statically it needs no libraylib, and with
// --dynamic raylib libraylib.so.620; either way it needs libGL.so.1 and
// libX11.so.6, as every system library module.rig declares is named (spec
// 10.11), though the program calls neither itself. Other names are
// allowed: only libraylib.so's own are pinned (raylib_library_test). macOS:
// either way it needs the five frameworks, as module.rig declares them, and
// linked statically no library but the system's, with --dynamic raylib
// @rpath/libraylib.dylib too.
static String raylib_program_links_test(Arena *a, String program, const char *what, bool dynamic) {
#ifdef _WIN32
    // raylib.dll first: the one of them the program must import.
    const char *shared[] = {"raylib.dll", "ucrtbase.dll", "kernel32.dll"};
    if (!dynamic) return links_test(a, program, what, RAYLIB_DLL_IMPORTS, count_of(RAYLIB_DLL_IMPORTS), 0, nullptr);
    return links_test(a, program, what, shared, count_of(shared), 1, nullptr);
#elif defined(__APPLE__)
    const char *names[count_of(RAYLIB_FRAMEWORKS) + 1] = {};
    for (s64 i = 0; i < count_of(RAYLIB_FRAMEWORKS); i++) names[i] = RAYLIB_FRAMEWORKS[i];
    names[count_of(RAYLIB_FRAMEWORKS)] = "@rpath/libraylib.dylib";
    s64 count = count_of(RAYLIB_FRAMEWORKS) + (dynamic ? 1 : 0);
    return links_test(a, program, what, names, count, count, nullptr);
#else
    String soname = {};
    Array<String> names = {};
    String why = read_elf_names(a, program, what, &soname, &names);
    if (why.count) return why;
    bool shared = false, any = false, gl = false, x11 = false;
    for (s64 i = 0; i < names.count; i++) {
        shared = shared || string_eq(names[i], str(RAYLIB_COPIED));
        any = any || starts_with(names[i], "libraylib");
        gl = gl || string_eq(names[i], str("libGL.so.1"));
        x11 = x11 || string_eq(names[i], str("libX11.so.6"));
    }
    array_free(&names);
    if (dynamic && !shared) return string_printf(a, "%s doesn't link to %s", what, RAYLIB_COPIED);
    if (!dynamic && any) return string_printf(a, "%s links to a libraylib", what);
    if (!gl) return string_printf(a, "%s doesn't link to libGL.so.1", what);
    if (!x11) return string_printf(a, "%s doesn't link to libX11.so.6", what);
    return {};
#endif
}

// `list`, a test's failures so far, with `why` after them on a line of its
// own, indented as job_report indents the first.
static String with_failure(Arena *a, String list, String why) {
    if (!list.count) return why;
    return string_printf(a, STR_FMT "\n  " STR_FMT, STR_ARG(list), STR_ARG(why));
}

#ifdef __APPLE__
// The --dynamic raylib build in `dir`, the program `name` and
// libraylib.dylib, copied into `moved`, emptied first, and run from /: it
// must print `expected`, since it finds the dylib beside itself
// (@executable_path), not where it was built, nor in the current directory.
// `dir`'s own dylib is away while it runs, so that one can't be the one
// found, and is put back after, for the debugger's run of that build.
static String moved_program_test(Arena *a, String dir, String moved, const char *name, String expected) {
    os_remove_tree(moved);
    if (!os_make_directories(moved)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(moved), STR_ARG(os_error_message(a)));
    }
    String files[] = {str(name), str(RAYLIB_COPIED)};
    for (String file : files) {
        if (!copy_program(a, path_join(a, dir, file), path_join(a, moved, file))) {
            return string_printf(a, "couldn't copy " STR_FMT " to " STR_FMT ": " STR_FMT, STR_ARG(file), STR_ARG(moved),
                                 STR_ARG(os_error_message(a)));
        }
    }
    Array<String> argv = {};
    array_add(&argv, path_absolute(a, os_current_directory(a), path_join(a, moved, files[0]), HOST_IS_WINDOWS));
    Process_Result ran = {};
    String why = {};
    String built = path_join(a, dir, files[1]);
    os_remove_tree(built);
    if (os_file_exists(built)) return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(built));
    bool started = run(a, argv, str("/"), &ran, &why);
    array_free(&argv);
    if (!copy_program(a, path_join(a, moved, files[1]), built)) {
        return string_printf(a, "couldn't put " STR_FMT " back: " STR_FMT, STR_ARG(built),
                             STR_ARG(os_error_message(a)));
    }
    if (!started) return why;
    return expect_result(a, "the --dynamic raylib program, moved,", &ran, 0, expected, {});
}
#endif

// A raylib program, tests/raylib/NAME.rig, once raylib_unavailable (and,
// for a window, display_unavailable) has found nothing missing. raylib's
// own library is read first (raylib_library_test). Then rig check of the
// program must print nothing and exit 0.
//
// Then it's built twice, `RIG build tests/raylib/NAME.rig -o DIR/NAME
// --quiet`, DIR being .build/tests/raylib/NAME/static, then
// .build/tests/raylib/NAME/dynamic with --dynamic raylib. Each directory is
// emptied and made first (rig would make it, but a last run's files would
// stay in it), and each program has its own two, as a window program has
// Mesa's DLLs beside it, which a directory shared with the next program
// would leave there.
// Each build must exit 0 and print nothing, leave next to the program no
// dynamic library, or with --dynamic raylib exactly RAYLIB_COPIED, and
// link as raylib_program_links_test says. Then, given `mesa`, a directory
// holding Mesa's files (MESA_FILES), as display_unavailable gives one on
// Windows, they're copied next to the program; and the program, run by its
// absolute path, so only its own directory can hold its libraries, must
// print NAME.out, nothing on stderr, and exit 0, within TIMEOUT, so a
// window that hangs fails. On macOS the --dynamic raylib program must print
// the same moved to another directory with its dylib (moved_program_test).
//
// Unless the program opens a window (`window`), `UNIT_TESTS --interpret
// tests/raylib/NAME.rig` must print the same, its #run and main calling
// raylib through its dynamic library: a window would open in
// bin/unit-tests, beside which, on Windows, there's no Mesa. A run that
// went wrong doesn't stop the others, as each run should print the same,
// so each one's difference is said, and a build or check that fails after
// it is said below it. With debugger scripts, NAME.gdb, NAME.lldb and
// NAME.cdb, once
// every run has printed NAME.out, each build then runs under the host's
// debugger, what it prints held to the script's .expect, as a tests/debug
// program's is (run_under_debugger).
//
// {} when it all holds, otherwise why not, a line for each run that went
// wrong; with *debugger_skipped set when the debugger can't be started and
// isn't required, the rest being tested all the same.
static String raylib_program_test(Arena *a, String rig, String unit_tests, const char *name, bool window, String mesa,
                                  bool *debugger_skipped) {
    *debugger_skipped = false;
    String source = string_printf(a, "tests/raylib/%s.rig", name);
    String expected = {};
    String out_path = string_printf(a, "tests/raylib/%s.out", name);
    if (!os_read_file(a, out_path, &expected)) return string_printf(a, "no " STR_FMT, STR_ARG(out_path));

    // The debugger script, the host's of NAME.gdb, NAME.lldb and NAME.cdb,
    // when the program has any: one without the host's is an error, as a
    // tests/debug program's is.
    String script = {}, expected_debug = {};
    if (os_file_exists(string_printf(a, "tests/raylib/%s.gdb", name)) ||
        os_file_exists(string_printf(a, "tests/raylib/%s.lldb", name)) ||
        os_file_exists(string_printf(a, "tests/raylib/%s.cdb", name))) {
        script = string_printf(a, "tests/raylib/%s.%s", name, DEBUGGER);
        if (!os_file_exists(script)) {
            return string_printf(a, "no " STR_FMT ": a debugger test needs a script for each host's debugger",
                                 STR_ARG(script));
        }
        String why =
            read_debugger_expectations(a, string_printf(a, STR_FMT ".expect", STR_ARG(script)), &expected_debug);
        if (why.count) return why;
    }

    String why = raylib_library_test(a);
    if (why.count) return why;

    Process_Result checked = {};
    if (!run_check(a, rig, source, false, {}, {}, &checked, &why)) return why;
    why = expect_result(a, "rig check", &checked, 0, {}, {});
    if (why.count) return why;

    // The two builds, static then dynamic, each run; `wrong` gathers what
    // each run, and the interpreted one, got wrong.
    String programs[2] = {};
    String wrong = {};
    Array<String> argv = {};
    bool started = false;
    for (s64 k = 0; k < 2; k++) {
        bool dynamic = k == 1;
        const char *what = dynamic ? "the --dynamic raylib build" : "the static build";
        String dir = string_printf(a, ".build/tests/raylib/%s/%s", name, dynamic ? "dynamic" : "static");
        os_remove_tree(dir);
        if (os_file_exists(dir)) {
            return with_failure(a, wrong, string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir)));
        }
        if (!os_make_directories(dir)) {
            return with_failure(a, wrong,
                                string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir),
                                              STR_ARG(os_error_message(a))));
        }
        String program = string_printf(a, STR_FMT "/%s", STR_ARG(dir), name);
        argv = {};
        array_add(&argv, rig);
        array_add(&argv, str("build"));
        array_add(&argv, source);
        array_add(&argv, str("-o"));
        array_add(&argv, program);
        if (dynamic) {
            array_add(&argv, str("--dynamic"));
            array_add(&argv, str("raylib"));
        }
        array_add(&argv, str("--quiet"));
        Process_Result built = {};
        started = run(a, argv, {}, &built, &why);
        array_free(&argv);
        if (!started) return with_failure(a, wrong, why);
        why = expect_result(a, string_cstr(a, string_printf(a, "rig build (%s)", what)), &built, 0, {}, {});
        if (why.count) return with_failure(a, wrong, why);

        // The dynamic libraries next to the program: none, or the copy.
        Array<String> names = {};
        bool copied = false;
        if (!os_list_directory(a, dir, &names)) {
            why = string_printf(a, "can't list " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
        }
        for (s64 i = 0; i < names.count && !why.count; i++) {
            if (!is_dynamic_library_name(names[i])) continue;
            if (dynamic && string_eq(names[i], str(RAYLIB_COPIED))) {
                copied = true;
            } else {
                why = string_printf(a, "%s left " STR_FMT " next to the program", what, STR_ARG(names[i]));
            }
        }
        array_free(&names);
        if (!why.count && dynamic && !copied) {
            why = string_printf(a, "%s left no %s next to the program", what, RAYLIB_COPIED);
        }
        if (why.count) return with_failure(a, wrong, why);

        String executable = string_printf(a, STR_FMT "%s", STR_ARG(program), EXE);
        why = raylib_program_links_test(a, executable, string_cstr(a, string_printf(a, "%s's program", what)), dynamic);
        if (why.count) return with_failure(a, wrong, why);

        // Mesa's OpenGL beside the program, once what rig build left there
        // has been checked; copied as copy_program copies, in an arena of its
        // own, as libgallium_wgl.dll is tens of megabytes.
        for (const char *file : MESA_FILES) {
            if (!mesa.count) break;
            String from = path_join(a, mesa, str(file));
            if (!copy_program(a, from, path_join(a, dir, str(file)))) {
                return with_failure(a, wrong,
                                    string_printf(a, "couldn't copy " STR_FMT " next to the program: " STR_FMT,
                                                  STR_ARG(from), STR_ARG(os_error_message(a))));
            }
        }

        argv = {};
        array_add(&argv, path_absolute(a, os_current_directory(a), executable, HOST_IS_WINDOWS));
        Process_Result ran = {};
        started = run(a, argv, {}, &ran, &why);
        array_free(&argv);
        if (!started) {
            wrong = with_failure(a, wrong, why);
            continue;
        }
        why = expect_result(a, string_cstr(a, string_printf(a, "%s's program", what)), &ran, 0, expected, {});
        if (why.count) {
            wrong = with_failure(a, wrong, why);
        } else {
            programs[k] = executable;
        }
#ifdef __APPLE__
        if (dynamic) {
            why = moved_program_test(a, dir, string_printf(a, ".build/tests/raylib/%s/moved", name), name, expected);
            if (why.count) wrong = with_failure(a, wrong, why);
        }
#endif
    }

    // Interpreted, in INTERPRETED_TIMEOUT, as case_interpreted_test runs a
    // library case.
    if (!window) {
        argv = {};
        array_add(&argv, unit_tests);
        array_add(&argv, str("--interpret"));
        array_add(&argv, source);
        Process_Result ran = {};
        started = run_within(a, argv, {}, INTERPRETED_TIMEOUT, &ran, &why);
        array_free(&argv);
        if (started) why = expect_result(a, "unit-tests --interpret", &ran, 0, expected, {});
        if (why.count) wrong = with_failure(a, wrong, why);
    }
    if (wrong.count) return wrong;

    // Each build under the debugger; one that can't be started is said
    // once, by the caller.
    String here = os_current_directory(a);
    for (s64 k = 0; k < 2 && script.count; k++) {
        why = run_under_debugger(a, path_absolute(a, here, script, HOST_IS_WINDOWS),
                                 path_absolute(a, here, programs[k], HOST_IS_WINDOWS), expected_debug, {},
                                 debugger_skipped);
        if (*debugger_skipped) return why;
        if (why.count) {
            return string_printf(a, "the %s build under %s: " STR_FMT, k ? "--dynamic raylib" : "static", DEBUGGER,
                                 STR_ARG(why));
        }
    }
    return {};
}

// Every DIR/NAME.rig, each `RIG check DIR/NAME.rig`, which must print
// nothing and exit 0. {} when every one checks; otherwise the first that
// doesn't, and rig's diagnostic, or that DIR can't be listed or holds no
// .rig at all.
static String check_directory_programs(Arena *a, String rig, String dir) {
    Array<String> names = {};
    if (!os_list_directory(a, dir, &names)) {
        return string_printf(a, "can't list " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    String why = {};
    s64 checked = 0;
    for (s64 i = 0; i < names.count && !why.count; i++) {
        String name = names[i];
        if (!ends_with(name, ".rig")) continue;
        checked++;
        String file = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(name));
        Process_Result r = {};
        if (!run_check(a, rig, file, false, {}, {}, &r, &why)) break;
        why = expect_result(a, string_cstr(a, string_printf(a, "rig check " STR_FMT, STR_ARG(file))), &r, 0, {}, {});
    }
    array_free(&names);
    if (!why.count && !checked) return string_printf(a, STR_FMT " holds no .rig", STR_ARG(dir));
    return why;
}

// examples/'s programs, checked (check_directory_programs), so an example
// a change to rig breaks fails here. They're checked, never run:
// raylib_window loops until its window is closed. A check needs no
// library's files (spec 7.6, 10.11), so this runs on a checkout get_raylib
// hasn't been run in, and on a Linux without X11.
static String examples_test(Arena *a, String rig) {
    return check_directory_programs(a, rig, str("examples"));
}

// bench/'s programs, the benchmarks' driver and each pair's Rig side,
// checked (check_directory_programs), as examples/'s are, so that a change
// to rig or to Basic that breaks one fails here rather than at the next
// hand run. None is run, being minutes of work; but the driver's tests
// are, `RIG test bench/bench.rig` from the root, which must exit 0 and
// write nothing to stderr (what it prints isn't compared, so a test added
// there needs no change here). {} when all of that holds; otherwise the
// first that doesn't, and why.
static String bench_test(Arena *a, String rig) {
    String why = check_directory_programs(a, rig, str("bench"));
    if (why.count) return why;

    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("test"));
    array_add(&argv, str("bench/bench.rig"));
    Process_Result ran = {};
    bool started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (started && (ran.exit_code != 0 || ran.err.count)) {
        why = with_stderr(a,
                          string_printf(a, "rig test bench/bench.rig exited with " STR_FMT "; its stdout:\n" STR_FMT,
                                        STR_ARG(exit_code_text(a, ran.exit_code)), STR_ARG(ran.out)),
                          ran.err);
    }
    return why;
}

// raylib's system libraries are module.rig's own, #scope_module (spec
// 10.11), so a program that imports raylib doesn't see them: `RIG check
// .build/tests/raylib/scope.rig`, a program naming the host's gdi32, X11 or
// Cocoa
// after #import "raylib", must exit 1 and say that name is unknown. A
// check needs no library's files, so this runs whatever raylib_unavailable
// says. {} when it does, otherwise why not.
static String raylib_scope_test(Arena *a, String rig) {
    String dir = str(".build/tests/raylib");
    if (!os_make_directories(dir)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    const char *name = HOST_IS_WINDOWS ? "gdi32" : HOST_IS_MACOS ? "Cocoa" : "X11";
    String source = path_join(a, dir, str("scope.rig"));
    String text = string_printf(a, "#import \"raylib\";\n\nmain :: () {\n    x := %s;\n}\n", name);
    if (!os_write_file(source, text)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
    String expected = string_printf(a,
                                    STR_FMT ":4:10: error: unknown identifier '%s'\n"
                                            "        x := %s;\n"
                                            "             ^\n",
                                    STR_ARG(source), name, name);
    Process_Result checked = {};
    String why = {};
    if (!run_check(a, rig, source, false, {}, {}, &checked, &why)) return why;
    checked.err = normalise_newlines(a, checked.err);
    return expect_result(a, "rig check", &checked, 1, {}, expected);
}

// The clash modules/raylib/README.md's "With Basic" describes, and its
// fix, each checked as the README has them, which needs no library's files:
// `RIG check .build/tests/raylib/pi_clash.rig`, a program importing Basic
// and raylib that uses PI, must exit 1 and say that PI is both Basic's
// (modules/Basic/math.rig) and raylib's (the host's bindings file, line 28,
// as rig bindings writes raylib.h's PI there), and
// `RIG check .build/tests/raylib/pi_by_name.rig`, the README's program,
// which imports raylib by name as well and uses R.PI, must exit 0 and print
// nothing. So a change to either module's PI, or to how a program imports
// both, that leaves the README wrong fails here. {} when both hold,
// otherwise why not.
static String raylib_basic_pi_test(Arena *a, String rig) {
    String dir = str(".build/tests/raylib");
    if (!os_make_directories(dir)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    String clash = path_join(a, dir, str("pi_clash.rig"));
    const char *clash_text = "#import \"Basic\";\n#import \"raylib\";\n\nmain :: () {\n"
                             "    angle: float32 = PI / 4;\n    print(\"{}\\n\", angle);\n}\n";
    if (!os_write_file(clash, str(clash_text))) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(clash));
    const char *bindings = HOST_IS_WINDOWS ? "raylib_windows.rig"
                           : HOST_IS_MACOS ? "raylib_macos.rig"
                                           : "raylib_linux.rig";
    String expected = string_printf(a,
                                    STR_FMT ":5:22: error: 'PI' is both Basic's (at @MODULES@/Basic/math.rig:110:1) "
                                            "and raylib's (at @MODULES@/raylib/%s:28:1); import one by name, as in "
                                            "B :: #import \"Basic\";\n"
                                            "        angle: float32 = PI / 4;\n"
                                            "                         ^\n",
                                    STR_ARG(clash), bindings);
    Process_Result checked = {};
    String why = {};
    if (!run_check(a, rig, clash, false, {}, {}, &checked, &why)) return why;
    checked.err = with_module_placeholders(a, normalise_newlines(a, checked.err), rig_modules, rig_bin_modules, {});
    why = expect_result(a, "rig check (PI from both)", &checked, 1, {}, expected);
    if (why.count) return why;

    String by_name = path_join(a, dir, str("pi_by_name.rig"));
    const char *by_name_text = "#import \"Basic\";\n#import \"raylib\";\nR :: #import \"raylib\";\n\nmain :: () {\n"
                               "    angle: float32 = R.PI / 4;\n    print(\"{}\\n\", angle);\n}\n";
    if (!os_write_file(by_name, str(by_name_text))) {
        return string_printf(a, "couldn't write " STR_FMT, STR_ARG(by_name));
    }
    if (!run_check(a, rig, by_name, false, {}, {}, &checked, &why)) return why;
    return expect_result(a, "rig check (R.PI)", &checked, 0, {}, {});
}

// Each tests/raylib program's job first sets, for the programs it starts
// (variable_set), a software OpenGL, Mesa's llvmpipe
// (raylib_variables_set), so a window draws the same on any machine, a GPU
// or none:
// GALLIUM_DRIVER=llvmpipe, which on Windows keeps Mesa from taking the GPU
// through D3D12, on which tests/raylib/window was seen to die with
// 0x80070057 before it printed anything, and a program that only opened
// and closed a window to hang in CloseWindow (TIMEOUT bounds each run);
// and on Linux, LIBGL_ALWAYS_SOFTWARE=1, beside GALLIUM_DRIVER=llvmpipe,
// which replaces a GALLIUM_DRIVER of the user's own (d3d12 or zink, say)
// that Mesa would put before LIBGL_ALWAYS_SOFTWARE, so taking the GPU; and
// __GLX_VENDOR_LIBRARY_NAME=mesa, as libGL is glvnd's on most systems, which
// otherwise loads the OpenGL the X server names, NVIDIA's own on a desktop
// with its driver, which reads neither of Mesa's. On both,
// MESA_SHADER_CACHE_DISABLE=true, as Mesa otherwise keeps the shaders it
// compiled on disk, on Linux in the user's ~/.cache, which no test writes.
// They end with the job, so no other test's programs get them. macOS has no
// Mesa, and none is set there.
static void raylib_variables_set([[maybe_unused]] Arena *a) {
#ifndef __APPLE__
    variable_set(a, "GALLIUM_DRIVER", "llvmpipe");
    variable_set(a, "MESA_SHADER_CACHE_DISABLE", "true");
#ifndef _WIN32
    variable_set(a, "LIBGL_ALWAYS_SOFTWARE", "1");
    variable_set(a, "__GLX_VENDOR_LIBRARY_NAME", "mesa");
#endif
#endif
}

// A program of tests/raylib, and whether it opens a window.
struct Raylib_Program {
    const char *name;
    bool window;
};
static const Raylib_Program RAYLIB_PROGRAMS[] = {{"colors", false}, {"window", true}};

// The program of tests/raylib `program` (raylib_program_test), into `job`:
// gated (raylib_gate) when it can't be tested here, with a SKIP line first
// when its debugger can't be started. A window on a Mac whose OpenGL no GPU
// draws (macos_opengl_unavailable) is only ever a SKIP.
static void raylib_program_job(Arena *a, Job *job, const Raylib_Program *program) {
    raylib_variables_set(a);
    String mesa = {};
    String why = raylib_unavailable(a);
    if (!why.count && program->window) why = display_unavailable(a, &mesa);
    if (why.count) {
        raylib_gate(a, job, program->name, why);
        return;
    }
#ifdef __APPLE__
    // Not raylib_gate's: nothing that could be installed or woken gives a
    // virtual Mac a GPU, so it's a SKIP though the programs are required.
    if (program->window) why = macos_opengl_unavailable(MACOS_WINDOW_OPENGL);
    if (why.count) {
        job_skip(job, string_printf(a, "tests/raylib/%s: " STR_FMT, program->name, STR_ARG(why)));
        return;
    }
#endif
    bool debugger_skipped = false;
    why = raylib_program_test(a, runner_rig, runner_unit_tests, program->name, program->window, mesa,
                              &debugger_skipped);
    if (debugger_skipped) {
        job_skip(job, string_printf(a, "debug tests/raylib/%s: " STR_FMT, program->name, STR_ARG(why)));
        why = {};
    }
    job_report(job, why);
}

// The raylib section: the module's two committed bindings files, each
// written again for its own system on either host, since one host's clang
// writes the other's with --target (spec 10.10), and the check's own check;
// then examples/'s programs, checked (examples_test), bench/'s, checked,
// and the benchmark driver's tests (bench_test), a program naming
// raylib's system libraries (raylib_scope_test), and the README's PI clash
// with Basic and its fix (raylib_basic_pi_test), which need no library's
// files, so they're checked whatever raylib_unavailable says; on Linux,
// system_library_here's and mesa_unavailable's own checks; then
// tests/raylib's programs (raylib_program_test), each named in
// RAYLIB_PROGRAMS with whether it opens a window, and reported as
// tests/raylib/NAME, or, when raylib_unavailable (or, for a window,
// display_unavailable) says why it can't be, skipped or failed by
// raylib_gate. A program whose debugger couldn't be started (and isn't
// required) is said as SKIP and counted, the rest of it reported, as a
// tests/libraries case is.
static void add_raylib_tests(Job_List *list) {
    add_test(list, "a wrong exit code is said with what the program wrote", "raylib",
             [](Job *job, Arena *a) { job_report(job, expect_result_test(a)); });
    add_test(list, "the bindings check passes a version alone and fails any other byte", "raylib",
             [](Job *job, Arena *a) { job_report(job, raylib_bindings_check_test(a)); });
    add_test(list, "modules/raylib/raylib_windows.rig is what rig bindings writes", "raylib", [](Job *job, Arena *a) {
        job_report(job, raylib_bindings_test(a, runner_rig, "raylib_windows.rig", "x86_64-pc-windows-msvc"));
    });
    add_test(list, "modules/raylib/raylib_linux.rig is what rig bindings writes", "raylib", [](Job *job, Arena *a) {
        job_report(job, raylib_bindings_test(a, runner_rig, "raylib_linux.rig", "x86_64-pc-linux-gnu"));
    });
    add_test(list, "modules/raylib/raylib_macos.rig is what rig bindings writes", "raylib", [](Job *job, Arena *a) {
        job_report(job, raylib_bindings_test(a, runner_rig, "raylib_macos.rig", "arm64-apple-macos14.0"));
    });
    add_test(list, "examples/'s programs check", "raylib",
             [](Job *job, Arena *a) { job_report(job, examples_test(a, runner_rig)); });
    add_test(list, "bench/'s programs check", "raylib",
             [](Job *job, Arena *a) { job_report(job, bench_test(a, runner_rig)); });
    add_test(list, "raylib's system libraries are the module's own", "raylib",
             [](Job *job, Arena *a) { job_report(job, raylib_scope_test(a, runner_rig)); });
    add_test(list, "raylib's PI and Basic's clash, and R.PI names raylib's", "raylib",
             [](Job *job, Arena *a) { job_report(job, raylib_basic_pi_test(a, runner_rig)); });
#ifndef _WIN32
    add_test(list, "a system library is a file, not a dangling link or a directory", "raylib",
             [](Job *job, Arena *a) { job_report(job, system_library_here_test(a)); });
    add_test(list, "Mesa is libGLX_mesa.so.0 and dri/swrast_dri.so", "raylib",
             [](Job *job, Arena *a) { job_report(job, mesa_unavailable_test(a)); });
#endif
#ifdef __APPLE__
    add_test(list, "a raylib window needs a display that's awake", "raylib",
             [](Job *job, Arena *) { job_report(job, displays_unavailable_test()); });
    add_test(list, "a raylib window needs a GPU's OpenGL", "raylib",
             [](Job *job, Arena *) { job_report(job, macos_opengl_unavailable_test()); });
#endif
    for (const Raylib_Program &program : RAYLIB_PROGRAMS) {
        add_test(list, string_printf(&runner_arena, "tests/raylib/%s", program.name), "raylib",
                 [](Job *job, Arena *a) { raylib_program_job(a, job, (const Raylib_Program *)job->data); }, &program);
    }
}

// --- Libraries: the test archives and rig fetch ------------------------------
//
// See the header. tests/archives/LIB/TAG/ holds a library's files as its
// tag's archive holds them; pack_test_archives packs each into
// .build/tests/archives/LIB/TAG.tar.gz, with tests/archive_writer.cpp, and
// makes the archives no tests/archives directory could hold: a tampered
// copy, and the bad ones. The lock cases then fetch them.

// .build/tests/archives, where the test archives are: absolute, with the
// host's separators, as rig names an archive in a message (ARCHIVES), and
// as a file:// URL names it, with '/' and its escapes (ARCHIVES_URL).
static String ARCHIVES;
static String ARCHIVES_URL;

// The checksums of the test libraries (src/archive.h's tree hash), each
// computed with the sha256sum recipe the specification quotes (section
// 10.9). A changed byte in tests/archives changes them.
static const char *GREETINGS_V010 = "sha256-3dc7270068fdf89687db5b3d04e6dfefbd1c3e175f57fec3f4a50ab216e09595";
static const char *SHOUT_V100 = "sha256-c7b72363cfa46e3175be7e7d42879eb3bdb01a00b59ee23c60ed7d64732e4497";
// greetings v0.1.0 with "Howdy, " for "Hello, ", as greetings-tampered
// packs it; and with "Yo, ", as fetch_verify_test edits the cache's copy.
static const char *GREETINGS_TAMPERED = "sha256-ba9ceadabcd64c5f0f86173b9d345dbba0de6d890b23d3186875edbad63fe9fd";
static const char *GREETINGS_YO = "sha256-f4f617b90e79df87667bc3791e40c4f7438e7567789d0ee9f5a990d4edf53f51";
// A checksum no archive has, for lock lines whose archive is refused
// before its checksum matters.
static const char *NO_TREE = "sha256-0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f";
// The libraries whose own locks name others (issue #255), each lock line
// a relative file://../LIB, beside it among the archives: json v0.1.0
// needs utf8 v1.2.0, which needs bytes v1.0.0; chess v1.0.0 needs utf8
// v2.0.0, which needs nothing, and chess v1.1.0 utf8 v1.2.0, its lock
// naming no bytes, which only utf8's own lock names. (sneaky v1.0.0, which
// imports utf8 though its lock doesn't name it, is for a project's lock to
// name; no case here gets it, so its checksum isn't one of these.)
static const char *BYTES_V100 = "sha256-49af697d7ddd45a16edfb8fdbf03239deb4f76de9f05be1c96712439f02aaf45";
static const char *UTF8_V120 = "sha256-3b4d4cf081d87ec14e98d864208ea3916e51c6ef875e432f8252ab5892718222";
static const char *UTF8_V200 = "sha256-abadc1ee8565c170713a46587b2487fadf63972f4c98896b738e0cc874cd007f";
static const char *JSON_V010 = "sha256-11aa08ac0df0889aca8a2dcbd2ee06341ef20136cabd5f0bc4c9dd97b3287dcb";
static const char *CHESS_V100 = "sha256-2172569817450f9e2db534a1e1f018be41540a472664e5ee4c6133b34de9a7bc";
static const char *CHESS_V110 = "sha256-c5b444b0e896724488ce4b707057f55c2ab9574fe1368da579405faee3b25494";
// bytes v1.0.0 with a lock line named x-y, as bytes-badlock packs it.
static const char *BYTES_BADLOCK = "sha256-b32bb576cb01eefc103fb5b2f184e68e9da55bb2f1941ca36b157e3ebe1ed7ac";

// `path` as a file:// URL's directory writes it (spec 10.9): '/' for each
// separator, a space as %20 and a '%' as %25, so a checkout under a path
// with a space is still one word of a lock line.
static String url_path(Arena *a, String path) {
    Array<u8> out = {};
    for (s64 i = 0; i < path.count; i++) {
        u8 c = path.data[i];
        if (c == ' ' || c == '%') {
            const char *escape = c == ' ' ? "%20" : "%25";
            for (const char *e = escape; *e; e++) array_add(&out, (u8)*e);
        } else {
            array_add(&out, HOST_IS_WINDOWS && c == '\\' ? (u8)'/' : c);
        }
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    return result;
}

// Writes `data` to the file at `path`, making its directory first. False
// when it can't (os_error_message says why).
static bool write_test_file(String path, String data) {
    s64 end = path.count;
    while (end > 0 && path.data[end - 1] != '/') end--;
    if (end > 1 && !os_make_directories(string_slice(path, 0, end - 1))) return false;
    return os_write_file(path, data);
}

// The issue's case (#285): rig build main.rig, or with --dynamic foo when
// `dynamic`, in .build/tests/library-separators (emptied first), where the
// module foo's `#library "lib/foo";` has no files. The module's path is
// absolute, made with the host's separator, so the library's is joined in
// it: on Windows M\lib\foo, \ throughout, where it was M\lib/foo. stderr is
// compared byte for byte, since tests/libraries' placeholders turn a
// Windows path's '\' into '/' and would read the two alike; and on Windows
// its first line must hold no '/' at all. Only the first: the source line
// under it has its own "lib/foo".
static String library_separators_test(Arena *a, String rig, bool dynamic) {
    String dir = str(".build/tests/library-separators");
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    String module = string_printf(a, STR_FMT "/modules/foo/module.rig", STR_ARG(dir));
    String program = string_printf(a, STR_FMT "/main.rig", STR_ARG(dir));
    if (!write_test_file(module, str("foo :: #library \"lib/foo\";\nbar :: () #foreign foo;\n")) ||
        !write_test_file(program, str("#import \"foo\";\nmain :: () { bar(); }\n"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    // M, the module's directory as rig names it, then the files library_find
    // looks for: foo.lib and foo.dll on Windows, libfoo.a and libfoo.so on
    // Linux, libfoo.a and libfoo.dylib on macOS.
    String m = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    m = path_join(a, path_join(a, m, str("modules")), str("foo"));
    char s = HOST_IS_WINDOWS ? '\\' : '/';
    const char *static_file = HOST_IS_WINDOWS ? "foo.lib" : "libfoo.a";
    const char *dynamic_file = HOST_IS_WINDOWS ? "foo.dll" : HOST_IS_MACOS ? "libfoo.dylib" : "libfoo.so";
    String err = string_printf(a,
                               STR_FMT "%cmodule.rig:1:17: error: there's no library '" STR_FMT "%clib%cfoo' "
                               "(looked for " STR_FMT "%clib%c%s and " STR_FMT "%clib%c%s)\n"
                               "    foo :: #library \"lib/foo\";\n"
                               "%20s^\n",
                               STR_ARG(m), s, STR_ARG(m), s, s, STR_ARG(m), s, s, static_file, STR_ARG(m), s, s,
                               dynamic_file, "");
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &r, &why, "build", "main.rig", dynamic ? "--dynamic" : nullptr,
                    dynamic ? "foo" : nullptr)) {
        return why;
    }
    if (HOST_IS_WINDOWS) {
        bool more = false;
        String first = line_of(r.err, 0, &more);
        for (s64 i = 0; i < first.count; i++) {
            if (first.data[i] == '/') {
                return string_printf(a, "stderr's first line has a '/': \"" STR_FMT "\"", STR_ARG(first));
            }
        }
    }
    return expect_result(a, "rig build", &r, 1, {}, err);
}

// #caller_location's file, Source_Code_Location.file, for a call in a
// loaded file, as the program prints it (issue #285): rig build of
// src\main.rig (Windows only) when `backslash`, else of src/main.rig, in
// .build/tests/caller-location-separators (emptied first). The main file
// has `#load "a/x.rig";`, whose call of here() is named by the path the
// #load made, joined in the main file's separator: src\a\x.rig, \
// throughout, where it was src\a/x.rig; and src/a/x.rig for src/main.rig.
// The program's stdout is compared byte for byte. tests/run can't show
// this: it names its programs with '/' only.
static String caller_location_separators_test(Arena *a, String rig, bool backslash) {
    String dir = str(".build/tests/caller-location-separators");
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    String main_file = string_printf(a, STR_FMT "/src/main.rig", STR_ARG(dir));
    String loaded = string_printf(a, STR_FMT "/src/a/x.rig", STR_ARG(dir));
    if (!write_test_file(main_file, str("#import \"Basic\";\n"
                                        "#load \"a/x.rig\";\n"
                                        "\n"
                                        "here :: (loc: Source_Code_Location = #caller_location) -> "
                                        "Source_Code_Location {\n"
                                        "    return loc;\n"
                                        "}\n"
                                        "\n"
                                        "main :: () {\n"
                                        "    print(\"{}\\n\", from_loaded().file);\n"
                                        "}\n")) ||
        !write_test_file(loaded, str("from_loaded :: () -> Source_Code_Location {\n"
                                     "    return here();\n"
                                     "}\n"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &built, &why, "build", backslash ? "src\\main.rig" : "src/main.rig", "-o",
                    "where")) {
        return why;
    }
    if (built.exit_code != 0) {
        return with_stderr(a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, built.exit_code))),
                           built.err);
    }
    Array<String> argv = {};
    array_add(&argv, string_printf(a, STR_FMT "/where%s", STR_ARG(dir), EXE));
    Process_Result ran = {};
    bool started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    return expect_result(a, "the program", &ran, 0, str(backslash ? "src\\a\\x.rig\n" : "src/a/x.rig\n"), {});
}

// A workspace's object, as rig's message names it (issue #285): rig build
// of sub\build.rig (Windows only) when `backslash`, else of sub/build.rig,
// in .build/tests/workspace-separators (emptied first), where the object
// sub/.build/blocked.obj (.o on Linux) is a directory, so it can't be
// written. The workspace's .build and object are joined to the build
// program's directory as a #load's path is, the object's ".build/NAME.obj"
// in its separator: 'sub\.build\blocked.obj', where it was
// 'sub\.build/blocked.obj'; and 'sub/.build/blocked.obj' (blocked.o on
// Linux) for sub/build.rig. stderr is compared as rig prints it, with no
// placeholder, up to the system's reason.
static String workspace_separators_test(Arena *a, String rig, bool backslash) {
    String dir = str(".build/tests/workspace-separators");
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    String build_program = string_printf(a, STR_FMT "/sub/build.rig", STR_ARG(dir));
    String program = string_printf(a, STR_FMT "/sub/blocked.rig", STR_ARG(dir));
    String object = string_printf(a, STR_FMT "/sub/.build/blocked%s", STR_ARG(dir), OBJ);
    if (!write_test_file(build_program, str("#import \"Compiler\";\n"
                                            "\n"
                                            "#run {\n"
                                            "    w := create_workspace(\"blocked\");\n"
                                            "    add_build_file(w, \"blocked.rig\");\n"
                                            "}\n")) ||
        !write_test_file(program, str("main :: () { }\n")) || !os_make_directories(object)) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    char s = backslash ? '\\' : '/';
    String expected = string_printf(a, "rig: error: cannot write 'sub%c.build%cblocked%s': ", s, s, OBJ);
    Process_Result built = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &built, &why, "build", backslash ? "sub\\build.rig" : "sub/build.rig")) return why;
    if (built.exit_code != 1) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, built.exit_code))),
            built.err);
    }
    if (!starts_with(built.err, string_cstr(a, expected))) {
        return string_printf(a, "stderr: expected \"" STR_FMT "...\", got \"" STR_FMT "\"", STR_ARG(expected),
                             STR_ARG(built.err));
    }
    return {};
}

// Empties `dir` of the last run's files, making it anew; {} when it did,
// otherwise why not.
static String fresh_test_directory(Arena *a, String dir) {
    os_remove_tree(dir);
    if (os_file_exists(dir)) return string_printf(a, "couldn't remove the last run's " STR_FMT, STR_ARG(dir));
    if (!os_make_directories(dir)) {
        return string_printf(a, "couldn't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    return {};
}

// RIG build main.rig -o `output` --quiet, run in `dir`: one word more than
// run_rig_in takes, so its argv is built here.
static bool build_quietly_into(Arena *a, String rig, String dir, const char *output, Process_Result *r, String *why) {
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("main.rig"));
    array_add(&argv, str("-o"));
    array_add(&argv, str(output));
    array_add(&argv, str("--quiet"));
    bool started = run(a, argv, dir, r, why);
    array_free(&argv);
    return started;
}

// A build program, build.rig, making the workspace `name` of main.rig, its
// output_name `output`.
static String workspace_build_program(Arena *a, const char *name, const char *output) {
    return string_printf(a,
                         "#import \"Compiler\";\n"
                         "\n"
                         "#run {\n"
                         "    w := create_workspace(\"%s\");\n"
                         "    add_build_file(w, \"main.rig\");\n"
                         "    o := get_build_options(w);\n"
                         "    o.output_name = \"%s\";\n"
                         "    set_build_options(w, o);\n"
                         "}\n",
                         name, output);
}

// The issue's case (#286): rig build main.rig -o "no dir/deeper/prog", or
// with `workspace` a build program's workspace whose output_name is that,
// in .build/tests/output-made (emptied first), where neither directory is
// there. rig makes both, as mkdir -p would, and builds the program into
// them: it must exit 0 and print nothing (--quiet), the program, and on
// Windows its PDB, must be in no dir/deeper, and the program, run by its
// absolute path, must print "made".
static String output_directory_made_test(Arena *a, String rig, bool workspace) {
    String dir = str(".build/tests/output-made");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    const char *output = "no dir/deeper/prog";
    bool written = write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)),
                                   str("puts :: (s: *u8) -> s32 #foreign libc;\n\nmain :: () { puts(\"made\"); }\n"));
    if (written && workspace) {
        written = write_test_file(string_printf(a, STR_FMT "/build.rig", STR_ARG(dir)),
                                  workspace_build_program(a, "prog", output));
    }
    if (!written) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    bool started = workspace ? run_rig_in(a, rig, dir, &built, &why, "build", "build.rig", "--quiet")
                             : build_quietly_into(a, rig, dir, output, &built, &why);
    if (!started) return why;
    why = expect_result(a, "rig build", &built, 0, {}, {});
    if (why.count) return why;
    String executable = string_printf(a, STR_FMT "/%s%s", STR_ARG(dir), output, EXE);
    if (!os_file_exists(executable)) return string_printf(a, "no " STR_FMT " was made", STR_ARG(executable));
    String pdb = string_printf(a, STR_FMT "/%s.pdb", STR_ARG(dir), output);
    if (HOST_IS_WINDOWS && !os_file_exists(pdb)) return string_printf(a, "no " STR_FMT " was made", STR_ARG(pdb));
    Array<String> argv = {};
    array_add(&argv, path_absolute(a, os_current_directory(a), executable, HOST_IS_WINDOWS));
    Process_Result ran = {};
    started = run(a, argv, {}, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    return expect_result(a, "the program", &ran, 0, str("made\n"), {});
}

// The UUID the linker gave the program or the .dSYM at `path`, by which a
// debugger pairs the two (dwarfdump --uuid's second word), or {} with *why.
static String macos_uuid(Arena *a, String path, String *why) {
    Array<String> argv = {};
    array_add(&argv, str("/usr/bin/xcrun"));
    array_add(&argv, str("dwarfdump"));
    array_add(&argv, str("--uuid"));
    array_add(&argv, path_absolute(a, os_current_directory(a), path, false));
    Process_Result r = {};
    bool started = run(a, argv, {}, &r, why);
    array_free(&argv);
    if (!started) return {};
    String said = str("UUID: ");
    if (r.exit_code != 0 || r.out.count < said.count + 36 || !starts_with(r.out, "UUID: ")) {
        *why = string_printf(a, "dwarfdump --uuid " STR_FMT " said " STR_FMT STR_FMT, STR_ARG(path), STR_ARG(r.out),
                             STR_ARG(r.err));
        return {};
    }
    return string_slice(r.out, said.count, 36);
}

// On macOS, rig build main.rig -o "out dir/-x" --quiet in .build/tests/dsym
// (emptied first): beside the program, whose name is an option's to
// dsymutil, there must be -x.dSYM, with the program's UUID. Another main.rig
// built to the same name must replace it: a new UUID, the program's again,
// and the variable of the new one described, once .build is gone.
// And with a file where the .dSYM goes, the build must exit 1 saying so,
// the file left as it was.
static String dsym_test(Arena *a, String rig) {
    String dir = str(".build/tests/dsym");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    String source = string_printf(a, STR_FMT "/main.rig", STR_ARG(dir));
    String program = string_printf(a, STR_FMT "/out dir/-x", STR_ARG(dir));
    String dsym = string_printf(a, STR_FMT ".dSYM", STR_ARG(program));
    String inside = string_printf(a, STR_FMT "/Contents/Resources/DWARF/-x", STR_ARG(dsym));
    const char *sources[] = {"main :: () { }\n", "f :: () -> int { return 1; }\nmain :: () { x := f(); }\n"};
    String before = {};
    for (const char *text : sources) {
        if (!write_test_file(source, str(text))) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(source));
        Process_Result built = {};
        if (!build_quietly_into(a, rig, dir, "out dir/-x", &built, &why)) return why;
        why = expect_result(a, "rig build", &built, 0, {}, {});
        if (why.count) return why;
        if (!os_file_exists(inside)) return string_printf(a, "no " STR_FMT " was made", STR_ARG(inside));
        String of_program = macos_uuid(a, program, &why);
        if (why.count) return why;
        String of_dsym = macos_uuid(a, dsym, &why);
        if (why.count) return why;
        if (!string_eq(of_program, of_dsym)) {
            return string_printf(a, "the program's UUID is " STR_FMT ", its .dSYM's " STR_FMT, STR_ARG(of_program),
                                 STR_ARG(of_dsym));
        }
        if (string_eq(of_program, before)) return str("two programs have one UUID, so the .dSYM may be the first's");
        before = of_program;
    }
    // The .dSYM holds the debug information itself, so it does without the
    // object file: the variable x, of the second main.rig.
    if (!os_remove_tree(string_printf(a, STR_FMT "/.build", STR_ARG(dir)))) {
        return string_printf(a, "couldn't remove " STR_FMT "/.build", STR_ARG(dir));
    }
    Array<String> argv = {};
    array_add(&argv, str("/usr/bin/xcrun"));
    array_add(&argv, str("dwarfdump"));
    array_add(&argv, str("--name"));
    array_add(&argv, str("x"));
    array_add(&argv, path_absolute(a, os_current_directory(a), dsym, false));
    Process_Result dumped = {};
    bool started = run(a, argv, {}, &dumped, &why);
    array_free(&argv);
    if (!started) return why;
    if (dumped.exit_code != 0 || find_from(dumped.out, 0, str("DW_TAG_variable")) < 0) {
        return string_printf(a, "the .dSYM describes no variable x without .build; dwarfdump said " STR_FMT STR_FMT,
                             STR_ARG(dumped.out), STR_ARG(dumped.err));
    }
    if (!os_remove_tree(dsym) || !write_test_file(dsym, str("a file\n"))) {
        return string_printf(a, "couldn't put a file at " STR_FMT, STR_ARG(dsym));
    }
    Process_Result refused = {};
    if (!build_quietly_into(a, rig, dir, "out dir/-x", &refused, &why)) return why;
    why = expect_result(a, "rig build with a file at the .dSYM's name", &refused, 1, {},
                        str("rig: error: couldn't write 'out dir/-x.dSYM': cannot create bundle: Not a directory\n"
                            "rig: error: linking failed\n"));
    if (why.count) return why;
    String left = {};
    if (!os_read_file(a, dsym, &left) || !string_eq(left, str("a file\n"))) return str("the file at the .dSYM's name was changed");
    return {};
}

// Removes output_directory_spaced_test's directories "d " and "d \e " in
// `dir`, by their names with a '/' after them, as that keeps their spaces,
// the inner one first: os_remove_tree goes into a directory by the names it
// lists, which would lose them.
static void remove_spaced_directories(Arena *a, String dir) {
    os_remove_tree(string_printf(a, STR_FMT "/d /e /", STR_ARG(dir)));
    os_remove_tree(string_printf(a, STR_FMT "/d /", STR_ARG(dir)));
}

// On Windows, rig build main.rig -o "d /e /prog" --quiet in
// .build/tests/output-spaced (emptied first): Windows drops the spaces
// ending a path's last name, not those of a name with a separator after
// it, so the linker writes the program into "d \e ". rig must make those
// directories, not "d" and "d\e": exit 0, print nothing, and make the file
// d /e /prog.exe and no directory d. Its directories are removed before
// and after (remove_spaced_directories).
static String output_directory_spaced_test(Arena *a, String rig) {
    String dir = str(".build/tests/output-spaced");
    remove_spaced_directories(a, dir);
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), str("main :: () { }\n"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    if (!build_quietly_into(a, rig, dir, "d /e /prog", &built, &why)) return why;
    why = expect_result(a, "rig build", &built, 0, {}, {});
    if (!why.count) {
        String program = string_printf(a, STR_FMT "/d /e /prog.exe", STR_ARG(dir));
        String trimmed = string_printf(a, STR_FMT "/d", STR_ARG(dir));
        if (os_file_kind(program) != FILE_KIND_FILE) {
            why = string_printf(a, "no " STR_FMT " was made", STR_ARG(program));
        } else if (os_file_exists(trimmed)) {
            why = string_printf(a, "rig build made " STR_FMT, STR_ARG(trimmed));
        }
    }
    remove_spaced_directories(a, dir);
    return why;
}

// rig build main.rig -o `output`, an output whose last name is none, "." or
// "..", or on Windows "...", which Windows takes as the directory's as it
// drops the dots ending a name, in .build/tests/output-names-directory
// (emptied first): it names a directory, not a file to write the program to,
// and is refused before the program is read. The program has a type error,
// so stderr, compared exactly, being the refusal alone shows it wasn't read.
// rig must exit 1, print nothing on stdout, and make neither out nor .build.
static String output_names_directory_test(Arena *a, String rig, const char *output) {
    String dir = str(".build/tests/output-names-directory");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), str("main :: () { x: int = \"s\"; }\n"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    if (!run_rig_in(a, rig, dir, &built, &why, "build", "main.rig", "-o", output)) return why;
    String err = string_printf(a, "rig: error: the output '%s' names a directory, not a file\n", output);
    why = expect_result(a, "rig build", &built, 1, {}, err);
    if (why.count) return why;
    const char *made[] = {"out", ".build"};
    for (const char *name : made) {
        String path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), name);
        if (os_file_exists(path)) return string_printf(a, "rig build made " STR_FMT, STR_ARG(path));
    }
    return {};
}

// What output_taken_test builds whose executable is a directory already:
// -o's, the default name's, -o's of a program with a type error, or a
// workspace's output_name's.
enum Taken { TAKEN_OPTION, TAKEN_DEFAULT, TAKEN_ERRORS, TAKEN_WORKSPACE };

// rig build, in .build/tests/output-taken (emptied first), of a program whose
// executable's path is a directory already: rig build main.rig -o taken
// (TAKEN_OPTION) beside a directory taken.exe on Windows, taken on Linux; rig
// build main.rig (TAKEN_DEFAULT) beside one named main.exe or main; or, from
// output-taken, rig build sub/build.rig --quiet (TAKEN_WORKSPACE), its
// workspace's output_name "taken", beside sub/taken.exe or sub/taken. rig must
// refuse it, exit 1, print nothing on stdout and stderr exactly "rig: error:
// the program would be written to 'NAME', which is a directory", NAME
// sub/taken.exe or sub/taken for the workspace, joined to the build program's
// directory, and make no .build. The program's top-level #run prints, so the
// empty stdout shows it's refused before its top-level #runs run; the
// workspace's #loads a file that isn't there, so the stderr shows it's refused
// before it is loaded. TAKEN_ERRORS is rig build main.rig -o taken of a
// program with a type error: the refusal comes once it has checked with no
// errors, so rig must exit 1 with the type error alone ("main.rig:1:..."),
// printing nothing on stdout. TAKEN_WORKSPACE has a directory build.exe or
// build in output-taken too, where rig build would write the build program's
// default name, were it an ordinary program, which a build program never
// writes: with output_name "game", of main.rig loading nothing, the same build
// must then exit 0, make sub/game.exe or sub/game, and leave that directory as
// it was.
static String output_taken_test(Arena *a, String rig, Taken taken) {
    String dir = str(".build/tests/output-taken");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    bool workspace = taken == TAKEN_WORKSPACE;
    // The program's directory: the build program's, sub, for a workspace.
    String home = workspace ? string_printf(a, STR_FMT "/sub", STR_ARG(dir)) : dir;
    String name = string_printf(a, "%s%s", taken == TAKEN_DEFAULT ? "main" : workspace ? "sub/taken" : "taken", EXE);
    String main_file = string_printf(a, STR_FMT "/main.rig", STR_ARG(home));
    String build_file = string_printf(a, STR_FMT "/build.rig", STR_ARG(home));
    // Where rig build would write the build program's default name: an
    // ordinary program's is relative to where rig runs, output-taken, not
    // to its file's directory.
    String own_name = string_printf(a, STR_FMT "/build%s", STR_ARG(dir), EXE);
    String source = str(workspace                ? "#load \"missing.rig\";\n\nmain :: () { }\n"
                        : taken == TAKEN_ERRORS ? "main :: () { x: int = \"s\"; }\n"
                                                : "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                                  "#run { puts(\"ran\"); }\n"
                                                  "main :: () { }\n");
    bool written = os_make_directories(string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(name))) &&
                   write_test_file(main_file, source);
    if (written && workspace) {
        written = write_test_file(build_file, workspace_build_program(a, "w", "taken")) && os_make_directories(own_name);
    }
    if (!written) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    bool started = taken == TAKEN_DEFAULT ? run_rig_in(a, rig, dir, &built, &why, "build", "main.rig")
                   : workspace ? run_rig_in(a, rig, dir, &built, &why, "build", "sub/build.rig", "--quiet")
                               : run_rig_in(a, rig, dir, &built, &why, "build", "main.rig", "-o", "taken");
    if (!started) return why;
    String made = string_printf(a, STR_FMT "/.build", STR_ARG(home));
    if (taken == TAKEN_ERRORS) {
        if (built.exit_code != 1) {
            return with_stderr(a,
                               string_printf(a, "rig build exited with " STR_FMT ", expected 1",
                                             STR_ARG(exit_code_text(a, built.exit_code))),
                               built.err);
        }
        if (built.out.count) return first_difference(a, "rig build's stdout", {}, built.out);
        if (!starts_with(built.err, "main.rig:1:") || find_from(built.err, 0, str("would be written to")) >= 0) {
            return string_printf(a, "stderr: expected the type error alone, \"main.rig:1:...\", got \"" STR_FMT "\"",
                                 STR_ARG(built.err));
        }
        return os_file_exists(made) ? str("rig build made .build") : String{};
    }
    String err = string_printf(a, "rig: error: the program would be written to '" STR_FMT "', which is a directory\n",
                               STR_ARG(name));
    why = expect_result(a, "rig build", &built, 1, {}, err);
    if (why.count) return why;
    if (os_file_exists(made)) return str("rig build made .build");
    if (!workspace) return {};

    if (!write_test_file(main_file, str("main :: () { }\n")) ||
        !write_test_file(build_file, workspace_build_program(a, "w", "game"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    if (!run_rig_in(a, rig, dir, &built, &why, "build", "sub/build.rig", "--quiet")) return why;
    why = expect_result(a, "rig build with output_name \"game\"", &built, 0, {}, {});
    if (why.count) return why;
    String game = string_printf(a, STR_FMT "/game%s", STR_ARG(home), EXE);
    if (os_file_kind(game) != FILE_KIND_FILE) return string_printf(a, "no " STR_FMT " was made", STR_ARG(game));
    Array<String> names = {};
    bool listed = os_file_kind(own_name) == FILE_KIND_DIRECTORY && os_list_directory(a, own_name, &names);
    s64 count = names.count;
    array_free(&names);
    if (!listed || count) return string_printf(a, STR_FMT " isn't the empty directory it was", STR_ARG(own_name));
    return {};
}

// On Windows, rig build main.rig -o taken --quiet beside a directory taken,
// in .build/tests/output-taken (emptied first): the program is taken.exe,
// which isn't a directory, so the directory doesn't stop it. rig must exit
// 0, print nothing, and make the file taken.exe.
static String output_beside_directory_test(Arena *a, String rig) {
    String dir = str(".build/tests/output-taken");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    if (!os_make_directories(string_printf(a, STR_FMT "/taken", STR_ARG(dir))) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), str("main :: () { }\n"))) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    if (!build_quietly_into(a, rig, dir, "taken", &built, &why)) return why;
    why = expect_result(a, "rig build", &built, 0, {}, {});
    if (why.count) return why;
    String program = string_printf(a, STR_FMT "/taken.exe", STR_ARG(dir));
    if (os_file_kind(program) != FILE_KIND_FILE) return string_printf(a, "no " STR_FMT " was made", STR_ARG(program));
    return {};
}

// What output_linked_test's program would write over a file it links: its
// executable over a --link file or over its library's static file, or rig
// build's or rig test's object over a --link file.
enum Linked_By { LINKED_BY_PROGRAM, LINKED_BY_LIBRARY, LINKED_BY_OBJECT, LINKED_BY_TEST_OBJECT };

// rig build, or rig test, in .build/tests/output-linked (emptied first),
// of a program that would write over a file it links, which the object,
// written first, would write over before the linker reads it, and the
// linker would replace with the program once it has read it, leaving the
// file destroyed either way: by LINKED_BY_LIBRARY, main.rig declaring the
// library "s", whose static file is s.lib (libs.a on Linux), and rig build
// main.rig -o s.lib (-o libs.a); by LINKED_BY_PROGRAM, rig build main.rig
// --link ./k.obj -o k.obj, the --link file spelled another way; by
// LINKED_BY_OBJECT, rig build main.rig --link ./.build/main.obj
// (main.o on Linux), rig build's own object's name spelled another way;
// and by LINKED_BY_TEST_OBJECT, rig test main.rig --link
// .build/main-test.obj (.o), main.rig having a test. No file is one a
// linker could read, nor need be: rig must refuse before it links, exit 1,
// print nothing on stdout and on stderr exactly "rig: error: the program
// would be written to 'NAME', which is a file it links", NAME being -o's,
// or for an object "the program's object would be written to
// '.build/NAME', which is a file it links", NAME the object's, and leave
// the file's bytes as they were. main.rig's top-level #run prints, so the
// empty stdout shows it's refused before its top-level #runs run.
static String output_linked_test(Arena *a, String rig, Linked_By by) {
    String dir = str(".build/tests/output-linked");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    const char *object = HOST_IS_WINDOWS ? ".obj" : ".o";
    String file = by == LINKED_BY_LIBRARY        ? str(HOST_IS_WINDOWS ? "s.lib" : "libs.a")
                  : by == LINKED_BY_PROGRAM      ? str("k.obj")
                  : by == LINKED_BY_OBJECT       ? string_printf(a, ".build/main%s", object)
                                                 : string_printf(a, ".build/main-test%s", object);
    String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(file));
    String bytes = str("not a file a linker reads\n");
    String source = str(by == LINKED_BY_LIBRARY       ? "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                                        "s :: #library \"s\";\n"
                                                        "#run { puts(\"ran\"); }\n"
                                                        "main :: () { }\n"
                        : by == LINKED_BY_TEST_OBJECT ? "#import \"Testing\";\n"
                                                        "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                                        "#run { puts(\"ran\"); }\n"
                                                        "test_a :: (t: *Test_State) #test { expect(t, true); }\n"
                                                        "main :: () { }\n"
                                                      : "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                                        "#run { puts(\"ran\"); }\n"
                                                        "main :: () { }\n");
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), source) ||
        !write_test_file(path, bytes)) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str(by == LINKED_BY_TEST_OBJECT ? "test" : "build"));
    array_add(&argv, str("main.rig"));
    if (by != LINKED_BY_LIBRARY) {
        array_add(&argv, str("--link"));
        array_add(&argv, by == LINKED_BY_TEST_OBJECT ? file : string_printf(a, "./" STR_FMT, STR_ARG(file)));
    }
    if (by == LINKED_BY_PROGRAM || by == LINKED_BY_LIBRARY) {
        array_add(&argv, str("-o"));
        array_add(&argv, file);
    }
    if (by != LINKED_BY_TEST_OBJECT) array_add(&argv, str("--quiet"));
    Process_Result built = {};
    bool started = run(a, argv, dir, &built, &why);
    array_free(&argv);
    if (!started) return why;
    bool object_file = by == LINKED_BY_OBJECT || by == LINKED_BY_TEST_OBJECT;
    String err = string_printf(a, "rig: error: the program%s would be written to '" STR_FMT "', which is a file it "
                                  "links\n",
                               object_file ? "'s object" : "", STR_ARG(file));
    why = expect_result(a, by == LINKED_BY_TEST_OBJECT ? "rig test" : "rig build", &built, 1, {}, err);
    if (why.count) return why;
    String now = {};
    if (!os_read_file(a, path, &now)) {
        return string_printf(a, "couldn't read " STR_FMT ": " STR_FMT, STR_ARG(path), STR_ARG(os_error_message(a)));
    }
    if (!string_eq(now, bytes)) return string_printf(a, "rig wrote over " STR_FMT, STR_ARG(path));
    return {};
}

// rig build main.rig --link k.lib -o h.exe --quiet (on Linux libk.a and
// h), in .build/tests/output-link-replaced (emptied first), where k.lib is
// an empty static library, one the linker reads, and h.exe a link to it, a
// hard link, or with `symbolic` a symbolic one (on Linux only: Windows
// makes one only with a privilege). With `beyond`, -o names it
// new/../h.exe, new not made yet: on Linux a path that can't be looked at
// until make_executable_directory makes new, though its last name is the
// link. The linker writes the program beside h.exe and renames it over
// that name, which replaces the link and leaves k.lib as it was, so this
// is no program written over a file it links: rig must exit 0 and print
// nothing, h.exe must be a file of its own that prints "built", and k.lib
// must still hold its bytes.
static String output_link_replaced_test(Arena *a, String rig, [[maybe_unused]] bool symbolic, bool beyond) {
    String dir = str(".build/tests/output-link-replaced");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    const char *library = HOST_IS_WINDOWS ? "k.lib" : "libk.a";
    const char *output = HOST_IS_WINDOWS ? "h.exe" : "h";
    String library_path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), library);
    String output_path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), output);
    String bytes = str("!<arch>\n");
    bool written = write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)),
                                   str("puts :: (s: *u8) -> s32 #foreign libc;\n"
                                       "main :: () { puts(\"built\"); }\n")) &&
                   write_test_file(library_path, bytes);
#ifdef _WIN32
    if (written) written = CreateHardLinkA(string_cstr(a, output_path), string_cstr(a, library_path), nullptr) != 0;
#else
    if (written && symbolic) written = symlink(library, string_cstr(a, output_path)) == 0;
    else if (written) written = link(string_cstr(a, library_path), string_cstr(a, output_path)) == 0;
#endif
    if (!written) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, str("main.rig"));
    array_add(&argv, str("--link"));
    array_add(&argv, str(library));
    array_add(&argv, str("-o"));
    array_add(&argv, beyond ? string_printf(a, "new/../%s", output) : str(output));
    array_add(&argv, str("--quiet"));
    Process_Result built = {};
    bool started = run(a, argv, dir, &built, &why);
    array_free(&argv);
    if (!started) return why;
    why = expect_result(a, "rig build", &built, 0, {}, {});
    if (why.count) return why;
    String now = {};
    if (!os_read_file(a, library_path, &now)) {
        return string_printf(a, "couldn't read " STR_FMT ": " STR_FMT, STR_ARG(library_path),
                             STR_ARG(os_error_message(a)));
    }
    if (!string_eq(now, bytes)) return string_printf(a, "rig build wrote over " STR_FMT, STR_ARG(library_path));
    if (os_file_kind(output_path) != FILE_KIND_FILE) {
        return string_printf(a, STR_FMT " isn't a file of its own", STR_ARG(output_path));
    }
    argv = {};
    array_add(&argv, os_absolute_path(a, output_path));
    Process_Result ran = {};
    started = run(a, argv, dir, &ran, &why);
    array_free(&argv);
    if (!started) return why;
    return expect_result(a, output, &ran, 0, str("built\n"), {});
}

// How output_directory_not_made_test's build fails: its directory can't
// be made, under a file or, on Linux, through a link to nothing, or the
// program has a type error, or a top-level #run fails, or it has an error
// found when it is lowered.
enum Not_Made { NOT_MADE_BLOCKED, NOT_MADE_DANGLING, NOT_MADE_CHECK_FAILS, NOT_MADE_RUN_FAILS, NOT_MADE_LOWER_FAILS };

// rig build main.rig -o file.txt/prog --quiet (NOT_MADE_BLOCKED), where
// file.txt is a file, on Linux rig build main.rig -o dang/prog --quiet
// (NOT_MADE_DANGLING), where dang is a link to nowhere, or rig build
// main.rig -o later/prog of a program with a type error
// (NOT_MADE_CHECK_FAILS), whose top-level #run fails once it has checked
// (NOT_MADE_RUN_FAILS), or that calls create_workspace at run time, an
// error lowering finds (NOT_MADE_LOWER_FAILS), in
// .build/tests/output-not-made (emptied first). Blocked, the program's
// directory can't be made: rig must exit 1, print nothing on stdout, and
// on stderr "rig: error: cannot create 'file.txt': " then the system's
// reason, on no second line; and since that directory is made before
// anything is written, make no .build. Through the link, which mkdir
// doesn't follow and stat can't, stderr must be exactly "rig: error:
// cannot create 'dang': Not a directory", and dang must still be a link to
// nowhere. A program with errors must have them said (main.rig:1:..., or
// main.rig:2:... for the call), exit 1, and make neither later nor .build:
// its directory is made only once it has compiled, its #runs run and it
// has lowered.
static String output_directory_not_made_test(Arena *a, String rig, Not_Made how) {
    bool blocked = how == NOT_MADE_BLOCKED, dangling = how == NOT_MADE_DANGLING;
    String dir = str(".build/tests/output-not-made");
    String why = fresh_test_directory(a, dir);
    if (why.count) return why;
    String source = str(blocked || dangling           ? "main :: () { }\n"
                        : how == NOT_MADE_CHECK_FAILS ? "main :: () { x: int = \"s\"; }\n"
                        : how == NOT_MADE_RUN_FAILS   ? "#run { a : [1]int; i := 2; a[i] = 0; }\nmain :: () { }\n"
                                                      : "#import \"Compiler\";\nmain :: () { w := create_workspace(\"g\"); }\n");
    bool written = write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(dir)), source);
    if (written && blocked) {
        written = write_test_file(string_printf(a, STR_FMT "/file.txt", STR_ARG(dir)), str("a file, not a directory\n"));
    }
    String link = string_printf(a, STR_FMT "/dang", STR_ARG(dir));
#ifndef _WIN32
    if (written && dangling) written = symlink("nowhere", string_cstr(a, link)) == 0;
#endif
    if (!written) {
        return string_printf(a, "couldn't write the files in " STR_FMT ": " STR_FMT, STR_ARG(dir),
                             STR_ARG(os_error_message(a)));
    }
    Process_Result built = {};
    bool started = blocked    ? build_quietly_into(a, rig, dir, "file.txt/prog", &built, &why)
                   : dangling ? build_quietly_into(a, rig, dir, "dang/prog", &built, &why)
                              : run_rig_in(a, rig, dir, &built, &why, "build", "main.rig", "-o", "later/prog");
    if (!started) return why;
    if (dangling) {
        why = expect_result(a, "rig build", &built, 1, {}, str("rig: error: cannot create 'dang': Not a directory\n"));
        if (why.count) return why;
        if (os_file_kind(link) != FILE_KIND_LINK || os_file_exists(link)) {
            return str("rig build changed dang, or made what it leads to");
        }
    } else {
        if (built.exit_code != 1) {
            return with_stderr(a,
                               string_printf(a, "rig build exited with " STR_FMT ", expected 1",
                                             STR_ARG(exit_code_text(a, built.exit_code))),
                               built.err);
        }
        if (built.out.count) return first_difference(a, "rig build's stdout", {}, built.out);
        const char *expected = blocked                        ? "rig: error: cannot create 'file.txt': "
                               : how == NOT_MADE_LOWER_FAILS ? "main.rig:2:"
                                                             : "main.rig:1:";
        bool second_line = false;
        line_of(built.err, 1, &second_line);
        if (!starts_with(built.err, expected) || (blocked && second_line)) {
            return string_printf(a, "stderr: expected \"%s...\"%s, got \"" STR_FMT "\"", expected,
                                 blocked ? " and no line after it" : "", STR_ARG(built.err));
        }
    }
    const char *made[] = {"later", ".build"};
    for (const char *name : made) {
        String path = string_printf(a, STR_FMT "/%s", STR_ARG(dir), name);
        if (os_file_exists(path)) return string_printf(a, "rig build made " STR_FMT, STR_ARG(path));
    }
    return {};
}

// Orders tar entries by their names' bytes, as a tag's archive is packed.
static int compare_tar_entry_names(const void *x, const void *y) {
    String a = ((const Tar_Entry *)x)->name, b = ((const Tar_Entry *)y)->name;
    s64 n = a.count < b.count ? a.count : b.count;
    int c = n ? memcmp(a.data, b.data, (size_t)n) : 0;
    if (c) return c;
    return a.count < b.count ? -1 : a.count > b.count ? 1 : 0;
}

// Adds the files and directories below `dir`, at any depth, to *entries,
// each named `name` (the archive's path of `dir`, ending in '/') and its
// own path below `dir`, a directory's with '/' after it. False when
// something can't be listed or read.
static bool library_entries(Arena *a, String dir, String name, Array<Tar_Entry> *entries) {
    Array<String> names = {};
    bool ok = os_list_directory(a, dir, &names);
    for (s64 i = 0; ok && i < names.count; i++) {
        String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(names[i]));
        String entry = string_printf(a, STR_FMT STR_FMT, STR_ARG(name), STR_ARG(names[i]));
        if (os_file_kind(path) == FILE_KIND_DIRECTORY) {
            entry = string_printf(a, STR_FMT "/", STR_ARG(entry));
            array_add(entries, Tar_Entry{entry, '5', {}, {}, false});
            ok = library_entries(a, path, entry, entries);
        } else {
            String data = {};
            ok = os_read_file(a, path, &data);
            array_add(entries, Tar_Entry{entry, '0', data, {}, false});
        }
    }
    array_free(&names);
    return ok;
}

// The library in the directory `dir` packed as git archive packs a tag
// (GitHub's, Codeberg's and GitLab's archives are git archive's): a pax
// global header whose comment is a commit's id, 40 zeros here, then the
// top directory `top`/, the directories and the files, in their names'
// byte order, as a .tar.gz of stored blocks, written to `archive`. When
// `changed_file` isn't null, the file TOP/`changed_file` gets each
// `change` in its bytes made `to`. {} when it's written, otherwise why not.
static String pack_library(Arena *a, String dir, String top, String archive, const char *changed_file = nullptr,
                           const char *change = nullptr, const char *to = nullptr) {
    Array<Tar_Entry> entries = {};
    String top_entry = string_printf(a, STR_FMT "/", STR_ARG(top));
    array_add(&entries, Tar_Entry{top_entry, '5', {}, {}, false});
    String why = {};
    if (!library_entries(a, dir, top_entry, &entries)) {
        why = string_printf(a, "can't read " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
    }
    if (!why.count && changed_file) {
        String changed = string_printf(a, STR_FMT "%s", STR_ARG(top_entry), changed_file);
        for (s64 i = 0; i < entries.count; i++) {
            if (string_eq(entries[i].name, changed)) entries[i].data = replace_all(a, entries[i].data, change, str(to));
        }
    }
    if (!why.count) {
        qsort(entries.data, (size_t)entries.count, sizeof(Tar_Entry), compare_tar_entry_names);
        String bytes = tar_gz(a, entries, str("0000000000000000000000000000000000000000"));
        if (!write_test_file(archive, bytes)) {
            why = string_printf(a, "can't write " STR_FMT ": " STR_FMT, STR_ARG(archive), STR_ARG(os_error_message(a)));
        }
    }
    array_free(&entries);
    return why;
}

// One of the bad archives, .build/tests/archives/bad/TAG.tar.gz, and the
// reason rig fetch must give for it, after its path: each of the tar
// reader's refusals of an entry (src/archive.h), and a few of a whole
// archive's, gzip's among them. fetch_refuses_bad_archives_test fetches
// them all. No tag is a device's name (CON, PRN, AUX, NUL, COMn, LPTn):
// Windows before 11 takes one with an extension, aux.tar.gz, for the device.
struct Bad_Archive {
    String tag;
    String reason;
};
static Array<Bad_Archive> bad_archives;

// A file entry for a bad archive, or one of `type`: its data `data`, a
// link's target `link`.
static Tar_Entry bad_entry(const char *name, char type = '0', const char *data = "x", const char *link = "") {
    return {str(name), type, str(data), str(link), false};
}

// Writes `bytes` as bad/TAG.tar.gz and records why rig refuses it. {} when
// it's written, otherwise why not.
static String add_bad_archive(Arena *a, const char *tag, String bytes, String reason) {
    String path = string_printf(a, ".build/tests/archives/bad/%s.tar.gz", tag);
    if (!write_test_file(path, bytes)) {
        return string_printf(a, "can't write " STR_FMT ": " STR_FMT, STR_ARG(path), STR_ARG(os_error_message(a)));
    }
    // Kept in runner_arena: the lock case that reads it runs after the
    // archives' job, whose arena is gone by then.
    lsp_lock(runner_lock);
    array_add(&bad_archives, Bad_Archive{str(tag), string_copy(&runner_arena, reason)});
    lsp_unlock(runner_lock);
    return {};
}

// The bytes of a tar archive as a .tar.gz, in stored blocks.
static String gzipped(Arena *a, String tar) {
    return gzip_wrap(a, deflate_stored(a, tar), tar, 0);
}

// Every bad archive, in bad_archives' order: the lock of
// fetch_refuses_bad_archives_test names them in it. {} when they're all
// written, otherwise the first that isn't, and why.
static String pack_bad_archives(Arena *a) {
    // An archive of up to two entries (tar_gz's, with no global header),
    // and its reason.
    struct Bad_Entries {
        const char *tag;
        Tar_Entry entries[2];
        s64 count;
        String reason;
    };
    // A segment past 255 bytes, a path past 4096, and a path below the top
    // past 3072 in a name within 4096, the paths' first 100 bytes shown;
    // each through a pax `path` record, as its name is past 100.
    String segment = string_printf(a, "bad-segment/%0256d", 0);
    String path = str("bad-path");
    while (path.count <= 4096) path = string_printf(a, STR_FMT "/%0200d", STR_ARG(path), 0);
    String deep = str("bad-deep");
    while (deep.count - 9 <= 3072) deep = string_printf(a, STR_FMT "/%0200d", STR_ARG(deep), 0);
    Bad_Entries table[] = {
        {"link", {bad_entry("bad-link/", '5'), bad_entry("bad-link/l.rig", '2', "", "x.rig")}, 2,
         str("'bad-link/l.rig' is a symbolic link; rig unpacks only files and directories")},
        {"hard", {bad_entry("bad-hard/x.rig"), bad_entry("bad-hard/h.rig", '1', "", "bad-hard/x.rig")}, 2,
         str("'bad-hard/h.rig' is a hard link; rig unpacks only files and directories")},
        {"character", {bad_entry("bad-character/c", '3', "")}, 1,
         str("'bad-character/c' is a device; rig unpacks only files and directories")},
        {"block", {bad_entry("bad-block/b", '4', "")}, 1,
         str("'bad-block/b' is a device; rig unpacks only files and directories")},
        {"pipe", {bad_entry("bad-pipe/p", '6', "")}, 1,
         str("'bad-pipe/p' is a pipe; rig unpacks only files and directories")},
        {"sparse", {bad_entry("bad-sparse/s", 'S')}, 1,
         str("'bad-sparse/s' is an entry of type 'S'; rig unpacks only files and directories")},
        {"absolute", {bad_entry("/etc/x")}, 1, str("'/etc/x' is an absolute path")},
        {"dotdot", {bad_entry("bad-dotdot/../x.rig")}, 1,
         str("'bad-dotdot/../x.rig' reaches outside the archive with '..'")},
        {"outside", {bad_entry("bad-outside/a.rig"), bad_entry("README.md")}, 2,
         str("'README.md' is outside the archive's top directory; rig takes archives whose files are all in one "
             "directory, as a tag's archive is")},
        {"tops", {bad_entry("bad-tops/a.rig"), bad_entry("other/b.rig")}, 2,
         str("'bad-tops/a.rig' and 'other/b.rig' are in two top directories; rig takes archives whose files are "
             "all in one directory, as a tag's archive is")},
        {"twice", {bad_entry("bad-twice/a.rig", '0', "1"), bad_entry("bad-twice/a.rig", '0', "2")}, 2,
         str("'bad-twice/a.rig' is in the archive twice")},
        {"both", {bad_entry("bad-both/a"), bad_entry("bad-both/a/b.rig")}, 2,
         str("'bad-both/a' is both a file and a directory")},
        {"backslash", {bad_entry("bad-backslash/a\\..\\..\\x")}, 1,
         str("'bad-backslash/a\\..\\..\\x' holds a backslash, which Windows takes for a separator")},
        {"colon", {bad_entry("bad-colon/x:y.rig")}, 1, str("'bad-colon/x:y.rig' has a name Windows can't hold")},
        {"device", {bad_entry("bad-device/CON.rig")}, 1, str("'bad-device/CON.rig' has a name Windows can't hold")},
        {"auxname", {bad_entry("bad-aux/aux")}, 1, str("'bad-aux/aux' has a name Windows can't hold")},
        {"dot", {bad_entry("bad-dot/x.")}, 1, str("'bad-dot/x.' has a name Windows can't hold")},
        {"space", {bad_entry("bad-space/x ")}, 1, str("'bad-space/x ' has a name Windows can't hold")},
        {"newline", {bad_entry("bad-newline/new\nline")}, 1,
         str("'bad-newline/new\\nline' has a name Windows can't hold")},
        {"case", {bad_entry("bad-case/A.rig"), bad_entry("bad-case/a.rig")}, 2,
         str("'bad-case/A.rig' and 'bad-case/a.rig' differ only in case")},
        {"unicase", {bad_entry("bad-unicase/\xc3\xa9.rig"), bad_entry("bad-unicase/\xc3\x89.rig")}, 2,
         str("'bad-unicase/\xc3\xa9.rig' and 'bad-unicase/\xc3\x89.rig' differ only in case")},
        {"shortname", {bad_entry("bad-shortname/longfilename.rig"), bad_entry("bad-shortname/LONGFI~1.RIG")}, 2,
         str("'bad-shortname/LONGFI~1.RIG' has the form of a Windows short name (8.3), which can name another "
             "file")},
        {"utf8", {bad_entry("bad-utf8/\xff.rig")}, 1, str("'bad-utf8/\\xff.rig' isn't UTF-8")},
        {"segment", {{segment, '0', str("x"), {}, false}}, 1,
         string_printf(a, "'" STR_FMT "' has a name longer than 255 bytes, which rig doesn't unpack",
                       STR_ARG(segment))},
        {"path", {{path, '0', str("x"), {}, false}}, 1,
         string_printf(a, "'" STR_FMT "...' is a path longer than 4096 bytes, which rig doesn't unpack",
                       STR_ARG(string_slice(path, 0, 100)))},
        {"deep", {{deep, '0', str("x"), {}, false}}, 1,
         string_printf(a, "'" STR_FMT "...' is a path longer than 3072 bytes below its top directory, which rig "
                          "doesn't unpack",
                       STR_ARG(string_slice(deep, 0, 100)))},
    };
    String why = {};
    for (Bad_Entries &bad : table) {
        if (why.count) break;
        why = add_bad_archive(a, bad.tag, tar_gz(a, {bad.entries, bad.count, bad.count}, {}), bad.reason);
    }

    // Whole archives that aren't right: a header whose checksum is wrong
    // (its time changed after it was sealed), data cut short, a block that
    // isn't tar, a base-256 size (GNU's: the high bit of its first byte),
    // bytes that aren't gzip, and gzip whose CRC-32 isn't its data's (a
    // byte of the data's padding changed).
    Tar_Entry one[] = {bad_entry("bad-header/a.rig")};
    String tar = tar_build(a, {one, 1, 1}, {});
    u8 *bytes = (u8 *)tar.data;  // tar_build's, in the arena, so ours to change
    bytes[136] = '1';
    if (!why.count) {
        why = add_bad_archive(a, "header", gzipped(a, tar),
                              str("the header of 'bad-header/a.rig' has a wrong checksum"));
    }
    Tar_Entry large[] = {{str("bad-short/a.rig"), '0', string_printf(a, "%01000d", 0), {}, false}};
    tar = tar_build(a, {large, 1, 1}, {});
    if (!why.count) {
        why = add_bad_archive(a, "short", gzipped(a, string_slice(tar, 0, 512 + 600)),
                              str("it's cut short, in 'bad-short/a.rig'"));
    }
    if (!why.count) {
        why = add_bad_archive(a, "nottar", gzipped(a, string_printf(a, "%0512d", 0)), str("it isn't a tar archive"));
    }
    Tar_Entry huge[] = {bad_entry("bad-huge/a.rig")};
    tar = tar_build(a, {huge, 1, 1}, {});
    bytes = (u8 *)tar.data;
    memset(bytes + 124, 0, 12);
    bytes[124] = 0x80;
    bytes[135] = 1;
    tar_seal_header(bytes);
    if (!why.count) {
        why = add_bad_archive(a, "huge", gzipped(a, tar), str("'bad-huge/a.rig' is larger than rig unpacks"));
    }
    if (!why.count) why = add_bad_archive(a, "notgzip", str("this isn't gzip\n"), str("it isn't gzip-compressed"));
    tar = tar_build(a, {one, 1, 1}, {});
    String other = string_copy(a, tar);
    ((u8 *)other.data)[600] = 'y';
    if (!why.count) {
        why = add_bad_archive(a, "crc", gzip_wrap(a, deflate_stored(a, tar), other, 0),
                              str("its CRC-32 doesn't match what it unpacks to"));
    }
    return why;
}

// Packs every test archive (see the header): each tests/archives/LIB/TAG
// into .build/tests/archives/LIB/TAG.tar.gz, greetings v0.1.0 again with
// "Howdy, " for "Hello, " as greetings-tampered/v0.1.0.tar.gz, rig-shout
// v1.0.0 again as rig-my-lib/v1.0.0.tar.gz, json v0.1.0 again with its
// lock's utf8 line at NO_TREE as json-badsum/v0.1.0.tar.gz, and with it at
// v9.9.9 as json-unreachable/v0.1.0.tar.gz, bytes v1.0.0 again
// with a third lock line named x-y as bytes-badlock/v1.0.0.tar.gz, the bad
// ones, and bad/no_module.tar.gz, a tree with no module.rig. {} when
// they're all written, otherwise why not.
static String pack_test_archives(Arena *a) {
    os_remove_tree(str(".build/tests/archives"));
    os_make_directory(str(".build/tests/archives"));
    Array<String> libraries = {};
    if (!os_list_directory(a, str("tests/archives"), &libraries)) {
        return string_printf(a, "can't list tests/archives: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = {};
    for (s64 i = 0; !why.count && i < libraries.count; i++) {
        String library = string_printf(a, "tests/archives/" STR_FMT, STR_ARG(libraries[i]));
        Array<String> tags = {};
        os_list_directory(a, library, &tags);
        for (s64 k = 0; !why.count && k < tags.count; k++) {
            why = pack_library(a, string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(library), STR_ARG(tags[k])),
                               string_printf(a, STR_FMT "-" STR_FMT, STR_ARG(libraries[i]), STR_ARG(tags[k])),
                               string_printf(a, ".build/tests/archives/" STR_FMT "/" STR_FMT ".tar.gz",
                                             STR_ARG(libraries[i]), STR_ARG(tags[k])));
        }
        array_free(&tags);
    }
    array_free(&libraries);
    if (!why.count) {
        why = pack_library(a, str("tests/archives/greetings/v0.1.0"), str("greetings-tampered-v0.1.0"),
                           str(".build/tests/archives/greetings-tampered/v0.1.0.tar.gz"), "words.rig", "Hello, ",
                           "Howdy, ");
    }
    if (!why.count) {
        why = pack_library(a, str("tests/archives/rig-shout/v1.0.0"), str("rig-my-lib-v1.0.0"),
                           str(".build/tests/archives/rig-my-lib/v1.0.0.tar.gz"));
    }
    if (!why.count) {
        why = pack_library(a, str("tests/archives/json/v0.1.0"), str("json-badsum-v0.1.0"),
                           str(".build/tests/archives/json-badsum/v0.1.0.tar.gz"), "rig.lock", UTF8_V120, NO_TREE);
    }
    if (!why.count) {
        why = pack_library(a, str("tests/archives/json/v0.1.0"), str("json-unreachable-v0.1.0"),
                           str(".build/tests/archives/json-unreachable/v0.1.0.tar.gz"), "rig.lock", "v1.2.0",
                           "v9.9.9");
    }
    if (!why.count) {
        const char *bad = string_cstr(a, string_printf(a, "module bytes\nx-y  file://../bytes  v1.0.0  %s\n",
                                                       BYTES_V100));
        why = pack_library(a, str("tests/archives/bytes/v1.0.0"), str("bytes-badlock-v1.0.0"),
                           str(".build/tests/archives/bytes-badlock/v1.0.0.tar.gz"), "rig.lock", "module bytes\n",
                           bad);
    }
    if (!why.count) why = pack_bad_archives(a);
    if (!why.count) {
        Tar_Entry no_module[] = {bad_entry("no_module/", '5'), bad_entry("no_module/lib.rig", '0', "x :: 1;\n")};
        String bytes = tar_gz(a, {no_module, 2, 2}, {});
        if (!write_test_file(str(".build/tests/archives/bad/no_module.tar.gz"), bytes)) {
            why = string_printf(a, "can't write bad/no_module.tar.gz: " STR_FMT, STR_ARG(os_error_message(a)));
        }
    }
    return why;
}

// Sets RIG_CACHE to `cache`, absolute (variable_set): main sets the
// runner's own so, for every program, and each lock case its own, for its
// job's programs alone.
static void set_rig_cache(Arena *a, String cache) {
    variable_set(a, "RIG_CACHE", string_cstr(a, cache));
}

// A lock case's place: its directory under .build/tests/lock, emptied and
// made again, and its own cache in it (cache, absolute), which RIG_CACHE
// names for the programs the case's job starts (lock_case_start), every
// other job's still the runner's.
struct Lock_Case {
    String dir;    // from the repository's root
    String cache;  // absolute, with the host's separators
};

static Lock_Case lock_case_start(Arena *a, const char *name, const char *cache_name = "cache") {
    Lock_Case c = {};
    c.dir = string_printf(a, ".build/tests/lock/%s", name);
    // os_remove_tree takes the path in UTF-16 on Windows, so a last run's
    // "cache dir é" goes too, and its tree isn't found already there.
    os_remove_tree(c.dir);
    os_make_directories(c.dir);
    c.cache = path_absolute(a, os_current_directory(a), string_printf(a, STR_FMT "/%s", STR_ARG(c.dir), cache_name),
                            HOST_IS_WINDOWS);
    set_rig_cache(a, c.cache);
    return c;
}

// {} when no rig.lock is in `dir` or a directory above it, up to the root;
// otherwise why a case that needs none can't run. A case that runs rig
// with no lock of its own checks this first: rig fetch and rig get look
// for the nearest lock up to the root, past the repository's, so one above
// the checkout (a clone under a Rig project, or a ~/rig.lock) would be
// theirs, and rig get would add its line to that file, outside the tests.
static String expect_no_lock_above(Arena *a, String dir) {
    String at = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
    for (;;) {
        String lock = path_absolute(a, at, str("rig.lock"), HOST_IS_WINDOWS);
        if (os_file_exists(lock)) {
            return string_printf(a,
                                 "'" STR_FMT "' would be this case's lock, so it wasn't run; move it, or the "
                                 "checkout",
                                 STR_ARG(lock));
        }
        String parent = path_absolute(a, at, str(".."), HOST_IS_WINDOWS);
        if (string_eq(parent, at)) return {};
        at = parent;
    }
}

// What the cache directory `cache` holds: {} when it's its trees `trees`
// (sha256-* names, sorted, separated by spaces) and nothing else, no
// .partial-* directory among them; otherwise what it holds. A cache that
// isn't there holds nothing.
static String expect_cache(Arena *a, String cache, const char *trees) {
    Array<String> names = {};
    os_list_directory(a, cache, &names);
    String held = {};
    for (s64 i = 0; i < names.count; i++) {
        held = held.count ? string_printf(a, STR_FMT " " STR_FMT, STR_ARG(held), STR_ARG(names[i])) : names[i];
    }
    array_free(&names);
    if (string_eq(held, str(trees))) return {};
    return string_printf(a, "the cache holds \"" STR_FMT "\", expected \"%s\"", STR_ARG(held), trees);
}

// A file:// URL of the test archives' LIB directory.
static String archives_url(Arena *a, const char *library) {
    return string_printf(a, "file://" STR_FMT "/%s", STR_ARG(ARCHIVES_URL), library);
}

// The program most lock cases build: greet's library called with "lock",
// so a build reaches greet's tree (fetch_fills_the_cache writes its own,
// which calls shout's too).
static const char *GREET_MAIN = "#import \"greet\";\n\nmain :: () {\n    greet(\"lock\");\n}\n";

// Builds main.rig in `dir` (-o main) and runs it, which must print `out`.
// {} when it does, otherwise why not.
static String build_and_run_main(Arena *a, String rig, String dir, String out) {
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &r, &why, "build", "main.rig", "-o", "main")) return why;
    if (r.exit_code != 0) {
        return with_stderr(
            a, string_printf(a, "rig build exited with " STR_FMT, STR_ARG(exit_code_text(a, r.exit_code))), r.err);
    }
    Array<String> argv = {};
    array_add(&argv, string_printf(a, STR_FMT "/main%s", STR_ARG(dir), EXE));
    bool started = run(a, argv, {}, &r, &why);
    array_free(&argv);
    if (!started) return why;
    return expect_result(a, "main", &r, 0, out, {});
}

// fetch_fills_the_cache: a lock of two libraries and an empty cache. A
// build fails, since its import's tree isn't there; rig fetch fetches both,
// in the lock's order, leaving their trees and nothing else; the build then
// works; and a second rig fetch has nothing to do.
static String fetch_fills_the_cache_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "fills");
    String lock = string_printf(a, "rig.lock 1\ngreet " STR_FMT " v0.1.0 %s\nshout " STR_FMT " v1.0.0 %s\n",
                                STR_ARG(archives_url(a, "greetings")), GREETINGS_V010,
                                STR_ARG(archives_url(a, "rig-shout")), SHOUT_V100);
    const char *main_rig = "#import \"greet\";\n#import \"shout\";\n\nmain :: () {\n    greet(\"fetch\");\n"
                           "    shout(\"loud\");\n}\n";
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(c.dir)), lock) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(c.dir)), str(main_rig))) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "build", "main.rig", "-o", "main")) return why;
    why = expect_result(a, "rig build before rig fetch", &r, 1, {},
                        str("main.rig:1:9: error: 'greet' (v0.1.0) isn't in the cache; run rig fetch\n"
                            "    #import \"greet\";\n"
                            "            ^\n"
                            "main.rig:2:9: error: 'shout' (v1.0.0) isn't in the cache; run rig fetch\n"
                            "    #import \"shout\";\n"
                            "            ^\n"));
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched greet v0.1.0\nfetched shout v1.0.0\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, string_cstr(a, string_printf(a, "%s %s", GREETINGS_V010, SHOUT_V100)));
    if (why.count) return why;
    why = build_and_run_main(a, rig, c.dir, str("Hello, fetch\nloud!\n"));
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    return expect_result(a, "a second rig fetch", &r, 0, {}, {});
}

// fetch_from_a_subdirectory: rig fetch in app/sub finds app/rig.lock, and
// its file://../mirror/greetings is relative to app, the project, not to
// the directory rig runs in.
static String fetch_from_a_subdirectory_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "subdirectory");
    String archive = {};
    os_read_file(a, str(".build/tests/archives/greetings/v0.1.0.tar.gz"), &archive);
    String lock = string_printf(a, "rig.lock 1\ngreet file://../mirror/greetings v0.1.0 %s\n", GREETINGS_V010);
    String sub = string_printf(a, STR_FMT "/app/sub", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/mirror/greetings/v0.1.0.tar.gz", STR_ARG(c.dir)), archive) ||
        !write_test_file(string_printf(a, STR_FMT "/app/rig.lock", STR_ARG(c.dir)), lock) ||
        !os_make_directories(sub)) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, sub, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched greet v0.1.0\n"), {});
    if (why.count) return why;
    return expect_cache(a, c.cache, GREETINGS_V010);
}

// fetch_from_a_directory_with_a_space: the mirror is under "mirror dir é",
// written %20 in the URL, and the cache's directory and the project's have
// a space and an é too; rig fetch fills the cache, and a build reads it.
// Then, the cache emptied, the lock names the mirror by a URL relative to
// the project, its é escaped, and rig fetch fills the cache again.
static String fetch_from_a_directory_with_a_space_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "space", "cache dir \xC3\xA9");
    String archive = {};
    os_read_file(a, str(".build/tests/archives/greetings/v0.1.0.tar.gz"), &archive);
    String mirror = string_printf(a, STR_FMT "/mirror dir \xC3\xA9/greetings", STR_ARG(c.dir));
    String mirror_url = url_path(a, path_absolute(a, os_current_directory(a), mirror, HOST_IS_WINDOWS));
    String lock = string_printf(a, "rig.lock 1\ngreet file://" STR_FMT " v0.1.0 %s\n", STR_ARG(mirror_url),
                                GREETINGS_V010);
    String app = string_printf(a, STR_FMT "/app dir \xC3\xA9", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/v0.1.0.tar.gz", STR_ARG(mirror)), archive) ||
        !write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), lock) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(app)), str(GREET_MAIN))) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!ends_with(mirror_url, "/mirror%20dir%20\xC3\xA9/greetings")) {
        return string_printf(a, "the URL's directory is " STR_FMT, STR_ARG(mirror_url));
    }
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, app, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched greet v0.1.0\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;
    why = build_and_run_main(a, rig, app, str("Hello, lock\n"));
    if (why.count) return why;

    os_remove_tree(c.cache);
    lock = string_printf(a, "rig.lock 1\ngreet file://../mirror%%20dir%%20%%C3%%A9/greetings v0.1.0 %s\n",
                         GREETINGS_V010);
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), lock)) {
        return string_printf(a, "can't write the relative rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!run_rig_in(a, rig, app, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch by a relative URL", &r, 0, str("fetched greet v0.1.0\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;
    return build_and_run_main(a, rig, app, str("Hello, lock\n"));
}

// Writes a lock case's rig.lock, `text` after its format line. {} when it
// did, otherwise why not.
static String write_case_lock(Arena *a, const Lock_Case *c, String text) {
    String lock = string_printf(a, "rig.lock 1\n" STR_FMT, STR_ARG(text));
    if (write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(c->dir)), lock)) return {};
    return string_printf(a, "can't write the case's rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
}

// fetch_checksum_mismatch: an archive whose files aren't those of the
// lock's checksum is said, with both checksums, and nothing is stored.
static String fetch_checksum_mismatch_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "mismatch");
    String url = archives_url(a, "greetings-tampered");
    String why =
        write_case_lock(a, &c, string_printf(a, "greet " STR_FMT " v0.1.0 %s\n", STR_ARG(url), GREETINGS_V010));
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    String err = string_printf(a,
                               "rig: error: 'greet' (v0.1.0) from " STR_FMT " has the checksum %s, but rig.lock says "
                               "%s; nothing was stored\n",
                               STR_ARG(url), GREETINGS_TAMPERED, GREETINGS_V010);
    why = expect_result(a, "rig fetch", &r, 1, {}, err);
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// fetch_refuses_bad_archives: a lock with a line for each bad archive, as
// tags of file://ARCHIVES/bad: each is refused, in the lock's order, its
// path and its reason said, and nothing is stored. bad_archives is read
// without runner_lock: the lock cases need the archives' job, which filled
// it, and ended, before they start.
static String fetch_refuses_bad_archives_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "bad");
    String lines = {}, err = {};
    String url = archives_url(a, "bad");
    for (s64 i = 0; i < bad_archives.count; i++) {
        Bad_Archive bad = bad_archives[i];
        // A checksum of each line's own, as one library's files have one
        // name in a lock: the line's number in its last hex digits.
        lines = string_printf(a, STR_FMT "bad_" STR_FMT " " STR_FMT " " STR_FMT " sha256-%064llx\n", STR_ARG(lines),
                              STR_ARG(bad.tag), STR_ARG(url), STR_ARG(bad.tag), (unsigned long long)i + 1);
        err = string_printf(a, STR_FMT "rig: error: " STR_FMT "%cbad%c" STR_FMT ".tar.gz: " STR_FMT "\n", STR_ARG(err),
                            STR_ARG(ARCHIVES), HOST_IS_WINDOWS ? '\\' : '/', HOST_IS_WINDOWS ? '\\' : '/',
                            STR_ARG(bad.tag), STR_ARG(bad.reason));
    }
    if (!bad_archives.count) return str("there are no bad archives: they weren't packed");
    String why = write_case_lock(a, &c, lines);
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 1, {}, err);
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// fetch_missing_archive: a tag with no archive in the directory is the
// system's reason the archive can't be read, its path absolute.
static String fetch_missing_archive_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "missing");
    String why = write_case_lock(
        a, &c, string_printf(a, "greet " STR_FMT " v9 %s\n", STR_ARG(archives_url(a, "greetings")), GREETINGS_V010));
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    String err = string_printf(a,
                               "rig: error: 'greet' (v9): cannot read '" STR_FMT "%cgreetings%cv9.tar.gz': " STR_FMT
                               "\n",
                               STR_ARG(ARCHIVES), separator, separator, STR_ARG(no_such_file_message(a)));
    return expect_result(a, "rig fetch", &r, 1, {}, err);
}

// fetch_without_a_lock: with no rig.lock in the directory or above it,
// rig fetch says so. No rig.lock may be in its directory or above it,
// which expect_no_lock_above checks before rig runs.
static String fetch_without_a_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "no-lock");
    String why = expect_no_lock_above(a, c.dir);
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    String dir = path_absolute(a, os_current_directory(a), c.dir, HOST_IS_WINDOWS);
    String err = string_printf(a, "rig: error: there's no rig.lock in '" STR_FMT "' or above it; rig get makes one\n",
                               STR_ARG(dir));
    return expect_result(a, "rig fetch", &r, 1, {}, err);
}

// fetch_verify: rig fetch --verify fetches a tree the cache doesn't hold,
// as rig fetch does, and says one that has its checksum still is verified;
// a build trusts a tree by its name, so one changed in the cache builds as
// changed, and rig fetch leaves it as it is, saying nothing; rig fetch
// --verify then says it changed, with its files' checksum, exits 1, and
// leaves it as it is too.
static String fetch_verify_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "verify");
    String why = write_case_lock(
        a, &c,
        string_printf(a, "greet " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "greetings")), GREETINGS_V010));
    if (why.count) return why;
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(c.dir)), str(GREET_MAIN))) {
        return string_printf(a, "can't write main.rig: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch", "--verify")) return why;
    why = expect_result(a, "rig fetch --verify of an empty cache", &r, 0, str("fetched greet v0.1.0\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch", "--verify")) return why;
    why = expect_result(a, "rig fetch --verify", &r, 0, str("verified greet v0.1.0\n"), {});
    if (why.count) return why;

    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    String tree = string_printf(a, STR_FMT "%c%s", STR_ARG(c.cache), separator, GREETINGS_V010);
    String words = string_printf(a, STR_FMT "%cwords.rig", STR_ARG(tree), separator);
    String yo = str("#scope_module\nsalutation :: () -> string { return \"Yo, \"; }\n");
    if (!os_write_file(words, yo)) {
        return string_printf(a, "can't change " STR_FMT ": " STR_FMT, STR_ARG(words), STR_ARG(os_error_message(a)));
    }
    why = build_and_run_main(a, rig, c.dir, str("Yo, lock\n"));
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch of a changed tree", &r, 0, {}, {});
    if (why.count) return why;
    String now = {};
    os_read_file(a, words, &now);
    if (!string_eq(now, yo)) return str("rig fetch changed the tree");
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch", "--verify")) return why;
    String err = string_printf(a,
                               "rig: error: 'greet' (v0.1.0) has changed in the cache, at " STR_FMT
                               ": its files' checksum is %s; delete it and run rig fetch\n",
                               STR_ARG(tree), GREETINGS_YO);
    why = expect_result(a, "rig fetch --verify of a changed tree", &r, 1, {}, err);
    if (why.count) return why;
    now = {};
    os_read_file(a, words, &now);
    if (!string_eq(now, yo)) return str("rig fetch --verify changed the tree");
    return {};
}

// fetch_verify_link: on Linux, a link put in a fetched tree by hand is
// refused by rig fetch --verify, with the reason its files can't be hashed,
// never followed, and the tree is left as it is. (Windows makes a link only
// with a privilege a test can't count on.)
#ifndef _WIN32
static String fetch_verify_link_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "verify-link");
    String why = write_case_lock(
        a, &c,
        string_printf(a, "greet " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "greetings")), GREETINGS_V010));
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched greet v0.1.0\n"), {});
    if (why.count) return why;
    String link = string_printf(a, STR_FMT "/%s/link.rig", STR_ARG(c.cache), GREETINGS_V010);
    if (symlink("words.rig", string_cstr(a, link)) != 0) {
        return string_printf(a, "can't make " STR_FMT ": " STR_FMT, STR_ARG(link), STR_ARG(os_error_message(a)));
    }
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch", "--verify")) return why;
    why = expect_result(a, "rig fetch --verify of a tree with a link", &r, 1, {},
                        string_printf(a, "rig: error: 'greet' (v0.1.0): '" STR_FMT "' in the cache is a link\n",
                                      STR_ARG(link)));
    if (why.count) return why;
    if (os_file_kind(link) != FILE_KIND_LINK) return str("rig fetch --verify removed the link");
    return expect_cache(a, c.cache, GREETINGS_V010);
}
#endif

// fetch_long_paths: a library whose file is deep below its top, past 300
// characters below the tree's directory, so past Windows' 260 in the cache:
// rig get adds it, rig fetch fetches it again into an empty cache, rig
// fetch --verify hashes it back, and a program builds with it, on Windows
// as on Linux. The archive is written here, not kept in tests/archives,
// whose checkout would need long paths too.
static String fetch_long_paths_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "long-paths");
    String deep = {};
    for (int i = 0; i < 5; i++) {
        deep = string_printf(a, STR_FMT "%sa-directory-%d-whose-name-is-long-enough-to-add-up-quickly",
                             STR_ARG(deep), i ? "/" : "", i);
    }
    String module = string_printf(a,
                                  "#import \"Basic\";\n#load \"" STR_FMT "/far.rig\";\n\n"
                                  "far :: () {\n    print_line(far_word());\n}\n",
                                  STR_ARG(deep));
    Tar_Entry entries[] = {
        bad_entry("far-v1/", '5'),
        {string_printf(a, "far-v1/" STR_FMT "/far.rig", STR_ARG(deep)), '0',
         str("#scope_module\nfar_word :: () -> string { return \"far\"; }\n"), {}, false},
        {str("far-v1/module.rig"), '0', module, {}, false},
    };
    String mirror = string_printf(a, STR_FMT "/mirror/rig-far", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/v1.tar.gz", STR_ARG(mirror)), tar_gz(a, {entries, 3, 3}, {})) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(c.dir)),
                         str("#import \"far\";\n\nmain :: () {\n    far();\n}\n"))) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, c.dir);
    if (why.count) return why;
    Process_Result r = {};
    String word = string_printf(a, "file://mirror/rig-far@v1");
    if (!run_rig_in(a, rig, c.dir, &r, &why, "get", string_cstr(a, word))) return why;
    why = expect_result(a, "rig get", &r, 0, str("added far v1\n"), {});
    if (why.count) return why;
    // The tree's name, the lock's last word.
    String lock = {};
    os_read_file(a, string_printf(a, STR_FMT "/rig.lock", STR_ARG(c.dir)), &lock);
    s64 at = lock.count;
    while (at > 0 && lock.data[at - 1] != ' ') at--;
    String checksum = string_slice(lock, at, lock.count - at - 1);
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    String file = string_printf(a, STR_FMT "%c" STR_FMT "%c" STR_FMT "/far.rig", STR_ARG(c.cache), separator,
                                STR_ARG(checksum), separator, STR_ARG(deep));
    if (file.count <= 300 || os_file_kind(file) != FILE_KIND_FILE) {
        return string_printf(a, "rig get didn't install " STR_FMT, STR_ARG(file));
    }
    if (!os_remove_tree(c.cache)) {
        return string_printf(a, "can't empty the cache: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched far v1\n"), {});
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch", "--verify")) return why;
    why = expect_result(a, "rig fetch --verify", &r, 0, str("verified far v1\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, string_cstr(a, checksum));
    if (why.count) return why;
    return build_and_run_main(a, rig, c.dir, str("far\n"));
}

// fetch_bad_lock: a lock that isn't right is said by rig fetch as a build
// says it, its path and line first, and nothing is fetched.
static String fetch_bad_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "bad-lock");
    String why = write_case_lock(
        a, &c, string_printf(a, "greet " STR_FMT " v0.1.0 sha256-AB\n", STR_ARG(archives_url(a, "greetings"))));
    if (why.count) return why;
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(c.dir)), str(GREET_MAIN))) {
        return string_printf(a, "can't write main.rig: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String lock = path_absolute(a, os_current_directory(a), string_printf(a, STR_FMT "/rig.lock", STR_ARG(c.dir)),
                                HOST_IS_WINDOWS);
    String err = string_printf(a,
                               "rig: error: " STR_FMT ":2: 'sha256-AB' isn't a checksum; a checksum is sha256- and 64 "
                               "lowercase hex digits\n",
                               STR_ARG(lock));
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 1, {}, err);
    if (why.count) return why;
    why = expect_cache(a, c.cache, "");
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "build", "main.rig", "-o", "main")) return why;
    return expect_result(a, "rig build", &r, 1, {}, err);
}

// fetch_bad_url: a file:// URL file_url_archive refuses is said after the
// library's name and tag, and the lines after it are fetched all the same.
static String fetch_bad_url_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "bad-url");
    String why = write_case_lock(a, &c,
                                 string_printf(a,
                                               "json file://x%%2 v0.1.0 %s\n"
                                               "greet " STR_FMT " v0.1.0 %s\n",
                                               NO_TREE, STR_ARG(archives_url(a, "greetings")), GREETINGS_V010));
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 1, str("fetched greet v0.1.0\n"),
                        str("rig: error: 'json' (v0.1.0): 'file://x%2' has a bad escape\n"));
    if (why.count) return why;
    return expect_cache(a, c.cache, GREETINGS_V010);
}

// fetch_cannot_install: a tree that can't be installed, as RIG_CACHE names
// a regular file, is said after the library's name and tag with
// cache_install's reason, rig fetch exits 1, and the file is left. The
// system's reason after the path differs by host, so it's taken as rig
// gives it, as long as it's one line and not empty.
static String fetch_cannot_install_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "cannot-install");
    String why = write_case_lock(
        a, &c,
        string_printf(a, "greet " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "greetings")), GREETINGS_V010));
    if (why.count) return why;
    if (!os_write_file(c.cache, str("not a directory\n"))) {
        return string_printf(a, "can't write " STR_FMT ": " STR_FMT, STR_ARG(c.cache), STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    String prefix = string_printf(a, "rig: error: 'greet' (v0.1.0): cannot write '" STR_FMT "': ", STR_ARG(c.cache));
    String err = string_printf(a, STR_FMT "REASON\n", STR_ARG(prefix));
    if (starts_with(r.err, string_cstr(a, prefix)) && ends_with(r.err, "\n")) {
        String reason = string_slice(r.err, prefix.count, r.err.count - prefix.count - 1);
        if (reason.count && !memchr(reason.data, '\n', (size_t)reason.count)) err = r.err;
    }
    why = expect_result(a, "rig fetch", &r, 1, {}, err);
    if (why.count) return why;
    if (os_file_kind(c.cache) != FILE_KIND_FILE) return str("rig fetch changed the file RIG_CACHE names");
    return {};
}

// The variables that name the cache on this host (RIG_CACHE, then
// LOCALAPPDATA, or XDG_CACHE_HOME and HOME), and cache_directory's reason
// when none is set.
#ifdef _WIN32
static const char *CACHE_VARIABLES[] = {"RIG_CACHE", "LOCALAPPDATA"};
static const char *NO_CACHE_DIRECTORY = "there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set";
#else
static const char *CACHE_VARIABLES[] = {"RIG_CACHE", "XDG_CACHE_HOME", "HOME"};
static const char *NO_CACHE_DIRECTORY = "there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set";
#endif
static const s64 CACHE_VARIABLE_COUNT = sizeof(CACHE_VARIABLES) / sizeof(CACHE_VARIABLES[0]);

// Unsets every one of CACHE_VARIABLES, for the programs the case's job
// starts from now, keeping in saved[] (CACHE_VARIABLE_COUNT of them) what
// each was for them: RIG_CACHE the case's own cache (lock_case_start).
static void cache_variables_unset(Arena *a, Saved_Variable *saved) {
    for (s64 i = 0; i < CACHE_VARIABLE_COUNT; i++) {
        saved[i] = variable_saved(a, CACHE_VARIABLES[i]);
        variable_set(a, CACHE_VARIABLES[i], nullptr);
    }
}

// Puts back the variables cache_variables_unset unset, as they were.
static void cache_variables_restore(Arena *a, const Saved_Variable *saved) {
    for (s64 i = 0; i < CACHE_VARIABLE_COUNT; i++) variable_restore(a, &saved[i]);
}

// fetch_without_a_cache_directory: with RIG_CACHE and the host's variables
// unset (cache_variables_unset), and put back after, a lock with a
// dependency line is cache_directory's reason, exit 1, and nothing
// fetched; a lock with none needs no cache, so it's 0, saying nothing.
static String fetch_without_a_cache_directory_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "no-cache");
    String why = write_case_lock(
        a, &c,
        string_printf(a, "greet " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "greetings")), GREETINGS_V010));
    if (why.count) return why;
    String empty = string_printf(a, STR_FMT "/empty", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(empty)), str("rig.lock 1\n"))) {
        return string_printf(a, "can't write empty/rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Saved_Variable saved[3] = {};
    cache_variables_unset(a, saved);
    Process_Result r = {};
    bool started = run_rig_in(a, rig, c.dir, &r, &why, "fetch");
    if (started) {
        why = expect_result(a, "rig fetch", &r, 1, {}, string_printf(a, "rig: error: %s\n", NO_CACHE_DIRECTORY));
    }
    if (started && !why.count) started = run_rig_in(a, rig, empty, &r, &why, "fetch");
    if (started && !why.count) why = expect_result(a, "rig fetch of a lock with no dependencies", &r, 0, {}, {});
    cache_variables_restore(a, saved);
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// A file:// URL of the test archives' LIB directory as rig get is given it:
// the directory as it is, with '/' for each separator, never escaped, which
// rig get does itself (file_url_written), so a lock rig get writes holds
// archives_url's escaped form.
static String archives_get_url(Arena *a, const char *library) {
    String typed = string_printf(a, "file://" STR_FMT "/%s", STR_ARG(ARCHIVES), library);
    return HOST_IS_WINDOWS ? replace_all(a, typed, "\\", str("/")) : typed;
}

// `RIG get WORD [as NAME]` for the test archives' LIB at `tag`, as
// archives_get_url names it.
static bool rig_get(Arena *a, String rig, String dir, Process_Result *r, String *why, const char *library,
                    const char *tag, const char *name = nullptr) {
    String word = string_printf(a, STR_FMT "@%s", STR_ARG(archives_get_url(a, library)), tag);
    return run_rig_in(a, rig, dir, r, why, "get", string_cstr(a, word), name ? "as" : nullptr, name);
}

// What the rig.lock in `dir` holds after `what`, the command run (`rig
// get of json`, `rig remove json`), which failures name: {} when it's
// `lock`, or, when `lock` is null, when there's none, and no
// rig.lock.partial-PID is left beside it; otherwise what it holds, or the
// file left.
static String expect_lock(Arena *a, String dir, const char *what, const char *lock) {
    Array<String> names = {};
    os_list_directory(a, dir, &names);
    String left = {};
    for (s64 i = 0; i < names.count && !left.count; i++) {
        if (starts_with(names[i], "rig.lock.partial-")) left = names[i];
    }
    array_free(&names);
    if (left.count) {
        return string_printf(a, "%s left " STR_FMT " in " STR_FMT, what, STR_ARG(left), STR_ARG(dir));
    }
    String path = string_printf(a, STR_FMT "/rig.lock", STR_ARG(dir));
    String text = {};
    bool there = os_read_file(a, path, &text);
    if (!lock) {
        return there ? string_printf(a, "%s made a rig.lock: \"" STR_FMT "\"", what, STR_ARG(text)) : String{};
    }
    if (!there) return string_printf(a, "%s: there's no rig.lock", what);
    if (string_eq(text, str(lock))) return {};
    return first_difference(a, string_cstr(a, string_printf(a, "%s: rig.lock", what)), str(lock), text);
}

// The characters of `s`, UTF-8's, not its bytes: a lock's columns are as
// wide as their longest entry's characters (spec 10.9), so a URL holding a
// path outside ASCII (C:/Users/João) lines up as an editor shows it.
static int characters(String s) {
    int n = 0;
    for (s64 i = 0; i < s.count; i++) n += (s.data[i] & 0xC0) != 0x80;
    return n;
}

// The larger of the characters of `x` and `y`: a column's width.
static int wider(String x, String y) {
    return characters(x) > characters(y) ? characters(x) : characters(y);
}

// A lock's line as rig get writes it, its columns `widths` characters wide
// (name, URL, tag), each padded with spaces to its width and then two more,
// then the checksum, then `ending`.
static String aligned_line(Arena *a, const int widths[3], String name, String url, const char *tag,
                           const char *checksum, const char *ending = "\n") {
    String columns[3] = {name, url, str(tag)};
    String line = {};
    for (int i = 0; i < 3; i++) {
        line = string_printf(a, STR_FMT STR_FMT "%*s", STR_ARG(line), STR_ARG(columns[i]),
                             widths[i] - characters(columns[i]) + 2, "");
    }
    return string_printf(a, STR_FMT "%s%s", STR_ARG(line), checksum, ending);
}

// The header rig get writes atop a lock it makes.
static const char *GET_HEADER = "# rig.lock: written by rig get; commit it\nrig.lock 1\n";

// greetings v0.2.0's checksum (GREETINGS_V010's kin).
static const char *GREETINGS_V020 = "sha256-274abc8524dc758a6a0593ae032219adf46d216f37cfd85b95fea1ceb884d099";

// The program the get cases build: greet's library called with "get".
static const char *GET_MAIN = "#import \"greet\";\n\nmain :: () {\n    greet(\"get\");\n}\n";

// get_creates_the_lock: rig get in a directory with no rig.lock above it
// makes one there, its header and the line, puts the tree in the cache,
// and a program then builds with it.
static String get_creates_the_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-creates");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(app)), str(GET_MAIN))) {
        return string_printf(a, "can't write main.rig: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0")) return why;
    why = expect_result(a, "rig get", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    String lock = string_printf(a, "%sgreet  " STR_FMT "  v0.1.0  %s\n", GET_HEADER,
                                STR_ARG(archives_url(a, "greetings")), GREETINGS_V010);
    why = expect_lock(a, app, "rig get", string_cstr(a, lock));
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;
    return build_and_run_main(a, rig, app, str("Hello, get\n"));
}

// get_names: a library is named as NAME, else by its own lock's module
// line (greetings' says greet), else by its URL's last segment without
// rig- (rig-shout is shout); but a library already in the lock under one
// name can't be added under another, and the lock is left as it was.
static String get_names_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-names");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    String other = string_printf(a, STR_FMT "/other", STR_ARG(c.dir));
    if (!os_make_directories(app) || !os_make_directories(other)) {
        return string_printf(a, "can't make the case's directories: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0")) return why;
    why = expect_result(a, "rig get of greetings", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "rig-shout", "v1.0.0")) return why;
    why = expect_result(a, "rig get of rig-shout", &r, 0, str("added shout v1.0.0\n"), {});
    if (why.count) return why;
    String greetings = archives_url(a, "greetings"), shout = archives_url(a, "rig-shout");
    int widths[3] = {5, wider(greetings, shout), 6};
    String lock = string_printf(a, "%s" STR_FMT STR_FMT, GET_HEADER,
                                STR_ARG(aligned_line(a, widths, str("greet"), greetings, "v0.1.0", GREETINGS_V010)),
                                STR_ARG(aligned_line(a, widths, str("shout"), shout, "v1.0.0", SHOUT_V100)));
    why = expect_lock(a, app, "rig get of rig-shout", string_cstr(a, lock));
    if (why.count) return why;

    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0", "hello")) return why;
    why = expect_result(a, "rig get as hello", &r, 1, {},
                        string_printf(a,
                                      "rig: error: " STR_FMT " is already in rig.lock as 'greet'; a library has one "
                                      "name in a project\n",
                                      STR_ARG(greetings)));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get as hello", string_cstr(a, lock));
    if (why.count) return why;

    // The same directory spelled otherwise is the same library: with a '/'
    // after it, and on Windows with file:/// before its drive, in the other
    // case. Its line is the one asked for already, and it can't have a
    // second name. Each spelling, as typed and as rig get writes it.
    String typed = archives_get_url(a, "greetings");
    String spellings[2] = {string_printf(a, STR_FMT "/", STR_ARG(typed))};
    String written[2] = {string_printf(a, STR_FMT "/", STR_ARG(greetings))};
    if (HOST_IS_WINDOWS) {
        // file://C:/... as file:///c:/...
        spellings[1] = string_printf(a, "file:///%c" STR_FMT, typed.data[7] | 0x20,
                                     STR_ARG(string_slice(typed, 8, typed.count - 8)));
        written[1] = string_printf(a, "file:///%c" STR_FMT, greetings.data[7] | 0x20,
                                   STR_ARG(string_slice(greetings, 8, greetings.count - 8)));
    }
    for (s64 i = 0; i < 2 && spellings[i].count; i++) {
        String word = string_printf(a, STR_FMT "@v0.1.0", STR_ARG(spellings[i]));
        const char *what = string_cstr(a, string_printf(a, "rig get " STR_FMT, STR_ARG(word)));
        if (!run_rig_in(a, rig, app, &r, &why, "get", string_cstr(a, word))) return why;
        why = expect_result(a, what, &r, 0, str("greet v0.1.0 is in rig.lock already\n"), {});
        if (why.count) return why;
        why = expect_lock(a, app, what, string_cstr(a, lock));
        if (why.count) return why;
        what = string_cstr(a, string_printf(a, "rig get " STR_FMT " as hello", STR_ARG(word)));
        if (!run_rig_in(a, rig, app, &r, &why, "get", string_cstr(a, word), "as", "hello")) return why;
        why = expect_result(a, what, &r, 1, {},
                            string_printf(a,
                                          "rig: error: " STR_FMT " is already in rig.lock as 'greet'; a library has "
                                          "one name in a project\n",
                                          STR_ARG(written[i])));
        if (why.count) return why;
        why = expect_lock(a, app, what, string_cstr(a, lock));
        if (why.count) return why;
    }

    if (!rig_get(a, rig, other, &r, &why, "greetings", "v0.1.0", "hello")) return why;
    why = expect_result(a, "rig get as hello in another project", &r, 0, str("added hello v0.1.0\n"), {});
    if (why.count) return why;
    lock = string_printf(a, "%shello  " STR_FMT "  v0.1.0  %s\n", GET_HEADER, STR_ARG(greetings), GREETINGS_V010);
    return expect_lock(a, other, "rig get as hello in another project", string_cstr(a, lock));
}

// Makes CACHE/NO_TREE in a lock case's cache, an empty tree: rig get reads
// every direct line's own lock (issue #255), from its tree in the cache
// when it's there, trusted by its name, and a tree with no rig.lock needs
// nothing. So a case whose lock has a direct line at NO_TREE, which no
// archive holds, can run rig get. {} when it's made, otherwise why not.
static String make_no_tree(Arena *a, const Lock_Case *c) {
    if (os_make_directories(string_printf(a, STR_FMT "/%s", STR_ARG(c->cache), NO_TREE))) return {};
    return string_printf(a, "can't make the case's empty tree: " STR_FMT, STR_ARG(os_error_message(a)));
}

// get_updates: rig get of another tag replaces the name's line in its
// place, with the tag's checksum, and the lines are aligned again; the URL
// is the lock's, though rig get was given it with a '/' after it, the same
// directory. The program then builds with the new tag's files. The same
// again changes nothing, not a byte of the lock, even of one whose lines
// are a space apart and out of order; and of a line with a via, only the
// via goes, which rig get says. The other line's tree, at NO_TREE, is an
// empty one in the cache (make_no_tree).
static String get_updates_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-updates");
    String made = make_no_tree(a, &c);
    if (made.count) return made;
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    String greetings = archives_url(a, "greetings");
    // A lock whose other line is longer in every column, so greet's is
    // padded, as rig get leaves it.
    String lock = string_printf(a,
                                "rig.lock 1\n"
                                "greet          " STR_FMT "        v0.1.0      %s\n"
                                "longer_name    " STR_FMT "/longer  v0.1.0-rc1  %s\n",
                                STR_ARG(greetings), GREETINGS_V010, STR_ARG(greetings), NO_TREE);
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), lock) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(app)), str(GET_MAIN))) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!rig_get(a, rig, app, &r, &why, "greetings/", "v0.2.0")) return why;
    why = expect_result(a, "rig get of v0.2.0", &r, 0, str("updated greet v0.2.0 (was v0.1.0)\n"), {});
    if (why.count) return why;
    String longer = string_printf(a, STR_FMT "/longer", STR_ARG(greetings));
    int widths[3] = {11, characters(longer), 10};
    lock = string_printf(a, "rig.lock 1\n" STR_FMT STR_FMT,
                         STR_ARG(aligned_line(a, widths, str("greet"), greetings, "v0.2.0", GREETINGS_V020)),
                         STR_ARG(aligned_line(a, widths, str("longer_name"), longer, "v0.1.0-rc1", NO_TREE)));
    why = expect_lock(a, app, "rig get of v0.2.0", string_cstr(a, lock));
    if (why.count) return why;
    why = expect_cache(a, c.cache, string_cstr(a, string_printf(a, "%s %s", NO_TREE, GREETINGS_V020)));
    if (why.count) return why;
    why = build_and_run_main(a, rig, app, str("Hi, get\n"));
    if (why.count) return why;

    // Again, of a lock as it might be written by hand: a space between the
    // words, and the lines out of order. Written again it would be sorted
    // and aligned, so it's left as it is only if it isn't written at all.
    lock = string_printf(a, "rig.lock 1\nlonger_name " STR_FMT " v0.1.0-rc1 %s\ngreet " STR_FMT " v0.2.0 %s\n",
                         STR_ARG(longer), NO_TREE, STR_ARG(greetings), GREETINGS_V020);
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), lock)) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.2.0")) return why;
    why = expect_result(a, "rig get of v0.2.0 again", &r, 0, str("greet v0.2.0 is in rig.lock already\n"), {});
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of v0.2.0 again", string_cstr(a, lock));
    if (why.count) return why;

    // The same line with a via, as a library another needs has: asked for
    // itself, it's a direct dependency, written without its via.
    String via = string_printf(a, "rig.lock 1\ngreet " STR_FMT " v0.2.0 %s via longer_name\n", STR_ARG(greetings),
                               GREETINGS_V020);
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), via)) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.2.0")) return why;
    why = expect_result(a, "rig get of a line with via", &r, 0, str("greet v0.2.0 is a direct dependency now\n"), {});
    if (why.count) return why;
    lock = string_printf(a, "rig.lock 1\ngreet  " STR_FMT "  v0.2.0  %s\n", STR_ARG(greetings), GREETINGS_V020);
    return expect_lock(a, app, "rig get of a line with via", string_cstr(a, lock));
}

// One of get_refusals' cases: in the fresh directory CASE/NAME, holding the
// rig.lock `lock` when it isn't null, `RIG get WORD [as AS]` must exit 1,
// print nothing, and say `err` after "rig: error: "; the lock must be as it
// was (or still not there), and the cache empty.
static String expect_get_refused(Arena *a, String rig, const Lock_Case *c, const char *name, const char *lock,
                                 String word, const char *as, String err) {
    String dir = string_printf(a, STR_FMT "/%s", STR_ARG(c->dir), name);
    if (!os_make_directories(dir) ||
        (lock && !write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(dir)), str(lock)))) {
        return string_printf(a, "%s: can't write the case's files: " STR_FMT, name, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &r, &why, "get", string_cstr(a, word), as ? "as" : nullptr, as)) return why;
    why = expect_result(a, name, &r, 1, {}, string_printf(a, "rig: error: " STR_FMT "\n", STR_ARG(err)));
    if (why.count) return why;
    why = expect_lock(a, dir, name, lock);
    if (why.count) return why;
    why = expect_cache(a, c->cache, "");
    return why.count ? string_printf(a, "%s: " STR_FMT, name, STR_ARG(why)) : why;
}

// get_refusals: each refusal of rig get, said, exit 1, and nothing written,
// neither a lock nor a tree.
static String get_refusals_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-refusals");
    // Some refusals have no lock of their own.
    String above = expect_no_lock_above(a, c.dir);
    if (above.count) return above;
    String greetings = archives_url(a, "greetings");
    String typed = archives_get_url(a, "greetings");
    String at_v010 = string_printf(a, STR_FMT "@v0.1.0", STR_ARG(typed));
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    String bad = string_printf(a, STR_FMT "%cbad%c", STR_ARG(ARCHIVES), separator, separator);
    // CASE/a@b, a directory with no archives, by its absolute URL.
    String at_dir = path_absolute(a, os_current_directory(a), string_printf(a, STR_FMT "/a@b", STR_ARG(c.dir)),
                                  HOST_IS_WINDOWS);
    if (!os_make_directories(at_dir)) {
        return string_printf(a, "can't make " STR_FMT ": " STR_FMT, STR_ARG(at_dir), STR_ARG(os_error_message(a)));
    }
    String at_url = string_printf(a, "file://" STR_FMT, STR_ARG(at_dir));
    if (HOST_IS_WINDOWS) at_url = replace_all(a, at_url, "\\", str("/"));
    // A lock naming greet at another URL, and one pinning greet's v0.1.0 to
    // other files.
    const char *other_url =
        string_cstr(a, string_printf(a, "rig.lock 1\ngreet file:///elsewhere v0.1.0 %s\n", NO_TREE));
    const char *moved = string_cstr(
        a, string_printf(a, "rig.lock 1\ngreet " STR_FMT " v0.1.0 %s\n", STR_ARG(greetings), NO_TREE));
    // And one naming greet's v0.1.0 files at another directory.
    const char *same_files =
        string_cstr(a, string_printf(a, "rig.lock 1\ngreet file:///elsewhere v0.1.0 %s\n", GREETINGS_V010));
    struct Refusal {
        const char *name;
        const char *lock;  // null: none
        String word;
        const char *as;  // null: no as
        String err;
    };
    const Refusal refusals[] = {
        {"other-url", other_url, at_v010, nullptr,
         str("'greet' is already file:///elsewhere; choose another name with as NAME")},
        {"as-x-y", nullptr, at_v010, "x-y", str("'x-y' isn't a module's name; choose another with as NAME")},
        {"as-preload", nullptr, at_v010, "Preload", str("'Preload' is always rig's; choose another name with as NAME")},
        {"as-own-module", "rig.lock 1\nmodule app\n", at_v010, "app",
         str("'app' is this project's own module; choose another name with as NAME")},
        {"my-lib", nullptr, string_printf(a, STR_FMT "@v1.0.0", STR_ARG(archives_get_url(a, "rig-my-lib"))), nullptr,
         string_printf(a, "'my-lib', from " STR_FMT ", isn't a module's name; choose one with as NAME",
                       STR_ARG(archives_url(a, "rig-my-lib")))},
        {"no-module", "rig.lock 1\n", string_printf(a, STR_FMT "@no_module", STR_ARG(archives_get_url(a, "bad"))),
         nullptr,
         string_printf(a, STR_FMT "no_module.tar.gz: it has no module.rig in its top directory, so it's no Rig module",
                       STR_ARG(bad))},
        {"bad-archive", nullptr, string_printf(a, STR_FMT "@link", STR_ARG(archives_get_url(a, "bad"))), nullptr,
         string_printf(a, STR_FMT "link.tar.gz: 'bad-link/l.rig' is a symbolic link; rig unpacks only files and "
                          "directories",
                       STR_ARG(bad))},
        // No archive to name: the library is named by its URL, until its
        // files can name it.
        {"missing-tag", nullptr, string_printf(a, STR_FMT "@v9", STR_ARG(typed)), nullptr,
         string_printf(a, "'greetings' (v9): cannot read '" STR_FMT "%cgreetings%cv9.tar.gz': " STR_FMT,
                       STR_ARG(ARCHIVES), separator, separator, STR_ARG(no_such_file_message(a)))},
        {"no-tag", nullptr, typed, nullptr,
         string_printf(a, "'" STR_FMT "' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0",
                       STR_ARG(typed))},
        {"empty-tag", nullptr, string_printf(a, STR_FMT "@", STR_ARG(typed)), nullptr,
         string_printf(a, "'" STR_FMT "@' names no tag; write URL@TAG, as in rig get file://archives/rig-json@v0.1.0",
                       STR_ARG(typed))},
        // The word splits at its last '@': the URL may hold one.
        {"at-in-url", nullptr, string_printf(a, STR_FMT "@v9", STR_ARG(at_url)), nullptr,
         string_printf(a, "'a@b' (v9): cannot read '" STR_FMT "%cv9.tar.gz': " STR_FMT, STR_ARG(at_dir), separator,
                       STR_ARG(no_such_file_message(a)))},
        {"bad-tag", nullptr, string_printf(a, STR_FMT "@a..b", STR_ARG(typed)), nullptr,
         str("'a..b' isn't a tag's name")},
        {"bad-scheme", nullptr, str("ftp://x@v1"), nullptr,
         str("'ftp://x' isn't a URL rig fetches from; it takes https:// and file:// URLs")},
        // An https:// URL that names no repository rig fetches, said
        // without a name, as there's none yet (spec 10.9's hosts).
        {"https-user", nullptr, str("https://me@github.com/o/rig-x@v1"), nullptr,
         str("'https://me@github.com/o/rig-x' holds a user name; rig fetches only public repositories")},
        {"https-query", nullptr, str("https://github.com/o/rig-x?a=1@v1"), nullptr,
         str("'https://github.com/o/rig-x?a=1' has a query or a fragment; a repository's URL has neither")},
        {"https-shape", nullptr, str("https://github.com/o@v1"), nullptr,
         str("'https://github.com/o' isn't a repository on github.com; write https://github.com/OWNER/REPO")},
        {"https-gitlab-shape", nullptr, str("https://gitlab.com/o@v1"), "x",
         str("'https://gitlab.com/o' isn't a repository on gitlab.com; write https://gitlab.com/GROUP/PROJECT")},
        // The tag's files aren't those the lock pinned it to: it has moved.
        {"moved-tag", moved, at_v010, nullptr,
         string_printf(a, "'greet' (v0.1.0) from " STR_FMT " has the checksum %s, but rig.lock says %s; nothing was "
                          "stored",
                       STR_ARG(greetings), GREETINGS_V010, NO_TREE)},
        // Another directory holding the files of a library the lock has:
        // the same library, under a second name.
        {"same-files", same_files, at_v010, "g2",
         str("'g2' (v0.1.0) has the files of 'greet', which rig.lock has already, its checksum the same; a library "
             "has one name in a project")},
    };
    for (const Refusal &refusal : refusals) {
        String why = expect_get_refused(a, rig, &c, refusal.name, refusal.lock, refusal.word, refusal.as, refusal.err);
        if (why.count) return why;
    }
#ifndef _WIN32
    // A word that isn't UTF-8, which only Linux's command line can hold.
    String why = expect_get_refused(a, rig, &c, "not-utf8", nullptr, string_printf(a, STR_FMT "@v\xff", STR_ARG(typed)),
                                    nullptr, str("the tag isn't UTF-8"));
    if (why.count) return why;
#endif
    return {};
}

// get_unknown_host: rig get of an https:// URL on a host rig doesn't know
// says to mark it with --gitea, the command it suggests keeping an `as NAME`
// that rig get takes, with no lock written; with a lock whose line of that
// repository is marked already, it's the line's update, the marker kept, so
// its archive is fetched, from 127.0.0.1:1, which refuses the connection,
// the lock as it was. Another repository's marked line marks nothing else,
// and a marked line of a host rig knows, which only a hand edit writes,
// isn't taken: rig get never says to leave out a --gitea the user didn't
// give. Neither of those two reaches the network: the path rig get is given
// has a segment too many, so it's refused as no repository on its host,
// which rig says after a marker's refusal, had the marker been taken.
static String get_unknown_host_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-unknown-host");
    String above = expect_no_lock_above(a, c.dir);
    if (above.count) return above;
    String err = str("'git.example.org' isn't a host rig knows (github.com, gitlab.com, codeberg.org, gitea.com); for "
                     "a Gitea or Forgejo server, write rig get --gitea https://git.example.org/me/rig-x@v1");
    String why = expect_get_refused(a, rig, &c, "no-lock", nullptr, str("https://git.example.org/me/rig-x@v1"),
                                    nullptr, err);
    if (why.count) return why;
    // The command it suggests keeps the name `as NAME` gave, but not one
    // rig get would then refuse.
    why = expect_get_refused(a, rig, &c, "as-name", nullptr, str("https://git.example.org/me/rig-x@v1"), "foo",
                             string_printf(a, STR_FMT " as foo", STR_ARG(err)));
    if (why.count) return why;
    why = expect_get_refused(a, rig, &c, "as-preload", nullptr, str("https://git.example.org/me/rig-x@v1"), "Preload",
                             err);
    if (why.count) return why;
    // The lock's line, written by hand with ".git", is the repository rig
    // get is given without it.
    const char *marked =
        string_cstr(a, string_printf(a, "rig.lock 1\nx https://127.0.0.1:1/me/rig-x.git gitea v1 %s\n", NO_TREE));
    why = expect_get_refused(a, rig, &c, "marked", marked, str("https://127.0.0.1:1/me/rig-x@v2"), nullptr,
                             str("cannot fetch https://127.0.0.1:1/me/rig-x/archive/v2.tar.gz: 127.0.0.1 refused the "
                                 "connection"));
    if (why.count) return why;
    const char *other =
        string_cstr(a, string_printf(a, "rig.lock 1\ny https://git.example.org/me/rig-y gitea v1 %s\n", NO_TREE));
    why = expect_get_refused(a, rig, &c, "other-marked", other, str("https://git.example.org/me/rig-x@v1"), nullptr,
                             err);
    if (why.count) return why;
    why = expect_get_refused(a, rig, &c, "other-marked-known", other, str("https://github.com/o/rig-z/x@v1"), nullptr,
                             str("'https://github.com/o/rig-z/x' isn't a repository on github.com; write "
                                 "https://github.com/OWNER/REPO"));
    if (why.count) return why;
    const char *known =
        string_cstr(a, string_printf(a, "rig.lock 1\ny https://codeberg.org/o/rig-y/z gitea v1 %s\n", NO_TREE));
    return expect_get_refused(a, rig, &c, "known-marked", known, str("https://codeberg.org/o/rig-y/z@v1"), nullptr,
                              str("'https://codeberg.org/o/rig-y/z' isn't a repository on codeberg.org; write "
                                  "https://codeberg.org/OWNER/REPO"));
}

// get_gitea_on_a_known_host: --gitea with a host rig knows, or with a
// file:// URL, is refused, with nothing written.
static String get_gitea_on_a_known_host_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-gitea-known");
    String above = expect_no_lock_above(a, c.dir);
    if (above.count) return above;
    struct Refusal {
        const char *name;
        const char *word;
        const char *err;
    };
    const Refusal refusals[] = {
        {"codeberg", "https://codeberg.org/o/r@v1",
         "rig: error: 'codeberg.org' is a host rig knows; leave out --gitea\n"},
        {"file", "file://archives/rig-x@v1",
         "rig: error: --gitea marks a Gitea or Forgejo server's https:// URL, not a file:// one\n"},
    };
    for (const Refusal &refusal : refusals) {
        String dir = string_printf(a, STR_FMT "/%s", STR_ARG(c.dir), refusal.name);
        if (!os_make_directories(dir)) {
            return string_printf(a, "can't make " STR_FMT ": " STR_FMT, STR_ARG(dir), STR_ARG(os_error_message(a)));
        }
        Process_Result r = {};
        String why = {};
        if (!run_rig_in(a, rig, dir, &r, &why, "get", "--gitea", refusal.word)) return why;
        why = expect_result(a, refusal.name, &r, 1, {}, str(refusal.err));
        if (why.count) return why;
        why = expect_lock(a, dir, refusal.name, nullptr);
        if (why.count) return why;
    }
    return expect_cache(a, c.cache, "");
}

// fetch_unknown_host: rig fetch of a lock whose lines name a host rig
// doesn't know without the gitea marker, and a host it knows with one, says
// each in a lock line's words, after its name and tag; a marked line of a
// host it doesn't know is taken, and its archive fetched, from
// 127.0.0.1:1, which refuses the connection. Nothing is stored.
static String fetch_unknown_host_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "fetch-unknown-host");
    String why = write_case_lock(a, &c,
                                 string_printf(a,
                                               "x https://git.example.org/me/rig-x v1 %s\n"
                                               "y https://codeberg.org/o/rig-y gitea v1 sha256-%064x\n"
                                               "z https://127.0.0.1:1/me/rig-z gitea v1 sha256-%064x\n",
                                               NO_TREE, 1u, 2u));
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 1, {},
                        str("rig: error: 'x' (v1): 'git.example.org' isn't a host rig knows (github.com, gitlab.com, "
                            "codeberg.org, gitea.com); a Gitea or Forgejo server's line in rig.lock has gitea after "
                            "its URL, as rig get --gitea writes it\n"
                            "rig: error: 'y' (v1): 'codeberg.org' is a host rig knows, so its line in rig.lock takes "
                            "no gitea\n"
                            "rig: error: 'z' (v1): cannot fetch https://127.0.0.1:1/me/rig-z/archive/v1.tar.gz: "
                            "127.0.0.1 refused the connection\n"));
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_no_connection: rig get --gitea of a repository on 127.0.0.1:1,
// where nothing listens, fetches its archive's URL, which the refused
// connection is said after, with no name, as rig get doesn't know it yet;
// the URL typed with ".git/" is the same repository, its lock form's
// archive fetched. Nothing is written, neither the lock nor a tree.
static String get_no_connection_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-no-connection");
    String above = expect_no_lock_above(a, c.dir);
    if (above.count) return above;
    const char *words[] = {"https://127.0.0.1:1/me/rig-x@v1", "https://127.0.0.1:1/me/rig-x.git/@v1"};
    for (const char *word : words) {
        Process_Result r = {};
        String why = {};
        if (!run_rig_in(a, rig, c.dir, &r, &why, "get", "--gitea", word)) return why;
        why = expect_result(a, word, &r, 1, {},
                            str("rig: error: cannot fetch https://127.0.0.1:1/me/rig-x/archive/v1.tar.gz: 127.0.0.1 "
                                "refused the connection\n"));
        if (why.count) return why;
        why = expect_lock(a, c.dir, word, nullptr);
        if (why.count) return why;
    }
    return expect_cache(a, c.cache, "");
}

// build_and_check_stay_offline: a lock naming a library on github.com and
// an empty cache. rig build and rig check each say the library isn't in the
// cache, at its #import, and fetch nothing: the cache is still empty, and a
// build that reached the network would have stopped at rig's gate (net.h)
// instead.
static String build_and_check_stay_offline_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "offline");
    String why = write_case_lock(
        a, &c, string_printf(a, "json https://github.com/WoozChucky/rig-json v0.1.0 %s\n", NO_TREE));
    if (why.count) return why;
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(c.dir)),
                         str("#import \"json\";\n\nmain :: () {}\n"))) {
        return string_printf(a, "can't write main.rig: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String err = str("main.rig:1:9: error: 'json' (v0.1.0) isn't in the cache; run rig fetch\n"
                     "    #import \"json\";\n"
                     "            ^\n");
    Process_Result r = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "build", "main.rig", "-o", "main")) return why;
    why = expect_result(a, "rig build", &r, 1, {}, err);
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "check", "main.rig")) return why;
    why = expect_result(a, "rig check", &r, 1, {}, err);
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_an_empty_lock: an empty rig.lock, as `touch rig.lock` makes, is
// taken for a new one, and written as rig get makes one.
static String get_an_empty_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-empty");
    String why = write_case_lock(a, &c, {});
    if (why.count) return why;
    if (!os_write_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(c.dir)), {})) {
        return string_printf(a, "can't empty rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    if (!rig_get(a, rig, c.dir, &r, &why, "greetings", "v0.1.0")) return why;
    why = expect_result(a, "rig get", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    String lock = string_printf(a, "%sgreet  " STR_FMT "  v0.1.0  %s\n", GET_HEADER,
                                STR_ARG(archives_url(a, "greetings")), GREETINGS_V010);
    return expect_lock(a, c.dir, "rig get", string_cstr(a, lock));
}

// get_through_a_linked_lock: on Linux, a rig.lock that is a link to a lock
// kept elsewhere stays a link: rig get writes the file it reaches, which
// keeps its mode (600, its owner's alone), with nothing left beside either.
// (Windows makes a link only with a privilege a test can't count on.)
#ifndef _WIN32
static String get_through_a_linked_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-linked");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    String real = string_printf(a, STR_FMT "/real", STR_ARG(c.dir));
    String real_lock = string_printf(a, STR_FMT "/rig.lock", STR_ARG(real));
    String link = string_printf(a, STR_FMT "/rig.lock", STR_ARG(app));
    if (!os_make_directories(app) || !write_test_file(real_lock, str("rig.lock 1\n")) ||
        chmod(string_cstr(a, real_lock), 0600) != 0 || symlink("../real/rig.lock", string_cstr(a, link)) != 0) {
        return string_printf(a, "can't make the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0")) return why;
    why = expect_result(a, "rig get", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    if (os_file_kind(link) != FILE_KIND_LINK) return str("rig get replaced the link with a file");
    String lock = string_printf(a, "rig.lock 1\ngreet  " STR_FMT "  v0.1.0  %s\n",
                                STR_ARG(archives_url(a, "greetings")), GREETINGS_V010);
    why = expect_lock(a, real, "rig get", string_cstr(a, lock));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get", string_cstr(a, lock));
    if (why.count) return why;
    struct stat st;
    if (stat(string_cstr(a, real_lock), &st) != 0 || (st.st_mode & 0777) != 0600) {
        return string_printf(a, "rig get left the lock's mode %o, expected 600", (unsigned)(st.st_mode & 0777));
    }
    return {};
}
#endif

// get_keeps_a_hand_written_lock: a lock written by hand, CRLF, with
// comments and a blank line, its dependency lines a space apart and out of
// order, gets greet's line, ending "\r\n" as its others do; the dependency
// lines come out sorted, into their places, and aligned, and every other
// line is as it was, byte for byte. abc's tree, at NO_TREE, which no
// archive holds, is an empty one in the cache (make_no_tree); shout's,
// which the cache lacks, rig get fetches to read its lock, and installs.
static String get_keeps_a_hand_written_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-hand-written");
    String made = make_no_tree(a, &c);
    if (made.count) return made;
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    String shout = archives_url(a, "rig-shout"), greetings = archives_url(a, "greetings");
    String lock = string_printf(a,
                                "# the project's libraries  \r\n"
                                "rig.lock 1\r\n"
                                "\r\n"
                                "shout " STR_FMT " v1.0.0 %s\r\n"
                                "# kept where it is\r\n"
                                "abc\tfile:///nowhere/rig-abc\tv9\t%s\r\n",
                                STR_ARG(shout), SHOUT_V100, NO_TREE);
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), lock)) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0")) return why;
    why = expect_result(a, "rig get", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    int widths[3] = {5, wider(greetings, shout), 6};
    String expected = string_printf(
        a,
        "# the project's libraries  \r\n"
        "rig.lock 1\r\n"
        "\r\n" STR_FMT "# kept where it is\r\n" STR_FMT STR_FMT,
        STR_ARG(aligned_line(a, widths, str("abc"), str("file:///nowhere/rig-abc"), "v9", NO_TREE, "\r\n")),
        STR_ARG(aligned_line(a, widths, str("greet"), greetings, "v0.1.0", GREETINGS_V010, "\r\n")),
        STR_ARG(aligned_line(a, widths, str("shout"), shout, "v1.0.0", SHOUT_V100, "\r\n")));
    return expect_lock(a, app, "rig get", string_cstr(a, expected));
}

// get_from_a_subdirectory: rig get in app/sub writes app/rig.lock, the
// nearest one, and makes none in app/sub; its relative file:// URL is
// app's, the project's, not that of the directory rig runs in, and the
// lock holds it as it was typed. The mirror is app/mirror, and CASE/mirror
// an empty one. So file://../mirror/greetings, which is the mirror from
// app/sub but the empty one from app, is refused, and
// file://mirror/greetings, the mirror from app but nothing from app/sub,
// is added; the mirror's absolute URL is then the same library, as
// file://mirror/greetings is, each relative URL resolved from app. rig
// fetch and rig build in app then find what the line names. Last, app/Mirror
// is the same library on Windows, and on Linux another directory holding
// the same files, which is the same library too.
static String get_from_a_subdirectory_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-subdirectory");
    String archive = {};
    os_read_file(a, str(".build/tests/archives/greetings/v0.1.0.tar.gz"), &archive);
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    String sub = string_printf(a, STR_FMT "/sub", STR_ARG(app));
    if (!write_test_file(string_printf(a, STR_FMT "/mirror/greetings/v0.1.0.tar.gz", STR_ARG(app)), archive) ||
        !os_make_directories(string_printf(a, STR_FMT "/mirror/greetings", STR_ARG(c.dir))) ||
        !write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), str("rig.lock 1\n")) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(app)), str(GET_MAIN)) ||
        !os_make_directories(sub)) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, sub, &r, &why, "get", "file://../mirror/greetings@v0.1.0")) return why;
    String missing = path_absolute(a, os_current_directory(a),
                                   string_printf(a, STR_FMT "/mirror/greetings/v0.1.0.tar.gz", STR_ARG(c.dir)),
                                   HOST_IS_WINDOWS);
    why = expect_result(a, "rig get of a URL from app/sub", &r, 1, {},
                        string_printf(a, "rig: error: 'greetings' (v0.1.0): cannot read '" STR_FMT "': " STR_FMT "\n",
                                      STR_ARG(missing), STR_ARG(no_such_file_message(a))));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of a URL from app/sub", "rig.lock 1\n");
    if (why.count) return why;

    if (!run_rig_in(a, rig, sub, &r, &why, "get", "file://mirror/greetings@v0.1.0")) return why;
    why = expect_result(a, "rig get", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    why = expect_lock(a, sub, "rig get", nullptr);
    if (why.count) return why;
    String lock = string_printf(a, "rig.lock 1\ngreet  file://mirror/greetings  v0.1.0  %s\n", GREETINGS_V010);
    why = expect_lock(a, app, "rig get", string_cstr(a, lock));
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;

    // The mirror's absolute URL, from app/sub, is the line's library: the
    // line is the one asked for already, its relative URL kept, and the
    // library can't have a second name. Nor can it by the relative URL.
    String absolute = path_absolute(a, os_current_directory(a),
                                    string_printf(a, STR_FMT "/mirror/greetings", STR_ARG(app)), HOST_IS_WINDOWS);
    String typed = string_printf(a, "file://" STR_FMT, STR_ARG(absolute));
    if (HOST_IS_WINDOWS) typed = replace_all(a, typed, "\\", str("/"));
    String word = string_printf(a, STR_FMT "@v0.1.0", STR_ARG(typed));
    if (!run_rig_in(a, rig, sub, &r, &why, "get", string_cstr(a, word))) return why;
    why = expect_result(a, "rig get of the absolute URL", &r, 0, str("greet v0.1.0 is in rig.lock already\n"), {});
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of the absolute URL", string_cstr(a, lock));
    if (why.count) return why;
    if (!run_rig_in(a, rig, sub, &r, &why, "get", string_cstr(a, word), "as", "hello")) return why;
    why = expect_result(a, "rig get of the absolute URL as hello", &r, 1, {},
                        string_printf(a,
                                      "rig: error: file://" STR_FMT " is already in rig.lock as 'greet'; a library "
                                      "has one name in a project\n",
                                      STR_ARG(url_path(a, absolute))));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of the absolute URL as hello", string_cstr(a, lock));
    if (why.count) return why;
    if (!run_rig_in(a, rig, sub, &r, &why, "get", "file://mirror/greetings@v0.1.0", "as", "hello")) return why;
    why = expect_result(a, "rig get as hello", &r, 1, {},
                        str("rig: error: file://mirror/greetings is already in rig.lock as 'greet'; a library has one "
                            "name in a project\n"));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get as hello", string_cstr(a, lock));
    if (why.count) return why;

    if (!run_rig_in(a, rig, app, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, {}, {});
    if (why.count) return why;
    why = build_and_run_main(a, rig, app, str("Hello, get\n"));
    if (why.count) return why;

    // app/Mirror: on Windows, whose file systems ignore the case of
    // letters, the same directory, so the same library; on Linux another
    // directory, but holding the same files, so the same library still,
    // which can't be added under another name either.
    if (!write_test_file(string_printf(a, STR_FMT "/Mirror/greetings/v0.1.0.tar.gz", STR_ARG(app)), archive)) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!run_rig_in(a, rig, app, &r, &why, "get", "file://Mirror/greetings@v0.1.0", "as", "hello")) return why;
    if (HOST_IS_WINDOWS) {
        why = expect_result(a, "rig get of app/Mirror", &r, 1, {},
                            str("rig: error: file://Mirror/greetings is already in rig.lock as 'greet'; a library "
                                "has one name in a project\n"));
        if (why.count) return why;
        return expect_lock(a, app, "rig get of app/Mirror", string_cstr(a, lock));
    }
    why = expect_result(a, "rig get of app/Mirror", &r, 1, {},
                        str("rig: error: 'hello' (v0.1.0) has the files of 'greet', which rig.lock has already, its "
                            "checksum the same; a library has one name in a project\n"));
    if (why.count) return why;
    return expect_lock(a, app, "rig get of app/Mirror", string_cstr(a, lock));
}

// get_from_a_directory_with_a_space: rig get's side of
// fetch_from_a_directory_with_a_space. The mirror's directory, under
// "mirror dir é", is typed as it is, absolute, with its space and its é,
// and on Windows its '\' separators; the line rig get writes holds it as a
// URL is written (file_url_written: %20, '/', the é as it is), so the lock
// is still one line of words, in aligned columns. Then, the cache emptied,
// rig fetch fills it from that line, and a build reads it.
static String get_from_a_directory_with_a_space_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-space", "cache dir \xC3\xA9");
    String archive = {};
    os_read_file(a, str(".build/tests/archives/greetings/v0.1.0.tar.gz"), &archive);
    String mirror = string_printf(a, STR_FMT "/mirror dir \xC3\xA9/greetings", STR_ARG(c.dir));
    String app = string_printf(a, STR_FMT "/app dir \xC3\xA9", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/v0.1.0.tar.gz", STR_ARG(mirror)), archive) ||
        !write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), str("rig.lock 1\n")) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(app)), str(GET_MAIN))) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String absolute = path_absolute(a, os_current_directory(a), mirror, HOST_IS_WINDOWS);
    if (HOST_IS_WINDOWS && !memchr(absolute.data, '\\', (size_t)absolute.count)) {
        return string_printf(a, "the mirror's directory has no '\\': " STR_FMT, STR_ARG(absolute));
    }
    String word = string_printf(a, "file://" STR_FMT "@v0.1.0", STR_ARG(absolute));
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, app, &r, &why, "get", string_cstr(a, word))) return why;
    why = expect_result(a, "rig get", &r, 0, str("added greet v0.1.0\n"), {});
    if (why.count) return why;
    String url = url_path(a, absolute);
    if (!ends_with(url, "/mirror%20dir%20\xC3\xA9/greetings")) {
        return string_printf(a, "the URL's directory is " STR_FMT, STR_ARG(url));
    }
    String lock = string_printf(a, "rig.lock 1\ngreet  file://" STR_FMT "  v0.1.0  %s\n", STR_ARG(url), GREETINGS_V010);
    why = expect_lock(a, app, "rig get", string_cstr(a, lock));
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;

    os_remove_tree(c.cache);
    if (!run_rig_in(a, rig, app, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched greet v0.1.0\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, GREETINGS_V010);
    if (why.count) return why;
    return build_and_run_main(a, rig, app, str("Hello, get\n"));
}

// get_cannot_install: a tree that can't be installed, as RIG_CACHE names a
// regular file, is said as rig fetch says it (fetch_cannot_install), rig
// get exits 1, and neither the lock nor the file is changed: the tree
// comes before the lock, so a lock never names one that wasn't stored.
static String get_cannot_install_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-cannot-install");
    String why = write_case_lock(a, &c, {});
    if (why.count) return why;
    if (!os_write_file(c.cache, str("not a directory\n"))) {
        return string_printf(a, "can't write " STR_FMT ": " STR_FMT, STR_ARG(c.cache), STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    if (!rig_get(a, rig, c.dir, &r, &why, "greetings", "v0.1.0")) return why;
    String prefix = string_printf(a, "rig: error: 'greet' (v0.1.0): cannot write '" STR_FMT "': ", STR_ARG(c.cache));
    String err = string_printf(a, STR_FMT "REASON\n", STR_ARG(prefix));
    if (starts_with(r.err, string_cstr(a, prefix)) && ends_with(r.err, "\n")) {
        String reason = string_slice(r.err, prefix.count, r.err.count - prefix.count - 1);
        if (reason.count && !memchr(reason.data, '\n', (size_t)reason.count)) err = r.err;
    }
    why = expect_result(a, "rig get", &r, 1, {}, err);
    if (why.count) return why;
    why = expect_lock(a, c.dir, "rig get", "rig.lock 1\n");
    if (why.count) return why;
    if (os_file_kind(c.cache) != FILE_KIND_FILE) return str("rig get changed the file RIG_CACHE names");
    return {};
}

// get_cannot_write_the_lock: a lock that can't be written is said with the
// system's reason, taken as in fetch_cannot_install, rig get exits 1, and
// the lock is left as it was, no rig.lock.partial-PID beside it, while the
// tree, stored first, stays in the cache. On Linux rig.lock is a link to a
// file whose name is 250 bytes long, so the new lock written beside it,
// NAME.partial-PID, has a name past the 255 bytes a name may have, which
// no one can write, root included, and the message names the file the
// link reaches, beside which the writing failed; on Windows the runner
// holds rig.lock open, as an editor may, for longer than os_replace_file
// waits, so it can't be replaced.
static String get_cannot_write_the_lock_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-cannot-write");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
#ifdef _WIN32
    bool made = write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), str("rig.lock 1\n"));
#else
    String long_name = string_printf(a, "%0250d", 0);
    bool made = write_test_file(string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(c.dir), STR_ARG(long_name)),
                                str("rig.lock 1\n")) &&
                os_make_directories(app) &&
                symlink(string_cstr(a, string_printf(a, "../" STR_FMT, STR_ARG(long_name))),
                        string_cstr(a, string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)))) == 0;
#endif
    if (!made) {
        return string_printf(a, "can't write the case's rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String lock = path_absolute(a, os_current_directory(a), string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)),
                                HOST_IS_WINDOWS);
#ifdef _WIN32
    // Without FILE_SHARE_DELETE, which a file replaced needs.
    HANDLE held = CreateFileW(to_wide(a, lock), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (held == INVALID_HANDLE_VALUE && !os_fail()) {
        return string_printf(a, "can't open " STR_FMT ": " STR_FMT, STR_ARG(lock), STR_ARG(os_error_message(a)));
    }
#endif
    Process_Result r = {};
    String why = {};
    bool started = rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0");
#ifdef _WIN32
    CloseHandle(held);
#endif
    if (!started) return why;
#ifdef _WIN32
    String prefix = string_printf(a, "rig: error: cannot write '" STR_FMT "': ", STR_ARG(lock));
#else
    String prefix = string_printf(a, "rig: error: cannot write '" STR_FMT "', which '" STR_FMT "' links to: ",
                                  STR_ARG(os_real_path(a, lock)), STR_ARG(lock));
#endif
    String err = string_printf(a, STR_FMT "REASON\n", STR_ARG(prefix));
    if (starts_with(r.err, string_cstr(a, prefix)) && ends_with(r.err, "\n")) {
        String reason = string_slice(r.err, prefix.count, r.err.count - prefix.count - 1);
        if (reason.count && !memchr(reason.data, '\n', (size_t)reason.count)) err = r.err;
    }
    why = expect_result(a, "rig get", &r, 1, {}, err);
    if (why.count) return why;
    why = expect_lock(a, app, "rig get", "rig.lock 1\n");
    if (why.count) return why;
    return expect_cache(a, c.cache, GREETINGS_V010);
}

// The reason a relative RIG_CACHE is refused, on this host.
static const char *RELATIVE_RIG_CACHE = HOST_IS_WINDOWS
                                            ? "RIG_CACHE must be an absolute path, as in C:\\rig-cache"
                                            : "RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache";

// fetch_with_a_relative_cache: a relative RIG_CACHE, which would be another
// cache in each directory rig runs in, is refused by rig fetch, by rig get
// and by a build that imports a locked library alike, and no cache is made
// where rig runs; the lock is left as it was.
static String fetch_with_a_relative_cache_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "relative-cache");
    String lock = string_printf(a, "greet " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "greetings")),
                                GREETINGS_V010);
    String why = write_case_lock(a, &c, lock);
    if (why.count) return why;
    if (!write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(c.dir)), str(GREET_MAIN))) {
        return string_printf(a, "can't write main.rig: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    variable_set(a, "RIG_CACHE", "cache");
    Process_Result r = {};
    String refused = string_printf(a, "rig: error: %s\n", RELATIVE_RIG_CACHE);
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 1, {}, refused);
    if (why.count) return why;
    if (!rig_get(a, rig, c.dir, &r, &why, "greetings", "v0.2.0")) return why;
    why = expect_result(a, "rig get", &r, 1, {}, refused);
    if (why.count) return why;
    if (!run_rig_in(a, rig, c.dir, &r, &why, "check", "main.rig")) return why;
    why = expect_result(a, "rig check", &r, 1, {},
                        string_printf(a,
                                      "main.rig:1:9: error: 'greet' (v0.1.0) is in rig.lock, but %s\n"
                                      "    #import \"greet\";\n"
                                      "            ^\n",
                                      RELATIVE_RIG_CACHE));
    if (why.count) return why;
    why = expect_lock(a, c.dir, "rig get", string_cstr(a, string_printf(a, "rig.lock 1\n" STR_FMT, STR_ARG(lock))));
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_without_a_cache_directory: with no variable naming a cache
// (cache_variables_unset), rig get is cache_directory's reason, exit 1,
// and the lock is left as it was.
static String get_without_a_cache_directory_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-no-cache");
    String why = write_case_lock(a, &c, {});
    if (why.count) return why;
    Saved_Variable saved[3] = {};
    cache_variables_unset(a, saved);
    Process_Result r = {};
    bool started = rig_get(a, rig, c.dir, &r, &why, "greetings", "v0.1.0");
    if (started) why = expect_result(a, "rig get", &r, 1, {}, string_printf(a, "rig: error: %s\n", NO_CACHE_DIRECTORY));
    cache_variables_restore(a, saved);
    if (why.count) return why;
    why = expect_lock(a, c.dir, "rig get", "rig.lock 1\n");
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// A dependency line the cases of libraries' own locks expect (issue
// #255): the library `name`, from the test archives' LIB `library`, at
// `tag` with `checksum`, and `via` and its names after it when `via` isn't
// null.
struct Expected_Line {
    const char *name;
    const char *library;
    const char *tag;
    const char *checksum;
    const char *via;
};

// The lock rig get makes of `lines`, given in name order: its header, then
// the lines in aligned columns, the via last (aligned_line).
static String expected_lock(Arena *a, const Expected_Line *lines, s64 count) {
    int widths[3] = {};
    for (s64 i = 0; i < count; i++) {
        String columns[3] = {str(lines[i].name), archives_url(a, lines[i].library), str(lines[i].tag)};
        for (int k = 0; k < 3; k++) widths[k] = characters(columns[k]) > widths[k] ? characters(columns[k]) : widths[k];
    }
    String text = str(GET_HEADER);
    for (s64 i = 0; i < count; i++) {
        const Expected_Line *l = &lines[i];
        String ending = l->via ? string_printf(a, "  via %s\n", l->via) : str("\n");
        text = string_printf(a, STR_FMT STR_FMT, STR_ARG(text),
                             STR_ARG(aligned_line(a, widths, str(l->name), archives_url(a, l->library), l->tag,
                                                  l->checksum, string_cstr(a, ending))));
    }
    return text;
}

// json's lines as rig get writes them in a project with json alone: json,
// and bytes and utf8 via it.
static const Expected_Line JSON_LINES[] = {
    {"bytes", "bytes", "v1.0.0", BYTES_V100, "json"},
    {"json", "json", "v0.1.0", JSON_V010, nullptr},
    {"utf8", "utf8", "v1.2.0", UTF8_V120, "json"},
};

// The cache's trees once json's lines are fetched, as expect_cache takes
// them: json's, utf8 v1.2.0's and bytes', sorted, then `more` (trees that
// sort after them, or "").
static const char *json_trees(Arena *a, const char *more) {
    return string_cstr(a, string_printf(a, "%s %s %s%s%s", JSON_V010, UTF8_V120, BYTES_V100, *more ? " " : "", more));
}

// The program that calls json, which calls utf8, and through it bytes:
// "ação" has 4 characters in 6 bytes.
static const char *JSON_MAIN = "#import \"json\";\n\nmain :: () {\n    json_describe(\"ação\");\n}\n";

// A get case's start: CASE/app with no lock above it, then rig get of
// json v0.1.0 there, which must add json and the two lines its lock
// reaches, and leave JSON_LINES' lock. *app is CASE/app. {} when it did,
// otherwise why not.
static String get_json(Arena *a, String rig, const Lock_Case *c, String *app) {
    *app = string_printf(a, STR_FMT "/app", STR_ARG(c->dir));
    if (!os_make_directories(*app) ||
        !write_test_file(string_printf(a, STR_FMT "/main.rig", STR_ARG(*app)), str(JSON_MAIN))) {
        return string_printf(a, "can't write the case's files: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, *app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, *app, &r, &why, "json", "v0.1.0")) return why;
    why = expect_result(a, "rig get of json", &r, 0,
                        str("added json v0.1.0\nadded bytes v1.0.0 via json\nadded utf8 v1.2.0 via json\n"), {});
    if (why.count) return why;
    return expect_lock(a, *app, "rig get of json", string_cstr(a, expected_lock(a, JSON_LINES, 3)));
}

// get_follows_dependencies: rig get of json, in a project with no lock,
// adds json's line and the lines its own lock reaches, at any depth, each
// via json: utf8, which json's lock names, and bytes, which it names via
// utf8. The cache holds the three trees, and a program calling json, which
// calls utf8, which calls bytes, builds and runs.
static String get_follows_dependencies_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-follows");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    why = expect_cache(a, c.cache, json_trees(a, ""));
    if (why.count) return why;
    return build_and_run_main(a, rig, app, str("4 characters, by utf8 1.2.0\n"));
}

// The lock with json's lines and chess v1.1.0's, which needs utf8 v1.2.0,
// whose own lock needs bytes: both via chess and json.
static const Expected_Line CHESS_JSON_LINES[] = {
    {"bytes", "bytes", "v1.0.0", BYTES_V100, "chess,json"},
    {"chess", "chess", "v1.1.0", CHESS_V110, nullptr},
    {"json", "json", "v0.1.0", JSON_V010, nullptr},
    {"utf8", "utf8", "v1.2.0", UTF8_V120, "chess,json"},
};

// get_adds_to_via: then rig get of chess v1.1.0, which needs the utf8
// json has, adds chess, and utf8's via and bytes' gain it: bytes through
// utf8's own lock, which chess's doesn't name (a dependency's dependencies,
// at any depth).
static String get_adds_to_via_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-adds-to-via");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    why = expect_result(a, "rig get of chess", &r, 0,
                        str("added chess v1.1.0\nbytes v1.0.0 is via chess,json now\nutf8 v1.2.0 is via chess,json "
                            "now\n"),
                        {});
    if (why.count) return why;
    return expect_lock(a, app, "rig get of chess", string_cstr(a, expected_lock(a, CHESS_JSON_LINES, 4)));
}

// get_conflict: then rig get of chess v1.0.0, which needs utf8 v2.0.0
// while json needs v1.2.0, is refused, naming both, json first and chess,
// the library got, second, and the command that settles it; nothing is
// written, neither the lock nor a tree of the cache (chess's, fetched,
// isn't stored, nor is utf8 v2.0.0's).
static String get_conflict_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-conflict");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.0.0")) return why;
    why = expect_result(a, "rig get of chess", &r, 1, {},
                        string_printf(a,
                                      "rig: error: json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get "
                                      STR_FMT "@TAG to choose one\n",
                                      STR_ARG(archives_url(a, "utf8"))));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of chess", string_cstr(a, expected_lock(a, JSON_LINES, 3)));
    if (why.count) return why;
    return expect_cache(a, c.cache, json_trees(a, ""));
}

// get_settles_by_direct: rig get of utf8 v2.0.0, after json, makes utf8
// a direct dependency at v2.0.0, which every library then uses, and says
// that json wanted v1.2.0; bytes stays, as json's own lock names it. chess
// v1.0.0, which wants utf8 v2.0.0, is then added with no clash, and the
// program builds with utf8 v2.0.0.
static String get_settles_by_direct_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-settles");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v2.0.0")) return why;
    why = expect_result(a, "rig get of utf8", &r, 0,
                        str("updated utf8 v2.0.0 (was v1.2.0); it's a direct dependency now\nkept utf8 v2.0.0, which "
                            "json wants at v1.2.0\n"),
                        {});
    if (why.count) return why;
    const Expected_Line direct[] = {
        {"bytes", "bytes", "v1.0.0", BYTES_V100, "json"},
        {"json", "json", "v0.1.0", JSON_V010, nullptr},
        {"utf8", "utf8", "v2.0.0", UTF8_V200, nullptr},
    };
    why = expect_lock(a, app, "rig get of utf8", string_cstr(a, expected_lock(a, direct, 3)));
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.0.0")) return why;
    why = expect_result(a, "rig get of chess", &r, 0, str("added chess v1.0.0\n"), {});
    if (why.count) return why;
    const Expected_Line with_chess[] = {
        {"bytes", "bytes", "v1.0.0", BYTES_V100, "json"},
        {"chess", "chess", "v1.0.0", CHESS_V100, nullptr},
        {"json", "json", "v0.1.0", JSON_V010, nullptr},
        {"utf8", "utf8", "v2.0.0", UTF8_V200, nullptr},
    };
    why = expect_lock(a, app, "rig get of chess", string_cstr(a, expected_lock(a, with_chess, 4)));
    if (why.count) return why;
    return build_and_run_main(a, rig, app, str("4 characters, by utf8 2.0.0\n"));
}

// get_direct_of_a_via: rig get of utf8 at the tag json's lock gave it
// makes it a direct dependency, its line without via, and bytes, which
// utf8's own lock needs, is via json and utf8 now. A second time it's in
// the lock already, and the lock isn't written.
static String get_direct_of_a_via_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-direct-of-a-via");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v1.2.0")) return why;
    why = expect_result(a, "rig get of utf8", &r, 0,
                        str("utf8 v1.2.0 is a direct dependency now\nbytes v1.0.0 is via json,utf8 now\n"), {});
    if (why.count) return why;
    const Expected_Line direct[] = {
        {"bytes", "bytes", "v1.0.0", BYTES_V100, "json,utf8"},
        {"json", "json", "v0.1.0", JSON_V010, nullptr},
        {"utf8", "utf8", "v1.2.0", UTF8_V120, nullptr},
    };
    String lock = expected_lock(a, direct, 3);
    why = expect_lock(a, app, "rig get of utf8", string_cstr(a, lock));
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v1.2.0")) return why;
    why = expect_result(a, "rig get of utf8 again", &r, 0, str("utf8 v1.2.0 is in rig.lock already\n"), {});
    if (why.count) return why;
    return expect_lock(a, app, "rig get of utf8 again", string_cstr(a, lock));
}

// get_fetches_what_the_cache_lacks: a lock with json's lines, as a fresh
// clone has it, and an empty cache: rig get of chess v1.1.0 fetches json's
// tree, and those of the lines it reaches, to read their locks, as well
// as chess's, and installs the four once the lock resolves.
static String get_fetches_what_the_cache_lacks_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-fetches");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), expected_lock(a, JSON_LINES, 3))) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    why = expect_result(a, "rig get of chess", &r, 0,
                        str("added chess v1.1.0\nbytes v1.0.0 is via chess,json now\nutf8 v1.2.0 is via chess,json "
                            "now\n"),
                        {});
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of chess", string_cstr(a, expected_lock(a, CHESS_JSON_LINES, 4)));
    if (why.count) return why;
    return expect_cache(a, c.cache, json_trees(a, CHESS_V110));
}

// get_dependency_checksum: json-badsum, json whose own lock has utf8's
// line at a checksum utf8's archive hasn't, is refused once utf8 is
// fetched, naming the lock that gave the checksum, and nothing is
// written: no lock, and no tree (bytes', fetched first, isn't stored).
static String get_dependency_checksum_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-dependency-checksum");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "json-badsum", "v0.1.0", "json")) return why;
    why = expect_result(a, "rig get of json-badsum", &r, 1, {},
                        string_printf(a,
                                      "rig: error: 'utf8' (v1.2.0) from " STR_FMT " has the checksum %s, but json's "
                                      "rig.lock says %s; nothing was stored\n",
                                      STR_ARG(archives_url(a, "utf8")), UTF8_V120, NO_TREE));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of json-badsum", nullptr);
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_dependency_unreachable: json-unreachable, json whose own lock has
// utf8's line at v9.9.9, a tag utf8 has no archive of, is refused once
// utf8's archive can't be read, as rig fetch says it, and nothing is
// written: no lock, and no tree (neither json's nor bytes', fetched before
// utf8).
static String get_dependency_unreachable_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-dependency-unreachable");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "json-unreachable", "v0.1.0", "json")) return why;
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    why = expect_result(a, "rig get of json-unreachable", &r, 1, {},
                        string_printf(a,
                                      "rig: error: 'utf8' (v9.9.9): cannot read '" STR_FMT "%cutf8%cv9.9.9.tar.gz': "
                                      STR_FMT "\n",
                                      STR_ARG(ARCHIVES), separator, separator, STR_ARG(no_such_file_message(a))));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of json-unreachable", nullptr);
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_direct_line_checksum: a lock whose json line has a checksum json's
// archive hasn't, and an empty cache: rig get of chess fetches json's tree
// to read its lock, and refuses it, naming the project's lock, which gave
// the checksum; the lock is left as it was, and no tree is stored.
static String get_direct_line_checksum_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-direct-line-checksum");
    String line = string_printf(a, "json " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "json")), NO_TREE);
    String lock = string_printf(a, "rig.lock 1\n" STR_FMT, STR_ARG(line));
    String why = write_case_lock(a, &c, line);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, c.dir, &r, &why, "chess", "v1.1.0")) return why;
    why = expect_result(a, "rig get of chess", &r, 1, {},
                        string_printf(a,
                                      "rig: error: 'json' (v0.1.0) from " STR_FMT " has the checksum %s, but rig.lock "
                                      "says %s; nothing was stored\n",
                                      STR_ARG(archives_url(a, "json")), JSON_V010, NO_TREE));
    if (why.count) return why;
    why = expect_lock(a, c.dir, "rig get of chess", string_cstr(a, lock));
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_reads_a_cached_lock_that_isnt_right: a lock whose json line's tree
// is in the cache, its rig.lock made by hand with a line named x-y: rig get
// of chess reads that lock, trusting the tree by its name, and refuses it,
// naming the file at its line; the lock is left as it was, and chess's
// tree isn't stored.
static String get_reads_a_cached_lock_that_isnt_right_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-cached-lock");
    String line = string_printf(a, "json " STR_FMT " v0.1.0 %s\n", STR_ARG(archives_url(a, "json")), JSON_V010);
    String lock = string_printf(a, "rig.lock 1\n" STR_FMT, STR_ARG(line));
    String why = write_case_lock(a, &c, line);
    if (why.count) return why;
    String own = string_printf(a, "rig.lock 1\nmodule json\nx-y  file://../utf8  v1.2.0  %s\n", UTF8_V120);
    if (!write_test_file(string_printf(a, STR_FMT "/%s/rig.lock", STR_ARG(c.cache), JSON_V010), own)) {
        return string_printf(a, "can't write the cached tree's rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    if (!rig_get(a, rig, c.dir, &r, &why, "chess", "v1.1.0")) return why;
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    why = expect_result(a, "rig get of chess", &r, 1, {},
                        string_printf(a, "rig: error: " STR_FMT "%c%s%crig.lock:3: 'x-y' isn't a module's name\n",
                                      STR_ARG(c.cache), separator, JSON_V010, separator));
    if (why.count) return why;
    why = expect_lock(a, c.dir, "rig get of chess", string_cstr(a, lock));
    if (why.count) return why;
    return expect_cache(a, c.cache, JSON_V010);
}

// get_fetches_a_lock_that_isnt_right: a lock whose bytes line is
// bytes-badlock's, whose own lock has a line named x-y, and an empty cache:
// rig get of greetings fetches bytes' tree to read its lock, and refuses
// it, naming bytes' archive, not greetings', at the line; the lock is left
// as it was, and no tree is stored.
static String get_fetches_a_lock_that_isnt_right_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-fetched-lock");
    String line = string_printf(a, "bytes " STR_FMT " v1.0.0 %s\n", STR_ARG(archives_url(a, "bytes-badlock")),
                                BYTES_BADLOCK);
    String lock = string_printf(a, "rig.lock 1\n" STR_FMT, STR_ARG(line));
    String why = write_case_lock(a, &c, line);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, c.dir, &r, &why, "greetings", "v0.1.0")) return why;
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    why = expect_result(a, "rig get of greetings", &r, 1, {},
                        string_printf(a,
                                      "rig: error: " STR_FMT "%cbytes-badlock%cv1.0.0.tar.gz's rig.lock:3: 'x-y' isn't "
                                      "a module's name\n",
                                      STR_ARG(ARCHIVES), separator, separator));
    if (why.count) return why;
    why = expect_lock(a, c.dir, "rig get of greetings", string_cstr(a, lock));
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

// get_drops_what_nothing_needs: rig get of chess v1.1.0, in an app with no
// lock, adds utf8 v1.2.0 and bytes via chess; then rig get of chess v1.0.0,
// whose lock needs utf8 v2.0.0, which needs nothing, moves utf8 to v2.0.0
// and removes bytes, each said. Both tags' trees stay in the cache.
static String get_drops_what_nothing_needs_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-drops");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    why = expect_result(a, "rig get of chess v1.1.0", &r, 0,
                        str("added chess v1.1.0\nadded bytes v1.0.0 via chess\nadded utf8 v1.2.0 via chess\n"), {});
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.0.0")) return why;
    why = expect_result(a, "rig get of chess v1.0.0", &r, 0,
                        str("updated chess v1.0.0 (was v1.1.0)\nremoved bytes v1.0.0, which nothing needs now\n"
                            "updated utf8 v2.0.0 (was v1.2.0) via chess\n"),
                        {});
    if (why.count) return why;
    const Expected_Line lines[] = {
        {"chess", "chess", "v1.0.0", CHESS_V100, nullptr},
        {"utf8", "utf8", "v2.0.0", UTF8_V200, "chess"},
    };
    why = expect_lock(a, app, "rig get of chess v1.0.0", string_cstr(a, expected_lock(a, lines, 2)));
    if (why.count) return why;
    return expect_cache(a, c.cache,
                        string_cstr(a, string_printf(a, "%s %s %s %s %s", CHESS_V100, UTF8_V120, BYTES_V100,
                                                     UTF8_V200, CHESS_V110)));
}

// fetch_with_via_lines: rig fetch of a lock with via lines, and an empty
// cache, fetches every line in the lock's order, via ones as direct ones.
static String fetch_with_via_lines_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "fetch-via");
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(c.dir)), expected_lock(a, JSON_LINES, 3))) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0,
                        str("fetched bytes v1.0.0\nfetched json v0.1.0\nfetched utf8 v1.2.0\n"), {});
    if (why.count) return why;
    return expect_cache(a, c.cache, json_trees(a, ""));
}

// remove_direct_and_its_dependencies: after rig get of json, rig remove
// json takes out its line and the two lines nothing needs then, leaving the
// lock's header alone. The cache keeps the three trees: it's shared, and
// never pruned.
static String remove_direct_and_its_dependencies_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "remove-direct");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, app, &r, &why, "remove", "json")) return why;
    why = expect_result(a, "rig remove json", &r, 0,
                        str("removed json v0.1.0\nremoved bytes v1.0.0, which nothing needs now\nremoved utf8 v1.2.0, "
                            "which nothing needs now\n"),
                        {});
    if (why.count) return why;
    why = expect_lock(a, app, "rig remove json", GET_HEADER);
    if (why.count) return why;
    return expect_cache(a, c.cache, json_trees(a, ""));
}

// remove_keeps_what_another_needs: with json and chess v1.1.0, which both
// need utf8 and bytes, rig remove json leaves those two via chess alone.
static String remove_keeps_what_another_needs_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "remove-keeps");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    why = expect_lock(a, app, "rig get of chess", string_cstr(a, expected_lock(a, CHESS_JSON_LINES, 4)));
    if (why.count) return why;
    if (!run_rig_in(a, rig, app, &r, &why, "remove", "json")) return why;
    why = expect_result(a, "rig remove json", &r, 0,
                        str("removed json v0.1.0\nbytes v1.0.0 is via chess now\nutf8 v1.2.0 is via chess now\n"), {});
    if (why.count) return why;
    const Expected_Line lines[] = {
        {"bytes", "bytes", "v1.0.0", BYTES_V100, "chess"},
        {"chess", "chess", "v1.1.0", CHESS_V110, nullptr},
        {"utf8", "utf8", "v1.2.0", UTF8_V120, "chess"},
    };
    return expect_lock(a, app, "rig remove json", string_cstr(a, expected_lock(a, lines, 3)));
}

// remove_a_direct_one_another_needs: utf8 got directly, then json, which
// needs it too: rig remove utf8 leaves its line, via json now, and bytes,
// which utf8's own lock and json's both needed, is via json alone. The lock
// is then the one rig get of json alone writes.
static String remove_a_direct_one_another_needs_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "remove-direct-needed");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v1.2.0")) return why;
    why = expect_result(a, "rig get of utf8", &r, 0, str("added utf8 v1.2.0\nadded bytes v1.0.0 via utf8\n"), {});
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "json", "v0.1.0")) return why;
    why = expect_result(a, "rig get of json", &r, 0, str("added json v0.1.0\nbytes v1.0.0 is via json,utf8 now\n"),
                        {});
    if (why.count) return why;
    if (!run_rig_in(a, rig, app, &r, &why, "remove", "utf8")) return why;
    why = expect_result(a, "rig remove utf8", &r, 0,
                        str("utf8 v1.2.0 is no longer a direct dependency; it stays via json\nbytes v1.0.0 is via json "
                            "now\n"),
                        {});
    if (why.count) return why;
    return expect_lock(a, app, "rig remove utf8", string_cstr(a, expected_lock(a, JSON_LINES, 3)));
}

// rig remove NAME in `dir`, which must fail with `err` on stderr (after
// `rig: error: `), printing nothing, and leave the lock `lock` byte for
// byte, no rig.lock.partial-PID beside it. {} when it does, otherwise why
// not.
static String expect_remove_refused(Arena *a, String rig, String dir, const char *name, String lock, String err) {
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &r, &why, "remove", name)) return why;
    String what = string_printf(a, "rig remove %s", name);
    why = expect_result(a, string_cstr(a, what), &r, 1, {},
                        string_printf(a, "rig: error: " STR_FMT "\n", STR_ARG(err)));
    if (why.count) return why;
    return expect_lock(a, dir, string_cstr(a, what), string_cstr(a, lock));
}

// remove_a_direct_one_that_settled_a_tag: utf8 v2.0.0 got directly, then
// json, which wants v1.2.0, kept at v2.0.0, so v1.2.0's tree is never
// fetched. rig remove utf8 would have json's v1.2.0 join, whose tree the
// case's cache lacks, and no line of the lock names, so rig fetch can't
// fetch it: it's refused, naming json's lock and the rig get that can. Once
// that rig get has run, rig remove utf8 keeps utf8 via json.
static String remove_a_direct_one_that_settled_a_tag_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "remove-settled-tag");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v2.0.0")) return why;
    why = expect_result(a, "rig get of utf8", &r, 0, str("added utf8 v2.0.0\n"), {});
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "json", "v0.1.0")) return why;
    why = expect_result(a, "rig get of json", &r, 0,
                        str("added json v0.1.0\nadded bytes v1.0.0 via json\nkept utf8 v2.0.0, which json wants at "
                            "v1.2.0\n"),
                        {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, string_cstr(a, string_printf(a, "%s %s %s", JSON_V010, BYTES_V100, UTF8_V200)));
    if (why.count) return why;
    const Expected_Line settled[] = {
        {"bytes", "bytes", "v1.0.0", BYTES_V100, "json"},
        {"json", "json", "v0.1.0", JSON_V010, nullptr},
        {"utf8", "utf8", "v2.0.0", UTF8_V200, nullptr},
    };
    why = expect_remove_refused(a, rig, app, "utf8", expected_lock(a, settled, 3),
                                string_printf(a,
                                              "'utf8' (v1.2.0), which json's rig.lock names, isn't in the cache, and "
                                              "rig fetch fetches only rig.lock's lines; run rig get " STR_FMT
                                              "@v1.2.0 first",
                                              STR_ARG(archives_url(a, "utf8"))));
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v1.2.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of utf8 v1.2.0 failed"), r.err);
    if (!run_rig_in(a, rig, app, &r, &why, "remove", "utf8")) return why;
    why = expect_result(a, "rig remove utf8", &r, 0,
                        str("utf8 v1.2.0 is no longer a direct dependency; it stays via json\nbytes v1.0.0 is via json "
                            "now\n"),
                        {});
    if (why.count) return why;
    return expect_lock(a, app, "rig remove utf8", string_cstr(a, expected_lock(a, JSON_LINES, 3)));
}

// remove_writes_nothing_on_refusal: each refusal of rig remove exits 1 and
// writes nothing: a via line, which goes only once nothing needs it; a name
// the lock hasn't; a direct line whose tree an empty cache lacks, whose own
// lock it can't read then (rig remove never fetches); and utf8 v2.0.0,
// direct, which settles json's and chess v1.0.0's clash, said with chess's
// side first, as the direct lines are walked in name order.
static String remove_writes_nothing_on_refusal_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "remove-refused");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    String lock = expected_lock(a, JSON_LINES, 3);
    why = expect_remove_refused(a, rig, app, "utf8", lock,
                                str("'utf8' is json's dependency, not this program's; rig remove takes it out once "
                                    "nothing needs it"));
    if (why.count) return why;
    why = expect_remove_refused(a, rig, app, "nope", lock, str("there's no 'nope' in rig.lock"));
    if (why.count) return why;

    // json's and chess's lines, as a fresh clone has them, and a cache of
    // their own, empty.
    String fresh = string_printf(a, STR_FMT "/fresh", STR_ARG(c.dir));
    String chess_lock = expected_lock(a, CHESS_JSON_LINES, 4);
    if (!write_test_file(string_printf(a, STR_FMT "/rig.lock", STR_ARG(fresh)), chess_lock)) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    set_rig_cache(a, path_absolute(a, os_current_directory(a), string_printf(a, STR_FMT "/empty", STR_ARG(c.dir)),
                                   HOST_IS_WINDOWS));
    why = expect_remove_refused(a, rig, fresh, "json", chess_lock,
                                str("'chess' (v1.1.0) isn't in the cache, and rig remove reads its rig.lock; run rig "
                                    "fetch first"));
    if (why.count) return why;
    set_rig_cache(a, c.cache);

    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v2.0.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of utf8 v2.0.0 failed"), r.err);
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.0.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of chess v1.0.0 failed"), r.err);
    const Expected_Line settled[] = {
        {"bytes", "bytes", "v1.0.0", BYTES_V100, "json"},
        {"chess", "chess", "v1.0.0", CHESS_V100, nullptr},
        {"json", "json", "v0.1.0", JSON_V010, nullptr},
        {"utf8", "utf8", "v2.0.0", UTF8_V200, nullptr},
    };
    return expect_remove_refused(a, rig, app, "utf8", expected_lock(a, settled, 4),
                                 string_printf(a,
                                               "utf8 can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; "
                                               "run rig get " STR_FMT "@TAG to choose one",
                                               STR_ARG(archives_url(a, "utf8"))));
}

// The marker rig vendor writes in its copy of the lock line `name`, the
// test archives' LIB `library` at `tag`, with `checksum`: .rig-vendor's
// one line.
static String vendor_marker_text(Arena *a, const char *name, const char *library, const char *tag,
                                 const char *checksum) {
    return string_printf(a, "# made by rig vendor; %s " STR_FMT " %s %s\n", name, STR_ARG(archives_url(a, library)),
                         tag, checksum);
}

// `app`'s modules directory, absolute, with the host's separators, as rig
// vendor's messages name it, and `name` in it when it isn't null.
static String app_modules(Arena *a, String app, const char *name = nullptr) {
    String modules = path_absolute(a, os_current_directory(a), string_printf(a, STR_FMT "/modules", STR_ARG(app)),
                                   HOST_IS_WINDOWS);
    return name ? path_absolute(a, modules, str(name), HOST_IS_WINDOWS) : modules;
}

// What `app`/modules holds: {} when it's `names` (sorted, separated by
// spaces), nothing else, no .NAME.partial-PID or .NAME.old-PID left by rig
// vendor among them; otherwise what it holds.
static String expect_modules(Arena *a, String app, const char *names) {
    Array<String> held = {};
    os_list_directory(a, string_printf(a, STR_FMT "/modules", STR_ARG(app)), &held);
    String listed = {};
    for (s64 i = 0; i < held.count; i++) {
        listed = listed.count ? string_printf(a, STR_FMT " " STR_FMT, STR_ARG(listed), STR_ARG(held[i])) : held[i];
    }
    array_free(&held);
    if (string_eq(listed, str(names))) return {};
    return string_printf(a, STR_FMT "/modules holds \"" STR_FMT "\", expected \"%s\"", STR_ARG(app), STR_ARG(listed),
                         names);
}

// {} when `app`/modules/NAME is rig vendor's copy of the test archives'
// LIB `library` at `tag`: the files of tests/archives/LIB/TAG, byte for
// byte (none of them has a directory), and its marker for `checksum`,
// .rig-vendor, and nothing else; otherwise how it isn't.
static String expect_vendored(Arena *a, String app, const char *name, const char *library, const char *tag,
                              const char *checksum) {
    String copy = string_printf(a, STR_FMT "/modules/%s", STR_ARG(app), name);
    String source = string_printf(a, "tests/archives/%s/%s", library, tag);
    Array<String> files = {}, held = {};
    os_list_directory(a, source, &files);
    os_list_directory(a, copy, &held);
    String why = {};
    // The marker's name sorts first, its '.' before any letter.
    if (held.count != files.count + 1 || !string_eq(held[0], str(".rig-vendor"))) {
        why = string_printf(a, STR_FMT " doesn't hold " STR_FMT "'s files and .rig-vendor alone", STR_ARG(copy),
                            STR_ARG(source));
    }
    for (s64 i = 0; !why.count && i < files.count; i++) {
        String want = {}, got = {};
        os_read_file(a, string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(source), STR_ARG(files[i])), &want);
        bool there = os_read_file(a, string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(copy), STR_ARG(files[i])), &got);
        if (!there || !string_eq(got, want)) {
            why = string_printf(a, STR_FMT "/" STR_FMT " isn't " STR_FMT "'s", STR_ARG(copy), STR_ARG(files[i]),
                                STR_ARG(source));
        }
    }
    array_free(&files);
    array_free(&held);
    if (why.count) return why;
    String marker = {};
    os_read_file(a, string_printf(a, STR_FMT "/.rig-vendor", STR_ARG(copy)), &marker);
    String expected = vendor_marker_text(a, name, library, tag, checksum);
    if (string_eq(marker, expected)) return {};
    return first_difference(a, string_cstr(a, string_printf(a, STR_FMT "/.rig-vendor", STR_ARG(copy))), expected,
                            marker);
}

// A vendor case's start: get_json's, then rig vendor, which must copy
// json's three lines into app/modules. {} when it did, otherwise why not.
static String vendor_json(Arena *a, String rig, const Lock_Case *c, String *app) {
    String why = get_json(a, rig, c, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, *app, &r, &why, "vendor")) return why;
    why = expect_result(a, "rig vendor", &r, 0,
                        str("vendored bytes v1.0.0\nvendored json v0.1.0\nvendored utf8 v1.2.0\n"), {});
    if (why.count) return why;
    return expect_modules(a, *app, "bytes json utf8");
}

// vendor_copies_every_line: after rig get of json, rig vendor copies the
// three locked trees into app/modules, each with its marker, and leaves
// rig.lock byte for byte. With an empty cache the program then builds and
// runs from the copies alone, json's #import "utf8" finding modules/utf8,
// and the program's own #import "utf8" is still refused, utf8 being json's.
static String vendor_copies_every_line_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "vendor-copies");
    String app = {};
    String why = vendor_json(a, rig, &c, &app);
    if (why.count) return why;
    why = expect_lock(a, app, "rig vendor", string_cstr(a, expected_lock(a, JSON_LINES, 3)));
    if (why.count) return why;
    why = expect_vendored(a, app, "bytes", "bytes", "v1.0.0", BYTES_V100);
    if (why.count) return why;
    why = expect_vendored(a, app, "json", "json", "v0.1.0", JSON_V010);
    if (why.count) return why;
    why = expect_vendored(a, app, "utf8", "utf8", "v1.2.0", UTF8_V120);
    if (why.count) return why;

    String empty = string_printf(a, STR_FMT "/empty-cache", STR_ARG(c.dir));
    if (!os_make_directories(empty)) {
        return string_printf(a, "can't make " STR_FMT ": " STR_FMT, STR_ARG(empty), STR_ARG(os_error_message(a)));
    }
    set_rig_cache(a, path_absolute(a, os_current_directory(a), empty, HOST_IS_WINDOWS));
    why = build_and_run_main(a, rig, app, str("4 characters, by utf8 1.2.0\n"));
    if (why.count) return why;
    why = expect_cache(a, empty, "");
    if (why.count) return why;
    const char *imports_utf8 = "#import \"utf8\";\n\nmain :: () {}\n";
    if (!write_test_file(string_printf(a, STR_FMT "/imports_utf8.rig", STR_ARG(app)), str(imports_utf8))) {
        return string_printf(a, "can't write imports_utf8.rig: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    Process_Result r = {};
    if (!run_rig_in(a, rig, app, &r, &why, "build", "imports_utf8.rig", "-o", "imports_utf8")) return why;
    return expect_result(a, "rig build imports_utf8.rig", &r, 1, {},
                         string_printf(a,
                                       "imports_utf8.rig:1:9: error: 'utf8' is json's dependency, not this "
                                       "program's; rig get " STR_FMT "@v1.2.0 to use it directly\n"
                                       "    #import \"utf8\";\n            ^\n",
                                       STR_ARG(archives_url(a, "utf8"))));
}

// vendor_again: rig vendor a second time leaves each copy, said vendored
// already; rig get then moves utf8 to v2.0.0, saying that utf8's copy is
// v1.2.0's, and a build, json's #import "utf8" finding that copy, is
// refused; rig vendor then replaces it, unchanged since rig vendor made
// it, the other two left, and the program builds with utf8 2.0.0. No
// temporary directory is left.
static String vendor_again_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "vendor-again");
    String app = {};
    String why = vendor_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, app, &r, &why, "vendor")) return why;
    why = expect_result(a, "rig vendor again", &r, 0,
                        str("bytes v1.0.0 is vendored already\njson v0.1.0 is vendored already\nutf8 v1.2.0 is "
                            "vendored already\n"),
                        {});
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v2.0.0")) return why;
    why = expect_result(a, "rig get of utf8 v2.0.0", &r, 0,
                        str("updated utf8 v2.0.0 (was v1.2.0); it's a direct dependency now\n"
                            "kept utf8 v2.0.0, which json wants at v1.2.0\n"
                            "modules/utf8 is rig vendor's copy of utf8 v1.2.0; run rig vendor to copy v2.0.0\n"),
                        {});
    if (why.count) return why;
    if (!run_rig_in(a, rig, app, &r, &why, "build", "main.rig", "-o", "main")) return why;
    String json_module =
        path_absolute(a, app_modules(a, app, "json"), str("module.rig"), HOST_IS_WINDOWS);
    why = expect_result(a, "rig build before rig vendor", &r, 1, {},
                        string_printf(a,
                                      STR_FMT ":2:9: error: modules/utf8 is rig vendor's copy of utf8 v1.2.0; run "
                                              "rig vendor to copy v2.0.0\n    #import \"utf8\";\n            ^\n",
                                      STR_ARG(json_module)));
    if (why.count) return why;
    if (!run_rig_in(a, rig, app, &r, &why, "vendor")) return why;
    why = expect_result(a, "rig vendor after utf8 v2.0.0", &r, 0,
                        str("bytes v1.0.0 is vendored already\njson v0.1.0 is vendored already\nvendored utf8 v2.0.0 "
                            "(was v1.2.0)\n"),
                        {});
    if (why.count) return why;
    why = expect_modules(a, app, "bytes json utf8");
    if (why.count) return why;
    why = expect_vendored(a, app, "utf8", "utf8", "v2.0.0", UTF8_V200);
    if (why.count) return why;
    return build_and_run_main(a, rig, app, str("4 characters, by utf8 2.0.0\n"));
}

// rig vendor in `dir`, which must fail with `err` on stderr (after `rig:
// error: `), printing nothing, and leave `app`/modules holding `modules`
// (expect_modules). {} when it does, otherwise why not.
static String expect_vendor_refused(Arena *a, String rig, String dir, String app, const char *modules, String err) {
    Process_Result r = {};
    String why = {};
    if (!run_rig_in(a, rig, dir, &r, &why, "vendor")) return why;
    why = expect_result(a, "rig vendor", &r, 1, {}, string_printf(a, "rig: error: " STR_FMT "\n", STR_ARG(err)));
    if (why.count) return why;
    return expect_modules(a, app, modules);
}

// vendor_refusals: each refusal of rig vendor exits 1 with nothing written
// in modules/, not even the lines before it that it would copy (chess,
// added after the first rig vendor, is never copied): a modules/json of the
// project's own, with no marker; a vendored copy edited since; a tree the
// cache lacks (rig vendor never fetches); a tree edited in the cache (here
// chess v1.1.0's given v1.0.0's rig.lock, so it has v1.0.0's checksum); and
// no lock.
static String vendor_refusals_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "vendor-refused");
    String app = {};
    String why = get_json(a, rig, &c, &app);
    if (why.count) return why;
    String mine = string_printf(a, STR_FMT "/modules/json/module.rig", STR_ARG(app));
    if (!os_make_directories(string_printf(a, STR_FMT "/modules/json", STR_ARG(app))) ||
        !write_test_file(mine, str("// the project's own json\n"))) {
        return string_printf(a, "can't write " STR_FMT ": " STR_FMT, STR_ARG(mine), STR_ARG(os_error_message(a)));
    }
    why = expect_vendor_refused(a, rig, app, app, "json",
                                string_printf(a, "'" STR_FMT "' isn't a copy rig vendor made; move it away to vendor "
                                                 "json",
                                              STR_ARG(app_modules(a, app, "json"))));
    if (why.count) return why;
    String text = {};
    if (!os_read_file(a, mine, &text) || !string_eq(text, str("// the project's own json\n"))) {
        return str("rig vendor changed the project's own modules/json");
    }
    if (!os_remove_tree(string_printf(a, STR_FMT "/modules", STR_ARG(app)))) {
        return string_printf(a, "can't remove modules/: " STR_FMT, STR_ARG(os_error_message(a)));
    }

    Process_Result r = {};
    if (!run_rig_in(a, rig, app, &r, &why, "vendor")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig vendor failed"), r.err);
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of chess v1.1.0 failed"), r.err);
    String extra = string_printf(a, STR_FMT "/modules/utf8/extra.rig", STR_ARG(app));
    if (!write_test_file(extra, str("// added by hand\n"))) {
        return string_printf(a, "can't write " STR_FMT ": " STR_FMT, STR_ARG(extra), STR_ARG(os_error_message(a)));
    }
    why = expect_vendor_refused(a, rig, app, app, "bytes json utf8",
                                string_printf(a,
                                              "'" STR_FMT "' has changed since rig vendor wrote it; move it away to "
                                              "vendor utf8 again",
                                              STR_ARG(app_modules(a, app, "utf8"))));
    if (why.count) return why;
    if (!os_remove_tree(extra)) {
        return string_printf(a, "can't remove " STR_FMT ": " STR_FMT, STR_ARG(extra), STR_ARG(os_error_message(a)));
    }

    String empty = string_printf(a, STR_FMT "/empty-cache", STR_ARG(c.dir));
    set_rig_cache(a, path_absolute(a, os_current_directory(a), empty, HOST_IS_WINDOWS));
    why = expect_vendor_refused(a, rig, app, app, "bytes json utf8",
                                str("'chess' (v1.1.0) isn't in the cache; run rig fetch, then rig vendor"));
    if (why.count) return why;
    set_rig_cache(a, c.cache);

    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    String tree = string_printf(a, STR_FMT "%c%s", STR_ARG(c.cache), separator, CHESS_V110);
    String chess_lock = string_printf(a, STR_FMT "%crig.lock", STR_ARG(tree), separator);
    String v100_lock = {};
    if (!os_read_file(a, str("tests/archives/chess/v1.0.0/rig.lock"), &v100_lock) ||
        !os_write_file(chess_lock, v100_lock)) {
        return string_printf(a, "can't change " STR_FMT ": " STR_FMT, STR_ARG(chess_lock),
                             STR_ARG(os_error_message(a)));
    }
    why = expect_vendor_refused(a, rig, app, app, "bytes json utf8",
                                string_printf(a,
                                              "'chess' (v1.1.0) has changed in the cache, at " STR_FMT
                                              ": its files' checksum is %s; delete it and run rig fetch",
                                              STR_ARG(tree), CHESS_V100));
    if (why.count) return why;
    why = expect_lock(a, app, "rig vendor", string_cstr(a, expected_lock(a, CHESS_JSON_LINES, 4)));
    if (why.count) return why;

    String none = string_printf(a, STR_FMT "/none", STR_ARG(c.dir));
    if (!os_make_directories(none)) {
        return string_printf(a, "can't make " STR_FMT ": " STR_FMT, STR_ARG(none), STR_ARG(os_error_message(a)));
    }
    why = expect_no_lock_above(a, none);
    if (why.count) return why;
    return expect_vendor_refused(
        a, rig, none, none, "",
        string_printf(a, "there's no rig.lock in '" STR_FMT "' or above it; rig get makes one",
                      STR_ARG(path_absolute(a, os_current_directory(a), none, HOST_IS_WINDOWS))));
}

// vendor_cannot_write: rig vendor that can't replace utf8's copy, after
// rig get moved utf8 to v2.0.0 (on Linux a modules/ it can't write in, on
// Windows a file of the old copy held open, so the copy can't be renamed),
// fails, having said the two lines it had nothing to do for, and leaves the
// old copy as it was, with no temporary directory beside it. Once it can,
// rig vendor replaces it. As root, whom a mode doesn't stop, the Linux side
// can't be made to fail, so only the replacing is checked there.
static String vendor_cannot_write_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "vendor-cannot-write");
    String app = {};
    String why = vendor_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "utf8", "v2.0.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of utf8 v2.0.0 failed"), r.err);
    // The failure is said after the library's name and tag.
#ifdef _WIN32
    bool failing = true;
    String old_file = path_absolute(a, app_modules(a, app, "utf8"), str("module.rig"), true);
    // Without FILE_SHARE_DELETE, which renaming its directory needs.
    HANDLE held = CreateFileW(to_wide(a, old_file), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (held == INVALID_HANDLE_VALUE && !os_fail()) {
        return string_printf(a, "can't open " STR_FMT ": " STR_FMT, STR_ARG(old_file), STR_ARG(os_error_message(a)));
    }
    bool started = run_rig_in(a, rig, app, &r, &why, "vendor");
    CloseHandle(held);
    if (!started) return why;
    String prefix = string_printf(a, "rig: error: 'utf8' (v2.0.0): cannot write '" STR_FMT "': ",
                                  STR_ARG(app_modules(a, app, "utf8")));
#else
    bool failing = geteuid() != 0;
    String modules = app_modules(a, app);
    String prefix =
        string_printf(a, "rig: error: 'utf8' (v2.0.0): cannot write '" STR_FMT "/.utf8.partial-", STR_ARG(modules));
    if (failing) {
        if (chmod(string_cstr(a, modules), 0555) != 0) {
            return string_printf(a, "can't make " STR_FMT " read-only: " STR_FMT, STR_ARG(modules),
                                 STR_ARG(os_error_message(a)));
        }
        bool started = run_rig_in(a, rig, app, &r, &why, "vendor");
        chmod(string_cstr(a, modules), 0755);
        if (!started) return why;
    }
#endif
    if (failing) {
        // The system's reason, and on Linux the process's id, are the
        // system's: the rest of the message is checked.
        String err = string_printf(a, STR_FMT "REST\n", STR_ARG(prefix));
        if (starts_with(r.err, string_cstr(a, prefix)) && ends_with(r.err, "\n")) {
            String rest = string_slice(r.err, prefix.count, r.err.count - prefix.count - 1);
            if (rest.count && !memchr(rest.data, '\n', (size_t)rest.count)) err = r.err;
        }
        why = expect_result(a, "rig vendor", &r, 1,
                            str("bytes v1.0.0 is vendored already\njson v0.1.0 is vendored already\n"), err);
        if (why.count) return why;
        why = expect_modules(a, app, "bytes json utf8");
        if (why.count) return why;
        why = expect_vendored(a, app, "utf8", "utf8", "v1.2.0", UTF8_V120);
        if (why.count) return why;
    }
    if (!run_rig_in(a, rig, app, &r, &why, "vendor")) return why;
    why = expect_result(a, "rig vendor once it can write", &r, 0,
                        str("bytes v1.0.0 is vendored already\njson v0.1.0 is vendored already\nvendored utf8 v2.0.0 "
                            "(was v1.2.0)\n"),
                        {});
    if (why.count) return why;
    why = expect_modules(a, app, "bytes json utf8");
    if (why.count) return why;
    return expect_vendored(a, app, "utf8", "utf8", "v2.0.0", UTF8_V200);
}

// vendor_without_a_cache_directory: with RIG_CACHE and the host's variables
// unset (cache_variables_unset), and put back after, rig vendor in a project
// whose copies are all there needs no cache, as a fresh clone that commits
// modules/ has none: 0, each said vendored already. Then rig get adds chess,
// a line to copy, into the case's own cache, which RIG_CACHE names again
// once the variables are put back. With them unset again, rig vendor gives
// cache_directory's reason, exit 1, with modules/ as it was.
static String vendor_without_a_cache_directory_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "vendor-no-cache");
    String app = {};
    String why = vendor_json(a, rig, &c, &app);
    if (why.count) return why;
    Saved_Variable saved[3] = {};
    cache_variables_unset(a, saved);
    Process_Result r = {};
    bool started = run_rig_in(a, rig, app, &r, &why, "vendor");
    cache_variables_restore(a, saved);
    if (!started) return why;
    why = expect_result(a, "rig vendor with no cache directory", &r, 0,
                        str("bytes v1.0.0 is vendored already\njson v0.1.0 is vendored already\nutf8 v1.2.0 is "
                            "vendored already\n"),
                        {});
    if (why.count) return why;
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of chess v1.1.0 failed"), r.err);
    why = expect_cache(a, c.cache, json_trees(a, CHESS_V110));
    if (why.count) return why;
    cache_variables_unset(a, saved);
    started = run_rig_in(a, rig, app, &r, &why, "vendor");
    cache_variables_restore(a, saved);
    if (!started) return why;
    why = expect_result(a, "rig vendor of chess with no cache directory", &r, 1, {},
                        string_printf(a, "rig: error: %s\n", NO_CACHE_DIRECTORY));
    if (why.count) return why;
    why = expect_modules(a, app, "bytes json utf8");
    if (why.count) return why;
    return expect_vendored(a, app, "utf8", "utf8", "v1.2.0", UTF8_V120);
}

// remove_leaves_a_vendored_copy: rig remove json after rig vendor takes the
// three lines out of the lock, and names each copy rig vendor made of them,
// which it leaves: a module of the project's own now.
static String remove_leaves_a_vendored_copy_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "remove-vendored");
    String app = {};
    String why = vendor_json(a, rig, &c, &app);
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_in(a, rig, app, &r, &why, "remove", "json")) return why;
    why = expect_result(a, "rig remove json", &r, 0,
                        str("removed json v0.1.0\nremoved bytes v1.0.0, which nothing needs now\nremoved utf8 v1.2.0, "
                            "which nothing needs now\n"
                            "modules/bytes, which rig vendor made, is still there; delete it, or the project keeps "
                            "using it\n"
                            "modules/json, which rig vendor made, is still there; delete it, or the project keeps "
                            "using it\n"
                            "modules/utf8, which rig vendor made, is still there; delete it, or the project keeps "
                            "using it\n"),
                        {});
    if (why.count) return why;
    why = expect_lock(a, app, "rig remove json", GET_HEADER);
    if (why.count) return why;
    why = expect_modules(a, app, "bytes json utf8");
    if (why.count) return why;
    return expect_vendored(a, app, "json", "json", "v0.1.0", JSON_V010);
}

// get_notes_vendored_copies: rig get of chess v1.1.0, then rig vendor of
// its three lines; rig get of chess v1.0.0 then says, after its changes,
// in the names' order, that bytes' copy, a line that went, is still
// there, and that chess's and utf8's copies are of the trees they had
// before; it writes nothing in modules/.
static String get_notes_vendored_copies_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-notes-vendored");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.1.0")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of chess v1.1.0 failed"), r.err);
    if (!run_rig_in(a, rig, app, &r, &why, "vendor")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig vendor failed"), r.err);
    if (!rig_get(a, rig, app, &r, &why, "chess", "v1.0.0")) return why;
    why = expect_result(a, "rig get of chess v1.0.0", &r, 0,
                        str("updated chess v1.0.0 (was v1.1.0)\nremoved bytes v1.0.0, which nothing needs now\n"
                            "updated utf8 v2.0.0 (was v1.2.0) via chess\n"
                            "modules/bytes, which rig vendor made, is still there; delete it, or the project keeps "
                            "using it\n"
                            "modules/chess is rig vendor's copy of chess v1.1.0; run rig vendor to copy v1.0.0\n"
                            "modules/utf8 is rig vendor's copy of utf8 v1.2.0; run rig vendor to copy v2.0.0\n"),
                        {});
    if (why.count) return why;
    why = expect_modules(a, app, "bytes chess utf8");
    if (why.count) return why;
    return expect_vendored(a, app, "chess", "chess", "v1.1.0", CHESS_V110);
}

// get_refuses_names_in_another_case: rig get of greetings as lib, then of
// rig-shout as LIB, a name lib's in another case alone, which no lock may
// hold beside it, is refused, the lock as it was; and rig vendor of a lock
// written by hand with both refuses it as it reads it, at the second
// line, with nothing written in modules/ (on Windows the two copies would
// be one directory).
static String get_refuses_names_in_another_case_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "get-case");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    if (!os_make_directories(app)) {
        return string_printf(a, "can't make the case's directory: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    Process_Result r = {};
    if (!rig_get(a, rig, app, &r, &why, "greetings", "v0.1.0", "lib")) return why;
    if (r.exit_code != 0) return with_stderr(a, str("rig get of greetings as lib failed"), r.err);
    String lock = {};
    os_read_file(a, string_printf(a, STR_FMT "/rig.lock", STR_ARG(app)), &lock);
    if (!rig_get(a, rig, app, &r, &why, "rig-shout", "v1.0.0", "LIB")) return why;
    why = expect_result(a, "rig get of rig-shout as LIB", &r, 1, {},
                        str("rig: error: 'LIB' differs from 'lib', which rig.lock has, only in case; choose another "
                            "name with as NAME\n"));
    if (why.count) return why;
    why = expect_lock(a, app, "rig get of rig-shout as LIB", string_cstr(a, lock));
    if (why.count) return why;
    String both = string_printf(a, "rig.lock 1\nlib " STR_FMT " v0.1.0 %s\nLIB " STR_FMT " v1.0.0 %s\n",
                                STR_ARG(archives_url(a, "greetings")), GREETINGS_V010,
                                STR_ARG(archives_url(a, "rig-shout")), SHOUT_V100);
    String lock_path = string_printf(a, STR_FMT "/rig.lock", STR_ARG(app));
    if (!write_test_file(lock_path, both)) {
        return string_printf(a, "can't write rig.lock: " STR_FMT, STR_ARG(os_error_message(a)));
    }
    if (!run_rig_in(a, rig, app, &r, &why, "vendor")) return why;
    String absolute_lock = path_absolute(a, os_current_directory(a), lock_path, HOST_IS_WINDOWS);
    why = expect_result(a, "rig vendor", &r, 1, {},
                        string_printf(a,
                                      "rig: error: " STR_FMT ":3: 'LIB' differs from 'lib', at line 2, only in case; "
                                      "names in a lock must differ in more, as Windows holds modules/LIB and "
                                      "modules/lib as one\n",
                                      STR_ARG(absolute_lock)));
    if (why.count) return why;
    return os_file_kind(app_modules(a, app)) == FILE_KIND_NONE ? String{} : str("rig vendor made app/modules");
}

// --- The network cases -------------------------------------------------------
//
// See the header: lock cases that fetch from github.com, run only when
// RIG_NETWORK_TESTS is "required".

// Whether RIG_NETWORK_TESTS says the network cases run.
static bool network_required() {
    const char *value = getenv("RIG_NETWORK_TESTS");
    return value && strcmp(value, "required") == 0;
}

// The checksums of rig-json's and rig-utf8's v0.1.0 trees, the public tags
// the network cases fetch, json's lock naming utf8's. A tag never moves:
// if either were moved, rig fetch would refuse it, naming both checksums,
// and the fix is a new tag, with new checksums here and in
// tests/projects/fetched_from_github/rig.lock, whose lines hold these same
// two (network_get_rig_json holds these, and that lock's lines, to what
// rig get writes, network_fetch_rig_json that lock to the trees).
static const char *RIG_JSON_V010 = "sha256-1d95a47f9e93c28a4432369cc827bc1c0414e8a82ab7422bfb074b7b625f527f";
static const char *RIG_UTF8_V010 = "sha256-e9e4045f326565eee86eda63bbf2ed477da865aa414ae6fb09f1a1bf0983758f";

// tests/projects/fetched_from_github/NAME's text, in *text. {} when it's
// read, otherwise why not.
static String read_fetched_file(Arena *a, const char *name, String *text) {
    String path = string_printf(a, "tests/projects/fetched_from_github/%s", name);
    if (os_read_file(a, path, text)) return {};
    return string_printf(a, "can't read " STR_FMT ": " STR_FMT, STR_ARG(path), STR_ARG(os_error_message(a)));
}

// Copies tests/projects/fetched_from_github/NAME into `dir`, making it
// first. {} when it did, otherwise why not.
static String copy_fetched_file(Arena *a, String dir, const char *name) {
    String text = {};
    String why = read_fetched_file(a, name, &text);
    if (why.count) return why;
    if (write_test_file(string_printf(a, STR_FMT "/%s", STR_ARG(dir), name), text)) return {};
    return string_printf(a, "can't copy tests/projects/fetched_from_github/%s into " STR_FMT ": " STR_FMT, name,
                         STR_ARG(dir), STR_ARG(os_error_message(a)));
}

// network_get_rig_json: rig get of rig-json at v0.1.0, in a project with
// no lock (app, with fetched_from_github's main.rig and imports_utf8.rig),
// adds json and, from json's own lock, utf8 via json, says so, and writes
// the lock fetched_from_github's holds below its comment, with
// RIG_JSON_V010 and RIG_UTF8_V010, leaving both trees, and nothing else, in
// the cache.
// Then, offline: main.rig builds against them and prints main.out;
// imports_utf8.rig is refused, as utf8 is only json's to import, though
// its tree is in the cache and its line in the program's lock; and with
// utf8's tree taken from the cache, main.rig's build is refused at json's
// #import "utf8", so the build before it read utf8 from that cache, not a
// copy elsewhere (a vendored one, or one beside rig).
static String network_get_rig_json_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "network-get-rig-json");
    String app = string_printf(a, STR_FMT "/app", STR_ARG(c.dir));
    String why = expect_no_lock_above(a, app);
    if (why.count) return why;
    String main_out = {};
    why = read_fetched_file(a, "main.out", &main_out);
    if (!why.count) why = copy_fetched_file(a, app, "main.rig");
    if (!why.count) why = copy_fetched_file(a, app, "imports_utf8.rig");
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_online(a, rig, app, &r, &why, "get", "https://github.com/WoozChucky/rig-json@v0.1.0")) return why;
    why = expect_result(a, "rig get", &r, 0, str("added json v0.1.0\nadded utf8 v0.1.0 via json\n"), {});
    if (why.count) return why;
    String lock = string_printf(a,
                                "%sjson  https://github.com/WoozChucky/rig-json  v0.1.0  %s\n"
                                "utf8  https://github.com/WoozChucky/rig-utf8  v0.1.0  %s  via json\n",
                                GET_HEADER, RIG_JSON_V010, RIG_UTF8_V010);
    why = expect_lock(a, app, "rig get of rig-json", string_cstr(a, lock));
    if (why.count) return why;
    // fetched_from_github's lock, which network_fetch_rig_json fetches, is
    // this one with its own comment in place of rig get's: from its version
    // line, the first line after that comment, every column the same, via
    // json included, which rig fetch alone wouldn't check. A difference is
    // said by the committed file's own line numbers.
    String committed = {};
    why = read_fetched_file(a, "rig.lock", &committed);
    if (why.count) return why;
    s64 at = find_from(committed, 0, str("\nrig.lock 1\n"));
    if (at < 0) return str("tests/projects/fetched_from_github/rig.lock has no \"rig.lock 1\" line after its comment");
    s64 lines = find_from(lock, 0, str("rig.lock 1\n"));
    String expected = string_printf(a, STR_FMT STR_FMT, STR_ARG(string_slice(committed, 0, at + 1)),
                                    STR_ARG(string_slice(lock, lines, lock.count - lines)));
    if (!string_eq(committed, expected)) {
        return first_difference(a, "tests/projects/fetched_from_github/rig.lock", expected, committed);
    }
    why = expect_cache(a, c.cache, string_cstr(a, string_printf(a, "%s %s", RIG_JSON_V010, RIG_UTF8_V010)));
    if (why.count) return why;
    why = build_and_run_main(a, rig, app, main_out);
    if (why.count) return why;
    // imports_utf8.rig's first line is a comment, so its #import is on the
    // second.
    if (!run_rig_in(a, rig, app, &r, &why, "build", "imports_utf8.rig", "-o", "imports_utf8")) return why;
    why = expect_result(a, "rig build imports_utf8.rig", &r, 1, {},
                        str("imports_utf8.rig:2:9: error: 'utf8' is json's dependency, not this program's; rig get "
                            "https://github.com/WoozChucky/rig-utf8@v0.1.0 to use it directly\n"
                            "    #import \"utf8\";\n"
                            "            ^\n"));
    if (why.count) return why;
    String utf8_tree = string_printf(a, STR_FMT "/%s", STR_ARG(c.cache), RIG_UTF8_V010);
    if (!os_remove_tree(utf8_tree)) {
        return string_printf(a, "can't remove " STR_FMT ": " STR_FMT, STR_ARG(utf8_tree),
                             STR_ARG(os_error_message(a)));
    }
    // json's module.rig imports utf8 on its line 17, at v0.1.0, which never
    // moves.
    String json_module =
        path_absolute(a, c.cache, string_printf(a, "%s/module.rig", RIG_JSON_V010), HOST_IS_WINDOWS);
    if (!run_rig_in(a, rig, app, &r, &why, "build", "main.rig", "-o", "main")) return why;
    return expect_result(a, "rig build main.rig without utf8's tree", &r, 1, {},
                         string_printf(a,
                                       STR_FMT ":17:9: error: 'utf8' (v0.1.0) isn't in the cache; run rig fetch\n"
                                               "    #import \"utf8\";\n"
                                               "            ^\n",
                                       STR_ARG(json_module)));
}

// network_fetch_rig_json: rig fetch of tests/projects/fetched_from_github's
// lock, as a fresh clone of a project that committed it runs, with an
// empty cache: it fetches rig-json and rig-utf8 at v0.1.0 from github.com,
// through its redirect to codeload.github.com, in the lock's order, and
// leaves their trees and nothing else, which it refuses unless they're the
// lock's checksums; main.rig then builds against them and prints main.out;
// and a second rig fetch has nothing to do.
static String network_fetch_rig_json_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "network-fetch-rig-json");
    String main_out = {};
    String why = read_fetched_file(a, "main.out", &main_out);
    if (!why.count) why = copy_fetched_file(a, c.dir, "rig.lock");
    if (!why.count) why = copy_fetched_file(a, c.dir, "main.rig");
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_online(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 0, str("fetched json v0.1.0\nfetched utf8 v0.1.0\n"), {});
    if (why.count) return why;
    why = expect_cache(a, c.cache, string_cstr(a, string_printf(a, "%s %s", RIG_JSON_V010, RIG_UTF8_V010)));
    if (why.count) return why;
    why = build_and_run_main(a, rig, c.dir, main_out);
    if (why.count) return why;
    if (!run_rig_online(a, rig, c.dir, &r, &why, "fetch")) return why;
    return expect_result(a, "a second rig fetch", &r, 0, {}, {});
}

// network_missing_tag: a tag rig-json hasn't is said with the repository's
// URL and the one that answered 404, codeload.github.com's, as GitHub's
// archive URL redirects there whether the tag is there or not. Nothing is
// stored.
static String network_missing_tag_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "network-missing-tag");
    String why = write_case_lock(a, &c, string_printf(a, "json https://github.com/WoozChucky/rig-json v9.9.9 %s\n",
                                                      RIG_JSON_V010));
    if (why.count) return why;
    Process_Result r = {};
    if (!run_rig_online(a, rig, c.dir, &r, &why, "fetch")) return why;
    why = expect_result(a, "rig fetch", &r, 1, {},
                        str("rig: error: 'json' (v9.9.9): https://github.com/WoozChucky/rig-json has no tag "
                            "'v9.9.9', or isn't a public repository (HTTP 404 from "
                            "https://codeload.github.com/WoozChucky/rig-json/tar.gz/refs/tags/v9.9.9)\n"));
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}

#ifndef _WIN32
// network_untrusted_ca: on Linux, with SSL_CERT_FILE naming
// tests/net/untrusted-ca.pem, a certificate that signed none of
// github.com's, rig fetch of tests/projects/fetched_from_github's lock
// trusts no authority github.com's certificate is signed by, and says so
// for each of its two lines. (Windows checks against its certificate
// store, which a test can't swap for one process: its TLS failures are
// unit-tested, winhttp_failure_reasons.) SSL_CERT_FILE is put back after.
static String network_untrusted_ca_test(Arena *a, String rig) {
    Lock_Case c = lock_case_start(a, "network-untrusted-ca");
    String why = copy_fetched_file(a, c.dir, "rig.lock");
    if (why.count) return why;
    Saved_Variable saved = variable_saved(a, "SSL_CERT_FILE");
    String pem = path_absolute(a, os_current_directory(a), str("tests/net/untrusted-ca.pem"), HOST_IS_WINDOWS);
    variable_set(a, saved.name, string_cstr(a, pem));
    Process_Result r = {};
    bool started = run_rig_online(a, rig, c.dir, &r, &why, "fetch");
    variable_restore(a, &saved);
    if (!started) return why;
    why = expect_result(a, "rig fetch", &r, 1, {},
                        str("rig: error: 'json' (v0.1.0): cannot fetch "
                            "https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: a TLS failure: "
                            "github.com's certificate isn't signed by an authority this system trusts\n"
                            "rig: error: 'utf8' (v0.1.0): cannot fetch "
                            "https://github.com/WoozChucky/rig-utf8/archive/refs/tags/v0.1.0.tar.gz: a TLS failure: "
                            "github.com's certificate isn't signed by an authority this system trusts\n"));
    if (why.count) return why;
    return expect_cache(a, c.cache, "");
}
#endif

// A lock case: its name, which it is reported as, and its test.
struct Lock_Test {
    const char *name;
    String (*test)(Arena *, String);
};

// Every lock case, each with its own cache, which RIG_CACHE names for its
// job's programs alone. Then the network cases, which fetch from
// github.com, each SKIP and counted unless RIG_NETWORK_TESTS is
// "required". In the pool, each case in its own directory,
// .build/tests/lock/CASE (lock_case_start), where it runs rig and the
// programs it builds and writes all it writes, so holding no key for
// them; every variable it changes (RIG_CACHE, the cache_variables_unset
// cases' and SSL_CERT_FILE) is changed for its own programs alone
// (variable_set). Each case but the network ones needs the test archives'
// job, `archives`, which they fetch from, and which fills bad_archives for
// fetch_refuses_bad_archives. The network cases need nothing, but hold
// tests/network, as tests/network's tests do (add_module_tests), so they
// fetch from github.com one at a time, never beside those tests' timed
// waits.
static void add_lock_tests(Job_List *list, s64 archives) {
    static const Lock_Test cases[] = {
        {"fetch_fills_the_cache", fetch_fills_the_cache_test},
        {"fetch_from_a_subdirectory", fetch_from_a_subdirectory_test},
        {"fetch_from_a_directory_with_a_space", fetch_from_a_directory_with_a_space_test},
        {"fetch_checksum_mismatch", fetch_checksum_mismatch_test},
        {"fetch_refuses_bad_archives", fetch_refuses_bad_archives_test},
        {"fetch_missing_archive", fetch_missing_archive_test},
        {"fetch_unknown_host", fetch_unknown_host_test},
        {"fetch_without_a_lock", fetch_without_a_lock_test},
        {"fetch_verify", fetch_verify_test},
#ifndef _WIN32
        {"fetch_verify_link", fetch_verify_link_test},
#endif
        {"fetch_long_paths", fetch_long_paths_test},
        {"fetch_bad_lock", fetch_bad_lock_test},
        {"fetch_bad_url", fetch_bad_url_test},
        {"fetch_cannot_install", fetch_cannot_install_test},
        {"fetch_without_a_cache_directory", fetch_without_a_cache_directory_test},
        {"fetch_with_a_relative_cache", fetch_with_a_relative_cache_test},
        {"get_creates_the_lock", get_creates_the_lock_test},
        {"get_names", get_names_test},
        {"get_updates", get_updates_test},
        {"get_refusals", get_refusals_test},
        {"get_unknown_host", get_unknown_host_test},
        {"get_gitea_on_a_known_host", get_gitea_on_a_known_host_test},
        {"get_no_connection", get_no_connection_test},
        {"build_and_check_stay_offline", build_and_check_stay_offline_test},
        {"get_keeps_a_hand_written_lock", get_keeps_a_hand_written_lock_test},
        {"get_from_a_subdirectory", get_from_a_subdirectory_test},
        {"get_from_a_directory_with_a_space", get_from_a_directory_with_a_space_test},
        {"get_cannot_install", get_cannot_install_test},
        {"get_cannot_write_the_lock", get_cannot_write_the_lock_test},
        {"get_without_a_cache_directory", get_without_a_cache_directory_test},
        {"get_an_empty_lock", get_an_empty_lock_test},
#ifndef _WIN32
        {"get_through_a_linked_lock", get_through_a_linked_lock_test},
#endif
        {"get_follows_dependencies", get_follows_dependencies_test},
        {"get_adds_to_via", get_adds_to_via_test},
        {"get_conflict", get_conflict_test},
        {"get_settles_by_direct", get_settles_by_direct_test},
        {"get_direct_of_a_via", get_direct_of_a_via_test},
        {"get_fetches_what_the_cache_lacks", get_fetches_what_the_cache_lacks_test},
        {"get_dependency_checksum", get_dependency_checksum_test},
        {"get_dependency_unreachable", get_dependency_unreachable_test},
        {"get_direct_line_checksum", get_direct_line_checksum_test},
        {"get_reads_a_cached_lock_that_isnt_right", get_reads_a_cached_lock_that_isnt_right_test},
        {"get_fetches_a_lock_that_isnt_right", get_fetches_a_lock_that_isnt_right_test},
        {"get_drops_what_nothing_needs", get_drops_what_nothing_needs_test},
        {"fetch_with_via_lines", fetch_with_via_lines_test},
        {"remove_direct_and_its_dependencies", remove_direct_and_its_dependencies_test},
        {"remove_keeps_what_another_needs", remove_keeps_what_another_needs_test},
        {"remove_a_direct_one_another_needs", remove_a_direct_one_another_needs_test},
        {"remove_a_direct_one_that_settled_a_tag", remove_a_direct_one_that_settled_a_tag_test},
        {"remove_writes_nothing_on_refusal", remove_writes_nothing_on_refusal_test},
        {"vendor_copies_every_line", vendor_copies_every_line_test},
        {"vendor_again", vendor_again_test},
        {"vendor_refusals", vendor_refusals_test},
        {"vendor_cannot_write", vendor_cannot_write_test},
        {"vendor_without_a_cache_directory", vendor_without_a_cache_directory_test},
        {"remove_leaves_a_vendored_copy", remove_leaves_a_vendored_copy_test},
        {"get_notes_vendored_copies", get_notes_vendored_copies_test},
        {"get_refuses_names_in_another_case", get_refuses_names_in_another_case_test},
    };
    static const Lock_Test network_cases[] = {
        {"network_get_rig_json", network_get_rig_json_test},
        {"network_fetch_rig_json", network_fetch_rig_json_test},
        {"network_missing_tag", network_missing_tag_test},
#ifndef _WIN32
        {"network_untrusted_ca", network_untrusted_ca_test},
#endif
    };
    os_make_directories(str(".build/tests/lock"));
    for (const Lock_Test &c : cases) {
        s64 job = add_test(
            list, c.name, "lock",
            [](Job *job, Arena *a) { job_report(job, ((const Lock_Test *)job->data)->test(a, runner_rig)); }, &c);
        job_in_pool(list, job);
        job_need(list, job, archives);
    }
    for (const Lock_Test &c : network_cases) {
        s64 job = add_test(list, c.name, "lock",
                           [](Job *job, Arena *a) {
                               if (!network_required()) {
                                   job_skip(job,
                                            string_printf(a, "network " STR_FMT ": RIG_NETWORK_TESTS isn't required",
                                                          STR_ARG(job->name)));
                                   return;
                               }
                               job_report(job, ((const Lock_Test *)job->data)->test(a, runner_rig));
                           },
                           &c);
        job_in_pool(list, job);
        job_hold(list, job, str("tests/network"));
    }
}

// --- The specification's examples -------------------------------------------
//
// See the header: every ```rig block of docs/rig-spec.md but a file= one,
// of the kind its fence's info string names, held to its output block; a
// file= block is written beside the next example for it to #load.

static const char *SPEC = "docs/rig-spec.md";
static const char *SPEC_DIR = ".build/tests/spec";

enum Example_Kind {
    EXAMPLE_PROGRAM,        // ```rig, or ```rig exit=N
    EXAMPLE_RUNTIME_ERROR,  // ```rig runtime-error
    EXAMPLE_ERROR,          // ```rig error
    EXAMPLE_FRAGMENT,       // ```rig fragment
    EXAMPLE_FILE,           // ```rig file=NAME.rig: no example, a file the next one can #load or #import
};

struct Example {
    s64 line;  // the opening fence's, from 1
    Example_Kind kind;
    s32 exit_code;     // a program's: 0 unless exit=N
    String file_name;  // a file='s NAME.rig, modules/M/F.rig or rig.lock
    String source;
    bool has_output;
    String output;  // the output block's text, each line ending in "\n"
    String bad;     // what's wrong with the fence or the block, or {}
};

// s without the spaces and tabs at its ends.
static String trim(String s) {
    while (s.count && (s.data[0] == ' ' || s.data[0] == '\t')) s = string_slice(s, 1, s.count - 1);
    while (s.count && (s.data[s.count - 1] == ' ' || s.data[s.count - 1] == '\t')) s.count--;
    return s;
}

// exit=N's status: N is digits and nothing else, 0 to 255. False when it
// isn't one.
static bool read_exit_status(String word, s32 *status) {
    if (word.count <= 5 || word.count > 8) return false;
    s32 value = 0;
    for (s64 i = 5; i < word.count; i++) {
        if (word.data[i] < '0' || word.data[i] > '9') return false;
        value = value * 10 + (word.data[i] - '0');
    }
    if (value > 255) return false;
    *status = value;
    return true;
}

// Whether c is an ASCII letter. In ASCII a capital and its small letter
// differ in bit 0x20 alone, so setting it makes any letter small, and only
// a letter's byte lands in 'a' to 'z' then.
static bool is_ascii_letter(u8 c) {
    return (c | 0x20) >= 'a' && (c | 0x20) <= 'z';
}

// Whether x and y are equal but for the case of their ASCII letters, as
// Windows compares names (a file= name has no other letters:
// is_example_file_name).
static bool same_file_name(String x, String y) {
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        u8 c = x.data[i], d = y.data[i];
        if (is_ascii_letter(c) ? (c | 0x20) != (d | 0x20) : c != d) return false;
    }
    return true;
}

// Whether name, up to its first '.', is a device's on Windows, in any case:
// CON, PRN, AUX, NUL, COM0 to COM9 or LPT0 to LPT9. Up to Windows 10 a file
// so named, whatever its extension, is the device: NUL.rig is the null
// device, and what's written to it is lost.
static bool is_device_name(String name) {
    s64 stem = 0;
    while (stem < name.count && name.data[stem] != '.') stem++;
    String s = string_slice(name, 0, stem);
    const char *devices[] = {"con", "prn", "aux", "nul"};
    for (const char *device : devices) {
        if (same_file_name(s, str(device))) return true;
    }
    if (stem != 4 || s.data[3] < '0' || s.data[3] > '9') return false;
    String prefix = string_slice(s, 0, 3);
    return same_file_name(prefix, str("com")) || same_file_name(prefix, str("lpt"));
}

// Whether `name`, a file='s name or one directory of its path, is one both
// systems hold: ASCII letters, digits, '_', '-' and '.' alone, so no
// separator and nothing a system reads otherwise ("C:", "*"), neither "."
// nor "..", and not a Windows device's (is_device_name).
static bool is_example_segment(String name) {
    if (!name.count || string_eq(name, str(".")) || string_eq(name, str(".."))) return false;
    for (s64 i = 0; i < name.count; i++) {
        u8 c = name.data[i];
        if (!is_ascii_letter(c) && !(c >= '0' && c <= '9') && c != '_' && c != '-' && c != '.') return false;
    }
    return !is_device_name(name);
}

// Whether `name` is a .rig file's name, with something before the .rig, of
// is_example_segment's characters.
static bool is_example_rig_name(String name) {
    return name.count > 4 && is_rig_file(name) && is_example_segment(name);
}

// Whether file='s NAME is one an example's directory can hold, on both
// systems: a .rig file's name beside example.rig (is_example_rig_name), but
// example.rig's own, in any case (Windows takes EXAMPLE.RIG as
// example.rig); rig.lock, the example's project's lock (spec 10.1); or
// modules/M/F.rig, a file of a module of its project (spec 2.14), at any
// depth below modules/M, each directory is_example_segment's.
static bool is_example_file_name(String name) {
    if (string_eq(name, str("rig.lock"))) return true;
    if (starts_with(name, "modules/")) {
        s64 segments = 0;
        for (s64 start = 8, i = 8; i <= name.count; i++) {
            if (i < name.count && name.data[i] != '/') continue;
            String segment = string_slice(name, start, i - start);
            bool last = i == name.count;
            if (!(last ? is_example_rig_name(segment) : is_example_segment(segment))) return false;
            segments++;
            start = i + 1;
        }
        return segments >= 2;
    }
    return is_example_rig_name(name) && !same_file_name(name, str("example.rig"));
}

// The next word of an info string, its words separated by spaces and tabs,
// from *at on: false when none is left. *at goes past it. has_file_word and
// read_info both read the words through it, so they split them alike.
static bool next_word(String words, s64 *at, String *word) {
    s64 i = *at;
    while (i < words.count && (words.data[i] == ' ' || words.data[i] == '\t')) i++;
    s64 start = i;
    while (i < words.count && words.data[i] != ' ' && words.data[i] != '\t') i++;
    *at = i;
    *word = string_slice(words, start, i - start);
    return word->count > 0;
}

// Whether one of the words of an info string starts with "file=".
static bool has_file_word(String words) {
    String word = {};
    for (s64 at = 0; next_word(words, &at, &word);) {
        if (starts_with(word, "file=")) return true;
    }
    return false;
}

// The words after `rig` in a fence's info string: the example's kind, a
// program's exit status, and a file='s name. What it doesn't know goes in
// ex->bad. A block with a file= word is a file= block however wrong its
// info string is: taken for an example, it would take the output block
// after it, and the example after it would lose the file= blocks before it
// (add_spec_tests). A wrong one is reported at its own line, and as its file
// isn't written, the example that #loads it fails too.
static void read_info(Arena *a, String words, Example *ex) {
    bool file_block = has_file_word(words);
    if (file_block) ex->kind = EXAMPLE_FILE;
    bool kind_given = false, exit_given = false, file_given = false;
    String word = {};
    for (s64 at = 0; next_word(words, &at, &word);) {
        if (starts_with(word, "file=")) {
            String name = string_slice(word, 5, word.count - 5);
            if (file_given || !is_example_file_name(name)) {
                ex->bad = string_printf(a,
                                        "the info string's '" STR_FMT "' isn't one file= with a .rig file's name "
                                        "(ASCII letters, digits, '_', '-' and '.'; not example.rig, nor a "
                                        "Windows device's, as NUL.rig), modules/M/F.rig or rig.lock",
                                        STR_ARG(word));
                return;
            }
            ex->file_name = name;
            file_given = true;
            continue;
        }
        // A file= block is no example, so it has no kind nor exit status.
        if (file_block) {
            ex->bad = str("a file= block is no example, so it takes no other word");
            return;
        }
        Example_Kind kind = EXAMPLE_PROGRAM;
        if (starts_with(word, "exit=")) {
            if (exit_given || !read_exit_status(word, &ex->exit_code)) {
                ex->bad = string_printf(a, "the info string's '" STR_FMT "' isn't one exit= with a status from 0 to 255",
                                        STR_ARG(word));
                return;
            }
            exit_given = true;
            continue;
        }
        if (string_eq(word, str("runtime-error"))) {
            kind = EXAMPLE_RUNTIME_ERROR;
        } else if (string_eq(word, str("error"))) {
            kind = EXAMPLE_ERROR;
        } else if (string_eq(word, str("fragment"))) {
            kind = EXAMPLE_FRAGMENT;
        } else {
            ex->bad = string_printf(a,
                                    "unknown word '" STR_FMT "' in the info string (runtime-error, error, fragment, "
                                    "exit=N and file=NAME.rig are known)",
                                    STR_ARG(word));
            return;
        }
        if (kind_given) {
            ex->bad = str("the info string names two kinds of example");
            return;
        }
        ex->kind = kind;
        kind_given = true;
    }
    if (exit_given && ex->kind != EXAMPLE_PROGRAM) ex->bad = str("exit=N is for a program that runs to its end");
}

// The examples of `text`, the specification with its "\r\n"s made "\n".
// Fences start at a line's start: ``` and an info string opens a block, and
// ``` alone closes it. A ```text block is the output of the example before
// it when neither a heading nor another ```rig block comes between them.
static void read_examples(Arena *a, String text, Array<Example> *examples) {
    bool in_block = false, in_rig = false, in_text = false;
    s64 waiting = -1;  // the example whose output block may come next
    s64 block_start = 0;
    s64 line_number = 0;
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        String line = string_slice(text, start, end - start);
        s64 next = end < text.count ? end + 1 : end;
        line_number++;
        if (!in_block) {
            if (starts_with(line, "```")) {
                String info = trim(string_slice(line, 3, line.count - 3));
                in_block = true;
                block_start = next;
                in_rig = string_eq(info, str("rig")) || starts_with(info, "rig ") || starts_with(info, "rig\t");
                in_text = string_eq(info, str("text"));
                if (in_rig) {
                    waiting = -1;
                    Example ex = {};
                    ex.line = line_number;
                    read_info(a, string_slice(info, 3, info.count - 3), &ex);
                    array_add(examples, ex);
                }
            } else if (starts_with(line, "#")) {
                waiting = -1;
            }
        } else if (string_eq(trim(line), str("```"))) {
            String body = string_slice(text, block_start, start - block_start);
            if (in_rig) {
                Example *ex = &(*examples)[examples->count - 1];
                ex->source = body;
                // A fragment has no output, and a file= block is no example.
                if (ex->kind != EXAMPLE_FRAGMENT && ex->kind != EXAMPLE_FILE) waiting = examples->count - 1;
            } else if (in_text && waiting >= 0) {
                (*examples)[waiting].has_output = true;
                (*examples)[waiting].output = body;
                waiting = -1;
            }
            in_block = in_rig = in_text = false;
        }
        start = next;
    }
    if (in_block && in_rig) (*examples)[examples->count - 1].bad = str("the block is never closed");
}

// One example, written to SPEC_DIR/LINE/example.rig and built or checked
// there, so its messages name it example.rig on every host, with `files`,
// the file= blocks since the example before it (add_spec_tests), written
// beside it for it to #load. {} when it passes, otherwise why not.
static String spec_example_test(Arena *a, String rig, const Example *ex, Array<const Example *> files) {
    if (ex->bad.count) return ex->bad;
    if ((ex->kind == EXAMPLE_RUNTIME_ERROR || ex->kind == EXAMPLE_ERROR) && !ex->has_output) {
        return str("no ```text block of its messages after it (before the next heading or ```rig block)");
    }

    String dir = string_printf(a, "%s/%lld", SPEC_DIR, (long long)ex->line);
    os_make_directory(dir);
    if (!remove_nested_build(a, dir)) return string_printf(a, "couldn't remove " STR_FMT "/.build", STR_ARG(dir));
    // The .rig files, the modules/ and the rig.lock an earlier run left go:
    // the example at this line may have had other file= blocks then, and it
    // mustn't #load or #import a file the specification doesn't give it,
    // nor be in a project it doesn't.
    String lock = string_printf(a, STR_FMT "/rig.lock", STR_ARG(dir));
    String modules = string_printf(a, STR_FMT "/modules", STR_ARG(dir));
    remove(string_cstr(a, lock));
    os_remove_tree(modules);
    if (os_file_exists(lock) || os_file_exists(modules)) {
        return string_printf(a, "couldn't remove " STR_FMT " or " STR_FMT, STR_ARG(lock), STR_ARG(modules));
    }
    Array<String> leftovers = {};
    os_list_directory(a, dir, &leftovers);
    for (s64 i = 0; i < leftovers.count; i++) {
        if (!is_rig_file(leftovers[i])) continue;
        String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(leftovers[i]));
        remove(string_cstr(a, path));
        if (os_file_exists(path)) {
            array_free(&leftovers);
            return string_printf(a, "couldn't remove " STR_FMT, STR_ARG(path));
        }
    }
    array_free(&leftovers);
    for (s64 i = 0; i < files.count; i++) {
        String name = files[i]->file_name;
        // A module's file's directories first, each in turn: modules/,
        // modules/M, and any below.
        for (s64 k = 0; k < name.count; k++) {
            if (name.data[k] != '/') continue;
            os_make_directory(string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(string_slice(name, 0, k))));
        }
        String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(name));
        if (!os_write_file(path, files[i]->source)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(path));
    }
    String program = string_printf(a, STR_FMT "/example%s", STR_ARG(dir), EXE);
    String object = string_printf(a, STR_FMT "/.build/example%s", STR_ARG(dir), OBJ);
    remove(string_cstr(a, program));
    String file = str("example.rig");
    String source = ex->source;
    // A fragment's declarations, made a whole program by an empty main.
    if (ex->kind == EXAMPLE_FRAGMENT) source = string_printf(a, STR_FMT "\nmain :: () {}\n", STR_ARG(source));
    String path = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(file));
    if (!os_write_file(path, source)) return string_printf(a, "couldn't write " STR_FMT, STR_ARG(path));

    Process_Result r = {};
    String why = {};
    if (ex->kind == EXAMPLE_FRAGMENT) {
        if (!run_check(a, rig, file, false, {}, dir, &r, &why)) return why;
        return check_result(a, "rig check", &r, 0, {});
    }

    Array<String> argv = {};
    array_add(&argv, rig);
    array_add(&argv, str("build"));
    array_add(&argv, file);
    if (ex->kind == EXAMPLE_ERROR) {
        bool started = run(a, argv, dir, &r, &why);
        array_free(&argv);
        if (!started) return why;
        if (r.exit_code != 1) {
            return with_stderr(
                a, string_printf(a, "rig build exited with " STR_FMT ", expected 1", STR_ARG(exit_code_text(a, r.exit_code))),
                r.err);
        }
        // A file of the project's modules is named by its absolute path
        // (spec 2.14), which differs from one checkout to the next: the
        // output block writes the example's directory PROJECT, as the
        // prose does, with '/' after it.
        String project = path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS);
        r.err = replace_all(a, with_module_placeholders(a, r.err, {}, {}, project), "@PROJECT@", str("PROJECT"));
        if (!string_eq(r.err, ex->output)) return first_difference(a, "stderr", ex->output, r.err);
        if (os_file_exists(object)) return string_printf(a, "rig build failed but wrote " STR_FMT, STR_ARG(object));
        if (os_file_exists(program)) return string_printf(a, "rig build failed but wrote " STR_FMT, STR_ARG(program));
        return {};
    }

    why = build_program(a, argv, dir, program);
    if (why.count) return why;
    Array<String> command = {};
    array_add(&command, program);
    bool started = run(a, command, {}, &r, &why);
    array_free(&command);
    if (!started) return why;
    if (ex->kind == EXAMPLE_RUNTIME_ERROR) {
        // What it printed before the error is the prose's to say; the
        // message and the status are the block's.
        if (r.exit_code != 101) {
            return with_stderr(
                a, string_printf(a, "exit code " STR_FMT ", expected 101", STR_ARG(exit_code_text(a, r.exit_code))), r.err);
        }
        if (!string_eq(r.err, ex->output)) return first_difference(a, "stderr", ex->output, r.err);
        return {};
    }
    String expected = ex->has_output ? ex->output : String{};
    if (!string_eq(r.out, expected)) return with_stderr(a, first_difference(a, "stdout", expected, r.out), r.err);
    if (r.exit_code != ex->exit_code) {
        return with_stderr(a,
                           string_printf(a, "exit code " STR_FMT ", expected %d", STR_ARG(exit_code_text(a, r.exit_code)),
                                         ex->exit_code),
                           r.err);
    }
    if (r.err.count) return with_stderr(a, str("the program wrote to stderr"), r.err);
    return {};
}

// An example of the specification, for its job: the example, and the
// file= blocks before it, for it to #load (spec_example_test).
struct Spec_Test {
    const Example *example;
    Array<const Example *> files;
};

// Every example of the specification. The examples are read, and kept in
// runner_arena, before any test runs; a file= block that is wrong is
// reported where it is, as a test that fails.
//
// The examples run in the pool, holding no key: each is written, built or
// checked in its own directory, SPEC_DIR/LINE, where rig writes all it
// writes, and the programs, run from the root, write no file. An example
// fetches nothing: rig build and rig check read the libraries its lock names
// from the runner's cache alone (spec 10.9), which only the projects' fetches
// fill. So one whose file= blocks give it a rig.lock with a file:// URL,
// naming the test archives, needs the projects' last fetch, `fetched`
// (add_project_tests), after which the cache holds every tree it will. (No
// lock the specification gives today has a file:// URL: two name
// github.com's libraries by checksums no tree has, for the errors that say
// so, and one names only the project's own module.)
static void add_spec_tests(Job_List *list, s64 fetched) {
    Arena *a = &runner_arena;
    String text = {};
    if (!os_read_file(a, str(SPEC), &text)) {
        add_failure(list, str(SPEC), "spec", string_printf(a, "can't read it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    // "\r\n" read as "\n" on every host: a checkout with CRLF line endings
    // holds the same examples.
    text = without_carriage_returns(a, text);
    Array<Example> read = {};
    read_examples(a, text, &read);
    Example *examples = arena_new_array<Example>(a, read.count);
    for (s64 i = 0; i < read.count; i++) examples[i] = read[i];
    s64 count = read.count;
    array_free(&read);
    if (!count) add_failure(list, str(SPEC), "spec", str("no ```rig blocks in it"));
    os_make_directory(str(SPEC_DIR));
    // The file= blocks since the last example, for the next one. A file=
    // block is no test of its own: the example that #loads it is. It's
    // reported only when it's wrong: its info string, a name given twice
    // to one example, or no example after it.
    Array<const Example *> files = {};
    for (s64 i = 0; i < count; i++) {
        const Example *ex = &examples[i];
        String where = string_printf(a, "%s:%lld", SPEC, (long long)ex->line);
        if (ex->kind == EXAMPLE_FILE) {
            String why = ex->bad;
            for (s64 k = 0; k < files.count && !why.count; k++) {
                if (same_file_name(files[k]->file_name, ex->file_name)) {
                    why = string_printf(a, "the file= block at line %lld names " STR_FMT " for the same example",
                                        (long long)files[k]->line, STR_ARG(files[k]->file_name));
                }
            }
            if (why.count) {
                add_failure(list, where, "spec", why);
            } else {
                array_add(&files, ex);
            }
            continue;
        }
        // The job's own copy of the file= blocks, in runner_arena, which
        // spec_example_test only reads.
        Spec_Test *t = arena_new<Spec_Test>(a);
        t->example = ex;
        t->files.data = arena_new_array<const Example *>(a, files.count);
        for (s64 k = 0; k < files.count; k++) t->files.data[k] = files[k];
        t->files.count = t->files.capacity = files.count;
        s64 job = add_test(list, where, "spec",
                           [](Job *job, Arena *a) {
                               const Spec_Test *t = (const Spec_Test *)job->data;
                               job_report(job, spec_example_test(a, runner_rig, t->example, t->files));
                           },
                           t);
        job_in_pool(list, job);
        for (s64 k = 0; k < files.count && fetched >= 0; k++) {
            if (same_file_name(files[k]->file_name, str("rig.lock")) &&
                find_from(files[k]->source, 0, str("file://")) >= 0) {
                job_need(list, job, fetched);
            }
        }
        files.count = 0;
    }
    for (s64 k = 0; k < files.count; k++) {
        add_failure(list, string_printf(a, "%s:%lld", SPEC, (long long)files[k]->line), "spec",
                    str("a file= block with no example after it to #load it"));
    }
    array_free(&files);
}

// --- Debugger tests ----------------------------------------------------------
//
// See the header: tests/debug/NAME.rig run under the host's debugger, with what
// it prints held to NAME.gdb.expect, NAME.lldb.expect or NAME.cdb.expect. A
// tests/libraries case with a debugger script runs its programs under the
// debugger the same way, with read_debugger_expectations and
// run_under_debugger (case_debug_test).

#ifdef _WIN32
static const char *DEFAULT_CDB = "C:\\Program Files (x86)\\Windows Kits\\10\\Debuggers\\x64\\cdb.exe";
static const char SEPARATOR = '\\';
#endif

// `path`, absolute, as the host's debugger prints it, in a copy: Windows
// takes either slash, so a '/' becomes the '\' its debuggers print; on
// Linux the path is already right, and a backslash there is a character
// of a name, kept as it is.
static String debugger_path(Arena *a, String path) {
    String shown = string_copy(a, path);
#ifdef _WIN32
    for (s64 i = 0; i < shown.count; i++) {
        if (shown.data[i] == '/') ((u8 *)shown.data)[i] = (u8)SEPARATOR;
    }
#endif
    return shown;
}

// The repository's root, absolute, with the host's separators: what @ROOT@
// stands for. The runner runs there.
static String repository_root(Arena *a) {
    return debugger_path(a, os_current_directory(a));
}

// The first piece of `expected` (one a line, empty lines ignored) that
// `output` doesn't hold as it should; {} when it holds every one as it
// should. A piece wanted must be found after the wanted piece before it; a
// piece forbidden (its line starts with '!', which isn't part of it) must
// be found nowhere, and *forbidden says which kind the piece returned is.
// A piece has no line break, so each is found inside one line.
static String first_unmet(String expected, String output, bool *forbidden) {
    s64 at = 0;
    for (s64 i = 0; i < expected.count;) {
        s64 end = i;
        while (end < expected.count && expected.data[end] != '\n') end++;
        String piece = string_slice(expected, i, end - i);
        if (piece.count && piece.data[piece.count - 1] == '\r') piece.count--;
        i = end + 1;
        if (!piece.count) continue;
        *forbidden = piece.data[0] == '!';
        if (*forbidden) {
            piece = string_slice(piece, 1, piece.count - 1);
            if (piece.count && find_from(output, 0, piece) >= 0) return piece;
            continue;
        }
        s64 found = find_from(output, at, piece);
        if (found < 0) return piece;
        at = found + piece.count;
    }
    return {};
}

// Whether `expected` holds a piece the debugger must print: a line with
// something besides blanks that doesn't start with '!'. Expectations
// without one would pass whatever the debugger did, even nothing at all.
static bool has_a_wanted_piece(String expected) {
    bool line_start = true, forbidden = false;
    for (s64 i = 0; i < expected.count; i++) {
        u8 c = expected.data[i];
        if (c == '\n') {
            line_start = true;
            forbidden = false;
            continue;
        }
        if (line_start && c == '!') forbidden = true;
        line_start = false;
        if (!forbidden && c != ' ' && c != '\t' && c != '\r') return true;
    }
    return false;
}

// The number of the first line of `expected` that is a '!' with nothing
// after it but blanks (a '\r' among them), counting from 1; 0 when there's
// none. Such a line forbids nothing, or a blank, which is a mistake either
// way: the test would pass without checking what the line meant to.
static s64 empty_forbidden_line(String expected) {
    s64 line = 1;
    for (s64 i = 0; i < expected.count; line++) {
        s64 end = i;
        while (end < expected.count && expected.data[end] != '\n') end++;
        if (expected.data[i] == '!') {
            s64 j = i + 1;
            while (j < end && (expected.data[j] == ' ' || expected.data[j] == '\t' || expected.data[j] == '\r')) j++;
            if (j == end) return line;
        }
        i = end + 1;
    }
    return 0;
}

// The host's debugger's command line, running `program` with the commands
// of `script`. On Windows both are absolute, with '\' (cdb needs the
// program's absolute path), and cdb looks for the program's PDB in the
// program's directory alone (-y), never on Microsoft's symbol server; a
// DLL's PDB it finds by the path the DLL records. On Linux gdb takes them
// as they're given, and so does macOS's lldb, which `xcrun` finds in the
// selected Command Line Tools or Xcode.
static Array<String> debugger_command(Arena *a, String script, String program) {
    Array<String> argv = {};
#ifdef _WIN32
    s64 slash = program.count;
    while (slash > 0 && program.data[slash - 1] != '\\') slash--;
    const char *cdb = getenv("RIG_CDB");
    array_add(&argv, str(cdb && *cdb ? cdb : DEFAULT_CDB));
    array_add(&argv, str("-lines"));
    array_add(&argv, str("-y"));
    array_add(&argv, string_slice(program, 0, slash ? slash - 1 : 0));
    array_add(&argv, str("-c"));
    array_add(&argv, string_printf(a, "$<" STR_FMT, STR_ARG(script)));
    array_add(&argv, program);
#elif defined(__APPLE__)
    (void)a;
    array_add(&argv, str("/usr/bin/xcrun"));
    array_add(&argv, str("lldb"));
    array_add(&argv, str("--batch"));
    array_add(&argv, str("--no-lldbinit"));
    array_add(&argv, str("-O"));
    array_add(&argv, str("settings set interpreter.stop-command-source-on-error false"));
    array_add(&argv, str("-s"));
    array_add(&argv, script);
    array_add(&argv, program);
#else
    (void)a;
    array_add(&argv, str("gdb"));
    array_add(&argv, str("-batch"));
    array_add(&argv, str("-nx"));
    array_add(&argv, str("-x"));
    array_add(&argv, script);
    array_add(&argv, program);
#endif
    return argv;
}

// Why the host's debugger can't be used, before it's run; {} when nothing
// says so. On macOS, asked once for the whole run: no lldb in the selected
// tools, or the system's developer mode off, when lldb asks for a password at
// the screen before it starts a program, and waits.
static String debugger_unavailable() {
#ifdef __APPLE__
    static Arena kept = arena_make();
    static String reason = []() -> String {
        Array<String> argv = {};
        array_add(&argv, str("/usr/bin/xcrun"));
        array_add(&argv, str("--find"));
        array_add(&argv, str("lldb"));
        Process_Result r = {};
        bool found = os_run(&kept, argv, &r) && r.exit_code == 0;
        array_free(&argv);
        if (!found) return str("no lldb");
        argv = {};
        array_add(&argv, str("/usr/sbin/DevToolsSecurity"));
        array_add(&argv, str("-status"));
        r = {};
        bool off = os_run(&kept, argv, &r) && find_from(r.out, 0, str("disabled")) >= 0;
        array_free(&argv);
        return off ? str("macOS's developer mode is off (sudo DevToolsSecurity -enable)") : String{};
    }();
    return reason;
#else
    return {};
#endif
}

// Whether what the debugger printed says macOS wouldn't let it start the
// program, though the developer mode is on (debugger_unavailable): seen once
// in some hundreds of runs, on a busy Mac, and not again when asked again, so
// it's asked once more.
static bool debugger_was_refused(String output) {
    return HOST_IS_MACOS && find_from(output, 0, str("cannot get permission to debug processes")) >= 0;
}

// Whether RIG_DEBUGGER_TESTS says a missing debugger fails the tests.
static bool debugger_required() {
    const char *value = getenv("RIG_DEBUGGER_TESTS");
    return value && strcmp(value, "required") == 0;
}

// The debugger expectations in the file `path`, a script's SCRIPT.expect
// or a library case's build's own, in *expected, with @ROOT@ put in place,
// and @CACHE@, the runner's cache (runner_cache), where a locked library's
// files are, named by their absolute paths (a project program's).
// {} when they're there and expect something, otherwise what's wrong with
// them.
static String read_debugger_expectations(Arena *a, String path, String *expected) {
    if (!os_read_file(a, path, expected)) return string_printf(a, "no " STR_FMT, STR_ARG(path));
    if (!has_a_wanted_piece(*expected)) {
        return string_printf(a, STR_FMT " expects nothing: a debugger test needs a piece of text to find",
                             STR_ARG(path));
    }
    if (s64 line = empty_forbidden_line(*expected)) {
        return string_printf(a, STR_FMT ":%lld is a '!' with nothing after it: say what the debugger mustn't print",
                             STR_ARG(path), (long long)line);
    }
    *expected = replace_all(a, *expected, "@ROOT@", repository_root(a));
    *expected = replace_all(a, *expected, "@CACHE@", debugger_path(a, runner_cache));
    return {};
}

// `program`, already built, run under the host's debugger with the
// commands of `script` (debugger_command, which says how each is given),
// what the debugger prints, its stdout and stderr in one stream, held to
// `expected` (read_debugger_expectations), then on its own, from the
// output's start again, to `also`, a library case's build's own
// expectations (or none). {} when it holds, otherwise why not; with
// *skipped set when the debugger can't be started and isn't required.
static String run_under_debugger(Arena *a, String script, String program, String expected, String also,
                                 bool *skipped) {
    *skipped = false;
    String unavailable = debugger_unavailable();
    if (unavailable.count) {
        *skipped = !debugger_required();
        if (*skipped) return unavailable;
        return string_printf(a, STR_FMT " (RIG_DEBUGGER_TESTS is required)", STR_ARG(unavailable));
    }
    Array<String> argv = debugger_command(a, script, program);
    Process_Result ran = {};
    bool started = os_run_merged(a, argv, {}, TIMEOUT, &ran);
    if (started && debugger_was_refused(ran.out)) started = os_run_merged(a, argv, {}, TIMEOUT, &ran);
    String debugger = argv[0];
    array_free(&argv);
    if (!started) {
        String reason = string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(debugger), STR_ARG(os_error_message(a)));
        if (debugger_required()) return string_printf(a, STR_FMT " (RIG_DEBUGGER_TESTS is required)", STR_ARG(reason));
        *skipped = true;
        return string_printf(a, "no %s", DEBUGGER);
    }
    String output = normalise_newlines(a, ran.out);
    if (ran.timed_out) {
        return string_printf(a, STR_FMT " took longer than %d seconds; its output:\n" STR_FMT, STR_ARG(debugger), TIMEOUT,
                             STR_ARG(output));
    }
    String sets[] = {expected, also};
    for (String set : sets) {
        bool forbidden = false;
        String unmet = first_unmet(set, output, &forbidden);
        if (unmet.count && forbidden) {
            return string_printf(a, "%s printed \"" STR_FMT "\", which it mustn't; its output:\n" STR_FMT, DEBUGGER,
                                 STR_ARG(unmet), STR_ARG(output));
        }
        if (unmet.count) {
            return string_printf(a,
                                 "%s didn't print \"" STR_FMT "\" (after the expectations before it); its output:\n" STR_FMT,
                                 DEBUGGER, STR_ARG(unmet), STR_ARG(output));
        }
    }
    return {};
}

// tests/debug/NAME.rig built and run under the host's debugger. {} when it
// passes, otherwise why not; with *skipped set when the debugger can't be
// started and isn't required.
static String debug_test(Arena *a, String rig, String name, bool *skipped) {
    *skipped = false;
    String script = string_printf(a, "tests/debug/" STR_FMT ".%s", STR_ARG(name), DEBUGGER);
    if (!os_file_exists(script)) {
        return string_printf(a, "no " STR_FMT ": a debugger test needs a script for each host's debugger", STR_ARG(script));
    }
    String expected = {};
    String why = read_debugger_expectations(a, string_printf(a, STR_FMT ".expect", STR_ARG(script)), &expected);
    if (why.count) return why;

    String program = string_printf(a, ".build/tests/" STR_FMT "%s", STR_ARG(name), EXE);
    why = build_program(a, build_command(a, rig, "tests/debug", name, program), {}, program);
    if (why.count) return why;
    // The debugger is given both by their absolute paths, as
    // case_debug_test gives them.
    String here = os_current_directory(a);
    return run_under_debugger(a, path_absolute(a, here, script, HOST_IS_WINDOWS),
                              path_absolute(a, here, program, HOST_IS_WINDOWS), expected, {}, skipped);
}

// Every program of tests/debug, in the pool, each holding object:NAME: rig
// builds tests/debug/NAME.rig from the root, writing .build/NAME.obj there,
// into .build/tests/NAME[.exe], where tests/run's program of that name
// goes too (defer, enums, switch). Each debugger runs a program of its own.
static void add_debug_tests(Job_List *list) {
    Arena *a = &runner_arena;
    Array<String> names = {};
    if (!os_list_directory(a, str("tests/debug"), &names)) {
        add_failure(list, str("tests/debug"), "tests/debug",
                    string_printf(a, "can't list it: " STR_FMT, STR_ARG(os_error_message(a))));
        return;
    }
    for (s64 i = 0; i < names.count; i++) {
        if (!ends_with(names[i], ".rig")) continue;
        String name = string_slice(names[i], 0, names[i].count - 4);
        s64 job = add_test(list, string_printf(a, "tests/debug/" STR_FMT, STR_ARG(name)), "tests/debug",
                           [](Job *job, Arena *a) {
                               String name = *(const String *)job->data;
                               bool skip = false;
                               String why = debug_test(a, runner_rig, name, &skip);
                               if (skip) {
                                   job_skip(job,
                                            string_printf(a, "debug " STR_FMT ": " STR_FMT, STR_ARG(name), STR_ARG(why)));
                               } else {
                                   job_report(job, why);
                               }
                           },
                           kept_string(name));
        job_in_pool(list, job);
        job_hold(list, job, string_printf(a, "object:" STR_FMT, STR_ARG(name)));
    }
    array_free(&names);
}

// run_jobs' hook before each alone job, with nothing else running: on
// Windows the runner's error mode (main's) put back for the job's
// programs, as a Windows call can save and restore the process's mode, and
// two threads in such calls at once can leave another mode behind, under
// which a crashing program goes through Windows Error Reporting, taking
// seconds. A program os_run_* starts with a time limit has its error
// reporting turned off by its job object whatever the mode; a process an
// alone test starts itself has only the mode.
static void before_alone_job(void *context) {
    (void)context;
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
}

int main(int argc, char **argv) {
#ifdef _WIN32
    // A program that crashes, or can't find a DLL, fails with its exit code
    // instead of opening a dialog box and waiting for someone to click it.
    // Every program the runner starts inherits this.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
    // Four variables every program the runner starts inherits, compiled and
    // interpreted, so tests/run/basic_environment can read one whose value
    // it knows, one set to "", one whose value is outside ASCII and one
    // whose name is. Each program starts with the runner's own environment,
    // and its job's changes (variable_set): on Windows CreateProcessW is
    // given no environment of its own, or one made from the process's, so
    // it gets the process's, which _putenv_s changes as well as the C
    // runtime's copy; on Linux posix_spawnp is given environ, or an envp
    // made from it, which setenv changes. _putenv_s with "" deletes a
    // variable instead of setting it to "", so on Windows the empty one is
    // set in the process's environment directly, where Basic's
    // GetEnvironmentVariableW finds it, set to "".
    // _putenv_s takes a name and a value in the ANSI code page, which may
    // not hold 日本 (code page 1252 doesn't), so the two outside ASCII are
    // set there directly too, in UTF-16; on Linux they are UTF-8 bytes, as
    // setenv takes them.
#ifdef _WIN32
    _putenv_s("RIG_BASIC_TEST", "set by bin/run-tests");
    SetEnvironmentVariableW(L"RIG_BASIC_TEST_EMPTY", L"");
    SetEnvironmentVariableW(L"RIG_BASIC_TEST_UTF8", L"\u65E5\u672C caf\u00E9");  // 日本 café
    SetEnvironmentVariableW(L"RIG_BASIC_TEST_\u65E5\u672C", L"x");               // RIG_BASIC_TEST_日本
#else
    setenv("RIG_BASIC_TEST", "set by bin/run-tests", 1);
    setenv("RIG_BASIC_TEST_EMPTY", "", 1);
    setenv("RIG_BASIC_TEST_UTF8", "\xE6\x97\xA5\xE6\x9C\xAC caf\xC3\xA9", 1);  // 日本 café
    setenv("RIG_BASIC_TEST_\xE6\x97\xA5\xE6\x9C\xAC", "x", 1);                 // RIG_BASIC_TEST_日本
    // Older glibc (2.35, say) writes a fatal error such as "*** stack
    // smashing detected ***" to /dev/tty when it can open one, so it reaches
    // the program's stderr, where c_stack_cookie_test looks for it, only
    // with LIBC_FATAL_STDERR_ set.
    setenv("LIBC_FATAL_STDERR_", "1", 1);
#endif
#ifndef _WIN32
    // SIGPIPE ignored for the whole process, before any thread starts, so a
    // write of the runner's own to a pipe whose reader has gone fails with
    // EPIPE rather than ending it (lsp_editor_gone_test's). Every program
    // it starts gets SIGPIPE's default back: os_run_*'s, and the two the
    // runner starts itself (lsp_editor_gone_test, rig_test_stopped_test).
    signal(SIGPIPE, SIG_IGN);
#endif
    runner_arena = arena_make();
    Arena *a = &runner_arena;
    runner_lock = lsp_lock_make();
    if (!pending_load(a, "bin/run-tests", &runner_pending)) {
        lsp_lock_free(runner_lock);
        arena_free(&runner_arena);
        return 2;
    }
    // -j N or --jobs N, how many tests may run at once, as many as the
    // machine has processors by default; --only TEXT, as many as wanted,
    // the tests to run by their names (job_list_only, below); and the rig
    // to test, the one argument that isn't an option, bin/rig by default.
    // An empty word is skipped, as it always was, so a script's
    // `bin/run-tests "$RIG"` with RIG unset tests the default. A second
    // such word is refused, and so is a rig that isn't a file (a directory
    // isn't), both before anything runs: either is likelier a test's name
    // or directory typed without --only than a rig, and run as one every
    // test would fail.
    Array<String> args = os_arguments(a, argc, argv);
    s32 workers = lsp_processor_count();
    Array<String> only = {};
    String rig = {};
    bool rig_given = false;
    for (s64 i = 1; i < args.count;) {
        String why = {};
        if (jobs_option(a, args, &i, &workers, &why) || only_option(args, &i, &only, &why)) {
            if (why.count) {
                fprintf(stderr, "bin/run-tests: " STR_FMT "\n", STR_ARG(why));
                return 2;
            }
            continue;
        }
        if (args[i].count && args[i].data[0] == '-') {
            fprintf(stderr, "bin/run-tests: unknown option '" STR_FMT "'\n", STR_ARG(args[i]));
            return 2;
        }
        if (!args[i].count) {
            i++;
            continue;
        }
        if (rig_given) {
            fprintf(stderr, "bin/run-tests: one rig only, not '" STR_FMT "' and '" STR_FMT "'\n", STR_ARG(rig),
                    STR_ARG(args[i]));
            return 2;
        }
        rig = args[i];
        rig_given = true;
        i++;
    }
    array_free(&args);
    // A file, a link to one passing; on Windows RIG.exe too: CreateProcessW
    // adds .exe to a bare name it searches for, so bin/run-tests rig, say,
    // may start rig.exe. A guard against a test's name given as the rig,
    // not a test of whether it starts: the default isn't checked, and fails
    // as it always has.
    if (rig_given && !os_is_file(rig) &&
        !(HOST_IS_WINDOWS && os_is_file(string_printf(a, STR_FMT ".exe", STR_ARG(rig))))) {
        fprintf(stderr, "bin/run-tests: no rig at '" STR_FMT "' (to choose tests: --only " STR_FMT ")\n",
                STR_ARG(rig), STR_ARG(rig));
        return 2;
    }
    if (!rig_given) rig = string_printf(a, "bin/rig%s", EXE);
    runner_rig = rig;
    String unit_tests = string_printf(a, "bin/unit-tests%s", EXE);
    runner_unit_tests = unit_tests;
    module_places_of(a, rig, &rig_modules, &rig_bin_modules);
    module_places_of(a, unit_tests, &unit_tests_modules, &unit_tests_bin_modules);
    RUN_PROGRAMS = program_dir(a, str("tests/run"), str(".build/tests"), str("tests/run"));
    ERROR_PROGRAMS = program_dir(a, str("tests/errors"), str(".build/tests"), str("tests/errors"));
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    // The cache of libraries' trees (src/cache.h), emptied, and RIG_CACHE
    // set to it, absolute, for every program the runner starts: rig's
    // builds, checks and fetches, and the interpreted runs, none of which
    // may read or fill the user's own. On Windows it's set in UTF-16, as the
    // variables above outside ASCII are, so a checkout under a path
    // _putenv_s's code page can't hold still works.
    os_remove_tree(str(".build/tests/cache"));
    os_make_directory(str(".build/tests/cache"));
    runner_cache = path_absolute(a, os_current_directory(a), str(".build/tests/cache"), HOST_IS_WINDOWS);
    set_rig_cache(a, runner_cache);
    ARCHIVES = path_absolute(a, os_current_directory(a), str(".build/tests/archives"), HOST_IS_WINDOWS);
    ARCHIVES_URL = url_path(a, ARCHIVES);

    // Every test, in the order they're reported. A job's run is a lambda
    // with no captures: what it needs is in runner_rig, runner_unit_tests
    // and its own data and number.
    Job_List list = {};
    // The test archives, before any test: the projects' fetches
    // (tests/projects/locked's) fetch from them, and so do the lock cases,
    // which need this job. A spec example whose lock named them would need
    // the projects' last fetch instead, as it reads only the cache the
    // fetches fill (add_spec_tests).
    s64 archives = add_test(&list, "tests/archives, packed into .build/tests/archives", "archives",
                            [](Job *job, Arena *a) { job_report(job, pack_test_archives(a)); });
    add_directory(&list, rig, "", &RUN_PROGRAMS, run_test, "tests/run", DIRECTORY_PROGRAMS);
    add_directory(&list, unit_tests, "interpreted ", &RUN_PROGRAMS, interpreted_test, "interpreted",
                  DIRECTORY_PROGRAMS);
    add_directory(&list, unit_tests, "names ", &RUN_PROGRAMS, names_run_test, "names", DIRECTORY_POOL);
    add_directory(&list, unit_tests, "names ", &ERROR_PROGRAMS, names_error_test, "names", DIRECTORY_POOL);
    add_names_dump_tests(&list);
    for (const Names_Line_Case &c : NAMES_LINE_CASES) {
        add_test(&list, string_printf(a, "names: %s", c.what), "names", [](Job *job, Arena *a) {
            job_report(job, names_line_test(a, runner_unit_tests, (const Names_Line_Case *)job->data));
        }, &c);
    }
    add_test(&list, "rig build links an object and two static libraries, in the order given", "one-off",
             [](Job *job, Arena *a) { job_report(job, link_order_test(a, runner_rig, false)); });
    add_test(&list, "rig build links two static libraries in the other order", "one-off",
             [](Job *job, Arena *a) { job_report(job, link_order_test(a, runner_rig, true)); });
    add_test(&list, "a #run can't call a function of a --link file", "one-off",
             [](Job *job, Arena *a) { job_report(job, link_not_at_compile_time_test(a, runner_rig)); });
    add_test(&list, "rig test links a --link file into the test program", "one-off",
             [](Job *job, Arena *a) { job_report(job, link_for_rig_test_test(a, runner_rig)); });
#ifdef _WIN32
    add_test(&list, "a C object built with the Windows SDK's headers shares printf and its options with the program",
             "one-off", [](Job *job, Arena *a) { job_report(job, sdk_stdio_test(a, runner_rig, false)); });
    add_test(&list, "a static library holding that object shares them too", "one-off",
             [](Job *job, Arena *a) { job_report(job, sdk_stdio_test(a, runner_rig, true)); });
    add_test(&list, "a C object built with clang-cl's defaults (/GS) links, and cl.exe's /GS frames pass their checks",
             "one-off", [](Job *job, Arena *a) { job_report(job, gs_run_test(a, runner_rig, "ok", GS_OK, 0)); });
    add_test(&list, "each run of a program has its own stack cookie", "one-off",
             [](Job *job, Arena *a) { job_report(job, gs_cookie_test(a, runner_rig)); });
    add_test(&list, "the start-up sets a stack cookie that is still the default before main", "one-off",
             [](Job *job, Arena *a) { job_report(job, gs_init_test(a, runner_rig)); });
    add_test(&list, "C with a stack cookie and check of its own links beside the runtime's", "one-off",
             [](Job *job, Arena *a) { job_report(job, gs_own_parts_test(a, runner_rig, false)); });
    add_test(&list, "C with a load configuration of its own links beside the runtime's cookie", "one-off",
             [](Job *job, Arena *a) { job_report(job, gs_own_parts_test(a, runner_rig, true)); });
    add_test(&list, "a program has a load configuration, and no TLS directory without thread-locals", "one-off",
             [](Job *job, Arena *a) { job_report(job, plain_directories_test(a, runner_rig)); });
    static const char *const smashes[] = {"smash_c",          "smash_frame",         "smash_framed",
                                          "smash_aligned",    "smash_aligned_below", "smash_try",
                                          "smash_try_inside", "smash_try_second",    "smash_finally",
                                          "range"};
    for (const char *scenario : smashes) {
        add_test(&list, string_printf(a, "a smashed stack cookie ends the program at once: %s", scenario), "one-off",
                 [](Job *job, Arena *a) {
                     const char *scenario = (const char *)job->data;
                     bool range = strcmp(scenario, "range") == 0;
                     job_report(job, gs_run_test(a, runner_rig, scenario, "before\n", (s32)0xC0000409, range ? 8 : 2));
                 },
                 scenario);
    }
    add_test(&list, "a C object's TLS callbacks run for the process and for each thread", "one-off",
             [](Job *job, Arena *a) { job_report(job, tls_callbacks_test(a, runner_rig)); });
#endif
    add_test(&list, "a #run whose library's stack cookie check fails ends the compiler", "one-off",
             [](Job *job, Arena *a) { job_report(job, c_stack_cookie_test(a, runner_unit_tests)); });
    add_test(&list, "interpret mode finds the C library's functions first, then each --c-library's in order", "one-off",
             [](Job *job, Arena *a) { job_report(job, c_libraries_test(a, runner_unit_tests, false)); });
    add_test(&list, "interpret mode searches two --c-library libraries in the other order", "one-off",
             [](Job *job, Arena *a) { job_report(job, c_libraries_test(a, runner_unit_tests, true)); });
    add_test(&list, "interpret mode dies of a C stack overflow, its output kept on Windows", "one-off",
             [](Job *job, Arena *a) { job_report(job, c_stack_overflow_test(a, runner_unit_tests)); });
    add_test(&list, "rig check prints the diagnostics found so far when a library's #run ends it with exit", "one-off",
             [](Job *job, Arena *a) { job_report(job, library_exit_test(a, runner_rig, false, false)); });
    add_test(&list, "interpret mode prints them too when a library's #run ends it with exit", "one-off",
             [](Job *job, Arena *a) { job_report(job, library_exit_test(a, runner_unit_tests, true, false)); });
    add_test(&list, "rig check prints them when a library's comparison, called by qsort, ends it with exit", "one-off",
             [](Job *job, Arena *a) { job_report(job, library_exit_test(a, runner_rig, false, true)); });
    add_test(&list, "interpret mode prints them when a library's comparison, called by qsort, ends it with exit",
             "one-off",
             [](Job *job, Arena *a) { job_report(job, library_exit_test(a, runner_unit_tests, true, true)); });
    add_test(&list, "rig build without -o, from another directory", "one-off",
             [](Job *job, Arena *a) { job_report(job, default_output_test(a, runner_rig)); });
    add_test(&list, "a runtime error after the program's output, both in one pipe", "one-off",
             [](Job *job, Arena *a) { job_report(job, merged_output_test(a, runner_rig)); });
    add_test(&list, "print_error's lines in order with the program's output, both in one pipe", "one-off",
             [](Job *job, Arena *a) { job_report(job, print_error_order_test(a, runner_rig, runner_unit_tests)); });
    add_test(&list, "a command run by run_command reads the program's standard input", "one-off",
             [](Job *job, Arena *a) { job_report(job, command_input_test(a, runner_rig, runner_unit_tests)); });
#ifdef _WIN32
    add_test(&list, "run_command_with_output's shell: %COMSPEC%, or cmd.exe when it is unset or empty", "one-off",
             [](Job *job, Arena *a) { job_report(job, comspec_test(a, runner_rig)); });
#endif
#ifndef _WIN32
    add_test(&list, "run_command_with_output's whole output when a signal stops its read", "one-off",
             [](Job *job, Arena *a) { job_report(job, interrupted_read_test(a, runner_rig, runner_unit_tests)); });
#endif
    add_directory(&list, rig, "", &ERROR_PROGRAMS, error_test, "tests/errors", DIRECTORY_PROGRAMS);
    add_build_directory_tests(&list);
    add_rig_test_cases(&list);
    add_test(&list, "rig test, stopped, stops its test program", "one-off",
             [](Job *job, Arena *a) { job_report(job, rig_test_stopped_test(a, runner_rig)); });
#ifdef _WIN32
    add_test(&list, "rig test leaves Ctrl+Break to its test program", "one-off",
             [](Job *job, Arena *a) { job_report(job, rig_test_break_test(a, runner_rig)); });
#endif
    add_test(&list, "rig test modules/Testing runs Testing's own tests", "one-off",
             [](Job *job, Arena *a) { job_report(job, testing_own_tests_test(a, runner_rig)); });
    add_module_tests(&list, "tests/network", true);
    add_module_tests(&list, "tests/encoding", false);
    add_module_tests(&list, "tests/dynamic", false);
    add_module_tests(&list, "tests/threads", false);
    s64 fetched = add_project_tests(&list, archives);
    add_library_case_tests(&list);
    add_bindings_case_tests(&list);
    add_test(&list, "rig bindings says an output it can't write, and leaves what was there", "one-off",
             [](Job *job, Arena *a) { job_report(job, bindings_write_failure_test(a, runner_rig)); });
#ifdef __APPLE__
    add_test(&list, "rig bindings reads the macOS SDK's headers", "one-off",
             [](Job *job, Arena *a) { job_report(job, bindings_macos_sdk_test(a, runner_rig)); });
#endif
    add_raylib_tests(&list);
    add_lock_tests(&list, archives);
    add_test(&list, "tests/build/optimised_c's programs are tests/run's, unchanged", "one-off",
             [](Job *job, Arena *a) { job_report(job, optimised_copies_test(a)); });
    add_test(&list, "rig build sub/build.rig from its parent", "one-off",
             [](Job *job, Arena *a) { job_report(job, build_program_elsewhere_test(a, runner_rig)); });
    add_test(&list, "a workspace's optimize option reaches LLVM: its object is smaller", "one-off",
             [](Job *job, Arena *a) { job_report(job, optimised_object_test(a, runner_rig)); });
    add_test(&list, "a workspace's errors before the next workspace's #run output, both in one pipe", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, workspace_output_order_test(a, runner_rig, str("workspace_errors"), true));
             });
    add_test(&list, "the build program's #run output before a workspace's unreadable file, both in one pipe", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, workspace_output_order_test(a, runner_rig, str("workspace_unreadable"), false));
             });
    add_test(&list,
             "a workspace whose bounds checks are on by default is bounds-checked, optimised or not, and an "
             "optimised unchecked one's assert still fails",
             "one-off", [](Job *job, Arena *a) { job_report(job, checked_workspace_test(a, runner_rig)); });
    add_test(&list, "rig build's report: every phase, hello.rig's and Preload's lines", "one-off",
             [](Job *job, Arena *a) { job_report(job, hello_report_test(a, runner_rig)); });
    add_test(&list, "rig build's report: a slow constant's #run counted once, in #run", "one-off",
             [](Job *job, Arena *a) { job_report(job, slow_run_report_test(a, runner_rig)); });
    add_test(&list, "rig build's report: checking and lowering a program with Basic take time", "one-off",
             [](Job *job, Arena *a) { job_report(job, basic_report_test(a, runner_rig)); });
    add_test(&list, "a build program's report: its own phases, each workspace's, then all", "one-off",
             [](Job *job, Arena *a) { job_report(job, build_program_report_test(a, runner_rig)); });
    add_test(&list, "an optimised workspace's report has its optimising line", "one-off",
             [](Job *job, Arena *a) { job_report(job, optimised_report_test(a, runner_rig)); });
    add_test(&list, "a build program with a failed workspace prints no report", "one-off",
             [](Job *job, Arena *a) { job_report(job, failed_workspace_report_test(a, runner_rig)); });
    add_test(&list, "a build a #run ends with exit() prints no report", "one-off",
             [](Job *job, Arena *a) { job_report(job, exit_report_test(a, runner_rig)); });
    add_test(&list, "interpreted: a #compiler call refused when lowering, nothing run", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, interpreted_error_test(a, runner_unit_tests, "compiler_called_at_run_time"));
             });
    add_test(&list, "interpreted: a constant's #run calling the Compiler module, refused as rig build refuses it",
             "one-off", [](Job *job, Arena *a) {
                 job_report(job, interpreted_error_test(a, runner_unit_tests, "main_creates_workspace_in_a_constant"));
             });
    add_test(&list, "interpreted: a build program with errors, said, not refused", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, interpreted_error_test(a, runner_unit_tests, "build_type_error"));
             });
    add_test(&list, "interpret mode refuses a build program", "one-off",
             [](Job *job, Arena *a) { job_report(job, interpreted_build_program_test(a, runner_unit_tests)); });
    add_test(&list, "rig build refuses -o with a build program", "one-off", [](Job *job, Arena *a) {
        job_report(job, build_program_options_test(a, runner_rig, false, true, false));
    });
    add_test(&list, "rig build refuses --no-bounds-checks with a build program", "one-off", [](Job *job, Arena *a) {
        job_report(job, build_program_options_test(a, runner_rig, false, false, true));
    });
    add_test(&list, "rig build refuses -o and --no-bounds-checks with a build program, saying -o's alone", "one-off",
             [](Job *job, Arena *a) { job_report(job, build_program_options_test(a, runner_rig, false, true, true)); });
    add_test(&list, "rig build refuses --optimize with a build program", "one-off", [](Job *job, Arena *a) {
        job_report(job, build_program_options_test(a, runner_rig, false, false, false, false, false, true));
    });
    add_test(&list, "rig build refuses --optimize and --link with a build program, saying --optimize's alone",
             "one-off", [](Job *job, Arena *a) {
                 job_report(job, build_program_options_test(a, runner_rig, false, false, false, true, false, true));
             });
    add_test(&list, "rig build --optimize optimises a file's program", "one-off",
             [](Job *job, Arena *a) { job_report(job, optimize_flag_test(a, runner_rig)); });
    add_test(&list, "--optimize with --no-bounds-checks", "one-off",
             [](Job *job, Arena *a) { job_report(job, optimize_unchecked_test(a, runner_rig)); });
    add_test(&list, "rig build --optimize keeps the bounds checks", "one-off",
             [](Job *job, Arena *a) { job_report(job, optimize_checked_test(a, runner_rig)); });
    add_test(&list, "rig test --optimize optimises the test program: its object is smaller", "one-off",
             [](Job *job, Arena *a) { job_report(job, test_optimize_object_test(a, runner_rig)); });
    add_test(&list, "rig build refuses --link with a build program", "one-off", [](Job *job, Arena *a) {
        job_report(job, build_program_options_test(a, runner_rig, false, false, false, true));
    });
    add_test(&list,
             "rig build refuses --no-bounds-checks and --link with a build program, saying --no-bounds-checks' alone",
             "one-off", [](Job *job, Arena *a) {
                 job_report(job, build_program_options_test(a, runner_rig, false, false, true, true));
             });
    add_test(&list, "rig build refuses --dynamic with a build program", "one-off", [](Job *job, Arena *a) {
        job_report(job, build_program_options_test(a, runner_rig, false, false, false, false, true));
    });
    add_test(&list, "rig build refuses --link and --dynamic with a build program, saying --link's alone", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, build_program_options_test(a, runner_rig, false, false, false, true, true));
             });
    add_test(&list, "rig build of a build program with errors, given --link: the errors, not the refusal", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, build_program_options_test(a, runner_rig, true, false, false, true));
             });
    add_test(&list, "rig build of a build program with errors, given --dynamic: the errors, not the refusal", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, build_program_options_test(a, runner_rig, true, false, false, false, true));
             });
    add_test(&list, "rig build of a build program with errors, given -o: the errors, not the refusal", "one-off",
             [](Job *job, Arena *a) { job_report(job, build_program_options_test(a, runner_rig, true, true, false)); });
    add_test(&list, "rig build of a build program with errors, given --no-bounds-checks: the errors, not the refusal",
             "one-off",
             [](Job *job, Arena *a) { job_report(job, build_program_options_test(a, runner_rig, true, false, true)); });
    add_test(&list, "a failed top-level #run's error after the runs' output, both in one pipe", "one-off",
             [](Job *job, Arena *a) { job_report(job, run_output_order_test(a, runner_rig, false)); });
    add_test(&list, "a top-level #run's exit() after a failed one, the errors after the runs' output, in one pipe",
             "one-off", [](Job *job, Arena *a) { job_report(job, run_output_order_test(a, runner_rig, true)); });
    add_test(&list, "rig check prints what a constant's #run prints, before the diagnostics, in one pipe", "one-off",
             [](Job *job, Arena *a) { job_report(job, check_run_output_test(a, runner_rig, false)); });
    add_test(&list, "rig check prints what a #modify block prints, before the diagnostics, in one pipe", "one-off",
             [](Job *job, Arena *a) { job_report(job, check_run_output_test(a, runner_rig, true)); });
    add_test(&list, "rig build where .build is a file", "one-off",
             [](Job *job, Arena *a) { job_report(job, unwritable_test(a, runner_rig, false)); });
    add_test(&list, "rig build where the object file's name is a directory", "one-off",
             [](Job *job, Arena *a) { job_report(job, unwritable_test(a, runner_rig, true)); });
    add_test(&list, "a workspace's #run output before its .build that can't be made, both in one pipe", "one-off",
             [](Job *job, Arena *a) { job_report(job, workspace_unwritable_test(a, runner_rig)); });
    add_test(&list, "rig build: a module's missing #library named in the host's separators", "one-off",
             [](Job *job, Arena *a) { job_report(job, library_separators_test(a, runner_rig, false)); });
    add_test(&list, "rig build --dynamic foo: a module's missing #library named in the host's separators", "one-off",
             [](Job *job, Arena *a) { job_report(job, library_separators_test(a, runner_rig, true)); });
    add_test(&list, "#caller_location's file in a file loaded from src/main.rig: '/' throughout", "one-off",
             [](Job *job, Arena *a) { job_report(job, caller_location_separators_test(a, runner_rig, false)); });
    add_test(&list, "a workspace's object of sub/build.rig named with '/' throughout", "one-off",
             [](Job *job, Arena *a) { job_report(job, workspace_separators_test(a, runner_rig, false)); });
    if (HOST_IS_WINDOWS) {
        add_test(&list, "#caller_location's file in a file loaded from src\\main.rig: '\\' throughout", "one-off",
                 [](Job *job, Arena *a) { job_report(job, caller_location_separators_test(a, runner_rig, true)); });
        add_test(&list, "a workspace's object of sub\\build.rig named with '\\' throughout", "one-off",
                 [](Job *job, Arena *a) { job_report(job, workspace_separators_test(a, runner_rig, true)); });
    }
    add_test(&list, "rig build -o into directories that aren't there makes them", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_directory_made_test(a, runner_rig, false)); });
    add_test(&list, "a workspace's output_name in directories that aren't there makes them", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_directory_made_test(a, runner_rig, true)); });
    if (HOST_IS_MACOS) {
        add_test(&list, "rig build writes the program's .dSYM beside it, again at each build", "one-off",
                 [](Job *job, Arena *a) { job_report(job, dsym_test(a, runner_rig)); });
    }
    if (HOST_IS_WINDOWS) {
        add_test(&list, "rig build -o \"d /e /prog\" makes the directories the linker writes into, spaces kept",
                 "one-off", [](Job *job, Arena *a) { job_report(job, output_directory_spaced_test(a, runner_rig)); });
    }
    // Each output, and whether it names a directory on Windows alone: on
    // Linux, out\ and out/... name files, a backslash and three dots being
    // ordinary in a name there.
    struct Directory_Output {
        const char *output;
        bool windows_only;
    };
    static const Directory_Output directory_outputs[] = {
        {"out/", false}, {".", false}, {"out/..", false}, {"out\\", true}, {"out/...", true}};
    for (const Directory_Output &d : directory_outputs) {
        if (d.windows_only && !HOST_IS_WINDOWS) continue;
        add_test(&list, string_printf(a, "rig build -o %s: names a directory, refused before reading", d.output),
                 "one-off",
                 [](Job *job, Arena *a) {
                     const char *output = ((const Directory_Output *)job->data)->output;
                     job_report(job, output_names_directory_test(a, runner_rig, output));
                 },
                 &d);
    }
    add_test(&list, "rig build -o of a directory that's there: refused once checked", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_taken_test(a, runner_rig, TAKEN_OPTION)); });
    add_test(&list, "rig build beside a directory of the program's default name: refused once checked", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_taken_test(a, runner_rig, TAKEN_DEFAULT)); });
    add_test(&list, "rig build -o of a directory that's there, of a program with errors: the errors alone", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_taken_test(a, runner_rig, TAKEN_ERRORS)); });
    add_test(&list,
             "a workspace's output_name of a directory that's there: refused before loading, named by the build "
             "program's directory; a build program beside its own name's directory builds",
             "one-off", [](Job *job, Arena *a) { job_report(job, output_taken_test(a, runner_rig, TAKEN_WORKSPACE)); });
    if (HOST_IS_WINDOWS) {
        add_test(&list, "rig build -o beside a directory of that name without .exe builds", "one-off",
                 [](Job *job, Arena *a) { job_report(job, output_beside_directory_test(a, runner_rig)); });
    }
    add_test(&list, "rig build -o of a --link file, spelled another way: refused before its #runs, the file kept",
             "one-off",
             [](Job *job, Arena *a) { job_report(job, output_linked_test(a, runner_rig, LINKED_BY_PROGRAM)); });
    add_test(&list, "rig build -o of its library's static file: refused before its #runs, the file kept", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_linked_test(a, runner_rig, LINKED_BY_LIBRARY)); });
    add_test(&list, "rig build --link of its own object, spelled another way: refused before its #runs, the file kept",
             "one-off",
             [](Job *job, Arena *a) { job_report(job, output_linked_test(a, runner_rig, LINKED_BY_OBJECT)); });
    add_test(&list, "rig test --link of its test program's object: refused before its #runs, the file kept", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_linked_test(a, runner_rig, LINKED_BY_TEST_OBJECT)); });
    add_test(&list, "rig build -o of a hard link to a --link file: the link replaced, the file kept", "one-off",
             [](Job *job, Arena *a) { job_report(job, output_link_replaced_test(a, runner_rig, false, false)); });
    if (!HOST_IS_WINDOWS) {
        add_test(&list, "rig build -o of a symbolic link to a --link file: the link replaced, the file kept", "one-off",
                 [](Job *job, Arena *a) { job_report(job, output_link_replaced_test(a, runner_rig, true, false)); });
        add_test(&list,
                 "rig build -o of a symbolic link to a --link file, through a directory not made yet: the link "
                 "replaced, the file kept",
                 "one-off",
                 [](Job *job, Arena *a) { job_report(job, output_link_replaced_test(a, runner_rig, true, true)); });
    }
    add_test(&list, "rig build -o under a file: cannot create, nothing written", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, output_directory_not_made_test(a, runner_rig, NOT_MADE_BLOCKED));
             });
    if (!HOST_IS_WINDOWS) {
        add_test(&list, "rig build -o through a link to nothing: cannot create, not a directory", "one-off",
                 [](Job *job, Arena *a) {
                     job_report(job, output_directory_not_made_test(a, runner_rig, NOT_MADE_DANGLING));
                 });
    }
    add_test(&list, "rig build -o of a program with errors makes no directory", "one-off", [](Job *job, Arena *a) {
        job_report(job, output_directory_not_made_test(a, runner_rig, NOT_MADE_CHECK_FAILS));
    });
    add_test(&list, "rig build -o of a program whose top-level #run fails makes no directory", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, output_directory_not_made_test(a, runner_rig, NOT_MADE_RUN_FAILS));
             });
    add_test(&list, "rig build -o of a program with a lowering error makes no directory", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, output_directory_not_made_test(a, runner_rig, NOT_MADE_LOWER_FAILS));
             });
    add_test(&list, "rig check without modules/Preload beside it: said, nothing checked", "one-off",
             [](Job *job, Arena *a) { job_report(job, no_preload_test(a, runner_rig, runner_unit_tests, "check")); });
    add_test(&list, "rig check --stdin-for without modules/Preload beside it: said, not 'doesn't load'", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, no_preload_test(a, runner_rig, runner_unit_tests, "stdin-for"));
             });
    add_test(&list, "rig build without modules/Preload beside it: said, nothing built", "one-off",
             [](Job *job, Arena *a) { job_report(job, no_preload_test(a, runner_rig, runner_unit_tests, "build")); });
    add_test(&list, "interpreted without modules/Preload beside it: said, nothing run", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, no_preload_test(a, runner_rig, runner_unit_tests, "interpret"));
             });
    add_test(&list, "rig check of a missing file without modules/Preload beside it: the file said, not Preload",
             "one-off",
             [](Job *job, Arena *a) { job_report(job, no_preload_test(a, runner_rig, runner_unit_tests, "missing")); });
    add_test(&list, "rig bindings without modules/Preload beside it: said, no bindings written", "one-off",
             [](Job *job, Arena *a) {
                 job_report(job, no_preload_test(a, runner_rig, runner_unit_tests, "bindings"));
             });
    add_test(&list, "rig build without its linker and runtime beside it: the missing linker said, no program made",
             "one-off", [](Job *job, Arena *a) { job_report(job, no_runtime_test(a, runner_rig)); });
    add_test(&list, "rig without libclang beside it builds, and rig bindings says what's missing", "one-off",
             [](Job *job, Arena *a) { job_report(job, no_libclang_test(a, runner_rig, false)); });
    add_test(&list, "rig with a broken libclang beside it: rig bindings says the system's reason", "one-off",
             [](Job *job, Arena *a) { job_report(job, no_libclang_test(a, runner_rig, true)); });
    for (const Command_Case &c : COMMAND_CASES) {
        add_test(&list, string_printf(a, "rig: %s", c.what), "one-off", [](Job *job, Arena *a) {
            job_report(job, command_test(a, runner_rig, (const Command_Case *)job->data));
        }, &c);
    }
    add_test(&list, "rig version", "one-off",
             [](Job *job, Arena *a) { job_report(job, version_test(a, runner_rig, false)); });
    add_test(&list, "rig version --verbose", "one-off",
             [](Job *job, Arena *a) { job_report(job, version_test(a, runner_rig, true)); });
    add_lsp_session_tests(&list);
    for (const Lsp_Frame_Case &c : LSP_FRAME_CASES) {
        add_test(&list, string_printf(a, "lsp: %s", c.what), "lsp", [](Job *job, Arena *a) {
            job_report(job, lsp_frame_test(a, runner_rig, (const Lsp_Frame_Case *)job->data));
        }, &c);
    }
    add_test(&list,
             string_printf(a, "lsp: a message of more than %lld bytes, in several reads", (long long)LSP_BIG_TEXT),
             "lsp", [](Job *job, Arena *a) { job_report(job, lsp_big_message_test(a, runner_rig)); });
#ifndef _WIN32
    add_test(&list, "lsp: the editor gone, its stdout closed", "lsp",
             [](Job *job, Arena *a) { job_report(job, lsp_editor_gone_test(a, runner_rig)); });
#endif
    add_lsp_index_tests(&list);
    add_check_tests(&list);
    add_spec_tests(&list, fetched);
    add_debug_tests(&list);

    // With --only, the tests whose names have one of its texts and the
    // tests they need, the rest dropped (job_list_only). Every text must
    // match some test on its own, so a typo among several is caught too:
    // each that matches none is named, and nothing runs.
    s64 not_run = 0;
    if (only.count) {
        Array<bool> matched = {};
        not_run = job_list_only(&list, only, &matched);
        bool refused = false;
        for (s64 k = 0; k < only.count; k++) {
            if (matched[k]) continue;
            fprintf(stderr, "bin/run-tests: --only '" STR_FMT "' matches no test\n", STR_ARG(only[k]));
            refused = true;
        }
        array_free(&matched);
        if (refused) {
            array_free(&only);
            job_list_free(&list);
            lsp_lock_free(runner_lock);
            arena_free(&runner_arena);
            return 2;
        }
    }

    // Then they run, -j at a time, each printed whole, in the list's order.
    // The summary of a cut run says so: the texts as given, in their order,
    // and how many tests were dropped, every job being one test.
    Job_Counts counts = run_jobs(&list, workers, stdout, before_alone_job, nullptr, nullptr);
    // A tests/macos-pending line no test met names no test, when every
    // test ran: a FAIL each.
    if (!only.count) {
        Array<String> stale = pending_unseen(a, runner_pending, str("test"));
        for (s64 k = 0; k < stale.count; k++) printf("FAIL " STR_FMT "\n", STR_ARG(stale[k]));
        counts.failed += stale.count;
        array_free(&stale);
    }
    printf("%lld passed, %lld failed", (long long)counts.passed, (long long)counts.failed);
    if (counts.skipped) printf(", %lld skipped", (long long)counts.skipped);
    if (counts.pending) printf(", %lld pending", (long long)counts.pending);
    if (only.count) {
        printf(" (");
        for (s64 k = 0; k < only.count; k++) printf("%s--only " STR_FMT, k ? " " : "", STR_ARG(only[k]));
        printf("; %lld not run)", (long long)not_run);
    }
    printf("\n");
    array_free(&only);
    job_list_free(&list);
    lsp_lock_free(runner_lock);
    arena_free(&runner_arena);
    return counts.failed ? 1 : 0;
}
