// jobs.h: the list of jobs both test runners run, bin/run-tests
// (runner.cpp) and bin/unit-tests (unit.cpp), and the scheduler that runs
// several of them at once (issue #334).
//
// A job is a part of the run as the runner reports it: for bin/run-tests
// one test, for bin/unit-tests one test file, its chosen tests run in a
// process of their own (run_files). It has a name (the test's, its PASS or
// FAIL line shows; the file's), the group it belongs to, and the function
// that runs it, which prints into the job's own text and adds to the job's
// own counts.
// The runner fills a list in the order the tests are reported, and
// run_jobs runs it with `workers` threads, printing each job's text whole,
// in the list's order, whatever the order the jobs end in. So the output
// is a serial run's, line for line, at any number of workers.
//
// What may run at the same time is said job by job:
// - A job is alone by default: it runs with nothing else running, and
//   nothing after it in the list starts before it ends. So a test may do
//   what one alone may (set the process's environment, change its limits,
//   start a child with inherited handles, end a process by its id), until
//   it is checked and put in the pool (job_in_pool). A variable set for
//   the job's own programs alone (job_variable_set) needs no such care.
// - A job holds keys while it runs: short strings, such as object:NAME for
//   the files rig writes in the root building NAME.rig. No two running
//   jobs hold the same key (job_hold).
// - A job needs earlier jobs: they must have ended before it starts, a
//   setup job's archives before the tests that read them (job_need).
// Before it runs, a list can be cut to the jobs whose names contain some
// texts, bin/run-tests --only's (issue #332), and the jobs they need,
// in the same order (job_list_only).
//
// The scheduler, under one Lsp_Lock (lsp_os.h): each worker takes the
// lowest-numbered job not started that is ready, runs it with the lock let
// go, and records its end. A job is ready when its needs have ended, no
// running job holds one of its keys, no alone job runs, and, when it is
// alone itself, nothing runs. A worker never takes a job past the first
// alone job not started, so an alone job starts once every job before it
// has ended. The calling thread prints: it waits for job 0's end, prints
// its text, then job 1's, and so on. One worker makes no thread at all:
// each job runs on the calling thread, in order, and is printed as it
// ends, as the runners ran before there were workers.

#pragma once

#include "../src/lsp_os.h"

struct Job {
    String name;        // what its PASS or FAIL line names; the caller's memory
    const char *group;  // tests/run, interpreted, rig check, ...: a constant
    // Runs the test, printing into the job's text (job_print) and adding to
    // its counts, in `a`, an arena of the job's own, freed once the text is
    // printed. data and number are the job's own, for run to read.
    void (*run)(Job *job, Arena *a);
    const void *data;
    s64 number;
    bool alone;         // runs with nothing else running; true unless job_in_pool
    String keys[4];     // no two running jobs hold the same key
    s32 key_count;
    Array<s64> needs;   // earlier jobs, by index, that end before it starts
    // What it prints and what it adds to the counts: a SKIP line, then its
    // PASS or FAIL line and the reason, say, with skipped 1 and passed or
    // failed 1. Pending counts the tests tests/macos-pending lists that
    // still fail (pending.h), on macOS.
    Array<u8> text;
    s64 passed, failed, skipped, pending;
    // The changes it made to its programs' environment (job_variable_set),
    // in the order made, their strings in its arena: what
    // os_child_environment gives the programs it starts while it runs.
    Array<Os_Variable> environment;

    // The scheduler's, which nothing else touches.
    bool started, ended, printed;
    Arena arena;
};

struct Job_List {
    Array<Job> jobs;
};

// Adds a job at the end of the list, alone, and gives its index.
s64 job_add(Job_List *list, String name, const char *group, void (*run)(Job *, Arena *), const void *data = nullptr,
            s64 number = 0);
// The job may run beside others: it has been checked for what alone jobs
// may do (the header's list).
void job_in_pool(Job_List *list, s64 job);
// The job holds `key` while it runs; at most four keys a job. On Windows
// two keys that differ in their letters' case alone are the same key, as
// two such file names are the same file: ASCII's letters, as every key is
// ASCII.
void job_hold(Job_List *list, s64 job, String key);
// The job starts only once `needed`, an earlier job, has ended. Earlier
// only, so the list's own order, a serial run's, always satisfies it.
void job_need(Job_List *list, s64 job, s64 needed);

// printf onto the end of the job's text.
void job_print(Job *job, const char *format, ...) __attribute__((format(printf, 2, 3)));

struct Job_Counts {
    s64 passed, failed, skipped, pending;
};

// Runs every job of the list with `workers` threads (at most one a job;
// one, or a list of one job, runs them on the calling thread) and gives
// the counts, summed.
// - Each job's text is written to `out` and flushed, in the list's order,
//   on the calling thread: stdout for the runners; null writes nothing.
// - printed (may be null) is called then, on the calling thread, in the
//   list's order, with `context`, before the job's text and arena are
//   freed. The unit tests read each job's text there.
// - before_alone (may be null) is called before each alone job, with
//   `context`, on the thread that runs it, with nothing else running.
// It returns once every job is printed and every worker has let the lock
// go, so nothing touches the list after. A worker that can't be started
// leaves the jobs to the others; with none, the calling thread runs them.
Job_Counts run_jobs(Job_List *list, s32 workers, FILE *out, void (*before_alone)(void *context),
                    void (*printed)(const Job *job, void *context), void *context);

// The job running on this thread, or null when none is.
const Job *job_running();

// Sets environment variable `name` to `value`, or with `unset` takes it
// away, for the programs the job running on this thread starts from now
// until it ends (os_child_environment), on top of this process's
// environment, which isn't changed: so a job in the pool may set a
// variable for its programs, its own changes unseen by every other job's,
// and none outlives it. The strings are copied into the job's arena. Only
// a running job may call it.
void job_variable_set(String name, String value, bool unset);

// The value environment variable `name` has for the programs the job
// running on this thread starts, in the arena: its last change to it
// (job_variable_set), or else this process's (os_environment). False when
// it's unset for them. Outside a job, this process's. For a test that
// saves a variable before it changes it, to put it back after.
bool job_variable(Arena *a, String name, String *value);

// Reads -j N or --jobs N at args[*i]: how many workers, N from 1 to 1024.
// True when it is one of them, with *i past it, and *jobs set and *why
// empty; or, when N is wrong or missing, *jobs as it was and the complaint
// in *why, in `a`, without the program's name, which the caller puts first
// ("bin/run-tests: -j needs a number from 1 to 1024, not 'x'"). False when
// args[*i] is neither, with *i and *why untouched.
bool jobs_option(Arena *a, Array<String> args, s64 *i, s32 *jobs, String *why);

// Reads --only TEXT at args[*i]: a text the tests to run must have in
// their names (job_list_only). The word after --only is its text, whatever
// it is, as -j takes its word. True when args[*i] is --only, with *i past
// what was read: with a text, the text added to *only and *why empty; with
// none (--only last) or an empty one, which would choose every test,
// *only untouched and "--only needs a text" in *why, a constant, without
// the program's name. False when args[*i] is anything else, with nothing
// touched.
bool only_option(Array<String> args, s64 *i, Array<String> *only, String *why);

// Whether job name `name` contains `text`, byte for byte, so case and all,
// as bin/unit-tests' filter matches. On Windows a '\' in either is read as
// '/', so a path typed with '\' finds a name written with '/', and the
// names that hold a '\' are found with either; on Linux a '\' is an
// ordinary character, as in a file's name there. Every name contains the
// empty text.
bool job_name_has(String name, String text);

// Cuts the list to the jobs whose names contain one of `only`'s texts
// (job_name_has) and every job a kept job needs, its needs' needs too, so
// what a kept job reads is made before it runs. The kept jobs stay in the
// list's order with their names, keys, alone flags, data and numbers;
// their needs are renumbered to the kept jobs' new indexes, still earlier
// ones. The dropped jobs' needs are freed; their names and data are the
// caller's, as ever. Adds only.count entries to *matched, entry k whether
// some job's name contains text k, and gives how many jobs it dropped.
// Only before run_jobs, while every job's text and arena are empty.
s64 job_list_only(Job_List *list, Array<String> only, Array<bool> *matched);

// Frees the list's jobs, their needs, texts and environments; the list is
// empty again.
// Their names and data are the caller's.
void job_list_free(Job_List *list);
