// test_os.cpp: the operating system layer (issue #4). The process tests run
// this same program, bin/unit-tests, with the helper flags of unit.cpp
// (--echo-args, --echo-crt-args, --echo-stdin, --cwd, --fail-with,
// --interleave, --spam, --sleep, --close-and-sleep, --spawn-sleeper,
// --touch-reserved, --crash-after-two-hooks, --c-call-keeps-errors,
// --error-mode, --print-variable, and --lsp-child's signals; test_interp.cpp runs
// --console-capture). The runners and os_error_message are tested on
// several threads at once too (issue #334), with lsp_os.h's threads and
// lock.

#include "test.h"

#include "../../src/lsp_os.h"

#include <time.h>  // time(), for the timeouts
#ifndef _WIN32
#include <errno.h>         // errno, EAGAIN, EEXIST, EISDIR, EINVAL, ENOENT, ENOMEM (mincore's), ENOTDIR
#include <fcntl.h>         // O_WRONLY, for the crash hook's child
#include <signal.h>        // SIGSEGV and SIGBUS, the touched reservation's death; os_run_on_stack's signal masks
#include <spawn.h>         // posix_spawn, for the crash hook's child
#include <stdlib.h>        // realpath, setenv, unsetenv
#include <sys/mman.h>      // mincore
#include <sys/resource.h>  // getrlimit, setrlimit, for a deep tree's removal
#include <sys/stat.h>      // mkfifo
#include <sys/wait.h>      // waitpid, WIFSIGNALED and WTERMSIG, for the crash hook's child
#include <unistd.h>        // symlink, unlink, sysconf, getpid
#endif

#ifdef _WIN32
#define SEPARATOR '\\'
#else
#define SEPARATOR '/'
#endif

// The system's reason for an error (an errno on Linux, a GetLastError()
// code on Windows) as os_error_message gives it, to check that a failing
// os_ function remembered its own: strerror's text on Linux; on Windows the
// system's message, in the user's language, without the ".\r\n" it ends
// with.
static const char *reason(Arena *a, u32 error) {
#ifdef _WIN32
    wchar_t message[512];
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, message,
                             512, nullptr);
    while (n > 0 && (message[n - 1] == L'\r' || message[n - 1] == L'\n' || message[n - 1] == L'.')) n--;
    int count = n ? WideCharToMultiByte(CP_UTF8, 0, message, (int)n, nullptr, 0, nullptr, nullptr) : 0;
    char *text = arena_new_array<char>(a, count + 1);
    if (count) WideCharToMultiByte(CP_UTF8, 0, message, (int)n, text, count, nullptr, nullptr);
    text[count] = 0;
    return text;
#else
    (void)a;
    return strerror((int)error);
#endif
}

static String unit_tests_path(Arena *a) {
#ifdef _WIN32
    return string_printf(a, STR_FMT "\\unit-tests.exe", STR_ARG(os_executable_directory(a)));
#else
    return string_printf(a, STR_FMT "/unit-tests", STR_ARG(os_executable_directory(a)));
#endif
}

// An environment variable as it was before a test changed it, to be put
// back: whether it was set, and its value (UTF-8).
struct Saved_Variable {
    const char *name;
    bool set;
    String value;
};

static Saved_Variable variable_save(Arena *a, const char *name) {
    Saved_Variable saved = {name, false, {}};
    saved.set = os_environment(a, str(name), &saved.value);
    return saved;
}

// Sets environment variable `name` to `value`, UTF-8 (on Windows in UTF-16,
// as os_environment reads it), or unsets it when `value` is null.
static void variable_set(Arena *a, const char *name, const char *value) {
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

static void variable_restore(Arena *a, Saved_Variable saved) {
    variable_set(a, saved.name, saved.set ? string_cstr(a, saved.value) : nullptr);
}

TEST(os_run_passes_arguments_unchanged) {
    // Each of these is mangled by some naive way of building a Windows
    // command line: spaces, quotes, backslashes before a quote or at the end,
    // an empty argument.
    const char *args[] = {"plain", "with space", "quote\"inside", "trailing\\", "C:\\Program Files\\x\\",
                          "", "a\\\\\"b", "tab\there"};
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--echo-args"));
    for (const char *arg : args) array_add(&argv, str(arg));

    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
    CHECK_EQ(result.exit_code, 0);
    String expected = {};
    for (const char *arg : args) expected = string_printf(&a, STR_FMT "[%s]\n", STR_ARG(expected), arg);
    CHECK_STR(result.out, string_cstr(&a, expected));
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_captures_exit_code_and_stderr) {
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--fail-with"));
    array_add(&argv, str("7"));
    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
    CHECK_EQ(result.exit_code, 7);
    CHECK_STR(result.err, "oops\n");
    CHECK_STR(result.out, "");
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_merged_puts_both_streams_in_one_pipe) {
    // As `2>&1`: stdout and stderr are one pipe, so what the program wrote
    // to either is in out, in the order it wrote it, and err is empty.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--interleave"));
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 30, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK(!result.timed_out);
    CHECK_STR(result.out, "out 1\nerr\nout 2\n");
    CHECK_STR(result.err, "");
    // os_run keeps them apart.
    CHECK(os_run(&a, argv, &result));
    CHECK_STR(result.out, "out 1\nout 2\n");
    CHECK_STR(result.err, "err\n");
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_drains_big_output) {
    // A child writing more than a pipe holds (64 KiB on Linux, 4 KiB to
    // 64 KiB on Windows) to both stdout and stderr blocks forever unless the
    // parent reads both at once.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--spam"));
    array_add(&argv, str("1000000"));
    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK_EQ(result.out.count, 1000000);
    CHECK_EQ(result.err.count, 1000000);
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_takes_a_relative_path_with_forward_slashes) {
    // Either slash works in a path (os.h), argv[0] too; the tests run from
    // the repository's root, as rig build's .build/ does.
    Arena a = arena_make();
#ifdef _WIN32
    String relative = str("bin/unit-tests.exe");
#else
    String relative = str("bin/unit-tests");
#endif
    CHECK(os_file_exists(relative));
    Array<String> argv = {};
    array_add(&argv, relative);
    array_add(&argv, str("--echo-args"));
    array_add(&argv, str("x"));
    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
    CHECK_STR(result.out, "[x]\n");
    array_free(&argv);
    arena_free(&a);
}

TEST(os_arguments_are_utf8) {
    // Paths like C:\Users\João: Windows gives main() its arguments in the
    // ANSI code page, os_arguments gives UTF-8 (the child echoes what
    // os_arguments gave it).
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--echo-args"));
    array_add(&argv, str("a\xC3\xA7\xC3\xA3o"));              // ação
    array_add(&argv, str("\xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x8E\xB8"));  // 日本 🎸
    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
    CHECK_STR(result.out, "[a\xC3\xA7\xC3\xA3o]\n[\xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x8E\xB8]\n");
    array_free(&argv);
    arena_free(&a);
}

#ifdef _WIN32
// The exit status of the program CreateProcessW starts with exactly this
// command line, given in UTF-16, as no argv that os_run quotes can say it
// (test_link.cpp's run_wide), and in *out what it wrote to stdout, byte for
// byte, through .build/NAME.out. -1 when it can't start or hasn't ended
// within a minute (it is then ended).
static s32 run_command_line(Arena *a, const wchar_t *command_line, const char *name, String *out) {
    *out = {};
    os_make_directory(str(".build"));
    String path = string_printf(a, ".build/%s.out", name);
    SECURITY_ATTRIBUTES inherited = {sizeof inherited, nullptr, TRUE};
    HANDLE file = CreateFileW(to_wide(a, path), GENERIC_WRITE, FILE_SHARE_READ, &inherited, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return -1;
    // CreateProcessW may write into the command line it's given.
    u64 length = (u64)wcslen(command_line);
    wchar_t *line = arena_new_array<wchar_t>(a, (s64)length + 1);
    memcpy(line, command_line, (length + 1) * sizeof(wchar_t));
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = file;
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process = {};
    BOOL started = CreateProcessW(nullptr, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process);
    CloseHandle(file);
    if (!started) return -1;
    s32 status = -1;
    if (WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0) {
        DWORD code = 0;
        if (GetExitCodeProcess(process.hProcess, &code)) status = (s32)code;
    } else {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
    }
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    if (!os_read_file(a, path, out)) *out = {};
    return status;
}

// Command-line words that shell32's CommandLineToArgvW and the C runtime
// split differently, and others whose backslashes and quotes are easy to
// get wrong, after a program's name: the arguments the C runtime makes of
// them, each in [ ] on a line of its own. Inside quotes, "" is a quote that
// stays inside them (CommandLineToArgvW ends the quotes there, so it makes
// the first three one, a"b c x"y); 2n+1 backslashes and a quote are n
// backslashes and a quote, and 2n and a quote, n and the quote's own
// meaning; "" alone is an empty argument; a backslash before anything but
// a quote, and one at the end, is a backslash.
static const wchar_t TRICKY_WORDS[] = L" \"a\"\"b\" c \"x\"\"\"y a\\\\\\\"b \"d\\\\\" \"\" e\\f g\\";
static const char TRICKY_ARGUMENTS[] = "[a\"b]\n[c]\n[x\"y]\n[a\\\"b]\n[d\\]\n[]\n[e\\f]\n[g\\]\n";

// "PROGRAM"OPTIONS WORDS: the program's path in quotes, with Windows'
// separators, then the two, each starting with a space.
static const wchar_t *program_command_line(Arena *a, String program, const wchar_t *options, const wchar_t *words) {
    wchar_t *wide_path = to_wide(a, program);
    for (wchar_t *c = wide_path; *c; c++) {
        if (*c == L'/') *c = L'\\';
    }
    s64 length = (s64)(2 + wcslen(wide_path) + wcslen(options) + wcslen(words));
    wchar_t *line = arena_new_array<wchar_t>(a, length + 1);
    wcscpy(line, L"\"");
    wcscat(line, wide_path);
    wcscat(line, L"\"");
    wcscat(line, options);
    wcscat(line, words);
    return line;
}

TEST(os_arguments_split_as_the_c_runtime_splits) {
    // Issue #205: os_arguments gives the words the C runtime splits a
    // command line into, the ones every Rig program gets (spec 10.6), not
    // CommandLineToArgvW's. The child echoes what os_arguments gave it, and
    // then what main's own argv, the C runtime's narrow split, holds: the
    // same, for these ASCII words.
    Arena a = arena_make();
    String program = unit_tests_path(&a);
    String out = {};
    CHECK_EQ(run_command_line(&a, program_command_line(&a, program, L" --echo-args", TRICKY_WORDS), "echo-args", &out),
             0);
    CHECK_STR(out, TRICKY_ARGUMENTS);
    CHECK_EQ(run_command_line(&a, program_command_line(&a, program, L" --echo-crt-args", TRICKY_WORDS), "echo-crt-args",
                              &out),
             0);
    CHECK_STR(out, TRICKY_ARGUMENTS);
    arena_free(&a);
}
#endif

TEST(os_run_in_starts_the_program_in_a_directory) {
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/run-in"));
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--cwd"));
    Process_Result result = {};
    CHECK(os_run_in(&a, argv, str(".build/run-in"), &result));
    String expected = string_printf(&a, STR_FMT "%c.build%crun-in\n", STR_ARG(os_current_directory(&a)), SEPARATOR,
                                    SEPARATOR);
    CHECK_STR(result.out, string_cstr(&a, expected));
    // A relative program path is the caller's, not the new directory's.
#ifdef _WIN32
    argv[0] = str("bin/unit-tests.exe");
#else
    argv[0] = str("bin/unit-tests");
#endif
    CHECK(os_run_in(&a, argv, str(".build/run-in"), &result));
    CHECK_STR(result.out, string_cstr(&a, expected));
    array_free(&argv);
    arena_free(&a);
}

#ifndef _WIN32
TEST(os_current_directory_is_named_as_it_was_reached) {
    // Issue #104: on Linux getcwd() names the current directory with every
    // symlink on the way resolved, but a shell, and VS Code, name it as it
    // was reached, which a shell keeps in $PWD. So os_current_directory is
    // $PWD when that's an absolute name of the same directory (the same
    // device and inode), as LLVM's current_path is, and getcwd()'s name
    // otherwise. Each case runs unit-tests --cwd in a symlink to a
    // directory, with $PWD set for it.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/cwd-real"));
    unlink(".build/cwd-link");
    CHECK(symlink("cwd-real", ".build/cwd-link") == 0);
    char *resolved = realpath(".build/cwd-real", nullptr);
    CHECK(resolved != nullptr);
    String real = string_copy(&a, str(resolved));
    free(resolved);
    String here = os_current_directory(&a);
    String link = string_printf(&a, STR_FMT "/.build/cwd-link", STR_ARG(here));
    const char *saved = getenv("PWD");
    String old_pwd = saved ? string_copy(&a, str(saved)) : String{};

    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--cwd"));
    struct Case {
        String pwd;     // $PWD for unit-tests; {}: none
        String prints;  // the directory it names
    };
    Case cases[] = {
        {link, link},                                         // the symlink, as reached
        {string_printf(&a, STR_FMT "/", STR_ARG(link)), link},  // with a trailing '/'
        {real, real},                                         // the directory itself
        {here, real},                                         // another directory
        {str(".build/cwd-link"), real},                       // not absolute
        {str("/no/such/directory"), real},                    // nowhere
        {{}, real},                                           // no $PWD
    };
    for (Case &c : cases) {
        if (c.pwd.count) {
            setenv("PWD", string_cstr(&a, c.pwd), 1);
        } else {
            unsetenv("PWD");
        }
        Process_Result result = {};
        CHECK(os_run_in(&a, argv, link, &result));
        CHECK_STR(result.out, string_cstr(&a, string_printf(&a, STR_FMT "\n", STR_ARG(c.prints))));
    }
    if (saved) {
        setenv("PWD", string_cstr(&a, old_pwd), 1);
    } else {
        unsetenv("PWD");
    }
    unlink(".build/cwd-link");
    array_free(&argv);
    arena_free(&a);
}
#endif

// os_run_for on unit-tests with a helper flag and a minute to sleep, given
// one second: it must give up and say so well before the minute is up. The
// second it waits also checks os_nanoseconds' unit: a clock counting in
// microseconds, or in the performance counter's raw ticks, would see a
// thousandth or a hundredth of 10^9 go by.
static void check_times_out(const char *flag, bool ended_first = false) {
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str(flag));
    array_add(&argv, str("60"));
    Process_Result result = {};
    time_t start = time(nullptr);
    s64 start_ns = os_nanoseconds();
    CHECK(os_run_for(&a, argv, {}, 1, &result));
    s64 elapsed_ns = os_nanoseconds() - start_ns;
    CHECK(result.timed_out);
    // Whether the program itself had ended when time ran out, another
    // holding its output open (os.h): said on Linux and macOS.
    if (!HOST_IS_WINDOWS) CHECK_EQ(result.ended_first, ended_first);
    CHECK(time(nullptr) - start < 30);
    CHECK(elapsed_ns >= 900000000);
    CHECK(elapsed_ns < 30000000000LL);
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_for_ends_a_program_that_runs_too_long) {
    check_times_out("--sleep");
}

TEST(os_run_for_ends_a_program_that_closed_its_output) {
    // The pipes end at once, but the program runs on.
    check_times_out("--close-and-sleep");
}

TEST(os_run_for_ends_what_the_program_started) {
    // The program ends at once, but a program it started holds the pipes.
    // If that one weren't killed too, the pipes wouldn't end for a minute.
    check_times_out("--spawn-sleeper", true);
}

TEST(os_run_for_lets_a_quick_program_finish) {
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--fail-with"));
    array_add(&argv, str("3"));
    Process_Result result = {};
    result.timed_out = true;  // os_run_for must clear it
    CHECK(os_run_for(&a, argv, {}, 30, &result));
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 3);
    CHECK_STR(result.err, "oops\n");
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_with_input_gives_the_program_exactly_those_bytes) {
    // A "\r\n" and a zero byte arrive as they are: neither end translates
    // text (os_read_stdin reads in binary mode on Windows).
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--echo-stdin"));
    String input = str("a\r\nb\0c\n");
    input.count = 7;  // the zero byte too
    Process_Result result = {};
    CHECK(os_run_with_input(&a, argv, {}, 30, input, &result));
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 0);
    CHECK_EQ(result.out.count, 7);
    CHECK(string_eq(result.out, input));
    CHECK_STR(result.err, "");
    // No input: stdin is empty, as os_run_for's.
    CHECK(os_run_with_input(&a, argv, {}, 30, {}, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, "");
    array_free(&argv);
    arena_free(&a);
}

// More than a pipe holds (64 KiB on Linux, 4 KiB to 64 KiB on Windows): the
// input has to be written while the output is read, or the two programs
// wait on each other.
static String big_input(Arena *a, s64 n) {
    u8 *data = (u8 *)arena_alloc(a, (u64)n, 1);
    for (s64 i = 0; i < n; i++) data[i] = (u8)('a' + i % 26);
    return {data, n};
}

TEST(os_run_with_input_writes_and_reads_at_once) {
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--echo-stdin"));
    String input = big_input(&a, 1000000);
    Process_Result result = {};
    CHECK(os_run_with_input(&a, argv, {}, 30, input, &result));
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 0);
    CHECK_EQ(result.out.count, input.count);
    CHECK(string_eq(result.out, input));
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_with_input_survives_a_program_that_never_reads_it) {
    // The program ends with most of the input unread: writing the rest
    // fails (on Linux with SIGPIPE, which by default would end the caller),
    // and must neither hang nor end this program.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--fail-with"));
    array_add(&argv, str("5"));
    Process_Result result = {};
    CHECK(os_run_with_input(&a, argv, {}, 30, big_input(&a, 1000000), &result));
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 5);
    CHECK_STR(result.err, "oops\n");
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_with_stdin_open_keeps_a_reader_waiting) {
    // A program that reads its stdin never sees its end, and is killed
    // when its time is up; one that doesn't read it ends as it would.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--echo-stdin"));
    Process_Result result = {};
    time_t start = time(nullptr);
    CHECK(os_run_with_stdin_open(&a, argv, {}, 1, &result));
    CHECK(result.timed_out);
    CHECK(time(nullptr) - start < 30);
    argv[1] = str("--fail-with");
    array_add(&argv, str("5"));
    CHECK(os_run_with_stdin_open(&a, argv, {}, 30, &result));
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 5);
    CHECK_STR(result.err, "oops\n");
    array_free(&argv);
    arena_free(&a);
}

TEST(os_run_reports_missing_program) {
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, str("does-not-exist-rig"));
    Process_Result result = {};
    CHECK(!os_run(&a, argv, &result));
    array_free(&argv);
    arena_free(&a);
}

// unit-tests FLAG [ARG], in the arena.
static Array<String> helper_argv(Arena *a, const char *flag, const char *arg = nullptr) {
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(a));
    array_add(&argv, str(flag));
    if (arg) array_add(&argv, str(arg));
    return argv;
}

// One of the runs os_run_at_once starts, on a thread of its own: what it
// runs, with `input` on its stdin (none: os_run_for's empty stdin), and
// `change_count` changes to its environment, which its thread gives
// os_child_environment (none: this process's), and what came back, in its
// own arena. The checks are the test's, on its own thread, once every run
// has ended, since the harness's aren't made for other threads.
struct Os_Run {
    Array<String> argv;
    String input;
    const Os_Variable *changes;
    s64 change_count;
    Lsp_Lock *lock;
    s32 *finished;
    Arena arena;
    bool ran;  // os_run_with_input gave true
    Process_Result result;
    s64 took;  // milliseconds
    // (Linux) after the run, whether SIGPIPE was left blocked on this
    // thread, or waiting on it: the run blocks it while it writes the
    // input, and must give the thread its mask back with none pending.
    bool pipe_blocked;
    bool pipe_pending;
};

static void os_run_on_thread(void *data) {
    Os_Run *run = (Os_Run *)data;
    s64 start = lsp_milliseconds();
    os_child_environment(run->changes, run->change_count);
    run->ran = os_run_with_input(&run->arena, run->argv, {}, 30, run->input, &run->result);
    os_child_environment(nullptr, 0);
    run->took = lsp_milliseconds() - start;
#ifndef _WIN32
    sigset_t blocked, pending;
    pthread_sigmask(SIG_BLOCK, nullptr, &blocked);
    sigpending(&pending);
    run->pipe_blocked = sigismember(&blocked, SIGPIPE);
    run->pipe_pending = sigismember(&pending, SIGPIPE);
#endif
    lsp_lock(run->lock);
    (*run->finished)++;
    lsp_wake(run->lock);
    lsp_unlock(run->lock);
}

// Starts each of `runs` on a thread of its own, one after the other with
// nothing in between, so they run at once, and waits until every one has
// ended. Each run's arena is made here; the caller frees it.
static void os_run_at_once(Os_Run *runs, s32 count) {
    Lsp_Lock *lock = lsp_lock_make();
    s32 finished = 0, started = 0;
    for (s32 i = 0; i < count; i++) {
        runs[i].lock = lock;
        runs[i].finished = &finished;
        runs[i].arena = arena_make();
    }
    for (s32 i = 0; i < count; i++) {
        bool running = lsp_thread_start(os_run_on_thread, &runs[i]);
        CHECK(running);
        if (running) started++;
    }
    // In steps, as lsp_child_eight_at_once waits.
    lsp_lock(lock);
    while (finished < started) lsp_wait(lock, 100);
    lsp_unlock(lock);
    lsp_lock_free(lock);
}

TEST(os_run_eight_at_once) {
    // Started together, each program must hold only its own pipes: the
    // sleeper, started while another run's pipes were open, would hold
    // them too, and that run's output (or its input's end) wouldn't come
    // until the sleeper's 3 seconds were up. Five rounds, so a leak shows
    // even when one round's threads happen to start apart.
    Arena a = arena_make();
    for (s32 round = 0; round < 5; round++) {
        Os_Run runs[8] = {};
        for (s32 i = 0; i < 8; i++) {
            runs[i].argv = i == 0 ? helper_argv(&a, "--sleep", "3") : helper_argv(&a, "--echo-stdin");
            runs[i].input = i == 0 ? String{} : str("hello");
        }
        os_run_at_once(runs, 8);
        CHECK(runs[0].ran);
        CHECK(!runs[0].result.timed_out);
        CHECK_EQ(runs[0].result.exit_code, 0);
        for (s32 i = 1; i < 8; i++) {
            CHECK(runs[i].ran);
            CHECK_EQ(runs[i].result.exit_code, 0);
            CHECK_STR(runs[i].result.out, "hello");
            CHECK(runs[i].took < 2000);
            if (runs[i].took >= 2000) {
                fprintf(stderr, "  round %d, run %d took %lld ms\n", round, i, (long long)runs[i].took);
            }
        }
        for (Os_Run &run : runs) {
            array_free(&run.argv);
            arena_free(&run.arena);
        }
    }
    arena_free(&a);
}

#ifndef _WIN32
TEST(os_run_with_input_on_threads) {
    // Four threads write 8 MiB each to a program that never reads it, at
    // once, in a process where SIGPIPE has its default action, which would
    // end it: each write fails with EPIPE instead, the process lives, and
    // each run ends as its program did, its thread given back its signal
    // mask, SIGPIPE unblocked and not pending. Were SIGPIPE ignored for
    // the whole process while one thread wrote, another could put its
    // default back meanwhile, so twenty rounds. The action is put back for
    // the other tests.
    struct sigaction default_action = {}, action_before = {};
    default_action.sa_handler = SIG_DFL;
    sigaction(SIGPIPE, &default_action, &action_before);
    Arena a = arena_make();
    String input = big_input(&a, 8 * 1024 * 1024);
    for (s32 round = 0; round < 20; round++) {
        Os_Run runs[4] = {};
        for (Os_Run &run : runs) {
            run.argv = helper_argv(&a, "--fail-with", "3");
            run.input = input;
        }
        os_run_at_once(runs, 4);
        for (Os_Run &run : runs) {
            CHECK(run.ran);
            CHECK(!run.result.timed_out);
            CHECK_EQ(run.result.exit_code, 3);
            CHECK_STR(run.result.err, "oops\n");
            CHECK(!run.pipe_blocked);
            CHECK(!run.pipe_pending);
            array_free(&run.argv);
            arena_free(&run.arena);
        }
    }
    sigaction(SIGPIPE, &action_before, nullptr);
    arena_free(&a);
}

TEST(os_run_gives_sigpipe_back) {
    // The caller may ignore SIGPIPE (bin/run-tests does), and its thread
    // may have it blocked; the program starts with neither, so one that
    // writes to a closed pipe ends as it would anywhere else. Both are put
    // back for the other tests.
    struct sigaction ignore = {}, action_before = {};
    ignore.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &ignore, &action_before);
    sigset_t pipe_signal, mask_before;
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_signal, &mask_before);
    Arena a = arena_make();
    Array<String> argv = helper_argv(&a, "--lsp-child", "signals");
    Process_Result result = {};
    bool ran = os_run_for(&a, argv, {}, 30, &result);
    pthread_sigmask(SIG_SETMASK, &mask_before, nullptr);
    sigaction(SIGPIPE, &action_before, nullptr);
    CHECK(ran);
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, "SIGPIPE not blocked, default\n");
    array_free(&argv);
    arena_free(&a);
}
#endif

// os_error_message_is_the_threads_own's other thread: it fails, then waits
// for the test's thread to fail too (step 2), and only then reads its own
// reason, in its own arena.
struct Failing_Thread {
    Lsp_Lock *lock;
    s32 step;  // 1: it failed; 2: the test's thread failed; 3: it read its reason
    Arena arena;
    bool failed;
    String message;
};

static void fail_and_wait(void *data) {
    Failing_Thread *thread = (Failing_Thread *)data;
    String text = {};
    thread->failed = !os_read_file(&thread->arena, str(".build/tests/no-such-dir/x"), &text);
    lsp_lock(thread->lock);
    thread->step = 1;
    lsp_wake(thread->lock);
    while (thread->step < 2) lsp_wait(thread->lock, 100);
    lsp_unlock(thread->lock);
    String message = os_error_message(&thread->arena);
    lsp_lock(thread->lock);
    thread->message = message;
    thread->step = 3;
    lsp_wake(thread->lock);
    lsp_unlock(thread->lock);
}

TEST(os_error_message_is_the_threads_own) {
    // Two threads fail, one after the other, for different reasons: each
    // one's os_error_message is its own failure's, not the last one in the
    // process. The other thread's file is missing, with its directory; the
    // test's directory is a file already.
#ifdef _WIN32
    const u32 MISSING = ERROR_PATH_NOT_FOUND, NOT_A_DIRECTORY = ERROR_DIRECTORY;
#else
    const u32 MISSING = ENOENT, NOT_A_DIRECTORY = ENOTDIR;
#endif
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    CHECK(os_make_directory(str(".build/tests/thread_error")));
    CHECK(os_write_file(str(".build/tests/thread_error/file"), str("not a directory\n")));
    Failing_Thread thread = {lsp_lock_make(), 0, arena_make(), false, {}};
    bool running = lsp_thread_start(fail_and_wait, &thread);
    CHECK(running);
    if (running) {
        lsp_lock(thread.lock);
        while (thread.step < 1) lsp_wait(thread.lock, 100);
        lsp_unlock(thread.lock);
        CHECK(!os_make_directory(str(".build/tests/thread_error/file")));
        lsp_lock(thread.lock);
        thread.step = 2;
        lsp_wake(thread.lock);
        while (thread.step < 3) lsp_wait(thread.lock, 100);
        lsp_unlock(thread.lock);
        CHECK(thread.failed);
        CHECK_STR(thread.message, reason(&a, MISSING));
        CHECK_STR(os_error_message(&a), reason(&a, NOT_A_DIRECTORY));
    }
    lsp_lock_free(thread.lock);
    arena_free(&thread.arena);
    arena_free(&a);
}

#ifdef _WIN32
TEST(os_run_for_child_has_no_error_reporting) {
    // A program run with a time limit that crashes ends at once, with no
    // Windows Error Reporting, whatever this process's error mode is when
    // it starts, which it inherits: here none (0x0), put back after. Its
    // job has JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION, which the mode
    // doesn't show.
    Arena a = arena_make();
    Array<String> argv = helper_argv(&a, "--error-mode");
    Process_Result result = {};
    UINT mode_before = SetErrorMode(0);
    bool ran = os_run_for(&a, argv, {}, 30, &result);
    SetErrorMode(mode_before);
    CHECK(ran);
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, "0x0, dies on an unhandled exception\n");
    array_free(&argv);
    arena_free(&a);
}
#endif

TEST(os_child_environment_is_the_threads) {
    // Three threads run a program at once, each with its own changes to
    // its programs' environment: RIG_TEST_CHILD is "process" in this
    // process, "one" for the first thread's program, unset for the
    // second's, and as it is for the third's, which gives none. Each sees
    // its own thread's, never another's, and this process's own stays as
    // it was. Five rounds, so the threads overlap.
    Arena a = arena_make();
    Saved_Variable saved = variable_save(&a, "RIG_TEST_CHILD");
    variable_set(&a, "RIG_TEST_CHILD", "process");
    Os_Variable one = {str("RIG_TEST_CHILD"), str("one"), false};
    Os_Variable unset = {str("RIG_TEST_CHILD"), {}, true};
    for (s32 round = 0; round < 5; round++) {
        Os_Run runs[3] = {};
        for (Os_Run &run : runs) run.argv = helper_argv(&a, "--print-variable", "RIG_TEST_CHILD");
        runs[0].changes = &one;
        runs[0].change_count = 1;
        runs[1].changes = &unset;
        runs[1].change_count = 1;
        os_run_at_once(runs, 3);
        const char *expected[3] = {"one\n", "(unset)\n", "process\n"};
        for (s32 i = 0; i < 3; i++) {
            CHECK(runs[i].ran);
            CHECK_EQ(runs[i].result.exit_code, 0);
            CHECK_STR(runs[i].result.out, expected[i]);
            array_free(&runs[i].argv);
            arena_free(&runs[i].arena);
        }
    }
    String value = {};
    CHECK(os_environment(&a, str("RIG_TEST_CHILD"), &value));
    CHECK_STR(value, "process");
    variable_restore(&a, saved);
    arena_free(&a);
}

TEST(os_child_environment_unsets) {
    // A variable this process has, unset for the program, as a test takes
    // PATH away from rig: on Windows named in other letters' case, which
    // names the same variable there. Beside it one set to a value outside
    // ASCII, 日本, which comes through whole: on Windows the block is
    // UTF-16. Once the changes are taken back, the next program gets this
    // process's environment as it is.
    Arena a = arena_make();
    Saved_Variable saved = variable_save(&a, "RIG_TEST_CHILD");
    Saved_Variable saved_utf8 = variable_save(&a, "RIG_TEST_CHILD_UTF8");
    variable_set(&a, "RIG_TEST_CHILD", "process");
    variable_set(&a, "RIG_TEST_CHILD_UTF8", nullptr);
#ifdef _WIN32
    String unset_name = str("rig_test_child");
#else
    String unset_name = str("RIG_TEST_CHILD");
#endif
    Os_Variable changes[2] = {{unset_name, {}, true},
                              {str("RIG_TEST_CHILD_UTF8"), str("\xE6\x97\xA5\xE6\x9C\xAC"), false}};  // 日本
    Array<String> argv = helper_argv(&a, "--print-variable", "RIG_TEST_CHILD");
    array_add(&argv, str("RIG_TEST_CHILD_UTF8"));
    Process_Result changed = {}, unchanged = {};
    os_child_environment(changes, 2);
    bool ran_changed = os_run_for(&a, argv, {}, 30, &changed);
    os_child_environment(nullptr, 0);
    bool ran_unchanged = os_run_for(&a, argv, {}, 30, &unchanged);
    CHECK(ran_changed);
    CHECK_EQ(changed.exit_code, 0);
    CHECK_STR(changed.out, "(unset)\n\xE6\x97\xA5\xE6\x9C\xAC\n");
    CHECK(ran_unchanged);
    CHECK_EQ(unchanged.exit_code, 0);
    CHECK_STR(unchanged.out, "process\n(unset)\n");
    array_free(&argv);
    variable_restore(&a, saved);
    variable_restore(&a, saved_utf8);
    arena_free(&a);
}

TEST(os_files_round_trip) {
    Arena a = arena_make();
    CHECK(os_make_directory(str(".build")));
    CHECK(os_make_directory(str(".build/os-test")));
    CHECK(os_make_directory(str(".build/os-test")));  // already there: still true
    String data = str("a\r\nb\0c");
    data.count = 6;  // the zero byte too
    CHECK(os_write_file(str(".build/os-test/file.bin"), data));
    CHECK(os_file_exists(str(".build/os-test/file.bin")));
    String back = {};
    CHECK(os_read_file(&a, str(".build/os-test/file.bin"), &back));
    CHECK_EQ(back.count, 6);
    CHECK(string_eq(back, data));

    CHECK(os_write_file(str(".build/os-test/a.txt"), str("")));
    Array<String> names = {};
    CHECK(os_list_directory(&a, str(".build/os-test"), &names));
    CHECK_EQ(names.count, 2);
    if (names.count == 2) {
        CHECK_STR(names[0], "a.txt");  // sorted
        CHECK_STR(names[1], "file.bin");
    }
    array_free(&names);
    arena_free(&a);
}

// os_read_file_parts' `take` for the test below: counts the parts and their
// bytes, and stops the reading after `stop_after` parts.
struct Parts_Read {
    s64 parts, bytes, stop_after;
};

static bool count_part(void *context, String part) {
    Parts_Read *read = (Parts_Read *)context;
    read->parts++;
    read->bytes += part.count;
    return read->parts < read->stop_after;
}

TEST(os_read_file_parts_stops_when_take_says_so) {
    // A file of two parts, 1 MiB and 10 bytes: read to its end, both are
    // given; stopped after the first, the second never is, and the call is
    // still a success.
    Arena a = arena_make();
    CHECK(os_make_directories(str(".build/tests/file_parts")));
    s64 size = ((s64)1 << 20) + 10;
    u8 *bytes = arena_new_array<u8>(&a, size);
    memset(bytes, 'x', (size_t)size);
    String path = str(".build/tests/file_parts/big.bin");
    CHECK(os_write_file(path, {bytes, size}));
    Parts_Read all = {0, 0, 100};
    CHECK(os_read_file_parts(path, count_part, &all));
    CHECK_EQ(all.parts, 2);
    CHECK_EQ(all.bytes, size);
    Parts_Read first = {0, 0, 1};
    CHECK(os_read_file_parts(path, count_part, &first));
    CHECK_EQ(first.parts, 1);
    CHECK_EQ(first.bytes, (s64)1 << 20);
    arena_free(&a);
}

// Whether two of os_file_id's ids are one file's.
static bool same_file_id(const u64 x[3], const u64 y[3]) {
    return x[0] == y[0] && x[1] == y[1] && x[2] == y[2];
}

TEST(os_file_id_sees_one_file_under_two_names) {
    // #load reads each file once, however it's named (issue #112): a file's
    // id is the same whatever path reaches it, and another file's differs.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    CHECK(os_make_directory(str(".build/tests/file_id")));
    CHECK(os_write_file(str(".build/tests/file_id/a.rig"), str("main :: () {}\n")));
    CHECK(os_write_file(str(".build/tests/file_id/b.rig"), str("main :: () {}\n")));
    u64 id[3] = {}, same[3] = {}, other[3] = {};
    CHECK(os_file_id(str(".build/tests/file_id/a.rig"), id));
    CHECK(os_file_id(str(".build/tests/file_id/../file_id/a.rig"), same));
    CHECK(same_file_id(id, same));
    // b.rig has the same bytes, but it's another file.
    CHECK(os_file_id(str(".build/tests/file_id/b.rig"), other));
    CHECK(!same_file_id(id, other));
    // Each failure's own reason: a.rig/x.rig's, where a.rig isn't a
    // directory, then missing.rig's, so the first's can't pass for it.
#ifdef _WIN32
    const u32 NOT_A_DIRECTORY = ERROR_PATH_NOT_FOUND, NOT_FOUND = ERROR_FILE_NOT_FOUND;
#else
    const u32 NOT_A_DIRECTORY = ENOTDIR, NOT_FOUND = ENOENT;
#endif
    CHECK(!os_file_id(str(".build/tests/file_id/a.rig/x.rig"), other));
    CHECK_STR(os_error_message(&a), reason(&a, NOT_A_DIRECTORY));
    CHECK(!os_file_id(str(".build/tests/file_id/missing.rig"), other));
    CHECK_STR(os_error_message(&a), reason(&a, NOT_FOUND));
    // A directory has an id too, on both systems, the same under its two
    // names; so a #load naming one is reported once, however it's named.
    u64 directory[3] = {}, directory_too[3] = {};
    CHECK(os_file_id(str(".build/tests/file_id"), directory));
    CHECK(os_file_id(str(".build/tests/file_id/."), directory_too));
    CHECK(same_file_id(directory, directory_too));
    CHECK(!same_file_id(directory, id));
#ifdef _WIN32
    // Windows' names ignore case: A.RIG is a.rig.
    same[0] = same[1] = same[2] = 0;
    CHECK(os_file_id(str(".build/tests/file_id/A.RIG"), same));
    CHECK(same_file_id(id, same));
#else
    // A symbolic link is the file it points at.
    unlink(".build/tests/file_id/link.rig");
    CHECK(symlink("a.rig", ".build/tests/file_id/link.rig") == 0);
    same[0] = same[1] = same[2] = 0;
    CHECK(os_file_id(str(".build/tests/file_id/link.rig"), same));
    CHECK(same_file_id(id, same));
    unlink(".build/tests/file_id/link.rig");
#endif
    arena_free(&a);
}

TEST(os_read_missing_file_fails) {
    Arena a = arena_make();
    String text = {};
    CHECK(!os_read_file(&a, str(".build/no-such-file.rig"), &text));
#ifdef _WIN32
    CHECK_STR(os_error_message(&a), reason(&a, ERROR_FILE_NOT_FOUND));
#else
    CHECK_STR(os_error_message(&a), reason(&a, ENOENT));
#endif
    CHECK(!os_file_exists(str(".build/no-such-file.rig")));
    arena_free(&a);
}

TEST(os_read_file_reads_only_files) {
    // A #load can name what isn't a file (issue #112). A directory isn't
    // read, on every file system: not as the empty file its size says it
    // is on one where an empty directory's size is 0 (btrfs), and with a
    // reason that says it's a directory, not that access is denied. On
    // Linux, a pipe isn't either, nor waited on: opening one to read waits
    // for a writer, so this would hang.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    CHECK(os_make_directory(str(".build/tests/read_only_files")));
    CHECK(os_make_directory(str(".build/tests/read_only_files/d.rig")));
    String text = {};
    CHECK(!os_read_file(&a, str(".build/tests/read_only_files/d.rig"), &text));
#ifdef _WIN32
    CHECK_STR(os_error_message(&a), reason(&a, ERROR_DIRECTORY_NOT_SUPPORTED));
#else
    CHECK_STR(os_error_message(&a), reason(&a, EISDIR));
    unlink(".build/tests/read_only_files/p.rig");
    CHECK(mkfifo(".build/tests/read_only_files/p.rig", 0644) == 0);
    CHECK(!os_read_file(&a, str(".build/tests/read_only_files/p.rig"), &text));
    CHECK_STR(os_error_message(&a), reason(&a, EINVAL));
    unlink(".build/tests/read_only_files/p.rig");
#endif
    arena_free(&a);
}

TEST(os_is_file_takes_only_regular_files) {
    // A project's rig.lock is a regular file (issue #252): a directory of
    // that name, a missing one, and on Linux a pipe, are none.
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    CHECK(os_make_directory(str(".build/tests/is_file")));
    CHECK(os_make_directory(str(".build/tests/is_file/d.lock")));
    CHECK(os_write_file(str(".build/tests/is_file/f.lock"), str("rig.lock 1\n")));
    CHECK(os_is_file(str(".build/tests/is_file/f.lock")));
    CHECK(!os_is_file(str(".build/tests/is_file/d.lock")));
    CHECK(!os_is_file(str(".build/tests/is_file/missing.lock")));
#ifndef _WIN32
    unlink(".build/tests/is_file/p.lock");
    CHECK(mkfifo(".build/tests/is_file/p.lock", 0644) == 0);
    CHECK(!os_is_file(str(".build/tests/is_file/p.lock")));
    unlink(".build/tests/is_file/p.lock");
#endif
    // A symbolic link is followed, on both systems: one to the file is a
    // file, one to the directory or to nothing isn't. Windows makes them
    // only with the privilege, or in developer mode, so without either
    // there's nothing to check there.
    // A run before this one may have left them.
#ifdef _WIN32
    DeleteFileA(".build\\tests\\is_file\\to_f.lock");
    RemoveDirectoryA(".build\\tests\\is_file\\to_d.lock");
    DeleteFileA(".build\\tests\\is_file\\dangling.lock");
    DWORD unprivileged = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
    bool links = CreateSymbolicLinkA(".build\\tests\\is_file\\to_f.lock", "f.lock", unprivileged) &&
                 CreateSymbolicLinkA(".build\\tests\\is_file\\to_d.lock", "d.lock",
                                     unprivileged | SYMBOLIC_LINK_FLAG_DIRECTORY) &&
                 CreateSymbolicLinkA(".build\\tests\\is_file\\dangling.lock", "missing.lock", unprivileged);
#else
    unlink(".build/tests/is_file/to_f.lock");
    unlink(".build/tests/is_file/to_d.lock");
    unlink(".build/tests/is_file/dangling.lock");
    bool links = symlink("f.lock", ".build/tests/is_file/to_f.lock") == 0 &&
                 symlink("d.lock", ".build/tests/is_file/to_d.lock") == 0 &&
                 symlink("missing.lock", ".build/tests/is_file/dangling.lock") == 0;
    CHECK(links);
#endif
    if (links) {
        CHECK(os_is_file(str(".build/tests/is_file/to_f.lock")));
        CHECK(!os_is_file(str(".build/tests/is_file/to_d.lock")));
        CHECK(!os_is_file(str(".build/tests/is_file/dangling.lock")));
    }
}

TEST(os_file_readable_says_what_os_read_file_says) {
    // rig build's --link files are opened, not read (os_file_readable): a
    // file is readable, an empty one too; one that isn't there, a directory
    // and, on Linux, a pipe (not waited on) aren't, each with the reason
    // os_read_file gives.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    os_make_directory(str(".build/tests/readable"));
    os_make_directory(str(".build/tests/readable/d.o"));
    CHECK(os_write_file(str(".build/tests/readable/a.o"), str("bytes")));
    CHECK(os_write_file(str(".build/tests/readable/empty.o"), str("")));
    CHECK(os_file_readable(str(".build/tests/readable/a.o")));
    CHECK(os_file_readable(str(".build/tests/readable/empty.o")));
    CHECK(!os_file_readable(str(".build/tests/readable/missing.o")));
#ifdef _WIN32
    CHECK_STR(os_error_message(&a), reason(&a, ERROR_FILE_NOT_FOUND));
    CHECK(!os_file_readable(str(".build/tests/readable/d.o")));
    CHECK_STR(os_error_message(&a), reason(&a, ERROR_DIRECTORY_NOT_SUPPORTED));
#else
    CHECK_STR(os_error_message(&a), reason(&a, ENOENT));
    CHECK(!os_file_readable(str(".build/tests/readable/d.o")));
    CHECK_STR(os_error_message(&a), reason(&a, EISDIR));
    unlink(".build/tests/readable/p.o");
    CHECK(mkfifo(".build/tests/readable/p.o", 0644) == 0);
    CHECK(!os_file_readable(str(".build/tests/readable/p.o")));
    CHECK_STR(os_error_message(&a), reason(&a, EINVAL));
    unlink(".build/tests/readable/p.o");
#endif
    arena_free(&a);
}

#ifdef _WIN32
TEST(os_read_file_reads_a_file_open_for_writing) {
    // A file another program holds open for writing, as an editor can, is
    // read all the same, and os_file_id identifies it, as it did before:
    // both opens share writing, and deleting, with that program.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    CHECK(os_write_file(str(".build/tests/open_for_writing.rig"), str("main :: () {}\n")));
    u64 before[3] = {}, during[3] = {};
    CHECK(os_file_id(str(".build/tests/open_for_writing.rig"), before));
    // DELETE too, as some editors' saves hold it: Windows then refuses an
    // open that doesn't share deleting.
    HANDLE writer = CreateFileW(L".build\\tests\\open_for_writing.rig", GENERIC_WRITE | DELETE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(writer != INVALID_HANDLE_VALUE);
    String text = {};
    CHECK(os_read_file(&a, str(".build/tests/open_for_writing.rig"), &text));
    CHECK_STR(text, "main :: () {}\n");
    CHECK(os_file_id(str(".build/tests/open_for_writing.rig"), during));
    CHECK(same_file_id(before, during));
    if (writer != INVALID_HANDLE_VALUE) CloseHandle(writer);
    arena_free(&a);
}
#endif

TEST(os_fold_case_folds_as_the_system_does) {
    // On Windows every letter's case, not only ASCII's: Ä.rig is ä.rig. On
    // Linux, none: they're two files. On macOS, as the volume compares
    // names: on one that ignores case, as macOS's default does, every
    // letter's, as on Windows; on one that doesn't, /dev's, none.
    Arena a = arena_make();
#ifdef __APPLE__
    CHECK(os_make_directories(str(".build/tests/fold_case")));
    String dir = os_real_path(&a, str(".build/tests/fold_case"));
    String upper = os_fold_case(&a, path_join(&a, dir, str("Sub/\xC3\x84.RIG")));
    String lower = os_fold_case(&a, path_join(&a, dir, str("sub/\xC3\xA4.rig")));
    if (os_folds_case(dir)) {
        CHECK_STR(upper, string_cstr(&a, lower));
        CHECK(os_write_file(path_join(&a, dir, str("\xC3\xA4.rig")), str("x")));
        u64 one[3] = {}, two[3] = {};
        CHECK(os_file_id(path_join(&a, dir, str("\xC3\xA4.rig")), one));
        CHECK(os_file_id(path_join(&a, dir, str("\xC3\x84.RIG")), two));
        CHECK(one[0] == two[0] && one[1] == two[1]);
        CHECK_STR(os_fold_case(&a, path_join(&a, dir, str("\xC3\xA4.rig"))),
                  string_cstr(&a, os_fold_case(&a, path_join(&a, dir, str("\xC3\x84.RIG")))));
    } else {
        CHECK(!string_eq(upper, lower));
    }
    CHECK_STR(os_fold_case(&a, str("/dev/Ab")), "/dev/Ab");
    CHECK(os_remove_tree(str(".build/tests/fold_case")));
#else
    String upper = os_fold_case(&a, str("C:/Sub/\xC3\x84.RIG"));
    String lower = os_fold_case(&a, str("c:/sub/\xC3\xA4.rig"));
#ifdef _WIN32
    CHECK_STR(upper, "C:/SUB/\xC3\x84.RIG");
    CHECK_STR(lower, "C:/SUB/\xC3\x84.RIG");
#else
    CHECK_STR(upper, "C:/Sub/\xC3\x84.RIG");
    CHECK_STR(lower, "c:/sub/\xC3\xA4.rig");
#endif
    // Neither changes anything but case.
#ifdef _WIN32
    CHECK_STR(os_fold_case(&a, str("a/b.rig")), "A/B.RIG");
#else
    CHECK_STR(os_fold_case(&a, str("a/b.rig")), "a/b.rig");
#endif
#endif
    CHECK_EQ(os_fold_case(&a, str("")).count, 0);
    arena_free(&a);
}

TEST(os_fold_case_as_folds_as_told) {
    // The text folded as os_fold_case folds a path on a volume that ignores
    // case, or left as it is, whatever volume the text would name.
    Arena a = arena_make();
    CHECK_STR(os_fold_case_as(&a, str("Game"), false), "Game");
#ifdef __linux__
    CHECK_STR(os_fold_case_as(&a, str("Game"), true), "Game");  // Linux has no fold
#else
    CHECK_STR(os_fold_case_as(&a, str("Game"), true), "GAME");
    CHECK_STR(os_fold_case_as(&a, str("\xC3\xA4"), true), "\xC3\x84");  // ä as Ä
#endif
#ifdef __APPLE__
    // The dotless ı, which APFS keeps apart from i, isn't taken for I.
    CHECK(!string_eq(os_fold_case_as(&a, str("\xC4\xB1.rig"), true), os_fold_case_as(&a, str("i.rig"), true)));
#endif
    arena_free(&a);
}

TEST(os_folds_case_asks_the_volume) {
    // Windows ignores a name's case, Linux never does, and on macOS the
    // volume decides: devfs (/dev) is case-sensitive on every Mac, and the
    // build's directory is as its volume is. A path not there yet is as
    // its nearest ancestor that is.
    Arena a = arena_make();
    CHECK(os_make_directories(str(".build/tests/folds_case")));
    String dir = os_real_path(&a, str(".build/tests/folds_case"));
    String later = path_join(&a, dir, str("not/there/yet.rig"));
#ifdef _WIN32
    CHECK(os_folds_case(dir));
    CHECK(os_folds_case(later));
#elif defined(__APPLE__)
    CHECK(!os_folds_case(str("/dev")));
    CHECK(!os_folds_case(str("/dev/Not-There")));
    CHECK_EQ(os_folds_case(dir), pathconf(string_cstr(&a, dir), _PC_CASE_SENSITIVE) == 0);
    CHECK_EQ(os_folds_case(later), os_folds_case(dir));
#else
    CHECK(!os_folds_case(dir));
    CHECK(!os_folds_case(later));
#endif
    CHECK(os_remove_tree(str(".build/tests/folds_case")));
    arena_free(&a);
}

// Issue #253: what the cache needs to install a library's tree (cache.h):
// the kind of an entry, directories with their parents, a rename that never
// replaces, removing a tree, and the process's id.

// Makes `link` a link to the directory `target`, both paths from the
// current directory: on Linux a symbolic link; on Windows a junction, which
// needs no privilege where a symbolic link does (os_is_file's test), made
// by mklink /J, a built-in of cmd's with no program of its own. The target
// is given absolute, so the link reaches it from wherever the link is.
// False when it couldn't be made.
static bool make_directory_link(Arena *a, String link, String target) {
    String absolute = path_absolute(a, os_current_directory(a), target, HOST_IS_WINDOWS);
#ifdef _WIN32
    Array<String> argv = {};
    array_add(&argv, str("cmd"));
    array_add(&argv, str("/c"));
    array_add(&argv, str("mklink"));
    array_add(&argv, str("/J"));
    array_add(&argv, path_absolute(a, os_current_directory(a), link, true));
    array_add(&argv, absolute);
    Process_Result result = {};
    bool made = os_run(a, argv, &result) && result.exit_code == 0;
    array_free(&argv);
    return made;
#else
    return symlink(string_cstr(a, absolute), string_cstr(a, link)) == 0;
#endif
}

TEST(os_file_kind_of_each) {
    // The entry itself, never what a link reaches: the cache refuses a link
    // in a tree, and removing a tree removes a link as a link.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/file_kind")));
    CHECK(os_make_directories(str(".build/tests/file_kind/d")));
    CHECK(os_write_file(str(".build/tests/file_kind/f.rig"), str("x :: 1;\n")));
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/f.rig")), FILE_KIND_FILE);
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/d")), FILE_KIND_DIRECTORY);
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/missing.rig")), FILE_KIND_NONE);
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/f.rig/x.rig")), FILE_KIND_NONE);
    // A link to a directory is a link, not the directory (a junction on
    // Windows).
    CHECK(make_directory_link(&a, str(".build/tests/file_kind/to_d"), str(".build/tests/file_kind/d")));
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/to_d")), FILE_KIND_LINK);
    // A separator at the end doesn't make it the directory it reaches
    // (Linux's lstat would follow it), nor a directory anything else.
    CHECK_EQ(os_file_kind(string_printf(&a, ".build/tests/file_kind/to_d%c", SEPARATOR)), FILE_KIND_LINK);
    CHECK_EQ(os_file_kind(string_printf(&a, ".build/tests/file_kind/d%c", SEPARATOR)), FILE_KIND_DIRECTORY);
#ifdef _WIN32
    // A device is neither a file nor a directory.
    CHECK_EQ(os_file_kind(str("NUL")), FILE_KIND_OTHER);
#else
    // A link to a file, and one to nothing, are links too; a pipe and a
    // device are neither a file nor a directory.
    CHECK(symlink("f.rig", ".build/tests/file_kind/to_f.rig") == 0);
    CHECK(symlink("missing.rig", ".build/tests/file_kind/dangling.rig") == 0);
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/to_f.rig")), FILE_KIND_LINK);
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/dangling.rig")), FILE_KIND_LINK);
    CHECK(mkfifo(".build/tests/file_kind/p", 0644) == 0);
    CHECK_EQ(os_file_kind(str(".build/tests/file_kind/p")), FILE_KIND_OTHER);
    CHECK_EQ(os_file_kind(str("/dev/null")), FILE_KIND_OTHER);
#endif
    CHECK(os_remove_tree(str(".build/tests/file_kind")));
    arena_free(&a);
}

TEST(os_reaches_paths_past_path_max) {
    // A path of 3300 bytes, past macOS's PATH_MAX of 1024 (Linux's 4096 is
    // past it), as a library's files in the cache can be: made, written,
    // read, listed, renamed and removed, the same on every system.
    Arena a = arena_make();
    String top = str(".build/tests/os/long");
    CHECK(os_remove_tree(top));
    String dir = top;
    char segment[100];
    memset(segment, 'd', 99);
    segment[99] = 0;
    while (dir.count < 3200) dir = string_printf(&a, STR_FMT "/%s", STR_ARG(dir), segment);
    String file = string_printf(&a, STR_FMT "/f.txt", STR_ARG(dir));
    CHECK(file.count > 3200);
    CHECK(os_make_directories(dir));
    CHECK(os_write_file(file, str("long\n")));
    CHECK(os_file_kind(file) == FILE_KIND_FILE);
    String read = {};
    CHECK(os_read_file(&a, file, &read));
    CHECK_STR(read, "long\n");
    Array<String> names = {};
    CHECK(os_list_directory(&a, dir, &names));
    CHECK_EQ(names.count, 1);
    if (names.count == 1) CHECK_STR(names[0], "f.txt");
    array_free(&names);
    String moved = string_printf(&a, STR_FMT "x", STR_ARG(dir));
    CHECK(os_rename_directory(dir, moved));
    read = {};
    CHECK(os_read_file(&a, string_printf(&a, STR_FMT "/f.txt", STR_ARG(moved)), &read));
    CHECK_STR(read, "long\n");
#ifndef _WIN32
    // Through a directory that can be searched and not read (0311), as a
    // path short enough is: the last one before a piece of PATH_MAX (1024
    // on macOS) would end, which a path longer than that is opened to.
    s64 cut = 0;
    for (s64 i = 1; i < 1022; i++) {
        if (moved.data[i] == '/') cut = i;
    }
    String middle = string_slice(moved, 0, cut);
    CHECK(chmod(string_cstr(&a, middle), 0311) == 0);
    read = {};
    CHECK(os_read_file(&a, string_printf(&a, STR_FMT "/f.txt", STR_ARG(moved)), &read));
    CHECK_STR(read, "long\n");
    CHECK(os_folds_case(string_printf(&a, STR_FMT "/f.txt", STR_ARG(moved))) == os_folds_case(top));
    CHECK(chmod(string_cstr(&a, middle), 0755) == 0);
    // Absolute, with "//" across the place a piece is cut (1022 bytes in)
    // and a ".." piece past it.
    String absolute = os_real_path(&a, top);
    String spaced = absolute;
    while (spaced.count < 1021) spaced = string_printf(&a, STR_FMT "/e", STR_ARG(spaced));
    String deep = string_printf(&a, STR_FMT "//%s", STR_ARG(spaced), segment);
    String twice = string_printf(&a, STR_FMT "/%s/%s/%s", STR_ARG(deep), segment, segment, segment);
    CHECK(os_make_directories(twice));
    String back = string_printf(&a, STR_FMT "/../g.txt", STR_ARG(twice));
    CHECK(back.count > 1024);
    CHECK(os_write_file(back, str("back\n")));
    read = {};
    CHECK(os_read_file(&a, string_printf(&a, STR_FMT "/%s/%s/g.txt", STR_ARG(deep), segment, segment), &read));
    CHECK_STR(read, "back\n");
#endif
    CHECK(os_remove_tree(top));
    CHECK(os_file_kind(top) == FILE_KIND_NONE);
    arena_free(&a);
}

#ifndef _WIN32
TEST(os_make_directories_through_a_link_to_nothing) {
    // dang is a link to a path that isn't there: a directory under it can't
    // be made, Not a directory, nor can dang itself, asked for with a
    // trailing '/' (as rig build names an executable's directory), and
    // nothing is made at the link's target.
    Arena a = arena_make();
    String dir = str(".build/tests/os/dangling");
    CHECK(os_remove_tree(dir));
    CHECK(os_make_directories(dir));
    CHECK(symlink("nowhere", ".build/tests/os/dangling/dang") == 0);
    CHECK(!os_make_directories(str(".build/tests/os/dangling/dang/prog")));
    CHECK_STR(os_error_message(&a), reason(&a, ENOTDIR));
    CHECK(!os_make_directories(str(".build/tests/os/dangling/dang/")));
    CHECK_STR(os_error_message(&a), reason(&a, ENOTDIR));
    CHECK(os_file_kind(str(".build/tests/os/dangling/nowhere")) == FILE_KIND_NONE);
    CHECK(os_file_kind(str(".build/tests/os/dangling/dang")) == FILE_KIND_LINK);
    CHECK(os_remove_tree(dir));
    arena_free(&a);
}
#endif

#ifndef _WIN32
TEST(os_make_directory_of_the_root) {
    // "/" is there, a directory: made already, as "//" is.
    CHECK(os_make_directory(str("/")));
    CHECK(os_make_directory(str("//")));
    CHECK(os_make_directories(str("/")));
}
#endif

TEST(os_make_directories_makes_parents) {
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/make_directories")));
    CHECK(os_make_directories(str(".build/tests/make_directories/a/b/c")));
    CHECK_EQ(os_file_kind(str(".build/tests/make_directories/a/b/c")), FILE_KIND_DIRECTORY);
    // There already: still true.
    CHECK(os_make_directories(str(".build/tests/make_directories/a/b/c")));
    CHECK(os_make_directories(str(".build/tests/make_directories/a")));
    // A separator at the end, the host's own separators, a name with a
    // space and one outside ASCII, and an absolute path.
    CHECK(os_make_directories(str(".build/tests/make_directories/x/y/")));
    CHECK_EQ(os_file_kind(str(".build/tests/make_directories/x/y")), FILE_KIND_DIRECTORY);
    String spaced = string_printf(&a, ".build%ctests%cmake_directories%cJo\xC3\xA3o Silva%cd", SEPARATOR, SEPARATOR,
                                  SEPARATOR, SEPARATOR);
    CHECK(os_make_directories(spaced));
    CHECK_EQ(os_file_kind(spaced), FILE_KIND_DIRECTORY);
    String absolute = path_absolute(&a, os_current_directory(&a), str(".build/tests/make_directories/abs/olute"),
                                    HOST_IS_WINDOWS);
    CHECK(os_make_directories(absolute));
    CHECK_EQ(os_file_kind(absolute), FILE_KIND_DIRECTORY);
#ifdef _WIN32
    // Windows drops the spaces ending a path's last name, not those of a
    // name a separator follows, so the parents of "s /t /u" are "s " and
    // "s \t ", made by their names with a separator after them, and no "s".
    // They're removed so too, the inner one first, as os_remove_tree goes
    // into a directory by the names it lists, which would lose the spaces.
    CHECK(os_make_directories(str(".build/tests/make_directories/s /t /u")));
    CHECK_EQ(os_file_kind(str(".build/tests/make_directories/s /t /")), FILE_KIND_DIRECTORY);
    CHECK_EQ(os_file_kind(str(".build/tests/make_directories/s")), FILE_KIND_NONE);
    CHECK(os_remove_tree(str(".build/tests/make_directories/s /t /")));
    CHECK(os_remove_tree(str(".build/tests/make_directories/s /")));
#endif
    // A file on the way is no directory, and stays the file it is.
    CHECK(os_write_file(str(".build/tests/make_directories/f"), str("")));
    CHECK(!os_make_directories(str(".build/tests/make_directories/f/g/h")));
    CHECK(!os_make_directories(str(".build/tests/make_directories/f")));
    CHECK_EQ(os_file_kind(str(".build/tests/make_directories/f")), FILE_KIND_FILE);
    CHECK(os_remove_tree(str(".build/tests/make_directories")));
    arena_free(&a);
}

TEST(os_make_new_directory_refuses_a_taken_name) {
    // The cache's temporary directories are claimed so: a name anything
    // has, a directory or a file, is refused, never shared, where
    // os_make_directory would share a directory that's there.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/make_new")));
    CHECK(os_make_directories(str(".build/tests/make_new")));
#ifdef _WIN32
    const u32 EXISTS = ERROR_ALREADY_EXISTS;
#else
    const u32 EXISTS = EEXIST;
#endif
    bool taken = true;
    CHECK(os_make_new_directory(str(".build/tests/make_new/d"), &taken));
    CHECK(!taken);
    CHECK_EQ(os_file_kind(str(".build/tests/make_new/d")), FILE_KIND_DIRECTORY);
    CHECK(!os_make_new_directory(str(".build/tests/make_new/d"), &taken));
    CHECK(taken);
    CHECK_STR(os_error_message(&a), reason(&a, EXISTS));
    CHECK(os_write_file(str(".build/tests/make_new/f"), str("")));
    taken = false;
    CHECK(!os_make_new_directory(str(".build/tests/make_new/f"), &taken));
    CHECK(taken);
    CHECK_STR(os_error_message(&a), reason(&a, EXISTS));
    CHECK_EQ(os_file_kind(str(".build/tests/make_new/f")), FILE_KIND_FILE);
    // A parent that isn't there fails otherwise: the name isn't taken.
    CHECK(!os_make_new_directory(str(".build/tests/make_new/missing/d"), &taken));
    CHECK(!taken);
    CHECK(os_remove_tree(str(".build/tests/make_new")));
    arena_free(&a);
}

// That a refused rename left `from`, `full` and `empty` of
// os_rename_directory_refuses_an_existing_one as they were.
static void check_nothing_was_renamed(Arena *a) {
    String text = {};
    CHECK(os_read_file(a, str(".build/tests/rename/from/sub/x.rig"), &text));
    CHECK_STR(text, "x\n");
    CHECK(os_read_file(a, str(".build/tests/rename/full/y.rig"), &text));
    CHECK_STR(text, "y\n");
    CHECK_EQ(os_file_kind(str(".build/tests/rename/full/sub")), FILE_KIND_NONE);
    Array<String> names = {};
    CHECK(os_list_directory(a, str(".build/tests/rename/empty"), &names));
    CHECK_EQ(names.count, 0);
    array_free(&names);
}

TEST(os_rename_directory_refuses_an_existing_one) {
    // A tree goes into the cache by a rename, which must never replace a
    // tree there, not even an empty directory (which Linux's rename(2)
    // replaces): when one is there, another rig put it there first.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/rename")));
    CHECK(os_make_directories(str(".build/tests/rename/from/sub")));
    CHECK(os_write_file(str(".build/tests/rename/from/sub/x.rig"), str("x\n")));
    CHECK(os_make_directories(str(".build/tests/rename/full")));
    CHECK(os_write_file(str(".build/tests/rename/full/y.rig"), str("y\n")));
    CHECK(os_make_directories(str(".build/tests/rename/empty")));
#ifdef _WIN32
    const u32 EXISTS = ERROR_ALREADY_EXISTS;
#else
    const u32 EXISTS = EEXIST;
#endif
    CHECK(!os_rename_directory(str(".build/tests/rename/from"), str(".build/tests/rename/full")));
    CHECK_STR(os_error_message(&a), reason(&a, EXISTS));
    CHECK(!os_rename_directory(str(".build/tests/rename/from"), str(".build/tests/rename/empty")));
    CHECK_STR(os_error_message(&a), reason(&a, EXISTS));
    // Both left as they were.
    check_nothing_was_renamed(&a);
    String text = {};
#ifndef _WIN32
    // The same through rename_unless_there, what's done on a file system
    // without RENAME_NOREPLACE: called itself, as the tests' has it.
    errno = 0;
    CHECK(rename_unless_there(".build/tests/rename/from", ".build/tests/rename/full") != 0);
    CHECK_EQ(errno, EEXIST);
    errno = 0;
    CHECK(rename_unless_there(".build/tests/rename/from", ".build/tests/rename/empty") != 0);
    CHECK_EQ(errno, EEXIST);
    check_nothing_was_renamed(&a);
    CHECK(rename_unless_there(".build/tests/rename/from", ".build/tests/rename/free") == 0);
    CHECK(os_read_file(&a, str(".build/tests/rename/free/sub/x.rig"), &text));
    CHECK_STR(text, "x\n");
    CHECK(rename_unless_there(".build/tests/rename/free", ".build/tests/rename/from") == 0);  // back, for below
#endif
    // To a name nothing has, it moves, with everything in it.
    CHECK(os_rename_directory(str(".build/tests/rename/from"), str(".build/tests/rename/moved")));
    CHECK_EQ(os_file_kind(str(".build/tests/rename/from")), FILE_KIND_NONE);
    CHECK(os_read_file(&a, str(".build/tests/rename/moved/sub/x.rig"), &text));
    CHECK_STR(text, "x\n");
    CHECK(os_remove_tree(str(".build/tests/rename")));
    arena_free(&a);
}

TEST(os_replace_file_replaces_the_target) {
    // rig.lock is rewritten so: written beside it, then renamed over it, so
    // a reader sees the old lock or the new one, never half of one.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/replace")));
    CHECK(os_make_directories(str(".build/tests/replace")));
    CHECK(os_write_file(str(".build/tests/replace/rig.lock"), str("rig.lock 1\n")));
    CHECK(os_write_file(str(".build/tests/replace/rig.lock.partial"), str("rig.lock 1\nmodule m\n")));
    CHECK(os_replace_file(str(".build/tests/replace/rig.lock.partial"), str(".build/tests/replace/rig.lock")));
    String text = {};
    CHECK(os_read_file(&a, str(".build/tests/replace/rig.lock"), &text));
    CHECK_STR(text, "rig.lock 1\nmodule m\n");
    CHECK_EQ(os_file_kind(str(".build/tests/replace/rig.lock.partial")), FILE_KIND_NONE);
    // With nothing there, it's a plain rename.
    CHECK(os_write_file(str(".build/tests/replace/a"), str("a")));
    CHECK(os_replace_file(str(".build/tests/replace/a"), str(".build/tests/replace/b")));
    CHECK(os_read_file(&a, str(".build/tests/replace/b"), &text));
    CHECK_STR(text, "a");
    CHECK(!os_replace_file(str(".build/tests/replace/missing"), str(".build/tests/replace/b")));
    CHECK(os_remove_tree(str(".build/tests/replace")));
    arena_free(&a);
}

#ifdef _WIN32
// A file held open, and for how long.
struct Hold {
    HANDLE file;
    DWORD milliseconds;
};

// Closes the file of the Hold it's given once its time is up, on a thread
// of its own: an antivirus done with a file it was scanning.
static DWORD WINAPI close_after_a_while(void *data) {
    Hold *hold = (Hold *)data;
    Sleep(hold->milliseconds);
    CloseHandle(hold->file);
    return 0;
}

// Opens `path` as a scanner may, without FILE_SHARE_DELETE, which keeps it,
// and the directory it's in, from being renamed while it's open, and starts
// the thread that lets it go after `milliseconds`. The thread, or null when
// the file wouldn't open.
static HANDLE hold_for_a_while(Arena *a, String path, DWORD milliseconds = 100) {
    HANDLE file = CreateFileW(to_wide(a, path), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    Hold *hold = arena_new<Hold>(a);
    *hold = {file, milliseconds};
    return CreateThread(nullptr, 0, close_after_a_while, hold, 0, nullptr);
}

TEST(os_rename_waits_for_a_file_held_for_now) {
    // A file just written into the cache, or a rig.lock, may be held open
    // for a moment by an antivirus or the search indexer, and a rename is
    // refused meanwhile: it's tried again, for up to 2 seconds, and goes
    // once the file is let go.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/held")));
    CHECK(os_make_directories(str(".build/tests/held/from")));
    CHECK(os_write_file(str(".build/tests/held/from/x.rig"), str("x\n")));
    ULONGLONG started = GetTickCount64();
    HANDLE thread = hold_for_a_while(&a, str(".build/tests/held/from/x.rig"));
    CHECK(thread != nullptr);
    CHECK(os_rename_directory(str(".build/tests/held/from"), str(".build/tests/held/to")));
    CHECK(GetTickCount64() - started >= 80);  // the clock ticks every 16 ms or so
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    String text = {};
    CHECK(os_read_file(&a, str(".build/tests/held/to/x.rig"), &text));
    CHECK_STR(text, "x\n");
    CHECK_EQ(os_file_kind(str(".build/tests/held/from")), FILE_KIND_NONE);

    // A file renamed over one that's held, as rig.lock is.
    CHECK(os_write_file(str(".build/tests/held/rig.lock"), str("rig.lock 1\n")));
    CHECK(os_write_file(str(".build/tests/held/rig.lock.partial"), str("rig.lock 1\nmodule m\n")));
    started = GetTickCount64();
    thread = hold_for_a_while(&a, str(".build/tests/held/rig.lock"));
    CHECK(thread != nullptr);
    CHECK(os_replace_file(str(".build/tests/held/rig.lock.partial"), str(".build/tests/held/rig.lock")));
    CHECK(GetTickCount64() - started >= 80);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    CHECK(os_read_file(&a, str(".build/tests/held/rig.lock"), &text));
    CHECK_STR(text, "rig.lock 1\nmodule m\n");
    CHECK(os_remove_tree(str(".build/tests/held")));
    arena_free(&a);
}

TEST(os_rename_gives_up_on_a_file_held_too_long) {
    // A file held for longer, by an editor that keeps it open say, isn't
    // waited for: after 2 seconds the rename fails with the system's
    // reason, and everything is left where it was. os_replace_file tries
    // again by the same rule (held_for_now).
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/held_long")));
    CHECK(os_make_directories(str(".build/tests/held_long/from")));
    CHECK(os_write_file(str(".build/tests/held_long/from/x.rig"), str("x\n")));
    ULONGLONG started = GetTickCount64();
    HANDLE thread = hold_for_a_while(&a, str(".build/tests/held_long/from/x.rig"), 3000);
    CHECK(thread != nullptr);
    CHECK(!os_rename_directory(str(".build/tests/held_long/from"), str(".build/tests/held_long/to")));
    ULONGLONG took = GetTickCount64() - started;
    String why = os_error_message(&a);
    CHECK(took >= 2000);
    CHECK(took < 2900);  // before the file is let go
    CHECK(string_eq(why, str(reason(&a, ERROR_ACCESS_DENIED))) ||
          string_eq(why, str(reason(&a, ERROR_SHARING_VIOLATION))));
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    String text = {};
    CHECK(os_read_file(&a, str(".build/tests/held_long/from/x.rig"), &text));
    CHECK_STR(text, "x\n");
    CHECK_EQ(os_file_kind(str(".build/tests/held_long/to")), FILE_KIND_NONE);
    CHECK(os_remove_tree(str(".build/tests/held_long")));
    arena_free(&a);
}
#endif

TEST(os_remove_tree_keeps_what_links_reach) {
    // A tree goes with everything in it, at any depth. A link in it goes as
    // a link, and what it reaches stays: a tree in the cache with a link
    // put in it by hand must never take the user's files with it.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/remove_tree")));
    CHECK(os_make_directories(str(".build/tests/remove_tree/tree/a/b")));
    CHECK(os_make_directories(str(".build/tests/remove_tree/tree/empty")));
    CHECK(os_make_directories(str(".build/tests/remove_tree/kept")));
    CHECK(os_write_file(str(".build/tests/remove_tree/kept/keep.rig"), str("k\n")));
    CHECK(os_write_file(str(".build/tests/remove_tree/tree/top.rig"), str("t\n")));
    CHECK(os_write_file(str(".build/tests/remove_tree/tree/a/b/deep.rig"), str("d\n")));
    CHECK(make_directory_link(&a, str(".build/tests/remove_tree/tree/a/link"), str(".build/tests/remove_tree/kept")));
#ifdef _WIN32
    // A read-only file goes too.
    CHECK(os_write_file(str(".build/tests/remove_tree/tree/read_only.rig"), str("r\n")));
    CHECK(SetFileAttributesW(L".build\\tests\\remove_tree\\tree\\read_only.rig", FILE_ATTRIBUTE_READONLY));
#else
    CHECK(symlink("../kept/keep.rig", ".build/tests/remove_tree/tree/file_link.rig") == 0);
#endif
    CHECK(os_remove_tree(str(".build/tests/remove_tree/tree")));
    CHECK_EQ(os_file_kind(str(".build/tests/remove_tree/tree")), FILE_KIND_NONE);
    String text = {};
    CHECK(os_read_file(&a, str(".build/tests/remove_tree/kept/keep.rig"), &text));
    CHECK_STR(text, "k\n");
    // Nothing there: nothing to remove, which is no failure.
    CHECK(os_remove_tree(str(".build/tests/remove_tree/tree")));
    // A link given itself goes as a link; a file alone goes too.
    CHECK(make_directory_link(&a, str(".build/tests/remove_tree/link"), str(".build/tests/remove_tree/kept")));
    CHECK(os_remove_tree(str(".build/tests/remove_tree/link")));
    CHECK_EQ(os_file_kind(str(".build/tests/remove_tree/link")), FILE_KIND_NONE);
    // So does one named with a separator at its end, which Linux would
    // otherwise take for the directory it reaches, and empty.
    CHECK(make_directory_link(&a, str(".build/tests/remove_tree/link"), str(".build/tests/remove_tree/kept")));
    CHECK(os_remove_tree(string_printf(&a, ".build/tests/remove_tree/link%c", SEPARATOR)));
    CHECK_EQ(os_file_kind(str(".build/tests/remove_tree/link")), FILE_KIND_NONE);
    CHECK(os_read_file(&a, str(".build/tests/remove_tree/kept/keep.rig"), &text));
    CHECK_STR(text, "k\n");
    CHECK(os_remove_tree(str(".build/tests/remove_tree/kept/keep.rig")));
    CHECK_EQ(os_file_kind(str(".build/tests/remove_tree/kept/keep.rig")), FILE_KIND_NONE);
    CHECK_EQ(os_file_kind(str(".build/tests/remove_tree/kept")), FILE_KIND_DIRECTORY);
    CHECK(os_remove_tree(str(".build/tests/remove_tree")));
    arena_free(&a);
}

#ifndef _WIN32
TEST(os_remove_tree_removes_a_deep_tree_with_few_descriptors) {
    // A library's tree may be 1536 directories deep (3072 bytes of path),
    // more than the descriptors a process may have open (`ulimit -n`, 1024
    // as a rule): removing it mustn't hold one a level. With the limit at
    // 64, a tree 300 deep goes, its file at the bottom too.
    Arena a = arena_make();
    CHECK(os_remove_tree(str(".build/tests/remove_deep")));
    String path = str(".build/tests/remove_deep");
    for (int i = 0; i < 300; i++) path = string_printf(&a, STR_FMT "/d", STR_ARG(path));
    CHECK(os_make_directories(path));
    CHECK(os_write_file(string_printf(&a, STR_FMT "/f.rig", STR_ARG(path)), str("f\n")));
    struct rlimit was = {};
    CHECK(getrlimit(RLIMIT_NOFILE, &was) == 0);
    struct rlimit low = was;
    low.rlim_cur = 64;
    CHECK(setrlimit(RLIMIT_NOFILE, &low) == 0);
    bool removed = os_remove_tree(str(".build/tests/remove_deep"));
    CHECK(setrlimit(RLIMIT_NOFILE, &was) == 0);
    CHECK(removed);
    CHECK_EQ(os_file_kind(str(".build/tests/remove_deep")), FILE_KIND_NONE);
    arena_free(&a);
}
#endif

TEST(os_environment_reads_variables) {
    // A variable that isn't set is false; PATH is set on every host the
    // tests run on. One set to "" is set, and empty; one outside ASCII is
    // UTF-8 (on Windows set in UTF-16, as GetEnvironmentVariableW reads
    // it, variable_set).
    Arena a = arena_make();
    String value = {};
    CHECK(!os_environment(&a, str("RIG_NO_SUCH_VARIABLE_FOR_THE_TESTS"), &value));
    CHECK(os_environment(&a, str("PATH"), &value));
    CHECK(value.count > 0);
    Saved_Variable saved = variable_save(&a, "RIG_OS_TEST_VALUE");
    variable_set(&a, "RIG_OS_TEST_VALUE", "");
    value = str("x");
    CHECK(os_environment(&a, str("RIG_OS_TEST_VALUE"), &value));
    CHECK_EQ(value.count, 0);
    variable_set(&a, "RIG_OS_TEST_VALUE", "C:\\Jo\xC3\xA3o Silva\\\xE6\x97\xA5\xE6\x9C\xAC");
    CHECK(os_environment(&a, str("RIG_OS_TEST_VALUE"), &value));
    CHECK_STR(value, "C:\\Jo\xC3\xA3o Silva\\\xE6\x97\xA5\xE6\x9C\xAC");
    variable_restore(&a, saved);
    arena_free(&a);
}

TEST(os_process_id_is_this_process) {
    // Each rig's temporary directories in the cache carry its id, so two
    // never share one.
#ifdef _WIN32
    CHECK_EQ(os_process_id(), GetCurrentProcessId());
#else
    CHECK_EQ(os_process_id(), getpid());
#endif
    CHECK(os_process_id() != 0);
}

TEST(os_process_alive_tells_a_running_process) {
    // The cache removes a temporary directory only when its process is
    // gone. This one is running; no process has the id 999999999 (past
    // Linux's largest, 2^22, and past any id Windows hands out in
    // practice: Windows ignores an id's low two bits, so it's looked up as
    // 999999996, which no process has either), nor 0 (on Linux a process
    // group's, on Windows the idle process's, which no rig is), nor an id
    // past what the system's ids hold.
    CHECK(os_process_alive(os_process_id()));
    CHECK(!os_process_alive(999999999));
    CHECK(!os_process_alive(0));
    CHECK(!os_process_alive(1ull << 40));
}

TEST(os_reaches_long_paths) {
    // A path past 260 characters, which Windows holds its file functions
    // to unless the path has the \\?\ form (os_windows.cpp gives it one),
    // is reached as Linux reaches one, by every file function, absolute or
    // relative to the current directory; a '/' and a ".." in it still
    // work, as Windows makes the path whole first.
    Arena a = arena_make();
    String root = path_absolute(&a, os_current_directory(&a), str(".build/tests/long_paths"), HOST_IS_WINDOWS);
    CHECK(os_remove_tree(root));
    String dir = root, relative = str(".build/tests/long_paths"), last = {};
    for (int i = 0; i < 8; i++) {
        last = string_printf(&a, "directory-%d-whose-name-is-long-enough", i);
        dir = string_printf(&a, STR_FMT "%c" STR_FMT, STR_ARG(dir), SEPARATOR, STR_ARG(last));
        relative = string_printf(&a, STR_FMT "/" STR_FMT, STR_ARG(relative), STR_ARG(last));
    }
    CHECK(dir.count > 300);
    CHECK(os_make_directories(dir));
    CHECK_EQ(os_file_kind(dir), FILE_KIND_DIRECTORY);
    String file = string_printf(&a, STR_FMT "%cfile.rig", STR_ARG(dir), SEPARATOR);
    CHECK(os_write_file(file, str("long\n")));
    String text = {};
    CHECK(os_read_file(&a, file, &text));
    CHECK_STR(text, "long\n");
    CHECK(os_file_exists(file));
    CHECK(os_is_file(file));
    CHECK(os_file_readable(file));
    CHECK_EQ(os_file_kind(file), FILE_KIND_FILE);
    u64 id[3] = {}, other_id[3] = {};
    CHECK(os_file_id(file, id));
    String other = string_printf(&a, STR_FMT "/../" STR_FMT "/file.rig", STR_ARG(dir), STR_ARG(last));
    CHECK(os_read_file(&a, other, &text));
    CHECK_STR(text, "long\n");
    CHECK(os_file_id(other, other_id));
    CHECK(memcmp(id, other_id, sizeof id) == 0);
    String relative_file = string_printf(&a, STR_FMT "/file.rig", STR_ARG(relative));
    CHECK(os_read_file(&a, relative_file, &text));
    CHECK_STR(text, "long\n");
    CHECK(os_file_id(relative_file, other_id));
    CHECK(memcmp(id, other_id, sizeof id) == 0);
    Array<String> names = {};
    CHECK(os_list_directory(&a, dir, &names));
    CHECK_EQ(names.count, 1);
    if (names.count == 1) CHECK_STR(names[0], "file.rig");
    array_free(&names);
    bool taken = true;
    String made = string_printf(&a, STR_FMT "%cmade", STR_ARG(dir), SEPARATOR);
    CHECK(os_make_new_directory(made, &taken));
    CHECK(!os_make_new_directory(made, &taken));
    CHECK(taken);
    String renamed = string_printf(&a, STR_FMT "%crenamed", STR_ARG(dir), SEPARATOR);
    CHECK(os_rename_directory(made, renamed));
    CHECK_EQ(os_file_kind(renamed), FILE_KIND_DIRECTORY);
    String partial = string_printf(&a, STR_FMT "%cfile.partial", STR_ARG(dir), SEPARATOR);
    CHECK(os_write_file(partial, str("new\n")));
    CHECK(os_replace_file(partial, file));
    CHECK(os_read_file(&a, file, &text));
    CHECK_STR(text, "new\n");
    CHECK(os_remove_tree(str(".build/tests/long_paths")));
    CHECK_EQ(os_file_kind(root), FILE_KIND_NONE);
    arena_free(&a);
}

#ifdef _WIN32
TEST(to_wide_path_keeps_each_form) {
    // A path is made whole and given the \\?\ form, a share's \\?\UNC\, a
    // server whose name starts with a dot among them, which is no device;
    // a path in the \\.\ or \\?\ form already, and one in the NT form,
    // \??\, are as they were.
    Arena a = arena_make();
    CHECK(wcscmp(to_wide_path(&a, str("C:\\x\\..\\y")), L"\\\\?\\C:\\y") == 0);
    CHECK(wcscmp(to_wide_path(&a, str("C:/x/y")), L"\\\\?\\C:\\x\\y") == 0);
    CHECK(wcscmp(to_wide_path(&a, str("\\\\server\\share\\x")), L"\\\\?\\UNC\\server\\share\\x") == 0);
    CHECK(wcscmp(to_wide_path(&a, str("\\\\.srv\\share\\x")), L"\\\\?\\UNC\\.srv\\share\\x") == 0);
    CHECK(wcscmp(to_wide_path(&a, str("\\\\.\\CON")), L"\\\\.\\CON") == 0);
    CHECK(wcscmp(to_wide_path(&a, str("\\\\?\\C:\\x")), L"\\\\?\\C:\\x") == 0);
    CHECK(wcscmp(to_wide_path(&a, str("\\??\\C:\\x")), L"\\??\\C:\\x") == 0);
    // A file named in the NT form is reached, as it was before paths were
    // given the \\?\ form.
    String dir = path_absolute(&a, os_current_directory(&a), str(".build/tests/nt_form"), true);
    CHECK(os_remove_tree(dir));
    CHECK(os_make_directories(dir));
    String file = string_printf(&a, STR_FMT "\\file.rig", STR_ARG(dir));
    CHECK(os_write_file(file, str("nt\n")));
    String text = {};
    CHECK(os_read_file(&a, string_printf(&a, "\\??\\" STR_FMT, STR_ARG(file)), &text));
    CHECK_STR(text, "nt\n");
    CHECK(os_remove_tree(dir));
    arena_free(&a);
}
#endif

// Issue #77: the compiler works on a stack of its own, RIG_STACK_SIZE (8 MB)
// on every system, rather than the main thread's (1 MB on Windows).

// What the thread a test function ran on had: its stack's size, as the
// system reports it (os_stack_size), and whether it was the main thread.
struct Stack_Seen {
    u64 size;
    bool on_main_thread;
};

static void look_at_stack(void *data) {
    Stack_Seen *seen = (Stack_Seen *)data;
    seen->size = os_stack_size();
    seen->on_main_thread = os_on_main_thread();
}

TEST(os_run_on_stack_gives_the_stack_asked_for) {
    // The stack is the size asked for, whatever the main thread's is: the
    // compiler's, and 1.5 MB, neither system's default for a new thread
    // (Windows' 1 MB, Linux's `ulimit -s`, usually 8 MB), so a thread made
    // without asking couldn't pass. Not 2 MB: glibc hands a new thread a
    // stack it kept from an ended one when that's at most four times the
    // size asked for, so 2 MB can get the 8 MB just used. Measured, not
    // recursed through: a recursion an optimiser can shrink passes for the
    // wrong reason.
    Stack_Seen seen = {0, true};
    CHECK(os_run_on_stack(RIG_STACK_SIZE, look_at_stack, &seen));
    CHECK(seen.size >= RIG_STACK_SIZE && seen.size < 2 * RIG_STACK_SIZE);
    CHECK(!seen.on_main_thread);
    const u64 SMALL = 3 * 512 * 1024;
    seen = {0, true};
    CHECK(os_run_on_stack(SMALL, look_at_stack, &seen));
    CHECK(seen.size >= SMALL && seen.size < 2 * SMALL);
    // The main thread's own (this one's, once unit.cpp is undone, or rig's
    // main) is the system's.
    CHECK(os_stack_size() > 0);
}

#ifndef _WIN32
static void look_at_signal_mask(void *data) {
    pthread_sigmask(SIG_BLOCK, nullptr, (sigset_t *)data);
}

TEST(os_run_on_stack_gives_the_callers_signal_mask) {
    // The waiting thread blocks the crash hook's signals before it makes
    // the new one (issue #402), which would start with them blocked too: a
    // program that killed itself there would go on running. So the function
    // must be given the mask the caller had before, and the caller get it
    // back. Here that blocks SIGUSR1, which the hook doesn't catch, and
    // SIGFPE, which it does, but none of the hook's other signals.
    sigset_t blocked, found;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGUSR1);
    sigaddset(&blocked, SIGFPE);
    pthread_sigmask(SIG_BLOCK, &blocked, &found);
    sigset_t inside, after, after_failure;
    sigemptyset(&inside);
    CHECK(os_run_on_stack(RIG_STACK_SIZE, look_at_signal_mask, &inside));
    look_at_signal_mask(&after);
    // Nor does a thread that can't be made, its stack larger than any
    // address space, leave them blocked, or lose pthread_create's error.
    os_last_error = 0;
    CHECK(!os_run_on_stack(1ull << 60, look_at_signal_mask, &inside));
    CHECK_EQ(os_last_error, EAGAIN);
    look_at_signal_mask(&after_failure);
    pthread_sigmask(SIG_SETMASK, &found, nullptr);
    const sigset_t *masks[] = {&inside, &after, &after_failure};
    for (const sigset_t *mask : masks) {
        CHECK(sigismember(mask, SIGUSR1) == 1);
        CHECK(sigismember(mask, SIGFPE) == 1);
        CHECK(sigismember(mask, SIGSEGV) == 0);
        CHECK(sigismember(mask, SIGBUS) == 0);
        CHECK(sigismember(mask, SIGILL) == 0);
        CHECK(sigismember(mask, SIGABRT) == 0);
    }
}
#endif

TEST(the_tests_run_on_the_compilers_stack) {
    // unit.cpp runs the tests on a stack of RIG_STACK_SIZE, as rig runs the
    // compiler, so the tests at the compiler's limits (MAX_DEPTH) have the
    // room rig has. On the main thread they'd have the system's: 1 MB on
    // Windows, and on Linux `ulimit -s`, which may be 8 MB too, so that
    // they're on a thread of their own is checked as well.
    CHECK(os_stack_size() >= RIG_STACK_SIZE);
    CHECK(!os_on_main_thread());
}

TEST(os_reserve_inaccessible_gives_untouchable_addresses) {
    // Addresses reserved and never made accessible (issue #114: the range
    // the interpreter takes a Rig procedure's value from). That touching
    // them faults is the next test's: it would end this process.
    const u64 SIZE = 1024 * 1024;
    u8 *first = (u8 *)os_reserve_inaccessible(SIZE);
    CHECK(first != nullptr);
    if (first) {
        // Held, the whole range is the reservation's, its last address as
        // much as its first, so reserving only a page doesn't pass. On
        // Windows none of it is committed either: reserving and committing
        // it, PAGE_NOACCESS, would fault as well, but charge the system
        // for every page. Linux's MAP_NORESERVE has nothing to ask about.
#ifdef _WIN32
        MEMORY_BASIC_INFORMATION held = {};
        CHECK(VirtualQuery(first + SIZE - 1, &held, sizeof held) == sizeof held);
        CHECK_EQ(held.State, MEM_RESERVE);
        CHECK(held.AllocationBase == first);
#else
        // mincore fails with ENOMEM on a page that isn't mapped, and
        // answers for one that is, even one nothing can touch.
        u8 *last_page = first + SIZE - (u64)sysconf(_SC_PAGESIZE);
        Mincore_Vector resident;
        CHECK_EQ(mincore(last_page, 1, &resident), 0);
#endif
        os_release_inaccessible(first, SIZE);
        // Released, the addresses are free again, or every Interp torn down
        // would leak its range. Reserving more wouldn't show it: a second
        // range would be found elsewhere, in so large an address space.
        // The first page and the last are asked about, so releasing only
        // part of the range doesn't pass.
#ifdef _WIN32
        MEMORY_BASIC_INFORMATION info = {};
        CHECK(VirtualQuery(first, &info, sizeof info) == sizeof info);
        CHECK_EQ(info.State, MEM_FREE);
        CHECK(VirtualQuery(first + SIZE - 1, &info, sizeof info) == sizeof info);
        CHECK_EQ(info.State, MEM_FREE);
#else
        CHECK(test_range_is_free(first));
        CHECK(test_range_is_free(last_page));
#endif
    }
}

TEST(touching_reserved_addresses_faults) {
    // A child reads a byte of a reservation and dies of it: an access
    // violation on Windows, SIGSEGV on Linux, SIGBUS on macOS
    // (TEST_FAULT_SIGNAL; os_run's 128 + the signal). A
    // reservation that could be read, plain memory, would print "survived"
    // and exit 0; then a Rig procedure's value C read through would give
    // bytes instead of stopping it. One that failed would say why on
    // stderr, which a fault leaves empty.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--touch-reserved"));
    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
#ifdef _WIN32
    CHECK_EQ(result.exit_code, (s32)EXCEPTION_ACCESS_VIOLATION);
#else
    CHECK_EQ(result.exit_code, 128 + TEST_FAULT_SIGNAL);
#endif
    CHECK_STR(result.out, "");
    CHECK_STR(result.err, "");
    array_free(&argv);
    arena_free(&a);
}

TEST(crash_hook_installed_twice_flushes_and_dies_of_the_fault) {
    // A child installs os_flush_streams_on_crash's hook twice, prints a
    // line to its piped stdout and faults: the line comes out, flushed by
    // the hook, and the process dies of the fault, with the status it has
    // without the hook. Installed twice for real, the Windows filter would
    // be its own previous one and call itself until the stack ran out, a
    // stack overflow's status in place of the access violation's. On
    // Windows the child installs a filter of its own first, which prints
    // "previous": the hook, once it has flushed, calls the filter it
    // replaced. A hook that loops, a handler that runs again and again,
    // would leave the child running, so it has a minute.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--crash-after-two-hooks"));
    Process_Result result = {};
    CHECK(os_run_for(&a, argv, {}, 60, &result));
    CHECK(!result.timed_out);
#ifdef _WIN32
    CHECK_EQ(result.exit_code, (s32)EXCEPTION_ACCESS_VIOLATION);
    CHECK_STR(result.out, "kept\nprevious\n");
#else
    CHECK_EQ(result.exit_code, 128 + TEST_FAULT_SIGNAL);
    CHECK_STR(result.out, "kept\n");
#endif
    CHECK_STR(result.err, "");

#ifndef _WIN32
    // os_run's status is 128 + the signal for a process the signal ended,
    // the same as an exit with that status, so the child is run again here
    // to see how it ended: the hook raises the signal again, and the
    // process dies of it, as with no hook (a core file where allowed, the
    // shell's "Segmentation fault", or "Bus error" on macOS), rather than exiting with 128 + it.
    // Its stdout is /dev/null, so "kept" doesn't land in this one's. Only
    // once the first run ended: waitpid has no time limit.
    if (!result.timed_out) {
        char *child[] = {(char *)string_cstr(&a, argv[0]), (char *)"--crash-after-two-hooks", nullptr};
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
        pid_t pid = 0;
        int status = 0;
        bool spawned = posix_spawn(&pid, child[0], &actions, nullptr, child, environ) == 0;
        CHECK(spawned);
        CHECK(spawned && waitpid(pid, &status, 0) == pid);
        CHECK(WIFSIGNALED(status));
        CHECK_EQ(WTERMSIG(status), TEST_FAULT_SIGNAL);
        posix_spawn_file_actions_destroy(&actions);
    }
#endif
    array_free(&argv);
    arena_free(&a);
}

TEST(os_before_c_call_tells_the_compilers_own_c_from_the_rest) {
    // On Windows, the compiler's own copies of C's functions, the ones
    // interp_c_functions.cpp's table gives (printf, putchar, memcpy), are
    // called with nothing flushed, so printf in a loop keeps its buffering:
    // os_before_c_call is false for them, and for any other code in the
    // compiler's image, its own. A function of kernel32.dll or of
    // ucrtbase.dll, another C runtime, is outside that image: the
    // compiler's streams are flushed before it and true says ucrtbase's
    // are to be flushed after (os_after_c_call), so what it prints comes
    // out in order with what the compiler's copies buffered. On Linux the
    // compiler and every library share glibc's streams, so it's false for
    // glibc's own functions too.
#ifdef _WIN32
    const char *own[] = {"printf", "putchar", "memcpy"};
    for (const char *name : own) {
        void *f = interp_c_library_function(str(name));
        CHECK(f != nullptr);
        CHECK(!os_before_c_call(f));
    }
    const char *apart[] = {"GetCurrentProcessId", "_getpid"};  // kernel32.dll's, ucrtbase.dll's
    for (const char *name : apart) {
        void *f = os_find_c_function(str(name));
        CHECK(f != nullptr);
        CHECK(os_before_c_call(f));
        os_after_c_call();
    }
    CHECK(!os_before_c_call((const void *)&os_before_c_call));
#else
    CHECK(!os_before_c_call(os_find_c_function(str("puts"))));
    CHECK(!os_before_c_call(os_find_c_function(str("getpid"))));
#endif
}

#ifdef _WIN32
TEST(c_call_flushes_keep_errno_and_the_last_error) {
    // A child leaves a line in each runtime's stderr buffer, the
    // compiler's and ucrtbase.dll's, closes the handle under them, so both
    // flushes fail, which sets errno and the last error (EBADF,
    // ERROR_INVALID_HANDLE), and sets the last error, the compiler's errno
    // and ucrtbase's to 2 before the first flush (os_before_c_call), then
    // the last error to 2 again before the second (os_after_c_call), as
    // the first flushes only the compiler's streams, leaving ucrtbase's
    // errno at 2: the flushes around a C call must leave them as they
    // were, since Rig code reads GetLastError() and errno after a failing
    // C call, with a printf between. Then the same with each runtime's
    // stdout. It prints, on stderr, for each stream, that kernel32's
    // function is apart, that each flush did fail (ferror), so that stream
    // was flushed, and the values it read after each.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--c-call-keeps-errors"));
    Process_Result result = {};
    CHECK(os_run(&a, argv, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, "");
    CHECK_STR(result.err,
              "stderr: apart 1; own flush failed 1, last error 2, errno 2; "
              "ucrtbase flush failed 1, last error 2, errno 2\n"
              "stdout: apart 1; own flush failed 1, last error 2, errno 2; "
              "ucrtbase flush failed 1, last error 2, errno 2\n");
    array_free(&argv);
    arena_free(&a);
}
#endif

TEST(os_nanoseconds_goes_forward_finer_than_a_millisecond) {
    // A phase can take 0.05 ms, so the clock must step by less than a
    // millisecond. On Windows the timeouts' GetTickCount64 moves in steps
    // of 10-16 ms; on Linux the timeouts read CLOCK_MONOTONIC to the
    // millisecond. The smallest of ten steps is checked, so that the
    // thread losing the processor between two readings, which makes that
    // one step long, can't fail the test.
    s64 smallest = 0;
    for (int step = 0; step < 10; step++) {
        s64 first = os_nanoseconds();
        s64 next = first;
        for (s64 i = 0; i < 100000000 && next == first; i++) next = os_nanoseconds();
        CHECK(next > first);
        CHECK(os_nanoseconds() >= next);
        if (step == 0 || next - first < smallest) smallest = next - first;
    }
    CHECK(smallest < 1000000);
}

#ifdef _WIN32
TEST(ticks_to_nanoseconds_after_a_month_of_uptime) {
    // ticks * 1000000000 overflows an s64 after 15 minutes at 10 MHz.
    s64 frequency = 10000000;
    s64 month = 30LL * 24 * 3600;
    CHECK_EQ(ticks_to_nanoseconds(month * frequency, frequency), month * 1000000000);
    CHECK_EQ(ticks_to_nanoseconds(month * frequency + 3, frequency), month * 1000000000 + 300);
    CHECK_EQ(ticks_to_nanoseconds(1, 3), 333333333);
}
#endif

TEST(os_loads_a_library) {
    // A library that isn't there is false, with the system's reason
    // alone. A system library by its bare name is searched for as the
    // system searches, and its function, called, is the system's: on Windows
    // kernel32.dll's GetCurrentProcessId gives this process's id, on Linux
    // libm.so.6's cos gives 1 for 0, on macOS libz.1.dylib's zlibVersion,
    // from the shared cache, gives a version.
    Arena a = arena_make();
    void *library = nullptr;
    String error = {};
    CHECK(!os_load_library(&a, str(".build/tests/no-such-library.so"), &library, &error));
    CHECK(library == nullptr);
#ifdef _WIN32
    CHECK_STR(error, reason(&a, ERROR_MOD_NOT_FOUND));
#elif defined(__APPLE__)
    // dlopen's own sentence, which names the path and each place it
    // looked: "dlopen(PATH, 0x0006): tried: 'PATH' (no such file), ...".
    CHECK(strstr(string_cstr(&a, error), ".build/tests/no-such-library.so") != nullptr);
    CHECK(strstr(string_cstr(&a, error), "no such file") != nullptr);
#else
    // dlerror's sentence without the path it starts with, which the
    // caller says already.
    CHECK_STR(error, string_cstr(&a, string_printf(&a, "cannot open shared object file: %s", reason(&a, ENOENT))));
#endif
#ifdef _WIN32
    // A file that is no library: the system's "%1 is not a valid Win32
    // application", with the file put in for the %1, as given.
    String text_file = str(".build/tests/not-a-library.dll");
    CHECK(os_write_file(text_file, str("text\n")));
    error = {};
    CHECK(!os_load_library(&a, text_file, &library, &error));
    String bad_format = str(reason(&a, ERROR_BAD_EXE_FORMAT));
    CHECK(bad_format.count > 2 && bad_format.data[0] == '%' && bad_format.data[1] == '1');
    CHECK_STR(error, string_cstr(&a, string_printf(&a, STR_FMT STR_FMT, STR_ARG(text_file),
                                                   STR_ARG(string_slice(bad_format, 2, bad_format.count - 2)))));
    remove(string_cstr(&a, text_file));
    error = {};
    CHECK(os_load_library(&a, str("kernel32.dll"), &library, &error));
    CHECK_STR(error, "");
    DWORD (*process_id)() = (DWORD (*)())os_library_function(library, str("GetCurrentProcessId"));
    CHECK(process_id != nullptr);
    if (process_id) CHECK_EQ((s64)process_id(), (s64)GetCurrentProcessId());
#elif defined(__APPLE__)
    error = {};
    CHECK(os_load_library(&a, str("libz.1.dylib"), &library, &error));
    CHECK_STR(error, "");
    const char *(*version)() = (const char *(*)())os_library_function(library, str("zlibVersion"));
    CHECK(version != nullptr);
    if (version) CHECK(version()[0] == '1');
    // libz needs libSystem, which has strlen, and CoreGraphics needs
    // CoreFoundation, which has CFRelease: neither is the library's own.
    CHECK(os_library_function(library, str("strlen")) == nullptr);
    const char *graphics = "/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics";
    CHECK(os_load_library(&a, str(graphics), &library, &error));
    CHECK(os_library_function(library, str("CGColorSpaceCreateDeviceRGB")) != nullptr);
    CHECK(os_library_function(library, str("CFRelease")) == nullptr);
    // What a library re-exports is its own, as the linker has it: Cocoa,
    // which has no function itself, re-exports AppKit, which has NSBeep,
    // and AppKit in turn frameworks that bring CoreGraphics.
    CHECK(os_load_library(&a, str("/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa"), &library, &error));
    CHECK(os_library_function(library, str("NSBeep")) != nullptr);
    CHECK(os_library_function(library, str("CGColorSpaceCreateDeviceRGB")) != nullptr);
#else
    error = {};
    CHECK(os_load_library(&a, str("libm.so.6"), &library, &error));
    CHECK_STR(error, "");
    double (*cosine)(double) = (double (*)(double))os_library_function(library, str("cos"));
    CHECK(cosine != nullptr);
    if (cosine) CHECK(cosine(0) == 1);
    // libm.so.6 needs libc.so.6, which exports strlen, and dlsym on libm's
    // handle would find it there: a library's function is only what its
    // own file exports (spec 10.8).
    CHECK(os_library_function(library, str("strlen")) == nullptr);
#endif
    CHECK(os_library_function(library, str("no_such_function_anywhere")) == nullptr);
    arena_free(&a);
}
