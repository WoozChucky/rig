// test_lsp_diagnostics.cpp: the diagnostics rig lsp publishes
// (src/lsp_diagnostics.h, issue #311), apart from the server: a file's
// diagnostics sorted by where they start and end, then by message, the
// same one twice shown once with the first one's related lines; the
// publishDiagnostics notification written, with its version or without,
// its related lines as relatedInformation or folded into the message; and
// where a name written at an offset ends, for a related line's range.
// test_lsp_checks.cpp's lsp_diagnostics_ tests follow them through the
// server.

#include "test.h"

#include "../../src/lsp_diagnostics.h"

// A diagnostic from (l1,c1) to (l2,c2) with `message`, and no related line.
static Lsp_Diagnostic diagnostic_at(s64 l1, s64 c1, s64 l2, s64 c2, const char *message) {
    Lsp_Diagnostic d = {};
    d.start = {l1, c1};
    d.end = {l2, c2};
    d.message = str(message);
    return d;
}

TEST(lsp_diagnostics_joined) {
    Array<Lsp_Diagnostic> ds = {};
    array_add(&ds, diagnostic_at(2, 0, 2, 3, "b"));
    array_add(&ds, diagnostic_at(0, 4, 0, 5, "a"));
    Lsp_Diagnostic again = diagnostic_at(2, 0, 2, 3, "b");
    array_add(&again.related, Lsp_Diagnostic_Related{str("file:///p/x.rig"), {0, 0}, {0, 1}, str("dropped")});
    array_add(&ds, again);
    array_add(&ds, diagnostic_at(2, 0, 2, 3, "a"));
    array_add(&ds, diagnostic_at(0, 4, 0, 6, "a"));
    // The same start: the one that ends first comes first, whatever their
    // messages.
    array_add(&ds, diagnostic_at(5, 0, 5, 9, "a"));
    array_add(&ds, diagnostic_at(5, 0, 5, 2, "b"));
    lsp_diagnostics_join(&ds);
    CHECK_EQ(ds.count, 6);
    if (ds.count == 6) {
        const char *messages[] = {"a", "a", "a", "b", "b", "a"};
        s64 ends[] = {5, 6, 3, 3, 2, 9};
        s64 lines[] = {0, 0, 2, 2, 5, 5};
        for (s64 i = 0; i < 6; i++) {
            CHECK_STR(ds[i].message, messages[i]);
            CHECK_EQ(ds[i].start.line, lines[i]);
            CHECK_EQ(ds[i].end.character, ends[i]);
        }
        // The first "b" stayed, with none; the second went with its line.
        CHECK_EQ(ds[3].related.count, 0);
    }
    lsp_diagnostics_free(&ds);

    // Of two equal ones, the first's related lines are kept.
    Lsp_Diagnostic first = diagnostic_at(1, 0, 1, 2, "m");
    array_add(&first.related, Lsp_Diagnostic_Related{{}, {}, {}, str("first")});
    Lsp_Diagnostic second = diagnostic_at(1, 0, 1, 2, "m");
    array_add(&second.related, Lsp_Diagnostic_Related{{}, {}, {}, str("second")});
    array_add(&ds, first);
    array_add(&ds, second);
    lsp_diagnostics_join(&ds);
    CHECK_EQ(ds.count, 1);
    if (ds.count == 1 && ds[0].related.count == 1) CHECK_STR(ds[0].related[0].message, "first");
    lsp_diagnostics_free(&ds);

    // The start decides before the end: (0,0)-(3,0) before (1,0)-(1,5),
    // which ends first. Of the same range, a message before a longer one
    // it starts: "a" before "ab".
    array_add(&ds, diagnostic_at(1, 0, 1, 5, "c"));
    array_add(&ds, diagnostic_at(0, 0, 3, 0, "c"));
    array_add(&ds, diagnostic_at(4, 0, 4, 1, "ab"));
    array_add(&ds, diagnostic_at(4, 0, 4, 1, "a"));
    lsp_diagnostics_join(&ds);
    CHECK_EQ(ds.count, 4);
    if (ds.count == 4) {
        CHECK_EQ(ds[0].start.line, 0);
        CHECK_EQ(ds[1].start.line, 1);
        CHECK_STR(ds[2].message, "a");
        CHECK_STR(ds[3].message, "ab");
    }
    lsp_diagnostics_free(&ds);
}

TEST(lsp_publish_written) {
    Arena a = arena_make();
    Array<Lsp_Diagnostic> ds = {};
    Lsp_Diagnostic d = diagnostic_at(0, 4, 0, 10, "M");
    array_add(&d.related, Lsp_Diagnostic_Related{str("file:///p/b.rig"), {1, 2}, {1, 5}, str("R")});
    array_add(&ds, d);
    CHECK_STR(lsp_publish_json(&a, str("file:///p/a.rig"), 3, ds, true),
              "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":"
              "\"file:///p/a.rig\",\"version\":3,\"diagnostics\":[{\"range\":{\"start\":{\"line\":0,"
              "\"character\":4},\"end\":{\"line\":0,\"character\":10}},\"severity\":1,\"source\":\"rig\","
              "\"message\":\"M\",\"relatedInformation\":[{\"location\":{\"uri\":\"file:///p/b.rig\",\"range\":"
              "{\"start\":{\"line\":1,\"character\":2},\"end\":{\"line\":1,\"character\":5}}},\"message\":\"R\"}]}]}}");
    // A client that can't show related information gets the line in the
    // message.
    CHECK_STR(lsp_publish_json(&a, str("file:///p/a.rig"), 3, ds, false),
              "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":"
              "\"file:///p/a.rig\",\"version\":3,\"diagnostics\":[{\"range\":{\"start\":{\"line\":0,"
              "\"character\":4},\"end\":{\"line\":0,\"character\":10}},\"severity\":1,\"source\":\"rig\","
              "\"message\":\"M\\nR\"}]}}");
    // A line with no place is folded even for one that can; a closed file's
    // diagnostics have no version.
    array_add(&ds[0].related, Lsp_Diagnostic_Related{{}, {}, {}, str("... 12 more calls")});
    CHECK_STR(lsp_publish_json(&a, str("file:///p/a.rig"), -1, ds, true),
              "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":"
              "\"file:///p/a.rig\",\"diagnostics\":[{\"range\":{\"start\":{\"line\":0,"
              "\"character\":4},\"end\":{\"line\":0,\"character\":10}},\"severity\":1,\"source\":\"rig\","
              "\"message\":\"M\\n... 12 more calls\",\"relatedInformation\":[{\"location\":{\"uri\":"
              "\"file:///p/b.rig\",\"range\":{\"start\":{\"line\":1,\"character\":2},\"end\":{\"line\":1,"
              "\"character\":5}}},\"message\":\"R\"}]}]}}");
    // The array alone, as the server compares what it last sent.
    CHECK_STR(lsp_diagnostics_json(&a, ds, false),
              "[{\"range\":{\"start\":{\"line\":0,\"character\":4},\"end\":{\"line\":0,\"character\":10}},"
              "\"severity\":1,\"source\":\"rig\",\"message\":\"M\\nR\\n... 12 more calls\"}]");
    lsp_diagnostics_free(&ds);
    // None: an empty list, which clears the file's.
    CHECK_STR(lsp_publish_json(&a, str("file:///p/a.rig"), -1, ds, false),
              "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":"
              "\"file:///p/a.rig\",\"diagnostics\":[]}}");
    CHECK_STR(lsp_diagnostics_json(&a, ds, true), "[]");
    arena_free(&a);
}

TEST(lsp_name_ends) {
    String text = str("  bigger(v)");
    CHECK_EQ(lsp_name_end(text, 2), 8);
    CHECK_EQ(lsp_name_end(text, 8), 8);  // '(': no name starts there
    CHECK_EQ(lsp_name_end(text, 9), 10);
    CHECK_EQ(lsp_name_end(text, 11), 11);
    CHECK_EQ(lsp_name_end(text, 40), 11);  // past the end: the end
    CHECK_EQ(lsp_name_end(str("x_1 y"), 0), 3);
    CHECK_EQ(lsp_name_end(str("é"), 0), 0);  // not ASCII
}
