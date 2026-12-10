// test_lsp_os.cpp: the language server's threads, lock and children
// (src/lsp_os.h, issue #311). The children are this same program,
// bin/unit-tests, with unit.cpp's --lsp-child, the stand-in for rig
// lsp-check, and test_os.cpp's helpers (--fail-with, --spawn-sleeper,
// --cwd): an answer, 8 MiB each way, an exit status, a crash, the time
// limit, a stop from another thread, a grandchild holding the pipes, eight
// children at once, a child that never reads its input, a directory, and a
// program that isn't there. Time limits are generous, for a slow CI.

#include "test.h"

#include "../../src/lsp_os.h"

// unit-tests --lsp-child MODE [ARG], in the arena.
static Array<String> child_argv(Arena *a, const char *mode, const char *arg = nullptr) {
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(a));
    array_add(&argv, str("--lsp-child"));
    array_add(&argv, str(mode));
    if (arg) array_add(&argv, str(arg));
    return argv;
}

// Waits `milliseconds` on a lock nothing wakes: a pause, the same on both
// systems.
static void pause_for(s64 milliseconds) {
    Lsp_Lock *lock = lsp_lock_make();
    s64 until = lsp_milliseconds() + milliseconds;
    lsp_lock(lock);
    for (s64 now = lsp_milliseconds(); now < until; now = lsp_milliseconds()) lsp_wait(lock, until - now);
    lsp_unlock(lock);
    lsp_lock_free(lock);
}

// Whether `s` ends with `suffix`.
static bool ends_in(String s, const char *suffix) {
    s64 n = (s64)strlen(suffix);
    return s.count >= n && memcmp(s.data + s.count - n, suffix, (size_t)n) == 0;
}

TEST(lsp_child_echoes) {
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "echo");
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, str("{\"main\":1}"), 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_STR(result.out, "{\"main\":1}");
    CHECK_STR(result.err, "a #run printed this\n");
    CHECK_EQ(result.exit_code, 0);
    CHECK(!result.timed_out);
    CHECK_EQ(why.count, 0);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_eight_megabytes) {
    // More than any pipe holds, each way: the input is written while the
    // output is read.
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "echo");
    s64 size = 8 * 1024 * 1024;
    u8 *bytes = (u8 *)arena_alloc(&a, (u64)size, 1);
    for (s64 i = 0; i < size; i++) bytes[i] = (u8)('a' + i % 26);
    String input = {bytes, size};
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, input, 30000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.out.count, size);
    CHECK(result.out.count == size && memcmp(result.out.data, bytes, (size_t)size) == 0);
    CHECK_EQ(result.exit_code, 0);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_exit_status) {
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "exit", "7");
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, str("{}"), 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 7);
    CHECK_EQ(result.out.count, 0);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_crash) {
    // A crash is an exit like any other, with the system's status for it.
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "crash");
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, str("{}"), 10000, nullptr, &result, &why), CHILD_EXITED);
#ifdef _WIN32
    CHECK_EQ(result.exit_code, (s32)0xC0000005);  // STATUS_ACCESS_VIOLATION
#else
    CHECK_EQ(result.exit_code, 139);  // 128 + SIGSEGV
#endif
    CHECK(!result.timed_out);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_time_limit) {
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "sleep", "10000");
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 300, nullptr, &result, &why), CHILD_TIMED_OUT);
    s64 took = lsp_milliseconds() - start;
    CHECK(result.timed_out);
    CHECK(took >= 250);
    CHECK(took < 2000);
    array_free(&argv);
    arena_free(&a);
}

// What a thread that stops a child after a pause needs, and whether it's
// done with them: the test frees them only then.
struct Delayed_Stop {
    Lsp_Lock *lock;
    Lsp_Stop *stop;
    s64 delay;
    bool done;
};

static void stop_after_delay(void *data) {
    Delayed_Stop *d = (Delayed_Stop *)data;
    pause_for(d->delay);
    lsp_stop(d->stop);
    lsp_lock(d->lock);
    d->done = true;
    lsp_wake(d->lock);
    lsp_unlock(d->lock);
}

TEST(lsp_child_stopped) {
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "sleep", "10000");
    Delayed_Stop d = {lsp_lock_make(), lsp_stop_make(), 200, false};
    CHECK(d.stop != nullptr);
    if (!d.stop) return;
    CHECK(lsp_thread_start(stop_after_delay, &d));
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 0, d.stop, &result, &why), CHILD_STOPPED);
    s64 took = lsp_milliseconds() - start;
    CHECK(took >= 150);
    CHECK(took < 2000);
    CHECK(!result.timed_out);
    lsp_lock(d.lock);
    while (!d.done) lsp_wait(d.lock, -1);
    lsp_unlock(d.lock);
    // Stopping it again, after the child has gone, does nothing.
    lsp_stop(d.stop);
    lsp_stop(d.stop);
    lsp_stop_free(d.stop);
    lsp_lock_free(d.lock);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_grandchild_killed) {
    // The child ends at once, but the sleeper it started holds the pipes:
    // they end in time only because the whole tree is killed at the limit.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--spawn-sleeper"));
    array_add(&argv, str("30"));
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 500, nullptr, &result, &why), CHILD_TIMED_OUT);
    CHECK(lsp_milliseconds() - start < 2000);
    CHECK(result.timed_out);
    array_free(&argv);
    arena_free(&a);
}

// One of lsp_child_eight_at_once's children, run on a thread of its own:
// what it ran, and how it ended. The checks are the test's, on its own
// thread, since the harness's aren't made for other threads.
struct Child_Run {
    Array<String> argv;
    Lsp_Lock *lock;
    s32 *finished;
    Child_End end;
    bool echoed;  // the output was the input
    s64 took;
};

static void run_one_child(void *data) {
    Child_Run *run = (Child_Run *)data;
    Arena a = arena_make();
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    run->end = lsp_run_child(&a, run->argv, {}, str("hello"), 30000, nullptr, &result, &why);
    run->took = lsp_milliseconds() - start;
    run->echoed = string_eq(result.out, str("hello"));
    arena_free(&a);
    lsp_lock(run->lock);
    (*run->finished)++;
    lsp_wake(run->lock);
    lsp_unlock(run->lock);
}

TEST(lsp_child_eight_at_once) {
    // Started together, each child must hold only its own pipes: one that
    // also held the slow one's would keep it open, and that one's reader
    // would wait the slow one's 3 seconds.
    Arena a = arena_make();
    Lsp_Lock *lock = lsp_lock_make();
    s32 finished = 0, started = 0;
    Child_Run runs[8] = {};
    bool running[8] = {};
    for (s32 i = 0; i < 8; i++) {
        runs[i].argv = i == 0 ? child_argv(&a, "sleep", "3000") : child_argv(&a, "echo");
        runs[i].lock = lock;
        runs[i].finished = &finished;
    }
    for (s32 i = 0; i < 8; i++) {
        running[i] = lsp_thread_start(run_one_child, &runs[i]);
        CHECK(running[i]);
        if (running[i]) started++;
    }
    lsp_lock(lock);
    while (finished < started) lsp_wait(lock, -1);
    lsp_unlock(lock);
    for (s32 i = 0; i < 8; i++) {
        if (!running[i]) continue;
        CHECK_EQ(runs[i].end, CHILD_EXITED);
        CHECK(runs[i].echoed);
        if (i > 0) CHECK(runs[i].took < 2000);
        if (i > 0 && runs[i].took >= 2000) fprintf(stderr, "  child %d took %lld ms\n", i, (long long)runs[i].took);
    }
    for (Child_Run &run : runs) array_free(&run.argv);
    lsp_lock_free(lock);
    arena_free(&a);
}

TEST(lsp_child_that_never_reads) {
    // The child exits without reading its 8 MiB: writing the rest fails
    // (EPIPE on Linux, whose SIGPIPE mustn't end this process), and the
    // child's end is reported as usual.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--fail-with"));
    array_add(&argv, str("3"));
    s64 size = 8 * 1024 * 1024;
    u8 *bytes = (u8 *)arena_alloc(&a, (u64)size, 1);
    memset(bytes, 'x', (size_t)size);
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, {bytes, size}, 30000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 3);
    CHECK_STR(result.err, "oops\n");
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_in_a_directory) {
    Arena a = arena_make();
    os_make_directory(str(".build"));
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--cwd"));
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, str(".build"), {}, 10000, nullptr, &result, &why), CHILD_EXITED);
#ifdef _WIN32
    CHECK(ends_in(result.out, "\\.build\n"));
#else
    CHECK(ends_in(result.out, "/.build\n"));
#endif
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_not_started) {
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, str(".build/no-such-program"));
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, str("{}"), 10000, nullptr, &result, &why), CHILD_NOT_STARTED);
    CHECK(why.count > 0);
    array_free(&argv);
    arena_free(&a);
}

// What lsp_lock_wakes_a_waiter's thread shares with the test.
struct Waker {
    Lsp_Lock *lock;
    bool flag;
};

static void wake_after_a_while(void *data) {
    Waker *w = (Waker *)data;
    pause_for(100);
    lsp_lock(w->lock);
    w->flag = true;
    lsp_wake(w->lock);
    lsp_unlock(w->lock);
}

TEST(lsp_lock_wakes_a_waiter) {
    Waker w = {lsp_lock_make(), false};
    lsp_lock(w.lock);
    CHECK(lsp_thread_start(wake_after_a_while, &w));
    while (!w.flag) lsp_wait(w.lock, -1);
    CHECK(w.flag);
    // Nothing wakes it now: it waits the time given.
    s64 start = lsp_milliseconds();
    lsp_wait(w.lock, 50);
    CHECK(lsp_milliseconds() - start >= 40);
    lsp_unlock(w.lock);
    lsp_lock_free(w.lock);
}

TEST(lsp_processor_count_and_path) {
    Arena a = arena_make();
    CHECK(lsp_processor_count() >= 1);
    String path = lsp_executable_path(&a);
#ifdef _WIN32
    CHECK(ends_in(path, "\\unit-tests.exe"));
#else
    CHECK(ends_in(path, "/unit-tests"));
#endif
    arena_free(&a);
}
