// test_lsp.cpp: rig lsp's protocol (src/lsp.h, issue #311): the framing,
// a byte at a time and many messages at once, and every header it refuses;
// the lifecycle, by tests/lsp/session/lifecycle.in's messages; documents
// followed through their edits, in UTF-16 and UTF-8, by documents.in's;
// the settings, from initializationOptions and a configuration change; and
// the event loop, left and entered again. The server writes into arrays
// here, which the checks read: tests/runner.cpp runs the same sessions
// through bin/rig lsp itself.

#include "test.h"

#include "../../src/lsp.h"

// Checks one lsp_frame_take of `input` (its first `count` bytes): its
// result, and the body or the reason it gives.
static void check_frame(const char *input, s64 count, Frame_Result expected, const char *expected_text) {
    Array<u8> buffer = {};
    for (s64 i = 0; i < count; i++) array_add(&buffer, (u8)input[i]);
    String body = {}, why = {};
    Frame_Result r = lsp_frame_take(&buffer, &body, &why);
    CHECK_EQ(r, expected);
    if (r == FRAME_MESSAGE) CHECK_STR(body, expected_text);
    if (r == FRAME_BROKEN) CHECK_STR(why, expected_text);
    free((void *)body.data);
    free((void *)why.data);
    array_free(&buffer);
}

static void check_frame(const char *input, Frame_Result expected, const char *expected_text) {
    check_frame(input, (s64)strlen(input), expected, expected_text);
}

TEST(lsp_frames) {
    // Two messages, 23 and 25 bytes, given a byte at a time: each comes
    // with its last byte, and not before.
    const char *two = "Content-Length: 2\r\n\r\n{}Content-Length: 4\r\n\r\nnull";
    s64 n = (s64)strlen(two);
    CHECK_EQ(n, 48);
    Array<u8> buffer = {};
    for (s64 i = 0; i < n; i++) {
        array_add(&buffer, (u8)two[i]);
        String body = {}, why = {};
        Frame_Result r = lsp_frame_take(&buffer, &body, &why);
        if (i + 1 == 23) {
            CHECK_EQ(r, FRAME_MESSAGE);
            CHECK_STR(body, "{}");
            CHECK_EQ(buffer.count, 0);
        } else if (i + 1 == 48) {
            CHECK_EQ(r, FRAME_MESSAGE);
            CHECK_STR(body, "null");
            CHECK_EQ(buffer.count, 0);
        } else {
            CHECK_EQ(r, FRAME_MORE);
        }
        free((void *)body.data);
    }
    array_free(&buffer);

    // Given whole, both at once, then nothing.
    for (s64 i = 0; i < n; i++) array_add(&buffer, (u8)two[i]);
    String body = {}, why = {};
    CHECK_EQ(lsp_frame_take(&buffer, &body, &why), FRAME_MESSAGE);
    CHECK_STR(body, "{}");
    free((void *)body.data);
    CHECK_EQ(lsp_frame_take(&buffer, &body, &why), FRAME_MESSAGE);
    CHECK_STR(body, "null");
    free((void *)body.data);
    CHECK_EQ(lsp_frame_take(&buffer, &body, &why), FRAME_MORE);
    CHECK_EQ(buffer.count, 0);
    array_free(&buffer);

    // Names in any case, no space after the ':', and Content-Type, which is
    // ignored; a body holding what ends a header.
    check_frame("content-LENGTH:2\r\nContent-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n{}", FRAME_MESSAGE,
                "{}");
    check_frame("Content-Length: 6\r\n\r\n[\r\n\r\n]", FRAME_MESSAGE, "[\r\n\r\n]");
    // Exactly 1 GiB is taken (the body hasn't come yet).
    check_frame("Content-Length: 1073741824\r\n\r\n", FRAME_MORE, "");

    // The headers it refuses.
    check_frame("Content-Type: x\r\n\r\n{}", FRAME_BROKEN, "a message's header has no Content-Length");
    check_frame("Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}", FRAME_BROKEN,
                "a message's header has two Content-Length lines");
    check_frame("Content-Length: 1x\r\n\r\n", FRAME_BROKEN, "Content-Length isn't a number: '1x'");
    check_frame("Content-Length: \r\n\r\n", FRAME_BROKEN, "Content-Length isn't a number: ''");
    check_frame("Content-Length: 1073741825\r\n\r\n", FRAME_BROKEN,
                "a message of 1073741825 bytes is more than rig lsp takes (1 GiB)");
    check_frame("Content-Length: 99999999999999999999999\r\n\r\n", FRAME_BROKEN,
                "a message of 99999999999999999999999 bytes is more than rig lsp takes (1 GiB)");
    check_frame("Content-Length: 2\r\nnonsense\r\n\r\n{}", FRAME_BROKEN, "a header line without ':': 'nonsense'");

    // 1366 lines of 6 bytes, 8196 bytes, and no empty line: too long, once
    // 8192 bytes are in with no end; 8191 aren't yet.
    Arena a = arena_make();
    String lines = string_printf(&a, "");
    for (s64 i = 0; i < 1366; i++) lines = string_printf(&a, STR_FMT "X: y\r\n", STR_ARG(lines));
    CHECK_EQ(lines.count, 8196);
    check_frame((const char *)lines.data, lines.count, FRAME_BROKEN, "a message's header is longer than 8192 bytes");
    check_frame((const char *)lines.data, 8191, FRAME_MORE, "");
    // A header of 8192 bytes, its empty line included, is taken.
    String longest = string_printf(&a, "Content-Length: 2\r\nX: %s\r\n\r\n{}", "");
    s64 pad = LSP_MAX_HEADER - (longest.count - 2);
    Array<u8> padding = {};
    for (s64 i = 0; i < pad; i++) array_add(&padding, 'y');
    longest = string_printf(&a, "Content-Length: 2\r\nX: " STR_FMT "\r\n\r\n{}", (int)padding.count,
                            (const char *)padding.data);
    check_frame((const char *)longest.data, longest.count, FRAME_MESSAGE, "{}");
    array_add(&padding, 'y');
    longest = string_printf(&a, "Content-Length: 2\r\nX: " STR_FMT "\r\n\r\n{}", (int)padding.count,
                            (const char *)padding.data);
    check_frame((const char *)longest.data, longest.count, FRAME_BROKEN,
                "a message's header is longer than 8192 bytes");
    array_free(&padding);
    arena_free(&a);
}

// What a server under test wrote: its messages, as they'd go to stdout,
// and its log.
struct Lsp_Test_Output {
    Array<u8> written;
    Array<u8> log;
};

static bool lsp_test_write(void *data, String bytes) {
    Array<u8> *out = &((Lsp_Test_Output *)data)->written;
    for (s64 i = 0; i < bytes.count; i++) array_add(out, bytes.data[i]);
    return true;
}

static void lsp_test_log(void *data, String line) {
    Array<u8> *out = &((Lsp_Test_Output *)data)->log;
    for (s64 i = 0; i < line.count; i++) array_add(out, line.data[i]);
}

// A server that writes into `out`.
static Lsp_Server *lsp_test_server(Lsp_Test_Output *out) {
    Lsp_Setup setup = {};
    setup.max_children = 1;
    setup.write = lsp_test_write;
    setup.write_data = out;
    setup.log = lsp_test_log;
    setup.log_data = out;
    return lsp_server_make(&setup);
}

// The bodies of the messages the server wrote, a line each, in the arena:
// each must be framed as lsp_frame_take reads it, with nothing after the
// last. The written bytes are taken.
static String lsp_test_bodies(Arena *a, Lsp_Test_Output *out) {
    String bodies = string_printf(a, "");
    for (;;) {
        String body = {}, why = {};
        Frame_Result r = lsp_frame_take(&out->written, &body, &why);
        CHECK(r != FRAME_BROKEN);
        if (r != FRAME_MESSAGE) break;
        bodies = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(bodies), STR_ARG(body));
        free((void *)body.data);
    }
    CHECK_EQ(out->written.count, 0);
    array_free(&out->written);
    return bodies;
}

static String lsp_test_log_text(Lsp_Test_Output *out) {
    return String{out->log.data, out->log.count};
}

// The messages of tests/lsp/session/NAME.in, a line each, without its
// empty lines and // comments, in the arena.
static Array<String> lsp_session_messages(Arena *a, const char *name) {
    Array<String> messages = {};
    String text = {};
    CHECK(os_read_file(a, string_printf(a, "tests/lsp/session/%s.in", name), &text));
    for (s64 start = 0; start < text.count;) {
        s64 end = start;
        while (end < text.count && text.data[end] != '\n') end++;
        String line = string_slice(text, start, end - start);
        if (line.count && line.data[line.count - 1] == '\r') line.count--;
        if (line.count && !(line.count >= 2 && line.data[0] == '/' && line.data[1] == '/')) {
            array_add(&messages, line);
        }
        start = end + 1;
    }
    return messages;
}

// tests/lsp/session/NAME.out, its @VERSION@ made this rig's version.
static String lsp_session_out(Arena *a, const char *name) {
    String text = {};
    CHECK(os_read_file(a, string_printf(a, "tests/lsp/session/%s.out", name), &text));
    return replaced(a, text, str("@VERSION@"), string_cstr(a, build_stamp().version));
}

TEST(lsp_lifecycle) {
    Arena a = arena_make();
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    Array<String> messages = lsp_session_messages(&a, "lifecycle");
    CHECK_EQ(messages.count, 4);
    for (s64 i = 0; i < messages.count; i++) {
        CHECK(!server->exited);
        lsp_handle(server, messages[i], 0);
    }
    CHECK_STR(lsp_test_bodies(&a, &out), string_cstr(&a, lsp_session_out(&a, "lifecycle")));
    CHECK(server->exited);
    CHECK_EQ(server->status, 0);
    CHECK_EQ(server->encoding, LSP_UTF16);
    lsp_server_free(server);
    array_free(&messages);
    array_free(&out.log);
    arena_free(&a);
}

// Handles the messages from *next on, through the first that holds
// `needle`, which must be there.
static void lsp_test_handle_through(Lsp_Server *server, Array<String> messages, s64 *next, const char *needle) {
    for (; *next < messages.count; (*next)++) {
        lsp_handle(server, messages[*next], 0);
        if (contains(messages[*next], needle)) {
            (*next)++;
            return;
        }
    }
    fprintf(stderr, "  no message holds %s\n", needle);
    test_fail(__FILE__, __LINE__, "lsp_test_handle_through");
}

static String lsp_test_text(const Lsp_Document *d) {
    return String{d->text.data, d->text.count};
}

TEST(lsp_documents_follow_edits) {
    // On Windows a.rig is file:///c%3A/p/a.rig, a path there, C:\p\a.rig;
    // documents.in's file:///p/a.rig is none, so the session test works on
    // both.
#ifdef _WIN32
    const char *uri = "file:///c%3A/p/a.rig";
    const char *path = "C:\\p\\a.rig";
#else
    const char *uri = "file:///p/a.rig";
    const char *path = "/p/a.rig";
#endif
    for (int utf8 = 0; utf8 < 2; utf8++) {
        Arena a = arena_make();
        Lsp_Test_Output out = {};
        Lsp_Server *server = lsp_test_server(&out);
        Array<String> messages = lsp_session_messages(&a, "documents");
        for (s64 i = 0; i < messages.count; i++) {
            messages[i] = replaced(&a, messages[i], str("file:///p/a.rig"), uri);
            // é is two bytes, so in UTF-8 the insert after it is at 8.
            if (utf8) messages[i] = replaced(&a, messages[i], str("\"character\":7}"), "\"character\":8}");
        }
        if (utf8) {
            messages[0] = str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"processId\":null,"
                              "\"rootUri\":null,\"capabilities\":{\"general\":{\"positionEncodings\":[\"utf-8\"]}}}}");
        }
        s64 next = 0;
        lsp_test_handle_through(server, messages, &next, "\"version\":4");
        CHECK_EQ(server->encoding, utf8 ? LSP_UTF8 : LSP_UTF16);
        CHECK_EQ(server->documents.count, 1);
        if (server->documents.count == 1) {
            Lsp_Document *d = &server->documents[0];
            CHECK_STR(lsp_test_text(d), "x := \"\xC3\xA9!\xF0\x9F\x98\x80\";\nstart :: () {}\n");
            CHECK_EQ(d->version, 4);
            CHECK_STR(d->uri, uri);
            CHECK_STR(d->path, path);
        }
        // An edit of a document that isn't open changes nothing.
        lsp_test_handle_through(server, messages, &next, "never.rig");
        CHECK_EQ(server->documents.count, 1);
        if (server->documents.count == 1) CHECK_EQ(server->documents[0].version, 4);
        // Closed, it's gone; closed again, nothing changes.
        lsp_test_handle_through(server, messages, &next, "didClose");
        CHECK_EQ(server->documents.count, 0);
        lsp_test_handle_through(server, messages, &next, "didClose");
        CHECK_EQ(server->documents.count, 0);
        // A document that is no file is kept, with no path.
        lsp_test_handle_through(server, messages, &next, "untitled:");
        CHECK_EQ(server->documents.count, 1);
        if (server->documents.count == 1) {
            Lsp_Document *d = &server->documents[0];
            CHECK_STR(d->uri, "untitled:Untitled-1");
            CHECK_EQ(d->path.count, 0);
            CHECK_STR(lsp_test_text(d), "main :: () {}\n");
        }
        lsp_test_handle_through(server, messages, &next, "exit");
        CHECK(server->exited);
        CHECK_EQ(server->status, 0);
        // Notifications get no answer: the initialize's and the shutdown's
        // are all there is.
        String bodies = lsp_test_bodies(&a, &out);
        CHECK(contains(bodies, utf8 ? "\"positionEncoding\":\"utf-8\"" : "\"positionEncoding\":\"utf-16\""));
        CHECK(contains(bodies, "\n{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n"));
        CHECK_EQ(count_of(bodies, "\n"), 2);
        lsp_server_free(server);
        array_free(&messages);
        array_free(&out.log);
        arena_free(&a);
    }
}

TEST(lsp_settings) {
    Arena a = arena_make();
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    // The defaults.
    CHECK(server->settings.run_compile_time_code);
    CHECK_EQ(server->settings.check, LSP_CHECK_ON_TYPE);
    CHECK_EQ(server->settings.check_timeout, 10000);
    CHECK_EQ(server->settings.check_delay, 150);
    CHECK_EQ(server->settings.main.count, 0);

    String folder = path_absolute(&a, os_current_directory(&a), str(".build/tests/lsp/settings"), HOST_IS_WINDOWS);
    String uri = lsp_uri_from_path(&a, folder);
    lsp_handle(server,
               string_printf(&a,
                             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"processId\":null,"
                             "\"rootUri\":\"" STR_FMT "\",\"capabilities\":{},\"initializationOptions\":{"
                             "\"runCompileTimeCode\":false,\"check\":\"onSave\",\"checkTimeout\":0.5,"
                             "\"checkDelay\":20,\"main\":\"src/main.rig\"}}}",
                             STR_ARG(uri)),
               0);
    CHECK_EQ(server->folders.count, 1);
    if (server->folders.count == 1) CHECK_STR(server->folders[0], string_cstr(&a, folder));
    CHECK(!server->settings.run_compile_time_code);
    CHECK_EQ(server->settings.check, LSP_CHECK_ON_SAVE);
    CHECK_EQ(server->settings.check_timeout, 500);
    CHECK_EQ(server->settings.check_delay, 20);
    // main is relative to the first folder, made absolute.
    const char *sep = HOST_IS_WINDOWS ? "\\" : "/";
    String main = string_printf(&a, STR_FMT "%ssrc%smain.rig", STR_ARG(folder), sep, sep);
    CHECK_EQ(server->settings.main.count, 1);
    if (server->settings.main.count == 1) CHECK_STR(server->settings.main[0], string_cstr(&a, main));

    // A change: a key that's there is taken, one that's absent keeps its
    // value, and one of the wrong type is said and kept.
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":{\"settings\":"
                   "{\"rig\":{\"runCompileTimeCode\":true,\"checkTimeout\":\"x\"}}}}"),
               0);
    CHECK(server->settings.run_compile_time_code);
    CHECK_EQ(server->settings.check_timeout, 500);
    CHECK_EQ(server->settings.check, LSP_CHECK_ON_SAVE);
    CHECK_EQ(server->settings.main.count, 1);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: the setting checkTimeout must be a number of seconds\n"));

    // main as a list, one absolute; checkTimeout 0 (no limit); each other
    // wrong value said and kept.
    String elsewhere = path_absolute(&a, os_current_directory(&a), str(".build/tests/lsp/elsewhere.rig"), HOST_IS_WINDOWS);
    Json_Writer w = {};
    json_write_string(&w, elsewhere);
    String elsewhere_json = json_take(&a, &w);
    lsp_handle(server,
               string_printf(&a,
                             "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":"
                             "{\"settings\":{\"rig\":{\"main\":[\"a.rig\"," STR_FMT "],\"checkTimeout\":0,"
                             "\"check\":\"often\",\"checkDelay\":1.5,\"runCompileTimeCode\":\"yes\"}}}}",
                             STR_ARG(elsewhere_json)),
               0);
    CHECK_EQ(server->settings.check_timeout, 0);
    CHECK_EQ(server->settings.check, LSP_CHECK_ON_SAVE);
    CHECK_EQ(server->settings.check_delay, 20);
    CHECK(server->settings.run_compile_time_code);
    CHECK_EQ(server->settings.main.count, 2);
    if (server->settings.main.count == 2) {
        CHECK_STR(server->settings.main[0], string_cstr(&a, string_printf(&a, STR_FMT "%sa.rig", STR_ARG(folder), sep)));
        CHECK_STR(server->settings.main[1], string_cstr(&a, elsewhere));
    }
    String log = lsp_test_log_text(&out);
    CHECK(contains(log, "rig lsp: the setting check must be \"onType\", \"onSave\" or \"off\"\n"));
    CHECK(contains(log, "rig lsp: the setting checkDelay must be a whole number of milliseconds\n"));
    CHECK(contains(log, "rig lsp: the setting runCompileTimeCode must be true or false\n"));

    // A main that's neither is said and kept.
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":{\"settings\":"
                   "{\"rig\":{\"main\":[\"a.rig\",3]}}}}"),
               0);
    CHECK_EQ(server->settings.main.count, 2);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: the setting main must be a path or a list of paths\n"));

    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
}

// `text` copied to the heap, as an event's body is.
static String lsp_test_heap_copy(const char *text) {
    s64 n = (s64)strlen(text);
    u8 *bytes = (u8 *)heap_realloc(nullptr, (u64)(n ? n : 1));
    memcpy(bytes, text, (size_t)n);
    return String{bytes, n};
}

TEST(lsp_loop_takes_events) {
    Arena a = arena_make();
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    // QUIT_WHEN_IDLE returns with the server going on; the events after it
    // wait for the next lsp_loop, which ends at the input's end, after a
    // shutdown: 0.
    lsp_post(server, {LSP_EVENT_MESSAGE,
                      lsp_test_heap_copy("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                         "{\"capabilities\":{}}}"),
                      {}, nullptr});
    lsp_post(server, {LSP_EVENT_QUIT_WHEN_IDLE, {}, {}, nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"),
                      {}, nullptr});
    lsp_post(server, {LSP_EVENT_INPUT_ENDED, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(server), 0);
    CHECK(!server->exited);
    CHECK_EQ(server->state, LSP_RUNNING);
    CHECK_EQ(lsp_loop(server), 0);
    CHECK(server->exited);
    CHECK_EQ(server->state, LSP_SHUT_DOWN);
    CHECK(contains(lsp_test_bodies(&a, &out), "{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":null}\n"));
    // Once exited, it stays so.
    CHECK_EQ(lsp_loop(server), 0);
    lsp_server_free(server);
    array_free(&out.log);

    // The input ending with no shutdown, and inside a message: 1, said.
    out = {};
    server = lsp_test_server(&out);
    lsp_post(server, {LSP_EVENT_INPUT_ENDED, {}, lsp_test_heap_copy("the input ended inside a message"), nullptr});
    CHECK_EQ(lsp_loop(server), 1);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: the input ended inside a message\n"));
    lsp_server_free(server);
    array_free(&out.log);

    // A broken header: 1, said, even after a shutdown; the events after it
    // are dropped, and freed with the server.
    out = {};
    server = lsp_test_server(&out);
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}"), 0);
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"), 0);
    lsp_post(server, {LSP_EVENT_INPUT_BROKEN, {}, lsp_test_heap_copy("a message's header has no Content-Length"),
                      nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"), {}, nullptr});
    CHECK_EQ(lsp_loop(server), 1);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: a message's header has no Content-Length\n"));
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
}
