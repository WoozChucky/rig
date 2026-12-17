// test_jobs.cpp: the job list both test runners share (tests/jobs.h, issue
// #334): the texts printed in the list's order whatever the order the jobs
// end in, at most `workers` at once; one worker running them in order on
// the calling thread; an alone job running with nothing else, after every
// job before it and before every job after it, with before_alone called
// just before it on its thread; keys keeping their jobs apart; a need
// waiting for its job; the counts summed; and the -j option.
//
// The jobs pause (pause_for, helpers.cpp) and record, under the test's
// lock, their start and end as numbers in one sequence of events, so
// whether two overlapped is exact, not a matter of milliseconds. The
// checks are made on the test's thread once run_jobs has returned, since
// the harness's aren't made for other threads. The pauses only make an
// overlap likely where one is checked for; the orders checked hold
// whatever the threads' speed.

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
    bool knew_itself[JOBS_TEST_MAX];         // job_running() was the job
    bool after_before_alone[JOBS_TEST_MAX];  // before_alone ran on its thread right before it
    s64 before_alone_count, before_alone_event;
    Array<s64> printed;    // the jobs printed, in that order
    Array<u8> texts;       // their texts, joined in that order
    bool printed_elsewhere;  // printed was called on another thread than the test's
};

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

// A job of the tests: records its start, pauses, prints its number and a
// line, passes, and records its end.
static void timed_job(Job *job, Arena *a) {
    (void)a;
    Jobs_Test *t = (Jobs_Test *)job->data;
    s64 k = job->number;
    lsp_lock(t->lock);
    t->start[k] = t->events++;
    t->running++;
    if (t->running > t->most) t->most = t->running;
    t->on_test_thread[k] = jobs_test_thread;
    t->knew_itself[k] = job_running() == job;
    t->after_before_alone[k] = jobs_before_alone_here;
    jobs_before_alone_here = false;
    lsp_unlock(t->lock);
    pause_for(t->pause[k]);
    job_print(job, "%lld\n", (long long)k);
    job->passed++;
    lsp_lock(t->lock);
    t->running--;
    t->end[k] = t->events++;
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
    // Job k pauses (8 - k) * 30 ms, so the later jobs end first: their
    // texts still come in the list's order.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    for (s64 k = 0; k < 8; k++) add_timed(&list, &t, (8 - k) * 30, true);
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
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    for (s64 k = 0; k < 8; k++) add_timed(&list, &t, (8 - k) * 30, true);
    Job_Counts counts = jobs_run(&list, &t, 1);
    check_printed_in_order(&t, 8);
    CHECK_EQ(t.most, 1);
    for (s64 k = 0; k < 8; k++) {
        if (k > 0) CHECK(t.start[k] > t.end[k - 1]);
        CHECK(t.on_test_thread[k]);
        CHECK(t.knew_itself[k]);
    }
    CHECK_EQ(counts.passed, 8);
    CHECK(job_running() == nullptr);
    jobs_end(&t, &list);
}

TEST(jobs_alone_runs_alone) {
    // [p, p, A, p, p]: A waits for both before it, and both after it wait
    // for A, though there are workers to spare.
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    add_timed(&list, &t, 100, true);
    add_timed(&list, &t, 100, true);
    add_timed(&list, &t, 50, false);
    add_timed(&list, &t, 20, true);
    add_timed(&list, &t, 20, true);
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
    CHECK_EQ(counts.passed, 5);
    jobs_end(&t, &list);
}

TEST(jobs_keys_exclude) {
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    for (s64 k = 0; k < 4; k++) {
        s64 job = add_timed(&list, &t, 100, true);
        job_hold(&list, job, str(k % 2 == 0 ? "object:x" : "object:y"));
    }
    jobs_run(&list, &t, 4);
    check_printed_in_order(&t, 4);
    CHECK(!jobs_overlap(&t, 0, 2));
    CHECK(!jobs_overlap(&t, 1, 3));
    CHECK(jobs_overlap(&t, 0, 1));
    jobs_end(&t, &list);
}

TEST(jobs_need_waits) {
    Jobs_Test t;
    jobs_begin(&t);
    Job_List list = {};
    add_timed(&list, &t, 200, true);
    add_timed(&list, &t, 20, true);
    add_timed(&list, &t, 20, true);
    s64 last = add_timed(&list, &t, 20, true);
    job_need(&list, last, 0);
    jobs_run(&list, &t, 4);
    check_printed_in_order(&t, 4);
    CHECK(t.start[3] > t.end[0]);
    CHECK(t.end[1] < t.end[0]);
    CHECK(t.end[2] < t.end[0]);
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
