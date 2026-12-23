# A header with its keyword deleted in a body (issue #354) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In a procedure's body, an `#if`, `if`, `while`, `for`, `push_context` or switch whose keyword was deleted (`OS == .WINDOWS { ... } else { ... }`) gives one error. The rest of the body is read, and the names its branches declare are not unknown after it.

**Architecture:** Parser only (`src/parser.cpp`), two small rules. First, a body's `#if` with an error is already given up whole: its branches and their `else`s are skipped, and no name after it is said to be unknown. `parse_statement` now marks an expression with a `{` where its `;` goes as such a header (`Parser.keyword_missing_at`), and `statement_end` and `recover_statement` treat the two alike. Second, `statement_end` no longer takes a `}` left of the broken statement for the enclosing block's when it is right of that block's own column. Task 2 gives the mistake a clearer message.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (the paragraph on a body's syntax errors and "A header with an error"), 6.3, 9.3.

## Global Constraints

- `docs/rig-spec.md` is the spec; it changes in the same commit as the code.
- One mistake gives one message. Valid programs are untouched, their `rig lsp-check` index included.
- `f()` with its `;` forgotten and a block on the next line stays two statements, the block read and checked.
- #378, #379, #381, #383, #384 and #389 are not fixed here.
- `.err` files are LF-only (Rig on Windows writes CRLF to a redirected stderr: strip the `\r`).
- Commit with the repository's configured identity, no AI attribution trailers. The PR gets the `bug` label and milestone 7: Tools, and closes #354.

## Facts (main at 2d3eb6c3)

1. **The program as the issue writes it gives one error on main,** `2:20: expected ';', found '{'`, and its body is read to the end. The issue's symptom needs one of these:
   - **The space after the keyword left.** Deleting `#if` alone from `    #if OS == .WINDOWS {` leaves the line one column further right than its `}`. Two errors, and the body ends early: `expected ';', found '{'`, then `expected identifier, found 'else'`, read at the top level. Any keyword does it. Of 2680 keywords deleted so in the tracked files, 577 give more than one error.
   - **`{` on the next line, then `} else {`.** Three errors, and the body ends early.
   - **The names.** Each use after the block of a name its branches declare is `unknown identifier 'x'`.
2. **The cause.** `parse_statement` (`src/parser.cpp:2810`) reads `OS == .WINDOWS` as an expression statement and fails at the `{`, where its `;` goes (`:2890`). `recover_statement` (`:3530`) asks `statement_end` (`:3327`) where to go on:
   - A `}` that begins a line left of the statement's first token closes the enclosing block, whatever the statement opened (`:3384`; `:3357` for an `#if`). With the space left, that is the header's own `}`, so it ends the body.
   - With the `{` beginning a line at the statement's column, the statement ends before it (`:3387`). The block is then the body's own, and the `else` after it is a new statement that fails. In `} else {` that statement begins right of its `}`, so the same rule ends the body.
   - With the `{` on the line and nothing moved, braces are counted and an `else` goes on with the statement. That works, but on one line the statement runs on to the next `;`: in `n > 1 { g(); } h();` the `h();` is skipped unchecked.
3. **What a broken `#if` has.** `branches` in `statement_end` (`:3332`) ends it with its branches and their `else`s, and `recover_statement` sets `Ast_Error.might_declare` (`:3606`), which the checker (`src/checker.cpp:3792`) and the walk over a generic's body (`src/check_generic.cpp:3317`) already read.
4. **The enclosing block's column is already known.** `parse_statements` (`:3739`) has `indent`, the column the line of the block's `{` begins at, 0 when that `{` doesn't end its line. It passes it to no one yet.
5. **Other forms.** `0..3 {` fails at the `..`, and `i: 0..3 {` at the type. A switch, `x == { case ...`, fails at the `==`, which ends an expression only right before a `{` (`:1058`); with its `{` on the next line it gives one more message for each `case`.
6. **Only a call can be a statement** (spec 6.3). An expression that isn't one, with a `{` after it, never lacks just a `;`.
7. **An `if` forgotten after an `else`** (`parse_if`'s `lost`, `:1944`) reads its block, as an arm of a chain known to be an `if`'s. Here the keyword isn't known, so that code can't be shared (Decision 2).

## Decisions

1. **The rule.** Where a statement starts, an expression with a `{` where its `;` goes is a header whose keyword was forgotten. The one exception is a call whose `{` begins the next line and whose block no `else` follows: its `;` was forgotten, and the block is the body's own. A switch's `== {` counts as the `{`. The error stays at the `{` (or the `==`).
2. **It is given up whole, as a broken `#if` is.** Its block is skipped with every `else` part after it. Reading the block as an `if`'s would check both systems' branches of an `#if`, refuse its `else #if`, and report a `while`'s `break` and a `for`'s `it`: new knock-ons for a keyword only guessed at. A mistake inside is said once the keyword is there. With the `{` on the line, main does that too. With it on the next line, main read the block as the body's own and reported its mistakes, which now wait.
3. **Whose `}` it is.** A `}` that begins a line left of the statement's first token closes the enclosing block, unless it is right of the column that block's own `}` goes in, or at or right of where the statement's line begins: then it is the statement's own. The block's goes where the line its statement or its procedure begins on does, whatever line of the header ends with the `{`, or in the `{`'s column when that begins a line. When that isn't known, any `}` left of the statement closes the block, as on main: when the `{` doesn't end its line, and after a `case` on that line (`case 1; if m {`), whose `}` people put under either. This is for every broken statement, not only a lost header: a `for`'s fails before its `{`, and a broken `#if` or literal after another statement on its line (`case 1; #if A B {`) ended the body the same way. (Two review rounds made this five columns, for blocks that begin after a statement on their line and `}`s that aren't under anything. None of the 1,010 tracked files has such a block over several lines, and the one comparison ends fewer fuzzed bodies early.)
4. **Names: `might_declare`.** The keyword may have been `#if`, unless what is left is a switch's `x ==`, a `for`'s range or `context`, so no name after the statement is unknown in that body, as after a broken `#if`. The cost: a real unknown name later in the same body waits until the first error is fixed. Listing the block's own names instead (`Ast_Error.declares`) keeps those messages, at the price of a loop over the blocks that still misses a nested `#if`'s.
5. **`else`.** One right after the block's `}` is the header's, with `else if`, `else #if` and `else`, its condition over several lines too (a broken `#if`'s as well, which on main ended there). It can't be a block of the body's own, since no `else` follows one. An `else` anywhere else is refused as on main.
6. **C's `do { g(); } while n > 1;` is one statement,** as on main: a `while` right after the lost header's `}` on its line, whose `;` comes on that line before any `{` but a literal's, goes on with it.
7. **A `case` ends it.** `statement_end`'s rule for a `case` in a switch's case moves before the one for branches. Otherwise `case 1; m { g(); } case 2;` on one line would lose the second case, as a broken `#if` there loses it on main.
8. **Limits:**
   - Two lost keywords on one line (`a { } b { }`) are one message, and one inside a skipped block is said once the outer one is fixed. As on main.
   - In a body whose lines aren't indented, or whose `{` doesn't end its line, a lost header with its space left still ends the body early. As on main.
   - So does one with its space left in a block that begins after a `case` on its line (`case 1; if m {`, then ` n > 1 {`). As on main, but with the `{` on the next line main gives one message.
   - A lost `for` with a named iterator, its `{` on the next line (`i: 0..n`, then `{`), reads as a declaration and a block of the body's own, whose `break` or `continue` is one more message. So does `x: k`, then `{`: two messages. As on main.
   - A stray `{` or a literal never closed after a `case` or another statement on its line (`case 1; g(2) { ;`) takes a `}` in that line's column, the switch's or the block's. One message more than on main: a lost header there looks the same.
   - So does a stray `{` or a literal never closed when the block's `}` is right of the line the block begins on, after another statement (`g(); if m {`, its `}` further right), or a `#modify {` on a line of its own.
   - A keyword and something else missing are two mistakes, a message each: an `else`'s `{` after a condition over several lines, `n >` with the `{` on the next line, `m ==` with its `{` gone too, a block's `}`.
   - An assignment or a declaration with a `{` for its `;` is not a header: `n = 1 {`. As on main.

### Main and the fix (`rig check`, inside a body)

Numbers are messages. "Ends" says the rest of the body was read at the top level.

| Input | main | fix |
|---|---|---|
| the issue's, as written | 1 | 1 |
| the same, and `x` used after it | 2, one more for each use | 1 |
| the issue's with the space left before `OS` | 2, ends | 1 |
| ` n > 1 {`, ` context {`, ` n == {`, ` 0..3 {`, ` i: 0..3 {`, the space left, over several lines | 2, ends | 1 |
| `{` on the next line, `} else {` | 3, ends | 1 |
| all braces on their own lines, with `else` | 2 | 1 |
| the same, with `else #if`, `else` and `x` used after it | 4 | 1 |
| `n ==`, then `{` and two cases on the next lines | 3 | 1 |
| `n > 1 { g(); } else if m { } else { }` | 1 | 1 |
| `do { g(); } while n > 1;`, on one line or several | 1 | 1 |
| `n > 1 { g(); } h();` | 1, `h();` unchecked | 1, `h();` checked |
| `m { }`, `context { }`, `ready() { }`, `!ok { }`, `(n > 1) { }`, `defer m { }`, `n == { case 1; }` | 1 | 1 |
| `ready()`, then `{ }` and `else { }` on the next lines | 2 | 1 |
| `g(); ok {`, its block over several lines | 2, ends | 1 |
| `case 1; ok {` or `case 1; #if A B {`, the same | 3, ends | 1 |
| `g(); v := V.{1 2,`, then `3` and `};` | 2, ends | 1 |
| `f()`, then `{ ... }` on the next line | 1, the block read | unchanged |
| the same with `y := 1;` in the block, and `y` used after it | 2 | unchanged: `y` is unknown |
| `0..3 { }`, `i: 0..3 { }`, `n = 1 { }`, `x := 1` then a block, `g(); else { }` | 1 | unchanged |

### Checked on a scratch build of the prototype, both tasks in (debug, asserts on, Windows)

The code has changed since: the final code's numbers are in the section after this one.

- **Suites.** `bin/unit-tests`: 2172 passed, 0 failed. `bin/run-tests`: 3812 passed, 0 failed, 5 skipped. Both with this plan's tests. Task 1 alone gives the same counts in both (run in the check before implementation, from this plan's text). Linux wasn't run.
- **Valid programs.** `rig check` and the untrusted `rig lsp-check` give the same output, byte for byte, for all 1008 tracked `.rig` files (1010 less `tests/lsp/session/cancel` and `hang`).
- **Fuzz.** Main against the prototype, each input through `rig check` and the untrusted `rig lsp-check`. No crash, assert or internal compiler error on either. "More than one" counts the messages beyond the file's own; for generated bodies, beyond one for each keyword deleted.

  | Inputs | count | fewer messages | more | more than one, main | fix |
  |---|---|---|---|---|---|
  | tracked files: a keyword and its space deleted | 2680 | 184 | 5 | 14 | 2 |
  | tracked files: a keyword deleted, its space left | 2680 | 750 | 47 | 577 | 2 |
  | generated bodies: one keyword and its space deleted | 3567 | 204 | 0 | 204 | 0 |
  | generated bodies: one keyword deleted, its space left | 3567 | 366 | 0 | 366 | 0 |
  | generated bodies: each keyword and its space deleted with chance 0.3 | 3000 | 245 | 34 | 137 | 0 |
  | the same, the space left | 3000 | 276 | 246 | 177 | 0 |
  | tracked files: a `;` deleted before a block on the next line | 2020 | 0 | 0 | 1 | 1 |
  | the same, the block on the statement's line | 1963 | 14 | 0 | 0 | 0 |
  | tracked files: one token deleted, inserted or swapped with the next | 13855 | 44 | 1 | 1252 | 1233 |

  - **The keywords** in tracked files are `if` 1790 (69 after an `else`), `for` 527, `while` 162, `#if` 141 (13 after an `else`), `push_context` 60. Generated bodies nest all five with `defer` and switches up to three deep, on one line or several, some `{`s and `else`s on their own lines.
  - **Bodies that end early,** in the four generated rows: main 100, 929, 110 and 869; the prototype none.
  - **The 53 tracked inputs with more messages** each have at most one beyond the file's own. Main ended the body early and never reached some of the file's own.
  - **The 280 generated inputs with more** have several keywords deleted, and at most one message for each. Main never reached the later ones.
  - **The 2 that still give more than one** have a second mistake: `i == 2 continue; }` and `m ==` then its cases, a `{` missing too.
  - **Fewer messages, but true ones,** in the first two rows: 4 and 6 of the 1527 deletions in tests and examples hide another message of the file (Decision 4, or a second mistake in the block skipped). In the modules it is 72 and 57 of 1153, mostly because a module's file checked alone has many unknown names. Checked in a program, it has none.
- **Time,** `rig check`, best of 3, 10,000 statements in one file:

  | File | main | fix |
  |---|---|---|
  | a lost `#if` with an `else`, over several lines | 4.77 s | 4.86 s |
  | the same, the space left | 0.06 s (2 messages, the body ended) | 4.33 s (10,000) |
  | the same, all on one line | 0.06 s | 0.06 s |
  | a lost header after `case N;` on its line | 0.05 s (4 messages, the body ended) | 3.09 s (10,000) |
  | `g(1)`, then a block on the next line | 2.07 s | 2.09 s |
  | the same, with an `else` | 6.49 s (20,000 messages) | 3.26 s (10,000) |
  | the same with no `else`, nested 900 deep, 9,900 statements | 1.19 s | 1.24 s |
  | a block after `g(1)` never closed, in each of 10,000 procedures | 6.72 s | 7.68 s |
  | the same, 900 deep in each of 11 procedures | 0.96 s | 1.50 s |
  | valid `if`s | 0.07 s | 0.07 s |

  The seconds are the messages'. Twice the messages take four times as long on main for any error (Found, 1): 10,000 broken `#if`s take 2.5 s and 20,000 take 9.8 s on both.

### Checked on the final code (f8bbf354 against the branch before main was merged in, debug, asserts on, Windows)

- **Fuzz.** Each input through `rig check` and the untrusted `rig lsp-check`. No crash, assert, hang or internal compiler error on either. A second statement that is a syntax error, at the body's end, tells whether the body was read to there. "Ends" counts bodies that end early.

  | Inputs | count | fewer messages | more | ends, main | fix | only the fix |
  |---|---|---|---|---|---|---|
  | tracked files: a keyword and its space deleted | 2656 | 179 | 28 | 32 | 3 | 0 |
  | the same, its space left | 2656 | 283 | 372 | 1012 | 4 | 0 |
  | the same, the header put after the statement before it | 1411 | 190 | 205 | 593 | 1 | 0 |
  | the same, the `{` put on a line of its own | 2646 | 805 | 3 | 155 | 0 | 0 |
  | tracked files: tokens deleted, inserted or swapped | 14928 | 17 | 38 | 714 | 640 | 0 |
  | tracked files: a literal broken over lines | 4000 | 36 | 34 | 1128 | 639 | 0 |
  | generated bodies: one keyword deleted | 8003 | 913 | 0 | 1731 | 8 | 0 |
  | generated bodies: several deleted | 5000 | 783 | 342 | 1710 | 10 | 1 |
  | generated bodies: tokens deleted, inserted or swapped | 15000 | 118 | 9 | 1193 | 909 | 3 |

  - **The 680 tracked inputs with more messages:** main ended the body early in 679, and the extra messages are the file's own, but in three: a stray `}` that unbalances the body, and two `OS == {`, which lack their `#if` and half their condition, read as a switch, so a name their block declares is unknown. The last is a `{` too many after a `case` (Limits).
  - **The 342 generated ones** have several keywords deleted. Main ended the body early in 320; in 326 there is at most one message for each keyword and none of another kind.
- **Time.** As in the table above, within what the messages cost. No search grows with the square of the file.

## Review Focus

1. **`f()` with its `;` forgotten, then a block.** The block is read, checked, and keeps its names to itself. Unit row, and `own_block` in the error test.
2. **A literal never closed still doesn't take the body's `}`.** `x := V.{1, 2` with its `}` forgotten, then the body's: that `}` is at `indent`, so it closes the body. Existing tests cover it.
3. **A stray `{` in a header.** `while { m {` over several lines: the `while`'s `{` doesn't end its line, so the block's column isn't known and the `}` is that block's, as on main. Unit row.
4. **The look past the block** (`after_block`) runs only for a call with a `{` on the next line, and stops at that block's `}`. A block never closed takes it to the end of the file; at most 1000 of those nest in a body.
5. **An `if`'s `else` after a lost header inside its block.** `if n { m { g(); } } else { h(); }`: the `else` is the `if`'s. Unit row.
6. **`!branches` in `statement_end`'s last rule** matters only at the `{` itself, when it begins a line. A broken `#if` never gets there: its header's search stops at the end of its line (#384).

---

### Task 1: A header with its keyword forgotten is given up whole

**Files:**
- Modify: `src/parser.cpp`: `struct Parser` (`:111`), `statement_end`'s declaration (`:1456`), `parse_statement` and its comment (`:2890`), `statement_end` and its comment (`:3327`), `recover_statement` and its comment (`:3530`), `recover_case_value` (`:3642`), `parse_statements` (`:3848`), `parse_into`'s initializer (`:6190`)
- Modify: comments in `src/ast.h:1263` and `src/parser.h:688`, on what `might_declare` is set for
- Modify: `docs/rig-spec.md:5443` and `:5447` (9.2)
- Create: `tests/errors/body_recovery_keyword.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, before `body_recovery_marks_the_procedure` (`:7690`); one expected dump changes at `:4031`

**Interfaces:**
- Consumes: `after_block`, `begins_line`, `Ast_Error.might_declare`, `statement_end`'s `branches`, `parse_statements`' `indent`
- Produces:
  - `Parser.keyword_missing_at` (`s64`): the `{` of the header, which its statement failed at; -1 before any
  - `static s64 statement_end(Parser *p, s64 start, s64 failed, bool in_case, s32 indent, bool missing)`
  - `static Ast *recover_statement(Parser *p, s64 start, bool in_case, s32 indent)`

- [ ] **Step 1: Write the failing unit test**

```cpp
TEST(body_recovery_gives_up_a_header_missing_its_keyword) {
    // An expression with a '{' where its ';' goes is a header with its
    // keyword forgotten (issue #354): one error, and it's given up with its
    // block and that one's elses, as a broken #if is, any of whose names it
    // might have declared. A block on the line after a call is the body's.
    Arena a = arena_make();
    struct {
        const char *body;
        const char *dump;
        const char *errors;
    } cases[] = {
        {"OS == .WINDOWS {\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:20: expected ';', found '{'\n"},
        // On one line, the statement after it kept.
        {"n > 1 { g(); } else #if A { } else if m { h(); } else { } y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:11: expected ';', found '{'\n"},
        {"g(1) { h(); } y = 3;", "(block (error (might_declare)) (assign = (name y) (int 3)))",
         "2:10: expected ';', found '{'\n"},
        // Its '{'s on lines of their own.
        {"n > 1\n    {\n        g();\n    }\n    y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "3:5: expected ';', found '{'\n"},
        {"m\n    {\n        g();\n    } else #if A\n    {\n    }\n    else\n    {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "3:5: expected ';', found '{'\n"},
        // After a call, a block of the body's own, but with an else.
        {"g(1)\n    {\n        x := 1;\n    }\n    y := 3;",
         "(block (error) (block (var x _ (int 1))) (var y _ (int 3)))", "3:5: expected ';', found '{'\n"},
        {"g(1)\n    {\n        x := 1;\n    } else {\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "3:5: expected ';', found '{'\n"},
        // And after an assignment or a declaration.
        {"n = 1\n    {\n        g();\n    }", "(block (error) (block (call g)))", "3:5: expected ';', found '{'\n"},
        {"x := 1\n    {\n        g();\n    }", "(block (var x _ (error)) (block (call g)))",
         "3:5: expected ';', found '{'\n"},
        // A switch.
        {"n == { case 1; g(); } y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "2:7: expected ';', found '=='\n"},
        {"n ==\n    {\n    case 1; g();\n    }\n    y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "2:7: expected ';', found '=='\n"},
        // The space after the keyword left, or a statement before it on its
        // line: its '}' is left of it, but right of the body's.
        {" m {\n        g();\n    } else {\n        g();\n    }\n    y := 3;",
         "(block (error (might_declare)) (var y _ (int 3)))", "2:8: expected ';', found '{'\n"},
        {"g(); m {\n        h();\n    }\n    y := 3;",
         "(block (call g) (error (might_declare)) (var y _ (int 3)))", "2:12: expected ';', found '{'\n"},
        {"if n == {\n    case 1; m {\n            g();\n        }\n    case 2; h();\n    }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "3:15: expected ';', found '{'\n"},
        // So with a for's, which fails before its '{', a broken #if and a
        // broken literal.
        {" 0..3 {\n        g();\n    }\n    y := 3;", "(block (error) (var y _ (int 3)))",
         "2:7: expected ';', found '..'\n"},
        {"g(); #if A B {\n        h();\n    } else {\n    }\n    y := 3;",
         "(block (call g) (error (might_declare)) (var y _ (int 3)))", "2:16: expected '{', found identifier 'B'\n"},
        {"g(); x := V.{1 2,\n        3\n    };\n    y := 3;",
         "(block (call g) (var x _ (error)) (var y _ (int 3)))", "2:20: expected '}', found integer literal\n"},
        // But after a '{' on its line, which may be a stray one, the '}' is
        // that one's.
        {"while { m {\n        g();\n    }\n    y := 3;",
         "(block (while (error) (block (error (might_declare)))) (var y _ (int 3)))",
         "2:11: expected an expression, found '{'\n2:15: expected ';', found '{'\n"},
        // A case on its line begins the next, after a broken #if too.
        {"if n == { case 1; m { g(); } case 2; h(); }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "2:25: expected ';', found '{'\n"},
        {"if n == { case 1; #if A B { g(); } case 2; h(); }",
         "(block (switch (name n) (case (int 1) (block (error (might_declare)))) (case (int 2) (block (call h)))))",
         "2:29: expected '{', found identifier 'B'\n"},
        // In an if's block, whose else is the if's.
        {"if n { m { g(); } } else { h(); }",
         "(block (if (name n) (block (error (might_declare))) (block (call h))))", "2:14: expected ';', found '{'\n"},
        {"defer m { g(); } else { h(); }\n    y := 3;", "(block (error (might_declare)) (var y _ (int 3)))",
         "2:13: expected ';', found '{'\n"},
        // A literal's '.' forgotten: it ends at its ';'.
        {"V {1, 2}; y := 3;", "(block (error (might_declare)) (var y _ (int 3)))", "2:7: expected ';', found '{'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}
```

In the test at `:4031`, `#if f(); g(); true { x := 1; }` now ends in such a header. Its dump becomes `"(block (error (might_declare)) (call g) (error (might_declare)))"`; its messages stay.

- [ ] **Step 2: Write the error test**

`tests/errors/body_recovery_keyword.rig`:

```rig
// An if, a while, a for, a push_context or an #if with its keyword
// forgotten (issue #354) is one mistake: the statement is given up with its
// block and its elses, and the rest of the body is checked. The names its
// branches declare, an #if's maybe, aren't said to be unknown after it.
#import "Basic";

Mode :: enum { A; B; }

ready :: () -> bool { return true; }

directive :: () {
    OS == .WINDOWS {
        x := 1;
    } else #if OS == .LINUX {
        x := 2;
    } else {
        x := 3;
    }
    print("{}\n", x);
    a: int = "checked";
}

headers :: (n: int, m: Mode) -> int {
    n > 1 { return 1; } else if n > 0 { return 2; } b: int = "checked";
    n < 9 {
        break;
    }
    m == {
        case .A; return 3;
        case .B; return 4;
    }
    context { print("x\n"); }
    if m == {
        case .A; ready() { return 5; } case .B; c: int = "checked";
    }
    d: int = "checked";
}

// The space after the keyword left, so its '}' is left of it; and a header
// after a case on its line, its '}' left of it too.
space_left :: (n: int) {
     OS == .WINDOWS {
        s := 1;
    } else {
        s := 2;
    }
     i: 0..n {
        print("{}\n", i);
    }
    if n == {
        case 1; n > 0 {
            print("{}\n", s);
        }
        case 2; h: int = "checked";
    }
    j: int = "checked";
}

// The '{' on the next line, as C# has it; but after a call with no else, a
// block of the body's own, whose names end with it.
next_line :: (n: int) {
    n > 1
    {
        y := 1;
    }
    else
    {
        y := 2;
    }
    print("{}\n", y);
    e: int = "checked";
}

own_block :: () {
    ready()
    {
        z := 1;
        f: int = "checked";
    }
    print("{}\n", z);
}

generic :: (v: $T) {
    T == int {
        w := v;
    }
    print("{}\n", w);
}

main :: () {
    directive();
    headers(1, .A);
    space_left(1);
    next_line(1);
    own_block();
    generic(1);
}
```

Its `.err` holds these messages, each with its path, source line and caret as in the other `.err` files:

```text
12:20: error: expected ';', found '{'
20:14: error: a value of type 'string' doesn't convert to 'int' implicitly
24:11: error: expected ';', found '{'
24:62: error: a value of type 'string' doesn't convert to 'int' implicitly
25:11: error: expected ';', found '{'
28:7: error: expected ';', found '=='
32:13: error: expected ';', found '{'
34:26: error: expected ';', found '{'
34:58: error: a value of type 'string' doesn't convert to 'int' implicitly
36:14: error: a value of type 'string' doesn't convert to 'int' implicitly
42:21: error: expected ';', found '{'
47:9: error: expected a type, found integer literal
51:23: error: expected ';', found '{'
54:26: error: a value of type 'string' doesn't convert to 'int' implicitly
56:14: error: a value of type 'string' doesn't convert to 'int' implicitly
63:5: error: expected ';', found '{'
71:14: error: a value of type 'string' doesn't convert to 'int' implicitly
76:5: error: expected ';', found '{'
78:18: error: a value of type 'string' doesn't convert to 'int' implicitly
80:19: error: unknown identifier 'z'
84:14: error: expected ';', found '{'
```

- [ ] **Step 3: Build and run both to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe missing_its_keyword` and `bin\run-tests.exe --only body_recovery_keyword`.
Expected: both FAIL. The unit test's first row dumps `(block (error) (var y _ (int 3)))`, with no `(might_declare)`. The error test also gets `19:19` (`unknown identifier 'x'`), `44:7` (`expected identifier, found 'else'`), `66:5` (`expected an expression, found 'else'`), `70:19` (`'y'`) and `87:19` (`'w'`), and lacks `24:62` and the four from 47 to 56.

- [ ] **Step 4: Implement**

1. `struct Parser`: after `brace_missing_at`, `s64 keyword_missing_at;`, with a comment. In `parse_into`, one more `-1` after the four that follow its third `nullptr` (`broken_type_of`, `broken_type_end`, `brace_missing_of`, `brace_missing_at`).
2. `parse_statement`, its last `expect`:

   ```cpp
   if (!expect(p, TOKEN_SEMICOLON)) {
       // An '==' ends an expression only before a '{' (parse_expression).
       if (peek(p)->kind == TOKEN_EQUAL_EQUAL) advance(p);
       if (peek(p)->kind == TOKEN_LBRACE && (e->kind != AST_CALL || !begins_line(p, p->next) ||
                                             p->tokens[after_block(p, p->next)].kind == TOKEN_ELSE)) {
           p->keyword_missing_at = p->next;
       }
       return nullptr;
   }
   return e;
   ```

3. `statement_end` takes `s32 indent` before `missing`. `recover_statement` takes it too and passes it on, given `parse_statements`' own; `recover_case_value` passes 0. In `statement_end`:
   - `branches` is also true when `p->keyword_missing_at == failed`.
   - After `line`:

     ```cpp
     // A '}' of the block around it, whatever it opened.
     bool outer_close = t->kind == TOKEN_RBRACE && left && t->pos.col < first->pos.col &&
                        (indent == 0 || t->pos.col <= indent);
     ```

     It replaces the condition of the `break` in the rule for branches (`:3357`) and the last one in the rule for a `}` (`:3384`).
   - The rule for a `case` or a `#through` in a case (`:3385`) moves up, to right before `else if (branches && i > failed)`.
   - The last rule (`:3387`) becomes `else if (line && !closer && t->kind != TOKEN_ELSE && !branches)`, so a `{` that begins a line doesn't end the statement before it.
4. `recover_statement`: `error->might_declare |= is_directive(first, "if") || p->keyword_missing_at == failed || ...`.
5. The comments: `parse_statement`'s says the rule and its exception; `statement_end`'s says when a `}` left of the statement is its own, and its paragraph on an `#if` given up at its branch's `{` covers such a header, and a `case` that ends either; `recover_statement`'s, `src/ast.h`'s and `src/parser.h`'s list it with what sets `might_declare`.

- [ ] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe`, `bin\run-tests.exe --only recovery`.
Expected: all PASS.

- [ ] **Step 6: Update the spec, 9.2**

In the paragraph on a body's syntax errors, after "(one that begins a line left of the statement's first token does, even with a `{` the statement opened left open", before "; but one inside parentheses", add `, ` and:

> unless it is right of the column the line of the block's `{` begins at, that `{` ending its line: it is then the `}` of a statement that doesn't begin its line, `case 1; #if A B {`, or of a header whose keyword was deleted and the space after it left

In the paragraph that begins "A header with an error", after "or is stray (`#if OS == .WINDOWS; {`).", add:

> A statement that is an expression with a `{` where its `;` goes, or a switch's `== {`, is a header whose keyword was forgotten (`OS == .WINDOWS { x := 1; } else { x := 2; }`, `n > 1 {`), and is given up whole as an `#if` with an error is, with its block and the `else`s after it, its `{` on its line or beginning the next. As the keyword may have been `#if`, no name in the rest of the body is reported as unknown. But a `{` that begins the line after a call is a block of the body's own, the call's `;` forgotten, unless an `else` follows that block.

- [ ] **Step 7: Run every test**

Run: `bin\unit-tests.exe`, then `bin\run-tests.exe`.
Expected: 0 failed, no other `.err` changed. Then the same on Linux, in a WSL worktree: `./build.sh && bin/unit-tests && bin/run-tests`.

- [ ] **Step 8: Commit**

```bash
git add src/parser.cpp src/parser.h src/ast.h docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/body_recovery_keyword.rig tests/errors/body_recovery_keyword.err docs/superpowers/plans/2026-12-23-body-header-missing-keyword.md
git commit -m "A header missing its keyword in a body is one mistake (#354)"
```

### Task 2: A message that says what is missing

**Files:**
- Modify: `src/parser.cpp`: `parse_statement` and its comment
- Modify: `src/parser.h:394`, the messages of a body's statements
- Modify: `docs/rig-spec.md`: 6.3 (`:2824`), 9.3 (`:5492`)
- Modify: `tests/unit/test_parser.cpp`, `tests/errors/body_recovery_keyword.err`

**Interfaces:**
- Consumes: Task 1's failing path in `parse_statement`
- Produces: the message `an expression takes a block only after a keyword, as in if x > 0 { ... }`, at the `{`, or at a switch's `==`

- [ ] **Step 1: Change the tests**

- In Task 1's unit test, the new message takes the place of every `expected ';', found '{'` and `expected ';', found '=='`, but in the rows whose body starts with `g(1)`, `n = 1` or `x := 1`. The `found '..'` of ` 0..3 {` stays.
- At `tests/unit/test_parser.cpp:4032`, `2:24` gets it too.
- In the `.err`, so do 12:20, 24:11, 25:11, 28:7, 32:13, 42:21, 51:23, 63:5 and 84:14. 34:26 and 76:5 come after a call and stay.

- [ ] **Step 2: Run them to verify they fail**

Run: `build.bat`, `bin\unit-tests.exe missing_its_keyword`, `bin\run-tests.exe --only body_recovery_keyword`.
Expected: both FAIL, the unit test's first row getting `2:20: expected ';', found '{'`.

- [ ] **Step 3: Implement**

In `parse_statement`, in place of `if (!expect(p, TOKEN_SEMICOLON)) {` and the comment under it:

```cpp
// An '==' ends an expression only before a '{' (parse_expression).
Token_Kind end = peek(p)->kind;
bool header = end == TOKEN_EQUAL_EQUAL || (end == TOKEN_LBRACE && e->kind != AST_CALL);
if (header) {
    diag_error(p->diag, peek(p)->pos, "an expression takes a block only after a keyword, as in if x > 0 { ... }");
}
if (header || !expect(p, TOKEN_SEMICOLON)) {
```

- [ ] **Step 4: Update the spec**

In 6.3, after "The call's results, if any, are discarded.", add:

> One followed by a `{` has lost its keyword, an `if`'s, a `while`'s or an `#if`'s, say: `n > 1 { f(); }` is `an expression takes a block only after a keyword, as in if x > 0 { ... }`, at the `{`, or at the `==` of a switch's `x == {`; after a call, whose `;` may be what is missing, it is `expected ';', found '{'`.

In 9.3, after the row of `'if' takes only a condition; declare 'x' before it`, add:

> | `an expression takes a block only after a keyword, as in if x > 0 { ... }` | 6.3 |

- [ ] **Step 5: Run every test**

Run: `build.bat`, `bin\unit-tests.exe`, `bin\run-tests.exe`, then the same on Linux.
Expected: 0 failed, no other `.err` changed.

- [ ] **Step 6: Commit**

```bash
git add src/parser.cpp src/parser.h docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/body_recovery_keyword.err
git commit -m "Say an expression takes a block only after a keyword (#354)"
```

## Related issues

Each issue's repro, inside a body:

- **#384** (a broken `#if`, its `{` on the next line, with an `else`): three messages to two, and the body no longer ends early. The message left is `expected an expression, found 'else'`. After this fix, `header_brace(p, 1, !top_level)` at `src/parser.cpp:2449` makes it one. Tried: one row of `body_recovery_reads_the_block_after_an_init_statement` then fails, the other unit tests and `run-tests --only recovery` pass. Left to #384.
- **#379** (a misplaced `else`), **#383** (C's `if` and `else` without braces), **#378** (an `#if` missing its `}`, an `if` last in it) and **#389** (a stray `]` in a broken header's block): the same messages on main and with the fix.
- An `else` after a block of the body's own, `}` and `else {` on one line, is a third shape of #379. It ended the body early (two messages) and is now the one message at the `else`.

## Found (on main, not fixed here)

1. **Printing errors takes time that grows with the square of their number.** `g(zz);` on each line of a body, `zz` unknown: 10,000 lines take 0.87 s and 20,000 take 3.40 s in a debug build. The cause wasn't looked for.
2. **A condition left unfinished before a `{` on the next line** is two messages when its keyword is lost too:

   ```rig
   g :: () { }
   f :: (n: int) {
       n >
       {
           g();
       } else {
           g();
       }
       g();
   }
   main :: () { f(1); }
   ```

   ```text
   4:5: error: expected an expression, found '{'
   6:7: error: expected an expression, found 'else'
   9:6: error: expected '::', found '('
   ```

   With the fix, the first two. Two mistakes, so low value.

## Settled

1. **The mistake gets its own message,** `an expression takes a block only after a keyword, as in if x > 0 { ... }`, except after a call: Task 2 is built. Adding the `;` the old message asks for only leads to `only a call can be a statement, for now`.
2. **"Found", 1** is filed as #391. **"Found", 2** stays: two mistakes, one message each is what is wanted, and the third is a rare knock-on.
