// test_harness.cpp: tests of the test harness itself. bin/unit-tests
// --self-test runs only these, and passes only when the deliberately
// failing ones (*_deliberately) fail and every other passes: a harness
// that never fails proves nothing. Some of them run this program again,
// with --in-file and with -j and a filter that chooses two files' tests,
// so --self-test checks those modes too.

#include "test.h"

TEST(harness_checks_pass) {
    CHECK(1 + 1 == 2);
    CHECK_EQ(2 + 2, 4);
}

// Expected to fail: --self-test checks that it does. Normal runs skip it.
TEST(harness_counts_failures_deliberately) {
    CHECK_EQ(1, 2);
}

// Expected to fail too: a test skipped after a failed check is failed,
// never skipped.
TEST(harness_skip_keeps_failure_deliberately) {
    CHECK_EQ(1, 2);
    test_skip("a skip after a failure");
}

// Passes, unless RIG_UNIT_TESTS_ASK, set for the processes the tests
// below start, asks it otherwise: "skip" skips it, "exit" ends its process
// with exit status 3, "wait" (Linux) waits two minutes first, having made
// the file RIG_UNIT_TESTS_READY names, when it's set, and "parent"
// (Linux) skips it saying whether RIG_UNIT_TESTS_PARENT named its
// process's parent as its process started (--in-file).
TEST(harness_skips_when_asked) {
    const char *asked = getenv("RIG_UNIT_TESTS_ASK");
    if (!asked) return;
    if (strcmp(asked, "exit") == 0) exit(3);
#ifndef _WIN32
    if (strcmp(asked, "wait") == 0) {
        const char *ready = getenv("RIG_UNIT_TESTS_READY");
        FILE *made = ready ? fopen(ready, "w") : nullptr;
        if (made) fclose(made);
        sleep(120);
    }
    if (strcmp(asked, "parent") == 0) {
        test_skip(in_file_named_parent == (long long)getppid() ? "its parent named" : "its parent not named");
        return;
    }
#endif
    test_skip("asked to");
}

// This program's own file, for the tests below that run it again
// (test_os.cpp's unit_tests_path comes after this file), with `words`.
static Array<String> harness_command(Arena *a, const char *const *words, s64 count) {
    Array<String> argv = {};
    String self = {};
    CHECK(lsp_executable_path(a, &self));
    array_add(&argv, self);
    for (s64 i = 0; i < count; i++) array_add(&argv, str(words[i]));
    return argv;
}

// A line as this program writes it to stdout, which is in text mode: on
// Windows a \n goes out as \r\n.
#ifdef _WIN32
#define HARNESS_LINE(text) text "\r\n"
#else
#define HARNESS_LINE(text) text "\n"
#endif

TEST(harness_in_file_runs_one_file) {
    // bin/unit-tests --in-file FILE FILTER, the run bin/unit-tests -j gives
    // each test file a process of its own: only FILE's tests that match
    // FILTER run, here harness_checks_pass, which passes, so it prints no
    // line of its own; then the counts, on a line for the parent to read.
    Arena a = arena_make();
    const char *one[] = {"--in-file", __FILE__, "harness_checks_pass"};
    Array<String> argv = harness_command(&a, one, 3);
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 60, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, HARNESS_LINE("in-file: 1 passed, 0 failed, 0 skipped"));
    array_free(&argv);
    // A filter whose tests are all in other files (test_parser.cpp's and
    // test_checker.cpp's) runs none of them here.
    const char *none[] = {"--in-file", __FILE__, "stray_tokens"};
    argv = harness_command(&a, none, 3);
    CHECK(os_run_merged(&a, argv, {}, 60, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, HARNESS_LINE("in-file: 0 passed, 0 failed, 0 skipped"));
    array_free(&argv);
    arena_free(&a);
}

TEST(harness_parallel_counts_as_serial) {
    // stray_tokens names a test in each of two files,
    // stray_tokens_before_a_name_are_skipped in test_parser.cpp and
    // a_declaration_after_stray_tokens_is_checked in test_checker.cpp: -j 4
    // runs each file in a process of its own (one file chosen would run in
    // this process), -j 1 both here, and both say the same. Not a filter
    // this test's own name matches, which would start it again, and again.
    Arena a = arena_make();
    const char *parallel_words[] = {"-j", "4", "stray_tokens"};
    const char *serial_words[] = {"-j", "1", "stray_tokens"};
    Array<String> parallel_argv = harness_command(&a, parallel_words, 3);
    Array<String> serial_argv = harness_command(&a, serial_words, 3);
    Process_Result parallel = {}, serial = {};
    CHECK(os_run_merged(&a, parallel_argv, {}, 120, &parallel));
    CHECK(os_run_merged(&a, serial_argv, {}, 120, &serial));
    CHECK_EQ(parallel.exit_code, 0);
    CHECK_EQ(serial.exit_code, 0);
    CHECK_STR(serial.out, HARNESS_LINE("2 passed, 0 failed"));
    CHECK_STR(parallel.out, HARNESS_LINE("2 passed, 0 failed"));
    array_free(&parallel_argv);
    array_free(&serial_argv);

    // --jobs is -j's long name, never taken for a helper's --word, which
    // would make stdout binary on Windows, its lines ending in \n alone.
    const char *long_words[] = {"--jobs", "4", "stray_tokens"};
    Array<String> argv = harness_command(&a, long_words, 3);
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 120, &result));
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, HARNESS_LINE("2 passed, 0 failed"));
    array_free(&argv);

    // A wrong number is said, and the run ends with status 2.
    const char *zero_words[] = {"-j", "0", "stray_tokens"};
    argv = harness_command(&a, zero_words, 3);
    CHECK(os_run_merged(&a, argv, {}, 60, &result));
    CHECK_EQ(result.exit_code, 2);
    CHECK_STR(result.out, HARNESS_LINE("bin/unit-tests: -j needs a number from 1 to 1024, not '0'"));
    array_free(&argv);

    // So is a filter that chooses no test, likelier a typo than a run of
    // nothing to pass, and nothing runs.
    const char *none_words[] = {"-j", "4", "no_test_has_this_name"};
    argv = harness_command(&a, none_words, 3);
    CHECK(os_run_merged(&a, argv, {}, 60, &result));
    CHECK_EQ(result.exit_code, 2);
    CHECK_STR(result.out, HARNESS_LINE("bin/unit-tests: no test's name or file contains 'no_test_has_this_name'"));
    array_free(&argv);

    // And one only --self-test's deliberate failures have in their names,
    // which no other run chooses: said so, not that no test has it.
    const char *deliberate_words[] = {"-j", "4", "deliberately"};
    argv = harness_command(&a, deliberate_words, 3);
    CHECK(os_run_merged(&a, argv, {}, 60, &result));
    CHECK_EQ(result.exit_code, 2);
    CHECK_STR(result.out, HARNESS_LINE("bin/unit-tests: only --self-test's deliberate failures have 'deliberately' in their names"));
    array_free(&argv);
    arena_free(&a);
}

// Whether `s` ends with `suffix`.
static bool harness_ends_with(String s, const char *suffix) {
    s64 n = (s64)strlen(suffix);
    return s.count >= n && memcmp(s.data + s.count - n, suffix, (size_t)n) == 0;
}

TEST(harness_parallel_prints_as_serial) {
    // when_asked names tests in two files, harness_skips_when_asked here
    // and jobs_skip_when_asked and jobs_fail_when_asked in test_jobs.cpp,
    // which pass unless RIG_UNIT_TESTS_ASK is set, here for the run this
    // test starts and so for the processes that run starts. With "skip"
    // the first two skip and the third fails: -j 4 prints the two SKIP
    // lines, then the failing check's text and its FAIL line, then the
    // counts summed, and exits with 1, as -j 1 does in one process.
    // test_jobs.cpp's process prints its SKIP line before the check's text
    // only because its stdout, like its stderr, is unbuffered (--in-file).
    Arena a = arena_make();
    Os_Variable ask = {str("RIG_UNIT_TESTS_ASK"), str("skip"), false};
    os_child_environment(&ask, 1);
    const char *parallel_words[] = {"-j", "4", "when_asked"};
    const char *serial_words[] = {"-j", "1", "when_asked"};
    Array<String> parallel_argv = harness_command(&a, parallel_words, 3);
    Array<String> serial_argv = harness_command(&a, serial_words, 3);
    Process_Result parallel = {}, serial = {};
    CHECK(os_run_merged(&a, parallel_argv, {}, 120, &parallel));
    CHECK(os_run_merged(&a, serial_argv, {}, 120, &serial));
    CHECK_EQ(parallel.exit_code, 1);
    CHECK_EQ(serial.exit_code, 1);
    const char *skip = HARNESS_LINE("SKIP harness_skips_when_asked: asked to");
    const char *jobs_skip = HARNESS_LINE("SKIP jobs_skip_when_asked: asked to");
    const char *fail = HARNESS_LINE("FAIL jobs_fail_when_asked");
    const char *counts = HARNESS_LINE("0 passed, 1 failed, 2 skipped");
    // The check's text, a line between the SKIP and the FAIL lines, which
    // names test_jobs.cpp's path and line as __FILE__ and __LINE__ gave them.
    String out = parallel.out;
    const char *skips = string_cstr(&a, string_printf(&a, "%s%s", skip, jobs_skip));
    s64 skip_count = (s64)strlen(skips), end_count = (s64)strlen(fail) + (s64)strlen(counts);
    bool framed = out.count > skip_count + end_count && memcmp(out.data, skips, (size_t)skip_count) == 0 &&
                  harness_ends_with(out, string_cstr(&a, string_printf(&a, "%s%s", fail, counts)));
    CHECK(framed);
    String check = framed ? string_slice(out, skip_count, out.count - skip_count - end_count) : str("");
    CHECK(harness_ends_with(check, HARNESS_LINE(": CHECK(getenv(\"RIG_UNIT_TESTS_ASK\") == nullptr) failed")));
    CHECK(check.count && memchr(check.data, '\n', (size_t)check.count) == check.data + check.count - 1);
    // In one process, writing to a pipe, stdout is buffered to the end, so
    // the check's text, on stderr, comes first there: the same lines.
    CHECK_STR(serial.out,
              string_cstr(&a, string_printf(&a, STR_FMT "%s%s%s%s", STR_ARG(check), skip, jobs_skip, fail, counts)));
    array_free(&parallel_argv);
    array_free(&serial_argv);

    // Without -j, as many processes at once as the machine has processors:
    // -j 4's output where that is two or more, -j 1's where it is one.
    const char *default_words[] = {"when_asked"};
    Array<String> argv = harness_command(&a, default_words, 1);
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 120, &result));
    CHECK_EQ(result.exit_code, 1);
    CHECK_STR(result.out, string_cstr(&a, lsp_processor_count() > 1 ? parallel.out : serial.out));
    array_free(&argv);

    // With "exit" the first file's process ends early, with status 3: that
    // file fails, after what its process printed (nothing), and the other
    // file's lines come after, as they do only from processes of their own.
    ask.value = str("exit");
    os_child_environment(&ask, 1);
    parallel_argv = harness_command(&a, parallel_words, 3);
    CHECK(os_run_merged(&a, parallel_argv, {}, 120, &parallel));
    // A filter that chooses one file's tests runs them in this process, -j
    // or not: the test's exit(3) ends the run, before it prints a line.
    const char *one_file_words[] = {"-j", "4", "harness_skips_when_asked"};
    argv = harness_command(&a, one_file_words, 3);
    CHECK(os_run_merged(&a, argv, {}, 120, &result));
    os_child_environment(nullptr, 0);
    CHECK_EQ(parallel.exit_code, 1);
    CHECK_STR(parallel.out, string_cstr(&a, string_printf(&a,
                                                          HARNESS_LINE("FAIL " __FILE__
                                                                       ": bin/unit-tests --in-file exited "
                                                                       "with 3, without its counts") "%s" STR_FMT
                                                              "%s" HARNESS_LINE("0 passed, 2 failed, 1 skipped"),
                                                          jobs_skip, STR_ARG(check), fail)));
    CHECK_EQ(result.exit_code, 3);
    CHECK_STR(result.out, "");
    array_free(&parallel_argv);
    array_free(&argv);
    arena_free(&a);
}

// A file's process's result as file_job reads it (file_job_result), into
// a job of its own: its text, and the counts it adds.
struct Harness_Read {
    String text;
    s64 passed, failed, skipped;
};

// `out` as the process wrote it, in text mode, so on Windows with \r\n;
// `chosen` the tests of the file the run chose, 4 unless said.
static Harness_Read harness_read(Arena *a, s32 exit_code, const char *out, bool timed_out, s64 chosen = 4) {
    Job job = {};
    Process_Result result = {exit_code, str(out), {}, timed_out, false};
    file_job_result(&job, a, "x.cpp", chosen, result);
    Harness_Read read = {string_copy(a, {job.text.data, job.text.count}), job.passed, job.failed, job.skipped};
    array_free(&job.text);
    return read;
}

#ifdef _WIN32
#define HARNESS_CRASH ((s32)0xC0000005)
#define HARNESS_CRASH_TEXT "0xC0000005"
#else
#define HARNESS_CRASH 139
#define HARNESS_CRASH_TEXT "139"
#endif

TEST(harness_reads_a_files_result) {
    Arena a = arena_make();
    // Its counts, last, added to the job's, its exit status 1 since one
    // failed; the lines before them its text, in order, each ending in \n.
    Harness_Read read = harness_read(&a, 1,
                                     HARNESS_LINE("SKIP a: why") HARNESS_LINE("x.cpp:1: CHECK(b) failed")
                                         HARNESS_LINE("FAIL b") HARNESS_LINE("in-file: 2 passed, 1 failed, 1 skipped"),
                                     false);
    CHECK_STR(read.text, "SKIP a: why\nx.cpp:1: CHECK(b) failed\nFAIL b\n");
    CHECK_EQ(read.passed, 2);
    CHECK_EQ(read.failed, 1);
    CHECK_EQ(read.skipped, 1);

    // A crash: what it printed, then why the file fails, a failure.
    read = harness_read(&a, HARNESS_CRASH, HARNESS_LINE("SKIP a: why"), false);
    CHECK_STR(read.text,
              "SKIP a: why\nFAIL x.cpp: bin/unit-tests --in-file exited with " HARNESS_CRASH_TEXT ", without its counts\n");
    CHECK_EQ(read.passed, 0);
    CHECK_EQ(read.failed, 1);
    CHECK_EQ(read.skipped, 0);

    // Counts its exit status disagrees with: the file fails, the counts
    // printed, not added.
    read = harness_read(&a, 0, HARNESS_LINE("in-file: 0 passed, 1 failed, 0 skipped"), false);
    CHECK_STR(read.text, "in-file: 0 passed, 1 failed, 0 skipped\nFAIL x.cpp: bin/unit-tests --in-file exited with 0\n");
    CHECK_EQ(read.failed, 1);
    read = harness_read(&a, 3, HARNESS_LINE("in-file: 1 passed, 0 failed, 0 skipped"), false);
    CHECK_STR(read.text, "in-file: 1 passed, 0 failed, 0 skipped\nFAIL x.cpp: bin/unit-tests --in-file exited with 3\n");
    CHECK_EQ(read.passed, 0);
    CHECK_EQ(read.failed, 1);

    // A last line that only begins as the counts do isn't them; nor is
    // output cut short, which gets its \n.
    read = harness_read(&a, 0, HARNESS_LINE("in-file: 1 passed, 0 failed, 0 skipped!"), false);
    CHECK_STR(read.text, "in-file: 1 passed, 0 failed, 0 skipped!\nFAIL x.cpp: bin/unit-tests --in-file exited with 0, "
                         "without its counts\n");
    CHECK_EQ(read.passed, 0);
    CHECK_EQ(read.failed, 1);
    read = harness_read(&a, 1, "in-file: 1 pass", false);
    CHECK_STR(read.text, "in-file: 1 pass\nFAIL x.cpp: bin/unit-tests --in-file exited with 1, without its counts\n");
    CHECK_EQ(read.failed, 1);

    // Text a test printed last, without a \n, before the counts on their
    // line: the file's text, as one process would print it, the counts
    // still read.
    read = harness_read(&a, 0,
                        HARNESS_LINE("SKIP a: why") "no line end" HARNESS_LINE("in-file: 1 passed, 0 failed, 1 skipped"),
                        false, 2);
    CHECK_STR(read.text, "SKIP a: why\nno line end");
    CHECK_EQ(read.passed, 1);
    CHECK_EQ(read.failed, 0);
    CHECK_EQ(read.skipped, 1);

    // Counts of other than the tests chosen: the file fails, the counts
    // printed, not added.
    read = harness_read(&a, 0, HARNESS_LINE("in-file: 1 passed, 0 failed, 0 skipped"), false, 2);
    CHECK_STR(read.text, "in-file: 1 passed, 0 failed, 0 skipped\nFAIL x.cpp: bin/unit-tests --in-file counted 1 "
                         "tests, not the 2 chosen\n");
    CHECK_EQ(read.passed, 0);
    CHECK_EQ(read.failed, 1);
    CHECK_EQ(read.skipped, 0);

    // The time limit, even with the counts printed.
    read = harness_read(&a, 1, HARNESS_LINE("SKIP a: why") HARNESS_LINE("in-file: 0 passed, 0 failed, 1 skipped"), true);
    CHECK_STR(read.text, "SKIP a: why\nin-file: 0 passed, 0 failed, 1 skipped\nFAIL x.cpp: bin/unit-tests --in-file "
                         "took longer than 600 seconds\n");
    CHECK_EQ(read.skipped, 0);
    CHECK_EQ(read.failed, 1);
    arena_free(&a);
}

#ifndef _WIN32
TEST(harness_in_file_ends_with_its_parent) {
    // A file's process ends when the process that started it does, however
    // that ends: a Ctrl-C in the terminal reaches only bin/unit-tests -j,
    // its files' processes being in process groups of their own (they have
    // a time limit), and a SIGKILL reaches nothing else. Here sh is that
    // process: it starts this program with --in-file, its test waiting two
    // minutes, and is killed once that test has started, its process having
    // asked to end with its parent (in main) before any test runs: sh waits
    // for the file the test makes first, for up to 20 seconds. The file's
    // process, which holds the pipe sh's output goes to, ends too, so the
    // pipe ends long before the time limit.
    Arena a = arena_make();
    CHECK(os_make_directories(str(".build/tests/harness")));
    String ready = str(".build/tests/harness/in_file_ends_with_its_parent");
    Array<String> argv = {};
    array_add(&argv, str("sh"));
    array_add(&argv, str("-c"));
    array_add(&argv, str("rm -f \"$2\"; RIG_UNIT_TESTS_ASK=wait RIG_UNIT_TESTS_READY=\"$2\" RIG_UNIT_TESTS_PARENT=$$ "
                         "\"$0\" --in-file \"$1\" harness_skips_when_asked & i=0; "
                         "while [ ! -e \"$2\" ] && [ $i -lt 400 ]; do sleep 0.05; i=$((i + 1)); done; kill -9 $$"));
    String self = {};
    CHECK(lsp_executable_path(&a, &self));
    array_add(&argv, self);
    array_add(&argv, str(__FILE__));
    array_add(&argv, ready);
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 30, &result));
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 128 + SIGKILL);
    CHECK_STR(result.out, "");
    // The test started, so its process ended by its parent's end alone.
    CHECK(os_file_exists(ready));
    array_free(&argv);
    arena_free(&a);
}

TEST(harness_in_file_runs_nothing_when_its_parent_is_gone) {
    // A file's process whose parent ended before it could ask to end with
    // it has another parent already, not the one RIG_UNIT_TESTS_PARENT
    // names (here pid 1 names it, or pid 2 when this process is pid 1, as
    // the program a container starts is: never this process, the file's
    // process's parent): it runs nothing, prints nothing, and exits with 1.
    Arena a = arena_make();
    Os_Variable parent = {str("RIG_UNIT_TESTS_PARENT"), str(getpid() == 1 ? "2" : "1"), false};
    os_child_environment(&parent, 1);
    const char *words[] = {"--in-file", __FILE__, "harness_checks_pass"};
    Array<String> argv = harness_command(&a, words, 3);
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 60, &result));
    os_child_environment(nullptr, 0);
    CHECK_EQ(result.exit_code, 1);
    CHECK_STR(result.out, "");
    array_free(&argv);
    arena_free(&a);
}

TEST(harness_parallel_names_the_parent) {
    // bin/unit-tests -j names itself to its files' processes in
    // RIG_UNIT_TESTS_PARENT (run_files): without it, a file's process
    // whose parent died before it asked to end with it would take its new
    // parent for its own and run on. Asked "parent", harness_skips_when_asked
    // says whether the variable named its process's parent; when_asked
    // chooses tests in two files, so each runs in a process of its own.
    Arena a = arena_make();
    Os_Variable ask = {str("RIG_UNIT_TESTS_ASK"), str("parent"), false};
    os_child_environment(&ask, 1);
    const char *words[] = {"-j", "4", "when_asked"};
    Array<String> argv = harness_command(&a, words, 3);
    Process_Result result = {};
    CHECK(os_run_merged(&a, argv, {}, 120, &result));
    os_child_environment(nullptr, 0);
    const char *named = "SKIP harness_skips_when_asked: its parent named\n";
    CHECK(result.out.count >= (s64)strlen(named) && memcmp(result.out.data, named, strlen(named)) == 0);
    array_free(&argv);
    arena_free(&a);
}
#endif
