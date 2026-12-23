// jobs.cpp: the job list and its scheduler (jobs.h).

#include "jobs.h"

s64 job_add(Job_List *list, String name, const char *group, void (*run)(Job *, Arena *), const void *data, s64 number) {
    Job job = {};
    job.name = name;
    job.group = group;
    job.run = run;
    job.data = data;
    job.number = number;
    job.alone = true;
    array_add(&list->jobs, job);
    return list->jobs.count - 1;
}

void job_in_pool(Job_List *list, s64 job) {
    list->jobs[job].alone = false;
}

void job_hold(Job_List *list, s64 job, String key) {
    Job *j = &list->jobs[job];
    RIG_ASSERT(j->key_count < 4);
    j->keys[j->key_count++] = key;
}

void job_need(Job_List *list, s64 job, s64 needed) {
    RIG_ASSERT(needed >= 0 && needed < job);
    array_add(&list->jobs[job].needs, needed);
}

void job_print(Job *job, const char *format, ...) {
    // As string_printf: once to measure, then into the room made for it,
    // the room doubling as the text grows, as array_add's does. vsnprintf
    // writes a zero after, which the room has but the count leaves out.
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    int n = vsnprintf(nullptr, 0, format, args);
    va_end(args);
    RIG_ASSERT(n >= 0);
    s64 needed = job->text.count + n + 1;
    if (needed > job->text.capacity) {
        s64 doubled = job->text.capacity == 0 ? 64 : job->text.capacity * 2;
        array_reserve(&job->text, needed > doubled ? needed : doubled);
    }
    vsnprintf((char *)job->text.data + job->text.count, (size_t)n + 1, format, again);
    va_end(again);
    job->text.count += n;
}

// The job this thread runs, for job_running and job_variable_set.
static thread_local Job *job_on_this_thread;

const Job *job_running() {
    return job_on_this_thread;
}

// Whether two names, of environment variables or keys, name the same
// thing: on Windows without regard to case, as Windows has variables and
// file names (object:Name and object:name are one .build/name.obj there),
// ASCII's letters folded (every variable the runners set, and every key,
// is named in ASCII); on Linux byte for byte.
static bool job_names_equal(String x, String y) {
    if (x.count != y.count) return false;
    for (s64 i = 0; i < x.count; i++) {
        u8 c = x.data[i], d = y.data[i];
        if (HOST_IS_WINDOWS) {
            if (c >= 'a' && c <= 'z') c = (u8)(c - 'a' + 'A');
            if (d >= 'a' && d <= 'z') d = (u8)(d - 'a' + 'A');
        }
        if (c != d) return false;
    }
    return true;
}

void job_variable_set(String name, String value, bool unset) {
    Job *job = job_on_this_thread;
    RIG_ASSERT(job);
    Os_Variable change = {string_copy(&job->arena, name), unset ? String{} : string_copy(&job->arena, value), unset};
    array_add(&job->environment, change);
    // Given again each time: the list may have moved as it grew.
    os_child_environment(job->environment.data, job->environment.count);
}

bool job_variable(Arena *a, String name, String *value) {
    Job *job = job_on_this_thread;
    for (s64 i = job ? job->environment.count - 1 : -1; i >= 0; i--) {
        const Os_Variable *change = &job->environment[i];
        if (!job_names_equal(change->name, name)) continue;
        if (change->unset) return false;
        *value = string_copy(a, change->value);
        return true;
    }
    return os_environment(a, name, value);
}

// Runs the job on this thread, in an arena of its own, which the printing
// frees. Its programs get this process's environment, whatever the job
// before it on this thread changed, and its own changes end with it.
static void job_run_here(Job *job) {
    job->arena = arena_make();
    job_on_this_thread = job;
    os_child_environment(nullptr, 0);
    job->run(job, &job->arena);
    os_child_environment(nullptr, 0);
    array_free(&job->environment);
    job_on_this_thread = nullptr;
}

// Writes the job's text to `out`, calls `printed`, then frees its text and
// arena, on the calling thread, once the job has ended.
static void job_print_out(Job *job, FILE *out, void (*printed)(const Job *job, void *context), void *context) {
    if (out) {
        if (job->text.count) fwrite(job->text.data, 1, (size_t)job->text.count, out);
        fflush(out);
    }
    if (printed) printed(job, context);
    array_free(&job->text);
    arena_free(&job->arena);
    job->printed = true;
}

// What the workers share, under `lock`: the list, the jobs running, and
// how many workers are still in the loop.
struct Job_Pool {
    Job_List *list;
    Lsp_Lock *lock;
    void (*before_alone)(void *context);
    void *context;
    s64 first_not_started;  // every job before it has started
    Array<s64> running;     // the jobs running, by index
    bool alone_running;
    s32 workers;            // the workers not yet gone
};

// Whether a running job holds one of `job`'s keys: on Windows one that
// differs in case alone is the same (job_names_equal).
static bool job_keys_held(Job_Pool *pool, Job *job) {
    for (s64 r = 0; r < pool->running.count; r++) {
        Job *other = &pool->list->jobs[pool->running[r]];
        for (s32 i = 0; i < job->key_count; i++) {
            for (s32 k = 0; k < other->key_count; k++) {
                if (job_names_equal(job->keys[i], other->keys[k])) return true;
            }
        }
    }
    return false;
}

// The lowest-numbered job not started that is ready, or -1. Never one past
// the first alone job not started (the barrier): that one is ready only
// when nothing runs, and since every job before it is then either ended
// or ready itself, a lower one, it starts only once all of them have
// ended.
static s64 job_ready(Job_Pool *pool) {
    if (pool->alone_running) return -1;
    Array<Job> *jobs = &pool->list->jobs;
    for (s64 i = pool->first_not_started; i < jobs->count; i++) {
        Job *job = &(*jobs)[i];
        if (job->started) continue;
        if (job->alone) return pool->running.count == 0 ? i : -1;
        bool needs_ended = true;
        for (s64 n = 0; n < job->needs.count && needs_ended; n++) needs_ended = (*jobs)[job->needs[n]].ended;
        if (needs_ended && !job_keys_held(pool, job)) return i;
    }
    return -1;
}

// A worker: takes a ready job, runs it with the lock let go, records its
// end, and so on until every job has started; then it leaves, saying so.
// Every change another thread waits for (a job's end, a worker gone) wakes
// all of them, each waiting on its own condition.
static void job_worker(void *data) {
    Job_Pool *pool = (Job_Pool *)data;
    Array<Job> *jobs = &pool->list->jobs;
    lsp_lock(pool->lock);
    while (pool->first_not_started < jobs->count) {
        s64 i = job_ready(pool);
        if (i < 0) {
            lsp_wait(pool->lock, -1);
            continue;
        }
        Job *job = &(*jobs)[i];
        job->started = true;
        while (pool->first_not_started < jobs->count && (*jobs)[pool->first_not_started].started) {
            pool->first_not_started++;
        }
        array_add(&pool->running, i);
        if (job->alone) pool->alone_running = true;
        lsp_unlock(pool->lock);

        if (job->alone && pool->before_alone) pool->before_alone(pool->context);
        job_run_here(job);

        lsp_lock(pool->lock);
        job->ended = true;
        for (s64 r = 0; r < pool->running.count; r++) {
            if (pool->running[r] == i) {
                pool->running[r] = pool->running[pool->running.count - 1];
                pool->running.count--;
                break;
            }
        }
        if (job->alone) pool->alone_running = false;
        lsp_wake(pool->lock);
    }
    // The last thing it touches: once workers is 0 run_jobs may free the
    // pool, so the lock is let go here and nothing after.
    pool->workers--;
    lsp_wake(pool->lock);
    lsp_unlock(pool->lock);
}

Job_Counts run_jobs(Job_List *list, s32 workers, FILE *out, void (*before_alone)(void *context),
                    void (*printed)(const Job *job, void *context), void *context) {
    Job_Counts counts = {};
    Array<Job> *jobs = &list->jobs;
    if (workers > jobs->count) workers = (s32)jobs->count;

    Job_Pool pool = {};
    pool.list = list;
    pool.before_alone = before_alone;
    pool.context = context;
    if (workers > 1) {
        pool.lock = lsp_lock_make();
        // Each worker is counted before it starts, so it can't leave before
        // it's counted; one that can't be started is taken off again.
        lsp_lock(pool.lock);
        for (s32 w = 0; w < workers; w++) {
            pool.workers++;
            if (!lsp_thread_start(job_worker, &pool)) pool.workers--;
        }
        lsp_unlock(pool.lock);
    }

    if (pool.workers == 0) {
        // One worker, or none started: every job here, in order, printed
        // as it ends.
        for (s64 i = 0; i < jobs->count; i++) {
            Job *job = &(*jobs)[i];
            job->started = true;
            if (job->alone && before_alone) before_alone(context);
            job_run_here(job);
            job->ended = true;
            job_print_out(job, out, printed, context);
        }
    } else {
        // Each job printed once it has ended, in the list's order. Its text
        // and arena are its alone once it has ended, so they're printed and
        // freed with the lock let go.
        for (s64 i = 0; i < jobs->count; i++) {
            Job *job = &(*jobs)[i];
            lsp_lock(pool.lock);
            while (!job->ended) lsp_wait(pool.lock, -1);
            lsp_unlock(pool.lock);
            job_print_out(job, out, printed, context);
        }
        lsp_lock(pool.lock);
        while (pool.workers > 0) lsp_wait(pool.lock, -1);
        lsp_unlock(pool.lock);
    }
    if (pool.lock) lsp_lock_free(pool.lock);
    array_free(&pool.running);

    for (s64 i = 0; i < jobs->count; i++) {
        counts.passed += (*jobs)[i].passed;
        counts.failed += (*jobs)[i].failed;
        counts.skipped += (*jobs)[i].skipped;
        counts.pending += (*jobs)[i].pending;
    }
    return counts;
}

bool jobs_option(Arena *a, Array<String> args, s64 *i, s32 *jobs, String *why) {
    String option = args[*i];
    if (!string_eq(option, str("-j")) && !string_eq(option, str("--jobs"))) return false;
    if (*i + 1 >= args.count) {
        *why = string_printf(a, STR_FMT " needs a number from 1 to 1024", STR_ARG(option));
        *i += 1;
        return true;
    }
    // Digits only, read no further than past 1024, so no number overflows.
    String word = args[*i + 1];
    s64 n = word.count ? 0 : -1;
    for (s64 k = 0; k < word.count && n >= 0 && n <= 1024; k++) {
        u8 c = word.data[k];
        n = c >= '0' && c <= '9' ? n * 10 + (c - '0') : -1;
    }
    *i += 2;
    if (n < 1 || n > 1024) {
        *why = string_printf(a, STR_FMT " needs a number from 1 to 1024, not '" STR_FMT "'", STR_ARG(option),
                             STR_ARG(word));
        return true;
    }
    *jobs = (s32)n;
    *why = {};
    return true;
}

bool only_option(Array<String> args, s64 *i, Array<String> *only, String *why) {
    if (!string_eq(args[*i], str("--only"))) return false;
    if (*i + 1 >= args.count || args[*i + 1].count == 0) {
        *i += *i + 1 >= args.count ? 1 : 2;
        *why = str("--only needs a text");
        return true;
    }
    array_add(only, args[*i + 1]);
    *i += 2;
    *why = {};
    return true;
}

// A byte of a job's name or an --only text as job_name_has compares it: on
// Windows a '\' is a '/'.
static u8 job_name_byte(u8 c) {
    return HOST_IS_WINDOWS && c == '\\' ? '/' : c;
}

bool job_name_has(String name, String text) {
    for (s64 start = 0; start + text.count <= name.count; start++) {
        s64 k = 0;
        while (k < text.count && job_name_byte(name.data[start + k]) == job_name_byte(text.data[k])) k++;
        if (k == text.count) return true;
    }
    return false;
}

s64 job_list_only(Job_List *list, Array<String> only, Array<bool> *matched) {
    Array<Job> *jobs = &list->jobs;
    s64 first = matched->count;
    for (s64 t = 0; t < only.count; t++) array_add(matched, false);
    // Which jobs are kept, from the last to the first: one whose name has a
    // text, every text it has matched; and every job a kept one needs.
    // Needs point at earlier jobs only, so a job's every keeper is behind
    // it in this pass, and one pass is the whole closure.
    Array<bool> keep = {};
    for (s64 i = 0; i < jobs->count; i++) array_add(&keep, false);
    for (s64 i = jobs->count - 1; i >= 0; i--) {
        Job *job = &(*jobs)[i];
        for (s64 t = 0; t < only.count; t++) {
            if (!job_name_has(job->name, only[t])) continue;
            keep[i] = true;
            (*matched)[first + t] = true;
        }
        if (!keep[i]) continue;
        for (s64 n = 0; n < job->needs.count; n++) keep[job->needs[n]] = true;
    }
    // Then forward: each kept job moved to the next free index, which is
    // recorded as its place, and its needs renumbered through the places,
    // a need being earlier and so already placed.
    Array<s64> place = {};
    s64 kept = 0;
    for (s64 i = 0; i < jobs->count; i++) {
        Job *job = &(*jobs)[i];
        if (!keep[i]) {
            array_free(&job->needs);
            array_add(&place, -1);
            continue;
        }
        for (s64 n = 0; n < job->needs.count; n++) job->needs[n] = place[job->needs[n]];
        array_add(&place, kept);
        (*jobs)[kept++] = *job;
    }
    s64 dropped = jobs->count - kept;
    jobs->count = kept;
    array_free(&keep);
    array_free(&place);
    return dropped;
}

void job_list_free(Job_List *list) {
    for (s64 i = 0; i < list->jobs.count; i++) {
        Job *job = &list->jobs[i];
        array_free(&job->needs);
        array_free(&job->text);
        array_free(&job->environment);
        arena_free(&job->arena);
    }
    array_free(&list->jobs);
}
