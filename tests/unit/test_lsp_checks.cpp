// test_lsp_checks.cpp: rig lsp's checks (src/lsp_checks.h and the server's
// side of them, issue #311). First the scheduler alone, driven by hand:
// the pause, the newest request deciding, an edit stopping the check that
// runs, the limit, the rank, the program checked longest ago first, the
// earlier due, the rank of requests that come while a check runs, the
// waiting checks cancelled, a program forgotten (and asked for after),
// when nothing runs or waits, and one program's state. Then the server,
// with bin/unit-tests --lsp-child (unit.cpp), the stand-in for rig
// lsp-check, as its child, in
// a workspace of two files, main.rig loading world.rig, at a checkDelay of
// 10 ms: the child's input and answer, the open texts, an untrusted
// workspace, one that turns untrusted while a check runs, a crash and an exit status, an output that isn't a JSON
// object, an answer outlasting the checks that give none, the child's
// stderr in the log and its cut, the time limit, a child that can't start
// (each failure shown on the main file too),
// an edit stopping the check that runs, the check setting (a save on type
// included), the exclude setting, an edited text scanned when its check is
// due, files changed on the disk (an open one included), a document
// closed, a document opened or closed with its file's text asking for no
// check, the child's directory, an edit's pause and rank, the rank of a
// file two programs load, the time limit in the log, and exit stopping the
// children. Then, with the stand-in's mode index, answering with indexes
// the tests write: the index kept decoded, one refused, why a program
// couldn't be loaded, the marks of the open texts a check read and what a
// file of its index maps through now (a document's edits since, a closed
// file's disk, a stale text), the edits forgotten once nothing maps
// through them, and a file's programs by what their indexes list. Then
// rig/idle, the barrier. Last, the diagnostics published from those
// indexes: each file's, closed ones included, cleared once fixed and never
// sent twice the same; a file two programs load, its diagnostics joined;
// positions moved by the edits made while the check ran, one inside an
// edit left out; a document opened under another URI than its file was
// published under, and closed; a program checked alone, showing its main
// file's alone, and one that comes to be checked alone or stops; a related
// line in another file, folded once that file's text isn't the index's;
// nothing published after shutdown, or by a check that ends with the
// check setting off, or by one that ran compile-time code and ended as the
// workspace turned untrusted; and the check setting turned off and on. Then what
// isn't an index's: a check that gives none said on the main file, the
// last index's kept beside it; a program that couldn't be loaded, each of
// rig's reasons on its main file; and errors in a library's files, shown
// where the project reaches them, through the main file or a file it
// loads, their own places said, in an open library file's text as edited
// since.

#include "test.h"

#include "../../src/lsp.h"

// ---------------------------------------------------------------------------
// The scheduler

// The actions `c` holds, "start P#G" and "stop P#G", space-separated, in
// the arena; they're taken.
static String trace(Arena *a, Checks *c) {
    String s = string_printf(a, "");
    for (s64 i = 0; i < c->actions.count; i++) {
        Check_Action *x = &c->actions[i];
        s = string_printf(a, STR_FMT "%s%s %lld#%lld", STR_ARG(s), i ? " " : "",
                          x->kind == CHECK_START ? "start" : "stop", (long long)x->program, (long long)x->generation);
    }
    c->actions.count = 0;
    return s;
}

static Checks checks_make(s32 limit) {
    Checks c = {};
    c.limit = limit;
    return c;
}

TEST(checks_wait_for_the_pause) {
    Arena a = arena_make();
    Checks c = checks_make(2);
    checks_request(&c, 1, 150, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "");
    checks_poll(&c, 149);
    CHECK_STR(trace(&a, &c), "");
    CHECK_EQ(checks_next_wake(&c), 150);
    checks_poll(&c, 150);
    CHECK_STR(trace(&a, &c), "start 1#1");
    CHECK_EQ(checks_next_wake(&c), -1);  // nothing waits
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_newest_request_decides) {
    Arena a = arena_make();
    Checks c = checks_make(2);
    checks_request(&c, 1, 150, 1);
    checks_request(&c, 1, 250, 1);
    CHECK_EQ(checks_next_wake(&c), 250);
    checks_poll(&c, 200);
    CHECK_STR(trace(&a, &c), "");
    checks_poll(&c, 250);
    CHECK_STR(trace(&a, &c), "start 1#1");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_an_edit_stops_a_running_check) {
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 1, 0, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "start 1#1");
    checks_request(&c, 1, 300, 1);
    CHECK_STR(trace(&a, &c), "stop 1#1");
    // Another request while it's being stopped moves the pause again, and
    // stops nothing more.
    checks_request(&c, 1, 305, 1);
    CHECK_STR(trace(&a, &c), "");
    // The stopped check holds its slot until its finish.
    checks_poll(&c, 301);
    CHECK_STR(trace(&a, &c), "");
    CHECK_EQ(checks_next_wake(&c), -1);
    // It ends after the first request's due but before the second's: the
    // program waits for the second.
    CHECK(checks_finished(&c, 1, 1, 302));
    CHECK_EQ(checks_next_wake(&c), 305);
    checks_poll(&c, 302);
    CHECK_STR(trace(&a, &c), "");
    checks_poll(&c, 305);
    CHECK_STR(trace(&a, &c), "start 1#2");
    // A finish that comes before the pause ends: it starts at its due.
    checks_request(&c, 1, 400, 1);
    CHECK_STR(trace(&a, &c), "stop 1#2");
    CHECK(checks_finished(&c, 1, 2, 320));
    checks_poll(&c, 399);
    CHECK_STR(trace(&a, &c), "");
    checks_poll(&c, 400);
    CHECK_STR(trace(&a, &c), "start 1#3");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_limit) {
    Arena a = arena_make();
    Checks c = checks_make(2);
    checks_request(&c, 1, 0, 1);
    checks_request(&c, 2, 0, 1);
    checks_request(&c, 3, 0, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "start 1#1 start 2#1");
    CHECK_EQ(c.running, 2);
    CHECK_EQ(checks_next_wake(&c), -1);  // no slot
    CHECK(checks_finished(&c, 2, 1, 50));
    CHECK_EQ(checks_next_wake(&c), 0);
    checks_poll(&c, 50);
    CHECK_STR(trace(&a, &c), "start 3#1");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_rank_first) {
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 1, 0, 1);
    checks_request(&c, 2, 10, 0);
    checks_poll(&c, 10);
    CHECK_STR(trace(&a, &c), "start 2#1");
    // A request of a waiting program with a higher rank keeps the lower.
    checks_request(&c, 3, 20, 0);
    checks_request(&c, 3, 30, 1);
    CHECK(checks_finished(&c, 2, 1, 30));
    checks_poll(&c, 30);
    CHECK_STR(trace(&a, &c), "start 3#1");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_longest_unchecked_first) {
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 1, 0, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "start 1#1");
    CHECK(checks_finished(&c, 1, 1, 100));
    checks_request(&c, 2, 100, 1);
    checks_poll(&c, 100);
    CHECK_STR(trace(&a, &c), "start 2#1");
    CHECK(checks_finished(&c, 2, 1, 200));
    checks_request(&c, 2, 300, 1);
    checks_request(&c, 1, 300, 1);
    checks_request(&c, 3, 300, 1);
    checks_poll(&c, 300);
    CHECK_STR(trace(&a, &c), "start 3#1");  // never checked
    CHECK(checks_finished(&c, 3, 1, 310));
    checks_poll(&c, 310);
    CHECK_STR(trace(&a, &c), "start 1#2");  // finished longest ago
    CHECK(checks_finished(&c, 1, 2, 320));
    checks_poll(&c, 320);
    CHECK_STR(trace(&a, &c), "start 2#2");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_earlier_due_first) {
    // Of the same rank, both never checked: the earlier due, not the
    // lower id.
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 2, 5, 1);
    checks_request(&c, 1, 10, 1);
    checks_poll(&c, 10);
    CHECK_STR(trace(&a, &c), "start 2#1");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_rank_of_a_running_program) {
    // Requests while it runs keep the lowest rank, which it waits with
    // once its check has ended.
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 1, 0, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "start 1#1");
    checks_request(&c, 1, 20, 0);
    checks_request(&c, 1, 20, 1);
    CHECK_STR(trace(&a, &c), "stop 1#1");
    checks_request(&c, 2, 5, 1);  // never checked, and due earlier
    CHECK(checks_finished(&c, 1, 1, 30));
    checks_poll(&c, 30);
    CHECK_STR(trace(&a, &c), "start 1#2");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_cancel_waiting) {
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 1, 0, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "start 1#1");
    checks_request(&c, 1, 10, 0);  // stops it, to wait again
    CHECK_STR(trace(&a, &c), "stop 1#1");
    checks_request(&c, 2, 10, 1);
    checks_cancel_waiting(&c);
    // The running check ends, and nothing starts after it.
    CHECK(checks_finished(&c, 1, 1, 20));
    checks_poll(&c, 20);
    CHECK_STR(trace(&a, &c), "");
    CHECK(checks_idle(&c));
    // A request after it is taken.
    checks_request(&c, 2, 30, 1);
    checks_poll(&c, 30);
    CHECK_STR(trace(&a, &c), "start 2#1");
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_forget) {
    Arena a = arena_make();
    Checks c = checks_make(1);
    checks_request(&c, 1, 0, 1);
    checks_poll(&c, 0);
    CHECK_STR(trace(&a, &c), "start 1#1");
    checks_forget(&c, 1);
    CHECK_STR(trace(&a, &c), "stop 1#1");
    // A request for it now, gone, stops nothing more, and isn't kept.
    checks_request(&c, 1, 5, 0);
    CHECK_STR(trace(&a, &c), "");
    CHECK(!checks_finished(&c, 1, 1, 10));
    CHECK_EQ(c.programs.count, 0);
    // The slot is free.
    checks_request(&c, 2, 10, 1);
    checks_poll(&c, 10);
    CHECK_STR(trace(&a, &c), "start 2#1");
    CHECK(checks_finished(&c, 2, 1, 20));
    // A waiting one goes at once.
    checks_request(&c, 3, 50, 1);
    checks_forget(&c, 3);
    CHECK_STR(trace(&a, &c), "");
    checks_poll(&c, 50);
    CHECK_STR(trace(&a, &c), "");
    // One stopped by a request already isn't stopped twice, and doesn't
    // wait again after its finish.
    checks_request(&c, 4, 60, 1);
    checks_poll(&c, 60);
    CHECK_STR(trace(&a, &c), "start 4#1");
    checks_request(&c, 4, 70, 1);
    CHECK_STR(trace(&a, &c), "stop 4#1");
    checks_forget(&c, 4);
    CHECK_STR(trace(&a, &c), "");
    CHECK(!checks_finished(&c, 4, 1, 80));
    checks_poll(&c, 80);
    CHECK_STR(trace(&a, &c), "");
    // Forgetting a program it doesn't know changes nothing.
    checks_forget(&c, 99);
    CHECK_STR(trace(&a, &c), "");
    CHECK(checks_idle(&c));
    checks_free(&c);
    arena_free(&a);
}

TEST(checks_idle) {
    Checks c = checks_make(1);
    CHECK(checks_idle(&c));
    checks_request(&c, 1, 10, 1);
    CHECK(!checks_idle(&c));
    checks_poll(&c, 10);
    CHECK(!checks_idle(&c));
    CHECK(checks_finished(&c, 1, 1, 20));
    CHECK(checks_idle(&c));
    checks_free(&c);
}

TEST(checks_state_of_each) {
    Checks c = checks_make(1);
    // Never asked for, and unknown: idle.
    CHECK_EQ(checks_state(&c, 1), CHECK_IDLE);
    checks_request(&c, 1, 10, 1);
    CHECK_EQ(checks_state(&c, 1), CHECK_WAITING);
    checks_poll(&c, 10);
    CHECK_EQ(checks_state(&c, 1), CHECK_RUNNING);
    // Another program's state is its own.
    checks_request(&c, 2, 10, 1);
    checks_poll(&c, 10);
    CHECK_EQ(checks_state(&c, 2), CHECK_WAITING);
    CHECK(checks_finished(&c, 1, 1, 20));
    CHECK_EQ(checks_state(&c, 1), CHECK_IDLE);
    CHECK_EQ(checks_state(&c, 7), CHECK_IDLE);
    checks_free(&c);
}

// ---------------------------------------------------------------------------
// The server, with the stand-in child (test_lsp_programs.cpp's helpers)

// A check that ended, as the server's checked hook saw it.
struct Check_Seen {
    s64 program;
    String main;
    Check_Outcome outcome;
    s32 exit_status;
    s64 took;
    s64 started;  // when its worker started its child (Check_Run's)
    String directory;  // where its child ran
    String index;  // the index as JSON; "" for none
    // Its program's answer once the check ended: whether there is one, and
    // how its last check ended.
    bool answered;
    Check_Outcome answer_last;
};

// A server whose child is unit-tests --lsp-child MODE [ARG], in the folder
// .build/tests/lsp/NAME, which holds main.rig, loading world.rig, and
// world.rig. What it writes, logs and checks is kept under `lock`: some
// tests run its loop on a thread of its own (checks_loop_start) and read
// them meanwhile.
struct Checks_Test {
    Arena arena;
    String folder, uri, main, world;  // the paths as the server has them, from the folder's URI
    Array<String> checker;
    Lsp_Server *server;
    Lsp_Lock *lock;
    Array<u8> written;
    Array<u8> log;
    Array<Check_Seen> seen;
    Arena seen_arena;
    // The loop's own thread: done once lsp_loop has returned `status`.
    bool done;
    int status;
};

static const char *const CHECKS_MAIN = "#load \"world.rig\";\nmain :: () {}\n";
// main.rig's text edited, as an open document's: it loads world.rig still.
// A document opened with its file's text has nothing checked, since its
// programs read the same (lsp_checks_open_unchanged).
static const char *const CHECKS_MAIN_EDITED = "#load \"world.rig\";\nmain :: () { greet(); }\n";

static bool checks_test_write(void *data, String bytes) {
    Checks_Test *t = (Checks_Test *)data;
    lsp_lock(t->lock);
    for (s64 i = 0; i < bytes.count; i++) array_add(&t->written, bytes.data[i]);
    lsp_unlock(t->lock);
    return true;
}

static void checks_test_log(void *data, String line) {
    Checks_Test *t = (Checks_Test *)data;
    lsp_lock(t->lock);
    for (s64 i = 0; i < line.count; i++) array_add(&t->log, line.data[i]);
    lsp_wake(t->lock);
    lsp_unlock(t->lock);
}

static void checks_test_checked(void *data, const Check_Run *run) {
    Checks_Test *t = (Checks_Test *)data;
    lsp_lock(t->lock);
    Check_Seen seen = {};
    seen.program = run->program;
    seen.main = string_copy(&t->seen_arena, run->main);
    seen.outcome = run->outcome;
    seen.exit_status = run->result.exit_code;
    seen.took = run->took;
    seen.started = run->started;
    seen.directory = string_copy(&t->seen_arena, run->directory);
    if (run->index) {
        Json_Writer w = {};
        json_write_json(&w, run->index);
        seen.index = json_take(&t->seen_arena, &w);
    }
    Program_Answer *answer = lsp_program_answer(t->server, run->program);
    seen.answered = answer != nullptr;
    if (answer) seen.answer_last = answer->last;
    array_add(&t->seen, seen);
    lsp_wake(t->lock);
    lsp_unlock(t->lock);
}

// Begins a test whose child runs MODE [ARG [ARG2]]; with no MODE, a
// program that isn't there. Mode index's DIR, its ARG, is the test's
// folder, where the test writes each NAME.json (checks_write_index), and
// ARG2 its MS. At most `limit` checks run at once.
static void checks_begin(Checks_Test *t, const char *name, const char *mode, const char *arg = nullptr,
                         const char *arg2 = nullptr, s32 limit = 2) {
    *t = {};
    t->arena = arena_make();
    t->folder = programs_folder(&t->arena, name);
    programs_write(&t->arena, t->folder, "main.rig", CHECKS_MAIN);
    programs_write(&t->arena, t->folder, "world.rig", "greet :: () {}\n");
    t->uri = lsp_uri_from_path(&t->arena, t->folder);
    CHECK(lsp_path_from_uri(&t->arena, t->uri, &t->folder));
    t->main = path_join(&t->arena, t->folder, str("main.rig"));
    t->world = path_join(&t->arena, t->folder, str("world.rig"));
    if (mode && strcmp(mode, "index") == 0) arg = string_cstr(&t->arena, t->folder);
    if (mode) {
        t->checker = child_argv(&t->arena, mode, arg, arg2);
    } else {
        array_add(&t->checker, str(".build/no-such-program"));
    }
    t->lock = lsp_lock_make();
    Lsp_Setup setup = {};
    setup.checker = t->checker;
    setup.max_children = limit;
    setup.write = checks_test_write;
    setup.write_data = t;
    setup.log = checks_test_log;
    setup.log_data = t;
    setup.checked = checks_test_checked;
    setup.checked_data = t;
    t->server = lsp_server_make(&setup);
}

// Posts initialize, with `options` (JSON members, after checkDelay's), and
// initialized.
static void checks_initialize(Checks_Test *t, const char *options) {
    String all = string_printf(&t->arena, "{\"checkDelay\":10%s%s}", *options ? "," : "", options);
    programs_post(t->server, programs_initialize(&t->arena, t->uri, string_cstr(&t->arena, all)));
    programs_post(t->server, str(PROGRAMS_INITIALIZED));
}

// The log so far, in the test's arena.
static String checks_log(Checks_Test *t) {
    lsp_lock(t->lock);
    String log = string_copy(&t->arena, String{t->log.data, t->log.count});
    lsp_unlock(t->lock);
    return log;
}

// "rig lsp: " then `text` with each %s the path given, then a line break.
static const char *checks_line(Checks_Test *t, const char *text, String path) {
    String body = string_printf(&t->arena, text, string_cstr(&t->arena, path));
    return string_cstr(&t->arena, string_printf(&t->arena, "rig lsp: " STR_FMT "\n", STR_ARG(body)));
}

// An open document's file and its text.
struct Open_Text {
    String path;
    const char *text;
};

// What the server gives the child, and so what echo answers: `main`'s
// check in `mode`, with the `open_count` texts of `open`, in that order.
static String checks_input(Arena *a, String main, const char *mode, bool run_compile_time_code,
                           const Open_Text *open = nullptr, s64 open_count = 0) {
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("main"));
    json_write_string(&w, main);
    json_write_key(&w, str("mode"));
    json_write_string(&w, str(mode));
    json_write_key(&w, str("run_compile_time_code"));
    json_write_bool(&w, run_compile_time_code);
    json_write_key(&w, str("overlays"));
    json_begin_object(&w);
    for (s64 i = 0; i < open_count; i++) {
        json_write_key(&w, open[i].path);
        json_write_string(&w, str(open[i].text));
    }
    json_end_object(&w);
    json_end_object(&w);
    return json_take(a, &w);
}

// A didChange of the file at `path` to the whole `text`, as `version`.
static String checks_change(Arena *a, String path, s64 version, const char *text) {
    Json_Writer w = {};
    json_write_string(&w, str(text));
    String text_json = json_take(a, &w);
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"" STR_FMT "\",\"version\":%lld},\"contentChanges\":[{\"text\":" STR_FMT "}]}}",
                         STR_ARG(lsp_uri_from_path(a, path)), (long long)version, STR_ARG(text_json));
}

// A didSave of the file at `path`.
static String checks_save(Arena *a, String path) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didSave\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"" STR_FMT "\"}}}",
                         STR_ARG(lsp_uri_from_path(a, path)));
}

static void checks_loop_thread(void *data) {
    Checks_Test *t = (Checks_Test *)data;
    int status = lsp_loop(t->server);
    lsp_lock(t->lock);
    t->status = status;
    t->done = true;
    lsp_wake(t->lock);
    lsp_unlock(t->lock);
}

// Runs the server's loop on a thread of its own: the test posts meanwhile.
static void checks_loop_start(Checks_Test *t) {
    t->done = false;
    CHECK(lsp_thread_start(checks_loop_thread, t));
}

// Waits for the loop's thread to end: whether it did within `milliseconds`.
// It's waited for anyway, however long it takes, since it uses the test's
// memory; when it's late, the input's end is posted, which ends a loop that
// waits for more input.
static bool checks_loop_wait(Checks_Test *t, s64 milliseconds) {
    s64 until = lsp_milliseconds() + milliseconds;
    lsp_lock(t->lock);
    for (s64 now = lsp_milliseconds(); !t->done && now < until; now = lsp_milliseconds()) {
        lsp_wait(t->lock, until - now);
    }
    bool in_time = t->done;
    lsp_unlock(t->lock);
    if (!in_time) lsp_post(t->server, {LSP_EVENT_INPUT_ENDED, {}, {}, nullptr});
    lsp_lock(t->lock);
    while (!t->done) lsp_wait(t->lock, -1);
    lsp_unlock(t->lock);
    return in_time;
}

// Waits, at most 10 seconds, until the log holds `needle`.
static void checks_wait_for_log(Checks_Test *t, const char *needle) {
    s64 until = lsp_milliseconds() + 10000;
    lsp_lock(t->lock);
    for (s64 now = lsp_milliseconds();
         !contains(String{t->log.data, t->log.count}, needle) && now < until; now = lsp_milliseconds()) {
        lsp_wait(t->lock, until - now);
    }
    CHECK(contains(String{t->log.data, t->log.count}, needle));
    lsp_unlock(t->lock);
}

// Frees the server and the test, once its loop has returned.
static void checks_test_free(Checks_Test *t) {
    lsp_server_free(t->server);
    lsp_lock_free(t->lock);
    array_free(&t->checker);
    array_free(&t->written);
    array_free(&t->log);
    array_free(&t->seen);
    arena_free(&t->seen_arena);
    arena_free(&t->arena);
}

// Ends the server with shutdown and exit, which it answers and takes, and
// frees it.
static void checks_end(Checks_Test *t) {
    programs_post(t->server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t->server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(t->server), 0);
    Lsp_Test_Output out = {};
    out.written = t->written;
    CHECK(contains(lsp_test_bodies(&t->arena, &out), "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n"));
    t->written = {};
    checks_test_free(t);
}

// The bodies the server wrote, a line each; its written bytes taken.
static String checks_bodies(Checks_Test *t) {
    Lsp_Test_Output out = {};
    out.written = t->written;
    t->written = {};
    return lsp_test_bodies(&t->arena, &out);
}

// `text` as it is inside a JSON string, without the quotes.
static String checks_json_text(Arena *a, String text) {
    Json_Writer w = {};
    json_write_string(&w, text);
    String quoted = json_take(a, &w);
    return string_slice(quoted, 1, quoted.count - 2);
}

// The publish that shows how the check of the program whose main file is at
// `path` ended, `message`, alone, at the main file's start: a closed file's,
// with no version; its line break included.
static const char *checks_outcome(Checks_Test *t, String path, const char *message) {
    String body = string_printf(&t->arena,
                                "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":"
                                "{\"uri\":\"" STR_FMT "\",\"diagnostics\":[{\"range\":{\"start\":{\"line\":0,"
                                "\"character\":0},\"end\":{\"line\":0,\"character\":0}},\"severity\":1,\"source\":"
                                "\"rig\",\"message\":\"" STR_FMT "\"}]}}\n",
                                STR_ARG(lsp_uri_from_path(&t->arena, path)),
                                STR_ARG(checks_json_text(&t->arena, str(message))));
    return string_cstr(&t->arena, body);
}

TEST(lsp_checks_run_the_child) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_run_the_child", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) {
        Check_Seen *s = &t.seen[0];
        CHECK_STR(s->main, string_cstr(&t.arena, t.main));
        CHECK_EQ(s->outcome, CHECK_ANSWERED);
        CHECK_EQ(s->exit_status, 0);
        CHECK_STR(s->index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true)));
        // The program keeps the answer.
        Program_Answer *answer = lsp_program_answer(t.server, s->program);
        CHECK(answer && answer->index && answer->last == CHECK_ANSWERED && answer->generation == 1);
    }
    String log = checks_log(&t);
    CHECK(contains(log, checks_line(&t, "program %s", t.main)));
    CHECK(contains(log, string_cstr(&t.arena, string_printf(&t.arena, "rig lsp: checked " STR_FMT " (program) in ",
                                                            STR_ARG(t.main)))));
    CHECK(contains(log, checks_line(&t, "%s: a #run printed this", t.main)));
    checks_end(&t);
}

TEST(lsp_checks_send_the_open_texts) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_send_the_open_texts", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    // world.rig opened, with a text of its own: main.rig, whose file it is,
    // is checked with it.
    const char *text = "greet :: () { x := 1; }";
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, text));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    Open_Text open[] = {{t.world, text}, {t.main, CHECKS_MAIN_EDITED}};
    if (t.seen.count == 2) {
        CHECK_STR(t.seen[1].main, string_cstr(&t.arena, t.main));
        CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);
        CHECK_STR(t.seen[1].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true, open, 1)));
        Program_Answer *answer = lsp_program_answer(t.server, t.seen[1].program);
        CHECK(answer && answer->generation == 2);
    }
    // main.rig opened too: both texts, in the order they were opened.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN_EDITED));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    if (t.seen.count == 3) {
        CHECK_STR(t.seen[2].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true, open, 2)));
    }
    // An untitled document, which is no file, isn't sent; world.rig's edit
    // has main.rig checked again with the other two.
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                                "{\"uri\":\"untitled:Untitled-1\",\"languageId\":\"rig\",\"version\":1,"
                                "\"text\":\"untitled :: 1;\"}}}"));
    programs_post(t.server, checks_change(&t.arena, t.world, 2, text));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    if (t.seen.count == 4) {
        CHECK_STR(t.seen[3].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true, open, 2)));
    }
    checks_end(&t);
}

TEST(lsp_checks_untrusted) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_untrusted", "echo");
    checks_initialize(&t, "\"runCompileTimeCode\":false");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) {
        CHECK_STR(t.seen[0].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", false)));
    }
    // Trusted: every program is checked again, running its compile-time
    // code; a change that keeps it true checks nothing.
    programs_post(t.server, programs_configuration(&t.arena, "{\"runCompileTimeCode\":true}"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) {
        CHECK_STR(t.seen[1].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true)));
    }
    programs_post(t.server, programs_configuration(&t.arena, "{\"runCompileTimeCode\":true,\"checkDelay\":20}"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    // Untrusted again: checked again, running none.
    programs_post(t.server, programs_configuration(&t.arena, "{\"runCompileTimeCode\":false}"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    if (t.seen.count == 3) {
        CHECK_STR(t.seen[2].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", false)));
    }
    checks_end(&t);
}

TEST(lsp_checks_untrusted_stops_the_check) {
    // runCompileTimeCode turns false while a check runs, as when an editor
    // sends its settings only after initialized (issue #347): the check,
    // which runs the program's #runs, is stopped, and one that runs none
    // follows. With the check setting off, at once or since the check began,
    // it's stopped all the same, and none follows.
    struct Case {
        const char *first;  // the settings sent before, or null
        const char *then;
        s64 checks;
    };
    const Case cases[] = {
        {nullptr, "{\"runCompileTimeCode\":false}", 2},
        {nullptr, "{\"runCompileTimeCode\":false,\"check\":\"off\"}", 1},
        {"{\"check\":\"off\"}", "{\"runCompileTimeCode\":false}", 1},
    };
    for (const Case &c : cases) {
        Checks_Test t;
        checks_begin(&t, "lsp_checks_untrusted_stops_the_check", "sleep", "1000");
        checks_initialize(&t, "");
        checks_loop_start(&t);
        checks_wait_for_log(&t, checks_line(&t, "program %s", t.main));
        pause_for(400);
        if (c.first) programs_post(t.server, programs_configuration(&t.arena, c.first));
        programs_post(t.server, programs_configuration(&t.arena, c.then));
        lsp_post(t.server, {LSP_EVENT_QUIT_WHEN_IDLE, {}, {}, nullptr});
        CHECK(checks_loop_wait(&t, 10000));
        CHECK_EQ(t.seen.count, c.checks);
        if (t.seen.count == c.checks) {
            CHECK_EQ(t.seen[0].outcome, CHECK_STOPPED);
            CHECK(!t.seen[0].answered);
        }
        if (t.seen.count == 2) {
            CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);
            CHECK_STR(t.seen[1].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", false)));
        }
        checks_end(&t);
    }
}

TEST(lsp_checks_crash_costs_one_check) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_crash_costs_one_check", "crash");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) {
        CHECK_EQ(t.seen[0].outcome, CHECK_NO_ANSWER);
        CHECK_EQ(t.seen[0].exit_status, HOST_IS_WINDOWS ? (s32)0xC0000005 : 139);
        CHECK_STR(t.seen[0].index, "");
        Program_Answer *answer = lsp_program_answer(t.server, t.seen[0].program);
        CHECK(answer && !answer->index && answer->last == CHECK_NO_ANSWER &&
              answer->exit_status == (HOST_IS_WINDOWS ? (s32)0xC0000005 : 139));
    }
    CHECK(contains(checks_log(&t), checks_line(&t,
                                               HOST_IS_WINDOWS
                                                   ? "rig lsp-check stopped without an answer (exit status "
                                                     "0xC0000005), checking %s"
                                                   : "rig lsp-check stopped without an answer (exit status 139), "
                                                     "checking %s",
                                               t.main)));
    // And the editor shows it on the program's main file.
    CHECK(contains(checks_bodies(&t),
                   checks_outcome(&t, t.main,
                                  HOST_IS_WINDOWS ? "rig lsp-check stopped without an answer (exit status 0xC0000005)"
                                                  : "rig lsp-check stopped without an answer (exit status 139)")));
    // The server goes on: checks_end has the shutdown answered.
    checks_end(&t);

    // Any status but 0 is no answer, the status said.
    checks_begin(&t, "lsp_checks_crash_costs_one_check", "exit", "3");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_NO_ANSWER);
    CHECK(contains(checks_log(&t),
                   checks_line(&t, "rig lsp-check stopped without an answer (exit status 3), checking %s", t.main)));
    CHECK(contains(checks_bodies(&t),
                   checks_outcome(&t, t.main, "rig lsp-check stopped without an answer (exit status 3)")));
    checks_end(&t);
}

TEST(lsp_checks_no_json) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_no_json", "garbage");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_NO_ANSWER);
    CHECK(contains(checks_log(&t), checks_line(&t,
                                               "rig lsp-check's output for %s isn't a JSON object: byte 0: "
                                               "expected a value, found 'n'",
                                               t.main)));
    // The editor is told it's no index at all, the log's why after it.
    CHECK(contains(checks_bodies(&t),
                   checks_outcome(&t, t.main,
                                  "rig lsp-check's output isn't an index: byte 0: expected a value, found 'n'")));
    checks_end(&t);

    checks_begin(&t, "lsp_checks_no_json", "exit", "0");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_NO_ANSWER);
    CHECK(contains(checks_log(&t), checks_line(&t,
                                               "rig lsp-check's output for %s isn't a JSON object: byte 0: "
                                               "expected a value, found the end of the text",
                                               t.main)));
    checks_end(&t);

    // JSON, but no object.
    checks_begin(&t, "lsp_checks_no_json", "print", "[1]");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) {
        CHECK_EQ(t.seen[0].outcome, CHECK_NO_ANSWER);
        CHECK_STR(t.seen[0].index, "");
        Program_Answer *answer = lsp_program_answer(t.server, t.seen[0].program);
        CHECK(answer && !answer->index && answer->last == CHECK_NO_ANSWER);
    }
    CHECK(contains(checks_log(&t),
                   checks_line(&t, "rig lsp-check's output for %s isn't a JSON object: it's an array", t.main)));
    checks_end(&t);
}

TEST(lsp_checks_answer_outlasts_a_failed_check) {
    // A check that gives no answer leaves the program's newest answer, its
    // index and generation, as they were, and says how it ended. The
    // child's mode changes between checks: the server copies the checker,
    // whose strings are the test's, at each start. echo takes no argument;
    // the 3 is for exit and print.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_answer_outlasts_a_failed_check", "echo", "3");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    s64 program = t.seen.count ? t.seen[0].program : -1;
    // The index kept: the answer keeps it decoded, the tree gone with its
    // run, so it's known by where it is.
    Program_Answer *first = lsp_program_answer(t.server, program);
    const Lsp_Index *index = first ? first->index : nullptr;
    CHECK(index != nullptr);
    struct Step {
        const char *mode;
        s32 exit_status;
        const char *why;
    };
    // exit 3: its status; print 3: why its output isn't an index; exit 3
    // again: no why left from the one before.
    Step steps[] = {{"exit", 3, ""}, {"print", 0, "it's a number"}, {"exit", 3, ""}};
    for (s32 i = 0; i < 3; i++) {
        t.checker[2] = str(steps[i].mode);
        programs_post(t.server, programs_watched(&t.arena, t.main, 2));
        programs_run(t.server);
        CHECK_EQ(t.seen.count, i + 2);
        Program_Answer *answer = lsp_program_answer(t.server, program);
        CHECK(answer != nullptr);
        if (!answer) continue;
        CHECK(answer->index == index);
        CHECK_EQ(answer->generation, 1);
        CHECK_EQ(answer->last, CHECK_NO_ANSWER);
        CHECK_EQ(answer->exit_status, steps[i].exit_status);
        CHECK_STR(answer->why, steps[i].why);
    }
    // echo again: the newer answer.
    t.checker[2] = str("echo");
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    Program_Answer *answer = lsp_program_answer(t.server, program);
    CHECK(answer && answer->generation == 5 && answer->last == CHECK_ANSWERED);
    CHECK(answer && answer->index && answer->index->loaded && answer->index->files.count == 0);
    if (t.seen.count == 5) {
        CHECK_STR(t.seen[4].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true)));
    }
    checks_end(&t);
}

TEST(lsp_checks_log_the_child_output) {
    // noisy writes 700 lines of 99 x's on stderr, 70,000 bytes: the log
    // has the first 64 KiB of them, a line of the log each, the last one
    // cut, then how many bytes were left out.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_log_the_child_output", "noisy");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_ANSWERED);
    String log = checks_log(&t);
    char x[100];
    memset(x, 'x', 99);
    x[99] = 0;
    CHECK_EQ(count_of(log, string_cstr(&t.arena, string_printf(&t.arena, "rig lsp: " STR_FMT ": %s\n",
                                                               STR_ARG(t.main), x))),
             655);
    x[36] = 0;
    CHECK(contains(log, string_cstr(&t.arena, string_printf(&t.arena,
                                                            "rig lsp: " STR_FMT ": %s\nrig lsp: " STR_FMT
                                                            ": ... (4464 more bytes)\n",
                                                            STR_ARG(t.main), x, STR_ARG(t.main)))));
    checks_end(&t);
}

TEST(lsp_checks_time_limit) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_time_limit", "sleep", "5000");
    checks_initialize(&t, "\"checkTimeout\":0.3");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) {
        CHECK_EQ(t.seen[0].outcome, CHECK_TIMED_OUT);
        CHECK(t.seen[0].took < 2000);
        Program_Answer *answer = lsp_program_answer(t.server, t.seen[0].program);
        CHECK(answer && !answer->index && answer->last == CHECK_TIMED_OUT);
        if (answer) CHECK_EQ(answer->limit, 300);  // what its message will say
    }
    CHECK(contains(checks_log(&t), checks_line(&t, "checking %s took longer than 0.3 s and was stopped", t.main)));
    CHECK(contains(checks_bodies(&t), checks_outcome(&t, t.main, "checking took longer than 0.3 s and was stopped")));
    checks_end(&t);
}

TEST(lsp_checks_not_started) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_not_started", nullptr);
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_NOT_STARTED);
    String start = string_printf(&t.arena, "rig lsp: couldn't start rig lsp-check for " STR_FMT ": ", STR_ARG(t.main));
    CHECK(contains(checks_log(&t), string_cstr(&t.arena, start)));
    // The main file's diagnostic says so, why after it (the system's words).
    String outcome = str(checks_outcome(&t, t.main, "rig lsp-check couldn't be started: "));
    outcome.count -= str("\"}]}}\n").count;  // up to the message's end, which is the system's
    CHECK(contains(checks_bodies(&t), string_cstr(&t.arena, outcome)));
    checks_end(&t);
}

TEST(lsp_checks_an_edit_stops_the_check) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_an_edit_stops_the_check", "sleep", "1000");
    checks_initialize(&t, "");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    checks_loop_start(&t);
    // The programs are logged once the scan is in, and main.rig's check
    // starts right after.
    checks_wait_for_log(&t, checks_line(&t, "program %s", t.main));
    pause_for(400);
    const char *newer = "#load \"world.rig\";\nmain :: () { greet(); }\n";
    programs_post(t.server, checks_change(&t.arena, t.main, 2, newer));
    lsp_post(t.server, {LSP_EVENT_QUIT_WHEN_IDLE, {}, {}, nullptr});
    CHECK(checks_loop_wait(&t, 10000));
    CHECK_EQ(t.status, 0);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) {
        CHECK_EQ(t.seen[0].outcome, CHECK_STOPPED);
        CHECK(t.seen[0].took < 1000);
        // A stopped check says nothing of the program: it has no answer yet.
        CHECK(!t.seen[0].answered);
        CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);
        Open_Text open[] = {{t.main, newer}};
        CHECK_STR(t.seen[1].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true, open, 1)));
        CHECK(t.seen[1].answered && t.seen[1].answer_last == CHECK_ANSWERED);
    }
    checks_end(&t);
}

TEST(lsp_checks_off_and_on_save) {
    // Off: nothing is ever checked.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_off_and_on_save", "echo");
    checks_initialize(&t, "\"check\":\"off\"");
    programs_run(t.server);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    programs_post(t.server, checks_change(&t.arena, t.main, 2, "main :: () {}\n"));
    programs_run(t.server);
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 0);
    checks_end(&t);

    // On save: the programs are checked once they're found, and then only
    // when a file is saved.
    checks_begin(&t, "lsp_checks_off_and_on_save", "echo");
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    programs_post(t.server, checks_change(&t.arena, t.main, 2, CHECKS_MAIN));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    // Turned off and on again: every program is checked.
    programs_post(t.server, programs_configuration(&t.arena, "{\"check\":\"off\"}"));
    programs_run(t.server);
    programs_post(t.server, programs_configuration(&t.arena, "{\"check\":\"onType\"}"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    checks_end(&t);

    // Turned off while an edit's check waits for its pause: it isn't
    // checked.
    checks_begin(&t, "lsp_checks_off_and_on_save", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN_EDITED));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, "main :: () {}\n"), now);
    lsp_handle(t.server, programs_configuration(&t.arena, "{\"check\":\"off\"}"), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    checks_end(&t);

    // On type, the default: a save asks for nothing, its edits asked
    // already.
    checks_begin(&t, "lsp_checks_off_and_on_save", "echo");
    checks_initialize(&t, "");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    s64 seen = t.seen.count;
    CHECK(seen > 0);
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, seen);
    checks_end(&t);
}

TEST(lsp_checks_exclude) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_exclude", "echo");
    checks_initialize(&t, "\"exclude\":[\"**/world.rig\"]");
    programs_run(t.server);
    String log = checks_log(&t);
    CHECK_EQ(count_of(log, "rig lsp: program "), 1);
    CHECK(contains(log, checks_line(&t, "program %s", t.main)));
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_STR(t.seen[0].main, string_cstr(&t.arena, t.main));

    // Open, world.rig is a program of its own, checked alone.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, "greet :: () {}\n"));
    programs_run(t.server);
    CHECK(contains(checks_log(&t), checks_line(&t, "program %s", t.world)));
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) {
        CHECK_STR(t.seen[1].main, string_cstr(&t.arena, t.world));
        Open_Text open[] = {{t.world, "greet :: () {}\n"}};
        CHECK_STR(t.seen[1].index, string_cstr(&t.arena, checks_input(&t.arena, t.world, "program", true, open, 1)));
    }
    // Closed, its program is gone, with its answer, and nothing more is
    // checked.
    programs_post(t.server, programs_document(&t.arena, "didClose", t.world, ""));
    programs_run(t.server);
    CHECK_EQ(t.server->workspace.programs.count, 1);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) CHECK(!lsp_program_answer(t.server, t.seen[1].program));
    checks_end(&t);
}

TEST(lsp_checks_rescan_when_due) {
    // An edit's text is scanned when the check it asks for is due, not at
    // the edit: then main.rig no longer loads world.rig, which becomes a
    // program of its own, checked too.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_rescan_when_due", "echo");
    checks_initialize(&t, "");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 2, "main :: () {}\n"), lsp_milliseconds());
    CHECK_STR(programs_dump(&t.arena, &t.server->workspace, t.folder), "program main.rig: main.rig, world.rig\n");
    programs_run(t.server);
    CHECK_STR(programs_dump(&t.arena, &t.server->workspace, t.folder), "program main.rig: main.rig\n"
                                                                       "program world.rig: world.rig\n");
    CHECK_EQ(t.seen.count, 3);
    s64 mains = 0, worlds = 0;
    for (s64 i = 1; i < t.seen.count; i++) {
        mains += string_eq(t.seen[i].main, t.main);
        worlds += string_eq(t.seen[i].main, t.world);
    }
    CHECK_EQ(mains, 1);
    CHECK_EQ(worlds, 1);
    checks_end(&t);
}

TEST(lsp_checks_watched_files) {
    // A .rig file that changes on the disk has the programs it belonged to,
    // and belongs to now, checked; a rig.lock every program below it.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_watched_files", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_write(&t.arena, t.folder, "world.rig", "greet :: () { x := 1; }\n");
    programs_post(t.server, programs_watched(&t.arena, t.world, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    // Deleted: main.rig, which it belonged to.
    CHECK(os_remove_tree(t.world));
    programs_post(t.server, programs_watched(&t.arena, t.world, 3));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    // Made again: main.rig, which it belongs to now.
    programs_write(&t.arena, t.folder, "world.rig", "greet :: () {}\n");
    programs_post(t.server, programs_watched(&t.arena, t.world, 1));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    for (s64 i = 0; i < t.seen.count; i++) CHECK_STR(t.seen[i].main, string_cstr(&t.arena, t.main));
    // A rig.lock in a directory below main.rig's changes nothing of it; one
    // in its own has it checked.
    programs_write(&t.arena, t.folder, "sub/rig.lock", "rig.lock 1\n");
    programs_post(t.server, programs_watched(&t.arena, path_join(&t.arena, t.folder, str("sub/rig.lock")), 1));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    programs_write(&t.arena, t.folder, "rig.lock", "rig.lock 1\n");
    programs_post(t.server, programs_watched(&t.arena, path_join(&t.arena, t.folder, str("rig.lock")), 1));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    if (t.seen.count == 5) CHECK_STR(t.seen[4].main, string_cstr(&t.arena, t.main));
    // An open file asks for nothing: its text, not the disk's, is what its
    // checks read (an editor tells of its own saves too).
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN_EDITED));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 6);
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 6);
    checks_end(&t);
}

TEST(lsp_checks_close) {
    // A document closed has the programs it belonged to, and belongs to
    // now, checked with its file's text.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_close", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    const char *newer = "#load \"world.rig\";\nmain :: () { greet(); }\n";
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, newer));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    programs_post(t.server, programs_document(&t.arena, "didClose", t.main, ""));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    if (t.seen.count == 3) {
        CHECK_STR(t.seen[2].main, string_cstr(&t.arena, t.main));
        CHECK_STR(t.seen[2].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true)));
    }
    // world.rig open, then deleted and closed: it belongs to no program
    // now, but main.rig, which it belonged to, is checked without it.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, "greet :: () { x := 1; }\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK(os_remove_tree(t.world));
    programs_post(t.server, programs_document(&t.arena, "didClose", t.world, ""));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    if (t.seen.count == 5) {
        CHECK_STR(t.seen[4].main, string_cstr(&t.arena, t.main));
        CHECK_STR(t.seen[4].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true)));
    }
    checks_end(&t);
}

TEST(lsp_checks_open_unchanged) {
    // A document opened with its file's text, or closed while it holds it,
    // changes nothing its programs see: no check is asked for, and none
    // that runs is stopped. A byte-order mark the editor drops as it opens
    // the file counts for nothing either, as the compiler skips it.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_open_unchanged", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_post(t.server, programs_document(&t.arena, "didClose", t.main, ""));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_write(&t.arena, t.folder, "world.rig", "\xEF\xBB\xBFgreet :: () {}\n");
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, "greet :: () {}\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    // Closed, though, it's checked: offsets into the document's text, which
    // a check may have read meanwhile, don't count the mark's bytes, and a
    // closed file has no edit to map them through.
    programs_post(t.server, programs_document(&t.arena, "didClose", t.world, ""));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    // Opened with another text, it's checked; closed, with the file's text
    // back, checked again.
    const char *newer = "#load \"world.rig\";\nmain :: () { greet(); }\n";
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, newer));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    programs_post(t.server, programs_document(&t.arena, "didClose", t.main, ""));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    // Opened again while open, with the text it holds: nothing changes.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, newer));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, newer));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    checks_end(&t);
}

TEST(lsp_checks_close_while_checked) {
    // A loose document closed while its check runs: its program is gone, so
    // the check's end is neither logged nor kept as an answer.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_close_while_checked", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    String elsewhere = programs_folder(&t.arena, "lsp_checks_close_while_checked_elsewhere");
    CHECK(lsp_path_from_uri(&t.arena, lsp_uri_from_path(&t.arena, elsewhere), &elsewhere));
    programs_write(&t.arena, elsewhere, "loose.rig", "main :: () {}\n");
    String loose = path_join(&t.arena, elsewhere, str("loose.rig"));
    // Opened a second ago, so its check is due at once, and started.
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", loose, "main :: () {}\n"), lsp_milliseconds() - 1000);
    lsp_run_checks(t.server, lsp_milliseconds());
    CHECK_EQ(t.server->runs.count, 1);
    s64 program = t.server->runs.count == 1 ? t.server->runs[0]->program : -1;
    // Its child has answered, and its end waits in the queue, when the
    // document is closed.
    lsp_lock(t.server->lock);
    while (t.server->runs.count == 1 && lsp_count_checked(t.server->queue, 0) == 0) lsp_wait(t.server->lock, -1);
    lsp_unlock(t.server->lock);
    lsp_handle(t.server, programs_document(&t.arena, "didClose", loose, ""), lsp_milliseconds());
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) {
        CHECK_STR(t.seen[1].main, string_cstr(&t.arena, loose));
        CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);
        CHECK(!t.seen[1].answered);
    }
    CHECK(!lsp_program_answer(t.server, program));
    String checked = string_printf(&t.arena, "rig lsp: checked " STR_FMT " ", STR_ARG(loose));
    CHECK(!contains(checks_log(&t), string_cstr(&t.arena, checked)));
    checks_end(&t);
}

TEST(lsp_checks_directory) {
    // The child runs in the workspace folder that holds the main file, at
    // any depth, else in the main file's own directory.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_directory", "echo");
    programs_write(&t.arena, t.folder, "sub/app.rig", "main :: () {}\n");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    s64 apps = 0;
    for (s64 i = 0; i < t.seen.count; i++) {
        apps += contains(t.seen[i].main, "app.rig");
        CHECK_STR(t.seen[i].directory, string_cstr(&t.arena, t.folder));
    }
    CHECK_EQ(apps, 1);
    String elsewhere = programs_folder(&t.arena, "lsp_checks_directory_elsewhere");
    CHECK(lsp_path_from_uri(&t.arena, lsp_uri_from_path(&t.arena, elsewhere), &elsewhere));
    programs_write(&t.arena, elsewhere, "loose.rig", "main :: () {}\n");
    String loose = path_join(&t.arena, elsewhere, str("loose.rig"));
    programs_post(t.server, programs_document(&t.arena, "didOpen", loose, "main :: () {}\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    if (t.seen.count == 3) {
        CHECK_STR(t.seen[2].main, string_cstr(&t.arena, loose));
        CHECK_STR(t.seen[2].directory, string_cstr(&t.arena, elsewhere));
    }
    checks_end(&t);
}

TEST(lsp_checks_edit_pause_and_rank) {
    // One check at a time, of main.rig and other.rig, a program of its own.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_edit_pause_and_rank", "echo", nullptr, nullptr, 1);
    programs_write(&t.arena, t.folder, "other.rig", "main :: () {}\n");
    String other = path_join(&t.arena, t.folder, str("other.rig"));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    programs_post(t.server, programs_configuration(&t.arena, "{\"checkDelay\":300}"));
    programs_run(t.server);
    // An edit's check starts once the pause has passed.
    s64 posted = lsp_milliseconds();
    programs_post(t.server, programs_document(&t.arena, "didOpen", other, "main :: () { y := 2; }\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    if (t.seen.count == 3) {
        CHECK_STR(t.seen[2].main, string_cstr(&t.arena, other));
        CHECK(t.seen[2].started - posted >= 300);
    }
    // The edited document's program goes first: main.rig, asked for at the
    // same time with rank 1, was checked longer ago.
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_watched(&t.arena, t.main, 2), now);
    lsp_handle(t.server, checks_change(&t.arena, other, 2, "main :: () { x := 1; }\n"), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    if (t.seen.count == 5) {
        CHECK_STR(t.seen[3].main, string_cstr(&t.arena, other));
        CHECK(t.seen[3].started - now >= 300);
        CHECK_STR(t.seen[4].main, string_cstr(&t.arena, t.main));
    }
    checks_end(&t);
}

TEST(lsp_checks_rank_of_a_shared_file) {
    // Only an edited document's first program goes first: world.rig is
    // loaded by two programs, main.rig and app.rig, and other.rig is a
    // program of its own. One check at a time.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_rank_of_a_shared_file", "echo", nullptr, nullptr, 1);
    programs_write(&t.arena, t.folder, "app.rig", CHECKS_MAIN);
    programs_write(&t.arena, t.folder, "other.rig", "main :: () {}\n");
    String other = path_join(&t.arena, t.folder, str("other.rig"));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    // world.rig opened: both its programs are checked again, so other.rig
    // is the one checked longest ago.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, "greet :: () { y := 2; }\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    Array<s64> roots = {};
    workspace_programs_of(&t.server->workspace, t.world, &roots);
    CHECK_EQ(roots.count, 2);
    // world.rig edited, and other.rig asked for at the same moment with
    // rank 1: world.rig's first program, then other.rig, checked longest
    // ago, then world.rig's second program, which waited with rank 1 too.
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_change(&t.arena, t.world, 2, "greet :: () { x := 1; }\n"), now);
    lsp_handle(t.server, programs_watched(&t.arena, other, 2), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 8);
    if (roots.count == 2 && t.seen.count == 8) {
        CHECK_EQ(t.seen[5].program, roots[0]);
        CHECK_STR(t.seen[6].main, string_cstr(&t.arena, other));
        CHECK_EQ(t.seen[7].program, roots[1]);
    }
    array_free(&roots);
    checks_end(&t);
}

// ---------------------------------------------------------------------------
// The index kept, the texts it was read from, and the programs of a file,
// with the stand-in's mode index: the tests write each index it answers.

// `text`'s hash as an index writes it, 16 lower-case hex digits.
static String checks_hash(Arena *a, const char *text) {
    return string_printf(a, "%016llx", (unsigned long long)hash_string(str(text)));
}

// An index's entry for the project file at `path`, checked with `text`.
static String checks_index_file(Arena *a, String path, const char *text) {
    Json_Writer w = {};
    json_write_string(&w, path);
    String path_json = json_take(a, &w);
    return string_printf(a, "{\"path\":" STR_FMT ",\"project\":true,\"hash\":\"" STR_FMT "\"}", STR_ARG(path_json),
                         STR_ARG(checks_hash(a, text)));
}

// Writes the test folder's NAME.json, what the stand-in answers for
// NAME.rig's program.
static void checks_write_index(Checks_Test *t, const char *name, String json) {
    String file = string_printf(&t->arena, "%s.json", name);
    programs_write(&t->arena, t->folder, string_cstr(&t->arena, file), string_cstr(&t->arena, json));
}

// The id of the program whose main file is at `path`, or -1.
static s64 checks_program(Checks_Test *t, String path) {
    for (s64 i = 0; i < t->server->workspace.programs.count; i++) {
        if (string_eq(t->server->workspace.programs[i].main, path)) return t->server->workspace.programs[i].id;
    }
    return -1;
}

TEST(lsp_checks_keep_a_compact_index) {
    // echo's output, its input back, is a JSON object that holds none of an
    // index's keys: an empty index. The checked hook still reads the tree,
    // which goes with the run.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_keep_a_compact_index", "echo");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) {
        CHECK_STR(t.seen[0].index, string_cstr(&t.arena, checks_input(&t.arena, t.main, "program", true)));
        Program_Answer *answer = lsp_program_answer(t.server, t.seen[0].program);
        CHECK(answer && answer->index && answer->index->loaded && answer->index->files.count == 0 &&
              answer->index->diagnostics.count == 0 && answer->index->preload == -1);
    }
    checks_end(&t);

    // An output that is JSON but no index is no answer: the one before
    // stays.
    checks_begin(&t, "lsp_checks_keep_a_compact_index", "index");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    s64 program = checks_program(&t, t.main);
    Program_Answer *answer = lsp_program_answer(t.server, program);
    const Lsp_Index *kept = answer ? answer->index : nullptr;
    CHECK(kept != nullptr);
    checks_write_index(&t, "main", str("{\"loaded\":true,\"files\":5}"));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) CHECK_EQ(t.seen[1].outcome, CHECK_NO_ANSWER);
    answer = lsp_program_answer(t.server, program);
    CHECK(answer && answer->index == kept && answer->generation == 1 && answer->last == CHECK_NO_ANSWER);
    if (answer) CHECK_STR(answer->why, "files must be a list");
    CHECK(contains(checks_log(&t),
                   checks_line(&t, "rig lsp-check's output for %s isn't an index: files must be a list", t.main)));
    // An index of a program that couldn't be loaded is an answer, which
    // keeps why from the child's stderr: its "rig: error: " lines alone.
    checks_write_index(&t, "main",
                       string_printf(&t.arena, "{\"loaded\":false,\"files\":[" STR_FMT "],\"diagnostics\":[]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN))));
    programs_write(&t.arena, t.folder, "main.err",
                   "a #run printed this\nrig: error: X:1: rig.lock format 9 isn't one this rig reads; it reads 1\r\n"
                   "rig: error: another\n");
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    answer = lsp_program_answer(t.server, program);
    CHECK(answer && answer->index && !answer->index->loaded && answer->index->files.count == 1 &&
          answer->generation == 3 && answer->last == CHECK_ANSWERED);
    if (answer) CHECK_STR(answer->reasons, "X:1: rig.lock format 9 isn't one this rig reads; it reads 1\nanother\n");
    // A loaded one has none.
    checks_write_index(&t, "main", str("{}"));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    answer = lsp_program_answer(t.server, program);
    CHECK(answer && answer->index && answer->index->loaded && answer->generation == 4);
    if (answer) CHECK_STR(answer->reasons, "");
    checks_end(&t);
}

TEST(lsp_checks_mark_open_texts) {
    // main.rig opened, edited twice and saved, which starts its check; a
    // third edit comes while it runs, which with onSave doesn't stop it.
    // Its index read the text after two edits, and world.rig's from the
    // disk.
    const char *one = "#load \"world.rig\";\nmain :: () { a(); }\n";
    const char *two = "#load \"world.rig\";\nmain :: () { b(); }\n";
    const char *three = "#load \"world.rig\";\nmain :: () { c(); }\n";
    const char *world = "greet :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_checks_mark_open_texts", "index", nullptr, "300");
    checks_write_index(&t, "main",
                       string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, two)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, world))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_post(t.server, checks_change(&t.arena, t.main, 2, one));
    programs_post(t.server, checks_change(&t.arena, t.main, 3, two));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_save(&t.arena, t.main), now);
    lsp_run_checks(t.server, now);
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 4, three), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    if (t.seen.count == 2) CHECK_EQ(t.seen[1].outcome, CHECK_ANSWERED);

    Program_Answer *answer = lsp_program_answer(t.server, checks_program(&t, t.main));
    CHECK(answer && answer->index && answer->index->files.count == 2 && t.server->documents.count == 1);
    if (!answer || !answer->index || answer->index->files.count != 2 || t.server->documents.count != 1) {
        checks_end(&t);
        return;
    }
    // Its mark of main.rig: the next edit was the third, number 2, and the
    // text the one after two edits.
    const Lsp_Document *d = &t.server->documents[0];
    s64 marks = 0;
    for (s64 i = 0; i < answer->marks.count; i++) {
        if (answer->marks[i].serial != d->serial) continue;
        marks++;
        CHECK_EQ(answer->marks[i].next_edit, 2);
        CHECK(answer->marks[i].hash == hash_string(str(two)));
    }
    CHECK_EQ(marks, 1);
    // main.rig maps through the third edit alone.
    Arena a = arena_make();
    Lsp_File_Map map = {};
    CHECK(lsp_answer_file_map(t.server, answer, 0, &a, &map));
    CHECK_STR(map.text, three);
    CHECK(!map.from_disk);
    CHECK_EQ(map.document, 0);
    CHECK_EQ(map.count, 1);
    if (map.count == 1) {
        CHECK_EQ(map.edits[0].start, 0);
        CHECK_EQ(map.edits[0].end, (s64)strlen(two));
        CHECK_EQ(map.edits[0].inserted, (s64)strlen(three));
    }
    // world.rig, never opened: the disk's text, with no edits.
    CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
    CHECK_STR(map.text, world);
    CHECK(map.from_disk);
    CHECK_EQ(map.document, -1);
    CHECK_EQ(map.count, 0);
    // Changed on the disk, its text isn't the index's: stale.
    programs_write(&t.arena, t.folder, "world.rig", "greet :: () { x := 1; }\n");
    CHECK(!lsp_answer_file_map(t.server, answer, 1, &a, &map));
    // Opened after the check began, with the index's text: through every
    // edit since it opened, none yet.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, world));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
    CHECK_STR(map.text, world);
    CHECK(!map.from_disk);
    CHECK_EQ(map.document, 1);
    CHECK_EQ(map.count, 0);
    // Edited, through that edit. Opened again while open, which the client
    // shouldn't do, with another text: an edit of all of it, through which
    // nothing of the old text maps but an empty range at its end.
    const char *edited = "greet :: () { y := 2; }\n";
    programs_post(t.server, checks_change(&t.arena, t.world, 2, edited));
    programs_run(t.server);
    CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
    CHECK_EQ(map.count, 1);
    const char *reopened = "greet :: () {}\n\n";
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, reopened));
    programs_run(t.server);
    CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
    CHECK_EQ(map.count, 2);
    if (map.count == 2) {
        CHECK_EQ(map.edits[1].start, 0);
        CHECK_EQ(map.edits[1].end, (s64)strlen(edited));
        CHECK_EQ(map.edits[1].inserted, (s64)strlen(reopened));
    }
    // Opened again with the same text: nothing recorded.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, reopened));
    programs_run(t.server);
    CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
    CHECK_EQ(map.count, 2);
    // Closed, and opened with another text than the index's: stale.
    programs_post(t.server, programs_document(&t.arena, "didClose", t.world, ""));
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, "greet :: () { z := 3; }\n"));
    programs_run(t.server);
    CHECK(!lsp_answer_file_map(t.server, answer, 1, &a, &map));
    arena_free(&a);
    checks_end(&t);
}

TEST(lsp_checks_open_while_checked) {
    // world.rig opened, with the disk's text, and edited while a check that
    // began before it opened runs: that check's answer maps through every
    // edit since the opening, so none is forgotten meanwhile, though no
    // answer lists world.rig yet (the first's index is empty).
    const char *world = "greet :: () {}\n";
    const char *edited = "greet :: () { x := 1; }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_checks_open_while_checked", "index", nullptr, "300");
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    checks_write_index(&t, "main",
                       string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, world))));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_save(&t.arena, t.main), now);
    lsp_run_checks(t.server, now);
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.world, world), now);
    lsp_handle(t.server, checks_change(&t.arena, t.world, 2, edited), now);
    CHECK_EQ(t.server->runs.count, 1);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    Program_Answer *answer = lsp_program_answer(t.server, checks_program(&t, t.main));
    CHECK(answer && answer->index && answer->index->files.count == 2);
    if (answer && answer->index && answer->index->files.count == 2) {
        Arena a = arena_make();
        Lsp_File_Map map = {};
        CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
        CHECK_STR(map.text, edited);
        CHECK_EQ(map.count, 1);
        if (map.count == 1) {
            CHECK_EQ(map.edits[0].start, 0);
            CHECK_EQ(map.edits[0].end, (s64)strlen(world));
            CHECK_EQ(map.edits[0].inserted, (s64)strlen(edited));
        }
        arena_free(&a);
    }
    checks_end(&t);
}

TEST(lsp_checks_open_without_the_mark) {
    // world.rig has a byte-order mark on the disk, which the editor drops as
    // it opens it: nothing is checked, and the index, which read the disk,
    // maps through the mark's removal, the document's first edit. Opened
    // again with the mark, which the client shouldn't do, it maps through
    // its addition too.
    const char *marked = "\xEF\xBB\xBFgreet :: () {}\n";
    const char *world = "greet :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_checks_open_without_the_mark", "index");
    programs_write(&t.arena, t.folder, "world.rig", marked);
    checks_write_index(&t, "main",
                       string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, marked))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, world));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    Program_Answer *answer = lsp_program_answer(t.server, checks_program(&t, t.main));
    CHECK(answer && answer->index && answer->index->files.count == 2);
    if (answer && answer->index && answer->index->files.count == 2) {
        Arena a = arena_make();
        Lsp_File_Map map = {};
        CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
        CHECK_STR(map.text, world);
        CHECK_EQ(map.count, 1);
        if (map.count == 1) {
            CHECK(map.edits[0].start == 0 && map.edits[0].end == 3 && map.edits[0].inserted == 0);
            s64 start = 3, end = 8;  // "greet" in the disk's text
            CHECK(lsp_edits_map(map.edits, map.count, &start, &end));
            CHECK(start == 0 && end == 5);
        }
        programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, marked));
        programs_run(t.server);
        CHECK_EQ(t.seen.count, 1);
        CHECK(lsp_answer_file_map(t.server, answer, 1, &a, &map));
        CHECK_EQ(map.count, 2);
        if (map.count == 2) CHECK(map.edits[1].start == 0 && map.edits[1].end == 0 && map.edits[1].inserted == 3);
        arena_free(&a);
    }
    checks_end(&t);
}

TEST(lsp_checks_mark_of_another_text) {
    // A mark whose hash isn't the index's (the child read another text than
    // the one the server marked): stale, and its edits held for nothing.
    const char *one = "#load \"world.rig\";\nmain :: () { a(); }\n";
    const char *two = "#load \"world.rig\";\nmain :: () { b(); }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_checks_mark_of_another_text", "index");
    checks_write_index(&t, "main", string_printf(&t.arena, "{\"files\":[" STR_FMT "]}",
                                                 STR_ARG(checks_index_file(&t.arena, t.main, two))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    // Checked after one edit, which its mark is after, with the text `one`.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_post(t.server, checks_change(&t.arena, t.main, 2, one));
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    Program_Answer *answer = lsp_program_answer(t.server, checks_program(&t, t.main));
    CHECK(answer && answer->index && answer->index->files.count == 1);
    CHECK_EQ(t.server->documents.count, 1);
    if (answer && answer->index && answer->index->files.count == 1 && t.server->documents.count == 1) {
        Arena a = arena_make();
        Lsp_File_Map map = {};
        CHECK(!lsp_answer_file_map(t.server, answer, 0, &a, &map));
        arena_free(&a);
        // An edit after the mark, which no answer maps through: forgotten.
        programs_post(t.server, checks_change(&t.arena, t.main, 3, two));
        programs_run(t.server);
        CHECK_EQ(t.server->documents[0].edits_from, 2);
        CHECK_EQ(t.server->documents[0].edits.count, 0);
    }
    checks_end(&t);
}

TEST(lsp_checks_trim_edits) {
    // Once an answer is kept, an open document's edits before the first any
    // answer or running check maps through are forgotten.
    const char *one = "#load \"world.rig\";\nmain :: () { a(); }\n";
    const char *two = "#load \"world.rig\";\nmain :: () { b(); }\n";
    const char *three = "#load \"world.rig\";\nmain :: () { c(); }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_checks_trim_edits", "index");
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    // The first check of main.rig open, after one edit, number 0: its
    // answer maps through the edits from 1 on.
    checks_write_index(&t, "main", string_printf(&t.arena, "{\"files\":[" STR_FMT "]}",
                                                 STR_ARG(checks_index_file(&t.arena, t.main, one))));
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_post(t.server, checks_change(&t.arena, t.main, 2, one));
    programs_post(t.server, checks_save(&t.arena, t.main));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_EQ(t.server->documents.count, 1);
    if (t.server->documents.count == 1) {
        CHECK_EQ(t.server->documents[0].edits_from, 1);
        CHECK_EQ(t.server->documents[0].edits.count, 0);
    }
    // The second, after two more edits, with one more while it runs: the
    // edits before its mark, 3, go.
    programs_post(t.server, checks_change(&t.arena, t.main, 3, two));
    programs_post(t.server, checks_change(&t.arena, t.main, 4, three));
    programs_run(t.server);
    checks_write_index(&t, "main", string_printf(&t.arena, "{\"files\":[" STR_FMT "]}",
                                                 STR_ARG(checks_index_file(&t.arena, t.main, three))));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_save(&t.arena, t.main), now);
    lsp_run_checks(t.server, now);
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, checks_change(&t.arena, t.main, 5, one), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    if (t.server->documents.count == 1) {
        CHECK_EQ(t.server->documents[0].edits_from, 3);
        CHECK_EQ(t.server->documents[0].edits.count, 1);
    }
    checks_end(&t);
}

TEST(lsp_checks_programs_of_an_index) {
    // elsewhere.rig, under no workspace folder, which no scan reaches: the
    // index of main.rig's program lists it, so it's that program's.
    Checks_Test t;
    checks_begin(&t, "lsp_checks_programs_of_an_index", "index");
    String elsewhere = programs_folder(&t.arena, "lsp_checks_programs_of_an_index_elsewhere");
    CHECK(lsp_path_from_uri(&t.arena, lsp_uri_from_path(&t.arena, elsewhere), &elsewhere));
    const char *text = "x :: 1;\n";
    programs_write(&t.arena, elsewhere, "elsewhere.rig", text);
    String loose = path_join(&t.arena, elsewhere, str("elsewhere.rig"));
    checks_write_index(&t, "main", string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "]}",
                                                 STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN)),
                                                 STR_ARG(checks_index_file(&t.arena, loose, text))));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    s64 main = checks_program(&t, t.main);
    Array<s64> ids = {};
    lsp_programs_of(t.server, loose, &ids);
    CHECK_EQ(ids.count, 1);
    if (ids.count == 1) CHECK_EQ(ids[0], main);
    // Open, it's a program of its own too, the scan's, which comes first.
    programs_post(t.server, programs_document(&t.arena, "didOpen", loose, text));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    ids.count = 0;
    lsp_programs_of(t.server, loose, &ids);
    CHECK_EQ(ids.count, 2);
    if (ids.count == 2) {
        CHECK_EQ(ids[0], checks_program(&t, loose));
        CHECK_EQ(ids[1], main);
    }
    array_free(&ids);
    // Its edit asks for main.rig's check too.
    const char *checked = checks_line(&t, "checked %s (program) in ", t.main);
    String line = str(checked);
    line.count--;  // its time and line break vary
    CHECK_EQ(count_of(checks_log(&t), string_cstr(&t.arena, line)), 1);
    programs_post(t.server, checks_change(&t.arena, loose, 2, "x :: 2;\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_EQ(count_of(checks_log(&t), string_cstr(&t.arena, line)), 2);
    checks_end(&t);
}

// The start of the log line of a check of the program whose main file is
// at `path`, without its time.
static const char *checks_checked_line(Checks_Test *t, String path) {
    String line = str(checks_line(t, "checked %s (program) in ", path));
    line.count--;  // its time and line break vary
    return string_cstr(&t->arena, line);
}

TEST(lsp_checks_programs_of_each_once) {
    // Two programs, main.rig's and a.rig's, whose indexes both list
    // world.rig, which only main.rig loads, and elsewhere.rig, under no
    // workspace folder.
    const char *world = "greet :: () {}\n";
    const char *text = "x :: 1;\n";
    Checks_Test t;
    checks_begin(&t, "lsp_checks_programs_of_each_once", "index");
    programs_write(&t.arena, t.folder, "a.rig", "main :: () {}\n");
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String elsewhere = programs_folder(&t.arena, "lsp_checks_programs_of_each_once_elsewhere");
    CHECK(lsp_path_from_uri(&t.arena, lsp_uri_from_path(&t.arena, elsewhere), &elsewhere));
    programs_write(&t.arena, elsewhere, "elsewhere.rig", text);
    String loose = path_join(&t.arena, elsewhere, str("elsewhere.rig"));
    checks_write_index(&t, "main", string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "," STR_FMT "]}",
                                                 STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN)),
                                                 STR_ARG(checks_index_file(&t.arena, t.world, world)),
                                                 STR_ARG(checks_index_file(&t.arena, loose, text))));
    checks_write_index(&t, "a", string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "," STR_FMT "]}",
                                              STR_ARG(checks_index_file(&t.arena, a_path, "main :: () {}\n")),
                                              STR_ARG(checks_index_file(&t.arena, t.world, world)),
                                              STR_ARG(checks_index_file(&t.arena, loose, text))));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    s64 main = checks_program(&t, t.main), a = checks_program(&t, a_path);
    CHECK(main >= 0 && a >= 0);
    // world.rig: main.rig's program, the scan's and its index's, once, then
    // a.rig's, its index's.
    Array<s64> ids = {};
    lsp_programs_of(t.server, t.world, &ids);
    CHECK_EQ(ids.count, 2);
    if (ids.count == 2) {
        CHECK_EQ(ids[0], main);
        CHECK_EQ(ids[1], a);
    }
    // elsewhere.rig: both, in the workspace's order, though their answers
    // came in the other.
    s64 first = -1, second = -1;
    for (s64 i = 0; i < t.server->workspace.programs.count; i++) {
        s64 id = t.server->workspace.programs[i].id;
        if (id != main && id != a) continue;
        if (first < 0) {
            first = id;
        } else {
            second = id;
        }
    }
    CHECK_EQ(t.server->answers.count, 2);
    if (t.server->answers.count == 2 && t.server->answers[0].program == first) {
        Program_Answer answer = t.server->answers[0];
        t.server->answers[0] = t.server->answers[1];
        t.server->answers[1] = answer;
    }
    ids.count = 0;
    lsp_programs_of(t.server, loose, &ids);
    CHECK_EQ(ids.count, 2);
    if (ids.count == 2) {
        CHECK_EQ(ids[0], first);
        CHECK_EQ(ids[1], second);
    }
    array_free(&ids);
    // world.rig changed on the disk: a.rig's program, which its index says
    // reads it, is checked too.
    const char *checked_main = checks_checked_line(&t, t.main);
    const char *checked_a = checks_checked_line(&t, a_path);
    CHECK_EQ(count_of(checks_log(&t), checked_a), 1);
    programs_write(&t.arena, t.folder, "world.rig", "greet :: () { x := 1; }\n");
    programs_post(t.server, programs_watched(&t.arena, t.world, 2));
    programs_run(t.server);
    CHECK_EQ(count_of(checks_log(&t), checked_main), 2);
    CHECK_EQ(count_of(checks_log(&t), checked_a), 2);
    // elsewhere.rig opened, edited and closed with the disk's text back:
    // both are checked again with it.
    programs_post(t.server, programs_document(&t.arena, "didOpen", loose, text));
    programs_post(t.server, checks_change(&t.arena, loose, 2, "x :: 2;\n"));
    programs_run(t.server);
    CHECK_EQ(count_of(checks_log(&t), checked_main), 3);
    CHECK_EQ(count_of(checks_log(&t), checked_a), 3);
    programs_post(t.server, programs_document(&t.arena, "didClose", loose, ""));
    programs_run(t.server);
    CHECK_EQ(count_of(checks_log(&t), checked_main), 4);
    CHECK_EQ(count_of(checks_log(&t), checked_a), 4);
    // With the check setting onSave, saved: both again.
    programs_post(t.server, programs_configuration(&t.arena, "{\"check\":\"onSave\"}"));
    programs_run(t.server);
    CHECK_EQ(count_of(checks_log(&t), checked_main), 4);
    programs_post(t.server, checks_save(&t.arena, loose));
    programs_run(t.server);
    CHECK_EQ(count_of(checks_log(&t), checked_main), 5);
    CHECK_EQ(count_of(checks_log(&t), checked_a), 5);
    checks_end(&t);
}

TEST(lsp_seconds) {
    Arena a = arena_make();
    CHECK_STR(lsp_seconds(&a, 10000), "10");
    CHECK_STR(lsp_seconds(&a, 300), "0.3");
    CHECK_STR(lsp_seconds(&a, 1250), "1.25");
    CHECK_STR(lsp_seconds(&a, 1001), "1.001");
    arena_free(&a);
}

TEST(lsp_check_limit) {
    // rig lsp's: one check a processor, at most 4.
    CHECK_EQ(lsp_check_limit(1), 1);
    CHECK_EQ(lsp_check_limit(3), 3);
    CHECK_EQ(lsp_check_limit(4), 4);
    CHECK_EQ(lsp_check_limit(16), 4);
}

TEST(lsp_checks_exit_stops_the_children) {
    Checks_Test t;
    checks_begin(&t, "lsp_checks_exit_stops_the_children", "sleep", "5000");
    checks_initialize(&t, "");
    checks_loop_start(&t);
    checks_wait_for_log(&t, checks_line(&t, "program %s", t.main));
    pause_for(200);
    s64 begun = lsp_milliseconds();
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK(checks_loop_wait(&t, 2000));
    CHECK(lsp_milliseconds() - begun < 2000);
    CHECK_EQ(t.status, 0);
    // The check's event is in, left unhandled, its child stopped: no
    // worker posts to the server any more.
    s64 stopped = 0;
    for (s64 i = 0; i < t.server->queue.count; i++) {
        Lsp_Event *e = &t.server->queue[i];
        if (e->kind == LSP_EVENT_CHECKED) stopped += ((Check_Run *)e->data)->outcome == CHECK_STOPPED;
    }
    for (s64 i = t.server->taken_next; i < t.server->taken.count; i++) {
        Lsp_Event *e = &t.server->taken[i];
        if (e->kind == LSP_EVENT_CHECKED) stopped += ((Check_Run *)e->data)->outcome == CHECK_STOPPED;
    }
    CHECK_EQ(stopped, 1);
    CHECK_EQ(t.seen.count, 0);
    checks_test_free(&t);
}

// ---------------------------------------------------------------------------
// rig/idle

static const char *const CHECKS_IDLE = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"rig/idle\"}";

// initialize's answer, R16: tests/lsp/session/lifecycle.out's first line,
// its line break included.
static String checks_initialize_answer(Checks_Test *t) {
    String lifecycle = lsp_session_out(&t->arena, "lifecycle");
    s64 end = 0;
    while (end < lifecycle.count && lifecycle.data[end] != '\n') end++;
    return string_slice(lifecycle, 0, end < lifecycle.count ? end + 1 : end);
}

TEST(lsp_idle_waits_for_the_checks) {
    // Everything posted at once: without the barrier, the exit would come
    // before the scan is in, and nothing would be checked; with it, the
    // shutdown and the exit wait for the check's end.
    Checks_Test t;
    checks_begin(&t, "lsp_idle_waits_for_the_checks", "sleep", "400");
    checks_initialize(&t, "");
    programs_post(t.server, str(CHECKS_IDLE));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(t.server), 0);
    String expected = string_printf(&t.arena,
                                    STR_FMT "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":null}\n"
                                            "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n",
                                    STR_ARG(checks_initialize_answer(&t)));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_ANSWERED);
    checks_test_free(&t);
}

TEST(lsp_idle_holds_the_input_end) {
    // The input's end after rig/idle waits for its answer too: the check
    // ends, rig/idle is answered, then the loop ends with 1, no shutdown
    // having come.
    Checks_Test t;
    checks_begin(&t, "lsp_idle_holds_the_input_end", "sleep", "400");
    checks_initialize(&t, "");
    programs_post(t.server, str(CHECKS_IDLE));
    lsp_post(t.server, {LSP_EVENT_INPUT_ENDED, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(t.server), 1);
    String expected = string_printf(&t.arena, STR_FMT "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":null}\n",
                                    STR_ARG(checks_initialize_answer(&t)));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_ANSWERED);
    checks_test_free(&t);
}

TEST(lsp_idle_holds_a_broken_header) {
    // A broken header after rig/idle waits for its answer too: the check
    // ends, rig/idle is answered, then the loop ends with 1.
    Checks_Test t;
    checks_begin(&t, "lsp_idle_holds_a_broken_header", "sleep", "400");
    checks_initialize(&t, "");
    programs_post(t.server, str(CHECKS_IDLE));
    lsp_post(t.server, {LSP_EVENT_INPUT_BROKEN, {}, lsp_test_heap_copy("a message's header has no Content-Length"),
                        nullptr});
    CHECK_EQ(lsp_loop(t.server), 1);
    String expected = string_printf(&t.arena, STR_FMT "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":null}\n",
                                    STR_ARG(checks_initialize_answer(&t)));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    CHECK_EQ(t.seen.count, 1);
    if (t.seen.count == 1) CHECK_EQ(t.seen[0].outcome, CHECK_ANSWERED);
    checks_test_free(&t);
}

TEST(lsp_idle_holds_the_quit) {
    // The unit tests' stand-in for the input's end is held too: the
    // request between it and rig/idle is answered before the loop returns.
    Checks_Test t;
    checks_begin(&t, "lsp_idle_holds_the_quit", "sleep", "400");
    checks_initialize(&t, "");
    programs_post(t.server, str(CHECKS_IDLE));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"textDocument/frob\",\"params\":{}}"));
    lsp_post(t.server, {LSP_EVENT_QUIT_WHEN_IDLE, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(t.server), 0);
    String expected = string_printf(&t.arena,
                                    STR_FMT "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":null}\n"
                                            "{\"jsonrpc\":\"2.0\",\"id\":5,\"error\":{\"code\":-32601,"
                                            "\"message\":\"unknown method 'textDocument/frob'\"}}\n",
                                    STR_ARG(checks_initialize_answer(&t)));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    checks_end(&t);
}

TEST(lsp_idle_answered_at_once) {
    // With nothing scanned or checked (no initialized), rig/idle is
    // answered right after it's handled, and the shutdown and the exit,
    // taken with it, are handled after the answer.
    Checks_Test t;
    checks_begin(&t, "lsp_idle_answered_at_once", "sleep", "400");
    programs_post(t.server, programs_initialize(&t.arena, t.uri, ""));
    programs_post(t.server, str(CHECKS_IDLE));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    checks_loop_start(&t);
    CHECK(checks_loop_wait(&t, 2000));
    CHECK_EQ(t.status, 0);
    String expected = string_printf(&t.arena,
                                    STR_FMT "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":null}\n"
                                            "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n",
                                    STR_ARG(checks_initialize_answer(&t)));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    CHECK_EQ(t.seen.count, 0);
    checks_test_free(&t);
}

// A message whose body is `text`, as a marker: these events are never
// handled, so nothing frees their bodies.
static Lsp_Event checks_marker(const char *text) {
    return {LSP_EVENT_MESSAGE, str(text), {}, nullptr};
}

TEST(lsp_events_put_back_in_order) {
    // A and B held while X was handled: they go in front of Y and Z, taken
    // with X and not yet handled.
    Array<Lsp_Event> held = {}, taken = {};
    array_add(&held, checks_marker("A"));
    array_add(&held, checks_marker("B"));
    array_add(&taken, checks_marker("X"));
    array_add(&taken, checks_marker("Y"));
    array_add(&taken, checks_marker("Z"));
    s64 taken_next = 1;
    lsp_events_put_back(&held, &taken, &taken_next);
    CHECK_EQ(taken_next, 0);
    CHECK_EQ(held.count, 0);
    CHECK_EQ(taken.count, 4);
    if (taken.count == 4) {
        CHECK_STR(taken[0].body, "A");
        CHECK_STR(taken[1].body, "B");
        CHECK_STR(taken[2].body, "Y");
        CHECK_STR(taken[3].body, "Z");
    }
    array_free(&held);
    array_free(&taken);
}

// ---------------------------------------------------------------------------
// The diagnostics published (lsp.cpp's lsp_publish_files), with the
// stand-in's mode index

// A publishDiagnostics body's start, up to its URI's closing quote: what
// every publish of the file named `uri` starts with.
static String checks_publish_start(Arena *a, String uri) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":"
                         "{\"uri\":\"" STR_FMT "\"",
                         STR_ARG(uri));
}

// The publishDiagnostics body for the file named `uri`, with `version`
// (none when negative) and the diagnostics `items`, each written out
// (checks_diagnostic), with commas between them; a line break after it.
static String checks_publish(Arena *a, String uri, s64 version, String items) {
    String with_version = version >= 0 ? string_printf(a, ",\"version\":%lld", (long long)version) : String{};
    return string_printf(a, STR_FMT STR_FMT ",\"diagnostics\":[" STR_FMT "]}}\n", STR_ARG(checks_publish_start(a, uri)),
                         STR_ARG(with_version), STR_ARG(items));
}

// One diagnostic of a publish, from (l1,c1) to (l2,c2), with `message`, as
// the server writes it.
static String checks_diagnostic(Arena *a, s64 l1, s64 c1, s64 l2, s64 c2, const char *message) {
    return string_printf(a,
                         "{\"range\":{\"start\":{\"line\":%lld,\"character\":%lld},\"end\":{\"line\":%lld,"
                         "\"character\":%lld}},\"severity\":1,\"source\":\"rig\",\"message\":\"%s\"}",
                         (long long)l1, (long long)c1, (long long)l2, (long long)c2, message);
}

// The last publish of the file named `uri` in `bodies`, a line each, its
// line break included; "" when there is none.
static String checks_last_publish(Arena *a, String bodies, String uri) {
    String start = checks_publish_start(a, uri);
    String last = {};
    for (s64 at = 0; at < bodies.count;) {
        s64 end = at;
        while (end < bodies.count && bodies.data[end] != '\n') end++;
        String line = string_slice(bodies, at, end < bodies.count ? end + 1 - at : end - at);
        if (line.count >= start.count && memcmp(line.data, start.data, (size_t)start.count) == 0) last = line;
        at = end + 1;
    }
    return string_copy(a, last);
}

// How many publishDiagnostics bodies `bodies` holds.
static s64 checks_publish_count(String bodies) {
    return count_of(bodies, "\"method\":\"textDocument/publishDiagnostics\"");
}

// A didChange of the document at `uri`, as `version`, replacing
// (l1,c1)-(l2,c2) with `text`.
static String checks_edit_uri(Arena *a, String uri, s64 version, s64 l1, s64 c1, s64 l2, s64 c2,
                              const char *text) {
    Json_Writer w = {};
    json_write_string(&w, str(text));
    String text_json = json_take(a, &w);
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"" STR_FMT "\",\"version\":%lld},\"contentChanges\":[{\"range\":{\"start\":"
                         "{\"line\":%lld,\"character\":%lld},\"end\":{\"line\":%lld,\"character\":%lld}},"
                         "\"text\":" STR_FMT "}]}}",
                         STR_ARG(uri), (long long)version, (long long)l1, (long long)c1, (long long)l2, (long long)c2,
                         STR_ARG(text_json));
}

// The same, of the file at `path`, under the URI its path makes.
static String checks_edit(Arena *a, String path, s64 version, s64 l1, s64 c1, s64 l2, s64 c2, const char *text) {
    return checks_edit_uri(a, lsp_uri_from_path(a, path), version, l1, c1, l2, c2, text);
}

static const char *const CHECKS_WORLD = "greet :: () {}\n";

// main.json, listing main.rig (with `main_text`) and world.rig, and the
// diagnostics `diagnostics` (JSON items).
static String checks_main_index(Checks_Test *t, const char *main_text, const char *diagnostics) {
    return string_printf(&t->arena, "{\"files\":[" STR_FMT "," STR_FMT "],\"diagnostics\":[%s]}",
                         STR_ARG(checks_index_file(&t->arena, t->main, main_text)),
                         STR_ARG(checks_index_file(&t->arena, t->world, CHECKS_WORLD)), diagnostics);
}

TEST(lsp_diagnostics_published) {
    // main.rig's index gives one in each file, world.rig's first: both are
    // published, as closed files with no version, their positions from the
    // disk's texts.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_published", "index");
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN,
                                         "{\"file\":1,\"range\":[0,5],\"message\":\"w\"},"
                                         "{\"file\":0,\"range\":[20,26],\"message\":\"m\"}"));
    checks_initialize(&t, "");
    programs_run(t.server);
    String main_uri = lsp_uri_from_path(&t.arena, t.main), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String bodies = checks_bodies(&t);
    String main_m = checks_publish(&t.arena, main_uri, -1, checks_diagnostic(&t.arena, 1, 1, 1, 7, "m"));
    String world_w = checks_publish(&t.arena, world_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "w"));
    // In the byte order of their paths.
    CHECK(contains(bodies, string_cstr(&t.arena, string_printf(&t.arena, STR_FMT STR_FMT, STR_ARG(main_m),
                                                                 STR_ARG(world_w)))));
    CHECK_EQ(checks_publish_count(bodies), 2);
    // Fixed, on the disk: both cleared.
    const char *fixed = "#load \"world.rig\";\nmain :: () { }\n";
    programs_write(&t.arena, t.folder, "main.rig", fixed);
    checks_write_index(&t, "main", checks_main_index(&t, fixed, ""));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    bodies = checks_bodies(&t);
    CHECK(contains(bodies, string_cstr(&t.arena, checks_publish(&t.arena, main_uri, -1, {}))));
    CHECK(contains(bodies, string_cstr(&t.arena, checks_publish(&t.arena, world_uri, -1, {}))));
    CHECK_EQ(checks_publish_count(bodies), 2);
    // Checked again with the same answer: nothing more is sent.
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    checks_end(&t);
}

TEST(lsp_diagnostics_no_place) {
    // A diagnostic with no place, as Rig gives for a made file's, is shown
    // on the program's main file at (0,0); world.rig gets only its own.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_no_place", "index");
    const char *w = "{\"file\":1,\"range\":[0,5],\"message\":\"w\"}";
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN,
                                         string_cstr(&t.arena, string_printf(&t.arena, "{\"message\":\"made\"},%s",
                                                                             w))));
    checks_initialize(&t, "");
    programs_run(t.server);
    String main_uri = lsp_uri_from_path(&t.arena, t.main), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String bodies = checks_bodies(&t);
    CHECK_STR(checks_last_publish(&t.arena, bodies, main_uri),
              string_cstr(&t.arena,
                          checks_publish(&t.arena, main_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 0, "made"))));
    CHECK_STR(checks_last_publish(&t.arena, bodies, world_uri),
              string_cstr(&t.arena,
                          checks_publish(&t.arena, world_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "w"))));
    CHECK_EQ(checks_publish_count(bodies), 2);
    // Gone: main.rig is sent none, and world.rig, whose are the same,
    // nothing.
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, w));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, main_uri, -1, {})));
    // An index that lists no file, a check that read none: its one with no
    // place goes to the main file, under the URI of the program's path.
    checks_write_index(&t, "main", str("{\"diagnostics\":[{\"message\":\"none read\"}]}"));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    String none_read = checks_publish(&t.arena, main_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 0, "none read"));
    String expected = string_printf(&t.arena, STR_FMT STR_FMT, STR_ARG(none_read),
                                    STR_ARG(checks_publish(&t.arena, world_uri, -1, {})));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    checks_end(&t);
}

TEST(lsp_diagnostics_two_programs) {
    // w.rig, which a.rig and b.rig both load: each program's diagnostics in
    // it, the one they share once, sorted by place.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    const char *w_text = "x := 1;\n";
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_two_programs", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", w_text);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"diagnostics\":["
                                     "{\"file\":1,\"range\":[0,1],\"message\":\"x\"},"
                                     "{\"file\":1,\"range\":[2,3],\"message\":\"y\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, a_path, loads)),
                                     STR_ARG(checks_index_file(&t.arena, w_path, w_text))));
    checks_write_index(&t, "b",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"diagnostics\":["
                                     "{\"file\":1,\"range\":[2,3],\"message\":\"y\"},"
                                     "{\"file\":1,\"range\":[4,5],\"message\":\"z\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, b_path, loads)),
                                     STR_ARG(checks_index_file(&t.arena, w_path, w_text))));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    String w_uri = lsp_uri_from_path(&t.arena, w_path);
    String bodies = checks_bodies(&t);
    String xyz = string_printf(&t.arena, STR_FMT "," STR_FMT "," STR_FMT,
                               STR_ARG(checks_diagnostic(&t.arena, 0, 0, 0, 1, "x")),
                               STR_ARG(checks_diagnostic(&t.arena, 0, 2, 0, 3, "y")),
                               STR_ARG(checks_diagnostic(&t.arena, 0, 4, 0, 5, "z")));
    CHECK_STR(checks_last_publish(&t.arena, bodies, w_uri),
              string_cstr(&t.arena, checks_publish(&t.arena, w_uri, -1, xyz)));
    // b.rig's program finds nothing now: a.rig's are left.
    checks_write_index(&t, "b",
                       string_printf(&t.arena, "{\"files\":[" STR_FMT "," STR_FMT "]}",
                                     STR_ARG(checks_index_file(&t.arena, b_path, loads)),
                                     STR_ARG(checks_index_file(&t.arena, w_path, w_text))));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    String xy = string_printf(&t.arena, STR_FMT "," STR_FMT, STR_ARG(checks_diagnostic(&t.arena, 0, 0, 0, 1, "x")),
                              STR_ARG(checks_diagnostic(&t.arena, 0, 2, 0, 3, "y")));
    CHECK_STR(checks_last_publish(&t.arena, checks_bodies(&t), w_uri),
              string_cstr(&t.arena, checks_publish(&t.arena, w_uri, -1, xy)));
    checks_end(&t);
}

TEST(lsp_diagnostics_follow_later_edits) {
    // main.rig open and saved, which starts its check, then edited twice
    // while it runs: two lines put before everything, and the "::" on what
    // is then line 2 made ":=". Its index's positions move with the edits;
    // the one inside the second edit is left out, until the next check.
    const char *text = "main :: () {\n    x := q;\n}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_follow_later_edits", "index", nullptr, "500");
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"diagnostics\":["
                                     "{\"file\":0,\"range\":[22,23],\"message\":\"unknown identifier 'q'\"},"
                                     "{\"file\":0,\"range\":[5,9],\"message\":\"p\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, text))));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    // The disk's text isn't the index's: nothing to publish.
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, text), now);
    lsp_handle(t.server, checks_save(&t.arena, t.main), now);
    lsp_run_checks(t.server, now);
    CHECK_EQ(t.server->runs.count, 2);  // world.rig, a program of its own now, too
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 0, 0, 0, 0, "\n\n"), now);
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 3, 2, 5, 2, 7, ":="), now);
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String q = checks_diagnostic(&t.arena, 3, 9, 3, 10, "unknown identifier 'q'");
    CHECK_STR(checks_last_publish(&t.arena, checks_bodies(&t), uri),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, 3, q)));
    checks_end(&t);
}

// The file at `path`'s URI spelled file://localhost/..., which names the
// same file as the one its path makes.
static String checks_localhost_uri(Arena *a, String path) {
    String uri = lsp_uri_from_path(a, path);
    return string_printf(a, "file://localhost/" STR_FMT, STR_ARG(string_slice(uri, 8, uri.count - 8)));
}

// A didOpen of the document at `uri`, version 1, with `text`.
static String checks_open_uri(Arena *a, String uri, const char *text) {
    Json_Writer w = {};
    json_write_string(&w, str(text));
    String text_json = json_take(a, &w);
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"" STR_FMT "\",\"languageId\":\"rig\",\"version\":1,\"text\":" STR_FMT "}}}",
                         STR_ARG(uri), STR_ARG(text_json));
}

TEST(lsp_diagnostics_uri_spelling) {
    // main.rig's diagnostics, published under the URI its path makes; then
    // the editor opens it as file://localhost/..., the same file, with the
    // disk's text, so nothing is checked: the first URI is cleared, and the
    // diagnostics go to the document's, with its version.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_uri_spelling", "index");
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"m\"}"));
    checks_initialize(&t, "");
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String m = checks_diagnostic(&t.arena, 1, 1, 1, 7, "m");
    CHECK(contains(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, m))));
    CHECK(starts_with(uri, "file:///"));
    String localhost = string_printf(&t.arena, "file://localhost/" STR_FMT,
                                     STR_ARG(string_slice(uri, 8, uri.count - 8)));
    Json_Writer w = {};
    json_write_string(&w, str(CHECKS_MAIN));
    String text_json = json_take(&t.arena, &w);
    programs_post(t.server, string_printf(&t.arena,
                                          "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":"
                                          "{\"textDocument\":{\"uri\":\"" STR_FMT "\",\"languageId\":\"rig\","
                                          "\"version\":1,\"text\":" STR_FMT "}}}",
                                          STR_ARG(localhost), STR_ARG(text_json)));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    String expected = string_printf(&t.arena, STR_FMT STR_FMT, STR_ARG(checks_publish(&t.arena, uri, -1, {})),
                                    STR_ARG(checks_publish(&t.arena, localhost, 1, m)));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, expected));
    // Closed, with the disk's text: nothing is checked or sent. Its next
    // diagnostics go under the URI it was last published under, a closed
    // file's, with no version.
    programs_post(t.server, string_printf(&t.arena,
                                          "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didClose\",\"params\":"
                                          "{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                                          STR_ARG(localhost)));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"n\"}"));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String n = checks_diagnostic(&t.arena, 1, 1, 1, 7, "n");
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, localhost, -1, n)));
    // And the ones after those, under the same URI, kept from that publish.
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"o\"}"));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    String o = checks_diagnostic(&t.arena, 1, 1, 1, 7, "o");
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, localhost, -1, o)));
    checks_end(&t);
}

TEST(lsp_diagnostics_alone) {
    // loose.rig, which the exclude setting leaves out, is checked alone
    // while it's open: only its own diagnostics are shown, not those its
    // check finds in world.rig, which it loads. Closed, its program goes,
    // and so do they.
    const char *loose_text = "#load \"world.rig\";\nloose :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_alone", "index");
    programs_write(&t.arena, t.folder, "loose.rig", loose_text);
    String loose = path_join(&t.arena, t.folder, str("loose.rig"));
    checks_write_index(&t, "loose",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"diagnostics\":["
                                     "{\"file\":0,\"range\":[0,5],\"message\":\"l\"},"
                                     "{\"file\":1,\"range\":[0,5],\"message\":\"w\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, loose, loose_text)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD))));
    checks_initialize(&t, "\"exclude\":[\"**/loose.rig\"]");
    programs_run(t.server);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    programs_post(t.server, programs_document(&t.arena, "didOpen", loose, loose_text));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String uri = lsp_uri_from_path(&t.arena, loose);
    CHECK_STR(checks_bodies(&t),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, 1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "l"))));
    programs_post(t.server, programs_document(&t.arena, "didClose", loose, ""));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, {})));
    checks_end(&t);
}

TEST(lsp_diagnostics_alone_elsewhere) {
    // loose.rig, left out and open, checked alone, its index with one in
    // world.rig; main.rig's program, which shows one there too, checked
    // again with another: world.rig, worked out again, shows main.rig's
    // alone, never loose.rig's.
    const char *loose_text = "#load \"world.rig\";\nloose :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_alone_elsewhere", "index");
    programs_write(&t.arena, t.folder, "loose.rig", loose_text);
    String loose = path_join(&t.arena, t.folder, str("loose.rig"));
    checks_write_index(&t, "loose",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"diagnostics\":["
                                     "{\"file\":0,\"range\":[0,5],\"message\":\"l\"},"
                                     "{\"file\":1,\"range\":[0,5],\"message\":\"w\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, loose, loose_text)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD))));
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":1,\"range\":[0,5],\"message\":\"v\"}"));
    checks_initialize(&t, "\"exclude\":[\"**/loose.rig\"]");
    programs_run(t.server);
    String world_uri = lsp_uri_from_path(&t.arena, t.world);
    String bodies = checks_bodies(&t);
    CHECK_STR(checks_last_publish(&t.arena, bodies, world_uri),
              string_cstr(&t.arena,
                          checks_publish(&t.arena, world_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "v"))));
    CHECK_EQ(checks_publish_count(bodies), 1);
    programs_post(t.server, programs_document(&t.arena, "didOpen", loose, loose_text));
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, loose);
    CHECK_STR(checks_bodies(&t),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, 1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "l"))));
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":1,\"range\":[0,5],\"message\":\"u\"}"));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t),
              string_cstr(&t.arena,
                          checks_publish(&t.arena, world_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "u"))));
    checks_end(&t);
}

TEST(lsp_diagnostics_alone_changes) {
    // loose.rig, which the exclude setting leaves out, open and checked
    // alone; then the main setting names it, which makes it a program like
    // the others: its diagnostics in world.rig, which it loads, are shown.
    // Without the setting, it's checked alone again, and they go.
    const char *loose_text = "#load \"world.rig\";\nloose :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_alone_changes", "index");
    programs_write(&t.arena, t.folder, "loose.rig", loose_text);
    String loose = path_join(&t.arena, t.folder, str("loose.rig"));
    checks_write_index(&t, "loose",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"diagnostics\":["
                                     "{\"file\":0,\"range\":[0,5],\"message\":\"l\"},"
                                     "{\"file\":1,\"range\":[0,5],\"message\":\"w\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, loose, loose_text)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD))));
    checks_initialize(&t, "\"exclude\":[\"**/loose.rig\"]");
    programs_run(t.server);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    programs_post(t.server, programs_document(&t.arena, "didOpen", loose, loose_text));
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, loose), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String loose_l = checks_publish(&t.arena, uri, 1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "l"));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, loose_l));
    programs_post(t.server, programs_configuration(&t.arena, "{\"main\":\"loose.rig\"}"));
    programs_run(t.server);
    String bodies = checks_bodies(&t);
    CHECK_STR(checks_last_publish(&t.arena, bodies, uri), string_cstr(&t.arena, loose_l));
    CHECK_STR(checks_last_publish(&t.arena, bodies, world_uri),
              string_cstr(&t.arena,
                          checks_publish(&t.arena, world_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "w"))));
    programs_post(t.server, programs_configuration(&t.arena, "{\"main\":\"\"}"));
    programs_run(t.server);
    bodies = checks_bodies(&t);
    CHECK_STR(checks_last_publish(&t.arena, bodies, uri), string_cstr(&t.arena, loose_l));
    CHECK_STR(checks_last_publish(&t.arena, bodies, world_uri),
              string_cstr(&t.arena, checks_publish(&t.arena, world_uri, -1, {})));
    checks_end(&t);
}

TEST(lsp_diagnostics_related_elsewhere) {
    // With relatedInformation, a related line in world.rig is a location
    // there, under world.rig's URI, its range the name written there. Once
    // world.rig is open with another text than the index read, which asks
    // for main.rig's check, the same index's line is folded into the
    // message.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_related_elsewhere", "index");
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN,
                                         "{\"file\":0,\"range\":[20,26],\"message\":\"m\","
                                         "\"related\":[{\"file\":1,\"at\":0,\"message\":\"r\"}]}"));
    programs_post(t.server, string_printf(&t.arena,
                                          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                          "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":"
                                          "{\"textDocument\":{\"publishDiagnostics\":{\"relatedInformation\":true}}},"
                                          "\"initializationOptions\":{\"checkDelay\":10}}}",
                                          STR_ARG(t.uri)));
    programs_post(t.server, str(PROGRAMS_INITIALIZED));
    programs_run(t.server);
    String main_uri = lsp_uri_from_path(&t.arena, t.main), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String linked = string_printf(&t.arena,
                                  "{\"range\":{\"start\":{\"line\":1,\"character\":1},\"end\":{\"line\":1,"
                                  "\"character\":7}},\"severity\":1,\"source\":\"rig\",\"message\":\"m\","
                                  "\"relatedInformation\":[{\"location\":{\"uri\":\"" STR_FMT "\",\"range\":"
                                  "{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":5}}},"
                                  "\"message\":\"r\"}]}",
                                  STR_ARG(world_uri));
    String bodies = checks_bodies(&t);
    CHECK_STR(checks_last_publish(&t.arena, bodies, main_uri),
              string_cstr(&t.arena, checks_publish(&t.arena, main_uri, -1, linked)));
    CHECK_EQ(checks_publish_count(bodies), 1);
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.world, "greet :: () { }\n"));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String folded = checks_diagnostic(&t.arena, 1, 1, 1, 7, "m\\nr");
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, main_uri, -1, folded)));
    checks_end(&t);
}

TEST(lsp_diagnostics_related_uri_spelling) {
    // With relatedInformation, world.rig opened as file://localhost/...,
    // with the disk's text, so nothing is checked: main.rig's next check
    // gives its related location in world.rig under the URI the editor
    // opened it as, not the one its path makes.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_related_uri_spelling", "index");
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN,
                                         "{\"file\":0,\"range\":[20,26],\"message\":\"m\","
                                         "\"related\":[{\"file\":1,\"at\":0,\"message\":\"r\"}]}"));
    programs_post(t.server, string_printf(&t.arena,
                                          "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                          "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":"
                                          "{\"textDocument\":{\"publishDiagnostics\":{\"relatedInformation\":true}}},"
                                          "\"initializationOptions\":{\"checkDelay\":10}}}",
                                          STR_ARG(t.uri)));
    programs_post(t.server, str(PROGRAMS_INITIALIZED));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    String localhost = checks_localhost_uri(&t.arena, t.world);
    programs_post(t.server, checks_open_uri(&t.arena, localhost, CHECKS_WORLD));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    checks_bodies(&t);
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String main_uri = lsp_uri_from_path(&t.arena, t.main);
    String linked = string_printf(&t.arena,
                                  "{\"range\":{\"start\":{\"line\":1,\"character\":1},\"end\":{\"line\":1,"
                                  "\"character\":7}},\"severity\":1,\"source\":\"rig\",\"message\":\"m\","
                                  "\"relatedInformation\":[{\"location\":{\"uri\":\"" STR_FMT "\",\"range\":"
                                  "{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":5}}},"
                                  "\"message\":\"r\"}]}",
                                  STR_ARG(localhost));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, main_uri, -1, linked)));
    checks_end(&t);
}

TEST(lsp_diagnostics_none_after_shutdown) {
    // A check that ends after shutdown publishes nothing: main.rig's
    // diagnostic, which its index gives now, isn't sent.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_none_after_shutdown", "index");
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, ""));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"m\"}"));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_watched(&t.arena, t.main, 2), now);
    lsp_run_checks(t.server, now + 10);  // past the checkDelay pause
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_STR(checks_bodies(&t), "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n");
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK_EQ(lsp_loop(t.server), 0);
    checks_test_free(&t);
}

TEST(lsp_diagnostics_none_once_untrusted) {
    // runCompileTimeCode turns false when main.rig's check has ended, but
    // its end isn't handled yet, so there's nothing left to stop: what it
    // found, running compile-time code, is dropped all the same (issue
    // #347). With the check setting off too, no check follows, and the
    // program keeps the answer it had.
    const char *settings[] = {"{\"runCompileTimeCode\":false}", "{\"runCompileTimeCode\":false,\"check\":\"off\"}"};
    for (s32 off = 0; off < 2; off++) {
        Checks_Test t;
        checks_begin(&t, "lsp_diagnostics_none_once_untrusted", "index");
        checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, ""));
        checks_initialize(&t, "");
        programs_run(t.server);
        CHECK_EQ(t.seen.count, 1);
        checks_write_index(&t, "main",
                           checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"m\"}"));
        s64 now = lsp_milliseconds();
        lsp_handle(t.server, programs_watched(&t.arena, t.main, 2), now);
        lsp_run_checks(t.server, now + 10);  // past the checkDelay pause
        CHECK_EQ(t.server->runs.count, 1);
        // Its worker posts it once it has read the answer.
        bool posted = false;
        while (!posted && lsp_milliseconds() - now < 10000) {
            pause_for(5);
            lsp_lock(t.server->lock);
            posted = t.server->queue.count > 0;
            lsp_unlock(t.server->lock);
        }
        CHECK(posted);
        checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, ""));
        checks_bodies(&t);
        lsp_handle(t.server, programs_configuration(&t.arena, settings[off]), lsp_milliseconds());
        programs_run(t.server);
        CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
        CHECK_EQ(t.seen.count, off ? 2 : 3);
        if (t.seen.count >= 2) CHECK_EQ(t.seen[1].outcome, CHECK_STOPPED);
        Program_Answer *answer = lsp_program_answer(t.server, checks_program(&t, t.main));
        CHECK(answer && answer->generation == (off ? 1 : 3));
        checks_end(&t);
    }
}

TEST(lsp_diagnostics_none_while_check_off) {
    // The check setting turned off while main.rig's check runs: what was
    // shown is cleared, and the check, which ends as it would, publishes
    // nothing.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_none_while_check_off", "index");
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN,
                                         "{\"file\":0,\"range\":[20,26],\"message\":\"m\"},"
                                         "{\"file\":1,\"range\":[0,5],\"message\":\"w\"}"));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 2);
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"n\"}"));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, programs_watched(&t.arena, t.main, 2), now);
    lsp_run_checks(t.server, now + 10);  // past the checkDelay pause
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, programs_configuration(&t.arena, "{\"check\":\"off\"}"), now);
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String main_uri = lsp_uri_from_path(&t.arena, t.main), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String cleared = string_printf(&t.arena, STR_FMT STR_FMT, STR_ARG(checks_publish(&t.arena, main_uri, -1, {})),
                                   STR_ARG(checks_publish(&t.arena, world_uri, -1, {})));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, cleared));
    checks_end(&t);
}

TEST(lsp_diagnostics_check_off) {
    // With the check setting off, every file that shows diagnostics is sent
    // none, in the byte order of their paths, an open document with its
    // version; on again, every program is checked, and they're published
    // again. A file sent none is forgotten: the check off again doesn't
    // send it none twice.
    const char *m = "{\"file\":0,\"range\":[20,26],\"message\":\"m\"}";
    const char *w = "{\"file\":1,\"range\":[0,5],\"message\":\"w\"}";
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_check_off", "index");
    // world.rig's first, then main.rig's: what was sent is kept in that
    // order, not their paths'.
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, w));
    checks_initialize(&t, "");
    programs_run(t.server);
    String main_uri = lsp_uri_from_path(&t.arena, t.main), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String main_m = checks_publish(&t.arena, main_uri, -1, checks_diagnostic(&t.arena, 1, 1, 1, 7, "m"));
    String world_w = checks_publish(&t.arena, world_uri, -1, checks_diagnostic(&t.arena, 0, 0, 0, 5, "w"));
    String bodies = checks_bodies(&t);
    CHECK(contains(bodies, string_cstr(&t.arena, world_w)));
    CHECK_EQ(checks_publish_count(bodies), 1);
    const char *both = string_cstr(&t.arena, string_printf(&t.arena, "%s,%s", m, w));
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, both));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, main_m));
    // main.rig open with its file's text: nothing is checked or sent.
    programs_post(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN));
    programs_run(t.server);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    programs_post(t.server, programs_configuration(&t.arena, "{\"check\":\"off\"}"));
    programs_run(t.server);
    String cleared = string_printf(&t.arena, STR_FMT STR_FMT, STR_ARG(checks_publish(&t.arena, main_uri, 1, {})),
                                   STR_ARG(checks_publish(&t.arena, world_uri, -1, {})));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, cleared));
    programs_post(t.server, programs_configuration(&t.arena, "{\"check\":\"onType\"}"));
    programs_run(t.server);
    String published = string_printf(
        &t.arena, STR_FMT STR_FMT,
        STR_ARG(checks_publish(&t.arena, main_uri, 1, checks_diagnostic(&t.arena, 1, 1, 1, 7, "m"))),
        STR_ARG(world_w));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, published));
    // main.rig edited, and its check finds nothing in world.rig now:
    // world.rig is sent none (main.rig's are the same, not sent again).
    // Off again, only main.rig is sent none.
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN_EDITED, m));
    programs_post(t.server, checks_change(&t.arena, t.main, 2, CHECKS_MAIN_EDITED));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, world_uri, -1, {})));
    programs_post(t.server, programs_configuration(&t.arena, "{\"check\":\"off\"}"));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, main_uri, 2, {})));
    checks_end(&t);
}

// ---------------------------------------------------------------------------
// What isn't an index's diagnostic (lsp.cpp's lsp_outcome_message, a
// program not loaded) and errors in read-only files (lsp_relocate)

TEST(lsp_diagnostics_keep_the_last_index) {
    // main.rig's index gives one diagnostic; then its check gives no answer
    // (exit 3), which is said at the main file's start, the last index's
    // diagnostic kept after it; then an answer again, which clears it.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_keep_the_last_index", "index");
    checks_write_index(&t, "main",
                       checks_main_index(&t, CHECKS_MAIN, "{\"file\":0,\"range\":[20,26],\"message\":\"m\"}"));
    checks_initialize(&t, "");
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String m = checks_diagnostic(&t.arena, 1, 1, 1, 7, "m");
    CHECK_STR(checks_last_publish(&t.arena, checks_bodies(&t), uri),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, m)));
    t.checker[2] = str("exit");
    t.checker[3] = str("3");
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    String failed = checks_diagnostic(&t.arena, 0, 0, 0, 0, "rig lsp-check stopped without an answer (exit status 3)");
    CHECK_STR(checks_bodies(&t),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, -1,
                                                   string_printf(&t.arena, STR_FMT "," STR_FMT, STR_ARG(failed),
                                                                 STR_ARG(m)))));
    // The same failure again changes nothing that's shown.
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    CHECK_EQ(checks_publish_count(checks_bodies(&t)), 0);
    t.checker[2] = str("index");
    t.checker[3] = t.folder;
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, m)));
    checks_end(&t);
}

TEST(lsp_diagnostics_not_loaded) {
    // An index whose program couldn't be loaded: each reason rig gave on
    // stderr is a diagnostic at the main file's start; with none, it says
    // the program couldn't be loaded.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_not_loaded", "index");
    checks_write_index(&t, "main",
                       string_printf(&t.arena, "{\"loaded\":false,\"files\":[" STR_FMT "],\"diagnostics\":[]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN))));
    programs_write(&t.arena, t.folder, "main.err",
                   "rig: error: X:1: rig.lock format 9 isn't one this rig reads; it reads 1\n");
    checks_initialize(&t, "");
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String lock = checks_diagnostic(&t.arena, 0, 0, 0, 0, "X:1: rig.lock format 9 isn't one this rig reads; it reads 1");
    CHECK_STR(checks_last_publish(&t.arena, checks_bodies(&t), uri),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, lock)));
    // Two reasons, a line each: two diagnostics.
    programs_write(&t.arena, t.folder, "main.err",
                   "a #run printed this\nrig: error: X:1: rig.lock format 9 isn't one this rig reads; it reads 1\n"
                   "rig: error: another\n");
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    String both = string_printf(&t.arena, STR_FMT "," STR_FMT, STR_ARG(lock),
                                STR_ARG(checks_diagnostic(&t.arena, 0, 0, 0, 0, "another")));
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, both)));
    // No reason given.
    CHECK(os_remove_tree(path_join(&t.arena, t.folder, str("main.err"))));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    String none = checks_diagnostic(&t.arena, 0, 0, 0, 0, "the program couldn't be loaded");
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, none)));
    // Loaded again, with nothing to say: cleared.
    checks_write_index(&t, "main", checks_main_index(&t, CHECKS_MAIN, ""));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, {})));
    checks_end(&t);
}

// lsp_diagnostics_in_a_library's texts: main.rig imports lib, whose
// module.rig loads x.rig, and calls its generic twice. In main.rig, "lib"
// is [8, 13] and twice [28, 33], (1,13)-(1,18); in x.rig, + is at 37, Rig's
// 2:14, (1,13).
static const char *const LIBRARY_MAIN = "#import \"lib\";\nmain :: () { twice(1); }\n";
static const char *const LIBRARY_MODULE = "#load \"x.rig\";\n";
static const char *const LIBRARY_X = "twice :: (x: $T) -> T {\n    return x + x;\n}\n";

// An index's entry for the file at `path`, read-only unless `project`, in
// module `module`, checked with `text` (a hash of 0 for none).
static String checks_module_file(Arena *a, String path, const char *text, bool project, s32 module) {
    Json_Writer w = {};
    json_write_string(&w, path);
    String path_json = json_take(a, &w);
    return string_printf(a, "{\"path\":" STR_FMT ",\"project\":%s,\"hash\":\"" STR_FMT "\",\"module\":%d}",
                         STR_ARG(path_json), project ? "true" : "false",
                         STR_ARG(text ? checks_hash(a, text) : str("0000000000000000")), (int)module);
}

// Begins lsp_diagnostics_in_a_library's server, the client showing related
// information or not: main.rig's index has three errors in read-only files,
// none of them in a project file. One in x.rig whose instance is called in
// main.rig; one in x.rig with no related line, which the #import of lib
// reaches; one in Preload's file, which no file of the program imports by a
// string, and which isn't on the disk. x.rig's path in *x, Preload's in
// *preload. The test's folder is `name`; `options` are JSON members of the
// initializationOptions, after checkDelay's.
static void checks_library_begin(Checks_Test *t, bool related, String *x, String *preload,
                                 const char *name = "lsp_diagnostics_in_a_library", const char *options = "") {
    checks_begin(t, name, "index");
    programs_write(&t->arena, t->folder, "main.rig", LIBRARY_MAIN);
    programs_write(&t->arena, t->folder, "lib/module.rig", LIBRARY_MODULE);
    programs_write(&t->arena, t->folder, "lib/x.rig", LIBRARY_X);
    String module = programs_path(&t->arena, t->folder, "lib/module.rig");
    *x = programs_path(&t->arena, t->folder, "lib/x.rig");
    *preload = programs_path(&t->arena, t->folder, "nowhere/Preload.rig");
    checks_write_index(
        t, "main",
        string_printf(&t->arena,
                      "{\"files\":[" STR_FMT "," STR_FMT "," STR_FMT "," STR_FMT "],"
                      "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1]},{\"name\":\"lib\",\"file\":1},"
                      "{\"name\":\"Preload\",\"file\":3}],\"preload\":2,\"strings\":[[0,8,5,1],[1,6,7,2]],"
                      "\"diagnostics\":["
                      "{\"file\":2,\"range\":[37,38],\"message\":\"a\",\"related\":[{\"message\":"
                      "\"in 'twice' with T = V, called at main.rig:2:14\",\"file\":0,\"at\":28}]},"
                      "{\"file\":2,\"range\":[0,5],\"message\":\"b\"},"
                      "{\"file\":3,\"range\":[0,1],\"message\":\"c\"}]}",
                      STR_ARG(checks_module_file(&t->arena, t->main, LIBRARY_MAIN, true, 0)),
                      STR_ARG(checks_module_file(&t->arena, module, LIBRARY_MODULE, false, 1)),
                      STR_ARG(checks_module_file(&t->arena, *x, LIBRARY_X, false, 1)),
                      STR_ARG(checks_module_file(&t->arena, *preload, nullptr, false, 2))));
    const char *capabilities = related ? "{\"textDocument\":{\"publishDiagnostics\":{\"relatedInformation\":true}}}"
                                       : "{}";
    programs_post(t->server, string_printf(&t->arena,
                                           "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                           "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":%s,"
                                           "\"initializationOptions\":{\"checkDelay\":10%s%s}}}",
                                           STR_ARG(t->uri), capabilities, *options ? "," : "", options));
    programs_post(t->server, str(PROGRAMS_INITIALIZED));
    programs_run(t->server);
}

TEST(lsp_diagnostics_in_a_library) {
    // Each error in a read-only file is shown where the project reaches it:
    // on the call of its instance, the name written there; on the #import
    // that reaches its module; else at the main file's start. Its message
    // says its own place first, as Rig's PATH:L:C, the path alone when
    // that isn't known, as for Preload's file, which can't be read. Nothing
    // is published in the read-only files.
    Checks_Test t;
    String x = {}, preload = {};
    checks_library_begin(&t, false, &x, &preload);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String in_x = checks_json_text(&t.arena, x);
    String in_preload = checks_json_text(&t.arena, preload);
    const char *call_line = "in 'twice' with T = V, called at main.rig:2:14";
    String c = checks_diagnostic(&t.arena, 0, 0, 0, 0,
                                 string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ": c", STR_ARG(in_preload))));
    String b = checks_diagnostic(&t.arena, 0, 8, 0, 13,
                                 string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ":1:1: b", STR_ARG(in_x))));
    String a = checks_diagnostic(
        &t.arena, 1, 13, 1, 18,
        string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ":2:14: a\\n%s", STR_ARG(in_x), call_line)));
    String cba = string_printf(&t.arena, STR_FMT "," STR_FMT "," STR_FMT, STR_ARG(c), STR_ARG(b), STR_ARG(a));
    String bodies = checks_bodies(&t);
    CHECK_EQ(checks_publish_count(bodies), 1);
    CHECK_STR(checks_last_publish(&t.arena, bodies, uri), string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, cba)));
    checks_end(&t);

    // A client that shows related information gets the error's own place
    // as its first related location, its message the error's, then the
    // call's line as a location of its own; Preload's file, which can't be
    // read, has none.
    checks_library_begin(&t, true, &x, &preload);
    uri = lsp_uri_from_path(&t.arena, t.main);
    String x_uri = lsp_uri_from_path(&t.arena, x);
    in_x = checks_json_text(&t.arena, x);
    in_preload = checks_json_text(&t.arena, preload);
    const char *range = "{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}}";
    String related_b = string_printf(
        &t.arena,
        "{\"range\":{\"start\":{\"line\":0,\"character\":8},\"end\":{\"line\":0,\"character\":13}},\"severity\":1,"
        "\"source\":\"rig\",\"message\":\"" STR_FMT ":1:1: b\",\"relatedInformation\":[{\"location\":{\"uri\":"
        "\"" STR_FMT "\",\"range\":" STR_FMT "},\"message\":\"b\"}]}",
        STR_ARG(in_x), STR_ARG(x_uri), STR_ARG(string_printf(&t.arena, range, 0, 0, 0, 5)));
    String related_a = string_printf(
        &t.arena,
        "{\"range\":{\"start\":{\"line\":1,\"character\":13},\"end\":{\"line\":1,\"character\":18}},\"severity\":1,"
        "\"source\":\"rig\",\"message\":\"" STR_FMT ":2:14: a\",\"relatedInformation\":[{\"location\":{\"uri\":"
        "\"" STR_FMT "\",\"range\":" STR_FMT "},\"message\":\"a\"},{\"location\":{\"uri\":\"" STR_FMT
        "\",\"range\":" STR_FMT "},\"message\":\"%s\"}]}",
        STR_ARG(in_x), STR_ARG(x_uri), STR_ARG(string_printf(&t.arena, range, 1, 13, 1, 14)), STR_ARG(uri),
        STR_ARG(string_printf(&t.arena, range, 1, 13, 1, 18)), call_line);
    c = checks_diagnostic(&t.arena, 0, 0, 0, 0,
                          string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ": c", STR_ARG(in_preload))));
    cba = string_printf(&t.arena, STR_FMT "," STR_FMT "," STR_FMT, STR_ARG(c), STR_ARG(related_b), STR_ARG(related_a));
    CHECK_STR(checks_last_publish(&t.arena, checks_bodies(&t), uri),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, cba)));
    checks_end(&t);
}

TEST(lsp_diagnostics_in_an_edited_library_file) {
    // x.rig opened as file://localhost/..., with its file's text, and
    // main.rig saved, which starts its check; then, while it runs, a line
    // put before everything in x.rig. Each error's own place, in the
    // message and as its first related location, is where it is in x.rig's
    // text now, a line further down, the location under the URI the editor
    // opened x.rig as.
    Checks_Test t;
    String x = {}, preload = {};
    checks_library_begin(&t, true, &x, &preload, "lsp_diagnostics_in_an_edited_library_file", "\"check\":\"onSave\"");
    checks_bodies(&t);
    String x_uri = checks_localhost_uri(&t.arena, x);
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_open_uri(&t.arena, x_uri, LIBRARY_X), now);
    lsp_handle(t.server, checks_save(&t.arena, t.main), now);
    lsp_run_checks(t.server, now);
    lsp_handle(t.server, checks_edit_uri(&t.arena, x_uri, 2, 0, 0, 0, 0, "\n"), now);
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String in_x = checks_json_text(&t.arena, x);
    const char *range = "{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}}";
    String c = checks_diagnostic(
        &t.arena, 0, 0, 0, 0,
        string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ": c", STR_ARG(checks_json_text(&t.arena, preload)))));
    String b = string_printf(
        &t.arena,
        "{\"range\":{\"start\":{\"line\":0,\"character\":8},\"end\":{\"line\":0,\"character\":13}},\"severity\":1,"
        "\"source\":\"rig\",\"message\":\"" STR_FMT ":2:1: b\",\"relatedInformation\":[{\"location\":{\"uri\":"
        "\"" STR_FMT "\",\"range\":" STR_FMT "},\"message\":\"b\"}]}",
        STR_ARG(in_x), STR_ARG(x_uri), STR_ARG(string_printf(&t.arena, range, 1, 0, 1, 5)));
    String a = string_printf(
        &t.arena,
        "{\"range\":{\"start\":{\"line\":1,\"character\":13},\"end\":{\"line\":1,\"character\":18}},\"severity\":1,"
        "\"source\":\"rig\",\"message\":\"" STR_FMT ":3:14: a\",\"relatedInformation\":[{\"location\":{\"uri\":"
        "\"" STR_FMT "\",\"range\":" STR_FMT "},\"message\":\"a\"},{\"location\":{\"uri\":\"" STR_FMT
        "\",\"range\":" STR_FMT "},\"message\":\"in 'twice' with T = V, called at main.rig:2:14\"}]}",
        STR_ARG(in_x), STR_ARG(x_uri), STR_ARG(string_printf(&t.arena, range, 2, 13, 2, 14)), STR_ARG(uri),
        STR_ARG(string_printf(&t.arena, range, 1, 13, 1, 18)));
    String cba = string_printf(&t.arena, STR_FMT "," STR_FMT "," STR_FMT, STR_ARG(c), STR_ARG(b), STR_ARG(a));
    CHECK_STR(checks_last_publish(&t.arena, checks_bodies(&t), uri),
              string_cstr(&t.arena, checks_publish(&t.arena, uri, -1, cba)));
    // x.rig belongs to lib/module.rig's program, the scan's, as the file it
    // loads, then to main.rig's, whose index lists it, read-only: saved, it
    // asks for main.rig's check too.
    Array<s64> ids = {};
    lsp_programs_of(t.server, x, &ids);
    CHECK_EQ(ids.count, 2);
    if (ids.count == 2) {
        CHECK_EQ(ids[0], checks_program(&t, programs_path(&t.arena, t.folder, "lib/module.rig")));
        CHECK_EQ(ids[1], checks_program(&t, t.main));
    }
    array_free(&ids);
    const char *checked = checks_checked_line(&t, t.main);
    s64 checks = count_of(checks_log(&t), checked);
    programs_post(t.server, checks_save(&t.arena, x));
    programs_run(t.server);
    CHECK_EQ(count_of(checks_log(&t), checked), checks + 1);
    checks_end(&t);
}

// lsp_diagnostics_in_a_library_through_a_loaded_file's texts: main.rig
// (CHECKS_MAIN) loads world.rig, which imports lib and calls its generic. In
// world.rig, "lib" is [8, 13] and twice [26, 31], (1,11)-(1,16), Rig's
// 2:12. x.rig starts with a byte-order mark: its "twice" is [3, 8], Rig's
// 1:1, and its + is at 40, Rig's 2:14.
static const char *const LIBRARY_WORLD = "#import \"lib\";\ngo :: () { twice(1); }\n";
static const char *const LIBRARY_X_MARKED = "\xEF\xBB\xBF" "twice :: (x: $T) -> T {\n    return x + x;\n}\n";

// main.rig's index for lsp_diagnostics_in_a_library_through_a_loaded_file,
// lib's module.rig at `module` and x.rig at `x`, with the diagnostics
// `diagnostics` (JSON items).
static String checks_loaded_library_index(Checks_Test *t, String module, String x, const char *diagnostics) {
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "," STR_FMT "," STR_FMT "],"
                         "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1]},{\"name\":\"lib\",\"file\":2}],"
                         "\"strings\":[[0,6,11,1],[1,8,5,2],[2,6,7,3]],\"diagnostics\":[%s]}",
                         STR_ARG(checks_module_file(&t->arena, t->main, CHECKS_MAIN, true, 0)),
                         STR_ARG(checks_module_file(&t->arena, t->world, LIBRARY_WORLD, true, 0)),
                         STR_ARG(checks_module_file(&t->arena, module, LIBRARY_MODULE, false, 1)),
                         STR_ARG(checks_module_file(&t->arena, x, LIBRARY_X_MARKED, false, 1)), diagnostics);
}

TEST(lsp_diagnostics_in_a_library_through_a_loaded_file) {
    // The project reaches lib through world.rig, which main.rig loads: an
    // error in x.rig is shown on world.rig, at the call its instance chain
    // names or at the #import, and nothing on main.rig. Fixed, world.rig is
    // sent none.
    Checks_Test t;
    checks_begin(&t, "lsp_diagnostics_in_a_library_through_a_loaded_file", "index");
    programs_write(&t.arena, t.folder, "world.rig", LIBRARY_WORLD);
    programs_write(&t.arena, t.folder, "lib/module.rig", LIBRARY_MODULE);
    programs_write(&t.arena, t.folder, "lib/x.rig", LIBRARY_X_MARKED);
    String module = programs_path(&t.arena, t.folder, "lib/module.rig");
    String x = programs_path(&t.arena, t.folder, "lib/x.rig");
    checks_write_index(&t, "main",
                       checks_loaded_library_index(
                           &t, module, x,
                           "{\"file\":3,\"range\":[40,41],\"message\":\"a\",\"related\":[{\"message\":"
                           "\"in 'twice' with T = V, called at world.rig:2:12\",\"file\":1,\"at\":26}]},"
                           "{\"file\":3,\"range\":[3,8],\"message\":\"b\"}"));
    checks_initialize(&t, "");
    programs_run(t.server);
    String main_uri = lsp_uri_from_path(&t.arena, t.main), world_uri = lsp_uri_from_path(&t.arena, t.world);
    String in_x = checks_json_text(&t.arena, x);
    String b = checks_diagnostic(&t.arena, 0, 8, 0, 13,
                                 string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ":1:1: b", STR_ARG(in_x))));
    const char *call_line = "in 'twice' with T = V, called at world.rig:2:12";
    String a = checks_diagnostic(
        &t.arena, 1, 11, 1, 16,
        string_cstr(&t.arena, string_printf(&t.arena, STR_FMT ":2:14: a\\n%s", STR_ARG(in_x), call_line)));
    String bodies = checks_bodies(&t);
    CHECK_EQ(checks_publish_count(bodies), 1);
    CHECK_STR(checks_last_publish(&t.arena, bodies, main_uri), "");
    CHECK_STR(checks_last_publish(&t.arena, bodies, world_uri),
              string_cstr(&t.arena, checks_publish(&t.arena, world_uri, -1,
                                                   string_printf(&t.arena, STR_FMT "," STR_FMT, STR_ARG(b),
                                                                 STR_ARG(a)))));
    checks_write_index(&t, "main", checks_loaded_library_index(&t, module, x, ""));
    programs_post(t.server, programs_watched(&t.arena, t.main, 2));
    programs_run(t.server);
    CHECK_STR(checks_bodies(&t), string_cstr(&t.arena, checks_publish(&t.arena, world_uri, -1, {})));
    checks_end(&t);
}
