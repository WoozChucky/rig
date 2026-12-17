// test_jobs.cpp: the job list both test runners share (tests/jobs.h, issue
// #334): the texts printed in the list's order whatever the order the jobs
// end in, at most `workers` at once; one worker running them in order on
// the calling thread; an alone job running with nothing else, after every
// job before it and before every job after it, with before_alone called
// just before it on its thread; keys keeping their jobs apart and a need
// waiting for its job, with a later job that is ready starting past them;
// each job printed, its arena freed, as soon as it and those before it
// have ended; the counts summed; the -j option; and each job's changes to
// its programs' environment, its own and ending with it.
//
// The jobs pause (pause_for, helpers.cpp) and record, under the test's
// lock, their start and end as numbers in one sequence of events, so
// whether two overlapped is exact, not a matter of milliseconds. The
// checks are made on the test's thread once run_jobs has returned, since
// the harness's aren't made for other threads. What is checked for that
// would hang on the threads' speed (two jobs overlapping, a later job
// ending before an earlier one, or a job printed before a later one ends)
// is made sure of by a gate rather than a pause: a job ends only once the
// jobs its gate names have started, ended or been printed (gate_start,
// gate_end, gate_printed), however slowly the others' threads run, as
// on a loaded machine, where bin/unit-tests runs this file beside the
// others. The scheduler's own orders (a start after an end, the printed
// order) hold whatever the threads' speed.

#include "test.h"

#include "../jobs.h"

static const s32 JOBS_TEST_MAX = 8;

// What one test's jobs did, job by job, and what printed and before_alone
// saw.
struct Jobs_Test {
    Lsp_Lock *lock;
    s64 events;         // the sequence: each start, end and before_alone takes the next number
    s32 running, most;  // the jobs running now, and the most at once
    s64 pause[JOBS_TEST_MAX];
    s64 start[JOBS_TEST_MAX], end[JOBS_TEST_MAX];
    bool on_test_thread[JOBS_TEST_MAX];      // it ran on the test's thread
    bool knew_itself[JOBS_TEST_MAX];         // job_running() was the job, at its start and after its pause
    bool after_before_alone[JOBS_TEST_MAX];  // before_alone ran on its thread right before it
    s64 before_alone_count, before_alone_event;
    // The events before it was printed: it was printed before event e
    // when printed_at <= e.
    s64 printed_at[JOBS_TEST_MAX];
    bool arena_held[JOBS_TEST_MAX];  // its arena held memory still when printed
    Array<s64> printed;    // the jobs printed, in that order
    Array<u8> texts;       // their texts, joined in that order
    bool printed_elsewhere;  // printed was called on another thread than the test's
    // Each job's gate: the jobs, as bits by number, that must have started,
    // ended or been printed before it ends (timed_job), and whether each
    // has.
    u32 gate_start[JOBS_TEST_MAX], gate_end[JOBS_TEST_MAX], gate_printed[JOBS_TEST_MAX];
    u32 started, ended, was_printed;
};

// The longest a job waits at its gate: one that isn't open by then never
// will be, the scheduler having kept the jobs it names from running, and
// the test's checks say so.
static const s64 JOBS_GATE_MILLISECONDS = 30000;

// Set on the test's thread alone, while a test runs.
static thread_local bool jobs_test_thread;
// Set by before_alone on the thread it runs on, taken by the job after.
static thread_local bool jobs_before_alone_here;

static void jobs_begin(Jobs_Test *t) {
    *t = {};
    t->lock = lsp_lock_make();
    jobs_test_thread = true;
}

static void jobs_end(Jobs_Test *t, Job_List *list) {
    job_list_free(list);
    array_free(&t->printed);
    array_free(&t->texts);
    lsp_lock_free(t->lock);
    jobs_test_thread = false;
}

// Whether job k's gate is open: every job it names has started, ended or
// been printed, as it asks. Under the test's lock.
static bool jobs_gate_open(Jobs_Test *t, s64 k) {
    return (t->started & t->gate_start[k]) == t->gate_start[k] && (t->ended & t->gate_end[k]) == t->gate_end[k] &&
           (t->was_printed & t->gate_printed[k]) == t->gate_printed[k];
}

// A job of the tests: records its start, pauses, waits at its gate,
// prints its number and a line, passes, and records its end.
static void timed_job(Job *job, Arena *a) {
    (void)a;
    Jobs_Test *t = (Jobs_Test *)job->data;
    s64 k = job->number;
    lsp_lock(t->lock);
    t->start[k] = t->events++;
    t->started |= 1u << k;
    lsp_wake(t->lock);
    t->running++;
    if (t->running > t->most) t->most = t->running;
    t->on_test_thread[k] = jobs_test_thread;
    t->knew_itself[k] = job_running() == job;
    t->after_before_alone[k] = jobs_before_alone_here;
    jobs_before_alone_here = false;
    lsp_unlock(t->lock);
    pause_for(t->pause[k]);
    lsp_lock(t->lock);
    s64 until = lsp_milliseconds() + JOBS_GATE_MILLISECONDS;
    for (s64 now = lsp_milliseconds(); !jobs_gate_open(t, k) && now < until; now = lsp_milliseconds()) {
        lsp_wait(t->lock, until - now);
    }
    lsp_unlock(t->lock);
    job_print(job, "%lld\n", (long long)k);
    job->passed++;
    lsp_lock(t->lock);
    // Still the job after the pause, though other threads' jobs started
    // and ended meanwhile: job_running() is this thread's.
    t->knew_itself[k] = t->knew_itself[k] && job_running() == job;
    t->running--;
    t->end[k] = t->events++;
    t->ended |= 1u << k;
    lsp_wake(t->lock);
    lsp_unlock(t->lock);
}

static void note_before_alone(void *context) {
    Jobs_Test *t = (Jobs_Test *)context;
    lsp_lock(t->lock);
    t->before_alone_count++;
    t->before_alone_event = t->events++;
    lsp_unlock(t->lock);
    jobs_before_alone_here = true;
}

static void note_printed(const Job *job, void *context) {
    Jobs_Test *t = (Jobs_Test *)context;
    lsp_lock(t->lock);
    t->printed_at[job->number] = t->events;
    t->was_printed |= 1u << job->number;
    lsp_wake(t->lock);
    lsp_unlock(t->lock);
    t->arena_held[job->number] = arena_reserved((Arena *)&job->arena) > 0;
    array_add(&t->printed, job->number);
    lsp_append(&t->texts, job->text.data, job->text.count);
    if (!jobs_test_thread) t->printed_elsewhere = true;
}

// Adds a timed job pausing `pause` ms, in the pool or alone: its number is
// its index.
static s64 add_timed(Job_List *list, Jobs_Test *t, s64 pause, bool pool) {
    s64 k = list->jobs.count;
    RIG_ASSERT(k < JOBS_TEST_MAX);
    t->pause[k] = pause;
    s64 job = job_add(list, str("timed"), "test", timed_job, t, k);
    if (pool) job_in_pool(list, job);
    return job;
}

static Job_Counts jobs_run(Job_List *list, Jobs_Test *t, s32 workers) {
    return run_jobs(list, workers, nullptr, note_before_alone, note_printed, t);
}

// The texts printed, joined.
static String jobs_texts(Jobs_Test *t) {
    return {t->texts.data, t->texts.count};
}

// Whether jobs i and j ran at the same time.
static bool jobs_overlap(Jobs_Test *t, s64 i, s64 j) {
    return t->start[i] < t->end[j] && t->start[j] < t->end[i];
}

// Every job printed once, in the list's order, on the test's thread, with
// its own number for text.
static void check_printed_in_order(Jobs_Test *t, s64 count) {
    CHECK_EQ(t->printed.count, count);
    for (s64 k = 0; k < t->printed.count; k++) CHECK_EQ(t->printed[k], k);
    Arena a = arena_make();
    String expected = {};
    for (s64 k = 0; k < count; k++) expected = string_printf(&a, STR_FMT "%lld\n", STR_ARG(expected), (long long)k);
    CHECK_STR(jobs_texts(t), string_cstr(&a, expected));
    CHECK(!t->printed_elsewhere);
    arena_free(&a);
}

TEST(jobs_print_in_order) {
    // Job k pauses (8 - k) * 30 ms, so the later jobs end first, and job 0
    // ends only once job 3 has: their texts still come in the list's
    // order.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    for (s64 k = 0; k < 8; k++) add_timed(&list, &t, (8 - k) * 30, true);
    t.gate_end[0] = 1u << 3;
    Job_Counts counts = jobs_run(&list, &t, 4);
    check_printed_in_order(&t, 8);
    CHECK(t.end[3] < t.end[0]);
    CHECK(t.most > 1);
    CHECK(t.most <= 4);
    CHECK_EQ(counts.passed, 8);
    CHECK_EQ(counts.failed, 0);
    CHECK_EQ(counts.skipped, 0);
    CHECK_EQ(t.before_alone_count, 0);
    for (s64 k = 0; k < 8; k++) {
        CHECK(t.knew_itself[k]);
        // Printed, its text freed.
        CHECK(list.jobs[k].printed);
        CHECK_EQ(list.jobs[k].text.count, 0);
    }
    CHECK(job_running() == nullptr);
    jobs_end(&t, &list);
}

TEST(jobs_one_worker_is_serial) {
    // Job 2 is alone: before_alone is called before it, and it alone. Each
    // job is printed as it ends, before the next starts.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    for (s64 k = 0; k < 8; k++) add_timed(&list, &t, (8 - k) * 30, k != 2);
    Job_Counts counts = jobs_run(&list, &t, 1);
    check_printed_in_order(&t, 8);
    CHECK_EQ(t.most, 1);
    CHECK_EQ(t.before_alone_count, 1);
    CHECK_EQ(t.before_alone_event + 1, t.start[2]);
    for (s64 k = 0; k < 8; k++) {
        if (k > 0) CHECK(t.start[k] > t.end[k - 1]);
        if (k < 7) CHECK(t.printed_at[k] <= t.start[k + 1]);
        CHECK(t.on_test_thread[k]);
        CHECK(t.knew_itself[k]);
        CHECK_EQ(t.after_before_alone[k], k == 2);
    }
    CHECK_EQ(counts.passed, 8);
    CHECK(job_running() == nullptr);
    jobs_end(&t, &list);
}

TEST(jobs_alone_runs_alone) {
    // [p, p, A, p, p]: A waits for both before it, and both after it wait
    // for A, though there are workers to spare. Jobs 0 and 1 each end only
    // once the other has started, and job 4 only once job 1 is printed.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    add_timed(&list, &t, 100, true);
    add_timed(&list, &t, 100, true);
    add_timed(&list, &t, 50, false);
    add_timed(&list, &t, 20, true);
    add_timed(&list, &t, 20, true);
    t.gate_start[0] = 1u << 1;
    t.gate_start[1] = 1u << 0;
    t.gate_printed[4] = 1u << 1;
    Job_Counts counts = jobs_run(&list, &t, 4);
    check_printed_in_order(&t, 5);
    CHECK(jobs_overlap(&t, 0, 1));
    CHECK(t.start[2] > t.end[0]);
    CHECK(t.start[2] > t.end[1]);
    CHECK(t.start[3] > t.end[2]);
    CHECK(t.start[4] > t.end[2]);
    CHECK_EQ(t.before_alone_count, 1);
    CHECK_EQ(t.before_alone_event + 1, t.start[2]);
    for (s64 k = 0; k < 5; k++) CHECK_EQ(t.after_before_alone[k], k == 2);
    // Jobs 0 and 1 printed as they ended, while A and the jobs after it
    // ran, not once the run was over.
    CHECK(t.printed_at[1] <= t.end[4]);
    CHECK_EQ(counts.passed, 5);
    jobs_end(&t, &list);
}

TEST(jobs_keys_exclude) {
    // Jobs 0 and 2 share object:x, though neither holds it first, and 1
    // and 3 share object:y. Job 4 holds none, so it starts while 2 and 3
    // wait for their keys, past them: job 0 ends only once 1 and 4 have
    // started, and they only once 0 has. Job 5 holds Object:X, on Windows
    // the same key as object:x, as the same file's name; on Linux another,
    // as another file's, so there job 0 ends only once 5 has started too.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    s64 job = add_timed(&list, &t, 100, true);
    job_hold(&list, job, str("object:a"));
    job_hold(&list, job, str("root-libraries"));
    job_hold(&list, job, str("tests/network"));
    job_hold(&list, job, str("object:x"));
    job = add_timed(&list, &t, 100, true);
    job_hold(&list, job, str("object:y"));
    job = add_timed(&list, &t, 100, true);
    job_hold(&list, job, str("object:b"));
    job_hold(&list, job, str("object:x"));
    job = add_timed(&list, &t, 100, true);
    job_hold(&list, job, str("object:y"));
    add_timed(&list, &t, 100, true);
    job = add_timed(&list, &t, 100, true);
    job_hold(&list, job, str("Object:X"));
    t.gate_start[0] = (1u << 1) | (1u << 4);
    t.gate_start[1] = 1u << 0;
    t.gate_start[4] = 1u << 0;
    if (!HOST_IS_WINDOWS) t.gate_start[0] |= 1u << 5;
    jobs_run(&list, &t, 4);
    check_printed_in_order(&t, 6);
    CHECK(!jobs_overlap(&t, 0, 2));
    CHECK(!jobs_overlap(&t, 1, 3));
    CHECK(jobs_overlap(&t, 0, 1));
    CHECK(jobs_overlap(&t, 0, 4));
    if (HOST_IS_WINDOWS) {
        CHECK(!jobs_overlap(&t, 0, 5));
        CHECK(!jobs_overlap(&t, 2, 5));
    } else {
        CHECK(jobs_overlap(&t, 0, 5));
    }
    jobs_end(&t, &list);
}

TEST(jobs_need_waits) {
    // Job 1 needs job 0; 2 and 3 need nothing, so they start past 1 and
    // end before 0 does, which waits for them.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    add_timed(&list, &t, 200, true);
    t.gate_end[0] = (1u << 2) | (1u << 3);
    s64 waiting = add_timed(&list, &t, 20, true);
    job_need(&list, waiting, 0);
    add_timed(&list, &t, 20, true);
    add_timed(&list, &t, 20, true);
    jobs_run(&list, &t, 4);
    check_printed_in_order(&t, 4);
    CHECK(t.start[1] > t.end[0]);
    CHECK(t.end[2] < t.end[0]);
    CHECK(t.end[3] < t.end[0]);
    jobs_end(&t, &list);
}

// A job of jobs_counts_summed: by its number, a pass, a fail with its
// reason (made in the job's arena), a skip, and a skip then a pass.
static void counted_job(Job *job, Arena *a) {
    switch (job->number) {
    case 0:
        job_print(job, "PASS passes\n");
        job->passed++;
        break;
    case 1:
        job_print(job, "FAIL fails\n  " STR_FMT "\n", STR_ARG(string_printf(a, "exited with %d", 3)));
        job->failed++;
        break;
    case 2:
        job_print(job, "SKIP skips: no debugger\n");
        job->skipped++;
        break;
    default:
        job_print(job, "SKIP both: no debugger\n");
        job->skipped++;
        job_print(job, "PASS both\n");
        job->passed++;
        break;
    }
}

TEST(jobs_counts_summed) {
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    for (s64 k = 0; k < 4; k++) job_in_pool(&list, job_add(&list, str("counted"), "test", counted_job, nullptr, k));
    Job_Counts counts = run_jobs(&list, 4, nullptr, nullptr, note_printed, &t);
    CHECK_EQ(counts.passed, 2);
    CHECK_EQ(counts.failed, 1);
    CHECK_EQ(counts.skipped, 2);
    CHECK_STR(jobs_texts(&t),
              "PASS passes\nFAIL fails\n  exited with 3\nSKIP skips: no debugger\nSKIP both: no debugger\nPASS both\n");
    // Job 1's arena, which its reason was made in, held memory still when
    // printed, and was freed then, not left for job_list_free.
    CHECK(t.arena_held[1]);
    CHECK_EQ(arena_reserved(&list.jobs[1].arena), 0);
    jobs_end(&t, &list);
}

// What jobs_option made of `words` read from `start`: whether it took
// them, where it left off, the number (-1 untouched) and the complaint
// ("untouched" untouched).
struct Jobs_Option_Read {
    bool taken;
    s64 next;
    s32 jobs;
    String why;
};

static Jobs_Option_Read read_jobs_option(Arena *a, s64 start, const char *w0, const char *w1 = nullptr,
                                         const char *w2 = nullptr) {
    const char *given[] = {w0, w1, w2};
    Array<String> words = {};
    for (const char *w : given) {
        if (w) array_add(&words, str(w));
    }
    Jobs_Option_Read r = {false, start, -1, str("untouched")};
    r.taken = jobs_option(a, words, &r.next, &r.jobs, &r.why);
    array_free(&words);
    return r;
}

TEST(jobs_option) {
    Arena a = arena_make();
    Jobs_Option_Read r = read_jobs_option(&a, 0, "-j", "4");
    CHECK(r.taken);
    CHECK_EQ(r.next, 2);
    CHECK_EQ(r.jobs, 4);
    CHECK_EQ(r.why.count, 0);
    r = read_jobs_option(&a, 1, "bin/rig", "--jobs", "1");
    CHECK(r.taken);
    CHECK_EQ(r.next, 3);
    CHECK_EQ(r.jobs, 1);
    CHECK_EQ(r.why.count, 0);
    r = read_jobs_option(&a, 0, "-j", "1024", "lex");
    CHECK(r.taken);
    CHECK_EQ(r.next, 2);
    CHECK_EQ(r.jobs, 1024);
    // A wrong N is taken, with the complaint, and the number untouched.
    r = read_jobs_option(&a, 0, "-j", "0");
    CHECK(r.taken);
    CHECK_EQ(r.next, 2);
    CHECK_EQ(r.jobs, -1);
    CHECK_STR(r.why, "-j needs a number from 1 to 1024, not '0'");
    r = read_jobs_option(&a, 0, "-j", "x");
    CHECK(r.taken);
    CHECK_STR(r.why, "-j needs a number from 1 to 1024, not 'x'");
    r = read_jobs_option(&a, 0, "-j", "1025");
    CHECK(r.taken);
    CHECK_EQ(r.jobs, -1);
    CHECK_STR(r.why, "-j needs a number from 1 to 1024, not '1025'");
    r = read_jobs_option(&a, 0, "--jobs", "99999999999999999999999");
    CHECK(r.taken);
    CHECK_EQ(r.jobs, -1);
    CHECK_STR(r.why, "--jobs needs a number from 1 to 1024, not '99999999999999999999999'");
    r = read_jobs_option(&a, 0, "-j", "4x");
    CHECK(r.taken);
    CHECK_STR(r.why, "-j needs a number from 1 to 1024, not '4x'");
    r = read_jobs_option(&a, 1, "bin/rig", "-j");
    CHECK(r.taken);
    CHECK_EQ(r.next, 2);
    CHECK_EQ(r.jobs, -1);
    CHECK_STR(r.why, "-j needs a number from 1 to 1024");
    // Neither: not taken, nothing touched.
    r = read_jobs_option(&a, 0, "-x", "4");
    CHECK(!r.taken);
    CHECK_EQ(r.next, 0);
    CHECK_EQ(r.jobs, -1);
    CHECK_STR(r.why, "untouched");
    r = read_jobs_option(&a, 0, "lex");
    CHECK(!r.taken);
    CHECK_EQ(r.next, 0);
    CHECK_STR(r.why, "untouched");
    arena_free(&a);
}

TEST(jobs_option_refused_by_run_tests) {
    // bin/run-tests, beside this program, given a wrong -j or an option it
    // doesn't know: it says so on stderr, after its name, runs nothing, and
    // ends with status 2. A word starting with '-' is never the rig to test.
    Arena a = arena_make();
    String run_tests = path_join(&a, os_executable_directory(&a), str(HOST_IS_WINDOWS ? "run-tests.exe" : "run-tests"));
    struct Refused {
        const char *word0, *word1;
        const char *said;
    };
    const Refused cases[] = {
        {"-j", "0", HARNESS_LINE("bin/run-tests: -j needs a number from 1 to 1024, not '0'")},
        {"--jobs", nullptr, HARNESS_LINE("bin/run-tests: --jobs needs a number from 1 to 1024")},
        {"-x", nullptr, HARNESS_LINE("bin/run-tests: unknown option '-x'")},
    };
    for (const Refused &c : cases) {
        Array<String> argv = {};
        array_add(&argv, run_tests);
        array_add(&argv, str(c.word0));
        if (c.word1) array_add(&argv, str(c.word1));
        Process_Result result = {};
        CHECK(os_run_for(&a, argv, {}, 60, &result));
        CHECK_EQ(result.exit_code, 2);
        CHECK_STR(result.err, c.said);
        CHECK_STR(result.out, "");
        array_free(&argv);
    }
    arena_free(&a);
}

// A job of jobs_environment_is_the_jobs: by its number, sets
// RIG_TEST_CHILD to "zero" for its programs, unsets it, leaves it, sets it
// twice, the second ("again") winning, then changes another variable after
// it, sets it then unsets it, or unsets it then sets it ("five"): the last
// change to a name wins, as the runner's cases rely on when they put a
// variable back. Pauses, so that with several workers the jobs overlap;
// then prints its number, the value job_variable gives, and the value its
// program, unit-tests --print-variable, saw. On Windows job_variable is
// asked in other letters' case, which names the same variable there.
static void environment_job(Job *job, Arena *a) {
    String name = str("RIG_TEST_CHILD");
    switch (job->number) {
    case 0:
        job_variable_set(name, str("zero"), false);
        break;
    case 1:
        job_variable_set(name, {}, true);
        break;
    case 3:
        job_variable_set(name, str("three"), false);
        job_variable_set(name, str("again"), false);
        job_variable_set(str("RIG_TEST_CHILD_UTF8"), str("other"), false);
        break;
    case 4:
        job_variable_set(name, str("four"), false);
        job_variable_set(name, {}, true);
        break;
    case 5:
        job_variable_set(name, {}, true);
        job_variable_set(name, str("five"), false);
        break;
    default:
        break;
    }
    pause_for(50);
    String asked = str(HOST_IS_WINDOWS ? "rig_test_child" : "RIG_TEST_CHILD");
    String value = {};
    if (!job_variable(a, asked, &value)) value = str("(unset)");
    Array<String> argv = helper_argv(a, "--print-variable", "RIG_TEST_CHILD");
    Process_Result r = {};
    bool ran = os_run_for(a, argv, {}, 30, &r);
    array_free(&argv);
    job_print(job, "%lld: " STR_FMT " " STR_FMT, (long long)job->number, STR_ARG(value),
              STR_ARG(ran ? r.out : str("didn't run\n")));
}

TEST(jobs_environment_is_the_jobs) {
    // Each job's changes reach its own programs alone, and end with it:
    // with one worker the jobs run one after the other on this thread, so
    // job 2, after two that changed RIG_TEST_CHILD, gets this process's,
    // and once the last has ended, so does the next program this thread
    // starts; with four they run at once. This process's own environment
    // is never changed, and outside a job job_variable reads it.
    Jobs_Test t;
    Arena a = arena_make();
    Saved_Variable saved = variable_save(&a, "RIG_TEST_CHILD");
    variable_set(&a, "RIG_TEST_CHILD", "process");
    Array<String> argv = helper_argv(&a, "--print-variable", "RIG_TEST_CHILD");
    s32 workers[2] = {1, 4};
    for (s32 w : workers) {
        jobs_begin(&t);
        Job_List list = {};
        for (s64 k = 0; k < 6; k++) {
            job_in_pool(&list, job_add(&list, str("environment"), "test", environment_job, nullptr, k));
        }
        run_jobs(&list, w, nullptr, nullptr, note_printed, &t);
        CHECK_STR(jobs_texts(&t), "0: zero zero\n1: (unset) (unset)\n2: process process\n3: again again\n"
                                  "4: (unset) (unset)\n5: five five\n");
        jobs_end(&t, &list);
        Process_Result r = {};
        CHECK(os_run_for(&a, argv, {}, 30, &r));
        CHECK_STR(r.out, "process\n");
    }
    array_free(&argv);
    String value = {};
    CHECK(job_variable(&a, str("RIG_TEST_CHILD"), &value));
    CHECK_STR(value, "process");
    variable_restore(&a, saved);
    arena_free(&a);
}

// Pass, unless RIG_UNIT_TESTS_ASK is set: test_harness.cpp's
// harness_parallel_prints_as_serial sets it to see bin/unit-tests -j print
// a SKIP line and then a failure from this file, after a SKIP line from
// its own. The two in that order show this file's process writes its
// lines when it prints them, a check's text between them.
TEST(jobs_skip_when_asked) {
    if (getenv("RIG_UNIT_TESTS_ASK")) test_skip("asked to");
}

TEST(jobs_fail_when_asked) {
    CHECK(getenv("RIG_UNIT_TESTS_ASK") == nullptr);
}
