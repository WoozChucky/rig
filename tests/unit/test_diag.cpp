// test_diag.cpp: error messages with positions (issue #5).

#include "test.h"

TEST(error_shows_line_and_caret) {
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("a.rig"), str("main :: () {\n    putz(\"x\");\n}\n"));
    diag_error(&d, {file, 2, 5}, "unknown identifier '%s'", "putz");
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d),
              "a.rig:2:5: error: unknown identifier 'putz'\n"
              "        putz(\"x\");\n"
              "        ^\n");
    CHECK_EQ(d.error_count, 1);
    arena_free(&a);
    diag_free(&d);
}

TEST(caret_follows_tabs) {
    // A tab before the error stays a tab under it, so the caret lines up
    // however wide the terminal draws tabs.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("t.rig"), str("\t\tfoo;\n"));
    diag_error(&d, {file, 1, 3}, "x");
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d), "t.rig:1:3: error: x\n    \t\tfoo;\n    \t\t^\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(crlf_is_not_printed) {
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("c.rig"), str("x;\r\ny;\r\n"));
    diag_error(&d, {file, 2, 1}, "x");
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d), "c.rig:2:1: error: x\n    y;\n    ^\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(last_line_without_newline) {
    // An error just past the end of the file, as "expected ';', found end
    // of file" is.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("e.rig"), str("abc"));
    diag_error(&d, {file, 1, 4}, "x");
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d), "e.rig:1:4: error: x\n    abc\n       ^\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(errors_keep_their_order) {
    Diagnostics d = {};
    s32 first = diag_add_file(&d, str("one.rig"), str("a\nb\n"));
    s32 second = diag_add_file(&d, str("two.rig"), str("c\n"));
    diag_error(&d, {first, 2, 1}, "second line");
    diag_error(&d, {second, 1, 1}, "other file");
    diag_error(&d, {first, 1, 1}, "first line, reported last");
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d),
              "one.rig:2:1: error: second line\n    b\n    ^\n"
              "two.rig:1:1: error: other file\n    c\n    ^\n"
              "one.rig:1:1: error: first line, reported last\n    a\n    ^\n");
    CHECK_EQ(d.error_count, 3);
    arena_free(&a);
    diag_free(&d);
}

TEST(a_withdrawn_error_is_gone) {
    // diag_withdraw takes back the errors flagged: they aren't printed, nor
    // counted, and the others keep their order, the last one included.
    Diagnostics d = {};
    s32 f = diag_add_file(&d, str("w.rig"), str("a\nb\nc\nd\ne\n"));
    diag_error(&d, {f, 1, 1}, "first");
    diag_error(&d, {f, 2, 1}, "withdrawn");
    diag_error(&d, {f, 3, 1}, "third");
    diag_error(&d, {f, 4, 1}, "withdrawn too");
    diag_error(&d, {f, 5, 1}, "fifth");
    const bool withdrawn[] = {false, true, false, true, false};
    diag_withdraw(&d, withdrawn);
    CHECK_EQ(d.error_count, 3);
    CHECK_EQ(d.messages.count, 3);
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d), "w.rig:1:1: error: first\n    a\n    ^\n"
                                   "w.rig:3:1: error: third\n    c\n    ^\n"
                                   "w.rig:5:1: error: fifth\n    e\n    ^\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(bom_is_not_part_of_line_one) {
    // The lexer counts columns after a byte-order mark (bom_is_skipped), so
    // the line shown, and the tabs the caret follows, start after it too.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("b.rig"), str("\xEF\xBB\xBF\tfoo;\n\xEF\xBB\xBF;\n"));
    diag_error(&d, {file, 1, 2}, "x");
    diag_error(&d, {file, 2, 1}, "y");  // only the file's first bytes are a mark
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d),
              "b.rig:1:2: error: x\n    \tfoo;\n    \t^\n"
              "b.rig:2:1: error: y\n    \xEF\xBB\xBF;\n    ^\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(a_files_lines_start_where_the_text_says) {
    // The table of a file's lines (diag_line_starts) gives each line the
    // start diag_line_start finds from the text: line 1 after a byte-order
    // mark, line 0 as line 1, and a line past the last at the text's end.
    // The texts end with a line break and without one, or are empty.
    String texts[] = {
        str(""),
        str("a"),
        str("a\n"),
        str("\n\n"),
        str("a\r\nbc\r\n\r\nd"),
        str("\xEF\xBB\xBF"),
        str(("\xEF\xBB\xBF"
             "ab\nc\n")),
    };
    const s64 counts[] = {1, 1, 2, 3, 4, 1, 3};
    Diagnostics d = {};
    for (s64 i = 0; i < 7; i++) {
        s32 file = diag_add_file(&d, str("x.rig"), texts[i]);
        for (s32 line = 0; line <= 6; line++) {
            CHECK_EQ(diag_file_line_start(&d, file, line), diag_line_start(texts[i], line));
        }
        CHECK_EQ(diag_line_starts(&d, file)->count, counts[i]);
    }
    diag_free(&d);
}

TEST(a_files_line_table_is_made_when_a_line_is_asked_for) {
    // An error's line, and the source a message quotes, are looked up in
    // their file's table (Source_File.line_starts), not looked for from the
    // file's start each time (issues #323 and #391): the table, empty until
    // a line is asked for, is there after. Nothing asks for a line of a.rig,
    // so its table stays empty.
    Diagnostics d = {};
    s32 a = diag_add_file(&d, str("a.rig"), str("x;\ny;\n"));
    s32 b = diag_add_file(&d, str("b.rig"), str("x;\ny;\nz;\n"));
    s32 quoted = diag_add_file(&d, str("q.rig"), str("x;\nshape .area;\n"));
    diag_error(&d, {b, 2, 1}, "x");
    CHECK_EQ(d.files[b].line_starts.count, 0);
    Arena arena = arena_make();
    CHECK_STR(diag_render(&arena, &d), "b.rig:2:1: error: x\n    y;\n    ^\n");
    CHECK_EQ(d.files[b].line_starts.count, 4);
    CHECK_EQ(d.files[quoted].line_starts.count, 0);
    Checker checker = {};
    checker.diag = &d;
    CHECK_STR(source_text(&checker, {quoted, 2, 1}, {quoted, 2, 8}, '.'), "shape");
    CHECK_EQ(d.files[quoted].line_starts.count, 3);
    CHECK_EQ(d.files[a].line_starts.count, 0);
    arena_free(&arena);
    diag_free(&d);
}

TEST(a_line_table_cut_short_still_finds_every_line) {
    // rig may run out of memory making a file's table (diag_line_starts),
    // while the checker quotes a line of it, and prints the errors as it
    // exits (diag_print_at_exit): the table holds only the first lines then,
    // and a line after them is looked for in the text.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("a.rig"), str("x;\ny;\nz;\n"));
    diag_error(&d, {file, 2, 1}, "in the table");
    diag_error(&d, {file, 3, 2}, "after it");
    diag_line_starts(&d, file);
    d.files[file].line_starts.count = 2;
    Arena arena = arena_make();
    CHECK_STR(diag_render(&arena, &d),
              "a.rig:2:1: error: in the table\n    y;\n    ^\n"
              "a.rig:3:2: error: after it\n    z;\n     ^\n");
    arena_free(&arena);
    diag_free(&d);
}

TEST(sorting_puts_errors_in_source_order) {
    // Each stage reports in its own order (the lexer the whole file first);
    // rig sorts before printing. Errors at the same place keep their order.
    Diagnostics d = {};
    s32 first = diag_add_file(&d, str("one.rig"), str("a\nb\n"));
    s32 second = diag_add_file(&d, str("two.rig"), str("c\n"));
    diag_error(&d, {second, 1, 1}, "other file");
    diag_error(&d, {first, 2, 3}, "line 2, col 3");
    diag_error(&d, {first, 1, 1}, "first, same place");
    diag_error(&d, {first, 2, 1}, "line 2, col 1");
    diag_error(&d, {first, 1, 1}, "second, same place");
    diag_sort(&d);
    Arena a = arena_make();
    String order = string_printf(&a, "");
    for (s64 i = 0; i < d.messages.count; i++) order = string_printf(&a, STR_FMT STR_FMT ";", STR_ARG(order), STR_ARG(d.messages[i].message));
    CHECK_STR(order, "first, same place;second, same place;line 2, col 1;line 2, col 3;other file;");
    arena_free(&a);
    diag_free(&d);
}

TEST(sorting_a_program_of_many_files) {
    // A program's errors come stage by stage: the syntax errors of every
    // file, then the checker's of every file. Sorted, each file's are
    // together, in source order, and of two at the same place the one
    // reported first stays first. 777 files: the runs merged aren't all of
    // a power of two.
    Diagnostics d = {};
    const s32 FILES = 777;
    for (s32 f = 0; f < FILES; f++) diag_add_file(&d, str("x.rig"), str("a\nb\n"));
    for (s32 f = 0; f < FILES; f++) diag_error(&d, {f, 2, 1}, "syntax");
    for (s32 f = FILES - 1; f >= 0; f--) {
        diag_error(&d, {f, 2, 1}, "type");
        diag_error(&d, {f, 1, 5}, "type");
    }
    diag_sort(&d);
    CHECK_EQ(d.messages.count, (s64)FILES * 3);
    for (s32 f = 0; f < FILES; f++) {
        Diagnostic *m = &d.messages[(s64)f * 3];
        CHECK(m[0].pos.file == f && m[0].pos.line == 1 && string_eq(m[0].message, str("type")));
        CHECK(m[1].pos.file == f && m[1].pos.line == 2 && string_eq(m[1].message, str("syntax")));
        CHECK(m[2].pos.file == f && m[2].pos.line == 2 && string_eq(m[2].message, str("type")));
    }
    diag_free(&d);
}

TEST(diagnostics_sort_in_load_order) {
    // A file a taken #if branch loads (spec 4.9) may be read after a file
    // that comes later in load order: the errors sort by each file's place
    // in load order (Source_File.order), not by its index.
    Diagnostics d = {};
    for (s32 f = 0; f < 3; f++) diag_add_file(&d, str("x.rig"), str("a\nb\nc\nd\ne\nf\ng\nh\ni\n"));
    CHECK(d.files[0].order == 0 && d.files[1].order == 1 && d.files[2].order == 2);
    d.files[1].order = 2;
    d.files[2].order = 1;
    diag_error(&d, {1, 1, 1}, "x");
    diag_error(&d, {2, 5, 1}, "x");
    diag_error(&d, {0, 9, 1}, "x");
    diag_error(&d, {2, 1, 1}, "x");
    diag_sort(&d);
    CHECK_EQ(d.messages.count, 4);
    if (d.messages.count == 4) {
        CHECK(d.messages[0].pos.file == 0 && d.messages[0].pos.line == 9);
        CHECK(d.messages[1].pos.file == 2 && d.messages[1].pos.line == 1);
        CHECK(d.messages[2].pos.file == 2 && d.messages[2].pos.line == 5);
        CHECK(d.messages[3].pos.file == 1 && d.messages[3].pos.line == 1);
    }
    diag_free(&d);
}

TEST(diag_render_prints_lines_after_the_caret) {
    // A failed #run's frames (issue #115) follow its message's source line
    // and caret, and stay with it when the messages are sorted.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("a.rig"), str("x := 1;\n"));
    diag_error(&d, {file, 1, 6}, "boom");
    diag_add_lines(&d, str("    in f (a.rig:1:1)\n"));
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d), "a.rig:1:6: error: boom\n    x := 1;\n         ^\n    in f (a.rig:1:1)\n");
    diag_error(&d, {file, 1, 1}, "first");
    diag_sort(&d);
    CHECK_STR(diag_render(&a, &d),
              "a.rig:1:1: error: first\n    x := 1;\n    ^\n"
              "a.rig:1:6: error: boom\n    x := 1;\n         ^\n    in f (a.rig:1:1)\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(context_follows_lines) {
    // An error recorded inside an instance of a generic procedure takes the
    // instance chain (Diagnostics.context, spec 7.11), printed after its
    // caret and after its lines, a failed #run's frames; one recorded once
    // the context is emptied has none.
    Diagnostics d = {};
    s32 file = diag_add_file(&d, str("a.rig"), str("x := 1;\ny := 2;\n"));
    d.context = str("    in 'f' with T = int, called at a.rig:2:5\n");
    diag_error(&d, {file, 1, 6}, "boom");
    diag_add_lines(&d, str("    in g (a.rig:1:1)\n"));
    d.context = {};
    diag_error(&d, {file, 2, 1}, "plain");
    Arena a = arena_make();
    CHECK_STR(diag_render(&a, &d),
              "a.rig:1:6: error: boom\n    x := 1;\n         ^\n"
              "    in g (a.rig:1:1)\n"
              "    in 'f' with T = int, called at a.rig:2:5\n"
              "a.rig:2:1: error: plain\n    y := 2;\n    ^\n");
    arena_free(&a);
    diag_free(&d);
}

TEST(a_token_ends_where_the_lexer_says) {
    // Each token ends where lex() would end it (diag_fill_ends gives a
    // message the end of the token at its position): a punctuation's
    // longest match, a string's closing quote, a float's exponent, a
    // directive's name with its '#'. At the line's end the end is one
    // column on.
    String text = str("x := foo.bar(\"a b\", 12.5e3) #run\n");
    CHECK_EQ(lex_token_end(text, {0, 1, 1}), 2);
    CHECK_EQ(lex_token_end(text, {0, 1, 3}), 5);
    CHECK_EQ(lex_token_end(text, {0, 1, 6}), 9);
    CHECK_EQ(lex_token_end(text, {0, 1, 14}), 19);
    CHECK_EQ(lex_token_end(text, {0, 1, 21}), 27);
    CHECK_EQ(lex_token_end(text, {0, 1, 29}), 33);
    CHECK_EQ(lex_token_end(text, {0, 1, 33}), 34);
    // Past the text, and past a line's end, the end is one column on too;
    // a '*' right after a '.' token is a token alone, as lex() reads it
    // (p.*=5 is . * = 5), but not after a '..' (q..*=r is .. *= r); on a
    // later line the column counts from that line.
    CHECK_EQ(lex_token_end(text, {0, 2, 1}), 2);
    CHECK_EQ(lex_token_end(text, {0, 1, 40}), 41);
    CHECK_EQ(lex_token_end(str("ab\ncdef\n"), {0, 1, 5}), 6);
    String deref = str("y := 1;\np.*=5;\nq..*=r;\n");
    CHECK_EQ(lex_token_end(deref, {0, 2, 3}), 4);
    CHECK_EQ(lex_token_end(deref, {0, 2, 4}), 5);
    CHECK_EQ(lex_token_end(deref, {0, 3, 4}), 6);
    // Spaces and line breaks between the '.' and the '*' don't change that,
    // as they don't for lex().
    String spaced = str("p. *=5;\np.\n*=5;\n");
    CHECK_EQ(lex_token_end(spaced, {0, 1, 4}), 5);
    CHECK_EQ(lex_token_end(spaced, {0, 3, 1}), 2);
    // A '.' that ends a line comment, or an unterminated string, on the line
    // before is no token: lex() reads the '*=' after it whole. But a '//'
    // inside a string starts no comment, nor a '"' inside a block comment a
    // string, so the '.' after them is a token.
    CHECK_EQ(lex_token_end(str("x := a // p.\n*= 2;\n"), {0, 2, 1}), 3);
    CHECK_EQ(lex_token_end(str("s := \"a.\n*= 2;\n"), {0, 2, 1}), 3);
    CHECK_EQ(lex_token_end(str("s := \"//\" + p.\n*= 2;\n"), {0, 2, 1}), 2);
    CHECK_EQ(lex_token_end(str("x := /* \" */ p.\n*= 2;\n"), {0, 2, 1}), 2);
    // A bad token ends where its TOKEN_ERROR does: an unterminated string
    // at its line's end, a float with no exponent digits after its 'e'. An
    // unknown escape's message, at its '\', spans the escape, the '\' and
    // the byte after it; a '\' outside a string is a bad token alone.
    CHECK_EQ(lex_token_end(str("s := \"abc\n"), {0, 1, 6}), 10);
    CHECK_EQ(lex_token_end(str("x := 1e;\n"), {0, 1, 6}), 8);
    CHECK_EQ(lex_token_end(str("s := \"a\\qb\";\n"), {0, 1, 8}), 10);
    CHECK_EQ(lex_token_end(str("s := \"a\\\x1b\";\n"), {0, 1, 8}), 10);
    CHECK_EQ(lex_token_end(str("x := \\q;\n"), {0, 1, 6}), 7);
    // A comment isn't a token: at one, the end is that of its opening '/*'
    // (the comment may run on to other lines), or a line comment's line.
    String comments = str("x := 1; // note\r\n/* never closed\n");
    CHECK_EQ(lex_token_end(comments, {0, 1, 9}), 16);
    CHECK_EQ(lex_token_end(comments, {0, 2, 1}), 3);
    // Line 1 counts from after a byte-order mark, as the lexer counts it,
    // and a "\r\n" ends its line as a '\n' does.
    String bom = str("\xEF\xBB\xBF"
                     "ab := 1;\r\nc");
    CHECK_EQ(lex_token_end(bom, {0, 1, 1}), 3);
    CHECK_EQ(lex_token_end(bom, {0, 1, 9}), 10);
    CHECK_EQ(lex_token_end(bom, {0, 2, 1}), 2);
}

TEST(a_message_keeps_or_gets_its_end) {
    // diag_error_range keeps the end it's given, which may be on a later
    // line; diag_fill_ends gives each message without one the end of the
    // token at its position, in its own file's text, and leaves a message
    // with no position, or with an end, as it is. The two files' second
    // lines start at different bytes, so b.rig's end shows whose line it is.
    // It looks the line up in the file's table, which is made for that.
    Diagnostics d = {};
    diag_add_file(&d, str("a.rig"), str("x := 1;\n"));
    s32 b = diag_add_file(&d, str("b.rig"), str("abcdef\nxyz := 1;\n"));
    diag_error_range(&d, {0, 1, 3}, {0, 2, 5}, "m %d", 7);
    diag_error(&d, {0, 1, 1}, "in a");
    diag_error(&d, {b, 2, 1}, "in b");
    diag_error(&d, {}, "nowhere");
    CHECK_EQ(d.messages[1].end.line, 0);
    CHECK_EQ(d.files[b].line_starts.count, 0);
    diag_fill_ends(&d);
    CHECK_EQ(d.files[b].line_starts.count, 3);
    CHECK_EQ(d.messages.count, 4);
    CHECK_STR(d.messages[0].message, "m 7");
    Position want[][2] = {
        {{0, 1, 3}, {0, 2, 5}},
        {{0, 1, 1}, {0, 1, 2}},
        {{b, 2, 1}, {b, 2, 4}},
        {{}, {}},
    };
    for (s64 i = 0; i < d.messages.count; i++) {
        Diagnostic *m = &d.messages[i];
        CHECK_EQ(m->pos.file, want[i][0].file);
        CHECK_EQ(m->pos.line, want[i][0].line);
        CHECK_EQ(m->pos.col, want[i][0].col);
        CHECK_EQ(m->end.file, want[i][1].file);
        CHECK_EQ(m->end.line, want[i][1].line);
        CHECK_EQ(m->end.col, want[i][1].col);
    }
    diag_free(&d);
}
