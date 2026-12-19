# A declaration or a statement in an #if's condition (issue #277) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A declaration, a statement or a stray token in an `#if`'s condition (`#if F :: 1; true { X :: 1; }`, `#if x := f(); x > 0 {`, `#if x :: 1 {`, `#if OS == .WINDOWS; {`) is one syntax error, at the token where the condition failed. Nothing more is reported about the `#if`, its branches or the names they might have declared. Recovery goes on with the next declaration at the top level, or the next statement in a body.

**Architecture:** Parser only (`src/parser.cpp`). When an `#if`'s condition fails, `header_brace` looks for the branch's `{` on the same line. For an `#if` it may pass over one `;`: an `#if`'s condition is never followed by one, so that `;` ends a statement written before the condition. If the `{` is there, the `#if` is given up whole. At the top level, the recovery then no longer goes back to a name the condition read, unless that name's declaration takes a block (#326's `#if h :: () -> int { ... }`). In a body, the given-up statement reaches to the end of the branch. A top-level `#if` given up for any syntax error now sets `lost_a_file`, so no name is reported unknown.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (syntax errors and recovery) and 4.9 (`#if`). Settled rules from #308/#317/#326: one mistake gives one message, with no knock-on errors (`docs/superpowers/plans/2026-12-11-stray-token-crash.md`, "Settled by the maintainer" 1).

## Global Constraints

- `docs/rig-spec.md` is the spec. It is updated in the same commit as the code (9.2's three sentences, Task 1 Step 6).
- The messages don't change. The one message is the one main already prints first: `expected '{', found '::'`, `expected an expression, found ':='`, and so on, at the token where the condition failed.
- `.err` files are LF-only. Rig on Windows writes CRLF to a redirected stderr, so strip the `\r` before committing.
- Commit as Nuno Silva, with no AI attribution trailers. The PR gets the `bug` release-notes label and milestone 7: Tools. It closes #277.

## Facts (main at d11789c3)

origin/main has since moved to 9da6f059 (#352), which the branch is based on. It changes only the build and install scripts and CONTRIBUTING.md, so every `src/`, `tests/` and `docs/rig-spec.md` reference below holds there; each was rechecked at 9da6f059.

1. **What fixed the assertion: 4b652df2, PR #326 (issue #322).**
   - Before it, `parse_top_level_declaration` asserted `RIG_ASSERT(p->next <= resume)` (`src/parser.cpp:5105` at 4b652df2^).
   - `declaration_after_stray_tokens` returned `F`, a name the `#if`'s condition had already read, so `p->next` was past `resume`.
   - #326 made that a stray directive in front of a declaration. It relaxed the assertion to `p->next <= resume || p->tokens[start].kind != TOKEN_IDENT` (now `:5156`).
   - Verified by building both trees from `git archive` (debug, asserts on):
     - 4b652df2^ prints `src\parser.cpp:5105: internal compiler error: assertion failed: p->next <= resume` and exits 127.
     - 4b652df2 prints the two errors below.
   - The issue was filed against 0.5.0; 0.6.0 had the old assertion too.
2. **What main prints for the issue's input:**
   ```
   a.rig:1:7: error: expected '{', found '::'
   a.rig:1:13: error: expected identifier, found 'true'
   ```
   The second message is a knock-on of the first, and so is `unknown identifier 'X'` if `X` is used. Step by step:
   - `parse_if_directive` (`:1851`) reads the condition `F`. Next is `::`, so `parse_top_level_block`'s `expect` (`:5240`) says `expected '{'`, and the `#if` returns null (`:1871-1872`).
   - `parse_top_level_declaration` (`:5107`, the `!decl` path at `:5141`) asks `declaration_after_stray_tokens(p, start)` (`:4895-4924`). That function returns `F`, because a declaration that starts with a directive is "not named" (`:4897-4899`, `:4912-4915`; comment `:4891-4894`).
   - The recovery goes back to `F`, and `F :: 1;` is read as a constant.
   - `true` is then a top-level declaration with no name: `expected identifier, found 'true'`.
   - `skip_to_next_declaration` passes over `{ X :: 1; }`.
   - The give-up path (`:5177-5184`) never sets `p->lost_a_file`. So `X` is unknown, as in any program where a top-level `#if` is dropped for a syntax error (`#if := 1 { Y :: 1; }` then a use of `Y` is `unknown identifier 'Y'`). Spec 9.2 (`docs/rig-spec.md:5441`) already says no name is unknown while "a top-level `#if` whose condition has an error" is in the program. The loader does this for a condition the checker refuses (`src/load.cpp:1395`), but not for one the parser refused.
3. **The header search.**
   - `header_brace` (`:1444-1476`) finds a header's `{` on its line, but a `;` ends the search (`:1453-1454`). Spec 9.2 says so: "one after a `;` outside the braces opened after the error, are not the block's" (`:5447`).
   - Its `}` case reads `begins_line(p, p->statement)` (`:1462-1463`). `p->statement` is -1 at the top level, which nothing called it at until now.
   - A body's `#if` uses it only through `note_missing_brace` (`:1484`). The `#if` "is given up whole, its `}` its own all the same" (spec `:5447`). `recover_statement` (`:2775`) gives it `(error (might_declare))`, so no name after it is unknown (`tests/unit/test_parser.cpp:3794`, `:6163`, `:6377`).
   - `statement_end` (`:2593`) ends a statement at the token after a `;` when that token is where it failed (`:2610-2612`). It already knows an `#if` statement (`unindented`, `:2596`).
4. **#326's stray-directive rule, which stays settled.**
   - `#if main :: () {}` and `#if h :: () -> int { return 3; }` read the procedure whole (`tests/unit/test_parser.cpp:262`, `tests/errors/double_colon_after_a_global.rig` line 30).
   - `#if g: int = 5;` reads the global (`test_parser.cpp:260`).
   - `#if OS == .WINDOWS :: 2; } else { k :: 3; }` is `(broken)`, one message (`:275`).
   - A block-taking declaration is what `parse_declaration` dispatches on (`:4640-4645`): `procedure_follows` (`:1077`) and not `proc_type_alias_follows` (`:1097`), `struct`/`union`, `enum`/`enum_flags`. An operator is `operator_at` (`:1048`).
5. **The test sweep** (`tests/runner.cpp:759-781`). Every `tests/errors/NAME.rig` gets:
   - `bin/unit-tests --names`;
   - `rig build` and `rig check` (file and stdin), which must print `NAME.err` and exit 1;
   - trusted `rig lsp-check`, whose index diagnostics must be the head lines of `rig check`'s;
   - untrusted `rig lsp-check`, whose diagnostics must be a subset.

   So a new `tests/errors/if_condition_recovery.rig` is in all of them with no runner change. `bin/run-tests --only if_condition_recovery` runs 5 tests.

### What the compiler says today, and with the fix (error counts; each input has one mistake unless noted)

| Input | main | fix |
|---|---|---|
| `#if F :: 1; true { X :: 1; }` (the issue) | 2 (`expected identifier, found 'true'`), +1 `unknown identifier 'X'` per use | 1 |
| `#if x :: 1 {` then `Y :: 1;` then `}` | 2 (`expected ';', found '{'`), +unknown `Y` | 1 |
| `#if x := 1; x > 0 { ... }` | 2 (`expected '::', found '>'`), +unknown | 1 |
| `#if := 1 { ... }`, `#if { ... }`, `#if return; true {`, `#if a = 1 {`, `#if OS == .WINDOWS; {` | 1, +unknown per use | 1 |
| `#if F :: #run 1; true {`, `#if #run F :: 1; true {` | 2, +unknown | 1 |
| `... else #if F :: 1; true {` (also loses the first arm's names) | 1, +unknown | 1 |
| `#if F :: 1; true { X :: 1; } else { X :: 2; }` | 2, +unknown | 1 |
| inside a top-level branch, `#if OS == .WINDOWS { #if F :: 1; true {...} Z :: 3; }` | 2 | 1 |
| `#if x :: 1 {` with an unindented branch holding `f :: () {}` in column 1 | 3 | 2 (Follow-up 4) |
| `#if h :: () -> int { return 3; }`, `#if S :: struct {...}`, `#if N :: 5;`, `#if F :: 1; X :: 2;` | 1, declaration read | 1, unchanged |
| body: `#if F :: 1; true { x := 1; }` | 2 (`expected ';', found '{'`) | 1 |
| body: `#if x := 1; x > 0 {` + lines + `}` | 3, the body ends early (`expected identifier, found '}'` at its `}`) | 1 |
| body: `#if OS == .WINDOWS ; {` + lines + `} else {` + lines + `}` | 4-11, the body ends early | 1 |
| body: `#if x :: 1 {`, `#if := 1 {`, `#if {` | 1 | 1, unchanged |
| struct, indented `#if F :: 1; true { a: int; }` among fields | 1 (`#if can't be among a struct's fields, for now`) | 1, unchanged |
| struct, the same `#if` in column 1 | 3 | 2: the struct's own `}` is a pre-existing knock-on of any column-1 `#if` there (Follow-up 3) |
| body `if x := 1; x > 0 {`, `while ...`, `for i := 0; i < 10; i += 1 {` (not `#if`) | 3-4 | unchanged (Follow-up 1) |

### Fuzzing

Two kinds of input:
- **Mutants:** one-token deletions and insertions on every line that holds an `#if`, in all 52 `tests/run` and `tests/errors` programs that have one (the new error test among them). 5139 mutants. The inserted tokens were `::`, `:=`, `:`, `;`, `{`, `}`, `=`, a name, `F :: 1;`, `#run`, `#if`, `return`, `(`, `)`, `.`, `true`, `==`, `,`, `else` and `N ::`.
- **Generated:** 34 `#if` conditions in 13 contexts, 442 programs. The conditions included declarations, statements, init statements, `#run`, stray `{`/`}`/`;`, a missing condition and `h :: () -> int`. The contexts were: top level, multi-line, an unindented branch, with `else`, `else #if`, nested in a branch, between declarations, body, body with `else`, body nested in an `if`, struct (indented and column 1), and enum.

Each input ran under `rig check` and untrusted `rig lsp-check`, with main's release `C:\dev\rig\bin\rig.exe` and with a debug build of the prototype (asserts on). The prototype's diff is the one Task 1 describes.

- **Crashes and internal compiler errors:**
  - No assertion or internal compiler error on main or with the fix. No `rig lsp-check` crash on either.
  - One crash on both: `tests/errors/locale_run_float_message.rig` with the `{` after `#if OS == .WINDOWS` deleted. Recovery then reads both branches' `LC_ALL`, and the `#run` calls `setlocale(6, ...)` on Windows, which is 0xC0000409. This is compile-time code with a bad C argument, the "crash 4" #326's plan left unfiled.
- **Knock-ons** (an input with more than one error beyond its original's):
  - All 5139 mutants: main 728, fix 313.
  - The 3147 mutants that edit an `#if`'s header (from `#if` to its `{`): main 546, fix 189.
  - Generated: main 277 of 442, fix 99. 68 of the 99 are the two pre-existing column-1 shapes: an unindented branch with a column-1 procedure (34), and an `#if` in column 1 among a struct's fields (34).
  - The remaining header knock-ons are brace mistakes (an inserted or deleted `{`/`}`, 56) and a deleted `#if` keyword in a body (77, Follow-up 2). The rest are `#if` turned into another statement or misplaced by the edit (`return #if`, `( #if`, `#run #if`).
- **No input gets more messages with the fix than on main** (0 of 5581). 1493 get fewer.
- **Variant A was tried and dropped (Decision 1).** It kept the `#if` with its condition replaced by an `Ast_Error` and read its branches. It had 76 generated knock-ons, but 100 mutants gave more messages than main. Most of those were branches' own mistakes now reported. The rest were new knock-ons where a `{` in the condition (`Event.{key = {3}}` with a `.` deleted, `#if { OS == .LINUX {`) or a stray brace was read as the branch.
- **Unmodified suites with the fix:** `bin/unit-tests` gives 2161 passed, the new test among them. `bin/run-tests` gives 3729 passed, 0 failed, 4 skipped, the new error test's 5 among them.

## Decisions

1. **The `#if` is given up whole, at the top level as in a body.** Its branches are not read, so a mistake inside them is said once the condition is fixed. This is already the body's rule ("A body's `#if` with an error is given up whole", spec 9.2), and the same choice main makes for `#if := 1 {`. It sets `lost_a_file`, so spec 9.2's "no name anywhere is unknown" holds for it as for a condition the checker refuses. Variant A, which reads the branches, is weighed in Fuzzing and is not built (Settled by the maintainer 1).
2. **The `#if` is given up whole only when its branch's `{` follows on its line.** `header_brace` finds it as it finds an `if`'s. Then the recovery doesn't go back to a name the condition read. Otherwise #326's rule stands, and the declaration on the line is read from its name (`#if N :: 5;`, `#if g: int = 5;`, `#if F :: 1; X :: 2;`).
3. **A block-taking declaration keeps #326's reading even with a `{` on the line,** since that `{` is its own. This covers a procedure's, an operator's, a struct's, a union's and an enum's declaration, found as `declaration_after_stray_tokens` finds it, from `p->declaration`. `#if h :: () -> int { return 3; }` still reads `h`. Only the first declaration on the `#if`'s line counts. An `else #if h :: () {}` arm after a `{` on the same line is given up with the chain.
4. **One `;` is passed in an `#if`'s header, when what follows it starts no statement.**
   - The `;` is passed when `starts_a_statement(p, i + 1)` is false. That function covers a declaration (`IDENT :`, `:=`, `::`, `a, b :=`) and `return`, `if`, `while`, `for`, `break`, `continue`, `defer`, `push_context`, `#if`.
   - An `#if`'s condition never takes a `;`. So the `;` ends a statement written before the condition, as C++17 and Go take one, or is a stray `;` before the `{` (`#if OS == .WINDOWS; {`).
   - A second `;` ends the search. Two init statements stay two mistakes' worth of messages.
   - A keyword or a declaration after the `;` is the next statement (`#if A x; while y {` in a body keeps the `while`; `#if F :: 1; f :: () {}` keeps both `F` and `f`).
   - This is `#if`-only: `if`/`while`/`for` keep spec 9.2's rule. Their init statements would need the checker to declare the init's names in the block (Follow-up 1).
5. **In a body, the given-up `#if` statement ends with its branches.**
   - `parse_if_directive` leaves the parser at the branch's `{` (`p->next = brace`) before returning null, so `recover_statement`'s `failed` is that `{`.
   - `statement_end` then passes the branch and any `else` parts, as it does for `#if x :: 1 {` today.
   - `statement_end`'s "the token after a `;`" rule (`:2610`) skips an `#if` statement (`unindented`). Its `failed` is never right after a `;` it read itself; only this `{` can be (`#if A; {`).
   - The statement's `Ast_Error` declares the init's name, as it does for `#if x :: 1 {` today (`(error (declares F) (might_declare))`).
6. **A top-level `#if` given up for any syntax error sets `p->lost_a_file`.** That covers its condition, an `else` without `{`, and a branch never closed. It does not apply when the `#if` was a stray directive (the recovery resumed at a declaration). Its branches might have declared any name, as a failed `#load`'s file might.
7. **How the decision travels:** `parse_if_directive` sets a new `Parser.if_given_up`. `parse_top_level_declaration` reads and clears it right after `parse_declaration` returns, and skips `declaration_after_stray_tokens` when it was set.

## Review Focus

1. **#326's stray reading must hold.** `#if main :: () {}`, `#if h :: () -> int { return 3; }`, `#if g: int = 5;` and `#if .f :: () {}` each still give one message and read the declaration. Pinned by #326's `a_name_a_failed_declaration_read_is_not_a_fresh_start` (unchanged, must pass) and `double_colon_after_a_global.err` (unchanged), plus the new unit test's `h`, `S`, `F/X` and `F/f` rows.
2. **`header_brace` at the top level reads `p->statement`** in its `}` case. It must not index `tokens[-2]`: guard with `p->statement >= 0`. #326's `#if OS == .WINDOWS :: 2; } else { k :: 3; }` reaches that case (the first `;` is passed, then `}`). Under the debug build's bounds checks it would assert without the guard.
3. **A body `#if` given up past a `;` must not swallow the next statements.** The rule is: what follows `;` is a statement → stop. `#if A x; while y { }` keeps the `while`. `y := 2;` and `y := x;` after a given-up `#if` are read in the unit test. The statement ends at the `}` that closes the branch (and its `else`s), not by column, so a column-1 `#if` doesn't take the indented statements after it, and a statement on the same line after that `}` is read (`#if x :: 1 { } y := 2;`, swallowed on main).
4. **`lost_a_file` is set for a given-up `#if` only, not for a stray one.** A real unknown name elsewhere is then still reported. The unit test checks `file->lost_a_file` per row (false for the stray rows).
5. **The branch's own mistakes are not reported** (`#if L :: 1; true { P :: ; }` says only the `::`), and the error test pins that, as Settled by the maintainer 1 decided.

---

### Task 1: An #if's broken condition is one mistake

**Files:**
- Modify: `src/parser.cpp` (`Parser` `:119` and its initializer `:5312-5313`; `header_brace` `:1424-1476`; a new helper before `parse_if_directive` `:1830`; `parse_if_directive` `:1851-1872`; `statement_end` `:2610-2612`; `parse_top_level_declaration` `:5124-5184`; comments at `:1-19`, `:1832-1850`, `:4891-4894`, `:5144-5155`)
- Modify: `docs/rig-spec.md` (9.2: `:5441`, `:5447`, `:5471`)
- Create: `tests/errors/if_condition_recovery.rig`, `tests/errors/if_condition_recovery.err`
- Test: `tests/unit/test_parser.cpp` (new TEST after `parse_if_directive_errors`, which ends at `:3812`)

**Interfaces:**
- Consumes: `declaration_after_stray_tokens(Parser *, s64 start) -> s64` (`:4895`), `starts_a_statement(Parser *, s64 i) -> bool` (`:2342`, forward-declare it above `header_brace`), `procedure_follows`, `proc_type_alias_follows`, `operator_at`, `note_missing_brace`, `is_directive`.
- Produces:
  - `Parser.if_given_up` (bool).
  - `static s64 header_brace(Parser *p, bool if_header = false)`.
  - `static bool if_hides_block_declaration(Parser *p)`.

- [x] **Step 1: Write the failing unit test**

In `tests/unit/test_parser.cpp`, right after `TEST(parse_if_directive_errors)`:

```cpp
TEST(if_condition_with_a_declaration_is_one_mistake) {
    // What isn't an expression in an #if's condition (issue #277) is one
    // mistake, said once. A statement before the condition, as C++ and Go
    // take one, ends at its ';' when an expression follows it, and the '{'
    // after that is the branch's. At the top level the #if is given up
    // whole when its branch's '{' follows on its line: the recovery doesn't
    // go back to a name the condition read, unless that name declares a
    // procedure, an operator, a struct, a union or an enum (issue #322),
    // whose '{' is its own. With no '{' on the line, a declaration the
    // condition read is still the one a stray #if hid. A top-level #if given
    // up might have declared any name (Ast_File.lost_a_file).
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"#if F :: 1; true { X :: 1; }\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if x :: 1 {\n    Y :: 1;\n}\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if v := 1; v > 0 { V :: 1; }\nmain :: () {}\n", "1:7: expected '{', found ':='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if return; true { T :: 1; }\nmain :: () {}\n", "1:5: expected an expression, found 'return'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if f(); true { T :: 1; }\nmain :: () {}\n", "1:8: expected '{', found ';'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if := 1 { Z :: 1; }\nmain :: () {}\n", "1:5: expected an expression, found ':='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if F :: 1; true { X :: 1; } else { X :: 2; }\nmain :: () {}\n", "1:7: expected '{', found '::'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A { X :: 1; } else #if F :: 1; true { X :: 2; }\nmain :: () {}\n",
         "1:30: expected '{', found '::'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    #if F :: 1; true { X :: 1; }\n    N :: 2;\n}\n", "2:11: expected '{', found '::'\n",
         "(#if (name A) (block (broken) (const N (int 2))))\n", true},
        {"#if h :: () -> int { return 3; }\n", "1:7: expected '{', found '::'\n",
         "(proc h (params) (returns int) (block (return (int 3))))\n", false},
        {"#if S :: struct { a: int; }\n", "1:7: expected '{', found '::'\n", "(struct S (a int))\n", false},
        {"#if F :: 1; X :: 2;\n", "1:7: expected '{', found '::'\n", "(const F (int 1))\n(const X (int 2))\n", false},
        {"#if F :: 1; f :: () {}\n", "1:7: expected '{', found '::'\n",
         "(const F (int 1))\n(proc f (params) (block))\n", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    // In a body the #if is given up whole, to the end of its branch, past
    // the statement before its condition; nothing after it is unknown.
    String errors;
    CHECK_STR(body_dump(&a, "#if F :: 1; true { x := 1; }\n    y := 2;", &errors),
              "(block (error (declares F) (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found '::'\n");
    CHECK_STR(body_dump(&a, "#if b := 1; b > 0 {\n        c := b;\n    }\n    y := 2;", &errors),
              "(block (error (declares b) (might_declare)) (var y _ (int 2)))");
    CHECK_STR(errors, "2:11: expected '{', found ':='\n");
    // A ';' right before the branch's '{' is passed over the same way, the
    // else with it.
    CHECK_STR(body_dump(&a, "#if A; {\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := x;", &errors),
              "(block (error (might_declare)) (var y _ (name x)))");
    CHECK_STR(errors, "2:10: expected '{', found ';'\n");
    // A keyword's statement after the ';' is the next statement, not the
    // condition: the #if ends at the ';', and the while is read.
    CHECK_STR(body_dump(&a, "#if A x; while y { }", &errors),
              "(block (error (might_declare)) (while (name y) (block)))");
    CHECK_STR(errors, "2:11: expected '{', found identifier 'x'\n");
    // The checker says nothing more: no name the #if might have declared is
    // unknown, at the top level or after it in a body.
    CHECK_STR(check_source(&a, "#if F :: 1; true { X :: 1; }\nmain :: () { a := X + F; }\n"),
              "1:7: expected '{', found '::'\n");
    CHECK_STR(check_source(&a, "main :: () {\n    #if F :: 1; true { x := 1; }\n    y := x + F;\n}\n"),
              "2:11: expected '{', found '::'\n");
    arena_free(&a);
}
```

Every expected value above is what the prototype printed.

- [x] **Step 2: Write the failing error test**

`tests/errors/if_condition_recovery.rig`:

```rig
// A declaration, a statement or a stray token in an #if's condition (issue
// #277) is one mistake, said once. A statement before the condition, as C++
// and Go take one (`#if F :: 1; true {`), ends at its ';', and the '{' after
// the condition is the branch's. Such an #if is given up whole, its
// branches with it (so L's branch says nothing of P), and what follows it
// is read: at the top level the next declaration, not the name its
// condition read; in a body the next statement. A top-level #if given up
// might have declared any name, so no name is said to be unknown (spec
// 9.2), and in a body no name after it is. An #if in front of a
// procedure's declaration is still a stray directive (issue #322): the
// procedure is read whole.
#if F :: 1; true { X :: 1; }
#if x :: 1 {
    Y :: 1;
}
#if := 1 { Z :: 1; }
#if { W :: 1; }
#if v := 1; v > 0 { V :: 1; }
#if OS == .WINDOWS; { U :: 1; }
#if return; true { T :: 1; }
#if G :: #run 1; true { S :: 1; } else { S :: 2; }
#if OS == .WINDOWS { R :: 1; } else #if H :: 1; true { R :: 2; }
#if OS == .LINUX {
    #if K :: 1; true { Q :: 1; }
}
#if L :: 1; true { P :: ; }
#if h :: () -> int { return 3; }

conditions :: () {
    #if A :: 1; true { a := 1; }
    #if b := 1; b > 0 {
        c := b;
    }
    #if d :: 1 {
        e := 1;
    }
    #if := 1 { f := 1; }
    #if OS == .WINDOWS; {
        g := 1;
    } else {
        g := 2;
    }
    n := a + c + e + f + g + h();
    wrong: int = "a string";
}

main :: () {
    m := X + Y + Z + W + V + U + T + S + R + Q + P + F;
    wrong: int = "a string";
}
```

`tests/errors/if_condition_recovery.err` holds exactly this, LF line endings. It is what the prototype printed, and it is the same on Linux: every message is the parser's, or a type error outside the `#if`s.

```text
tests/errors/if_condition_recovery.rig:12:7: error: expected '{', found '::'
    #if F :: 1; true { X :: 1; }
          ^
tests/errors/if_condition_recovery.rig:13:7: error: expected '{', found '::'
    #if x :: 1 {
          ^
tests/errors/if_condition_recovery.rig:16:5: error: expected an expression, found ':='
    #if := 1 { Z :: 1; }
        ^
tests/errors/if_condition_recovery.rig:17:5: error: expected an expression, found '{'
    #if { W :: 1; }
        ^
tests/errors/if_condition_recovery.rig:18:7: error: expected '{', found ':='
    #if v := 1; v > 0 { V :: 1; }
          ^
tests/errors/if_condition_recovery.rig:19:19: error: expected '{', found ';'
    #if OS == .WINDOWS; { U :: 1; }
                      ^
tests/errors/if_condition_recovery.rig:20:5: error: expected an expression, found 'return'
    #if return; true { T :: 1; }
        ^
tests/errors/if_condition_recovery.rig:21:7: error: expected '{', found '::'
    #if G :: #run 1; true { S :: 1; } else { S :: 2; }
          ^
tests/errors/if_condition_recovery.rig:22:43: error: expected '{', found '::'
    #if OS == .WINDOWS { R :: 1; } else #if H :: 1; true { R :: 2; }
                                              ^
tests/errors/if_condition_recovery.rig:24:11: error: expected '{', found '::'
        #if K :: 1; true { Q :: 1; }
              ^
tests/errors/if_condition_recovery.rig:26:7: error: expected '{', found '::'
    #if L :: 1; true { P :: ; }
          ^
tests/errors/if_condition_recovery.rig:27:7: error: expected '{', found '::'
    #if h :: () -> int { return 3; }
          ^
tests/errors/if_condition_recovery.rig:30:11: error: expected '{', found '::'
        #if A :: 1; true { a := 1; }
              ^
tests/errors/if_condition_recovery.rig:31:11: error: expected '{', found ':='
        #if b := 1; b > 0 {
              ^
tests/errors/if_condition_recovery.rig:34:11: error: expected '{', found '::'
        #if d :: 1 {
              ^
tests/errors/if_condition_recovery.rig:37:9: error: expected an expression, found ':='
        #if := 1 { f := 1; }
            ^
tests/errors/if_condition_recovery.rig:38:23: error: expected '{', found ';'
        #if OS == .WINDOWS; {
                          ^
tests/errors/if_condition_recovery.rig:44:18: error: a value of type 'string' doesn't convert to 'int' implicitly
        wrong: int = "a string";
                     ^
tests/errors/if_condition_recovery.rig:49:18: error: a value of type 'string' doesn't convert to 'int' implicitly
        wrong: int = "a string";
                     ^
```

Why the output looks like this:
- One message per `#if`, and no `unknown identifier`, `already declared` or missing `main`.
- Both `wrong`s are reported, which shows both bodies are read to their end.
- `h` is read whole: `h()` says nothing.

- [x] **Step 3: Build and run both to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe if_condition_with_a_declaration_is_one_mistake`.
Expected: FAIL. On the first row, `messages` gets a second line, `1:13: expected identifier, found 'true'`, and `lost_a_file` is false. The body rows get `expected ';', found '{'` too.

Run: `bin\run-tests.exe --only if_condition_recovery`.
Expected: `FAIL tests/errors/if_condition_recovery` and the `rig check` ones. Main prints 38 messages for this file: the knock-ons, 11 `unknown identifier`s on line 48, and line 44's `wrong` missing, because the body ended early.

- [x] **Step 4: Implement in `src/parser.cpp`**

1. **`struct Parser`:** add `bool if_given_up;` after `cut_level` (`:119`). Comment it: the top-level `#if` being read was given up with its branch's `{` on its line (`parse_if_directive`), so `parse_top_level_declaration` doesn't go back to a name its condition read. Add `false` at the end of `parse_into`'s initializer (`:5312-5313`), so the build stays free of `-Wmissing-field-initializers`.

2. **`header_brace(Parser *p, bool if_header = false)` (`:1444`):**
   - Forward-declare `starts_a_statement` above it.
   - With `if_header`, the first `;` at `open == 0` doesn't set `ended` when `!starts_a_statement(p, i + 1)`. Record it (`past_init`). A second `;`, or one followed by a statement's start, ends the search as now.
   - A line that ends after a passed `;` returns `NO_BRACE` (both returns: `ended || past_init ? NO_BRACE : BRACE_MISSING`). The statement ended on its line, as with a `;` today.
   - In the `}` case write `p->statement >= 0 && begins_line(p, p->statement) ? BRACE_MISSING : NO_BRACE`. The top level has no statement (Review Focus 2).
   - Extend its comment with the `#if` rule (Decision 4).

3. **New `static bool if_hides_block_declaration(Parser *p)`,** right before the `if_directive` comment (`:1830`). Forward-declare `declaration_after_stray_tokens` there.
   - `s64 at = declaration_after_stray_tokens(p, p->declaration);`
   - `false` when `at < 0`. `true` when `operator_at(p, at)`.
   - Otherwise `true` only when `p->tokens[at + 1]` is `::` and the token after it begins a block-taking declaration, as `parse_declaration` dispatches (`:4642-4644`): `procedure_follows` and not `proc_type_alias_follows`, `struct`, `union`, `enum`, `enum_flags`.
   - Those two helpers take an offset from `p->next`. Set `p->next = at + 2` around the calls and restore it (`declaration_after_stray_tokens` reads `p->next`, so call it first).

4. **`parse_if_directive` (`:1861-1870`):** replace the two early returns with one `broken` path for both levels:
   ```cpp
   arm->condition = parse_expression(p, 1);
   bool broken = !arm->condition;
   if (!broken && peek(p)->kind != TOKEN_LBRACE) {
       error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));
       broken = true;
   }
   if (broken) {
       s64 brace = header_brace(p, true);
       if (top_level) {
           p->if_given_up = brace >= 0 && !if_hides_block_declaration(p);
       } else if (brace >= 0) {
           p->next = brace;  // given up to the end of its branches (statement_end)
       } else {
           note_missing_brace(p);
       }
       return nullptr;
   }
   ```
   - At the top level, "expected '{'" now comes from `error_expected_or_load` here, not from `parse_top_level_block`'s `expect`. The message and place are the same.
   - Rewrite the function's comment (`:1832-1850`) with Decisions 1-5.

5. **`statement_end` (`:2610`):** add `&& !unindented` to the "token after a `;`" test. Comment it: an `#if`'s `failed` is its branch's `{` (`parse_if_directive`), even right after a `;` (Decision 5).

6. **`parse_top_level_declaration`:**
   - Right after `Ast *decl = parse_declaration(p);` (`:5124`), read and clear the flag: `bool if_given_up = p->if_given_up; p->if_given_up = false;`.
   - In the `!decl` path (`:5141`): `s64 resume = if_given_up ? -1 : declaration_after_stray_tokens(p, start);`.
   - In the give-up path (`:5183`), before `skip_to_next_declaration`: `if (is_directive(&p->tokens[start], "if")) p->lost_a_file = true;`, with a comment (Decision 6).
   - Update the comment at `:5144-5155` (its `:5152-5154`, "a #run's or an #if's expression may have read the name resumed at") to say an `#if` does so only when no branch's `{` follows on its line, or when the declaration takes a block.

7. **Comments elsewhere:**
   - `declaration_after_stray_tokens` (`:4891-4894`): an `#if`'s condition reading the name is a stray directive only when no branch's `{` follows on the line, or the declaration takes a block (`parse_if_directive`).
   - The file header (`:1-19`): after "skips to the next one", add a sentence for the `#if` given up whole.

- [x] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, then `bin\unit-tests.exe if_condition` and `bin\unit-tests.exe parse_if` and `bin\unit-tests.exe a_name_a_failed`.
Expected: all PASS. The last is #326's test, unchanged.

Run: `bin\run-tests.exe --only if_condition_recovery`.
Expected: 5 passed. If it fails, regenerate the `.err` with the build and strip `\r`; it must equal Step 2's text.

- [x] **Step 6: Update the spec, `docs/rig-spec.md` 9.2**
   - **`:5441`:** after "So is a top-level `#if` whose condition has an error, whose branches might have declared any name (section 4.9)" add ", and one given up for a syntax error".
   - **`:5447`:** replace "A body's `#if` with an error is given up whole, its `}` its own all the same." with:

     "A body's `#if` with an error is given up whole, its `}` its own all the same: when its branch's `{` follows on its line, the statement ends with its branches and their `else`s. An `#if`'s condition is never followed by a `;`, so in its header the first `;` after the error, when what follows starts neither a declaration nor a keyword's statement, doesn't end the search for that `{`: it ends a statement written before the condition, as C++ and Go take one (`#if x := f(); x > 0 {`), or is stray (`#if OS == .WINDOWS; {`)."
   - **`:5471`:** after "...as at a procedure's declaration in column 1." add:

     "A top-level `#if` whose condition has an error, its branch's `{` on its line (found as a body's `#if` finds it), is given up whole, its branches and their `else`s with it, and the recovery goes on at the next declaration after them, not at a name its condition read: `#if F :: 1; true { X :: 1; }` is one error, at the `::`. An `#if` in front of a procedure's, an operator's, a struct's, a union's or an enum's declaration on its line, `#if h :: () -> int { return 3; }`, is a stray directive, and the declaration is read whole from its name, its `{` its own; so is one in front of any declaration when no branch's `{` follows on the line (`#if N :: 5;`)."

- [x] **Step 7: Run every test**

Run: `bin\unit-tests.exe`.
Expected: all pass (2161 with the new test, on the prototype).

Run: `bin\run-tests.exe`.
Expected: 0 failed (3729 passed, 4 skipped, on the prototype). This includes the spec examples, `tests/errors/double_colon_after_a_global.err` and `tests/errors/body_recovery_if_directive.err`, both unchanged.

Linux, in WSL's `~/rig-wt/277` (after pushing and `git pull --ff-only` there), driven by a stdin heredoc, `RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux` exported: `./build.sh && bin/unit-tests && bin/run-tests`. Expected: the same, and the new `.err` unchanged.

- [x] **Step 8: Commit**

```bash
git add src/parser.cpp docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/if_condition_recovery.rig tests/errors/if_condition_recovery.err docs/superpowers/plans/2026-12-18-if-condition-recovery.md
git commit -m "A declaration in an #if's condition is one error (#277)"
```

## Follow-ups (pre-existing, same on main and with the fix, found by the fuzz; filed as #353, #354, #355, #356)

1. **Init statements in a body's `if`/`while`/`for` headers.** `if x := 1; x > 0 {` gives 3 errors, and `for i := 0; i < 10; i += 1 {` gives 4. Each ends the body early (`expected identifier, found '}'` at the procedure's `}`). The `#if` rule of Decision 4 would find the `{`, but the block's uses of the init's names would then be `unknown identifier`: the checker would have to declare them in the block, as `for`'s broken header does (`check_for`, `src/checker.cpp:3245-3254`).
2. **A body's `#if` with its keyword deleted** (`OS == .WINDOWS {` then lines then `} else {`): up to 14 errors. The expression statement is followed by a block, the `else` is refused, and the body ends early. This is 77 of the 189 remaining header knock-ons.
3. **A column-1 `#if` among a struct's fields** ends the fields, as spec 4.9 says. The struct's own `}` after it is then `expected identifier, found '}'`, a second message, even for a valid `#if`.
4. **An unindented branch of a given-up top-level `#if` holding a column-1 procedure.** The skip resumes at the procedure, inside the braces (`starts_declaration`), and the branch's `}` is `expected identifier, found '}'`.

## Settled by the maintainer

1. **A top-level `#if` whose condition has a syntax error is given up whole** (Decision 1), as a body's `#if` already is. Its branches aren't read: a mistake inside one is reported once the condition is fixed. Variant A (reading the branches) is not built.
