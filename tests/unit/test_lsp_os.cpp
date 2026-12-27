// test_lsp_os.cpp: the language server's threads, lock and children
// (src/lsp_os.h, issue #311), and how rig lsp-check sets its stdout aside
// (lsp_check_stdio and lsp_check_write, issue #310). The children are this
// same program, bin/unit-tests, with unit.cpp's --lsp-child, the stand-in
// for rig lsp-check (its modes tell and kept setting their stdout aside as
// rig lsp-check does), and its other helpers (--fail-with,
// --close-and-sleep, --close-then-read, --start-and-tell,
// --leave-stderr-held, --run-child-and-wait, --cwd, --spam): an answer, 8
// MiB each way, stderr cut to its first bytes, an exit status, a crash, the
// time limit, a stop from another thread, a child that closes its output
// and runs on, a grandchild holding the pipes, its stderr alone, or
// running on after the child (holding its input too), eight children at
// once, a child that never reads its input, an empty input, the input
// after the output has ended, a limit past 32 bits, SIGPIPE's default in
// the child (Linux), the child and its grandchild killed with the process
// that runs it (on Windows with os_run_merged's time limit too), the
// stdout it sets aside not inherited, nor setting it aside stopping a
// debugger (Windows), the server's pid it's given, by rig lsp's own code
// too (--lsp-server, Linux), a directory, a relative path, a program that
// isn't there, and no handle or descriptor left open by any of them; then
// the lock's waits and wakes. Time limits are generous, for a slow CI.

#include "test.h"

#include "../../src/lsp_os.h"

// unit-tests --lsp-child MODE [ARG [ARG2]], in the arena.
static Array<String> child_argv(Arena *a, const char *mode, const char *arg = nullptr, const char *arg2 = nullptr) {
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(a));
    array_add(&argv, str("--lsp-child"));
    array_add(&argv, str(mode));
    if (arg) array_add(&argv, str(arg));
    if (arg && arg2) array_add(&argv, str(arg2));
    return argv;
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
// says Z (or X) meanwhile, goes then. macOS has no /proc: there kill finds
// the process until it's reaped, which launchd, who adopts it, does at once.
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
        if (HOST_IS_MACOS) {
            if (kill((pid_t)pid, 0) != 0) return true;
            pause_for(10);
            continue;
        }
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

TEST(lsp_child_stderr_cut) {
    // --spam writes 8,000,000 bytes on each stream: of its stderr only the
    // first 1000 are kept, the rest counted; its stdout is kept whole, and
    // the child, its pipes read to the end, ends by itself.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--spam"));
    array_add(&argv, str("8000000"));
    Process_Result result = {};
    String why = {};
    s64 dropped = -1;
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 30000, nullptr, &result, &why, 1000, &dropped), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 0);
    CHECK_EQ(result.out.count, 8000000);
    CHECK_EQ(result.err.count, 1000);
    CHECK_EQ(dropped, 8000000 - 1000);
    // No cut: all of it, nothing dropped.
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 30000, nullptr, &result, &why, 0, &dropped), CHILD_EXITED);
    CHECK_EQ(result.err.count, 8000000);
    CHECK_EQ(dropped, 0);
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

TEST(lsp_child_time_limit_past_32_bits) {
    // A limit too long for a Windows wait's 32 bits is no shorter for it,
    // and one near the largest an s64 holds doesn't overflow the deadline
    // on Linux: the child, which answers after half a second, isn't late.
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "sleep", "500");
    s64 limits[3] = {(s64)1 << 32, ((s64)1 << 32) + 300, INT64_MAX};
    for (s64 limit : limits) {
        Process_Result result = {};
        String why = {};
        CHECK_EQ(lsp_run_child(&a, argv, {}, str("{}"), limit, nullptr, &result, &why), CHILD_EXITED);
        CHECK_STR(result.out, "{}");
        CHECK(!result.timed_out);
    }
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
            // In steps, which no wake needs to end: a broken lsp_wake fails
            // lsp_lock's tests rather than hanging this one.
            lsp_lock(d.lock);
            while (!d.done) lsp_wait(d.lock, 100);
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

TEST(lsp_child_input_held_by_a_grandchild) {
    // As above, with 8 MiB of input that neither reads, the grandchild
    // holding the child's stdin: the input is written only until the child
    // and its output have ended, so the run ends as the child did, at once,
    // on both systems, rather than at the limit.
    Arena a = arena_make();
    Array<String> argv = tell_argv(&a, "--close-and-sleep");
    s64 size = 8 * 1024 * 1024;
    u8 *bytes = (u8 *)arena_alloc(&a, (u64)size, 1);
    memset(bytes, 'x', (size_t)size);
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {bytes, size}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK(lsp_milliseconds() - start < 5000);
    CHECK_EQ(result.exit_code, 0);
    CHECK(!result.timed_out);
    CHECK(process_gone(&a, result.out));
    array_free(&argv);
    arena_free(&a);
}

TEST(lsp_child_stderr_held_by_a_grandchild) {
    // The child ends, with status 3, while the sleeper it started holds its
    // stderr alone for 30 seconds, as a #run's `system("sleep 30 &")` leaves
    // rig lsp-check's: the run ends as the child did, at once, with its
    // stdout, its status and what its stderr held, rather than at the limit
    // with nothing; and the sleeper is killed.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--leave-stderr-held"));
    array_add(&argv, str("30"));
    Process_Result result = {};
    String why = {};
    s64 start = lsp_milliseconds();
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK(lsp_milliseconds() - start < 5000);
    CHECK(!result.timed_out);
    CHECK_EQ(result.exit_code, 3);
    CHECK(ends_in(result.out, "\n"));
    CHECK_STR(result.err, "the child's own\n");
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
    // In steps, as run_and_stop waits.
    lsp_lock(lock);
    while (finished < started) lsp_wait(lock, 100);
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

// unit-tests --run-child-and-wait FILE [HOW] started, its child's pid and
// its grandchild's awaited in FILE (under .build/tests, named NAME.pid), then
// the process killed: both must be gone within 5 seconds.
static void check_child_dies_with_its_runner(const char *name, const char *how) {
    Arena a = arena_make();
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    String file =
        path_absolute(&a, os_current_directory(&a), string_printf(&a, ".build/tests/%s.pid", name), HOST_IS_WINDOWS);
    CHECK(os_remove_tree(file));
#ifdef _WIN32
    String line = string_printf(&a, "\"" STR_FMT "\" --run-child-and-wait \"" STR_FMT "\" %s",
                                STR_ARG(unit_tests_path(&a)), STR_ARG(file), how ? how : "");
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION server = {};
    bool started = CreateProcessW(nullptr, to_wide(&a, line), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                  nullptr, &startup, &server);
    if (started) CloseHandle(server.hThread);
#else
    const char *program = string_cstr(&a, unit_tests_path(&a));
    // Without HOW, its null ends the list.
    char *argv[] = {(char *)program, (char *)"--run-child-and-wait", (char *)string_cstr(&a, file), (char *)how,
                    nullptr};
    pid_t server = 0;
    bool started = posix_spawn(&server, program, nullptr, nullptr, argv, environ) == 0;
#endif
    CHECK(started);
    if (started) {
        // Both pids, once their lines are whole: within 10 seconds.
        String pids = {};
        for (s32 i = 0; i < 1000 && pids.count == 0; i++) {
            String text = {};
            s64 lines = 0;
            if (os_read_file(&a, file, &text)) {
                for (s64 j = 0; j < text.count; j++) lines += text.data[j] == '\n';
            }
            if (lines == 2 && text.data[text.count - 1] == '\n') {
                pids = text;
            } else {
                pause_for(10);
            }
        }
        CHECK(pids.count > 0);
#ifdef _WIN32
        TerminateProcess(server.hProcess, 1);
        WaitForSingleObject(server.hProcess, INFINITE);
        CloseHandle(server.hProcess);
#else
        kill(server, SIGKILL);
        int status = 0;
        waitpid(server, &status, 0);
#endif
        s64 newline = 0;
        while (newline < pids.count && pids.data[newline] != '\n') newline++;
        String child = string_slice(pids, 0, newline);
        String grandchild = newline < pids.count ? string_slice(pids, newline + 1, pids.count - newline - 1) : String{};
        CHECK(pids.count > 0 && process_gone(&a, child));
        CHECK(pids.count > 0 && process_gone(&a, grandchild));
    }
    os_remove_tree(file);
    arena_free(&a);
}

TEST(lsp_child_dies_with_the_server) {
    // The server killed while a check runs, as an editor may kill rig lsp,
    // and with it the child and what the child started. The server here is
    // unit-tests --run-child-and-wait, whose child, --lsp-child tell, sets
    // its stdout aside as rig lsp-check does (lsp_check_stdio), starts a
    // grandchild that sleeps for 30 seconds, writes both pids to a file,
    // then sleeps for 30 seconds itself. On Windows the job's one handle
    // closes with the server, and Windows then kills the job, both of them
    // (lsp_run_child's JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE). On Linux the
    // server's death is the child's SIGTERM (PR_SET_PDEATHSIG), which kills
    // the child's process group, both of them; but here the child takes that
    // signal with sigwait, as a #run's C may (issue #418), and it's the
    // thread that looks for the server that kills the group.
    check_child_dies_with_its_runner("lsp_child_dies_with_the_server", nullptr);
}

#ifndef _WIN32
TEST(lsp_child_takes_only_the_death_signal) {
    // The thread that takes rig lsp-check's death signal starts with the
    // others blocked (lsp_check_stdio): the child sends itself a SIGUSR1,
    // which its own thread blocks and so should wait, most likely before
    // the new thread has run at all, and then the death signal, whose
    // handler kills the child's group. A thread that blocked nothing for a
    // moment would take the SIGUSR1 there, and the child would die of it.
    // The child's own thread must have its mask back first, for a #run's
    // signals to reach it: it exits with 1 when SIGUSR1 is still blocked.
    // So it does, on Linux, when the death signal wasn't asked for: the
    // thread ends the check without it too (lsp_child_dies_with_the_server),
    // but up to a second later.
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "signalled");
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 128 + SIGKILL);
    array_free(&argv);
    arena_free(&a);
}
#endif

#ifdef _WIN32
TEST(timed_child_dies_with_its_runner) {
    // The same child run with a time limit (os_run_merged's, as bin/unit-tests
    // -j runs a file's process), and its runner killed, as a CI's timeout or
    // Task Manager may kill bin/unit-tests: the time limit's job has one
    // handle too, which closes with the runner, and Windows then kills the
    // job, both of them (run_process's JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE),
    // rather than leave them running on for nobody, writing where the next
    // run's tests write. (On Linux bin/unit-tests --in-file ends with its
    // parent itself: test_harness.cpp's harness_in_file_ends_with_its_parent.)
    check_child_dies_with_its_runner("timed_child_dies_with_its_runner", "timed");
}

// When `process` was made; 0 when that can't be told.
static u64 time_made(HANDLE process) {
    FILETIME made = {}, ended, kernel, user;
    if (!process || !GetProcessTimes(process, &made, &ended, &kernel, &user)) return 0;
    return (u64)made.dwHighDateTime << 32 | made.dwLowDateTime;
}

// The process `runner` started, once there is one, within 10 seconds; else
// 0. Its console's conhost.exe, which Windows starts for it, isn't one. Nor
// is a process older than it: that one's parent has gone, and Windows gave
// its pid to `runner`.
static DWORD first_child_of(PROCESS_INFORMATION runner) {
    // Looked for without a pause: Sleep(1) may take 15 ms, and the moment
    // the test is after is shorter.
    s64 start = lsp_milliseconds();
    while (lsp_milliseconds() - start < 10000) {
        HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W entry = {};
        entry.dwSize = sizeof entry;
        DWORD child = 0;
        for (BOOL more = Process32FirstW(all, &entry); more && !child; more = Process32NextW(all, &entry)) {
            if (entry.th32ParentProcessID != runner.dwProcessId || _wcsicmp(entry.szExeFile, L"conhost.exe") == 0) {
                continue;
            }
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (process && time_made(process) >= time_made(runner.hProcess)) child = entry.th32ProcessID;
            if (process) CloseHandle(process);
        }
        CloseHandle(all);
        if (child) return child;
    }
    return 0;
}

TEST(child_starts_tied_to_its_runner) {
    // The runner killed as soon as its child is there, which may not have
    // run at all yet: it must end all the same (issue #348). A child put in its
    // job only once made was in none for a moment, suspended, and stayed so
    // for good. Each way of running one, a few times, as the moment is
    // short.
    Arena a = arena_make();
    String file = path_absolute(&a, os_current_directory(&a), str(".build/tests/child_starts_tied.pid"), true);
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    const char *ways[] = {"check", "timed", "attached"};
    for (const char *how : ways) {
        for (s32 i = 0; i < 8; i++) {
            String line = string_printf(&a, "\"" STR_FMT "\" --run-child-and-wait \"" STR_FMT "\" %s",
                                        STR_ARG(unit_tests_path(&a)), STR_ARG(file), how);
            STARTUPINFOW startup = {};
            startup.cb = sizeof startup;
            PROCESS_INFORMATION runner = {};
            bool started = CreateProcessW(nullptr, to_wide(&a, line), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                          nullptr, &startup, &runner);
            CHECK(started);
            if (!started) break;
            DWORD child = first_child_of(runner);
            TerminateProcess(runner.hProcess, 1);
            WaitForSingleObject(runner.hProcess, INFINITE);
            CloseHandle(runner.hThread);
            CloseHandle(runner.hProcess);
            bool gone = child && process_gone(&a, string_printf(&a, "%lu", child));
            CHECK(gone);
            if (gone) continue;
            HANDLE left = child ? OpenProcess(PROCESS_TERMINATE, FALSE, child) : nullptr;
            if (left) {
                TerminateProcess(left, 1);
                CloseHandle(left);
            }
            break;
        }
    }
    os_remove_tree(file);
    arena_free(&a);
}
#endif

TEST(lsp_child_kept_stdout_not_inherited) {
    // The stdout rig lsp-check sets aside isn't one a program a #run starts
    // inherits: one that ran on would hold the index's pipe open, and the
    // run would last until its time limit.
    Arena a = arena_make();
    Array<String> argv = child_argv(&a, "kept");
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 10000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, "not inherited\n");
    array_free(&argv);
    arena_free(&a);
}

#ifndef _WIN32
TEST(lsp_check_server_from_its_variable) {
    // RIG_LSP_SERVER_PID's value when it's a pid's digits; else the parent
    // the check started with.
    CHECK_EQ(lsp_check_server("4321", 7), (pid_t)4321);
    CHECK_EQ(lsp_check_server("2147483647", 7), (pid_t)2147483647);
    CHECK_EQ(lsp_check_server(nullptr, 7), (pid_t)7);
    const char *wrong[] = {"", "0", "-5", "+5", " 5", "5 ", "12x", "2147483648", "99999999999999999999"};
    for (const char *value : wrong) CHECK_EQ(lsp_check_server(value, 7), (pid_t)7);
}

TEST(lsp_child_server_gone_before_it_starts) {
    // The check's server is unit-tests --run-kept-as-server PID, whose
    // child, --lsp-child kept, sets its stdout aside as rig lsp-check does.
    // With the server's own pid in RIG_LSP_SERVER_PID, as rig lsp gives it,
    // the child answers, and the variable is gone from its environment, for
    // nothing a #run starts to inherit. With another pid, the server's
    // parent's here, as if the server had died before the child asked for
    // its death signal, which a parent read only then wouldn't see, the
    // child gives up at once, rather than check for no one.
    Arena a = arena_make();
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(&a));
    array_add(&argv, str("--run-kept-as-server"));
    array_add(&argv, str("self"));
    Process_Result result = {};
    String why = {};
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 20000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 0);
    CHECK_STR(result.out, "not inherited\n");
    argv[2] = string_printf(&a, "%lld", (long long)getpid());
    CHECK_EQ(lsp_run_child(&a, argv, {}, {}, 20000, nullptr, &result, &why), CHILD_EXITED);
    CHECK_EQ(result.exit_code, 1);
    CHECK_EQ(result.out.count, 0);
    CHECK_STR(result.err, "can't set stdout aside: No such process\n");
    array_free(&argv);
    arena_free(&a);
}

// Writes `body` on `fd`, framed as an editor frames a message.
static bool write_message(Arena *a, int fd, String body) {
    String message = string_printf(a, "Content-Length: %lld\r\n\r\n" STR_FMT, (long long)body.count, STR_ARG(body));
    for (s64 at = 0; at < message.count;) {
        ssize_t n = write(fd, message.data + at, (size_t)(message.count - at));
        if (n <= 0) return false;
        at += n;
    }
    return true;
}

// Reads `fd` onto `log` until `done` says it has what it waits for, the
// end is read, or `until` (lsp_milliseconds) has passed: whether `done`
// said so, or, with no `done`, whether the end was read.
static bool read_log(Arena *a, int fd, String *log, bool (*done)(String), s64 until) {
    for (;;) {
        if (done && done(*log)) return true;
        s64 now = lsp_milliseconds();
        if (now >= until) return false;
        struct pollfd ready = {fd, POLLIN, 0};
        if (poll(&ready, 1, (int)(until - now)) <= 0) continue;
        char bytes[4096];
        ssize_t n = read(fd, bytes, sizeof bytes);
        if (n <= 0) return !done;
        *log = string_printf(a, STR_FMT "%.*s", STR_ARG(*log), (int)n, bytes);
    }
}

// Whether the log has the stand-in's whole line (unit.cpp's
// lsp_check_stand_in).
static bool log_has_pid_line(String log) {
    s64 at = index_of(log, "RIG_LSP_SERVER_PID");
    return at >= 0 && index_of(string_slice(log, at, log.count - at), "\n") >= 0;
}

TEST(lsp_server_gives_checks_its_pid) {
    // rig lsp's own code, command_lsp, run by unit-tests --lsp-server, so
    // that its checker is unit-tests lsp-check, unit.cpp's stand-in, which
    // says on stderr, a line the server logs, whether RIG_LSP_SERVER_PID,
    // in the environment it started with, was its parent's pid, the
    // server's (lsp_export_server_pid). Nothing else would notice a server
    // that didn't give it: a check's parent is the server unless the
    // server died first. The server is given a document to check, its
    // input kept open until the log has the line, then shut down.
    Arena a = arena_make();
    os_make_directory(str(".build"));
    String dir = path_absolute(&a, os_current_directory(&a), str(".build/lsp_server_gives_checks_its_pid"), false);
    CHECK(os_remove_tree(dir));
    CHECK(os_make_directory(dir));
    String uri = lsp_uri_from_path(&a, path_absolute(&a, dir, str("main.rig"), false));
    const char *program = string_cstr(&a, unit_tests_path(&a));
    char *argv[] = {(char *)program, (char *)"--lsp-server", nullptr};
    int in[2] = {-1, -1}, err[2] = {-1, -1};
    CHECK(os_pipe2(in, O_CLOEXEC) == 0 && os_pipe2(err, O_CLOEXEC) == 0);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, in[0], 0);
    posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, err[1], 2);
    pid_t server = 0;
    int spawned = posix_spawn(&server, program, &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(in[0]);
    close(err[1]);
    CHECK_EQ(spawned, 0);
    String log = {};
    // A server gone early fails a write with EPIPE rather than end this
    // process with SIGPIPE.
    void (*pipe_action)(int) = signal(SIGPIPE, SIG_IGN);
    if (spawned == 0) {
        s64 until = lsp_milliseconds() + 30000;
        String open = string_printf(&a,
                                    "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                                    "{\"uri\":\"" STR_FMT "\",\"languageId\":\"rig\",\"version\":1,"
                                    "\"text\":\"main :: () {}\\n\"}}}",
                                    STR_ARG(uri));
        CHECK(write_message(&a, in[1],
                            str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                "{\"processId\":null,\"rootUri\":null,\"capabilities\":{}}}")));
        CHECK(write_message(&a, in[1], str("{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}")));
        CHECK(write_message(&a, in[1], open));
        CHECK(read_log(&a, err[0], &log, log_has_pid_line, until));
        CHECK(write_message(&a, in[1], str("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"shutdown\"}")));
        CHECK(write_message(&a, in[1], str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}")));
        close(in[1]);
        in[1] = -1;
        bool ended = read_log(&a, err[0], &log, nullptr, until);
        CHECK(ended);
        if (!ended) kill(server, SIGKILL);
        int status = 1;
        waitpid(server, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    if (in[1] >= 0) close(in[1]);
    close(err[0]);
    signal(SIGPIPE, pipe_action);
    bool given = contains(log, ": RIG_LSP_SERVER_PID is the server's pid\n");
    CHECK(given);
    if (!given) fprintf(stderr, "the server's log:\n" STR_FMT, STR_ARG(log));
    os_remove_tree(dir);
    arena_free(&a);
}
#endif

#ifdef _WIN32
TEST(lsp_child_stdout_aside_under_a_debugger) {
    // Setting stdout aside under a debugger, as one debugging rig lsp-check
    // would: a C runtime's close of the protected original raises
    // STATUS_HANDLE_NOT_CLOSABLE in a process being debugged, which
    // lsp_check_stdio handles, so the debugger, this test, sees it at most
    // as a first-chance exception, never as an unhandled one. The child is
    // --lsp-child kept, its input, output and errors NUL, a handle each (a
    // C runtime's _dup2 closes nothing when its 1 and 2 share one); this
    // test is its debugger, passing every exception but the loader's
    // breakpoint on to the child, as a debugger does when it's told to go
    // on.
    Arena a = arena_make();
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
    HANDLE nul[3] = {};
    for (HANDLE &handle : nul) {
        handle = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                             OPEN_EXISTING, 0, nullptr);
        CHECK(handle != INVALID_HANDLE_VALUE);
    }
    String line = string_printf(&a, "\"" STR_FMT "\" --lsp-child kept", STR_ARG(unit_tests_path(&a)));
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nul[0];
    startup.hStdOutput = nul[1];
    startup.hStdError = nul[2];
    PROCESS_INFORMATION child = {};
    bool started = CreateProcessW(nullptr, to_wide(&a, line), nullptr, nullptr, TRUE,
                                  DEBUG_ONLY_THIS_PROCESS | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child);
    CHECK(started);
    s32 unhandled = 0;
    DWORD exit_code = 1;
    while (started) {
        DEBUG_EVENT event = {};
        if (!WaitForDebugEvent(&event, 30000)) {
            TerminateProcess(child.hProcess, 1);
            CHECK(false);  // no event within 30 seconds
            break;
        }
        DWORD go_on = DBG_CONTINUE;
        if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && event.u.CreateProcessInfo.hFile) {
            CloseHandle(event.u.CreateProcessInfo.hFile);
        } else if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && event.u.LoadDll.hFile) {
            CloseHandle(event.u.LoadDll.hFile);
        } else if (event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                   event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT) {
            if (!event.u.Exception.dwFirstChance) unhandled++;
            go_on = DBG_EXCEPTION_NOT_HANDLED;
        } else if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
            exit_code = event.u.ExitProcess.dwExitCode;
        }
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, go_on);
        if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) break;
    }
    CHECK_EQ(unhandled, 0);
    CHECK_EQ(exit_code, 0u);
    if (started) {
        WaitForSingleObject(child.hProcess, INFINITE);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    for (HANDLE handle : nul) {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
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

// How many handles (Windows) or descriptors (the entries of /proc/self/fd
// on Linux, of /dev/fd on macOS, less the one reading it) this process has
// open.
static s64 open_handle_count() {
#ifdef _WIN32
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return (s64)count;
#else
    DIR *dir = opendir(HOST_IS_MACOS ? "/dev/fd" : "/proc/self/fd");
    if (!dir) return -1;
    s64 count = 0;
    while (struct dirent *entry = readdir(dir)) {
        if (entry->d_name[0] != '.') count++;
    }
    closedir(dir);
    return count - 1;
#endif
}

// Runs a child that ends each way a run can end: an answer, an exit status,
// a crash, the time limit, a stop, the limit with the input's pipe full, a
// grandchild holding the output until the limit, one holding the input
// after the child has ended, and a program that isn't there.
static void run_every_end(Arena *a) {
    s64 size = 1024 * 1024;
    u8 *bytes = (u8 *)arena_alloc(a, (u64)size, 1);
    memset(bytes, 'x', (size_t)size);
    String input = {bytes, size};
    Array<String> sleeper = child_argv(a, "sleep", "10000");
    Array<String> closer = {};
    array_add(&closer, unit_tests_path(a));
    array_add(&closer, str("--close-and-sleep"));
    array_add(&closer, str("30"));
    Array<String> missing = {};
    array_add(&missing, str(".build/no-such-program"));
    struct Run {
        Array<String> argv;
        String input;
        s64 milliseconds;
    };
    Run runs[8] = {
        {child_argv(a, "echo"), str("{}"), 10000},
        {child_argv(a, "exit", "7"), str("{}"), 10000},
        {child_argv(a, "crash"), str("{}"), 10000},
        {sleeper, {}, 300},
        {closer, input, 300},
        {tell_argv(a, "--sleep"), {}, 500},
        {tell_argv(a, "--close-and-sleep"), input, 10000},
        {missing, str("{}"), 10000},
    };
    for (Run &run : runs) {
        Process_Result result = {};
        String why = {};
        lsp_run_child(a, run.argv, {}, run.input, run.milliseconds, nullptr, &result, &why);
    }
    Process_Result result = {};
    s64 took = 0;
    CHECK_EQ(run_and_stop(a, sleeper, &result, &took), CHILD_STOPPED);
    for (Run &run : runs) array_free(&run.argv);
}

TEST(lsp_child_leaves_nothing_open) {
    // However a run ends, it closes every handle or descriptor it opened.
    // The first round opens what the system opens only once, for good (the
    // C library's, a thread pool's); after three more, the count hasn't
    // grown by one a round, as a handle any one kind of run left open would
    // make it. Linux's stays the same; on Windows the system may still hold
    // a couple of its own for a while.
    Arena a = arena_make();
    run_every_end(&a);
    s64 before = open_handle_count();
    for (s32 i = 0; i < 3; i++) run_every_end(&a);
    s64 after = open_handle_count();
    CHECK(before > 0);
#ifdef _WIN32
    CHECK(after - before < 3);
#else
    CHECK_EQ(after, before);
#endif
    if (after != before) fprintf(stderr, "  %lld open before, %lld after\n", (long long)before, (long long)after);
    arena_free(&a);
}

// What lsp_lock's tests' threads share with the test: the flag a waiter
// waits for, when it was set, how many threads are waiting for it and how
// many have stopped, and the longest any of them took to see it (-1: one
// gave up without it).
struct Waker {
    Lsp_Lock *lock;
    bool flag;
    s64 set_at;
    s32 waiting;
    s32 finished;
    s64 longest;
};

// With the lock held: waits for w->flag, but no more than 5 seconds in all,
// whether or not anything wakes it, so a wake that never comes fails the
// test rather than hanging it. Whether the flag was set.
static bool wait_for_the_flag(Waker *w) {
    s64 give_up = lsp_milliseconds() + 5000;
    for (s64 now = lsp_milliseconds(); !w->flag && now < give_up; now = lsp_milliseconds()) {
        lsp_wait(w->lock, give_up - now);
    }
    return w->flag;
}

static void wake_after_a_while(void *data) {
    Waker *w = (Waker *)data;
    pause_for(100);
    lsp_lock(w->lock);
    w->flag = true;
    lsp_wake(w->lock);
    lsp_unlock(w->lock);
}

TEST(lsp_lock_wakes_a_waiter) {
    Waker w = {lsp_lock_make(), false, 0, 0, 0, 0};
    lsp_lock(w.lock);
    bool started = lsp_thread_start(wake_after_a_while, &w);
    CHECK(started);
    s64 start = lsp_milliseconds();
    CHECK(started && wait_for_the_flag(&w));
    CHECK(lsp_milliseconds() - start < 2000);
    // Nothing wakes it now: it waits the time given, and not much longer
    // (a wait several times too long would make every due time late).
    start = lsp_milliseconds();
    lsp_wait(w.lock, 200);
    s64 took = lsp_milliseconds() - start;
    CHECK(took >= 180);
    CHECK(took < 600);
    lsp_unlock(w.lock);
    lsp_lock_free(w.lock);
}

// lsp_lock_wakes_every_waiter's waiters: each waits for the flag without a
// wake of its own, so only the test's one lsp_wake can end its wait early.
static void wait_and_tell(void *data) {
    Waker *w = (Waker *)data;
    lsp_lock(w->lock);
    w->waiting++;
    bool seen = wait_for_the_flag(w);
    s64 took = lsp_milliseconds() - w->set_at;
    if (!seen) w->longest = -1;
    else if (w->longest >= 0 && took > w->longest) w->longest = took;
    w->finished++;
    lsp_unlock(w->lock);
}

TEST(lsp_lock_wakes_every_waiter) {
    // Two threads wait on the lock; one lsp_wake must end both waits at
    // once: a wake of only one would leave the other waiting until it gave
    // up, 5 seconds later.
    Waker w = {lsp_lock_make(), false, 0, 0, 0, 0};
    s32 started = 0;
    for (s32 i = 0; i < 2; i++) {
        bool ok = lsp_thread_start(wait_and_tell, &w);
        CHECK(ok);
        if (ok) started++;
    }
    // Both are waiting once both have counted themselves, since a waiter
    // lets the lock go only by waiting. The test waits in steps, which no
    // wake needs to end.
    lsp_lock(w.lock);
    s64 give_up = lsp_milliseconds() + 5000;
    while (w.waiting < started && lsp_milliseconds() < give_up) lsp_wait(w.lock, 100);
    CHECK_EQ(w.waiting, started);
    w.flag = true;
    w.set_at = lsp_milliseconds();
    lsp_wake(w.lock);
    give_up = lsp_milliseconds() + 10000;
    while (w.finished < started && lsp_milliseconds() < give_up) lsp_wait(w.lock, 100);
    CHECK_EQ(w.finished, started);
    CHECK(w.longest >= 0);
    CHECK(w.longest < 2000);
    s64 longest = w.longest;
    lsp_unlock(w.lock);
    if (longest < 0 || longest >= 2000) fprintf(stderr, "  a waiter took %lld ms\n", (long long)longest);
    lsp_lock_free(w.lock);
}

TEST(lsp_processor_count_and_path) {
    Arena a = arena_make();
    CHECK(lsp_processor_count() >= 1);
    String path = {};
    CHECK(lsp_executable_path(&a, &path));
#ifdef _WIN32
    CHECK(ends_in(path, "\\unit-tests.exe"));
#else
    CHECK(ends_in(path, "/unit-tests"));
#endif
    arena_free(&a);
}
