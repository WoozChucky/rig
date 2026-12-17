// test_harness.cpp: tests of the test harness itself. bin/unit-tests
// --self-test runs only these, and passes only when the passing one passes
// and the deliberately failing ones fail: a harness that never fails proves
// nothing.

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
    arena_free(&a);
}
