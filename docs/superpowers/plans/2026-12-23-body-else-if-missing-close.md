# A body's one-line `else #if` after a missing '}' (issue #372) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In a procedure's body, an `#if` branch missing its `}` before an `else #if` on one line gives one error, `expected '}', found 'else'`, and the rest of the body is read normally.

**Architecture:** Parser only (`src/parser.cpp`). `else_of_an_if` learns one more shape, an `else` followed by `#if`, taken only when a `}` is really missing. That is asked of the count #373 added for the top level, split out of `else_after_missing_close` as `too_few_closes`.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (the paragraph "A header with an error"), 4.9 (`#if`).

## Global Constraints

- `docs/rig-spec.md` is the spec; it changes in the same commit as the code.
- No new message: `expected '}', found 'else'` is what an `else {` there already gives.
- One mistake gives one message. Valid programs are untouched.
- Only an `else` followed by `#if` changes. An `else` followed by `{` or `if`, or whose line ends with `{`, stays as on main.
- #353 to #356 and #377 to #379 are not fixed here.
- `.err` files are LF-only (Rig on Windows writes CRLF to a redirected stderr: strip the `\r`).
- Commit as Nuno Silva, with no AI attribution trailers. The PR gets the `bug` label and milestone 7: Tools, and closes #372.

## Facts (main at e8ce508d)

1. **The cause.** `parse_statements` (`src/parser.cpp:3581`) ends an if's or an `#if`'s then block at an `else` when `else_of_an_if` (`:3525`) says it is an if's: a `{` or an `if` follows it, or its line ends with a `{`. With `else #if B { a := 2; }` on one line, none holds. The `else` is a failed statement, it is skipped with its block, the branch then takes the body's `}`, and the body runs on to the next declaration.
2. **Why it already works over several lines.** `else #if B {` ends its line with a `{`.
3. **Then blocks.** `parse_then_block` (`:1633`) serves an `if`'s and a body's `#if`'s then blocks alike. It counts them in `p->open_ifs` (`:119`), which is only ever compared with 0 (`:3581`). `p->blocks` is the level of the block being read, top-level `#if` branches included.
4. **The count.** `else_after_missing_close` (`:2204`, #373) keeps in `p->closes` how many braces open before each token the `}`s from there to the end of the file close. It says a `}` is missing when that is less than `p->branches`, and never beside a block comment never closed.

## Decisions

1. **The rule.** An `else` followed by `#if`, where a statement starts in an if's or an `#if`'s block, is that block's `}` forgotten when the `}`s after it in the file are too few to close that block and those around it.
2. **Why the count.** Without it (`|| is_directive(peek(p, 1), "if")` alone) the issue is fixed too, but `#if A { a := 1; else #if B { a := 2; } }`, every `}` there, goes from one message to two and ends the body early. The count costs one line, since #373 has the table.
3. **The count is of the innermost then block, not of the block the `else` is in** (`p->then_level`, not `p->blocks`). In `#if A { while x { g(); else #if B { h(); } }` only one `}` is missing, too few for the `else` to be the `#if`'s. Counting from the `while`'s block ended that block, then refused the `else` in the next one: two messages at one place. `then_level` takes the place of `open_ifs`; the review added `defers` (Review Focus, 5).
4. **Whose `else`.** The innermost then block's, as for any other `else` today. In a plain `if`'s block that leaves the stray `#` as a second, true mistake: `expected '}', found 'else'`, then `expected '{', found directive`, as already said when the line ends with `{`.
5. **Limits, all as on main:**
   - an `else #if` right after the `}` of an `if` or of an `#if` with no `else` yet belongs to that one (#378; Found, 1);
   - an `else` in an `else` branch, or in no if's block, is `expected an expression, found 'else'`;
   - a `}` too many later in the file hides the missing one, so the output is main's.

### Main and the fix (`rig check`; inside `main :: () { ... }`, with a declaration after it)

| Input | main | fix |
|---|---|---|
| the issue's | `2:34: expected an expression, found 'else'`, `5:1: expected '}', found identifier 'B'` | `2:34: expected '}', found 'else'` |
| the same, then ` else { ... }` | 2 | 1 |
| in an `else #if`'s branch: `#if A { } else #if B { a; else #if C { b; }` | 2 | 1 |
| condition over two lines: `else #if B \|\|` / `C { a := 2; }` | 3 | 1 |
| nested in an `#if`, an `if`, a `while`, a `defer`'s block or a switch's case | 2 | 1 |
| in a procedure in a top-level `#if`'s branch | 2 | 1 |
| both `}`s missing: `#if A { a; else #if B { b; else { c; }` | 2, the rest unread | 2, one at each `else`, the rest read |
| in a plain `if`: `if x { a; else #if B { b; }` | 2, the rest unread | 2: `expected '}', found 'else'`, `expected '{', found directive`, the rest read |
| every `}` there: `#if A { a; else #if B { b; } }` | 1: `expected an expression, found 'else'` | 1, unchanged |
| over several lines (`else #if B {`), `else {`, `else if` | 1, 1, 2 | unchanged |

### Checked on a scratch build of the prototype (debug, asserts on)

- **Suites.** `bin/unit-tests`: 2169 passed. `bin/run-tests`: 3802 passed, 5 skipped.
- **Valid programs.** `rig check` and the untrusted `rig lsp-check` index are the same for all 1007 tracked `.rig` files (1009 less `tests/lsp/session/cancel` and `hang`), but for `body_recovery_blocks.rig`, which this plan extends.
- **Fuzz.** 25226 inputs through `rig check` and the untrusted `rig lsp-check`, main against the prototype: the bodies' `else` lines of the tracked tests, examples and modules and the lines next to them, and 450 generated programs (one-line, indented and unindented, `if` and `#if` mixed and nested up to three deep, in `while`s, `for`s, `defer`s and switches, a fifth of them in a top-level `#if`'s branch). No crash, assert or internal compiler error on either.

  | Inputs | count | fewer messages | more | exactly one of its own, main | fix |
  |---|---|---|---|---|---|
  | files: the `}` before an `else #if` deleted | 23 | 7 | 0 | | |
  | files: the `}` before any other `else` deleted | 312 | 3 | 0 | | |
  | files: another token on an `else`'s line or next to it deleted | 7677 | 131 | 0 | | |
  | files: a token inserted there | 4756 | 72 | 14 | | |
  | generated: the `}` before an `else #if` deleted | 984 | 439 | 0 | 507 | 946 |
  | generated: the `}` before any other `else` deleted | 1041 | 0 | 0 | 1010 | 1010 |
  | generated: any other `}` deleted | 4061 | 181 | 0 | 2869 | 3050 |
  | generated: other edits on the `else` lines | 5922 | 49 | 28 | 3708 | 3708 |
  | generated: unedited | 450 | 0 | 0 | all unchanged | |

  - All 42 inputs with more messages (1 more in 34, 2 in 8) had `else #if true {` or `else #if true { x` typed in: a `{` really is unclosed, and the body, or the block, is now read on, so the typed text's own second mistake is said too (the `x` with no `;`, the `#` after a plain `if`'s block). None is a message at a place already reported.
  - The 38 `else #if` deletions that still give more than their one message, or one in the wrong place, are #378's (Found, 1): the branch ends with an `if`, an `#if` or a switch, which takes the `else`. The output is main's.
  - The files' counts include `body_recovery_blocks.rig` with Step 2's two procedures.

## Review Focus

1. **An `else #if` typed where every `}` is there.** One message, and the rest of the body read. Unit row, and `else_if_with_every_brace` in the error test.
2. **A procedure in a top-level `#if`'s branch.** The branch's braces count too, and its `else` still belongs to it. Unit check.
3. **A `while`'s or a `for`'s block between the `else` and its `#if`.** One message when both `}`s are missing; never two at one place. Two unit rows.
4. **A block comment never closed after it.** No `}` is said to be missing. Unit check.
5. **Under a `defer`, every `}` there.** `defer { #if A { g(); else #if B { h(); } } }`: one message, as on main. `p->blocks` counts the deferred statement as a block of its own, which has no `}`, so `then_level` leaves the defers out (`p->defers`). Unit rows.

---

### Task 1: An `else #if` ends a branch whose '}' is missing

**Files:**
- Modify: `src/parser.cpp`: `struct Parser` (`:113-119`, and the comments at `:153` and `:163`), `parse_then_block` (`:1631-1638`), `else_after_missing_close` (`:2193-2217`, and the comment at `:2185`), the comment of `ends_in_comment` (`:3486`), `else_of_an_if` (`:3520-3530`), `parse_statements` (`:3581`)
- Modify: `docs/rig-spec.md:5447` (9.2)
- Modify: `tests/errors/body_recovery_blocks.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, before `body_recovery_marks_the_procedure` (`:7264`)

**Interfaces:**
- Consumes: `is_directive`, `peek`, `ends_in_comment`, `p->closes`, `p->blocks`, `p->branches`
- Produces: `static bool too_few_closes(Parser *p, s32 open)`; `Parser.then_level` (`s32`) in place of `Parser.open_ifs`

- [ ] **Step 1: Write the failing unit test**

```cpp
TEST(body_recovery_ends_a_branch_at_an_else_if_directive) {
    // An `else #if` on the line of a body's #if whose '}' is missing before
    // it (issue #372) ends that branch as an `else {` does: "expected '}'"
    // there, once, and the statements after the chain are the body's. Only
    // with too few '}'s after it to close the blocks around it: with them
    // all there, the else is the mistake, its statement given up alone.
    Arena a = arena_make();
    struct Case {
        const char *body;
        const char *dump;
        const char *errors;
    };
    Case cases[] = {
        {"#if A { a := 1; else #if B { a := 2; }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1))) (#if (name B) (block (var a _ (int 2))))) (var b _ (int 3)))",
         "2:21: expected '}', found 'else'\n"},
        // In an else #if's branch, an else after it.
        {"#if A { } else #if B { a := 1; else #if C { } else { a := 2; }\n    b := 3;",
         "(block (#if (name A) (block) (#if (name B) (block (var a _ (int 1))) (#if (name C) (block) (block (var a _ "
         "(int 2)))))) (var b _ (int 3)))",
         "2:36: expected '}', found 'else'\n"},
        // Its condition on two lines.
        {"#if A { a := 1; else #if B ||\n        C { a := 2; }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1))) (#if (binary || (name B) (name C)) (block (var a _ (int 2))))) "
         "(var b _ (int 3)))",
         "2:21: expected '}', found 'else'\n"},
        // Nested: the innermost #if's, or the outer's once that has its else.
        {"#if A { #if B { g(); else #if C { h(); } }\n    b := 3;",
         "(block (#if (name A) (block (#if (name B) (block (call g)) (#if (name C) (block (call h)))))) (var b _ (int "
         "3)))",
         "2:26: expected '}', found 'else'\n"},
        {"#if A { #if B { } else { } else #if C { h(); }\n    b := 3;",
         "(block (#if (name A) (block (#if (name B) (block) (block))) (#if (name C) (block (call h)))) (var b _ (int "
         "3)))",
         "2:32: expected '}', found 'else'\n"},
        // In an if's block, whose else takes no #if: its '#' is a mistake too.
        {"if x { g(); else #if B { h(); }\n    b := 3;",
         "(block (if (name x) (block (call g)) (if (error) (block (call h)))) (var b _ (int 3)))",
         "2:17: expected '}', found 'else'\n2:22: expected '{', found directive\n"},
        // In a while's block in an #if's: both '}'s missing, or only one, too
        // few for the else to be the #if's.
        {"#if A { while x { g(); else #if B { h(); }\n    b := 3;",
         "(block (#if (name A) (block (while (name x) (block (call g)))) (#if (name B) (block (call h)))) (var b _ (int "
         "3)))",
         "2:28: expected '}', found 'else'\n"},
        {"#if A { while x { g(); else #if B { h(); } }\n    b := 3;",
         "(block (#if (name A) (block (while (name x) (block (call g) (error))) (var b _ (int 3)))))",
         "2:28: expected an expression, found 'else'\n5:1: expected '}', found end of file\n"},
        // Every '}' there, and in no if's block.
        {"#if A { a := 1; else #if B { a := 2; } }\n    b := 3;",
         "(block (#if (name A) (block (var a _ (int 1)) (error))) (var b _ (int 3)))",
         "2:21: expected an expression, found 'else'\n"},
        {"g(); else #if B { a := 2; }\n    b := 3;", "(block (call g) (error) (var b _ (int 3)))",
         "2:10: expected an expression, found 'else'\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        CHECK_STR(body_dump(&a, cases[i].body, &errors), cases[i].dump);
        CHECK_STR(errors, cases[i].errors);
    }
    // In a procedure in a top-level #if's branch, whose braces count too.
    String errors;
    CHECK_STR(parse_src(&a, "#if A {\nf :: () {\n    #if B { g(); else #if C { h(); }\n}\n} else {\n}\nN :: 1;\n", &errors),
              "(#if (name A) (block (proc f (params) (block (#if (name B) (block (call g)) (#if (name C) (block (call "
              "h))))))) (block))\n(const N (int 1))\n");
    CHECK_STR(errors, "3:18: expected '}', found 'else'\n");
    // A block comment never closed may hold the '}': none is said missing.
    lex_and_parse(&a, "f :: () {\n    #if B { g(); else #if C { h(); } /* }\n}\n", &errors);
    CHECK_STR(errors, "2:38: unterminated block comment\n2:18: expected an expression, found 'else'\n");
    arena_free(&a);
}
```

- [ ] **Step 2: Extend the error test**

Append to `tests/errors/body_recovery_blocks.rig` (its first line is 136, blank):

```rig

brace_lost_before_else_if_on_its_line :: () {
    #if OS == .WINDOWS { print("windows\n"); else #if OS == .LINUX { print("linux\n"); }
    l: int = "real";
}

else_if_with_every_brace :: () {
    #if OS == .WINDOWS { print("windows\n"); else #if OS == .LINUX { print("linux\n"); } }
    m: int = "real";
}
```

Append to `tests/errors/body_recovery_blocks.err`:

```text
tests/errors/body_recovery_blocks.rig:138:46: error: expected '}', found 'else'
        #if OS == .WINDOWS { print("windows\n"); else #if OS == .LINUX { print("linux\n"); }
                                                 ^
tests/errors/body_recovery_blocks.rig:139:14: error: a value of type 'string' doesn't convert to 'int' implicitly
        l: int = "real";
                 ^
tests/errors/body_recovery_blocks.rig:143:46: error: expected an expression, found 'else'
        #if OS == .WINDOWS { print("windows\n"); else #if OS == .LINUX { print("linux\n"); } }
                                                 ^
tests/errors/body_recovery_blocks.rig:144:14: error: a value of type 'string' doesn't convert to 'int' implicitly
        m: int = "real";
                 ^
```

- [ ] **Step 3: Build and run both to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe body_recovery` and `bin\run-tests.exe --only body_recovery_blocks`.
Expected: `FAIL body_recovery_ends_a_branch_at_an_else_if_directive`, its first row getting `2:21: expected an expression, found 'else'` and `5:1: expected '}', found end of file`; the error test gets `138:46: error: expected an expression, found 'else'`.

- [ ] **Step 4: Implement in `src/parser.cpp`**

1. Rename `open_ifs` to `then_level`: the level of the innermost then block of an if or an `#if` open around the next token (`p->blocks` inside it), 0 with none. `parse_then_block` sets it to `p->blocks + 1` around `parse_block` and puts the outer one back after (since the review, less `p->defers`, which `parse_defer` counts). `:3581` asks `p->then_level > 0`. Reword the comments at `:153` and `:2185`, which compare with `open_ifs`.
2. Split `too_few_closes(p, open)` out of `else_after_missing_close`: the table, and `return p->closes[p->next] < open && !ends_in_comment(p, last);`. `else_after_missing_close` keeps its two conditions and asks it with `p->branches`; its behaviour doesn't change. The comments that name it for the table or for a comment never closed name `too_few_closes` now: `p->closes`'s (`:163`) and `ends_in_comment`'s (`:3486`, which the prototype missed).
3. In `else_of_an_if`, after the `TOKEN_LBRACE` / `TOKEN_IF` line, and the shape in its comment:

```cpp
    if (is_directive(peek(p, 1), "if") && too_few_closes(p, p->then_level)) return true;
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe body_recovery`, `bin\unit-tests.exe if_missing_close`, `bin\run-tests.exe --only body_recovery`, `bin\run-tests.exe --only if_missing`.
Expected: all PASS.

- [ ] **Step 6: Update the spec, 9.2**

In the paragraph that begins "A header with an error", replace "An `else` where a statement starts in an `if`'s block, followed by a `{` or an `if`, or ending its line with a `{`, or a `case`" with:

> An `else` where a statement starts in an `if`'s block, followed by a `{` or an `if`, or ending its line with a `{`, or followed by an `#if` with too few `}`s after it in the file to close that block and those around it (`#if A { a := 1; else #if B { a := 2; }`), or a `case`

- [ ] **Step 7: Run every test**

Run: `bin\unit-tests.exe`, then `bin\run-tests.exe`.
Expected: 0 failed, no other `.err` changed. Then the same on Linux, in WSL's `~/rig-wt/372`: `./build.sh && bin/unit-tests && bin/run-tests`.

- [ ] **Step 8: Commit**

```bash
git add src/parser.cpp docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/body_recovery_blocks.rig tests/errors/body_recovery_blocks.err docs/superpowers/plans/2026-12-23-body-else-if-missing-close.md
git commit -m "A body's else #if after a missing } is one mistake (#372)"
```

## Related issues

#353 to #356 and #377 to #379 are neither fixed nor changed: their repros, and #354's, #355's and #377's shapes with an `else #if`, give the same messages on main and with the fix.

## Found (same on main, not fixed here)

1. **A branch missing its `}` whose last statement is an `if`** (#378) gives the `else #if` to that `if`, over several lines too, and ends the body early:

   ```rig
   main :: () {
       x := true;
       #if OS == .WINDOWS {
           if x {
               x = false;
           }
       else #if OS == .LINUX {
           x = true;
       }
       w: string = 1;
   }
   ```

   `7:10: expected '{', found directive`, then `10:5: expected '}', found identifier 'w'`. An `if` can't take an `else #if`, so it could be the `#if`'s. A switch there takes the `else` the same way: `a switch takes no else; its 'case;' runs when no case does`. The code is `parse_if`'s, not `else_of_an_if`'s.
2. **An `else` in a block inside a switch's case, the switch in an if's block** (#379), says two messages at one place, `expected '}', found 'else'` and `expected an expression, found 'else'`: `if x { if n == { case 1; while x { x = false; else { x = true; } } }`.
3. **An `else {` typed in a body's `#if` or `if` with every `}` there** (#379), `#if A { a := 1; else { a := 2; } }`, gives `expected '}', found 'else'` and then `expected identifier, found '}'` at the body's `}`. The count this plan uses for `else #if` would make it one.
4. **#377 in a body.** `#if A { a := "x; }` then `else #if B { a := "y"; }` gives `unterminated string literal` and then a second message, `expected '}'`, where the body ends early. #377 now has a body's case too.

