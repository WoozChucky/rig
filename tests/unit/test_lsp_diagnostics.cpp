// test_lsp_diagnostics.cpp: the diagnostics rig lsp publishes
// (src/lsp_diagnostics.h, issue #311), apart from the server: a file's
// diagnostics sorted by where they start and end, then by message, the
// same one twice shown once with the first one's related lines; the
// publishDiagnostics notification written, with its version or without,
// its related lines as relatedInformation or folded into the message;
// where an error in a read-only file is shown in the project (lsp.cpp's
// lsp_relocate): the call its instance chain names, else the #import that
// reaches its module, at any depth, in a project file, else nowhere; and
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

// An index for lsp_relocate: main.rig, the project's, which imports lib
// ("lib" at 8, #import "lib"; at its start); lib's module.rig and x.rig,
// read-only, in module 1; and Preload's file, read-only, in module 2, which
// nothing imports by a string. The diagnostics are the cases, each in a
// read-only file.
static const char *const RELOCATED =
    "{\"files\":[{\"path\":\"/p/main.rig\",\"project\":true,\"hash\":\"0000000000000001\",\"module\":0},"
    "{\"path\":\"/p/lib/module.rig\",\"project\":false,\"hash\":\"0000000000000002\",\"module\":1},"
    "{\"path\":\"/p/lib/x.rig\",\"project\":false,\"hash\":\"0000000000000003\",\"module\":1},"
    "{\"path\":\"/rig/Preload.rig\",\"project\":false,\"hash\":\"0000000000000004\",\"module\":2}],"
    "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1]},{\"name\":\"lib\",\"file\":1,\"imports\":[]},"
    "{\"name\":\"Preload\",\"file\":3,\"imports\":[]}],"
    "\"preload\":2,"
    "\"strings\":[[0,8,5,1]],"
    "\"diagnostics\":["
    // 0: in x.rig, its instance called at main.rig 30.
    "{\"file\":2,\"range\":[40,41],\"message\":\"a\","
    "\"related\":[{\"message\":\"in 'f' with T = V, called at main.rig:2:16\",\"file\":0,\"at\":30}]},"
    // 1: in x.rig, nothing related: the #import that reaches lib.
    "{\"file\":2,\"range\":[40,41],\"message\":\"b\"},"
    // 2: in Preload, which no string reaches: the main file's start.
    "{\"file\":3,\"range\":[5,6],\"message\":\"c\"},"
    // 3: related first in x.rig itself, a read-only place, then in main.rig.
    "{\"file\":2,\"range\":[40,41],\"message\":\"d\",\"related\":["
    "{\"message\":\"in 'g' with T = V, called at x.rig:1:1\",\"file\":2,\"at\":0},"
    "{\"message\":\"... 2 more calls\"},"
    "{\"message\":\"in 'f' with T = V, called at main.rig:3:2\",\"file\":0,\"at\":44}]}]}";

TEST(lsp_relocated) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String why = {};
    CHECK(read_index_text(&a, RELOCATED, &x, &why));
    CHECK_STR(why, "");
    if (!x) {
        arena_free(&a);
        return;
    }
    s32 file = -1;
    s64 start = -1, end = -1;
    bool name = false;
    // The call its instance chain names: the name written there.
    CHECK(lsp_relocate(x, &x->diagnostics[0], &file, &start, &end, &name));
    CHECK_EQ(file, 0);
    CHECK_EQ(start, 30);
    CHECK_EQ(end, 30);
    CHECK(name);
    // No call: the #import's string, its quotes included.
    CHECK(lsp_relocate(x, &x->diagnostics[1], &file, &start, &end, &name));
    CHECK_EQ(file, 0);
    CHECK_EQ(start, 8);
    CHECK_EQ(end, 13);
    CHECK(!name);
    // Neither: the main file's (0,0).
    CHECK(!lsp_relocate(x, &x->diagnostics[2], &file, &start, &end, &name));
    // The first related line in a project file, past one that isn't.
    CHECK(lsp_relocate(x, &x->diagnostics[3], &file, &start, &end, &name));
    CHECK_EQ(file, 0);
    CHECK_EQ(start, 44);
    CHECK(name);
    lsp_index_free(x);

    // An import at any depth: main.rig imports app (a project module,
    // module 2, by "app" at 20), app imports mid (module 3), mid imports
    // lib (module 1), and lib's file has the error. app comes before mid,
    // so only a second pass over the modules finds that app reaches lib.
    // Before main.rig's string come dep's #import of lib, dep a read-only
    // module, which the editor can't fix, and main.rig's #load "w.rig",
    // which stays in its file's module, so isn't how the project reaches
    // lib. The first project file's string that reaches lib is taken:
    // main.rig's, before app's and mid's. Cycles (lib imports app back) end.
    const char *deep =
        "{\"files\":[{\"path\":\"/p/main.rig\",\"project\":true,\"hash\":\"0000000000000001\",\"module\":0},"
        "{\"path\":\"/p/w.rig\",\"project\":true,\"hash\":\"0000000000000002\",\"module\":0},"
        "{\"path\":\"/p/modules/app/module.rig\",\"project\":true,\"hash\":\"0000000000000003\",\"module\":2},"
        "{\"path\":\"/p/modules/mid/module.rig\",\"project\":true,\"hash\":\"0000000000000004\",\"module\":3},"
        "{\"path\":\"/rig/modules/lib/module.rig\",\"project\":false,\"hash\":\"0000000000000005\",\"module\":1},"
        "{\"path\":\"/rig/modules/dep/module.rig\",\"project\":false,\"hash\":\"0000000000000006\",\"module\":4}],"
        "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[2]},{\"name\":\"lib\",\"file\":4,\"imports\":[2]},"
        "{\"name\":\"app\",\"file\":2,\"imports\":[3]},{\"name\":\"mid\",\"file\":3,\"imports\":[1]},"
        "{\"name\":\"dep\",\"file\":5,\"imports\":[1]}],"
        "\"strings\":[[5,8,5,4],[0,0,7,1],[0,20,5,2],[2,8,5,3],[3,8,5,4]],"
        "\"diagnostics\":[{\"file\":4,\"range\":[1,2],\"message\":\"e\"}]}";
    CHECK(read_index_text(&a, deep, &x, &why));
    CHECK_STR(why, "");
    if (x) {
        CHECK(lsp_relocate(x, &x->diagnostics[0], &file, &start, &end, &name));
        CHECK_EQ(file, 0);
        CHECK_EQ(start, 20);
        CHECK_EQ(end, 25);
        CHECK(!name);
        lsp_index_free(x);
    }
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
