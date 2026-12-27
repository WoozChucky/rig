// unit.cpp: the unit test program, bin/unit-tests. A unity build like rig:
// the whole compiler (src/all.cpp), the harness, the job list it shares
// with bin/run-tests (tests/jobs.cpp), the --interpret and --names modes
// (interpret_mode.cpp, names_mode.cpp), the archive writer the tests use
// (tests/archive_writer.cpp), then every test file. A new test file is
// added to the list at the end, unless it must come earlier.
//
//   bin/unit-tests              every test; one its host can't run is a SKIP,
//                               counted in the summary (test_skip, test.h)
//   bin/unit-tests lex          the tests whose names, or files' names, contain "lex";
//                               a filter that no test's name or file contains,
//                               or only --self-test's deliberate failures'
//                               names, is refused, exit 2, and nothing runs
//   bin/unit-tests -j N lex     (or --jobs N) each file's chosen tests in a
//                               process of its own, N processes at once, as
//                               many as the machine has processors by
//                               default; their lines printed whole, in the
//                               files' order, and the counts summed, so the
//                               output is what one process prints, but that
//                               a failed check's text comes on stdout, and a
//                               file whose process crashes or hangs is a FAIL
//                               of that file (CONTRIBUTING.md). -j 1, or
//                               a filter that chooses one file's tests, runs
//                               them in this process, one at a time
//                               (run_files says why not threads)
//   bin/unit-tests --in-file FILE [FILTER]
//                               the chosen tests of FILE (a test's __FILE__)
//                               alone, then their counts on a last line,
//                               "in-file: P passed, F failed, S skipped":
//                               the process -j runs for each file
//   bin/unit-tests --self-test  checks that the harness can fail
//   bin/unit-tests --interpret FILE.rig [--no-bounds-checks] [--c-library PATH]... [-- ARGS...]
//                               runs a program interpreted (interpret_mode.cpp),
//                               as bin/run-tests does with every tests/run program;
//                               each --c-library is a library its libc procedures
//                               are found in too; the words after -- are the
//                               program's arguments
//   bin/unit-tests --names FILE.rig [--dump]
//                               checks a program as an editor does and builds
//                               the index of what its names mean (names_mode.cpp),
//                               as bin/run-tests does with every tests/run and
//                               tests/errors program; --dump writes the main
//                               file's names, as tests/names/NAME.names holds them
//   bin/unit-tests lsp-check    (Linux) not a filter: the stand-in for rig lsp-check
//                               that --lsp-server, rig lsp itself, starts

#include "../../src/all.cpp"
#include "test.h"
#include "../pending.h"
// The job list both test runners share (tests/jobs.h), which test_jobs.cpp
// tests.
#include "../jobs.cpp"

#include <limits.h>  // INT_MAX, for test_sprintf

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <tlhelp32.h>  // a process's children, for test_lsp_os
#else
#include <sys/resource.h>  // setrlimit, for --crash-after-two-hooks
#endif

static const int MAX_TESTS = 4096;

struct Test_Case {
    const char *name;
    const char *file;
    Test_Function function;
};

static Test_Case test_cases[MAX_TESTS];
static int test_case_count;
static bool current_test_failed;
static const char *current_test_skip;  // why the running test is skipped, or null

void test_register(const char *name, const char *file, Test_Function function) {
    RIG_ASSERT(test_case_count < MAX_TESTS);
    test_cases[test_case_count++] = {name, file, function};
}

void test_fail(const char *file, int line, const char *message) {
    fprintf(stderr, "%s:%d: %s failed\n", file, line, message);
    current_test_failed = true;
}

void test_fail_values(const char *file, int line, const char *check, s64 a, s64 b) {
    fprintf(stderr, "%s:%d: %s failed: %lld != %lld\n", file, line, check, (long long)a, (long long)b);
    current_test_failed = true;
}

// Doesn't use the String functions of base.h: the harness must work while
// they're still being written.
void test_check_str(const char *file, int line, const char *check, String actual, const char *expected) {
    s64 n = (s64)strlen(expected);
    if (actual.count == n && (n == 0 || memcmp(actual.data, expected, (size_t)n) == 0)) return;
    fprintf(stderr, "%s:%d: %s failed:\n  got      \"%.*s\"\n  expected \"%s\"\n", file, line, check,
            (int)actual.count, (const char *)actual.data, expected);
    current_test_failed = true;
}

void test_check_str(const char *file, int line, const char *check, const char *actual, const char *expected) {
    String s = {(const u8 *)actual, actual ? (s64)strlen(actual) : 0};
    test_check_str(file, line, check, s, expected);
}

// vsnprintf with all the room an int can count: the caller sized the
// buffer, as for sprintf.
int test_sprintf(char *at, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int n = vsnprintf(at, INT_MAX, format, args);
    va_end(args);
    return n;
}

void test_skip(const char *why) {
    current_test_skip = why;
}

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static bool starts_with(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

enum Test_Result { TEST_PASSED, TEST_FAILED, TEST_SKIPPED };

// Runs one test and says how it went: failed when a check failed, skipped
// or not.
static Test_Result run_test(Test_Case *test) {
    current_test_failed = false;
    current_test_skip = nullptr;
    test->function();
    if (current_test_failed) return TEST_FAILED;
    return current_test_skip ? TEST_SKIPPED : TEST_PASSED;
}

// --self-test: the harness's own tests, where a test named *_deliberately
// must fail and every other must not.
static int self_test() {
    int wrong = 0;
    for (int i = 0; i < test_case_count; i++) {
        Test_Case *test = &test_cases[i];
        if (!starts_with(test->name, "harness_")) continue;
        bool should_fail = ends_with(test->name, "_deliberately");
        if ((run_test(test) == TEST_FAILED) != should_fail) {
            printf("WRONG %s: it %s\n", test->name, should_fail ? "passed" : "failed");
            wrong++;
        }
    }
    printf(wrong ? "the harness is broken\n" : "the harness works\n");
    return wrong ? 1 : 0;
}

#ifdef _WIN32
// --crash-after-two-hooks's own top-level filter, the one the crash hook
// replaces: it says it ran, on a line it flushes at once, and lets the
// exception go on.
static LONG WINAPI print_previous(EXCEPTION_POINTERS *) {
    fputs("previous\n", stdout);
    fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

// Starts this program again with MODE SECONDS (--sleep or
// --close-and-sleep), giving it this one's stdin, stdout and stderr, or,
// with stderr_only, its stderr alone (Windows: no stdin or stdout, this
// one's made not inheritable first; Linux: /dev/null for both), and gives
// its pid; 0 when it can't be started.
static long long start_helper(const char *mode, const char *seconds, bool stderr_only = false) {
#ifdef _WIN32
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t command[MAX_PATH + 64];
    swprintf(command, MAX_PATH + 64, L"\"%ls\" %hs %hs", path, mode, seconds);
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (stderr_only) {
        SetHandleInformation(startup.hStdInput, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(startup.hStdOutput, HANDLE_FLAG_INHERIT, 0);
        startup.hStdInput = nullptr;
        startup.hStdOutput = nullptr;
    }
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(path, command, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) return 0;
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return (long long)process.dwProcessId;
#else
    // This program's own file: /proc/self/exe's link on Linux, the path
    // it was started by on macOS.
    char self[4096] = "/proc/self/exe";
#ifdef __APPLE__
    uint32_t size = sizeof self;
    if (_NSGetExecutablePath(self, &size) != 0) return 0;
#endif
    char *child[] = {self, (char *)mode, (char *)seconds, nullptr};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (stderr_only) {
        posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
    }
    pid_t spawned;
    int error = posix_spawn(&spawned, self, &actions, nullptr, child, environ);
    posix_spawn_file_actions_destroy(&actions);
    return error ? 0 : (long long)spawned;
#endif
}

#ifndef _WIN32
// --lsp-server's usage, which it never says: it's given no words.
static void lsp_server_usage() {
    fprintf(stderr, "usage: unit-tests --lsp-server\n");
}

// unit-tests lsp-check, the stand-in for rig lsp-check that --lsp-server's
// server starts (command_lsp's checker is its own executable's lsp-check),
// for test_lsp_os.cpp: its input read whole, then a line on stderr, which
// the server logs, saying whether RIG_LSP_SERVER_PID, in the environment
// it started with, was its parent's pid, the server's; no answer, exit 1.
static int lsp_check_stand_in() {
    Arena a = arena_make();
    String input = {};
    if (!os_read_stdin(&a, &input)) {
        fprintf(stderr, "can't read stdin: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
        arena_free(&a);
        return 1;
    }
    const char *named = getenv("RIG_LSP_SERVER_PID");
    char parent[32];
    snprintf(parent, sizeof parent, "%lld", (long long)getppid());
    if (named && strcmp(named, parent) == 0) {
        fprintf(stderr, "RIG_LSP_SERVER_PID is the server's pid\n");
    } else {
        fprintf(stderr, "RIG_LSP_SERVER_PID is %s, the server's pid %s\n", named ? named : "not set", parent);
    }
    arena_free(&a);
    return 1;
}
#endif

// Helper modes for the tests that run this program as a child process:
// test_os.cpp, test_lsp_os.cpp, test_lsp_checks.cpp, test_interp.cpp and
// test_jobs.cpp.
static int helper_mode(int argc, char **argv) {
#ifdef _WIN32
    // Bytes out exactly as written: no \n turned into \r\n.
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    if (strcmp(argv[1], "--echo-args") == 0) {
        // As UTF-8, the way rig reads its own arguments.
        Arena a = arena_make();
        Array<String> args = os_arguments(&a, argc, argv);
        for (s64 i = 2; i < args.count; i++) printf("[" STR_FMT "]\n", STR_ARG(args[i]));
        array_free(&args);
        arena_free(&a);
        return 0;
    }
    if (strcmp(argv[1], "--echo-crt-args") == 0) {
        // main's own argv, as the C runtime split it (in the ANSI code
        // page), for test_os.cpp to hold --echo-args to.
        for (int i = 2; i < argc; i++) printf("[%s]\n", argv[i]);
        return 0;
    }
    if (strcmp(argv[1], "--cwd") == 0) {
        Arena a = arena_make();
        printf(STR_FMT "\n", STR_ARG(os_current_directory(&a)));
        arena_free(&a);
        return 0;
    }
    if (strcmp(argv[1], "--print-variable") == 0) {
        // Each environment variable named, a line each: its value as
        // os_environment reads it (UTF-8), or "(unset)". For the tests of
        // os_child_environment and of the jobs' own environments.
        Arena a = arena_make();
        for (int i = 2; i < argc; i++) {
            String value = {};
            if (os_environment(&a, str(argv[i]), &value)) {
                printf(STR_FMT "\n", STR_ARG(value));
            } else {
                printf("(unset)\n");
            }
        }
        arena_free(&a);
        return 0;
    }
    if (strcmp(argv[1], "--echo-stdin") == 0) {
        // Its stdin, read with os_read_stdin, back on stdout byte for byte
        // (stdout is binary here, above).
        Arena a = arena_make();
        String input = {};
        if (!os_read_stdin(&a, &input)) {
            fprintf(stderr, "can't read stdin: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
            return 1;
        }
        fwrite(input.data, 1, (size_t)input.count, stdout);
        arena_free(&a);
        return 0;
    }
    if (strcmp(argv[1], "--interleave") == 0) {
        // A line to stdout, flushed, then one to stderr, then another to
        // stdout: merged into one pipe, they come out in this order.
        printf("out 1\n");
        fflush(stdout);
        fprintf(stderr, "err\n");
        fflush(stderr);
        printf("out 2\n");
        return 0;
    }
    if (strcmp(argv[1], "--fail-with") == 0) {
        fprintf(stderr, "oops\n");
        return atoi(argv[2]);
    }
#ifdef _WIN32
    if (strcmp(argv[1], "--error-mode") == 0) {
        // What decides whether a crash ends it at once or goes to Windows
        // Error Reporting first: its error mode as it starts
        // (GetErrorMode), as 0x%x, where SEM_NOGPFAULTERRORBOX (2) skips
        // the reporting, then ", dies on an unhandled exception" when its
        // job has JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION, which skips
        // it too, though the mode doesn't show it. QueryInformationJobObject
        // of no job is this process's own job's, and fails outside one. For
        // test_os.cpp's os_run_for_child_has_no_error_reporting, which runs
        // it with a time limit.
        JOBOBJECT_BASIC_LIMIT_INFORMATION limits = {};
        bool in_job = QueryInformationJobObject(nullptr, JobObjectBasicLimitInformation, &limits, sizeof limits,
                                                nullptr) != 0;
        bool dies = in_job && (limits.LimitFlags & JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION);
        printf("0x%x%s\n", GetErrorMode(), dies ? ", dies on an unhandled exception" : "");
        return 0;
    }
#endif
    if (strcmp(argv[1], "--spam") == 0) {
        // Alternates between the two streams, so a parent that reads one
        // pipe to the end before the other deadlocks.
        long total = atol(argv[2]);
        static char chunk[1000];
        memset(chunk, 'x', sizeof chunk);
        for (long done = 0; done < total; done += (long)sizeof chunk) {
            fwrite(chunk, 1, sizeof chunk, stdout);
            fwrite(chunk, 1, sizeof chunk, stderr);
        }
        return 0;
    }
    if (strcmp(argv[1], "--lsp-child") == 0 && argc >= 3) {
        // The stand-in for rig lsp-check, for test_lsp_os.cpp and the
        // server's tests: it reads its input whole first, as rig lsp-check
        // does, then, by MODE:
        //   echo      the input back on stdout, a line on stderr (a #run's
        //             output), exit 0;
        //   noisy     as echo, with 700 lines of 99 x's on stderr instead,
        //             70,000 bytes, more than the server logs;
        //   sleep MS  MS milliseconds, then as echo;
        //   exit N    nothing written, exit N;
        //   crash     a write through a null pointer;
        //   garbage   a line that isn't JSON on stdout, exit 0;
        //   print TEXT  TEXT on stdout, exit 0;
        //   tell FILE  as rig lsp-check starts, its stdout set aside
        //             (lsp_check_stdio: on Linux, the server's death taken
        //             as its own and its group's), then a grandchild
        //             started, --sleep 30, and both pids in FILE, a line
        //             each, the child's first; then 30 seconds' sleep, on
        //             Linux with every signal blocked and taken with
        //             sigwait, as a #run's C may take them, the death
        //             signal too, then as echo, the input written on the
        //             stdout kept;
        //   kept      as rig lsp-check starts, its stdout set aside, then,
        //             on the stdout kept, whether a program it starts (a
        //             #run's) would inherit that stdout, and so hold the
        //             index's pipe open: "inherited" or "not inherited",
        //             a line, and "RIG_LSP_SERVER_PID kept", another, when
        //             setting it aside left that in its environment;
        //             exit 0;
        //   signals   (Linux) whether SIGPIPE is blocked and ignored in it,
        //             on stdout, exit 0 (test_os.cpp's os_run_for runs it
        //             too);
        //   signalled  (Linux) as rig lsp-check starts, exit 1 if that left
        //             SIGUSR1 blocked or didn't ask for SIGTERM when the
        //             server ends (macOS can't be asked), then, at once,
        //             every signal blocked, as a #run's C may block them,
        //             and a SIGUSR1 and a SIGTERM sent to itself: the second
        //             should end it, and its group;
        //   index DIR [MS]  the index the test wrote for the program: MS
        //             milliseconds (none without it), then DIR/NAME.json
        //             on stdout and DIR/NAME.err, when there is one, on
        //             stderr, NAME the input's main file's name without its
        //             .rig, exit 0. With no DIR/NAME.json, {}, an empty
        //             index: a test of a.rig and b.rig has main.rig, which
        //             checks_begin writes, checked too, and an open file
        //             under no folder is a program of its own.
        Arena a = arena_make();
        String input = {};
        if (!os_read_stdin(&a, &input)) {
            fprintf(stderr, "can't read stdin: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
            return 1;
        }
        const char *mode = argv[2];
        const char *sleep_for = argc >= 4 ? argv[3] : "0";
        Lsp_Check_Out *kept = nullptr;
        if (strcmp(mode, "tell") == 0 && argc >= 4) {
            if (!lsp_check_stdio(&kept)) {
                fprintf(stderr, "can't set stdout aside: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
                return 1;
            }
            long long grandchild = start_helper("--sleep", "30");
            if (grandchild <= 0) return 1;
#ifndef _WIN32
            sigset_t all;
            sigfillset(&all);
            pthread_sigmask(SIG_BLOCK, &all, nullptr);
#endif
            String pids = string_printf(&a, "%llu\n%lld\n", (unsigned long long)os_process_id(), grandchild);
            if (!os_write_file(str(argv[3]), pids)) return 1;
#ifdef _WIN32
            sleep_for = "30000";
#else
            alarm(30);
            for (int taken = 0; taken != SIGALRM;) {
                if (sigwait(&all, &taken) != 0) return 1;
            }
            sleep_for = "0";
#endif
            mode = "sleep";
        }
        if (strcmp(mode, "kept") == 0) {
            if (!lsp_check_stdio(&kept)) {
                fprintf(stderr, "can't set stdout aside: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
                return 1;
            }
#ifdef _WIN32
            DWORD flags = 0;
            bool inherited = !GetHandleInformation(kept->out, &flags) || (flags & HANDLE_FLAG_INHERIT);
#else
            int flags = fcntl(kept->fd, F_GETFD);
            bool inherited = flags < 0 || !(flags & FD_CLOEXEC);
#endif
            String said = str(inherited ? "inherited\n" : "not inherited\n");
            if (getenv("RIG_LSP_SERVER_PID")) said = string_printf(&a, STR_FMT "RIG_LSP_SERVER_PID kept\n", STR_ARG(said));
            return lsp_check_write(kept, said) ? 0 : 1;
        }
        bool index = strcmp(mode, "index") == 0 && argc >= 4;
        if (index) sleep_for = argc >= 5 ? argv[4] : "0";
        if ((strcmp(mode, "sleep") == 0 && argc >= 4) || index) {
#ifdef _WIN32
            Sleep((DWORD)atoi(sleep_for));
#else
            long ms = atol(sleep_for);
            struct timespec pause = {ms / 1000, ms % 1000 * 1000000};
            nanosleep(&pause, nullptr);
#endif
            if (!index) mode = "echo";
        }
        if (index) {
            Json *in = nullptr;
            String why = {}, main = {};
            if (!json_parse(&a, input, &in, &why) || !json_string(json_get(in, "main"), &main)) {
                fprintf(stderr, "an input with no main\n");
                return 1;
            }
            String name = path_last_name(main, HOST_IS_WINDOWS);
            if (name.count > 4) name.count -= 4;  // its .rig
            String base = path_join(&a, str(argv[3]), name);
            String json = {}, err = {};
            if (!os_read_file(&a, string_printf(&a, STR_FMT ".json", STR_ARG(base)), &json)) json = str("{}");
            fwrite(json.data, 1, (size_t)json.count, stdout);
            if (os_read_file(&a, string_printf(&a, STR_FMT ".err", STR_ARG(base)), &err)) {
                fwrite(err.data, 1, (size_t)err.count, stderr);
            }
            return 0;
        }
        if (strcmp(mode, "echo") == 0) {
            if (kept) {
                if (!lsp_check_write(kept, input)) return 1;
            } else {
                fwrite(input.data, 1, (size_t)input.count, stdout);
            }
            fprintf(stderr, "a #run printed this\n");
            return 0;
        }
        if (strcmp(mode, "noisy") == 0) {
            fwrite(input.data, 1, (size_t)input.count, stdout);
            char line[101];
            memset(line, 'x', 99);
            line[99] = '\n';
            line[100] = 0;
            for (int i = 0; i < 700; i++) fputs(line, stderr);
            return 0;
        }
        if (strcmp(mode, "exit") == 0 && argc >= 4) return atoi(argv[3]);
        if (strcmp(mode, "crash") == 0) {
#ifdef _WIN32
            SetErrorMode(SEM_NOGPFAULTERRORBOX);  // no dialog box waiting for a click
#else
            struct rlimit no_core = {0, 0};  // no core file left where it runs
            setrlimit(RLIMIT_CORE, &no_core);
#endif
            // The pointer is volatile, so the compiler can't know it's null
            // and drop the write, or make it a trap of another kind.
            int *volatile nothing = nullptr;
            *nothing = 1;
            return 0;
        }
        if (strcmp(mode, "garbage") == 0) {
            printf("not json\n");
            return 0;
        }
        if (strcmp(mode, "print") == 0 && argc >= 4) {
            fputs(argv[3], stdout);
            return 0;
        }
#ifndef _WIN32
        if (strcmp(mode, "signals") == 0) {
            // A null new mask and action only read the current ones.
            sigset_t mask;
            pthread_sigmask(SIG_BLOCK, nullptr, &mask);
            struct sigaction action;
            sigaction(SIGPIPE, nullptr, &action);
            printf("SIGPIPE %s, %s\n", sigismember(&mask, SIGPIPE) ? "blocked" : "not blocked",
                   action.sa_handler == SIG_IGN ? "ignored" : action.sa_handler == SIG_DFL ? "default" : "handled");
            return 0;
        }
        if (strcmp(mode, "signalled") == 0) {
            if (!lsp_check_stdio(&kept)) {
                fprintf(stderr, "can't set stdout aside: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
                return 1;
            }
            sigset_t all, before;
            sigfillset(&all);
            pthread_sigmask(SIG_BLOCK, &all, &before);
            if (sigismember(&before, SIGUSR1)) {
                fprintf(stderr, "SIGUSR1 left blocked\n");
                return 1;
            }
#ifdef __linux__
            int death = 0;
            if (prctl(PR_GET_PDEATHSIG, &death) != 0 || death != SIGTERM) {
                fprintf(stderr, "the death signal is %d, not SIGTERM\n", death);
                return 1;
            }
#endif
            kill(getpid(), SIGUSR1);
            kill(getpid(), SIGTERM);
            for (;;) pause();
        }
#endif
        fprintf(stderr, "unknown --lsp-child mode %s\n", mode);
        return 2;
    }
    if (strcmp(argv[1], "--run-child-and-wait") == 0 && argc >= 3) {
        // --run-child-and-wait FILE: runs --lsp-child tell FILE through
        // lsp_run_child, with no time limit and no stop, as rig lsp runs a
        // check, and waits for it: test_lsp_os.cpp kills this process
        // meanwhile, as an editor may kill rig lsp, and the child must die
        // with it, and the grandchild it started. --run-child-and-wait FILE
        // timed runs it through os_run_merged instead, with a time limit,
        // as bin/unit-tests -j runs a file's process: on Windows that must
        // die with this process too (on Linux --in-file sees to it). With
        // attached it's os_run_attached, as rig test runs a program.
        const char *how = argc >= 4 ? argv[3] : "";
        Arena a = arena_make();
        Array<String> child = {};
        String self = {};
        if (!lsp_executable_path(&a, &self)) return 1;
        array_add(&child, self);
        array_add(&child, str("--lsp-child"));
        array_add(&child, str("tell"));
        array_add(&child, str(argv[2]));
        Process_Result result = {};
        String why = {};
        s32 status = 0;
        bool ran = strcmp(how, "timed") == 0      ? os_run_merged(&a, child, {}, 60, &result)
                   : strcmp(how, "attached") == 0 ? os_run_attached(&a, child, &status)
                                                  : lsp_run_child(&a, child, {}, {}, 0, nullptr, &result, &why) ==
                                                        CHILD_EXITED;
        array_free(&child);
        arena_free(&a);
        return ran ? 0 : 1;
    }
#ifndef _WIN32
    if (strcmp(argv[1], "--run-kept-as-server") == 0 && argc >= 3) {
        // --run-kept-as-server PID: runs --lsp-child kept through
        // lsp_run_child, as rig lsp runs a check, with RIG_LSP_SERVER_PID
        // set to PID ("self": this process's, as rig lsp sets it), in this
        // process, which has no other thread to read its environment
        // meanwhile; then the child's stdout and stderr on its own, and its
        // status as its own. A PID that isn't this process's is a server
        // that died before the child set its stdout aside.
        Arena a = arena_make();
        String self = {};
        if (!lsp_executable_path(&a, &self)) return 100;
        if (strcmp(argv[2], "self") == 0) {
            lsp_export_server_pid();
        } else {
            setenv("RIG_LSP_SERVER_PID", argv[2], 1);
        }
        Array<String> child = {};
        array_add(&child, self);
        array_add(&child, str("--lsp-child"));
        array_add(&child, str("kept"));
        Process_Result result = {};
        String why = {};
        Child_End end = lsp_run_child(&a, child, {}, {}, 10000, nullptr, &result, &why);
        fwrite(result.out.data, 1, (size_t)result.out.count, stdout);
        fwrite(result.err.data, 1, (size_t)result.err.count, stderr);
        int status = end == CHILD_EXITED ? result.exit_code : 100;
        array_free(&child);
        arena_free(&a);
        return status;
    }
    if (strcmp(argv[1], "--lsp-server") == 0) {
        // --lsp-server: rig lsp itself, command_lsp, on this process's
        // stdin and stdout, its log on stderr; its checker is then this
        // program's lsp-check, the stand-in main runs.
        Arena a = arena_make();
        int status = command_lsp(&a, {}, lsp_server_usage);
        arena_free(&a);
        return status;
    }
#endif
    if (strcmp(argv[1], "--sleep") == 0) {
        // A program that runs too long, for os_run_for's timeout.
#ifdef _WIN32
        Sleep((DWORD)atoi(argv[2]) * 1000);
#else
        sleep((unsigned)atoi(argv[2]));
#endif
        return 0;
    }
    if (strcmp(argv[1], "--close-and-sleep") == 0) {
        // Ends its stdout and stderr, then runs on: a parent that only
        // watches the pipes thinks it's done.
#ifdef _WIN32
        CloseHandle(GetStdHandle(STD_OUTPUT_HANDLE));
        CloseHandle(GetStdHandle(STD_ERROR_HANDLE));
        Sleep((DWORD)atoi(argv[2]) * 1000);
#else
        close(1);
        close(2);
        sleep((unsigned)atoi(argv[2]));
#endif
        return 0;
    }
    if (strcmp(argv[1], "--spawn-sleeper") == 0 || (strcmp(argv[1], "--start-and-tell") == 0 && argc >= 4)) {
        // --spawn-sleeper N starts this program again with --sleep N,
        // giving it this one's stdout and stderr, and ends at once: the
        // sleeper holds the pipes. --start-and-tell MODE N starts it with
        // MODE N instead (--sleep or --close-and-sleep), and prints the new
        // process's pid on stdout before it ends, so test_lsp_os.cpp can
        // see that it was killed.
        bool tell = strcmp(argv[1], "--start-and-tell") == 0;
        const char *mode = tell ? argv[2] : "--sleep";
        const char *seconds = tell ? argv[3] : argv[2];
        long long pid = start_helper(mode, seconds);
        if (pid <= 0) return 1;
        if (tell) printf("%lld\n", pid);
        return 0;
    }
    if (strcmp(argv[1], "--leave-stderr-held") == 0 && argc >= 3) {
        // --leave-stderr-held N starts this program again with --sleep N,
        // giving it this one's stderr alone, prints its pid on stdout and a
        // line on stderr, and exits with 3: a child that ends while what it
        // started holds its stderr, as a #run's `system("sleep 30 &")`
        // leaves rig lsp-check's.
        long long pid = start_helper("--sleep", argv[2], true);
        if (pid <= 0) return 1;
        printf("%lld\n", pid);
        fprintf(stderr, "the child's own\n");
        return 3;
    }
    if (strcmp(argv[1], "--close-then-read") == 0) {
        // Ends its stdout and stderr, then reads its stdin to the end: a
        // parent that stopped writing once the pipes ended would leave it
        // waiting. Exits 0 when it read N bytes, 1 otherwise.
#ifdef _WIN32
        CloseHandle(GetStdHandle(STD_OUTPUT_HANDLE));
        CloseHandle(GetStdHandle(STD_ERROR_HANDLE));
#else
        close(1);
        close(2);
#endif
        Arena a = arena_make();
        String input = {};
        bool whole = os_read_stdin(&a, &input) && input.count == atoll(argv[2]);
        arena_free(&a);
        return whole ? 0 : 1;
    }
    if (strcmp(argv[1], "--crash-after-two-hooks") == 0) {
        // Installs the crash hook twice, prints "kept" to its stdout, a
        // pipe, so still in C's buffer, then reads address 16, which
        // faults: the hook must flush the line, and the second install must
        // change nothing, so the process dies of the fault itself. On
        // Windows a filter of its own goes first, which prints "previous"
        // and lets the exception go on: the hook must call it once it has
        // flushed, after "kept".
#ifdef _WIN32
        SetErrorMode(SEM_NOGPFAULTERRORBOX);
        SetUnhandledExceptionFilter(print_previous);
#else
        struct rlimit no_core = {0, 0};
        setrlimit(RLIMIT_CORE, &no_core);
#endif
        os_flush_streams_on_crash();
        os_flush_streams_on_crash();
        printf("kept\n");
        u8 byte = *(volatile u8 *)(uintptr_t)16;
        printf("survived %d\n", byte);
        return 0;
    }
#ifdef _WIN32
    if (strcmp(argv[1], "--c-call-keeps-errors") == 0) {
        // The flushes around a C call (os_before_c_call, os_after_c_call)
        // flush each runtime's stdout and stderr, the compiler's and
        // ucrtbase.dll's, and keep errno and the last error, even when they
        // fail. Twice, stderr first, then stdout: a line waits in each
        // runtime's buffer for the stream (stderr is made fully buffered;
        // stdout is os_run's pipe, so it is already), and the handle under
        // both, each runtime's fd 2, then fd 1, is closed: each flush of a
        // stream with a line in it fails on purpose, setting errno and the
        // last error, so it's the restore that keeps the 2s set before.
        // ferror says the flush was tried and failed. The lines test_os.cpp
        // expects are written raw, at the end, through a copy of the stderr
        // handle taken before it's closed.
        HMODULE ucrtbase = LoadLibraryW(L"ucrtbase.dll");
        if (!ucrtbase) return 1;
        int (*ucrt_fputs)(const char *, FILE *) = (int (*)(const char *, FILE *))GetProcAddress(ucrtbase, "fputs");
        int (*ucrt_setvbuf)(FILE *, char *, int, size_t) = (int (*)(FILE *, char *, int, size_t))GetProcAddress(ucrtbase, "setvbuf");
        int (*ucrt_ferror)(FILE *) = (int (*)(FILE *))GetProcAddress(ucrtbase, "ferror");
        FILE *(*ucrt_iob)(unsigned) = (FILE * (*)(unsigned))GetProcAddress(ucrtbase, "__acrt_iob_func");
        int *(*ucrt_errno)() = (int *(*)())GetProcAddress(ucrtbase, "_errno");
        if (!ucrt_fputs || !ucrt_setvbuf || !ucrt_ferror || !ucrt_iob || !ucrt_errno) return 1;
        HANDLE report = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_ERROR_HANDLE), GetCurrentProcess(), &report, 0,
                             FALSE, DUPLICATE_SAME_ACCESS)) {
            return 1;
        }
        setvbuf(stderr, nullptr, _IOFBF, 512);
        ucrt_setvbuf(ucrt_iob(2), nullptr, _IOFBF, 512);
        void *f = os_find_c_function(str("GetCurrentProcessId"));

        char text[512];
        int length = 0;
        for (int round = 0; round < 2; round++) {
            const char *name = round == 0 ? "stderr" : "stdout";
            FILE *own = round == 0 ? stderr : stdout;
            FILE *ucrt = ucrt_iob(round == 0 ? 2 : 1);
            fputs("own\n", own);
            ucrt_fputs("ucrtbase\n", ucrt);
            CloseHandle(GetStdHandle(round == 0 ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE));

            SetLastError(2);
            errno = 2;
            *ucrt_errno() = 2;
            bool apart = os_before_c_call(f);
            DWORD own_last_error = GetLastError();
            int own_errno = errno;
            bool own_failed = ferror(own) != 0;

            SetLastError(2);
            os_after_c_call();
            DWORD ucrt_last_error = GetLastError();
            int ucrt_errno_after = *ucrt_errno();
            bool ucrt_failed = ucrt_ferror(ucrt) != 0;

            length += snprintf(text + length, sizeof text - length,
                               "%s: apart %d; own flush failed %d, last error %lu, errno %d; "
                               "ucrtbase flush failed %d, last error %lu, errno %d\n",
                               name, apart, own_failed, own_last_error, own_errno, ucrt_failed, ucrt_last_error,
                               ucrt_errno_after);
        }
        DWORD written = 0;
        WriteFile(report, text, (DWORD)length, &written, nullptr);
        return 0;
    }
    if (strcmp(argv[1], "--console-capture") == 0 && argc >= 4) {
        // --console-capture OUT WORDS...: runs this program again with the
        // WORDS, its stdout and stderr this process's console, then writes
        // to OUT what the console shows, as UTF-8, a line for each row the
        // output reached (trailing spaces dropped), and "exit N", the
        // child's status (or "exit timeout" after a minute, when it is
        // ended). The console is the one test_interp.cpp starts this with,
        // without a window; its output code page is made UTF-8 first, as
        // rig makes it (main.cpp). What a pipe or a file can't show: the C
        // runtime's conversion of what is written to a console.
        Arena a = arena_make();
        Array<String> args = os_arguments(&a, argc, argv);
        SetConsoleOutputCP(CP_UTF8);
        SECURITY_ATTRIBUTES inherited = {sizeof inherited, nullptr, TRUE};
        HANDLE console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     &inherited, OPEN_EXISTING, 0, nullptr);
        HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited,
                                   OPEN_EXISTING, 0, nullptr);
        if (console == INVALID_HANDLE_VALUE || input == INVALID_HANDLE_VALUE) return 1;
        wchar_t self[MAX_PATH];
        DWORD self_length = GetModuleFileNameW(nullptr, self, MAX_PATH);
        if (self_length == 0 || self_length >= MAX_PATH) return 1;
        // Each word in quotes: the tests' words have none in them.
        Array<wchar_t> line = {};
        array_add(&line, L'"');
        for (DWORD i = 0; i < self_length; i++) array_add(&line, self[i]);
        array_add(&line, L'"');
        for (s64 i = 3; i < args.count; i++) {
            array_add(&line, L' ');
            array_add(&line, L'"');
            for (wchar_t *c = to_wide(&a, args[i]); *c; c++) array_add(&line, *c);
            array_add(&line, L'"');
        }
        array_add(&line, L'\0');
        STARTUPINFOW startup = {};
        startup.cb = sizeof startup;
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = input;
        startup.hStdOutput = console;
        startup.hStdError = console;
        PROCESS_INFORMATION process = {};
        if (!CreateProcessW(nullptr, line.data, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) {
            return 1;
        }
        array_free(&line);
        CloseHandle(process.hThread);
        String status = {};
        if (WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0) {
            DWORD code = 0;
            GetExitCodeProcess(process.hProcess, &code);
            status = string_printf(&a, "exit %lu\n", code);
        } else {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, INFINITE);
            status = str("exit timeout\n");
        }
        CloseHandle(process.hProcess);
        CONSOLE_SCREEN_BUFFER_INFO info = {};
        if (!GetConsoleScreenBufferInfo(console, &info)) return 1;
        wchar_t *row = arena_new_array<wchar_t>(&a, info.dwSize.X);
        Array<u8> shown = {};
        // The cursor's row only when something was written on it.
        SHORT rows = info.dwCursorPosition.X > 0 ? info.dwCursorPosition.Y + 1 : info.dwCursorPosition.Y;
        for (SHORT y = 0; y < rows; y++) {
            DWORD n = 0;
            ReadConsoleOutputCharacterW(console, row, (DWORD)info.dwSize.X, {0, y}, &n);
            while (n > 0 && row[n - 1] == L' ') n--;
            String text = from_wide(&a, row, (int)n);
            for (s64 i = 0; i < text.count; i++) array_add(&shown, text.data[i]);
            array_add(&shown, (u8)'\n');
        }
        for (s64 i = 0; i < status.count; i++) array_add(&shown, status.data[i]);
        bool written = os_write_file(args[2], {shown.data, shown.count});
        array_free(&shown);
        arena_free(&a);
        return written ? 0 : 1;
    }
#endif
    return -1;
}

// Whether a run with `filter` runs the test: its name or its file
// contains the filter, and it isn't one of --self-test's that must fail.
static bool test_chosen(const Test_Case *test, const char *filter) {
    if (ends_with(test->name, "_deliberately")) return false;
    return strstr(test->name, filter) || strstr(test->file, filter);
}

// The tests whose name or file contains `filter`, of the file `in_file`
// alone when it isn't null (--in-file: the __FILE__ the tests carry), and
// how many of them passed, failed and were skipped (run_tests), and how
// many failed that tests/macos-pending lists (pending).
struct Test_Run {
    const char *filter;
    const char *in_file;
    int passed, failed, skipped, pending;
};

// tests/macos-pending's lines (pending.h), read on macOS before any test
// runs, in unit_pending_arena; empty elsewhere.
static Arena unit_pending_arena;
static Array<Pending_Entry> unit_pending;

static void run_tests(void *data) {
    Test_Run *run = (Test_Run *)data;
    for (int i = 0; i < test_case_count; i++) {
        Test_Case *test = &test_cases[i];
        if (!test_chosen(test, run->filter)) continue;
        if (run->in_file && strcmp(test->file, run->in_file) != 0) continue;
        Test_Result result = run_test(test);
        if (result == TEST_SKIPPED) {
            printf("SKIP %s: %s\n", test->name, current_test_skip);
            run->skipped++;
            continue;
        }
        bool failed = result != TEST_PASSED;
        Pending_Outcome outcome = pending_outcome(&unit_pending, str("unit"), str(test->name), failed);
        if (outcome == PENDING_STILL_FAILING) {
            printf("PENDING %s\n", test->name);
            run->pending++;
        } else if (outcome == PENDING_NOW_PASSES) {
            printf("FAIL %s: is in %s but passes: take it off the list\n", test->name, PENDING_FILE);
            run->failed++;
        } else if (failed) {
            printf("FAIL %s\n", test->name);
            run->failed++;
        } else {
            run->passed++;
        }
    }
}

// Runs the chosen tests in this process, on the compiler's stack,
// RIG_STACK_SIZE, as rig works (main.cpp), so the tests at its limits have
// the room rig has. False, said on stderr, when its thread can't start.
static bool run_tests_here(Test_Run *run) {
    if (os_run_on_stack(RIG_STACK_SIZE, run_tests, run)) return true;
    Arena a = arena_make();
    fprintf(stderr, "unit-tests: can't start the tests' thread: " STR_FMT "\n", STR_ARG(os_error_message(&a)));
    arena_free(&a);
    return false;
}

// tests/macos-pending's lines that name no test, each said with a FAIL
// line before the tests run (unit_pending_check), and counted as failed
// in the summary.
static s64 unit_pending_stale;

// The summary a run ends with, and its exit status. It says how many
// tests were pending, when any were (macOS's tests/macos-pending): a run
// of tests the list doesn't name prints what it always has, as the
// harness tests, which run this program again, expect.
static int print_summary(s64 passed, s64 failed, s64 skipped, s64 pending) {
    failed += unit_pending_stale;
    printf("%lld passed, %lld failed", (long long)passed, (long long)failed);
    if (skipped) printf(", %lld skipped", (long long)skipped);
    if (pending) printf(", %lld pending", (long long)pending);
    printf("\n");
    return failed ? 1 : 0;
}

// Reads tests/macos-pending (on macOS), and, for a run of the whole
// program rather than one file's (`check_names`), says FAIL for each line
// naming no test this program has, whatever the run's filter: the names
// are the registered ones, so a filter can't hide a stale line, nor make
// a good one look stale. False when the file can't be used: the run
// stops, with exit status 2.
static bool unit_pending_check(bool check_names) {
    if (!pending_load(&unit_pending_arena, "bin/unit-tests", &unit_pending)) return false;
    if (!check_names || !unit_pending.count) return true;
    for (s64 k = 0; k < unit_pending.count; k++) {
        for (int i = 0; i < test_case_count && !unit_pending[k].seen; i++) {
            if (string_eq(unit_pending[k].kind, str("unit")) && string_eq(unit_pending[k].name, str(test_cases[i].name))) {
                unit_pending[k].seen = true;
            }
        }
    }
    Array<String> stale = pending_unseen(&unit_pending_arena, unit_pending, str("unit"));
    for (s64 k = 0; k < stale.count; k++) printf("FAIL " STR_FMT "\n", STR_ARG(stale[k]));
    unit_pending_stale = stale.count;
    array_free(&stale);
    for (s64 k = 0; k < unit_pending.count; k++) unit_pending[k].seen = false;
    return true;
}

// What run_files' jobs read, set before run_jobs and only read after: this
// program, to run again, and the run's filter ("": every test).
static String file_jobs_self;
static const char *file_jobs_filter;

#ifndef _WIN32
// The parent RIG_UNIT_TESTS_PARENT named when this process started as a
// file's (--in-file, in main), 0 for none: test_harness.cpp's
// harness_skips_when_asked says whether it was the real one, so a run
// through run_files is seen to name it.
static long long in_file_named_parent;
#endif

// The time a file's process is given: far more than the slowest file
// takes (test_lsp_os.cpp, about 13 seconds), so one that hangs fails its
// file rather than keeping the run from ending.
static const s32 IN_FILE_SECONDS = 600;

// An exit status as people know it: on Windows a crash's is an NTSTATUS,
// such as 0xC0000005 for an access violation, meaningless in decimal; on
// Linux os_run_* give a signal's as 128 plus the signal, as a shell does.
static String exit_status_text(Arena *a, s32 code) {
#ifdef _WIN32
    if (code < 0 || code > 255) return string_printf(a, "0x%08X", (unsigned)code);
#endif
    return string_printf(a, "%d", code);
}

// What FILE's process (file_job) gave, read into its job: the job prints
// what the process printed, but for its counts, its last line's end
// (--in-file's), which it adds to its own, `chosen` tests counted in all,
// the tests of FILE this run chose. A process that ends otherwise, by a
// crash, say, or the time limit, or that counts other than `chosen` tests,
// fails its file: what it printed, whole, then FAIL FILE and why.
static void file_job_result(Job *job, Arena *a, const char *file, s64 chosen, Process_Result result) {
    String out = result.out;
#ifdef _WIN32
    // The process's stdout and stderr are in text mode, so each \n came
    // as \r\n; it's \n again here, which this process's stdout, in text
    // mode too, writes as \r\n, as the process itself would have.
    Array<u8> lines = {};
    for (s64 i = 0; i < out.count; i++) {
        if (out.data[i] == '\r' && i + 1 < out.count && out.data[i + 1] == '\n') continue;
        array_add(&lines, out.data[i]);
    }
    out = string_copy(a, {lines.data, lines.count});
    array_free(&lines);
#endif

    // The last line, which --in-file ends with: in-file: P passed, F
    // failed, S skipped. What the tests printed last without a \n comes
    // on that line before them, and is the file's text, as one process
    // would print it: from the last "in-file: " of the line on.
    s64 end = out.count;
    if (end > 0 && out.data[end - 1] == '\n') end--;
    s64 start = end;
    while (start > 0 && out.data[start - 1] != '\n') start--;
    String marker = str("in-file: ");
    for (s64 i = end - marker.count; i > start; i--) {
        if (memcmp(out.data + i, marker.data, (size_t)marker.count) == 0) {
            start = i;
            break;
        }
    }
    // On macOS a file with pending tests (tests/macos-pending) says how
    // many after the skipped: , N pending.
    const char *last = string_cstr(a, {out.data + start, end - start});
    long long passed = 0, failed = 0, skipped = 0, pending = 0;
    int length = 0;
    bool counted = sscanf(last, "in-file: %lld passed, %lld failed, %lld skipped%n", &passed, &failed, &skipped,
                          &length) == 3;
    if (counted && length != end - start) {
        int more = 0;
        counted = sscanf(last + length, ", %lld pending%n", &pending, &more) == 1 && length + more == end - start;
    }
    bool exit_agrees = !result.timed_out && result.exit_code == (failed ? 1 : 0);
    bool all_counted = passed + failed + skipped + pending == chosen;
    if (counted && exit_agrees && all_counted) {
        lsp_append(&job->text, out.data, start);
        job->passed += passed;
        job->failed += failed;
        job->skipped += skipped;
        job->pending += pending;
        return;
    }

    lsp_append(&job->text, out.data, out.count);
    if (out.count && out.data[out.count - 1] != '\n') job_print(job, "\n");
    if (result.timed_out) {
        job_print(job, "FAIL %s: bin/unit-tests --in-file took longer than %d seconds\n", file, IN_FILE_SECONDS);
    } else if (counted && exit_agrees) {
        job_print(job, "FAIL %s: bin/unit-tests --in-file counted %lld tests, not the %lld chosen\n", file,
                  passed + failed + skipped, (long long)chosen);
    } else {
        job_print(job, "FAIL %s: bin/unit-tests --in-file exited with " STR_FMT "%s\n", file,
                  STR_ARG(exit_status_text(a, result.exit_code)), counted ? "" : ", without its counts");
    }
    job->failed++;
}

// A file's job: its tests in a process of their own, the process's stdout
// and stderr one pipe (os_run_merged), so a failing check's text, which
// goes to stderr, comes just before its FAIL line, as a terminal shows a
// run in one process; then what it gave (file_job_result).
static void file_job(Job *job, Arena *a) {
    const char *file = (const char *)job->data;
    Array<String> argv = {};
    array_add(&argv, file_jobs_self);
    array_add(&argv, str("--in-file"));
    array_add(&argv, str(file));
    if (file_jobs_filter[0]) array_add(&argv, str(file_jobs_filter));
    Process_Result result = {};
    bool ran = os_run_merged(a, argv, {}, IN_FILE_SECONDS, &result);
    array_free(&argv);
    if (!ran) {
        job_print(job, "FAIL %s: bin/unit-tests --in-file couldn't start: " STR_FMT "\n", file,
                  STR_ARG(os_error_message(a)));
        job->failed++;
        return;
    }
    file_job_result(job, a, file, job->number, result);
}

// bin/unit-tests -j N: runs the chosen tests of `files` (two or more),
// `chosen` of each, a file's in a process of its own, bin/unit-tests
// --in-file FILE [FILTER], a job each (tests/jobs.h), N of them at once,
// and prints what a run in one process prints: each file's SKIP and FAIL
// lines whole, in the files' registration order, then the summary. Gives
// the run's exit status. Not threads in this process: the compiler keeps
// its state in globals (the interpreter's, the checker's, LLVM's,
// net.cpp's network gate), and so does the harness (current_test_failed),
// so two tests can't run in one process at once. A file's tests never
// count on another file's having run first.
static int run_files(Arena *a, Array<const char *> files, Array<s64> chosen, const char *filter, s32 workers) {
    if (!lsp_executable_path(a, &file_jobs_self)) {
        fprintf(stderr, "unit-tests: can't find its own executable: " STR_FMT "\n", STR_ARG(os_error_message(a)));
        return 1;
    }
    file_jobs_filter = filter;
#ifndef _WIN32
    // The parent the files' processes must have, for them to end with it
    // (--in-file, in main): with a time limit each is in a process group of
    // its own, which a Ctrl-C in the terminal doesn't reach. On Windows it
    // does, every process on the console getting it, and a killed parent
    // ends them too, the time limit's job killing what is in it when its
    // handle closes (os_run_for), so what they started too. On Linux a
    // program a file's process started with a time limit is in a process
    // group of its own, which the file's process's end doesn't reach: it
    // runs on to its own end, its time limit gone with the file's process,
    // which kept it (os_run_for).
    char pid[32];
    snprintf(pid, sizeof pid, "%lld", (long long)getpid());
    setenv("RIG_UNIT_TESTS_PARENT", pid, 1);
#endif
    Job_List list = {};
    for (s64 i = 0; i < files.count; i++) {
        s64 job = job_add(&list, str(files[i]), "unit tests", file_job, files[i], chosen[i]);
        job_in_pool(&list, job);
    }
    Job_Counts counts = run_jobs(&list, workers, stdout, nullptr, nullptr, nullptr);
    job_list_free(&list);
    return print_summary(counts.passed, counts.failed, counts.skipped, counts.pending);
}

// --interpret's command line, and its exit status: interpret_mode.cpp,
// after main, runs on the thread os_run_on_stack starts.
struct Interpret_Mode {
    int argc;
    char **argv;
    int status;
};
static void interpret_mode(void *data);

// --names's command line, and its exit status: names_mode.cpp, after main,
// runs on the thread os_run_on_stack starts.
struct Names_Mode {
    int argc;
    char **argv;
    int status;
};
static void names_mode(void *data);

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "--self-test") == 0) return self_test();
    if (argc >= 2 && strcmp(argv[1], "--interpret") == 0) {
        // On the compiler's stack, as rig works: lexing, parsing and
        // checking recurse. Before helper_mode, which makes stdout and
        // stderr binary: the program writes in text mode here, as the
        // compiled program does, so the runner compares the two alike.
        Interpret_Mode mode = {argc, argv, 1};
        if (!os_run_on_stack(RIG_STACK_SIZE, interpret_mode, &mode)) {
            Arena a = arena_make();
            fprintf(stderr, "unit-tests: can't start the interpreter's thread: " STR_FMT "\n",
                    STR_ARG(os_error_message(&a)));
            arena_free(&a);
            return 1;
        }
        os_end_if_c_was_left(mode.status);
        return mode.status;
    }
    if (argc >= 2 && strcmp(argv[1], "--names") == 0) {
#ifdef _WIN32
        // Before helper_mode, which would take --names for a helper it
        // doesn't know, so binary here as there: a dump's lines end with
        // \n alone.
        _setmode(_fileno(stdout), _O_BINARY);
        _setmode(_fileno(stderr), _O_BINARY);
#endif
        // On the compiler's stack, as rig check works: checking recurses.
        Names_Mode mode = {argc, argv, 1};
        if (!os_run_on_stack(RIG_STACK_SIZE, names_mode, &mode)) {
            Arena a = arena_make();
            fprintf(stderr, "unit-tests: can't start the checker's thread: " STR_FMT "\n",
                    STR_ARG(os_error_message(&a)));
            arena_free(&a);
            return 1;
        }
        os_end_if_c_was_left(mode.status);
        return mode.status;
    }
#ifndef _WIN32
    // Not a helper's --word: the word rig lsp gives the checker it starts.
    if (argc == 2 && strcmp(argv[1], "lsp-check") == 0) return lsp_check_stand_in();
#endif
    if (argc >= 2 && strcmp(argv[1], "--in-file") == 0) {
        // --in-file FILE [FILTER]: a file's process of bin/unit-tests -j
        // (run_files). Its stdout unbuffered, as stderr is, so what it
        // prints reaches the pipe the two share in the order written, a
        // check's failure before its test's FAIL line. Its last line is
        // its counts, for the parent to add.
        if (argc < 3) {
            fprintf(stderr, "usage: unit-tests --in-file FILE [FILTER]\n");
            return 2;
        }
#ifndef _WIN32
        // It ends when its parent does, however that ends (a Ctrl-C, a
        // SIGKILL), rather than run its file to the end with nobody to read
        // it: the parent's pid is RIG_UNIT_TESTS_PARENT (run_files; else the
        // one it has now), and one it no longer has is gone already. The
        // variable is taken away at once, so an --in-file run a test starts
        // (test_harness.cpp's) doesn't take this process's parent for its
        // own.
        const char *named = getenv("RIG_UNIT_TESTS_PARENT");
        pid_t parent = named && *named ? (pid_t)strtoll(named, nullptr, 10) : getppid();
        in_file_named_parent = named && *named ? strtoll(named, nullptr, 10) : 0;
        unsetenv("RIG_UNIT_TESTS_PARENT");
        if (!os_signal_when_parent_ends(SIGKILL) || getppid() != parent) return 1;
#endif
        setvbuf(stdout, nullptr, _IONBF, 0);
        if (!unit_pending_check(false)) return 2;
        Test_Run run = {argc >= 4 ? argv[3] : "", argv[2], 0, 0, 0, 0};
        if (!run_tests_here(&run)) return 1;
        printf("in-file: %d passed, %d failed, %d skipped", run.passed, run.failed, run.skipped);
        if (run.pending) printf(", %d pending", run.pending);
        printf("\n");
        return run.failed ? 1 : 0;
    }
    // Not --jobs, which helper_mode would take for a helper it doesn't
    // know, making stdout binary first.
    if (argc >= 2 && strncmp(argv[1], "--", 2) == 0 && strcmp(argv[1], "--jobs") != 0) {
        int status = helper_mode(argc, argv);
        if (status >= 0) return status;
    }

    // -j N or --jobs N, how many test files' processes run at once, as many
    // as the machine has processors by default; and the filter, the first
    // word that isn't one ("": every test).
    Arena a = arena_make();
    Array<String> args = os_arguments(&a, argc, argv);
    s32 workers = lsp_processor_count();
    const char *filter = nullptr;
    for (s64 i = 1; i < args.count;) {
        String why = {};
        if (jobs_option(&a, args, &i, &workers, &why)) {
            if (why.count) {
                fprintf(stderr, "bin/unit-tests: " STR_FMT "\n", STR_ARG(why));
                arena_free(&a);
                return 2;
            }
            continue;
        }
        if (!filter) filter = string_cstr(&a, args[i]);
        i++;
    }
    array_free(&args);
    if (!filter) filter = "";

    // The files with chosen tests, in the order their tests registered,
    // and how many each has.
    Array<const char *> files = {};
    Array<s64> chosen = {};
    for (int i = 0; i < test_case_count; i++) {
        if (!test_chosen(&test_cases[i], filter)) continue;
        s64 listed = -1;
        for (s64 f = 0; f < files.count && listed < 0; f++) {
            if (strcmp(files[f], test_cases[i].file) == 0) listed = f;
        }
        if (listed < 0) {
            array_add(&files, test_cases[i].file);
            array_add(&chosen, (s64)0);
            listed = files.count - 1;
        }
        chosen[listed]++;
    }
    // A filter that chooses no test is refused, as -j's wrong number is:
    // likelier a typo than a run of nothing, whose "0 passed, 0 failed"
    // would read as a pass. --in-file, above, is left as it was: a file
    // none of whose tests match runs none, and passes.
    if (!files.count && filter[0]) {
        // A test whose name contains the filter, none chosen, is one of
        // --self-test's deliberate failures, which no other run chooses:
        // that is said, as the test does exist.
        bool deliberate = false;
        for (int i = 0; i < test_case_count && !deliberate; i++) {
            deliberate = strstr(test_cases[i].name, filter) != nullptr;
        }
        if (deliberate) {
            fprintf(stderr, "bin/unit-tests: only --self-test's deliberate failures have '%s' in their names\n", filter);
        } else {
            fprintf(stderr, "bin/unit-tests: no test's name or file contains '%s'\n", filter);
        }
        array_free(&files);
        array_free(&chosen);
        arena_free(&a);
        return 2;
    }
    int status = 0;
    if (!unit_pending_check(true)) {
        status = 2;
    } else if (workers > 1 && files.count > 1) {
        status = run_files(&a, files, chosen, filter, workers);
    } else {
        // -j 1, or a file or none chosen: in this process, as before -j.
        Test_Run run = {filter, nullptr, 0, 0, 0, 0};
        status = run_tests_here(&run) ? print_summary(run.passed, run.failed, run.skipped, run.pending) : 1;
    }
    array_free(&files);
    array_free(&chosen);
    arena_free(&a);
    return status;
}

// The --interpret mode.
#include "interpret_mode.cpp"

// The --names mode.
#include "names_mode.cpp"

// The writer of the tests' archives.
#include "../archive_writer.cpp"

// The test files.
#include "test_harness.cpp"
#include "test_pending.cpp"
#include "test_base.cpp"
#include "test_os.cpp"
// After test_os.cpp, for its variable_save, and before every file whose
// tests call net_permit (test_package.cpp): network_refused_unless_permitted
// needs the gate still closed.
#include "test_net.cpp"
#include "test_diag.cpp"
#include "test_tokens.cpp"
#include "test_lexer.cpp"
#include "test_ast.cpp"
#include "helpers.cpp"
#include "test_parser.cpp"
#include "test_load.cpp"
#include "test_checker.cpp"
#include "test_names.cpp"
#include "test_ir.cpp"
// After test_load.cpp, for its project helpers.
#include "test_test_build.cpp"
#include "test_c_abi.cpp"
#include "test_llvm.cpp"
#include "test_link.cpp"
#include "test_build_report.cpp"
#include "test_grammar.cpp"
#include "test_version.cpp"
#include "test_interp.cpp"
#include "test_run.cpp"
#include "test_compiler_module.cpp"
#include "test_archive.cpp"
#include "test_cache.cpp"
#include "test_package.cpp"
#include "test_library.cpp"
// After test_library.cpp: its tests of choosing libraries write the
// library files that one makes.
#include "test_driver.cpp"
#include "test_bindings.cpp"
// After test_bindings.cpp: its bindings_test_directory, for the headers.
#include "test_bindings_clang.cpp"
#include "test_json.cpp"
#include "test_lsp_os.cpp"
#include "test_lsp_text.cpp"
#include "test_lsp_index.cpp"
#include "test_lsp.cpp"
#include "test_lsp_programs.cpp"
#include "test_lsp_checks.cpp"
#include "test_lsp_diagnostics.cpp"
#include "test_lsp_navigation.cpp"
#include "test_lsp_completion.cpp"
#include "test_lsp_check.cpp"
// After test_lsp_check.cpp: its lsp_check_index_of and index_test_file.
#include "test_lsp_rename.cpp"
#include "test_jobs.cpp"
