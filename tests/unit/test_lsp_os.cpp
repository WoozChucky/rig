// test_lsp_os.cpp: the language server's threads, lock and children
// (src/lsp_os.h, issue #311). The children are this same program,
// bin/unit-tests, with unit.cpp's --lsp-child, the stand-in for rig
// lsp-check, and its other helpers (--fail-with, --close-and-sleep,
// --close-then-read, --start-and-tell, --cwd): an answer, 8 MiB each way,
// an exit status, a crash, the time limit, a stop from another thread, a
// child that closes its output and runs on, a grandchild holding the pipes
// or running on after the child, eight children at once, a child that
// never reads its input, an empty input, the input after the output has
// ended, SIGPIPE's default in the child (Linux), a directory, a relative
// path, and a program that isn't there. Time limits are generous, for a
// slow CI.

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

// unit-tests --start-and-tell MODE 30, in the arena: a child that starts a
// grandchild with MODE 30 (--sleep or --close-and-sleep), prints its pid,
// and ends at once.
static Array<String> tell_argv(Arena *a, const char *mode) {
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(a));
    array_add(&argv, str("--start-and-tell"));
    array_add(&argv, str(mode));
    array_add(&argv, str("30"));
    return argv;
}

// Whether the process whose pid `out` gives (--start-and-tell's output)
// has ended, or does within 5 seconds: none of the grandchildren here ends
// by itself for 30. Windows: a process's handle is signalled when it ends,
// and there's no handle to get once it's gone. Linux: the killed grandchild
// is a zombie until whatever adopted it reaps it, and its /proc entry, which
// says Z (or X) meanwhile, goes then.
static bool process_gone(Arena *a, String out) {
    long long pid = strtoll(string_cstr(a, out), nullptr, 10);
    if (pid <= 0) return false;
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    if (!process) return true;
    bool gone = WaitForSingleObject(process, 5000) == WAIT_OBJECT_0;
    CloseHandle(process);
    return gone;
#else
    char path[64];
    snprintf(path, sizeof path, "/proc/%lld/stat", pid);
    for (s32 i = 0; i < 500; i++) {
        FILE *f = fopen(path, "r");
        if (!f) return true;
        char line[512] = {};
        size_t n = fread(line, 1, sizeof line - 1, f);
        fclose(f);
        // "pid (name) state ...": the name may hold a ')', the state
        // follows the last one.
        const char *name_end = strrchr(line, ')');
        if (n == 0 || (name_end && name_end[1] == ' ' && (name_end[2] == 'Z' || name_end[2] == 'X'))) return true;
        pause_for(10);
    }
    return false;
#endif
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

TEST(lsp_child_reads_the_end_of_an_empty_input) {
    // Without input the child reads the end at once, and answers: a stdin
    // left open would keep it waiting until the limit.
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "echo");
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK(lsp_milliseconds() - start < 2000);
    CHECK_EQ(result.out.count, 0);
    CHECK_STR(result.err, "a #run printed this\n");
    CHECK_EQ(result.exit_code, 0);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_reads_its_input_after_its_output_ends) {
    // The child closes its stdout and stderr before it reads any of its
    // 8 MiB: the input goes on being written, then ends, all of it.
    Arena a = arena_make();
    s64 size = 8 * 1024 * 1024;
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--close-then-read"));
    array_add(&argv, string_printf(&a, "%lld", (long long)size));
    u8 *bytes = (u8 *)arena_alloc(&a, (u64)size, 1);
    memset(bytes, 'x', (size_t)size);
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, {bytes, size}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 0);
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

// Runs argv with no time limit, stopped from another thread after 200 ms:
// how it ended, and in *took how long the run took. A stop or a thread that
// can't be made fails the test, and nothing is run, rather than waiting
// for a stop that never comes.
static Child_End run_and_stop(Arena *a, Array<String> argv, Process_Result *result, s64 *took) {
    Child_End end = CHILD_NOT_STARTED;
    *took = 0;
    Delayed_Stop d = {lsp_lock_make(), lsp_stop_make(), 200, false};
    CHECK(d.stop != nullptr);
    if (d.stop) {
        bool started = lsp_thread_start(stop_after_delay, &d);
        CHECK(started);
        if (started) {
            String why = {};
            s64 start = lsp_milliseconds();
            end = lsp_run_child(a, argv, {}, {}, 0, d.stop, result, &why);
            *took = lsp_milliseconds() - start;
            lsp_lock(d.lock);
            while (!d.done) lsp_wait(d.lock, -1);
            lsp_unlock(d.lock);
            // Stopping it again, after the child has gone, does nothing.
            lsp_stop(d.stop);
            lsp_stop(d.stop);
        }
        lsp_stop_free(d.stop);
    }
    lsp_lock_free(d.lock);
    return end;
}

TEST(lsp_child_stopped) {
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "sleep", "10000");
    Process_Result result = {};
    s64 took = 0;
    CHECK_EQ(run_and_stop(&a, argv, &result, &took), CHILD_STOPPED);
    CHECK(took >= 150);
    CHECK(took < 2000);
    CHECK(!result.timed_out);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_that_closes_its_output) {
    // Its output ends at once, but it runs on: it's waited for until the
    // limit, or until the stop.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--close-and-sleep"));
    array_add(&argv, str("30"));
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 500, nullptr, &result, &why), CHILD_TIMED_OUT);
    s64 took = lsp_milliseconds() - start;
    CHECK(result.timed_out);
    CHECK(took >= 450);
    CHECK(took < 2000);
    result = {};
    CHECK_EQ(run_and_stop(&a, argv, &result, &took), CHILD_STOPPED);
    CHECK(took >= 150);
    CHECK(took < 2000);
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_grandchild_killed) {
    // The child ends at once, but the sleeper it started holds the pipes
    // for 30 seconds: the run ends at the limit, and the sleeper must be
    // dead afterwards, since the whole tree is killed. At once, too: on
    // Windows, cancelling the pipes' reads, for a pipe held outside the
    // job, would come only a second later.
    Arena a = arena_make();
    Array<String> argv = tell_argv(&a, "--sleep");
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 500, nullptr, &result, &why), CHILD_TIMED_OUT);
    CHECK(lsp_milliseconds() - start < 1400);
    CHECK(result.timed_out);
    CHECK(process_gone(&a, result.out));
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_grandchild_stopped) {
    // As above, but stopped: on Windows while the pipes are waited for,
    // the child having ended.
    Arena a = arena_make();
    Array<String> argv = tell_argv(&a, "--sleep");
    Process_Result result = {};
    s64 took = 0;
    CHECK_EQ(run_and_stop(&a, argv, &result, &took), CHILD_STOPPED);
    CHECK(took < 2000);
    CHECK(process_gone(&a, result.out));
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_grandchild_ends_with_the_child) {
    // The child ends at once, and the grandchild it started closes its
    // output and runs on: the run ends as the child did, and nothing it
    // started outlives it.
    Arena a = arena_make();
    Array<String> argv = tell_argv(&a, "--close-and-sleep");
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 0);
    CHECK(process_gone(&a, result.out));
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

#ifndef _WIN32
TEST(lsp_child_gets_sigpipe_back) {
    // rig lsp ignores SIGPIPE for the whole process, and a thread may have
    // it blocked; the child starts with neither, so a program a #run starts
    // that writes to a closed pipe ends as it would anywhere else. Both are
    // put back for the other tests.
    struct sigaction ignore = {}, action_before = {};
    ignore.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &ignore, &action_before);
    sigset_t pipe_signal, mask_before;
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_signal, &mask_before);
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "signals");
    Process_Result result = {};
    String why = {};
    Child_End end = lsp_run_child(&a, argv, {}, str("{}"), 10000, nullptr, &result, &why);
    pthread_sigmask(SIG_SETMASK, &mask_before, nullptr);
    sigaction(SIGPIPE, &action_before, nullptr);
    CHECK_EQ(end, CHILD_EXITED);
    CHECK_STR(result.out, "SIGPIPE not blocked, default\n");
    array_free(&argv);
    arena_free(&a);
}
#endif

TEST(lsp_child_in_a_directory) {
    // By an absolute path, then by one relative to this process's
    // directory, which stays this process's whatever the child's is. The
    // tests run in the repository, unit-tests in its bin directory.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    String program = unit_tests_path(&a);
    String here = os_current_directory(&a);
    bool inside = program.count > here.count + 1 && (program.data[here.count] == '/' || program.data[here.count] == '\\');
    for (s64 i = 0; inside && i < here.count; i++) {
        // Windows names a drive's letter in either case.
#ifdef _WIN32
        inside = tolower(program.data[i]) == tolower(here.data[i]);
#else
        inside = program.data[i] == here.data[i];
#endif
    }
    CHECK(inside);
    String relative = inside ? String{program.data + here.count + 1, program.count - here.count - 1} : program;
    String paths[2] = {program, relative};
    for (String path : paths) {
        Array<String> argv = {};
        array_add(&argv, path);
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
    }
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
    // A thread that didn't start would never wake it.
    bool started = lsp_thread_start(wake_after_a_while, &w);
    CHECK(started);
    while (started && !w.flag) lsp_wait(w.lock, -1);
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
