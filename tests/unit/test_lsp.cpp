// test_lsp.cpp: rig lsp's protocol (src/lsp.h, issue #311): the framing,
// a byte at a time and many messages at once, and every header it refuses;
// the lifecycle, by tests/lsp/session/lifecycle.in's messages; documents
// followed through their edits, in UTF-16 and UTF-8, by documents.in's,
// and through a didChange of several changes, one of them refused; the
// settings, from initializationOptions and a configuration change (a
// checkTimeout rounded to the millisecond); a string with a byte that
// isn't UTF-8, taken as U+FFFD; the
// workspace's folders, from initialize and as they change; an error the
// editor answers with; notifications dropped before initialize and after
// shutdown; the event loop, left and entered again, and ended by exit or a
// write that fails; and the reader's loop, to the input's end, inside a
// message or not, an input that can't be read and a broken header, and
// its buffer made small again after a big message. The
// log lines of each are checked too. The server writes into arrays here,
// which the checks read: tests/runner.cpp runs the same sessions through
// bin/rig lsp itself.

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
    check_frame((const char *)lines.data, 8192, FRAME_BROKEN, "a message's header is longer than 8192 bytes");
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
// and its log. `writes` counts its calls to write; from the fail_from'th
// on (counting from 1, none when 0) each fails, as when the editor has
// gone, and writes nothing.
struct Lsp_Test_Output {
    Array<u8> written;
    Array<u8> log;
    s64 writes;
    s64 fail_from;
};

static bool lsp_test_write(void *data, String bytes) {
    Lsp_Test_Output *o = (Lsp_Test_Output *)data;
    o->writes++;
    if (o->fail_from && o->writes >= o->fail_from) return false;
    for (s64 i = 0; i < bytes.count; i++) array_add(&o->written, bytes.data[i]);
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
    // The start, in the log: the encoding, the folders (none) and
    // runCompileTimeCode.
    String log = lsp_test_log_text(&out);
    CHECK(contains(log, "rig lsp: initialized: positions in utf-16\n"
                        "rig lsp: no workspace folder\n"
                        "rig lsp: runCompileTimeCode true\n"));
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
                              "\"rootUri\":null,\"clientInfo\":{\"name\":\"Visual Studio Code\",\"version\":\"1.96.0\"},"
                              "\"capabilities\":{\"general\":{\"positionEncodings\":[\"utf-8\"]}}}}");
        }
        s64 next = 0;
        lsp_test_handle_through(server, messages, &next, "\"version\":4");
        CHECK_EQ(server->encoding, utf8 ? LSP_UTF8 : LSP_UTF16);
        // The log names the client, when it says who it is, and the
        // encoding.
        CHECK(contains(lsp_test_log_text(&out), utf8 ? "rig lsp: initialized by Visual Studio Code 1.96.0: positions in utf-8\n"
                                                     : "rig lsp: initialized: positions in utf-16\n"));
        CHECK_EQ(server->documents.count, 1);
        if (server->documents.count == 1) {
            Lsp_Document *d = &server->documents[0];
            CHECK_STR(lsp_test_text(d), "x := \"\xC3\xA9!\xF0\x9F\x98\x80\";\nstart :: () {}\n");
            CHECK_EQ(d->version, 4);
            CHECK_STR(d->uri, uri);
            CHECK_STR(d->path, path);
        }
        // Character 13 of the first line is past its end in UTF-16, which
        // counts 12 units in it, so the insert goes after the ';'; in UTF-8
        // it's byte 13, just after 😀. The edits above fall at the same
        // offset in both encodings; this one shows each pass applies edits
        // in the encoding initialize agreed.
        lsp_handle(server,
                   string_printf(&a,
                                 "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":"
                                 "{\"textDocument\":{\"uri\":\"%s\",\"version\":5},\"contentChanges\":[{\"range\":"
                                 "{\"start\":{\"line\":0,\"character\":13},\"end\":{\"line\":0,\"character\":13}},"
                                 "\"text\":\"?\"}]}}",
                                 uri),
                   0);
        if (server->documents.count == 1) {
            CHECK_STR(lsp_test_text(&server->documents[0]),
                      utf8 ? "x := \"\xC3\xA9!\xF0\x9F\x98\x80?\";\nstart :: () {}\n"
                           : "x := \"\xC3\xA9!\xF0\x9F\x98\x80\";?\nstart :: () {}\n");
            CHECK_EQ(server->documents[0].version, 5);
        }
        // An edit of a document that isn't open changes nothing, and is
        // said.
        lsp_test_handle_through(server, messages, &next, "never.rig");
        CHECK_EQ(server->documents.count, 1);
        if (server->documents.count == 1) CHECK_EQ(server->documents[0].version, 5);
        CHECK(contains(lsp_test_log_text(&out),
                       "rig lsp: dropped textDocument/didChange of file:///p/never.rig, which isn't open\n"));
        // Closed, it's gone; closed again, nothing changes, and that's said.
        String closed_again = string_printf(&a, "rig lsp: dropped textDocument/didClose of %s, which isn't open\n", uri);
        lsp_test_handle_through(server, messages, &next, "didClose");
        CHECK_EQ(server->documents.count, 0);
        CHECK_EQ(count_of(lsp_test_log_text(&out), string_cstr(&a, closed_again)), 0);
        lsp_test_handle_through(server, messages, &next, "didClose");
        CHECK_EQ(server->documents.count, 0);
        CHECK_EQ(count_of(lsp_test_log_text(&out), string_cstr(&a, closed_again)), 1);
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

// A didChange of the document untitled:Untitled-1, at `version`, whose
// contentChanges are `changes` (JSON).
static String lsp_test_change(Arena *a, s64 version, const char *changes) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didChange\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"untitled:Untitled-1\",\"version\":%lld},\"contentChanges\":%s}}",
                         (long long)version, changes);
}

TEST(lsp_did_change_takes_its_changes_in_turn) {
    // A didChange's changes are applied in order, each to the text the one
    // before it left: the second's range is right only after the first.
    Arena a = arena_make();
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":{}}}"),
               0);
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                   "{\"uri\":\"untitled:Untitled-1\",\"languageId\":\"rig\",\"version\":1,\"text\":\"xyz\\n\"}}}"),
               0);
    lsp_handle(server,
               lsp_test_change(&a, 2,
                               "[{\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":0}},"
                               "\"text\":\"ab\"},"
                               "{\"range\":{\"start\":{\"line\":0,\"character\":1},\"end\":{\"line\":0,\"character\":2}},"
                               "\"text\":\"B\"},"
                               "{\"range\":{\"start\":{\"line\":0,\"character\":3},\"end\":{\"line\":0,\"character\":4}},"
                               "\"text\":\"Y\"}]"),
               0);
    CHECK_EQ(server->documents.count, 1);
    if (server->documents.count == 1) {
        CHECK_STR(lsp_test_text(&server->documents[0]), "aBxYz\n");
        CHECK_EQ(server->documents[0].version, 2);
    }
    // A change that isn't right: the ones before it are applied, it and
    // the ones after it dropped, the version taken, and that's said.
    lsp_handle(server,
               lsp_test_change(&a, 3,
                               "[{\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":0}},"
                               "\"text\":\"1\"},"
                               "{\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":0}}},"
                               "{\"range\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":0}},"
                               "\"text\":\"3\"}]"),
               0);
    if (server->documents.count == 1) {
        CHECK_STR(lsp_test_text(&server->documents[0]), "1aBxYz\n");
        CHECK_EQ(server->documents[0].version, 3);
    }
    CHECK(contains(lsp_test_log_text(&out),
                   "rig lsp: dropped change 2 of untitled:Untitled-1 and the ones after it: a change needs a string "
                   "'text'; its text may now differ from the editor's\n"));
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
}

TEST(lsp_invalid_utf8_in_a_string) {
    // A byte that isn't part of valid UTF-8 in a message's string is read
    // as U+FFFD, as the writer writes one: the didOpen is taken, its text
    // holding EF BF BD there, and nothing is answered. JSON that isn't
    // right is still refused.
    Arena a = arena_make();
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":{}}}"),
               0);
    lsp_test_bodies(&a, &out);
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                   "{\"uri\":\"untitled:Untitled-1\",\"languageId\":\"rig\",\"version\":1,\"text\":\"a\xff" "b\\n\"}}}"),
               0);
    CHECK_STR(lsp_test_bodies(&a, &out), "");
    CHECK_EQ(server->documents.count, 1);
    if (server->documents.count == 1) CHECK_STR(lsp_test_text(&server->documents[0]), "a\xEF\xBF\xBD" "b\n");
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"method\":\xff}"), 0);
    CHECK(contains(lsp_test_bodies(&a, &out), "\"code\":-32700"));
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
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

    // The folder, by its URI, as the server has it: on Windows the current
    // directory may give its drive's letter in lower case, which the URI's
    // path has upper-cased.
    String folder = path_absolute(&a, os_current_directory(&a), str(".build/tests/lsp/settings"), HOST_IS_WINDOWS);
    String uri = lsp_uri_from_path(&a, folder);
    CHECK(lsp_path_from_uri(&a, uri, &folder));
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
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: runCompileTimeCode false\n"));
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

    // A negative checkTimeout or checkDelay is said and kept, each a second
    // time now.
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":{\"settings\":"
                   "{\"rig\":{\"checkTimeout\":-1,\"checkDelay\":-5}}}}"),
               0);
    CHECK_EQ(server->settings.check_timeout, 0);
    CHECK_EQ(server->settings.check_delay, 20);
    log = lsp_test_log_text(&out);
    CHECK_EQ(count_of(log, "rig lsp: the setting checkTimeout must be a number of seconds\n"), 2);
    CHECK_EQ(count_of(log, "rig lsp: the setting checkDelay must be a whole number of milliseconds\n"), 2);

    // The largest checkDelay is held to 2^62 ms, so that the clock plus it
    // can't overflow.
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":{\"settings\":"
                   "{\"rig\":{\"checkDelay\":9223372036854775807}}}}"),
               0);
    CHECK_EQ(server->settings.check_delay, (s64)1 << 62);
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":{\"settings\":"
                   "{\"rig\":{\"checkDelay\":20}}}}"),
               0);
    CHECK_EQ(server->settings.check_delay, 20);

    // A checkTimeout past the millisecond is rounded to the nearest one, a
    // half up; one under half a millisecond is one, never no limit.
    const char *timeouts[] = {"1.2344", "1.2345", "0.0001", "2.5e-4", "1.99999"};
    const s64 milliseconds[] = {1234, 1235, 1, 1, 2000};
    for (s64 i = 0; i < (s64)(sizeof timeouts / sizeof timeouts[0]); i++) {
        lsp_handle(server,
                   string_printf(&a,
                                 "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":"
                                 "{\"settings\":{\"rig\":{\"checkTimeout\":%s}}}}",
                                 timeouts[i]),
                   0);
        CHECK_EQ(server->settings.check_timeout, milliseconds[i]);
    }
    CHECK_EQ(count_of(lsp_test_log_text(&out), "rig lsp: the setting checkTimeout must be a number of seconds\n"), 2);
    // A negative one, however small, is said and kept.
    lsp_handle(server,
               str("{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeConfiguration\",\"params\":{\"settings\":"
                   "{\"rig\":{\"checkTimeout\":-0.0001}}}}"),
               0);
    CHECK_EQ(server->settings.check_timeout, 2000);
    CHECK_EQ(count_of(lsp_test_log_text(&out), "rig lsp: the setting checkTimeout must be a number of seconds\n"), 3);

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

// The folder .build/tests/lsp/folders/NAME, absolute, by its URI as the
// server has it (see lsp_settings), and that URI.
static String lsp_test_folder(Arena *a, const char *name, String *uri) {
    String folder = path_absolute(a, os_current_directory(a),
                                  string_printf(a, ".build/tests/lsp/folders/%s", name), HOST_IS_WINDOWS);
    *uri = lsp_uri_from_path(a, folder);
    CHECK(lsp_path_from_uri(a, *uri, &folder));
    return folder;
}

TEST(lsp_workspace_folders) {
    Arena a = arena_make();
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    String root_uri = {}, one_uri = {}, two_uri = {}, three_uri = {}, gone_uri = {};
    lsp_test_folder(&a, "root", &root_uri);
    String one = lsp_test_folder(&a, "one", &one_uri);
    String two = lsp_test_folder(&a, "two", &two_uri);
    String three = lsp_test_folder(&a, "three", &three_uri);
    // On Windows "ONE" is one, which is what removes it below.
    lsp_test_folder(&a, HOST_IS_WINDOWS ? "ONE" : "one", &gone_uri);
    const char *sep = HOST_IS_WINDOWS ? "\\" : "/";

    // workspaceFolders replaces rootUri; main is made absolute from the
    // first of them. A folder that isn't a local directory is left out,
    // and said; each other is logged.
    lsp_handle(server,
               string_printf(&a,
                             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"processId\":null,"
                             "\"rootUri\":\"" STR_FMT "\",\"workspaceFolders\":[{\"uri\":\"" STR_FMT "\",\"name\":"
                             "\"one\"},{\"uri\":\"vscode-vfs://github/rig\",\"name\":\"remote\"},"
                             "{\"uri\":\"" STR_FMT "\",\"name\":\"two\"}],\"capabilities\":{},"
                             "\"initializationOptions\":{\"main\":\"src/main.rig\"}}}",
                             STR_ARG(root_uri), STR_ARG(one_uri), STR_ARG(two_uri)),
               0);
    CHECK_EQ(server->folders.count, 2);
    if (server->folders.count == 2) {
        CHECK_STR(server->folders[0], string_cstr(&a, one));
        CHECK_STR(server->folders[1], string_cstr(&a, two));
    }
    CHECK(contains(lsp_test_log_text(&out),
                   string_cstr(&a, string_printf(&a,
                                                 "rig lsp: the workspace folder vscode-vfs://github/rig isn't a local "
                                                 "directory, left out\n"
                                                 "rig lsp: workspace folder " STR_FMT "\n"
                                                 "rig lsp: workspace folder " STR_FMT "\n",
                                                 STR_ARG(one), STR_ARG(two)))));
    CHECK_EQ(server->settings.main.count, 1);
    if (server->settings.main.count == 1) {
        CHECK_STR(server->settings.main[0],
                  string_cstr(&a, string_printf(&a, STR_FMT "%ssrc%smain.rig", STR_ARG(one), sep, sep)));
    }

    // The first folder removed (spelled in the other case on Windows), and
    // three added after the others, two again left out; main is made again
    // from the new first folder.
    lsp_handle(server,
               string_printf(&a,
                             "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWorkspaceFolders\",\"params\":"
                             "{\"event\":{\"removed\":[{\"uri\":\"" STR_FMT "\",\"name\":\"one\"}],\"added\":"
                             "[{\"uri\":\"" STR_FMT "\",\"name\":\"three\"},{\"uri\":\"" STR_FMT "\",\"name\":\"two\"}]}}}",
                             STR_ARG(gone_uri), STR_ARG(three_uri), STR_ARG(two_uri)),
               0);
    CHECK_EQ(server->folders.count, 2);
    if (server->folders.count == 2) {
        CHECK_STR(server->folders[0], string_cstr(&a, two));
        CHECK_STR(server->folders[1], string_cstr(&a, three));
    }
    CHECK_EQ(server->settings.main.count, 1);
    if (server->settings.main.count == 1) {
        CHECK_STR(server->settings.main[0],
                  string_cstr(&a, string_printf(&a, STR_FMT "%ssrc%smain.rig", STR_ARG(two), sep, sep)));
    }

    // An event without added is dropped, and said.
    lsp_handle(server,
               string_printf(&a,
                             "{\"jsonrpc\":\"2.0\",\"method\":\"workspace/didChangeWorkspaceFolders\",\"params\":"
                             "{\"event\":{\"removed\":[{\"uri\":\"" STR_FMT "\",\"name\":\"two\"}]}}}",
                             STR_ARG(two_uri)),
               0);
    CHECK_EQ(server->folders.count, 2);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: dropped workspace/didChangeWorkspaceFolders: its params need "
                                            "an event with added and removed folders\n"));

    // An error the editor answers a request of the server's with is said,
    // and nothing answers it.
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":\"rig/watch\",\"error\":{\"code\":-32601,\"message\":\"no\"}}"),
               0);
    CHECK(contains(lsp_test_log_text(&out), "rig lsp: the editor answered request \"rig/watch\" with an error: no\n"));
    CHECK_EQ(count_of(lsp_test_bodies(&a, &out), "\n"), 1);

    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    arena_free(&a);
}

TEST(lsp_notifications_wait_for_initialize) {
    // A didOpen before initialize, and one after shutdown, is dropped: no
    // document is kept.
    const char *open = "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":"
                       "{\"uri\":\"untitled:Untitled-1\",\"languageId\":\"rig\",\"version\":1,\"text\":\"\"}}}";
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    lsp_handle(server, str(open), 0);
    CHECK_EQ(server->documents.count, 0);
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":{}}}"),
               0);
    lsp_handle(server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"), 0);
    lsp_handle(server, str(open), 0);
    CHECK_EQ(server->documents.count, 0);
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
}

TEST(lsp_hover_formats) {
    // A hover is Markdown when the client prefers it: of markdown and
    // plaintext, the first its hover's formats list, which are in its
    // order of preference, any other format passed over. Else plain text.
    struct Case {
        const char *capabilities;
        bool markdown;
    };
    const Case cases[] = {
        {"{}", false},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[\"markdown\",\"plaintext\"]}}}", true},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[\"plaintext\",\"markdown\"]}}}", false},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[\"html\",\"markdown\",\"plaintext\"]}}}", true},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[\"html\",7,\"markdown\"]}}}", true},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[\"html\"]}}}", false},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[\"plaintext\"]}}}", false},
        {"{\"textDocument\":{\"hover\":{\"contentFormat\":[]}}}", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Arena a = arena_make();
        Lsp_Test_Output out = {};
        Lsp_Server *server = lsp_test_server(&out);
        lsp_handle(server,
                   string_printf(&a, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":%s}}",
                                 cases[i].capabilities),
                   0);
        CHECK_EQ(server->hover_markdown, cases[i].markdown);
        lsp_server_free(server);
        array_free(&out.written);
        array_free(&out.log);
        arena_free(&a);
    }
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

// An input for lsp_read_messages: `input`, at most `piece` bytes a read,
// then its end (0), or an error (-1) when it `fails`.
struct Lsp_Test_Input {
    String input;
    s64 at;
    s64 piece;
    bool fails;
};

static s64 lsp_test_read(void *data, u8 *into, s64 most) {
    Lsp_Test_Input *in = (Lsp_Test_Input *)data;
    s64 n = in->input.count - in->at;
    if (n > in->piece) n = in->piece;
    if (n > most) n = most;
    if (n == 0) return in->fails ? -1 : 0;
    memcpy(into, in->input.data + in->at, (size_t)n);
    in->at += n;
    return n;
}

// Reads `input` with lsp_read_messages, 5 bytes at a time, into a new
// server, and runs it: its exit status. *log is its log, in the arena.
static int lsp_test_read_all(Arena *a, const char *input, bool fails, String *log) {
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    Lsp_Test_Input in = {str(input), 0, 5, fails};
    lsp_read_messages(server, lsp_test_read, &in);
    int status = lsp_loop(server);
    *log = string_copy(a, lsp_test_log_text(&out));
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
    return status;
}

TEST(lsp_reader_ends_with_its_input) {
    // The reader thread's loop, on inputs of its own: whole messages, read
    // a few bytes at a time, then the input's end, which after a shutdown
    // is 0; the end inside a message, an input that can't be read and a
    // broken header are said, and are 1.
    Arena a = arena_make();
    const char *initialize = "Content-Length: 75\r\n\r\n"
                             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":{}}}";
    const char *shutdown = "Content-Length: 44\r\n\r\n{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}";
    String log = {};
    CHECK_EQ(lsp_test_read_all(&a, string_cstr(&a, string_printf(&a, "%s%s", initialize, shutdown)), false, &log), 0);
    CHECK(contains(log, "rig lsp: initialized: positions in utf-16\n"));
    CHECK(ends_with(string_cstr(&a, log), "rig lsp: the input ended\n"));

    CHECK_EQ(lsp_test_read_all(&a, string_cstr(&a, string_printf(&a, "%sContent-Length: 44\r\n\r\n{\"json", initialize)),
                               false, &log),
             1);
    CHECK(contains(log, "rig lsp: initialized: positions in utf-16\n"));
    CHECK(ends_with(string_cstr(&a, log), "rig lsp: the input ended inside a message\n"));

    CHECK_EQ(lsp_test_read_all(&a, initialize, true, &log), 1);
    CHECK(ends_with(string_cstr(&a, log), "rig lsp: stdin can't be read, so rig lsp ends\n"));

    CHECK_EQ(lsp_test_read_all(&a, string_cstr(&a, string_printf(&a, "%sLength: 3\r\n\r\n{}", initialize)), false, &log),
             1);
    CHECK(ends_with(string_cstr(&a, log), "rig lsp: a message's header has no Content-Length\n"));
    arena_free(&a);
}

TEST(lsp_reader_buffer_shrinks) {
    // Grown past 1 MiB for a big message, the reader's buffer is made small
    // again once what it holds fits in half that, its bytes kept; not
    // while it still holds much, nor when it never grew that much.
    Array<u8> buffer = {};
    array_reserve(&buffer, 4 * 1024 * 1024);
    for (const char *c = "Content-Length: 2"; *c; c++) array_add(&buffer, (u8)*c);
    lsp_buffer_shrink(&buffer);
    CHECK_EQ(buffer.capacity, 2 * LSP_READ_CHUNK);
    CHECK_STR((String{buffer.data, buffer.count}), "Content-Length: 2");
    array_reserve(&buffer, 4 * 1024 * 1024);
    buffer.count = 600 * 1024;
    lsp_buffer_shrink(&buffer);
    CHECK_EQ(buffer.capacity, 4 * 1024 * 1024);
    buffer.count = 300 * 1024;
    lsp_buffer_shrink(&buffer);
    CHECK_EQ(buffer.capacity, 300 * 1024 + LSP_READ_CHUNK);
    lsp_buffer_shrink(&buffer);
    CHECK_EQ(buffer.capacity, 300 * 1024 + LSP_READ_CHUNK);
    array_free(&buffer);
}

TEST(lsp_loop_ends_at_exit_or_a_failed_write) {
    const char *initialize = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"capabilities\":{}}}";
    const char *hover = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"textDocument/hover\",\"params\":{}}";
    // exit ends the loop, with 1 with no shutdown before it: the request
    // after it isn't answered, and waits with the input's end, freed with
    // the server.
    Lsp_Test_Output out = {};
    Lsp_Server *server = lsp_test_server(&out);
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy(initialize), {}, nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"), {}, nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy(hover), {}, nullptr});
    lsp_post(server, {LSP_EVENT_INPUT_ENDED, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(server), 1);
    CHECK(server->exited);
    CHECK_EQ(out.writes, 1);
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);

    // A write that fails ends the loop with 1, even after a shutdown, said
    // once: here the shutdown's answer, so the request and the exit after
    // it are never handled.
    out = {};
    out.fail_from = 2;
    server = lsp_test_server(&out);
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy(initialize), {}, nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"),
                      {}, nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy(hover), {}, nullptr});
    lsp_post(server, {LSP_EVENT_MESSAGE, lsp_test_heap_copy("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"), {}, nullptr});
    lsp_post(server, {LSP_EVENT_INPUT_ENDED, {}, {}, nullptr});
    CHECK_EQ(lsp_loop(server), 1);
    CHECK(server->exited);
    CHECK_EQ(server->status, 1);
    CHECK_EQ(out.writes, 2);
    CHECK_EQ(count_of(lsp_test_log_text(&out),
                      "rig lsp: can't write a message to stdout: the editor has gone, so rig lsp ends\n"),
             1);
    lsp_server_free(server);
    array_free(&out.written);
    array_free(&out.log);
}
