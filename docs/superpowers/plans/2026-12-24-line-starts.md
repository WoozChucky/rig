# Finding an error's line doesn't read the file again (issues #323 and #391) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig check`, `rig build` and `rig lsp-check` take time in proportion to a file's size plus its number of errors, not to the square of the errors. No output changes.

**Architecture:** Each `Source_File` gets a table of where its lines start, made the first time a line is asked for. Printing the errors, `diag_fill_ends` and the checker's `source_text` look lines up in it. The editor's index (`Names`) has the same table of its own today, which goes.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), unit tests (`tests/unit/test_diag.cpp`).

**Spec:** none changes.

## Global Constraints

- Every message, caret, range and index is byte for byte what main gives, for files with a byte-order mark, `\r\n`, no line break at the end, and no text at all.
- The table is made only for a file whose lines are asked for: a program without errors doesn't make one in `rig check`, unless `source_text` needs one.
- `diag_line_start(text, line)` stays, for a text that isn't a `Source_File`'s.

## Facts (main at d91af22d)

1. **#323 is #391.** #323's program repeats `x := 1;`, and each line after the first is an `already declared` error. The checker isn't slow on it: with only the printing changed, 40,000 lines take 0.1 s instead of 4 to 5 s. The same block with names that differ takes 0.04 s on main.
2. **The printing.** `diag_render` calls `source_line` for each message (`src/diag.cpp`), which calls `diag_line_start`, which looks for the line from the file's first byte.
3. **The editor.** `diag_fill_ends`, which `rig lsp-check` calls, does the same through `lex_token_end` (`src/lexer.cpp:510`). The index calls it too, in `load_string` and `names_declaration_at` (`src/names.cpp:530`, `984`). These three are its only callers outside the tests, so the one with two parameters is left to the tests.
4. **The checker's messages** that quote the source do the same twice, in `source_text` (`src/check_expr.cpp:4431`): a tagged union's member read outside a switch (`operand_text`), for one. No line of the table below has such a message. `print(u.a);`, `u` a tagged union and `print` unknown, 20,000 times: 10.8 s on main, 0.3 s with the prototype.
5. **The table exists already** for the editor's index: `line_starts_of` (`src/names.cpp:16`), kept in `Names.line_starts`.
6. **#412 is something else:** it prints one error, and this doesn't change its time.

`rig check` and `rig lsp-check`, release builds on Windows, seconds for 5,000 / 10,000 / 20,000 errors (check: 10,000 / 20,000 / 40,000):

| Each line of a body | check, main | check, prototype | lsp-check, main | lsp-check, prototype |
|---|---|---|---|---|
| `x := 1;` | 0.30 / 1.10 / 4.11 | 0.04 / 0.06 / 0.09 | 0.11 / 0.33 / 1.13 | 0.07 / 0.05 / 0.07 |
| `g(zz);` | 0.52 / 2.02 / 9.89 | 0.06 / 0.09 / 0.15 | 0.16 / 0.53 / 1.97 | 0.04 / 0.05 / 0.08 |
| `x = ;` | 0.33 / 0.95 / 3.95 | 0.04 / 0.07 / 0.10 | 0.08 / 0.25 / 0.97 | 0.04 / 0.06 / 0.08 |
| `x1 := 1;`, no error | 0.04 / 0.04 / 0.04 | 0.04 / 0.04 / 0.04 | 0.04 / 0.05 / 0.07 | 0.04 / 0.05 / 0.08 |

The full suites haven't been run with the prototype. With it and step 1's test, a debug build on Windows passes what step 4 runs.

## Decisions

1. **A table per file, not a place kept from the last message.** The messages are sorted when they're printed, so going on from the last one would do there, but `source_text` runs in the checker's order.
2. **One table.** `Names` uses the file's, and its own goes.
3. **No test measures time.** The suites' machines differ too much. The PR gives the times.

## Review Focus

1. The table and `diag_line_start` must agree on every line: line 1 after a byte-order mark, line 0 (as line 1), a line past the last (the text's end), an empty text.
2. The table is made from `text` once. Nothing may change a file's `text` after a line of it was asked for.
3. A file added to `Diagnostics.files` may move the array: no pointer to a table is kept across that.
4. `lex_token_end`'s start-of-line argument in `names.cpp` is worked out from the offset: right only where `offset_of` gave one (0 or more).
5. `diag_free` frees the tables, and every other place that ends a `Diagnostics` does it through `diag_free`.

---

### Task 1: Look an error's line up in a table

**Files:**
- Modify: `src/diag.h`, `src/diag.cpp`, `src/lexer.h`, `src/lexer.cpp` (`lex_token_end`), `src/check_expr.cpp` (`source_text`), `src/names.h`, `src/names.cpp`
- Test: `tests/unit/test_diag.cpp`

**Interfaces:**
- Produces, in `src/diag.h`: `Array<s64> Source_File.line_starts`; `const Array<s64> *diag_line_starts(Diagnostics *d, s32 file)`; `s64 diag_file_line_start(Diagnostics *d, s32 file, s32 line)`. In `src/lexer.h`: `s32 lex_token_end(String text, s64 line, Position at)`, the line known to start at byte `line`; the one with two parameters calls it.
- Removes: `Names.line_starts` and `line_starts_of`.

- [ ] **Step 1: Write the test** `a_files_lines_start_where_the_text_says`, after `bom_is_not_part_of_line_one`. For each of these texts, added with `diag_add_file` to one `Diagnostics`: `""`, `"a"`, `"a\n"`, `"\n\n"`, `"a\r\nbc\r\n\r\nd"`, a byte-order mark alone, and a byte-order mark before `"ab\nc\n"`. For each line from 0 to 6, `diag_file_line_start(&d, file, line)` is `diag_line_start(text, line)`. And `diag_line_starts(&d, file)->count` is 1, 1, 2, 3, 4, 1 and 3. The last text's literal is two, `("\xEF\xBB\xBF" "ab\nc\n")`, since `a` and `b` would go on the `\xBF`, and in parentheses, since clang warns of two literals side by side in an array.

- [ ] **Step 2: Build it and see it fail** to compile: `diag_file_line_start` isn't declared.

- [ ] **Step 3: Implement.** `diag_line_starts` makes the table when it's empty: `diag_line_start(text, 1)`, then the byte after each `'\n'`. `diag_file_line_start` gives the text's end for a line past the table's last, and line 1's start for a line below 1. `source_line` takes the byte the line starts at. `diag_render`, `diag_fill_ends`, `source_text` and `names.cpp` use the table. `diag_free` frees every file's, and its comment in `src/diag.h` says so. In `src/lexer.h`, "For a diagnostic's end (diag_fill_ends)" goes to the `lex_token_end` that `diag_fill_ends` now calls.

- [ ] **Step 4: Run** `bin/unit-tests diag`, `bin/unit-tests names`, `bin/unit-tests token` and `bin/run-tests --only lsp`. Expected: all pass.

- [ ] **Step 5: Compare with main.** `rig check` and the untrusted `rig lsp-check` give the same bytes as a main build for every tracked `.rig` file (less `tests/lsp/session/cancel` and `hang`), the ones in `tests/errors` above all.

- [ ] **Step 6: Time it** on the shapes of the table above and fact 4's, with 10,000, 20,000 and 40,000 lines: twice the lines take about twice the time.

- [ ] **Step 7: Run both suites** on Windows and Linux, then commit: "Look an error's line up in a table of the file's lines (#323, #391)".

## Limits

- Many errors on one very long line still cost the line's length each: each prints that line.
