// test_lsp_text.cpp: positions, documents and URIs (src/lsp_text.h, issue
// #311): LSP positions in UTF-16 and UTF-8 made byte offsets and back,
// through surrogate pairs, a position inside a character, past a line's
// end and past the text's, \r\n and a lone \r, and a byte-order mark in
// a file's text and U+FEFF in an open document's, and a text's lines,
// which give lsp_position's position of every offset;
// Rig's line and column made a byte offset by Rig's own lines, and back; a
// document's incremental edits, in both units, and the changes refused;
// the edits a document records, and offsets mapped through them, forward
// and back, at an edit's edges and inside it, through a replacement, an
// insert, a deletion and an edit of the whole text, and a lone offset
// mapped back as a range's end, and nearest, text typed since standing
// where it was typed (issue #314); file URIs made paths
// (. and .. taken away, an escaped separator
// refused, a share's written with four slashes) and paths URIs, by
// Windows' rules and Linux's on either host.

#include "test.h"

#include "../../src/lsp_text.h"

// a é 😀 z \r\n line2 \r line3 \n, 22 bytes: a 0, é 1-2, 😀 3-6 (two UTF-16
// units, a surrogate pair), z 7, \r\n 8-9, line2 10-14, \r 15, line3 16-20,
// \n 21. Its lines, to the editor: 0 is "aé😀z", 1 "line2", 2 "line3", 3 the
// empty one after the last \n.
static const char LSP_T[] = "a\xC3\xA9\xF0\x9F\x98\x80z\r\nline2\rline3\n";

// lsp_offset of a client's text, or with `from_disk` a file's.
static s64 offset_of(const char *text, s64 line, s64 character, Lsp_Encoding e, bool from_disk = false) {
    return lsp_offset(str(text), Lsp_Position{line, character}, e, from_disk);
}

// Checks lsp_position of `offset`, printing both positions when it's wrong.
static void check_position(const char *text, s64 offset, Lsp_Encoding e, s64 line, s64 character,
                           bool from_disk = false) {
    Lsp_Position p = lsp_position(str(text), offset, e, from_disk);
    if (p.line != line || p.character != character) {
        fprintf(stderr, "  offset %lld: (%lld,%lld), expected (%lld,%lld)\n", (long long)offset, (long long)p.line,
                (long long)p.character, (long long)line, (long long)character);
    }
    CHECK_EQ(p.line, line);
    CHECK_EQ(p.character, character);
}

TEST(lsp_offsets) {
    CHECK_EQ(str(LSP_T).count, 22);
    CHECK_EQ(offset_of(LSP_T, 0, 0, LSP_UTF16), 0);
    CHECK_EQ(offset_of(LSP_T, 0, 1, LSP_UTF16), 1);
    CHECK_EQ(offset_of(LSP_T, 0, 2, LSP_UTF16), 3);
    CHECK_EQ(offset_of(LSP_T, 0, 3, LSP_UTF16), 3);  // between 😀's two halves: its start
    CHECK_EQ(offset_of(LSP_T, 0, 4, LSP_UTF16), 7);
    CHECK_EQ(offset_of(LSP_T, 0, 5, LSP_UTF16), 8);
    CHECK_EQ(offset_of(LSP_T, 0, 99, LSP_UTF16), 8);  // past the line's end: its end, before \r\n
    CHECK_EQ(offset_of(LSP_T, 1, 0, LSP_UTF16), 10);
    CHECK_EQ(offset_of(LSP_T, 1, 5, LSP_UTF16), 15);
    CHECK_EQ(offset_of(LSP_T, 2, 0, LSP_UTF16), 16);  // a lone \r ends a line for the editor
    CHECK_EQ(offset_of(LSP_T, 2, 1, LSP_UTF16), 17);
    CHECK_EQ(offset_of(LSP_T, 3, 0, LSP_UTF16), 22);
    CHECK_EQ(offset_of(LSP_T, 9, 0, LSP_UTF16), 22);  // past the text's end: its end
    CHECK_EQ(offset_of(LSP_T, 0, 1, LSP_UTF8), 1);
    CHECK_EQ(offset_of(LSP_T, 0, 2, LSP_UTF8), 1);  // inside é: its start
    CHECK_EQ(offset_of(LSP_T, 0, 3, LSP_UTF8), 3);
    CHECK_EQ(offset_of(LSP_T, 0, 7, LSP_UTF8), 7);
    CHECK_EQ(offset_of(LSP_T, 0, 8, LSP_UTF8), 8);
    // Negative numbers, which no client sends, are the first: a negative
    // character the line's start, a negative line the first line.
    CHECK_EQ(offset_of(LSP_T, 1, -1, LSP_UTF16), 10);
    CHECK_EQ(offset_of(LSP_T, -1, 3, LSP_UTF16), 3);
    // A byte that isn't valid UTF-8 is one unit in both: \xFF here, and
    // \xE2\x82, a character cut short, two.
    CHECK_EQ(offset_of("a\xFF" "b", 0, 2, LSP_UTF16), 2);
    CHECK_EQ(offset_of("a\xFF" "b", 0, 2, LSP_UTF8), 2);
    CHECK_EQ(offset_of("\xE2\x82" "b", 0, 2, LSP_UTF16), 2);
    // The empty text has one empty line.
    CHECK_EQ(offset_of("", 0, 0, LSP_UTF16), 0);
    CHECK_EQ(offset_of("", 4, 4, LSP_UTF16), 0);
}

TEST(lsp_positions) {
    check_position(LSP_T, 0, LSP_UTF16, 0, 0);
    check_position(LSP_T, 3, LSP_UTF16, 0, 2);
    check_position(LSP_T, 5, LSP_UTF16, 0, 2);  // inside 😀: its start
    check_position(LSP_T, 7, LSP_UTF16, 0, 4);
    check_position(LSP_T, 8, LSP_UTF16, 0, 5);
    check_position(LSP_T, 9, LSP_UTF16, 0, 5);  // inside \r\n: the line's end
    check_position(LSP_T, 10, LSP_UTF16, 1, 0);
    check_position(LSP_T, 15, LSP_UTF16, 1, 5);  // the lone \r: line 1's end
    check_position(LSP_T, 16, LSP_UTF16, 2, 0);
    check_position(LSP_T, 21, LSP_UTF16, 2, 5);
    check_position(LSP_T, 22, LSP_UTF16, 3, 0);
    check_position(LSP_T, 99, LSP_UTF16, 3, 0);  // past the end: the end
    check_position(LSP_T, -1, LSP_UTF16, 0, 0);
    check_position(LSP_T, 7, LSP_UTF8, 0, 7);
    check_position(LSP_T, 2, LSP_UTF8, 0, 1);  // inside é: its start
    check_position("a\xFF" "b", 2, LSP_UTF16, 0, 2);
    check_position("", 0, LSP_UTF16, 0, 0);
    // Every offset at a character's start goes back to itself through its
    // position, in both units.
    static const s64 starts[] = {0, 1, 3, 7, 8, 10, 15, 16, 21, 22};
    for (s64 offset : starts) {
        CHECK_EQ(lsp_offset(str(LSP_T), lsp_position(str(LSP_T), offset, LSP_UTF16, false), LSP_UTF16, false), offset);
        CHECK_EQ(lsp_offset(str(LSP_T), lsp_position(str(LSP_T), offset, LSP_UTF8, false), LSP_UTF8, false), offset);
    }
}

TEST(lsp_lines_positions) {
    // lsp_lines_position gives lsp_position's answer for every offset, from
    // before the text's start to past its end, in both units, read from
    // the disk or not: through \r\n, a lone \r, a last line with no break,
    // an empty line at the end, surrogate pairs, bytes that aren't UTF-8, a
    // byte-order mark (no character of a file's first line, one of a
    // client's text), and the empty text.
    static const char *const texts[] = {
        LSP_T,
        "\xEF\xBB\xBF" "ab\r\n\r\ncd\re",
        "\xEF\xBB",
        "x\n\n\ny",
        "a\xFF" "b\r",
        "",
        "\n",
        "\r\r\n\n\r",
    };
    for (const char *text : texts) {
        String t = str(text);
        for (int disk = 0; disk < 2; disk++) {
            bool from_disk = disk == 1;
            Lsp_Lines lines = {};
            lsp_lines_make(&lines, t, from_disk);
            for (int units = 0; units < 2; units++) {
                Lsp_Encoding e = units ? LSP_UTF8 : LSP_UTF16;
                for (s64 offset = -2; offset <= t.count + 2; offset++) {
                    Lsp_Position want = lsp_position(t, offset, e, from_disk);
                    Lsp_Position got = lsp_lines_position(&lines, t, offset, e);
                    if (got.line != want.line || got.character != want.character) {
                        fprintf(stderr, "  \"%s\" offset %lld: (%lld,%lld), expected (%lld,%lld)\n", text,
                                (long long)offset, (long long)got.line, (long long)got.character,
                                (long long)want.line, (long long)want.character);
                    }
                    CHECK_EQ(got.line, want.line);
                    CHECK_EQ(got.character, want.character);
                }
            }
            lsp_lines_free(&lines);
        }
    }
}

TEST(rig_offsets) {
    // A byte-order mark, then ab \n cd \r e \n: BOM 0-2, a 3, b 4, \n 5,
    // c 6, d 7, \r 8, e 9, \n 10. Split so \xBF doesn't take "ab" as hex.
    const char *text = "\xEF\xBB\xBF" "ab\ncd\re\n";
    String t = str(text);
    CHECK_EQ(t.count, 11);
    CHECK_EQ(rig_offset(t, 1, 1), 3);  // line 1's columns are counted after the mark
    CHECK_EQ(rig_offset(t, 1, 2), 4);
    CHECK_EQ(rig_offset(t, 1, 99), 5);  // past the line's end: its end, the \n
    CHECK_EQ(rig_offset(t, 2, 1), 6);
    CHECK_EQ(rig_offset(t, 2, 4), 9);  // e: a lone \r is a column, not a line break, for Rig
    CHECK_EQ(rig_offset(t, 2, 99), 10);
    CHECK_EQ(rig_offset(t, 3, 1), 11);  // the end
    CHECK_EQ(rig_offset(t, 9, 1), 11);  // past the text: its end
    CHECK_EQ(rig_offset(t, 0, 0), 3);   // before line 1, column 1: its start
    // The same offsets to the editor, whose lines a lone \r ends: Rig's 2:4
    // is the editor's line 2, and in a file read from the disk the mark is
    // no character.
    check_position(text, 9, LSP_UTF16, 2, 0, true);
    check_position(text, 3, LSP_UTF16, 0, 0, true);
    check_position(text, 1, LSP_UTF16, 0, 0, true);  // inside the mark: line 0's start
    CHECK_EQ(offset_of(text, 0, 0, LSP_UTF16, true), 3);
    CHECK_EQ(offset_of(text, 0, 1, LSP_UTF16, true), 4);
    // In a text the client sent, an open document's, EF BB BF is U+FEFF, a
    // character: one UTF-16 unit, three bytes. Rig's columns still start
    // after it, as the compiler skips it in any text, so Rig's 1:1, the a,
    // is the editor's (0,1).
    check_position(text, 3, LSP_UTF16, 0, 1);
    check_position(text, 3, LSP_UTF8, 0, 3);
    check_position(text, 1, LSP_UTF16, 0, 0);  // inside U+FEFF: its start
    check_position(text, 9, LSP_UTF16, 2, 0);
    CHECK_EQ(offset_of(text, 0, 0, LSP_UTF16), 0);
    CHECK_EQ(offset_of(text, 0, 1, LSP_UTF16), 3);
    CHECK_EQ(offset_of(text, 0, 2, LSP_UTF16), 4);
    // A line ending in \r\n ends before the \r: Rig's lines end at LF or
    // CRLF, so the \r is no column of the line to move past.
    String crlf = str("ab\r\ncd");
    CHECK_EQ(rig_offset(crlf, 1, 3), 2);
    CHECK_EQ(rig_offset(crlf, 1, 99), 2);
    CHECK_EQ(rig_offset(crlf, 2, 2), 5);
    CHECK_EQ(rig_offset(crlf, 2, 99), 6);
    CHECK_EQ(rig_offset(str(""), 1, 1), 0);
}

TEST(rig_places) {
    // A byte-order mark, then ab \r\n cd \r e \n: BOM 0-2, a 3, b 4, \r 5,
    // \n 6, c 7, d 8, \r 9, e 10, \n 11, the end 12.
    String t = str("\xEF\xBB\xBF" "ab\r\ncd\re\n");
    CHECK_EQ(t.count, 12);
    struct Place {
        s64 offset, line, col;
        bool back;  // rig_offset makes the offset of the place
    };
    static const Place places[] = {
        {0, 1, 1, false},  // inside the mark: line 1's start
        {2, 1, 1, false},
        {3, 1, 1, true},  // line 1's columns are counted after the mark
        {4, 1, 2, true},
        {5, 1, 3, true},   // the \r of a \r\n, the line's end
        {6, 1, 4, false},  // its \n: rig_offset gives the line's end, 5
        {7, 2, 1, true},
        {9, 2, 3, true},  // a lone \r is a column, not a line break, for Rig
        {10, 2, 4, true},
        {11, 2, 5, true},
        {12, 3, 1, true},   // the end
        {40, 3, 1, false},  // past the end: the end's
        {-1, 1, 1, false},
    };
    for (const Place &p : places) {
        s64 line = 0, col = 0;
        rig_place(t, p.offset, &line, &col);
        if (line != p.line || col != p.col) {
            fprintf(stderr, "  offset %lld: %lld:%lld, expected %lld:%lld\n", (long long)p.offset, (long long)line,
                    (long long)col, (long long)p.line, (long long)p.col);
        }
        CHECK_EQ(line, p.line);
        CHECK_EQ(col, p.col);
        if (p.back) CHECK_EQ(rig_offset(t, (s32)line, (s32)col), p.offset);
    }
    CHECK_EQ(rig_offset(t, 1, 4), 5);
    // With no mark, line 1's columns start at the text's start.
    s64 line = 0, col = 0;
    rig_place(str("ab\n"), 0, &line, &col);
    CHECK_EQ(line, 1);
    CHECK_EQ(col, 1);
    rig_place(str("ab\n"), 2, &line, &col);
    CHECK_EQ(line, 1);
    CHECK_EQ(col, 3);
}

// A document holding `text`, named file:///p/a.rig (its path is never read
// here), at version 7, which no change touches.
static Lsp_Document document_of(const char *text) {
    Lsp_Document d = {};
    d.uri = str("file:///p/a.rig");
    d.version = 7;
    for (const char *c = text; *c; c++) array_add(&d.text, (u8)*c);
    return d;
}

static String document_text(const Lsp_Document *d) {
    return String{d->text.data, d->text.count};
}

// Frees what document_of and the changes gave d: its text and its edits.
static void document_free(Lsp_Document *d) {
    array_free(&d->text);
    array_free(&d->edits);
}

// Applies the change `json` to d, checking it was taken.
static void change(Lsp_Document *d, const char *json, Lsp_Encoding e) {
    Arena a = {};
    Json *j = nullptr;
    String why = {};
    CHECK(json_parse(&a, str(json), &j, &why));
    bool ok = j && lsp_document_change(d, j, e, &why);
    if (!ok) fprintf(stderr, "  lsp_document_change: " STR_FMT "\n", STR_ARG(why));
    CHECK(ok);
    arena_free(&a);
}

// Applies the change `json` to d, checking it was refused with `expected`
// and d left as it was.
static void change_refused(Lsp_Document *d, const char *json, const char *expected) {
    Arena a = {};
    Json *j = nullptr;
    String why = {};
    CHECK(json_parse(&a, str(json), &j, &why));
    String before = string_copy(&a, document_text(d));
    CHECK(j && !lsp_document_change(d, j, LSP_UTF16, &why));
    CHECK_STR(why, expected);
    CHECK(string_eq(document_text(d), before));
    arena_free(&a);
}

// x := "é😀";\nmain :: () {}\n, é and 😀 written out.
static const char LSP_SOURCE[] = "x := \"\xC3\xA9\xF0\x9F\x98\x80\";\nmain :: () {}\n";

TEST(lsp_document_changes) {
    Lsp_Document d = document_of(LSP_SOURCE);
    // UTF-16: x := "é is 7 units, so ! goes after é, before 😀.
    change(&d, R"({"range":{"start":{"line":0,"character":7},"end":{"line":0,"character":7}},"text":"!"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "x := \"\xC3\xA9!\xF0\x9F\x98\x80\";\nmain :: () {}\n");
    change(&d, R"({"range":{"start":{"line":1,"character":0},"end":{"line":1,"character":4}},"text":"start"})",
           LSP_UTF16);
    CHECK_STR(document_text(&d), "x := \"\xC3\xA9!\xF0\x9F\x98\x80\";\nstart :: () {}\n");
    change(&d, R"({"range":{"start":{"line":0,"character":0},"end":{"line":1,"character":0}},"text":""})", LSP_UTF16);
    CHECK_STR(document_text(&d), "start :: () {}\n");
    // A range past the text's end is its end: the text is appended.
    change(&d, R"({"range":{"start":{"line":5,"character":0},"end":{"line":9,"character":9}},"text":"// end"})",
           LSP_UTF16);
    CHECK_STR(document_text(&d), "start :: () {}\n// end");
    // No range: the whole text.
    change(&d, R"({"text":"y"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "y");
    // An end before its start is the start: an insert there.
    change(&d, R"({"range":{"start":{"line":0,"character":1},"end":{"line":0,"character":0}},"text":"z"})",
           LSP_UTF16);
    CHECK_STR(document_text(&d), "yz");
    // A null range is no range, and rangeLength, which LSP deprecates, is
    // ignored.
    change(&d, R"({"range":null,"rangeLength":5,"text":"whole"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "whole");
    // Refused, the document unchanged.
    change_refused(&d, R"({"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":1}}})",
                   "a change needs a string 'text'");
    change_refused(&d, R"({"text":7})", "a change needs a string 'text'");
    change_refused(&d, R"({"range":{"start":{"line":0,"character":0}},"text":"q"})",
                   "a range needs 'start' and 'end' positions");
    change_refused(&d, R"({"range":{"start":{"line":0},"end":{"line":0,"character":1}},"text":"q"})",
                   "a range needs 'start' and 'end' positions");
    change_refused(&d, R"({"range":{"start":{"line":0,"character":0.5},"end":{"line":0,"character":1}},"text":"q"})",
                   "a range needs 'start' and 'end' positions");
    change_refused(&d, R"({"range":[],"text":"q"})", "a range needs 'start' and 'end' positions");
    CHECK_STR(document_text(&d), "whole");
    CHECK_EQ(d.version, 7);  // the version comes with the didChange, not with each change
    // To the empty text and back.
    change(&d, R"({"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":5}},"text":""})", LSP_UTF16);
    CHECK_EQ(d.text.count, 0);
    change(&d, R"({"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":0}},"text":"a"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "a");
    CHECK_EQ(d.version, 7);
    document_free(&d);

    // UTF-8: é is two units, so character 7 is inside it, and the insert goes
    // at its start (in UTF-16 it would go after é, at byte 8).
    d = document_of(LSP_SOURCE);
    change(&d, R"({"range":{"start":{"line":0,"character":7},"end":{"line":0,"character":7}},"text":"!"})", LSP_UTF8);
    CHECK_STR(document_text(&d), "x := \"!\xC3\xA9\xF0\x9F\x98\x80\";\nmain :: () {}\n");
    // 😀, bytes 9 to 12 now, replaced: characters 9 to 13. In UTF-16 the
    // start would be the same byte, but the end would be past the line's end.
    change(&d, R"({"range":{"start":{"line":0,"character":9},"end":{"line":0,"character":13}},"text":"?"})", LSP_UTF8);
    CHECK_STR(document_text(&d), "x := \"!\xC3\xA9?\";\nmain :: () {}\n");
    document_free(&d);

    // A text that outgrows its buffer: 100 bytes inserted between the a and
    // the b of "ab", for which array_add reserved 8, so the buffer grows and
    // the tail, b, moves into the bigger one.
    d = document_of("ab");
    change(&d,
           R"({"range":{"start":{"line":0,"character":1},"end":{"line":0,"character":1}},"text":")"
           "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789"
           R"("})",
           LSP_UTF16);
    CHECK_STR(document_text(&d),
              "a0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789b");
    CHECK(d.text.count <= d.text.capacity);
    document_free(&d);

    // A client's text that starts with U+FEFF holds it as a character, the
    // first of its line: no byte-order mark, which only a file read from
    // the disk has. So the a is (0,1)-(0,2) in UTF-16 and (0,3)-(0,4) in
    // UTF-8, U+FEFF being one unit and three bytes.
    d = document_of("\xEF\xBB\xBF" "ab\n");
    change(&d, R"({"range":{"start":{"line":0,"character":1},"end":{"line":0,"character":2}},"text":"X"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "\xEF\xBB\xBF" "Xb\n");
    change(&d, R"({"range":{"start":{"line":0,"character":3},"end":{"line":0,"character":4}},"text":"Y"})", LSP_UTF8);
    CHECK_STR(document_text(&d), "\xEF\xBB\xBF" "Yb\n");
    document_free(&d);

    // A text never allocated, as an empty didOpen's is, gets one.
    d = {};
    change(&d, R"({"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":0}},"text":"main"})",
           LSP_UTF16);
    CHECK_STR(document_text(&d), "main");
    CHECK(d.text.count <= d.text.capacity);
    document_free(&d);
}

// Checks that d's edit numbered `number` is {start, end, inserted}.
static void check_edit(Lsp_Document *d, s64 number, s64 start, s64 end, s64 inserted) {
    s64 i = number - d->edits_from;
    CHECK(i >= 0 && i < d->edits.count);
    if (i < 0 || i >= d->edits.count) return;
    Lsp_Edit e = d->edits[i];
    if (e.start != start || e.end != end || e.inserted != inserted) {
        fprintf(stderr, "  edit %lld: {%lld, %lld, %lld}, expected {%lld, %lld, %lld}\n", (long long)number,
                (long long)e.start, (long long)e.end, (long long)e.inserted, (long long)start, (long long)end,
                (long long)inserted);
    }
    CHECK_EQ(e.start, start);
    CHECK_EQ(e.end, end);
    CHECK_EQ(e.inserted, inserted);
}

TEST(lsp_edits_recorded) {
    Lsp_Document d = document_of("x := 1;\n");
    CHECK_EQ(d.edits.count, 0);
    CHECK_EQ(d.edits_from, 0);
    // The 1, bytes 5 to 6, made 22.
    change(&d, R"({"range":{"start":{"line":0,"character":5},"end":{"line":0,"character":6}},"text":"22"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "x := 22;\n");
    CHECK_EQ(d.edits.count, 1);
    check_edit(&d, 0, 5, 6, 2);
    // An insert: nothing replaced, at byte 9, the empty last line.
    change(&d, R"({"range":{"start":{"line":1,"character":0},"end":{"line":1,"character":0}},"text":"y"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "x := 22;\ny");
    check_edit(&d, 1, 9, 9, 1);
    // No range: the whole text, all 10 bytes of it, replaced.
    change(&d, R"({"text":"z"})", LSP_UTF16);
    CHECK_STR(document_text(&d), "z");
    check_edit(&d, 2, 0, 10, 1);
    // A refused change records nothing.
    change_refused(&d, R"({"range":{"start":{"line":0,"character":0},"end":{"line":0,"character":1}}})",
                   "a change needs a string 'text'");
    CHECK_EQ(d.edits.count, 3);
    // Forgetting the edits numbered below 2 leaves the third, numbered 2.
    lsp_document_forget_edits(&d, 2);
    CHECK_EQ(d.edits.count, 1);
    CHECK_EQ(d.edits_from, 2);
    check_edit(&d, 2, 0, 10, 1);
    // The numbers go on from there. Forgetting below what's already gone
    // changes nothing; forgetting past the last drops them all, and the
    // next edit's number stays 4.
    change(&d, R"({"range":{"start":{"line":0,"character":1},"end":{"line":0,"character":1}},"text":"!"})", LSP_UTF16);
    check_edit(&d, 3, 1, 1, 1);
    lsp_document_forget_edits(&d, 1);
    CHECK_EQ(d.edits_from, 2);
    CHECK_EQ(d.edits.count, 2);
    lsp_document_forget_edits(&d, 9);
    CHECK_EQ(d.edits.count, 0);
    CHECK_EQ(d.edits_from, 4);
    document_free(&d);
}

// The two edits the mapping tests go through, of abcdefghij (10 bytes):
// E1 makes cd (2 to 4) XYZ, abXYZefghij; E2 then inserts a byte at 0,
// _abXYZefghij (12 bytes).
static const Lsp_Edit LSP_EDITS[] = {{2, 4, 3}, {0, 0, 1}};

// Two more edits of abcdefghij, each alone: one deletes cd, abefghij, and
// one replaces the whole text with a single byte.
static const Lsp_Edit LSP_DELETE[] = {{2, 4, 0}};
static const Lsp_Edit LSP_WHOLE[] = {{0, 10, 1}};

// Checks that [start, end] maps through the `count` edits (forward, or
// `back`) to [to_start, to_end], or has no answer (to_start -1), leaving it
// unchanged then.
static void check_move(const Lsp_Edit *edits, s64 count, bool back, s64 start, s64 end, s64 to_start,
                       s64 to_end) {
    s64 s = start, e = end;
    bool ok = back ? lsp_edits_unmap(edits, count, &s, &e) : lsp_edits_map(edits, count, &s, &e);
    if (ok != (to_start >= 0) || (ok && (s != to_start || e != to_end))) {
        fprintf(stderr, "  %s [%lld, %lld]: %s [%lld, %lld]\n", back ? "unmap" : "map", (long long)start,
                (long long)end, ok ? "gave" : "no answer, left", (long long)s, (long long)e);
    }
    CHECK(ok == (to_start >= 0));
    CHECK_EQ(s, ok ? to_start : start);
    CHECK_EQ(e, ok ? to_end : end);
}

// check_move forward through LSP_EDITS.
static void check_map(s64 start, s64 end, s64 to_start, s64 to_end) {
    check_move(LSP_EDITS, 2, false, start, end, to_start, to_end);
}

// The same, back through LSP_EDITS, from the text after them to before.
static void check_unmap(s64 start, s64 end, s64 to_start, s64 to_end) {
    check_move(LSP_EDITS, 2, true, start, end, to_start, to_end);
}

TEST(lsp_edits_map_forward) {
    check_map(0, 1, 1, 2);    // a: moved by E2's insert
    check_map(0, 2, 1, 3);    // ab: its end at E1's start stays before it
    check_map(4, 6, 6, 8);    // ef: after E1, one byte more, and E2's
    check_map(1, 5, 2, 7);    // bcde: around E1, it grows with it
    check_map(2, 3, -1, -1);  // c: replaced
    check_map(3, 5, -1, -1);  // de: its start replaced
    check_map(0, 3, -1, -1);  // abc: its end inside E1
    check_map(1, 4, -1, -1);  // bcd: its end at E1's end, after the replaced d
    check_map(0, 0, 1, 1);    // empty, at E2's insert: after it
    check_map(10, 10, 12, 12);
    // No edits: everything stays.
    s64 s = 3, e = 7;
    CHECK(lsp_edits_map(LSP_EDITS, 0, &s, &e));
    CHECK_EQ(s, 3);
    CHECK_EQ(e, 7);
}

TEST(lsp_edits_map_back) {
    check_unmap(1, 2, 0, 1);    // a
    check_unmap(6, 8, 4, 6);    // ef
    check_unmap(3, 4, -1, -1);  // X, typed since
    check_unmap(0, 1, -1, -1);  // the inserted _
    check_unmap(2, 3, 1, 2);    // b
    check_unmap(2, 7, 1, 5);    // bXYZe, around E1: bcde
    check_unmap(2, 6, -1, -1);  // bXYZ: its end at E1's end, after the typed Z
    check_unmap(12, 12, 10, 10);
}

TEST(lsp_edits_map_delete) {
    // Forward, what follows cd moves back two bytes, and a range ending
    // where cd ended lost its last byte.
    check_move(LSP_DELETE, 1, false, 0, 2, 0, 2);    // ab
    check_move(LSP_DELETE, 1, false, 4, 6, 2, 4);    // ef
    check_move(LSP_DELETE, 1, false, 4, 4, 2, 2);    // empty, after cd
    check_move(LSP_DELETE, 1, false, 1, 5, 1, 3);    // bcde: around cd, be
    check_move(LSP_DELETE, 1, false, 1, 4, -1, -1);  // bcd: its end at cd's end
    check_move(LSP_DELETE, 1, false, 2, 3, -1, -1);  // c: deleted
    // Back, the deletion is an insert of cd at 2: a start there moves past
    // it, an end there stays before it.
    check_move(LSP_DELETE, 1, true, 2, 2, 4, 4);  // empty, where cd was
    check_move(LSP_DELETE, 1, true, 2, 4, 4, 6);  // ef
    check_move(LSP_DELETE, 1, true, 0, 2, 0, 2);  // ab
    check_move(LSP_DELETE, 1, true, 1, 3, 1, 5);  // be: bcde
}

// Checks that the offset `offset`, a range's end, maps back through the
// `count` edits to `to`, or has no answer (to -1), leaving it unchanged
// then.
static void check_unmap_end(const Lsp_Edit *edits, s64 count, s64 offset, s64 to) {
    s64 o = offset;
    bool ok = lsp_edits_unmap_end(edits, count, &o);
    CHECK(ok == (to >= 0));
    CHECK_EQ(o, ok ? to : offset);
}

TEST(lsp_edits_unmap_end) {
    // In _abXYZefghij, an end stays before what was typed at it, where an
    // empty range moves past it, or has no answer in it.
    check_unmap_end(LSP_EDITS, 2, 3, 2);     // just past ab, before the typed X: ab's end
    check_unmap_end(LSP_EDITS, 2, 0, 0);     // before the typed _
    check_unmap_end(LSP_EDITS, 2, 1, -1);    // just past the typed _
    check_unmap_end(LSP_EDITS, 2, 6, -1);    // just past the typed Z
    check_unmap_end(LSP_EDITS, 2, 7, 5);     // just past e
    check_unmap_end(LSP_EDITS, 2, 12, 10);   // the end
    check_move(LSP_EDITS, 2, true, 3, 3, -1, -1);
    // In abefghij, cd deleted: an end where it was stays before it, ab's
    // end, where an empty range moves past it.
    check_unmap_end(LSP_DELETE, 1, 2, 2);
    check_move(LSP_DELETE, 1, true, 2, 2, 4, 4);
    check_unmap_end(LSP_DELETE, 1, 4, 6);
}

// Checks that the offset `offset` maps back nearest through the `count`
// edits to `to`.
static void check_unmap_near(const Lsp_Edit *edits, s64 count, s64 offset, s64 to) {
    s64 o = offset;
    CHECK(lsp_edits_unmap_near(edits, count, &o));
    CHECK_EQ(o, to);
}

TEST(lsp_edits_unmap_near) {
    // An insert of 5 bytes at 10: inside them, or just past them, is where
    // they were typed; before, it stays; after, it moves back.
    const Lsp_Edit insert[] = {{10, 10, 5}};
    check_unmap_near(insert, 1, 12, 10);
    check_unmap_near(insert, 1, 15, 10);
    check_unmap_near(insert, 1, 20, 15);
    check_unmap_near(insert, 1, 8, 8);
    check_unmap_near(insert, 1, 10, 10);
    // [10, 13) replaced by 2 bytes: inside them is the replaced bytes'
    // start, just past them their end.
    const Lsp_Edit replace[] = {{10, 13, 2}};
    check_unmap_near(replace, 1, 11, 10);
    check_unmap_near(replace, 1, 12, 13);
    check_unmap_near(replace, 1, 14, 15);
    // Two edits, the last first: 14 is in the 2 bytes typed at 13, which
    // was 10 before the 3 bytes typed at 0.
    const Lsp_Edit two[] = {{0, 0, 3}, {13, 13, 2}};
    check_unmap_near(two, 2, 14, 10);
    check_unmap_near(two, 2, 2, 0);
    // [10, 13) deleted: at the deletion, before the bytes deleted, as
    // lsp_edits_unmap_end keeps it; after, moved back.
    const Lsp_Edit deleted[] = {{10, 13, 0}};
    check_unmap_near(deleted, 1, 10, 10);
    check_unmap_near(deleted, 1, 11, 14);
    // No edits: as it is. A negative offset has no place.
    check_unmap_near(nullptr, 0, 7, 7);
    s64 o = -1;
    CHECK(!lsp_edits_unmap_near(insert, 1, &o));
    CHECK_EQ(o, -1);
}

TEST(lsp_edits_map_whole) {
    // Every byte was replaced, so nothing has an answer but an empty range
    // at the very end: no replaced byte comes after it, so it moves to the
    // new text's end, and back.
    check_move(LSP_WHOLE, 1, false, 0, 10, -1, -1);
    check_move(LSP_WHOLE, 1, false, 3, 5, -1, -1);
    check_move(LSP_WHOLE, 1, false, 0, 0, -1, -1);
    check_move(LSP_WHOLE, 1, false, 10, 10, 1, 1);
    check_move(LSP_WHOLE, 1, true, 0, 1, -1, -1);
    check_move(LSP_WHOLE, 1, true, 0, 0, -1, -1);
    check_move(LSP_WHOLE, 1, true, 1, 1, 10, 10);
}

// Checks that every range of abcdefghij that maps forward through the
// `count` edits comes back to itself.
static void check_round_trip(const Lsp_Edit *edits, s64 count) {
    s64 mapped = 0;
    for (s64 a = 0; a <= 10; a++) {
        for (s64 b = a; b <= 10; b++) {
            s64 s = a, e = b;
            if (!lsp_edits_map(edits, count, &s, &e)) continue;
            mapped++;
            if (!lsp_edits_unmap(edits, count, &s, &e) || s != a || e != b) {
                fprintf(stderr, "  [%lld, %lld] came back as [%lld, %lld]\n", (long long)a, (long long)b,
                        (long long)s, (long long)e);
                CHECK(false);
            }
        }
    }
    CHECK(mapped > 0);
}

TEST(lsp_edits_round_trip) {
    check_round_trip(LSP_EDITS, 2);
    check_round_trip(LSP_DELETE, 1);
    check_round_trip(LSP_WHOLE, 1);
}

// Checks the path lsp_path_from_uri_for makes of `uri` by one system's
// rules (`windows`), or that it makes none (`expected` null).
static void check_path_of(bool windows, const char *uri, const char *expected) {
    Arena a = {};
    String path = str("unchanged");
    bool ok = lsp_path_from_uri_for(&a, str(uri), &path, windows);
    if (ok != (expected != nullptr)) fprintf(stderr, "  %s: %s\n", uri, ok ? "a path" : "no path");
    CHECK(ok == (expected != nullptr));
    if (expected) {
        CHECK_STR(path, expected);
        // And back: the path made a URI is one that gives the same path.
        String back = {};
        CHECK(lsp_path_from_uri_for(&a, lsp_uri_from_path_for(&a, path, windows), &back, windows));
        CHECK_STR(back, expected);
    } else {
        CHECK_EQ(path.count, 0);
    }
    arena_free(&a);
}

// Checks the URI lsp_uri_from_path_for makes of `path`, and that it gives
// `path` back, or `path_back` when that's given.
static void check_uri_of(bool windows, const char *path, const char *expected, const char *path_back = nullptr) {
    Arena a = {};
    String uri = lsp_uri_from_path_for(&a, str(path), windows);
    CHECK_STR(uri, expected);
    String back = {};
    CHECK(lsp_path_from_uri_for(&a, uri, &back, windows));
    CHECK_STR(back, path_back ? path_back : path);
    arena_free(&a);
}

TEST(lsp_uris) {
    // Windows: a drive, its letter upper-cased and its ':' escaped or not
    // (VS Code writes file:///c%3A/...), or a share; never a path with
    // neither.
    check_path_of(true, "file:///c%3A/dev/a%20b.rig", "C:\\dev\\a b.rig");
    check_path_of(true, "file:///C:/dev/x.rig", "C:\\dev\\x.rig");
    check_path_of(true, "file:///c%3a/dev/x.rig", "C:\\dev\\x.rig");
    check_path_of(true, "file:///C:", "C:\\");
    check_path_of(true, "file:///C:/", "C:\\");
    check_path_of(true, "file://server/share/x.rig", "\\\\server\\share\\x.rig");
    check_path_of(true, "file://localhost/C:/x.rig", "C:\\x.rig");
    check_path_of(true, "file:///home/x.rig", nullptr);
    check_path_of(true, "file:///C:x.rig", nullptr);  // relative to the drive's directory
    check_path_of(true, "file:///1:/x.rig", nullptr);
    check_path_of(true, "file://server", nullptr);
    check_path_of(true, "file://server/", nullptr);
    // A share's with no host and four slashes, as some clients write it
    // (RFC 8089, E.3.2).
    check_path_of(true, "file:////server/share/x.rig", "\\\\server\\share\\x.rig");
    check_path_of(true, "file:////server", nullptr);
    // . and .. names gone, as from every path the server makes; .. stays at
    // the root.
    check_path_of(true, "file:///C:/dev/./a/../x.rig", "C:\\dev\\x.rig");
    check_path_of(true, "file:///C:/../x.rig", "C:\\x.rig");
    check_path_of(true, "file://server/share/a/../x.rig", "\\\\server\\share\\x.rig");
    // An escaped separator is no separator, and no byte of a Windows name.
    check_path_of(true, "file:///C:/dev/a%2Fb.rig", nullptr);
    check_path_of(true, "file:///C:/dev/a%5Cb.rig", nullptr);
    check_path_of(true, "file:///C:%2Fdev/x.rig", nullptr);
    check_path_of(true, "file://server%5Cshare/x.rig", nullptr);
    check_uri_of(true, "C:\\dev\\a b.rig", "file:///C:/dev/a%20b.rig");
    check_uri_of(true, "C:\\\xC3\xA9.rig", "file:///C:/%C3%A9.rig");
    check_uri_of(true, "C:\\a:b~_-.rig", "file:///C:/a%3Ab~_-.rig");
    check_uri_of(true, "\\\\server\\share\\x.rig", "file://server/share/x.rig");
    // A drive's letter is upper-cased both ways, so it comes back so.
    check_uri_of(true, "c:\\x.rig", "file:///C:/x.rig", "C:\\x.rig");
    // The \\?\ prefix (path_absolute keeps it) names the same file as the
    // path after it, which is the one an editor names.
    check_uri_of(true, "\\\\?\\C:\\x.rig", "file:///C:/x.rig", "C:\\x.rig");
    check_uri_of(true, "\\\\?\\UNC\\server\\share\\x.rig", "file://server/share/x.rig", "\\\\server\\share\\x.rig");
    check_uri_of(true, "\\\\?\\unc\\server\\share\\x.rig", "file://server/share/x.rig", "\\\\server\\share\\x.rig");
    check_uri_of(true, "\\\\?\\Volume{1}\\x.rig", "file://%3F/Volume%7B1%7D/x.rig");  // no other path names it

    // Linux: a path from the root, with no host but localhost.
    check_path_of(false, "file:///home/u/a%20b.rig", "/home/u/a b.rig");
    check_path_of(false, "file://localhost/home/u/x.rig", "/home/u/x.rig");
    check_path_of(false, "file:///home/u/a%25b%3Ac.rig", "/home/u/a%b:c.rig");
    check_path_of(false, "FILE:///home/u/x.rig", "/home/u/x.rig");  // a scheme's case doesn't matter
    check_path_of(false, "file://host/x.rig", nullptr);
    check_path_of(false, "file:///C:/dev/x.rig", "/C:/dev/x.rig");
    check_path_of(false, "file:///home/u/./a/../x.rig", "/home/u/x.rig");
    check_path_of(false, "file:///../x.rig", "/x.rig");
    check_path_of(false, "file:///home/u/a%2Fb.rig", nullptr);
    check_uri_of(false, "/home/u/\xC3\xA9.rig", "file:///home/u/%C3%A9.rig");
    check_uri_of(false, "/home/u/a b:c%d.rig", "file:///home/u/a%20b%3Ac%25d.rig");
    check_uri_of(false, "/", "file:///");
    // A \ is a byte of a Linux file's name, never a separator, so it's
    // escaped, and comes back so.
    check_uri_of(false, "/home/u/a\\b.rig", "file:///home/u/a%5Cb.rig");
    check_path_of(false, "file:///home/u/a%5Cb.rig", "/home/u/a\\b.rig");

    // Both: no file URI, a malformed escape, a NUL, a query or a fragment.
    for (int i = 0; i < 2; i++) {
        bool windows = i == 0;
        check_path_of(windows, "untitled:Untitled-1", nullptr);
        check_path_of(windows, "file:///x%zz.rig", nullptr);
        check_path_of(windows, "file:///x%2", nullptr);
        check_path_of(windows, "file:///C:/x%00.rig", nullptr);
        check_path_of(windows, "https://x/y.rig", nullptr);
        check_path_of(windows, "file:///C:/x.rig?q", nullptr);
        check_path_of(windows, "file:///C:/x.rig#f", nullptr);
        check_path_of(windows, "file:", nullptr);
        check_path_of(windows, "file://", nullptr);
        check_path_of(windows, "file:///", windows ? nullptr : "/");
    }

    // The host's own rules, through the functions the server calls.
    Arena a = {};
    String path = {};
#ifdef _WIN32
    CHECK(lsp_path_from_uri(&a, str("file:///c%3A/dev/a%20b.rig"), &path));
    CHECK_STR(path, "C:\\dev\\a b.rig");
    CHECK(!lsp_path_from_uri(&a, str("file:///home/x.rig"), &path));
    CHECK_STR(lsp_uri_from_path(&a, str("C:\\dev\\a b.rig")), "file:///C:/dev/a%20b.rig");
#else
    CHECK(lsp_path_from_uri(&a, str("file:///home/u/a%20b.rig"), &path));
    CHECK_STR(path, "/home/u/a b.rig");
    CHECK(!lsp_path_from_uri(&a, str("file://host/x.rig"), &path));
    CHECK_STR(lsp_uri_from_path(&a, str("/home/u/\xC3\xA9.rig")), "file:///home/u/%C3%A9.rig");
#endif
    arena_free(&a);
}
