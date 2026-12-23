# A top-level #if's branch missing its '}' before an else (issue #365) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When the `}` before an `else` of a top-level `#if` is missing, say one error, `expected '}', found 'else'`, at the `else`, and read the `else` branch and the declarations after it as written.

**Architecture:** Parser only (`src/parser.cpp`). One new predicate, `else_after_missing_close`: the next token is an `else`, a then branch of a top-level `#if` is open, and the `}`s from there to the end of the file are too few to close the branches around it. It is asked in three places: where a declaration starts in a branch (`parse_top_level_block`), where the recovery stops (`closes_branch`), and after a nested `#if`'s branch, to give the `else` to the outer `#if` (`parse_if_directive`).

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (syntax errors and recovery), 4.9 (`#if`). The body's rule it follows is in 9.2: an `else` where a statement starts in an `if`'s block is that block's `}` forgotten.

## Global Constraints

- `docs/rig-spec.md` is the spec; it changes in the same commit as the code.
- No new message: `expected '}', found 'else'` is the body's.
- One mistake gives one message. Valid programs are untouched: the new code acts only when a `}` is missing.
- Only the top level changes. #353 to #356 are not fixed here.
- `.err` files are LF-only (Rig on Windows writes CRLF to a redirected stderr: strip the `\r`), and must be the same on Windows and Linux.
- Commit as Nuno Silva, with no AI attribution trailers. The PR gets the `bug` label and milestone 7: Tools, and closes #365.

## Facts (main at 37cd533f)

Planned at 055b5dd2. #369 (the Encoding module) came after it and changed nothing in `src/` or `tests/unit/`.

1. **The cause.** `parse_top_level_block` (`src/parser.cpp:5800`) reads declarations until a `}` or the end of the file (`:5813-5823`). An `else` is read as a declaration, which fails (`expected identifier, found 'else'`). `skip_to_next_declaration` (`:5323`) then passes `else { ... }` by its braces, the branch goes on to the end of the file, `expected '}'` is said there, and the whole `#if` is given up.
2. **The body's rule.** `parse_then_block` (`:1617`) counts open then blocks in `p->open_ifs`. `parse_statements` (`:3514-3519`) ends the block at an `else` when one is open and `else_of_an_if` (`:3458`) holds, with `expected '}'` unless a message was already said there (`reported_at`, `:3405`). `parse_block_rest` (`:2746`) sets `block->end` to the next token and takes only a `}`.
3. **The recovery in a branch.** `closes_branch` (`:5267`) stops the skipping at the branch's `}`, outside braces the failed declaration opened. `skip_to_next_declaration` asks it where the declaration failed (`:5340`) and at each token after (`:5358`).
4. **The chain.** `parse_if_directive` (`:2248`) reads each arm's branch at `:2296` and looks for an `else` at `:2298`. `column` is the one the chain's first `#if`'s line begins at; `line_column` (`:1915`) gives any token's. `p->branches` counts the branches open, then and else alike.
5. **`lost_a_file`.** Set in `p`, it keeps every unknown name silent (`Ast_File.lost_a_file`, `src/ast.h:1353`). On main the given-up `#if` sets it (`:5722`).

## Decisions

1. **The rule.** An `else` in a then branch, or in any branch inside one, is that branch's `}` forgotten when the `}`s from it to the end of the file can't close every branch around it. "Then branch" is an `#if`'s or an `else #if`'s.
   - The count replaces the body's `else_of_an_if` test. An `else` typed in a program whose braces balance keeps main's one message. Without the count, a stray declaration between a nested `}` and its `else` gave up to 8 messages more than main.
   - No column is needed for a branch that isn't nested: indented, unindented and one-line branches work alike.
   - A block comment never closed may hold the `}`s after it, so none is said to be missing beside `unterminated block comment`. The `else` is then a nested `#if`'s with no `else` yet, or gets main's message, `expected identifier, found 'else'`.
2. **Which `#if`.** The `else` goes to the innermost `#if` with a then branch open, as in a body: an `#if` that has had its `else` can't take another. Each branch on the way ends at the `else`, with one message.
   - When too few `}`s are missing for the `else` to reach that `#if` (`else {` in a nested `#if`'s `else` branch, only that branch's `}` forgotten), only as many branches end there, and the `else` is passed over with its block, its message said.
   - An `#if` given up for a second mistake after such an `else` (` else if B {`) doesn't wait for the `}` said to be missing (`Parser.unclosed`): the recovery stops where it would with that `}` there.
   - One case needs columns: a nested `#if` just closed that has no `else` yet. If the `else`'s line begins left of that `#if`'s line and a `}` is missing, the `else` is the outer's. It costs one condition and halves the inputs that still lose the file (see Fuzz).
   - With every `}` there, columns mean nothing, so an oddly indented valid program is unchanged.
3. **A declaration that fails at the `else`** (`A :: 1` with no `;`) has said the one message there. The branch ends silently. One that failed before it (`A :: 1 2;`) is a mistake of its own, so both are said.
   - The recovery stops only at an `else` that begins a line. One in the middle of a line was typed in the declaration (`X :: else { 2;`), and stopping there added messages in 78 more fuzz inputs.
4. **A struct's, enum's or procedure's `}` missing** (`f :: () {`, its lines, `} else {`): the branch's `}` closed it, so the branch's is the one missing. One message, at the `else`.
5. **The `#if` is kept, and `lost_a_file` is set.** Both branches are read, and the declarations after the `#if` are the top level's. The declarations before the `else` may have been another branch's (unindented nesting), so no name is said to be unknown until the `}` is there. Main hides them too.
6. **Left as on main:**
   - an `else` in an `else` branch with no then branch around it, one with no `#if` around it, and one after `#if` among a struct's or an enum's members;
   - an `else` whose own `{` is missing too: the braces balance, so the messages are main's;
   - a struct's or a procedure's `}` missing together with the branch's (`f :: () {`, lines, ` else {`): two mistakes, main's two messages.

### Main and the fix (`rig check`)

| Input | main | fix |
|---|---|---|
| the issue's | `3:2: expected identifier, found 'else'`, `8:1: expected '}', found end of file` | `3:2: expected '}', found 'else'` |
| ` else #if B {`, also with its condition over two lines | 2 | 1 |
| the second `else` of a chain | 2 | 1 |
| ` else if B {`, the `#` missing too: two mistakes | 2 | 2: `expected '}', found 'else'`, then `an #if's else is a block or another #if...` at the `if` |
| one line: `#if A { X :: 1; else { X :: 2; }` | 2 | 1 |
| unindented | 2 | 1 |
| nested, the inner's `}` or the outer's | 2 | 1 |
| nested, the outer's, the inner `#if` with no `else` | 1, at the end of the file | 1, at the `else` |
| `A :: 1`, then ` else {` | `expected ';', found 'else'` and the end of the file | `expected ';', found 'else'` |
| a struct's, enum's or procedure's `}` missing before `} else {` | 2 | 1 |
| an `else` in an `else` branch, `}` missing | 2 | 2, unchanged |
| a stray `else { ... }` with no `#if` | 1 | 1, unchanged |
| a valid program with a nested `else` in column 1 | 0 | 0 |

### Checked on a scratch build of the prototype (debug, asserts on)

- **Suites.** `bin/unit-tests`: 2166 passed. `bin/run-tests`: 3796 passed, 5 skipped. Main: 2165 and 3791, 5 skipped. Those are 055b5dd2's: #369 adds tests to `bin/run-tests`, so its count is higher now; the fix adds 1 unit test and 5 to `bin/run-tests`. An earlier prototype's run failed `tests/debug/constants` once (cdb's output was cut short); it passed alone 3 times, and in the final run.
- **Valid programs.** `rig check` and the untrusted `rig lsp-check` index are identical for 994 of the 996 tracked `.rig` files (`tests/lsp/session/cancel` and `hang` skipped). With #369 there are 1000, so 998 to compare.
- **Fuzz.** 18347 inputs per run, two runs with different random insertions, `rig check` and untrusted `rig lsp-check`, main against the prototype. No crash, assert or internal compiler error on either. Messages that a mutant adds to those of its original:

  | Inputs | count | fewer | more | exactly one, main | exactly one, fix |
  |---|---|---|---|---|---|
  | files: the `}` before an `#if` chain's `else` deleted | 171 | 49 | 0 | 109 | 158 |
  | files: any other token on an `else`'s line or next to it deleted | 3976 | 55 | 0 | 3159 | 3214 |
  | files: a token inserted there | 2 x 6207 | 43, 33 | 0 | 3943, 4017 | 3962, 4028 |
  | files: the `}` before a body `if`'s `else` deleted | 118 | 0 | 0 | 99 | 99 |
  | generated: the `}` before an `else` deleted | 1369 | 1073 | 0 | 296 | 1369 |
  | generated: any other `}` deleted | 2099 | 443 | 0 | 1572 | 1991 |
  | generated: other edits on the `else` lines | 2 x 4068 | 121, 113 | 16, 11 | 2251, 2326 | 2307, 2391 |

  - Generated programs: 339 valid ones, all unchanged. Flat and nested `#if`s of 2 or 3 arms, indented and not, `} else {` on one line or two, holding constants, procedures, structs, enums and globals.
  - The 27 inputs with more messages are all unindented branches with `else {`, `else #if true {` or `{` typed in them, a `{` too many: the count then blames an `else` (1 to 5 messages more).
  - With the `}` before an `else` deleted, main loses the rest of the file (`found end of file`) in 1025 of the 1369 generated programs, the fix in 36. Those are unindented nested `#if`s with no `else` of their own (Review Focus 1). Without the column condition of Decision 2 it was 72.
- **Each rule is needed.** Taking out any one of these makes Step 1's test fail: the count, the then branch counter, the column condition, the stop in the recovery, its line start, `lost_a_file`, the "already said there" check.
- **Cost.** The count reads to the end of the file, only at an `else` where a declaration starts, where the recovery stands, or left of a nested `#if`. A valid file with 4000 such oddly indented `else`s takes 0.6 s to check (main 0.07 s) in a debug build.

## Review Focus

1. **Unindented nesting.** `#if A {`, `#if B {`, `X :: 1;`, `}`, `else {` all in column 1, the outer's `}` missing: nothing tells whose `else` it is. It is the inner's, and the error is at the end of the file, as on main. No test pins it as right; the unit rows pin the indented forms.
2. **An odd layout that is valid.** A nested `#if` indented, its `else` in column 1, every `}` there: no error, the `else` the inner's. Unit row with `"\nelse {\n    X :: 2;\n}\n}\n"`.
3. **An `else` typed by mistake, braces balanced.** One message and the rest read, as on main. Unit row `5:5: expected identifier, found 'else'`.
4. **A `}` missing later in the file as well.** The count sees a `}` missing at an earlier stray `else` too, and may blame that `else`. Two mistakes, so extra messages are accepted.
5. **Same message on both systems.** The `.err` must not depend on which branch is taken: every name used after an `#if` in the test has the same type in both.

---

### Task 1: An else ends a branch whose '}' is missing

**Files:**
- Modify: `src/parser.cpp`: `struct Parser` (`:149`) and its initializer (`:5876-5877`), before `parse_if_directive`'s comment (`:2167`), `:2296-2298`, `closes_branch` (`:5262-5269`), `parse_top_level_block` and its comment (`:5788-5828`)
- Modify: `src/parser.h:555`, and the comments that say when `lost_a_file` is set: `src/ast.h:1359-1362`, `src/parser.cpp:60-61`
- Modify: `docs/rig-spec.md:5471` (9.2)
- Create: `tests/errors/if_missing_close_before_else.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, after `if_missing_brace_is_one_mistake` (ends at `:4415`)

**Interfaces:**
- Consumes: `line_column(Parser *, s64) -> s32`, `begins_line`, `reported_at`, `error_expected`, `p->branches`
- Produces: `Parser.open_then_branches` (`s32`), `static Ast_Block *parse_then_branch(Parser *p, s32 column)`, `static bool else_after_missing_close(Parser *p)`

- [ ] **Step 1: Write the failing unit test**

```cpp
TEST(if_missing_close_before_an_else_is_one_mistake) {
    // An else where a declaration starts, in a top-level #if's then branch,
    // with too few '}'s after it to close the branches around it, is that
    // branch's '}' forgotten (issue #365): "expected '}'" there, once, and
    // the branch ends there, as does each branch it's in up to that one,
    // whose #if takes the else. The #if is kept, and no name is said to be
    // unknown (Ast_File.lost_a_file).
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"#if A {\n    X :: 1;\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // On one line, and unindented.
        {"#if A { X :: 1; else { X :: 2; }\nN :: 3;\n",
         "1:17: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (block (const X (int 2))))\n(const N (int 3))\n", true},
        {"#if A {\nX :: 1;\nelse {\nX :: 2;\n}\nN :: 3;\n",
         "3:1: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // An else #if, its '{' on its line or on a later one.
        {"#if A {\n    X :: 1;\n else #if B {\n    X :: 2;\n} else {\n    X :: 3;\n}\n",
         "3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (#if (name B) (block (const X (int 2))) (block (const X "
         "(int 3)))))\n", true},
        {"#if A {\n    X :: 1;\n else #if B ||\n    C {\n    X :: 2;\n}\n",
         "3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (const X (int 1))) (#if (binary || (name B) (name C)) (block (const X "
         "(int 2)))))\n", true},
        // In an else #if's branch.
        {"#if A {\n} else #if B {\n    X :: 2;\n else {\n    X :: 3;\n}\n",
         "4:2: expected '}', found 'else'\n",
         "(#if (name A) (block) (#if (name B) (block (const X (int 2))) (block (const X (int 3)))))\n", true},
        // Nested: the innermost #if's, or the outer's when the inner has its
        // else, or when the else's line is left of the inner's.
        {"#if A {\n    #if B {\n        X :: 1;\n     else {\n        X :: 2;\n    }\n    Y :: 1;\n}\n",
         "4:6: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2)))) (const Y "
         "(int 1))))\n", true},
        {"#if A {\n    #if B {\n    } else {\n        X :: 2;\n    }\n else {\n    X :: 3;\n}\n",
         "6:2: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block) (block (const X (int 2))))) (block (const X (int 3))))\n", true},
        {"#if A {\n    #if B {\n        X :: 1;\n    }\n else {\n    X :: 3;\n}\n",
         "5:2: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))))) (block (const X (int 3))))\n", true},
        // The inner's own '}' missing, the '}' before the else the outer's.
        {"#if A {\n    #if B {\n        X :: 1;\n} else {\n    X :: 3;\n}\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))))) (block (const X (int 3))))\n", true},
        // Three deep, the middle's.
        {"#if A {\n    #if B {\n        #if C {\n        }\n     else {\n        X :: 1;\n    }\n    Y :: 1;\n}\n",
         "5:6: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block (#if (name C) (block))) (block (const X (int 1)))) "
         "(const Y (int 1))))\n", true},
        // An else branch in a then branch ends at it too.
        {"#if A {\n    #if B {\n    } else {\n        X :: 2;\n} else {\n    X :: 3;\n}\n",
         "5:3: expected '}', found 'else'\n",
         "(#if (name A) (block (#if (name B) (block) (block (const X (int 2))))) (block (const X (int 3))))\n", true},
        // With every '}' there, columns mean nothing: the innermost #if's.
        {"#if A {\n    #if B {\n        X :: 1;\n    }\nelse {\n    X :: 2;\n}\n}\n",
         "",
         "(#if (name A) (block (#if (name B) (block (const X (int 1))) (block (const X (int 2))))))\n", false},
        // After a declaration that fails at the else, its message alone.
        {"#if A {\n    X :: 1\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "3:2: expected ';', found 'else'\n",
         "(#if (name A) (block (broken X)) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // After one that failed before it, a mistake of its own, too.
        {"#if A {\n    X :: 1 2;\n else {\n    X :: 2;\n}\nN :: 3;\n",
         "2:12: expected ';', found integer literal\n3:2: expected '}', found 'else'\n",
         "(#if (name A) (block (broken X)) (block (const X (int 2))))\n(const N (int 3))\n", true},
        // Not at one in the middle of a line, typed in the declaration.
        {"#if A {\n    X :: else { 2;\n}\nN :: 3;\n",
         "2:10: expected an expression, found 'else'\n5:1: expected '}', found end of file\n",
         "(broken)\n", true},
        // A struct's or a procedure's '}' missing: the branch's
        // closed it.
        {"#if A {\n    S :: struct {\n        x: int;\n} else {\n}\nN :: 3;\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (struct S (x int))) (block))\n(const N (int 3))\n", true},
        {"#if A {\n    f :: () {\n        g();\n} else {\n}\nN :: 3;\n",
         "4:3: expected '}', found 'else'\n",
         "(#if (name A) (block (proc f (params) (block (call g)))) (block))\n(const N (int 3))\n", true},
        // The recovery passes over an if's else in a procedure whose '{' is
        // missing: it isn't the branch's.
        {"#if A {\n    f :: ()\n        if x {\n        } else {\n        }\n    }\n}\nN :: 3;\n",
         "3:9: expected '{', found 'if'\n",
         "(broken)\n(const N (int 3))\n", true},
        // With as many '}'s as '{'s, the else is the mistake, passed over with
        // its block as before: one after a declaration, in an else branch
        // or in no #if.
        {"#if A {\n    #if B {\n    }\n    X :: 1;\n    else {\n        X :: 2;\n    }\n    Y :: 1;\n}\n",
         "5:5: expected identifier, found 'else'\n",
         "(#if (name A) (block (#if (name B) (block)) (const X (int 1)) (broken) (const Y (int 1))))\n", false},
        {"#if A {\n    else\n    X :: 1;\n}\n",
         "2:5: expected identifier, found 'else'\n",
         "(#if (name A) (block (broken) (const X (int 1))))\n", false},
        {"X :: 1;\nelse {\n    Y :: 2;\n}\nN :: 3;\n",
         "2:1: expected identifier, found 'else'\n",
         "(const X (int 1))\n(broken)\n(const N (int 3))\n", false},
        // An else branch with no then branch around it gives none up.
        {"#if A {\n} else {\n    X :: 1;\n else {\n    X :: 2;\n}\n",
         "4:2: expected identifier, found 'else'\n7:1: expected '}', found end of file\n",
         "(broken)\n", true},
        {"#if A {\n} else {\n    #if B {\n        X :: 1;\n} else {\n    X :: 2;\n}\nN :: 3;\n",
         "9:1: expected '}', found end of file\n",
         "(broken)\n", true},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    // The branch ends at the else, and its range with its last declaration.
    Token_List *list = src("#if A {\n    X :: 1;\n else {\n}\n");
    Ast_File *file = parse(list->tokens, &a, &list->diag);
    CHECK_EQ(file->ifs.count, 1);
    if (file->ifs.count == 1) {
        Ast_Block *branch = file->ifs[0]->then_block;
        CHECK_EQ(branch->end.line, 3);
        CHECK_EQ(branch->end.col, 2);
        CHECK_EQ(branch->span_end.line, 2);
        CHECK_EQ(branch->span_end.col, 12);
    }
    token_list_free(list);
    arena_free(&a);
}
```

- [ ] **Step 2: Write the failing error test**

`tests/errors/if_missing_close_before_else.rig`:

```rig
// A top-level #if's branch whose '}' is missing before an else (issue #365)
// is one mistake, said once, at the else: only that '}' can be missing, as
// in an if's block. The branch ends there, the #if takes the else, and what
// follows is read as written: each `wrong` below is reported.
#if OS == .WINDOWS {
    A :: 1;
 else {
    A :: 2;
}
wrong_a: string = A;

#if OS == .WINDOWS {
    B :: 1;
 else #if OS == .LINUX ||
    OS != .WINDOWS {
    B :: 2;
} else {
    B :: 3;
}
wrong_b: string = B;

#if OS == .WINDOWS {
    #if true {
        C :: 1;
     else {
        C :: 2;
    }
    D :: 1;
} else {
    C :: 3;
    D :: 2;
}
wrong_c: string = C + D;

// The '}' missing is the outer #if's, whose else is left of the inner one.
#if OS == .WINDOWS {
    #if true {
        E :: 1;
    }
 else {
    E :: 2;
}
wrong_e: string = E;

// A declaration that fails at the else says the one message there, and a
// procedure's or a struct's '}' missing leaves the branch without its own.
#if OS == .WINDOWS {
    F :: 1
 else {
    F :: 2;
}
wrong_f: string = 1;

#if OS == .WINDOWS {
    g :: () -> int {
        return 1;
} else {
    g :: () -> int {
        return 2;
    }
}

main :: () {
    wrong_g: string = g();
}
```

`tests/errors/if_missing_close_before_else.err`:

```text
tests/errors/if_missing_close_before_else.rig:7:2: error: expected '}', found 'else'
     else {
     ^
tests/errors/if_missing_close_before_else.rig:10:19: error: a value of type 'int' doesn't convert to 'string' implicitly
    wrong_a: string = A;
                      ^
tests/errors/if_missing_close_before_else.rig:14:2: error: expected '}', found 'else'
     else #if OS == .LINUX ||
     ^
tests/errors/if_missing_close_before_else.rig:20:19: error: a value of type 'int' doesn't convert to 'string' implicitly
    wrong_b: string = B;
                      ^
tests/errors/if_missing_close_before_else.rig:25:6: error: expected '}', found 'else'
         else {
         ^
tests/errors/if_missing_close_before_else.rig:33:19: error: a value of type 'int' doesn't convert to 'string' implicitly
    wrong_c: string = C + D;
                      ^
tests/errors/if_missing_close_before_else.rig:40:2: error: expected '}', found 'else'
     else {
     ^
tests/errors/if_missing_close_before_else.rig:43:19: error: a value of type 'int' doesn't convert to 'string' implicitly
    wrong_e: string = E;
                      ^
tests/errors/if_missing_close_before_else.rig:49:2: error: expected ';', found 'else'
     else {
     ^
tests/errors/if_missing_close_before_else.rig:52:19: error: a value of type 'int' doesn't convert to 'string' implicitly
    wrong_f: string = 1;
                      ^
tests/errors/if_missing_close_before_else.rig:57:3: error: expected '}', found 'else'
    } else {
      ^
tests/errors/if_missing_close_before_else.rig:64:23: error: a value of type 'int' doesn't convert to 'string' implicitly
        wrong_g: string = g();
                          ^
```

- [ ] **Step 3: Build and run both to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe if_missing_close` and `bin\run-tests.exe --only if_missing_close`.
Expected: both FAIL. The first row gets `3:2: expected identifier, found 'else'` and `7:1: expected '}', found end of file`. Main prints 6 messages for the error test, the last at the end of the file, and none of its type errors.

- [ ] **Step 4: Implement in `src/parser.cpp`**

1. `struct Parser`: `s32 open_then_branches;` last, and `0` appended to `parse_into`'s initializer. Comment: the then branches of top-level `#if`s open around the next token, as `open_ifs` counts a body's.
2. Before `parse_if_directive`'s comment: `parse_then_branch`, which is `parse_top_level_block(p, column)` with `open_then_branches` one higher (as `parse_then_block`), and

```cpp
// Whether an else at the next token, in a top-level #if's then branch or in
// anything in one, comes after a '}' forgotten: the '}'s from there to the
// end of the file are too few to close every branch around it
// (p->branches). With them all there, the else itself is the mistake.
static bool else_after_missing_close(Parser *p) {
    if (p->open_then_branches == 0 || peek(p)->kind != TOKEN_ELSE) return false;
    s64 depth = 0;
    for (s64 i = p->next; p->tokens[i].kind != TOKEN_EOF; i++) {
        if (p->tokens[i].kind == TOKEN_LBRACE) depth++;
        if (p->tokens[i].kind == TOKEN_RBRACE && --depth == -p->branches) return false;
    }
    return true;
}
```

3. `parse_if_directive`: the arm's top-level branch is `parse_then_branch(p, column)`. After it:

```cpp
        // An else whose line begins left of this #if's, after a '}' forgotten,
        // is the #if's around it: its branch's '}' is the one missing.
        bool outer = top_level && line_column(p, p->next) < column && else_after_missing_close(p);
        if (peek(p)->kind != TOKEN_ELSE || outer) {
```

   The last `else`'s block stays `parse_top_level_block`.
4. `closes_branch`:

```cpp
    if (p->branches == 0 || depth > 0) return false;
    return peek(p)->kind == TOKEN_RBRACE || (begins_line(p, p->next) && else_after_missing_close(p));
```

   Extend its comment: the skipping stops too at an `else` beginning a line before which the branch's `}` was forgotten.
5. `parse_top_level_block`, in the loop after the end-of-file check:

```cpp
        if (else_after_missing_close(p)) {
            if (!reported_at(p, t->pos)) error_expected(p, token_kind_name(TOKEN_RBRACE));
            p->lost_a_file = true;
            break;
        }
```

   After the loop, `block->end` is the next token's place, and the token is taken only when it is a `}` (as `parse_block_rest`). In its comment, "no column-1 rule ends it, only its '}'" gets the `else`, with a paragraph for Decisions 1 and 5.
6. `src/parser.h:555`: "only its '}'" becomes "only its '}', or an else before which that '}' was forgotten ("expected '}'" there)".
7. The comments that the change makes incomplete: `Ast_File.lost_a_file` (`src/ast.h:1359-1362`) and `Parser.lost_a_file` (`src/parser.cpp:60-61`) say the parser sets it when a top-level `#if` is given up; add the `#if` kept, a branch of it ended at an `else`. `skip_to_next_declaration`'s (`:5297-5302`, `:5333-5334`, `:5345-5346`) name only the branch's `}` as where `closes_branch` stops; add that `else`.

- [ ] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe if_missing_close`, `bin\unit-tests.exe parse_if`, `bin\unit-tests.exe if_missing_brace`, `bin\run-tests.exe --only if_missing`.
Expected: all PASS (the last one 10).

- [ ] **Step 6: Update the spec, 9.2**

In the paragraph that begins "Recovery treats an `#if`", replace "No column-1 rule ends a branch, whose declarations may be unindented: only its `}` does." with:

> No column-1 rule ends a branch, whose declarations may be unindented: only its `}` does, or an `else` before which that `}` was forgotten. An `else` where a declaration starts, in the branch of an `#if` or an `else #if` or in a branch inside it, is that branch's `}` forgotten when too few `}`s follow it in the file to close every branch around it: `expected '}', found 'else'`, and the branch ends there, as does each branch it's in up to that one, whose `#if` takes the `else`. After the `}` of an `#if` inside a branch, such an `else` is the `#if`'s around it when its line begins left of the inner `#if`'s. A declaration that fails at the `else` (`A :: 1`, its `;` forgotten) has said the one message. What comes before the `else` may have been another branch's, so no name is reported as unknown. Any other `else` where a declaration starts is `expected identifier, found 'else'`, and is skipped with its block.

- [ ] **Step 7: Run every test**

Run: `bin\unit-tests.exe`, then `bin\run-tests.exe`.
Expected: 0 failed, every existing `.err` unchanged. Then the same on Linux, in a WSL worktree: `./build.sh && bin/unit-tests && bin/run-tests`.

- [ ] **Step 8: Commit**

```bash
git add src/parser.cpp src/parser.h src/ast.h docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/if_missing_close_before_else.rig tests/errors/if_missing_close_before_else.err docs/superpowers/plans/2026-12-23-if-missing-close-before-else.md
git commit -m "An #if's branch missing its } before else is one mistake (#365)"
```

## Related issues

None of #353, #354, #355 and #356 is fixed or changed: their repros give the same messages on main and with the fix. So does #355's shape with the `}` before an `else` of its column-1 `#if` missing too.

## Follow-up: #372 (same on main, not fixed here)

**A body's one-line `else #if` whose `}` is missing** ends the body early:

```rig
main :: () {
    #if OS == .WINDOWS { a := 1; else #if OS == .LINUX { a := 2; }
    b := 3;
}
B :: 1;
```

It gives `2:34: expected an expression, found 'else'` and `5:1: expected '}', found identifier 'B'`. With `else {` in its place it is one message, `2:34: expected '}', found 'else'`. With `else if` it is two, the second a separate true mistake (`an #if's else is a block or another #if`). `else_of_an_if` (`:3458`) knows an `else` followed by `{` or `if`, or whose line ends with `{`, but not one followed by `#if`.

