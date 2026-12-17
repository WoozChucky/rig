// test_pending.cpp: tests of tests/pending.h, the reading of
// tests/macos-pending and what a listed test's result becomes.

#include "test.h"

TEST(pending_parse_reads_both_kinds) {
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(pending_parse(&a, str("# c\n\nunit lexer_numbers\ntest run/hello\n"), &entries, &error));
    CHECK_EQ(entries.count, 2);
    if (entries.count == 2) {
        CHECK_STR(entries[0].kind, "unit");
        CHECK_STR(entries[0].name, "lexer_numbers");
        CHECK_EQ(entries[0].line, 3);
        CHECK_STR(entries[1].kind, "test");
        CHECK_STR(entries[1].name, "run/hello");
        CHECK_EQ(entries[1].line, 4);
        CHECK(!entries[0].seen && !entries[1].seen);
    }
    array_free(&entries);
    arena_free(&a);
}

TEST(pending_parse_takes_the_rest_of_the_line_as_the_name) {
    // bin/run-tests' names have spaces: the name is all after the kind.
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(pending_parse(&a, str("test interpreted tests/run/hello\n"), &entries, &error));
    CHECK_EQ(entries.count, 1);
    if (entries.count == 1) CHECK_STR(entries[0].name, "interpreted tests/run/hello");
    array_free(&entries);
    arena_free(&a);
}

TEST(pending_parse_refuses_a_bad_line) {
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(!pending_parse(&a, str("unit a\nfoo bar\n"), &entries, &error));
    CHECK_STR(error, "tests/macos-pending:2: expected 'unit NAME' or 'test NAME'");
    array_free(&entries);
    entries = {};
    error = {};
    CHECK(!pending_parse(&a, str("unit\n"), &entries, &error));
    CHECK_STR(error, "tests/macos-pending:1: expected 'unit NAME' or 'test NAME'");
    array_free(&entries);
    arena_free(&a);
}

TEST(pending_outcome_listed_and_failing_is_pending) {
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(pending_parse(&a, str("test run/hello\n"), &entries, &error));
    CHECK(pending_outcome(&entries, str("test"), str("run/hello"), true) == PENDING_STILL_FAILING);
    CHECK(entries.count == 1 && entries[0].seen);
    array_free(&entries);
    arena_free(&a);
}

TEST(pending_outcome_listed_and_passing_is_an_error) {
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(pending_parse(&a, str("test run/hello\n"), &entries, &error));
    CHECK(pending_outcome(&entries, str("test"), str("run/hello"), false) == PENDING_NOW_PASSES);
    CHECK(entries.count == 1 && entries[0].seen);
    array_free(&entries);
    arena_free(&a);
}

TEST(pending_outcome_not_listed) {
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(pending_parse(&a, str("test run/hello\nunit run_hello\n"), &entries, &error));
    // Another name, or the same name of the other kind, isn't listed.
    CHECK(pending_outcome(&entries, str("test"), str("run/other"), true) == PENDING_NOT_LISTED);
    CHECK(pending_outcome(&entries, str("test"), str("run/other"), false) == PENDING_NOT_LISTED);
    CHECK(pending_outcome(&entries, str("unit"), str("run/hello"), true) == PENDING_NOT_LISTED);
    CHECK(!entries[0].seen && !entries[1].seen);
    array_free(&entries);
    arena_free(&a);
}

TEST(pending_unseen_names_the_stale_lines) {
    Arena a = arena_make();
    Array<Pending_Entry> entries = {};
    String error = {};
    CHECK(pending_parse(&a, str("test run/hello\nunit gone_unit\ntest no/such\n"), &entries, &error));
    pending_outcome(&entries, str("test"), str("run/hello"), true);
    Array<String> stale = pending_unseen(&a, entries, str("test"));
    CHECK_EQ(stale.count, 1);
    if (stale.count == 1) CHECK_STR(stale[0], "tests/macos-pending:3 names 'no/such', which isn't a test");
    array_free(&stale);
    array_free(&entries);
    arena_free(&a);
}
