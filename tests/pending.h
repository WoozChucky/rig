// pending.h: tests/macos-pending, the tests macOS can't pass yet, read by
// both test programs (bin/unit-tests, bin/run-tests) on macOS alone.
//
// The file has a line per test: `unit NAME` names one of bin/unit-tests'
// tests, `test NAME` one of bin/run-tests', as each program reports it.
// Blank lines and lines starting with # are left out. A listed test that
// fails is PENDING, not FAIL; a listed test that passes fails, so the list
// can't keep a test it no longer needs; and a line naming no test fails
// too (pending_unseen), so the list can't go stale.
//
// It's included by unit.cpp and runner.cpp after base.cpp, whose String,
// Array and Arena it uses.

#pragma once

static const char *PENDING_FILE = "tests/macos-pending";

struct Pending_Entry {
    String kind;  // "unit" or "test"
    String name;
    int line;     // in PENDING_FILE, from 1
    bool seen;    // pending_outcome met it
};

// Reads `text`, PENDING_FILE's, into `entries`. False with *error, naming
// the line, for a line that isn't a blank, a comment, or one of the two
// kinds and a name.
static bool pending_parse(Arena *a, String text, Array<Pending_Entry> *entries, String *error) {
    int line = 0;
    s64 i = 0;
    while (i < text.count) {
        s64 start = i;
        while (i < text.count && text.data[i] != '\n') i++;
        String content = string_slice(text, start, i - start);
        if (i < text.count) i++;
        line++;
        if (content.count && content.data[content.count - 1] == '\r') content.count--;
        if (!content.count || content.data[0] == '#') continue;
        s64 space = 0;
        while (space < content.count && content.data[space] != ' ') space++;
        String kind = string_slice(content, 0, space);
        String name = space < content.count ? string_slice(content, space + 1, content.count - space - 1) : String{};
        bool known = string_eq(kind, str("unit")) || string_eq(kind, str("test"));
        bool one_word = name.count > 0;
        for (s64 k = 0; k < name.count && one_word; k++) one_word = name.data[k] != ' ' && name.data[k] != '\t';
        if (!known || !one_word) {
            *error = string_printf(a, "%s:%d: expected 'unit NAME' or 'test NAME'", PENDING_FILE, line);
            return false;
        }
        Pending_Entry entry = {};
        entry.kind = string_copy(a, kind);
        entry.name = string_copy(a, name);
        entry.line = line;
        array_add(entries, entry);
    }
    return true;
}

enum Pending_Outcome {
    PENDING_NOT_LISTED,     // reported as ever
    PENDING_STILL_FAILING,  // PENDING, not FAIL
    PENDING_NOW_PASSES,     // FAIL: it's to come off the list
};

// What the result of the test `name` of `kind` becomes, `failed` or not,
// the entry naming it marked seen. Names are compared exactly.
static Pending_Outcome pending_outcome(Array<Pending_Entry> *entries, String kind, String name, bool failed) {
    for (s64 k = 0; k < entries->count; k++) {
        Pending_Entry *entry = &(*entries)[k];
        if (!string_eq(entry->kind, kind) || !string_eq(entry->name, name)) continue;
        entry->seen = true;
        return failed ? PENDING_STILL_FAILING : PENDING_NOW_PASSES;
    }
    return PENDING_NOT_LISTED;
}

// A message for each entry of `kind` pending_outcome never met: a line
// naming a test that isn't one.
static Array<String> pending_unseen(Arena *a, Array<Pending_Entry> entries, String kind) {
    Array<String> messages = {};
    for (s64 k = 0; k < entries.count; k++) {
        if (entries[k].seen || !string_eq(entries[k].kind, kind)) continue;
        array_add(&messages, string_printf(a, "%s:%d names '" STR_FMT "', which isn't a test", PENDING_FILE,
                                           entries[k].line, STR_ARG(entries[k].name)));
    }
    return messages;
}

// PENDING_FILE read into `entries`, on macOS; nothing elsewhere. A missing
// file is an empty list. False, said on stderr after `program`, when it
// can't be read or has a bad line: the run stops there.
static bool pending_load(Arena *a, const char *program, Array<Pending_Entry> *entries) {
    if (!HOST_IS_MACOS || !os_file_exists(str(PENDING_FILE))) return true;
    String text = {};
    String error = {};
    if (!os_read_file(a, str(PENDING_FILE), &text)) {
        error = string_printf(a, "%s: can't be read", PENDING_FILE);
    } else if (pending_parse(a, text, entries, &error)) {
        return true;
    }
    fprintf(stderr, "%s: " STR_FMT "\n", program, STR_ARG(error));
    return false;
}
