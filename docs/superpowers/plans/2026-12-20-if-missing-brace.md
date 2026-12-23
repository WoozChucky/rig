# A top-level #if missing its '{' (issue #362) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A top-level `#if` whose branch's `{` is missing (the condition on its own line, the branch's lines after it, then `} else {` ... `}`) is one error: `expected '{'`, at the token after the condition. The same holds for an `else` whose `{` is missing, and for a `}` too many inside a branch that closes the `#if` early: that one is a new message at the `}` too many, `'}' closes the #if's branch, but more of it follows, up to the '}' at PATH:L:C` (Settled by the maintainer 1). The `#if` is given up whole, up to the `}` that closes that branch and its `else` parts, so the other system's declarations never become the program's. It sets `lost_a_file`, so none of its names is reported unknown.

**Architecture:** Parser only (`src/parser.cpp`).
- A top-level `#if`'s header can fail with no branch `{` on its line: `header_brace` says `BRACE_MISSING`, or `NO_BRACE` with a `}` closing the line after a `;`. Then a new `branch_close` looks for the `}` meant to close the branch, by indentation. The branch is the lines right of the column the `#if`'s line begins at, or every line when its first one isn't indented (C's `#ifdef` style). It ends at the first `}` that none of its lines opens.
- `if_chain_end` passes the `else` parts after that `}`.
- `parse_if_directive` leaves the token after them in a new `Parser.if_end`. `parse_top_level_declaration` resumes there instead of calling `skip_to_next_declaration`.
- With no such `}` before a line at or left of that column, the recovery is unchanged.
- After a file-top-level `#if` chain that parsed fine, `closed_too_early` looks for lines right of its column followed by a `}` in its column. Such a `}` means the chain was closed early by a `}` too many, the chain's last `}`: the message is said there, naming the later `}`, which says nothing, and the `#if` is given up the same way.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 9.2 (syntax errors and recovery) and 4.9 (`#if`). Settled rule from #308/#317/#326/#277: one mistake gives one message, with no knock-on errors. #277 (`docs/superpowers/plans/2026-12-18-if-condition-recovery.md`) gives a top-level `#if` up whole when its condition fails with the branch's `{` on its line. This plan does the same when that `{` is missing.

## Global Constraints

- `docs/rig-spec.md` is the spec. It is updated in the same commit as the code (Task 1 Step 6).
- The messages don't change, but for one new message (Settled by the maintainer 1). For a missing `{` the one message is the one main already prints first: `expected '{', found identifier 'crc'`, and so on. For a `}` too many it is new: `'}' closes the #if's branch, but more of it follows, up to the '}' at PATH:L:C`, at the `}` too many (the chain's last `}`, the one that closed it while lines of the branch follow), PATH:L:C being the later `}` in the `#if`'s column, as `'x' is already declared at PATH:L:C` names its place. That later `}` says nothing.
- Valid programs are untouched. Every new path runs only after a syntax error, or after an `#if` chain when a `}` that no top-level declaration starts with comes after it.
- Only the top level changes. A body's `#if` whose `{` is missing is already one error (Fact 1).
- `.err` files are LF-only. Rig on Windows writes CRLF to a redirected stderr, so strip the `\r` before committing.
- Commit as Nuno Silva, with no AI attribution trailers. The PR gets the `bug` release-notes label and milestone 7: Tools. It closes #362.

## Facts (main at 9d9afdeb)

1. **What main does with the issue's input.** The input is `tests/run/system_library.rig` with the `{` after `#if OS == .WINDOWS` deleted. The issue's shorter repro gives the same five errors.
   - `parse_if_directive` (`src/parser.cpp:1934`) reads the condition `OS == .WINDOWS`. The next token, `crc`, begins line 2, so the error is `expected '{', found identifier 'crc'` (`:1947-1949`).
   - `header_brace(p, true)` (`:1472`) returns `BRACE_MISSING` at once, because the token it failed at begins a line (`:1475`). At the top level only `brace >= 0` sets `p->if_given_up` (`:1953`), so the `#if` is an ordinary failed declaration.
   - `parse_top_level_declaration` (`:5272`) asks `declaration_after_stray_tokens` (`:5309`), which finds nothing on line 1.
   - The give-up path (`:5352-5360`) sets `lost_a_file` and calls `skip_to_next_declaration` (`:4975`). That counts braces from the `#if`, skips `crc` (its first token is always skipped) and resumes at `crc32 ::`, the next line starting with an `IDENT ::` at depth 0 (`:5002-5005`).
   - From there both branches are read as top-level declarations:
     - The first `}` is `expected identifier, found '}'`.
     - Its skip passes `} else {`, after which the depth is 0 again (the `}` took it to -1), and resumes at the else branch's `crc`.
     - That gives `crc32 is already declared`, and the last `}` is a second `expected identifier`.
     - At `rig build`, the `#run` calls `RtlComputeCrc32` through the other system's `crc :: #system_library "z"`.
   - Shapes main already reports as one error:
     - A branch with one declaration and no else. `skip_to_next_declaration` passes its one line and its `}`.
     - Any `#if` in a body. `statement_end`'s `missing` case (`:2731`, comment `:2715-2725`) takes the lines right of the statement and a `}` in its column as the block, then its `else`.

     So the bug is the top level's alone.
2. **The other shapes the issue names, on main.**
   - **A `}` inserted inside a branch.** It closes the branch early, in `parse_top_level_block`'s loop (`:5426`), or in `skip_to_next_declaration`'s `closes_branch` (`:4919`) for a `}` mid-line after a failed declaration. The rest of the branch is read as top-level declarations. The real `} else {` is then a stray `}` whose skip resumes inside the else branch, as in Fact 1. `system_library.rig` gives 5 errors with a `}` before line 11's `crc32`, and 5 with `math :: } #system_library "m";`.
   - **An else's `{` missing** (`} else`, then the branch's lines). The error comes from `parse_top_level_block`'s `expect` (`:5416`), the `#if` returns null at `:1977-1978`, and the recovery is as in Fact 1. `system_library.rig` gives 3 errors that way.
   - **`} {`, the else forgotten.** One error on main (`expected identifier, found '{'`, and the skip passes the block by its braces). Unchanged. `if_chain_end` passes such a block too when it follows a branch it closed.
3. **Pieces reused.**
   - `header_brace` (`:1472-1513`):
     - It returns `BRACE_MISSING` when the line ends, or when the token it failed at begins a line.
     - It returns `NO_BRACE` when a `}` that none of the header's tokens opens is on the line. At the top level (`p->statement` is -1) that is always the result (`:1500`).
     - For an `#if` it passes one `;` (#277). A line that ends after that `;` is still `BRACE_MISSING`, because only `ended` is tested at `:1512`.
   - `if_hides_block_declaration` (`:1875-1888`) keeps #322's reading of `#if h :: () -> int` followed by a `{` on the next line. #326's `#if N :: 5;` (a `;` ends the line: `NO_BRACE`, no `}`) is untouched.
   - `Parser.if_given_up` (`:124-127`) is read and cleared in `parse_top_level_declaration` (`:5290-5291`). While it's set, `declaration_after_stray_tokens` isn't asked (`:5309`).
   - Also reused: `begins_line` (`:2412`), `is_directive`, `diag_error`, and the initializer at `:5488-5489`.
4. **Test sweep** (`tests/runner.cpp:759-781`). A new `tests/errors/NAME.rig` runs under:
   - `bin/unit-tests --names`;
   - `rig build` and `rig check` (file and stdin), which must print `NAME.err` and exit 1;
   - trusted `rig lsp-check`, whose diagnostics must be the head lines of `rig check`'s;
   - untrusted `rig lsp-check`, whose diagnostics must be a subset.

   `bin/run-tests --only if_missing_brace` runs those 5.

### Main vs the fix (error counts, `rig check`, one mistake each)

| Input | main | fix |
|---|---|---|
| the issue's (`#if OS == .WINDOWS`, indented branch, `} else {`) | 5 (`#run failed` at build) | 1 |
| the same with unindented branches (`X :: 1;`, `f :: () {}` in column 1) | 5 | 1 |
| `else #if OS == .LINUX` with its `{` missing | 2 | 1 |
| `} else` with its `{` missing, several declarations | 3-4 | 1 |
| nested: `#if A {`, an indented `#if B` with no `{`, its lines, `}`, `N :: 2;`, `}` | 2 | 1 |
| condition over two lines, `{` missing | 1 | 1 |
| condition broken at the line's end (`#if OS = .WINDOWS`), `{` missing | 2 | 1 |
| branch on the `#if`'s line (`#if A X :: 1;`, then `}`) | 2 | 1 |
| one-line `#if A X :: 1; } else { X :: 2; }` | 2 | 1 |
| `{` missing and no `}` at all | 1 | 1, unchanged (same recovery) |
| `}` inserted in the then branch (own line, or `} crc32 ...` at a line's start) | 4-5 | 1 (the new message at the inserted `}`, naming the `}` of `} else {`) |
| `}` inserted mid-line in the else branch (`math :: } #system_library "m";`) | 5 | 1 (`expected an expression, found '}'`) |
| `}` too many, indented (`    }` then `} else {`) | 3 | 1 |
| `} else {` with `else {` deleted (the else branch's lines follow the then branch) | 4 | 1 |
| body: `#if A`, lines, `} else {`, lines, `}` | 1 | 1, unchanged |
| `#if A { X :: 1; }` then `}` (#355's struct shape) | 2 | 2, unchanged, the `#if` kept |
| #356: `#if x :: 1 {`, column-1 `f :: () {}`, `}` | 2 | 2, unchanged (Decision 8) |

### Valid programs

Every one of the repository's 995 `.rig` files (tests, examples, modules) gives exactly the same output with the prototype as with main:
- `rig check`: exit code, stdout and stderr;
- untrusted `rig lsp-check`: exit code, index and stderr.

Each compiler ran in its own copy of the tree, with the paths normalised.

The unmodified suites pass. `bin/unit-tests` and `bin/run-tests` fail only the same environment-bound tests on main and on the prototype (5 unit tests and 63 runner tests: the scratch copy's C toolchain and DLL paths).

### Fuzzing

Two kinds of input, each run under `rig check` and untrusted `rig lsp-check`, with a debug build of main and a debug build of the prototype (asserts on):
- **Mutants.** One-token deletions and insertions on every line of an `#if` chain and the lines next to them, in the 81 `.rig` files that hold an `#if` (`tests/run`, `tests/errors`, `tests/names`, `modules`; `examples` has none). Chain lines are the `#if` headers, the `else` lines and the branch-closing `}` lines.
  - Every deletion was run, and as many random insertions. The inserted tokens were `{`, `}`, `else`, `;`, `::`, a name, `#if`, `(`, `)`, `.`, `true`, `N :: 1;`, `}`+newline, `{`+newline and `else {`.
  - 13092 mutants.
- **Generated.** 32 programs, each with one brace mistake, under 8 conditions (`OS == .WINDOWS`, `OS == .LINUX`, `true`, `false`, a condition over two lines, and three broken ones: `F :: 1; true`, `x :: 1`, `OS = .WINDOWS`). 256 programs.
  - Contexts: the top level with and without else; branches indented and unindented; `else #if`; an else's `{` missing; nested in a branch, indented and unindented; between declarations; procedures with bodies in the branches; a library and a `#run` (the issue's); no closing `}` (with later declarations, a later `#if`, or a later stray `}`).
  - `}` too many: in the then branch, mid-line, in the else branch, nested.
  - The else forgotten (`} {`), a valid `#if` followed by indented declarations, a valid `#if` followed by an indented procedure whose `{` is missing.
  - Body: with and without else, unindented, inside an `if`, `else #if`, a `}` too many.
  - #355's struct shapes and #356's unindented procedure.

Results:
- **Crashes and internal compiler errors.**
  - No assertion or internal compiler error on main or with the fix. No `rig lsp-check` crash on either.
  - Main crashes 3 times, the fix 2 times. All are `tests/errors/locale_run_float_message.rig`, whose `#run` calls `setlocale` with the other system's `LC_ALL` on Windows (0xC0000409). This is the unfiled "crash 4" of #326's and #277's plans.
  - The fix removes the crash for the `{` deleted after its `#if OS == .WINDOWS`: the `#if` is given up, so the `#run` never runs. The two left come from a `}`+newline inserted in that `#if`'s header, where the branch then reads as top-level declarations on both builds.
- **Knock-ons:**
  - Mutants with more than one message beyond their original's: main 1482, fix 1405. Of the 1405 left:
    - 1001 edit an indented line: bodies (the modules' `#if`s inside procedures, out of scope) and the declarations inside branches.
    - The column-1 ones are mostly other mistakes: a generic's `#modify` block `} {` losing the body's `{` (26), a branch's `}` deleted before its `else` (15, Follow-up 1), the `#if` keyword deleted (11), `else {` inserted, and edits to the procedures next to the `#if`s.
  - Generated programs with more than one message: main 166 of 256, fix 55. Every generated program with a single mistake and a sound condition gives 1. The 55 left:
    - #355's struct shapes (16);
    - #356's unindented procedure (6);
    - programs with two mistakes: a broken condition and a brace mistake;
    - template artefacts: a valid `#if` whose condition is false leaves `X` undeclared, and that `unknown identifier` is the second message.
  - Inputs with fewer messages than main: 217 (106 mutants, 111 generated). With more: 3, each looked at:
    - `tests/errors/locale_run_float_message.rig` with the `{` after `#if OS == .WINDOWS` deleted. Main crashed with no message; the fix prints `expected '{'` and the file's own expected error.
    - `tests/errors/body_recovery_if_directive.rig` with the `{` of `condition_and_brace_lost :: ()` deleted (2 mutants: deleted, or replaced by `} {`). The body's statements become top-level declarations. Its `#if OS == ]` at column 5 is read at the top level, and its branch, now found by indentation, ends at its own `}`. The body's next lines, `wrong: int = "a string";` and the procedure's `}`, are then read: +2 messages. Main skipped them only by passing everything to the next column-1 declaration. These are the deleted `{`'s own knock-ons; Review Focus 5.
- **Variants tried and dropped:**
  - **B: #277's path matched by braces.** Its given-up `#if` (`{` on the line) went to its branch's `}` (`branch_close`) instead of `skip_to_next_declaration`. That fixes #356, but 73 inputs got more messages than with A (76 more than main).
    - Most came from a `{` that the condition read as a literal's (`#if OS == . {` reads `. {` as `.{`), so the `{` header_brace found wasn't the branch's.
    - Others came from `struct_col1_if` and `if_condition_recovery.rig`'s mutants.

    Decision 8.
  - **A `}` closing the header's line after anything.** In the `NO_BRACE` case, any `}` ending the header's line was taken as the branch's. Two mutants got one more message each (`#if OS == .}` newline `WINDOWS {`, `#if return; true }` newline `{ T :: 1; }`): the `{` typed on the next line was then a stray declaration. Requiring a `;` or a `}` right before it (`#if A X :: 1; }`) removed both (Decision 5).

## Decisions

1. **A top-level `#if` whose branch's `{` is missing is given up whole, as #277 gives one up.** This covers the first arm's `{`, an `else #if`'s and an `else`'s. The branch whose `{` is missing and the `else` parts after it aren't read: a mistake inside one is reported once the `{` is there. The arms before an `else` whose `{` is missing were read already, and their errors are reported. This is #277's settled rule (its "Settled by the maintainer" 1), applied to the brace.
2. **The branch is found by indentation** (`branch_close`).
   - `col` is the column the line holding the chain's first `#if` begins at, for an `else`'s or an `else #if`'s branch too, as spec 9.2 says (review round 6: it was the `else`'s own line's, which only differed with lines indented between the two columns, and gave the recovery's messages there).
   - From the header's end, the first line decides the style: right of `col` is indented, at `col` is unindented (C's `#ifdef`).
   - Indented: the branch is the lines right of `col`, and a line at `col` that isn't a `}` ends the search with nothing found. Unindented: every line at or right of `col` is the branch's.
   - In both styles, a line left of `col` ends the search (a `}` there is the branch around the `#if`'s), and so does the end of the file.
   - The close is the first `}` that none of the branch's tokens opens, at a line's start or mid-line.
   - Brace counting only: no rule for groups or literals, since the branch's tokens are skipped.
3. **The limit: without that `}`, the recovery is main's.** A missing `{` and a missing `}` never take the declarations after the `#if` when the branch is indented. The first line back at the `#if`'s column stops the search.

   An unindented branch has no such stop. It runs to the first stray `}` anywhere after it, or, with none, the recovery is main's (Review Focus 1).
4. **The else parts go with it** (`if_chain_end`).
   - After the close, `else {` is matched by its braces. If it is never closed, it runs to the end of the file, as an unclosed branch does on main (`expected '}'` there).
   - `else #if ...` finds its `{` on its line: the first one outside parentheses and brackets, not after a `.`. Without one, a condition going on to later lines has it at the end of one of them, before a `;`, a `}` or a line starting a declaration (`condition_brace_after_line`, review round 3). Without that either, its branch is found as in Decision 2.
   - `else` followed by neither is found as in Decision 2 too.
   - A `{` on the `}`'s line right after it is an else whose `else` was forgotten.
   - A missing `{` whose branch has no `}` gives -1, and the recovery is main's.
5. **A `}` on the header's own line closes the branch too**, as the body's rule takes `if n > 2 return 1; }` (spec 9.2). That is when `header_brace` says `NO_BRACE` and the line's first unopened `}` comes after a `;` or a `}`, after the token the header failed at, and ends the line or is followed by `else` (`#if A X :: 1; } else { X :: 2; }`).

   Any other `NO_BRACE` keeps main's reading: #326's stray `#if N :: 5;`, and `#if OS == .}`.
6. **A `}` too many** (`closed_too_early`) is checked for an `#if` at a file's top level, or in a branch right of the column the line of that branch's `#if` begins at (`p->branch_column`, set by `parse_top_level_block`). An `#if` in a branch in that branch's `#if`'s column isn't checked: it may be unindented, as C's `#ifdef` is written, and the `}` after its indented lines is then the branch's around it. A nested `#if`'s `}` too many is so said at the `}` added, and the outer `#if` read on (review round 1). In a branch, a `}` in the `#if`'s column can still be the branch's around it, its braces indented with its lines (`#if A {`, `    #if B {`, `        X :: 1;`, `        }`, `    }`), so the `}` too many is taken only when the `}`s after the later `}` and its `else` parts still close every branch around the `#if` (`closes_branches_after`, `p->branches` of them, none at a file's top level), the lines up to the innermost one's `}` still indented as that branch's (right of `p->branch_column`, or at it for an `#if` in that column; review round 3: a stray `}` further down the file isn't the branch's); a `{` missing's close is checked so too (`missing_brace_end`), and without them the recovery is main's (review round 2). When an `else` part's `}` after the later `}` isn't found, the `#if` is given up from the chain on as any declaration is (`p->if_end` -1).
   - The branches before the `}` too many were read, and their errors reported (then the new message is left out); only the lines after it, up to the later `}`, and the `else` parts after that aren't read.
   - After its chain ends, `branch_close` runs in its `extra` mode: lines right of `col`, then a `}` that begins a line at `col`.
   - The `#if` must not be one in column 1 that ended a body, a struct's fields or an enum's members whose `}` is missing (`p->resumed_at`, the token the top level last resumed at after `p->resume`): the `}` after its lines is theirs (Review Focus 3). Nor one the recovery after a declaration's error resumed at where the declaration failed (`f :: () -> int` then the `#if`) or inside braces it left open (`f :: (a: int {`): the `}` after its lines may be the declaration's, and the messages are main's (review round 5). Review round 6 widens this to any `#if` the skipping after a declaration's error resumed at: after `S :: struct` with its `{` missing, its fields indented and a column-1 `#if` among them, the struct's `}` was said to be the `#if`'s `}` too many. Review round 7 narrows it back to where the declaration may still be: where it failed, inside braces it left open, or after the declaration ran over lines (a token after its first beginning a line: the struct's fields, or `E :: enum` then `A;`, `A` read as its type, which round 5 missed); an `#if` after a declaration that failed on its only line (`X :: 1 +;`, `x: int = 1 2;`, a `#load` with no string) is checked again, as round 5 had it, since round 6 gave those main's three messages. A declaration broken over lines (`X :: 1 +` then `    2 3;`) keeps main's messages.
   - The `#if` must not be a one-line `#if` followed directly by a `}`: either lines came between (a token after the chain beginning a line, not just more on the `#if`'s line), or the chain's last `}` began a line right of `col`. That keeps #355's `#if A { b: int; }` then the struct's `}` as main has it.
   - Then the chain's last `}` (`p->next - 1`, the one that closed it early) is `'}' closes the #if's branch, but more of it follows, up to the '}' at PATH:L:C`, PATH:L:C that later `}`'s place (`p->diag->files[pos.file].path`, as the checker's `already declared at PATH:L:C` writes it), unless the `#if` reported an error already. The later `}` says nothing. The `#if` is given up whole up to the later `}` and its `else` parts. (Settled by the maintainer 1; the wording keeps the maintainer's suggestion, with the house's PATH:L:C for a place and "up to" saying what that `}` is.)
7. **How it travels.**
   - `parse_if_directive` sets `p->if_end` (the token after the given-up chain) and `p->if_given_up`.
   - `parse_top_level_declaration` reads and clears both, skips `declaration_after_stray_tokens` (`if_given_up`), and in the give-up path moves `p->next` to `if_end` instead of calling `skip_to_next_declaration`.
   - A `#load` passed over sets `lost_a_file`, as `resume_after_stray_tokens` does. So does the `#if`, as on main.
8. **#356 is not folded in.** Variant B (Fuzzing) fixes it but adds more knock-ons than it removes, because #277's `{` on the line is sometimes a literal's. #356 stays open.

## Review Focus

1. **An unindented branch with no `}` of its own takes everything up to a stray `}` later in the file.** One message, and the declarations in between are given up. A reasonable person would expect the `}` to belong to a nearby mistake, not to this `#if`. Pinned by the unit row `"#if A\nX :: 1;\nmain :: () {}\n}\nM :: 2;\n"`. That needs two mistakes, so it is accepted; the indented style never does it.
2. **A valid `#if` followed by indented top-level declarations, then a `}` in its column, is given up** (Decision 6). The real mistake may be in those declarations: `    f :: ()` with its `{` missing. The message is then at the `#if`'s own `}`, naming the later `}`, not at `f`. Pinned by the unit row `"#if A { X :: 1; }\n    f :: ()\n        x := 1;\n}\n..."` (`1:17: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:4:1`). Top-level declarations indented right after an `#if` are what a `}` too many leaves, so that reading is kept.
3. **#355's struct with more fields after its column-1 `#if`** (`#if A { b: int; }`, then `    c: int;`, then `}`), and a procedure's body ended the same way by a column-1 `#if` declaring a procedure (review round 4). That `#if` ended a body, a struct's fields or an enum's members whose `}` is missing (`expected '}'` at the `#if`, `p->resumed_at`), so it isn't checked for a `}` too many: the `}` after its lines is theirs, and the messages, the `#if` kept and `lost_a_file` unset, are main's (unit rows `"S :: struct {..."` and `"f :: () {\n    x := 1;\n#if A {..."`). #355's fix would make the struct own both. A real `}` too many in such an `#if` is then main's recovery too, but that needs two mistakes.
4. **A `}` left of the `#if`'s column closes the branch around it.** An inner `#if B` whose `{` is missing, inside `#if A {`, never takes A's `}` when indented. Unindented nesting can take it. Pinned by the unit rows with `#if A {\n    #if B` (indented: B given up, N read) and `"#if A {\n    #if B\n    X :: 1;\n}\nN :: 2;\n"`.
5. **A procedure whose `{` is missing, its body's `#if` read at the top level.** The `#if`'s branch is now found by indentation, so the body's lines after it are read, and may say more (the fuzz's 2 mutants). Pinned by the `body_recovery_if_directive` suite file staying unchanged. The `{`-deleted mutant isn't a test: it is the deleted `{`'s own knock-on.

---

### Task 1: An #if's missing '{' or extra '}' is one mistake

**Files:**
- Modify: `src/parser.cpp`:
  - `struct Parser` (`:124-127` and the initializer `:5488-5489`);
  - new helpers before the `if_directive` comment (`:1890-1892`);
  - `parse_if_directive` (`:1934-1979`) and its comment (`:1892-1933`);
  - `parse_top_level_declaration` (`:5290-5291`, `:5309`, `:5352-5360`);
  - the file header comment (`:16-19`).
- Modify: `src/parser.h` (`:535-542`, the `#if` paragraph).
- Modify: `docs/rig-spec.md` (4.9 `:2271`, 9.2 `:5471`).
- Create: `tests/errors/if_missing_brace.rig`, `tests/errors/if_missing_brace.err`.
- Test: `tests/unit/test_parser.cpp` (a new TEST right after `if_condition_with_a_declaration_is_one_mistake`, which ends at `:4061`).

**Interfaces:**
- Consumes: `header_brace(Parser *, bool) -> s64` with `BRACE_MISSING`/`NO_BRACE`, `if_hides_block_declaration(Parser *) -> bool`, `begins_line`, `is_directive`, `diag_error`.
- Produces:
  - `Parser.if_end` (`s64`, -1 when unset);
  - `static s32 line_column(Parser *p, s64 i)`;
  - `static s64 after_block(Parser *p, s64 open)`;
  - `static s64 branch_close(Parser *p, s64 from, s32 col, bool extra)`;
  - `static s64 missing_brace_close(Parser *p, s64 brace, s32 col)`;
  - `static s64 if_chain_end(Parser *p, s64 i, s32 col)`;
  - `static bool closed_too_early(Parser *p, s64 if_at, s64 said)`.

- [x] **Step 1: Write the failing unit test**

In `tests/unit/test_parser.cpp`, right after `TEST(if_condition_with_a_declaration_is_one_mistake)`:

```cpp
TEST(if_missing_brace_is_one_mistake) {
    // A top-level #if whose branch's '{' is missing (issue #362) is one
    // mistake, said once: its branch is the lines right of the #if's line's
    // column, or every line when its first one isn't (unindented, as C's
    // #ifdef is written), up to the first '}' none of them opens; the #if is
    // given up whole there, its else parts with it, and it might have
    // declared any name (Ast_File.lost_a_file). An else's '{' missing is the
    // same. A '}' too many in a branch, which closes the #if early, is one
    // mistake too, when the lines after it are right of the #if's column up
    // to a '}' in that column: said at the '}' too many, naming that later
    // one. With no such '}', the recovery is as before.
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
        bool lost;
    };
    Case cases[] = {
        {"#if A\n    X :: 1;\n    f :: () {}\n} else {\n    X :: 2;\n    f :: () {}\n}\nmain :: () {}\n",
         "2:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\nX :: 1;\nf :: () {}\n} else {\nX :: 2;\nf :: () {}\n}\nmain :: () {}\n",
         "2:1: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n}\nN :: 2;\n", "2:5: expected '{', found identifier 'X'\n", "(broken)\n(const N (int 2))\n",
         true},
        {"#if A ||\n    B\n    X :: 1;\n}\nmain :: () {}\n", "3:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A = 1\n    X :: 1;\n}\nmain :: () {}\n", "1:7: expected '{', found '='\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n} else #if B\n    X :: 2;\n} else {\n    X :: 3;\n}\nmain :: () {}\n",
         "4:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n} else\n    X :: 2;\n    Y :: 2;\n}\nmain :: () {}\n",
         "4:5: expected '{', found identifier 'X'\n", "(broken)\n(proc main (params) (block))\n", true},
        {"#if A\n    X :: 1;\n} {\n    X :: 2;\n}\nmain :: () {}\n", "2:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    #if B\n        X :: 1;\n    }\n    N :: 2;\n}\n", "3:9: expected '{', found identifier 'X'\n",
         "(#if (name A) (block (broken) (const N (int 2))))\n", true},
        // A '}' on the #if's own line closes the branch too.
        {"#if A X :: 1; } else { X :: 2; }\nmain :: () {}\n", "1:7: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // With no '}' before a line at the #if's column, the recovery is as
        // before: it doesn't take the declarations after the #if.
        {"#if A\n    X :: 1;\nmain :: () {}\nM :: 2;\n", "2:5: expected '{', found identifier 'X'\n",
         "(broken)\n(proc main (params) (block))\n(const M (int 2))\n", true},
        // Unindented, every line is the branch's up to a '}' none of them
        // opens: a stray one later takes what comes before it.
        {"#if A\nX :: 1;\nmain :: () {}\n}\nM :: 2;\n", "2:1: expected '{', found identifier 'X'\n",
         "(broken)\n(const M (int 2))\n", true},
        // A '}' left of the #if's column is the branch's around it.
        {"#if A {\n    #if B\n    X :: 1;\n}\nN :: 2;\n", "3:5: expected '{', found identifier 'X'\n",
         "(#if (name A) (block (broken)))\n(const N (int 2))\n", true},
        // A '}' too many: said at it, the '}' that closed the branch while
        // lines of the branch follow, naming the '}' in the #if's column.
        {"#if A {\n    X :: 1;\n}\n    Y :: 1;\n} else {\n    X :: 2;\n    Y :: 2;\n}\nmain :: () {}\n",
         "3:1: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:5:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        {"#if A {\n    X :: 1;\n    }\n} else {\n    X :: 2;\n}\nmain :: () {}\n",
         "3:5: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:4:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // A branch's own error said, the '}' it closed the branch at too
        // early says nothing more.
        {"#if A {\n    X :: } 1;\n    Y :: 1;\n}\nmain :: () {}\n", "2:10: expected an expression, found '}'\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // A '}' right after a one-line #if is no branch's: the #if is kept.
        {"#if A { X :: 1; }\n}\nmain :: () {}\n", "2:1: expected identifier, found '}'\n",
         "(#if (name A) (block (const X (int 1))))\n(broken)\n(proc main (params) (block))\n", false},
        // Indented declarations after an #if up to a '}' in its column were
        // its branch's, whatever they hold: the #if's '}' was one too many.
        {"#if A { X :: 1; }\n    f :: ()\n        x := 1;\n}\nmain :: () {}\n",
         "1:17: '}' closes the #if's branch, but more of it follows, up to the '}' at test.rig:4:1\n",
         "(broken)\n(proc main (params) (block))\n", true},
        // Indented declarations after an #if, with no '}' after them, are the
        // top level's.
        {"#if A { X :: 1; }\n    Y :: 1;\nmain :: () {}\n", "",
         "(#if (name A) (block (const X (int 1))))\n(const Y (int 1))\n(proc main (params) (block))\n", false},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        Token_List *list = src(cases[i].text);
        Ast_File *file = parse(list->tokens, &a, &list->diag);
        CHECK_STR(messages(&a, &list->diag), cases[i].errors);
        CHECK_STR(ast_dump(&a, file), cases[i].dump);
        CHECK_EQ(file->lost_a_file, cases[i].lost);
        token_list_free(list);
    }
    // Nothing the #if might have declared is unknown, nor does the other
    // branch's declaration clash with the first's.
    CHECK_STR(check_source(&a, "#if A\n    X :: 1;\n} else {\n    X :: 2;\n}\nmain :: () { a := X; }\n"),
              "2:5: expected '{', found identifier 'X'\n");
    // In a body the #if's missing '{' was already one mistake
    // (statement_end): its block is the lines right of it, to its '}'.
    String errors;
    CHECK_STR(body_dump(&a, "#if A\n        x := 1;\n    } else {\n        x := 2;\n    }\n    y := x;", &errors),
              "(block (error (might_declare)) (var y _ (name x)))");
    CHECK_STR(errors, "3:9: expected '{', found identifier 'x'\n");
    arena_free(&a);
}
```

The prototype, with the new message of Step 4's `closed_too_early`, printed every expected value above (the pre-implementation check built it in a scratch clone and ran this test). Of the existing tests, `parse_if_directive_errors`, `if_condition_with_a_declaration_is_one_mistake` and `a_name_a_failed_declaration_read_is_not_a_fresh_start` pass unchanged.

- [x] **Step 2: Write the failing error test**

`tests/errors/if_missing_brace.rig`:

```rig
// An #if whose '{' is missing (issue #362) is one mistake, said once. Its
// branch is the lines right of the #if's column, or, written unindented as
// C's #ifdef is, every line, up to the '}' that closes it; the #if is given
// up whole, its else parts with it, as one whose condition has an error is
// (issue #277), so the other branch's declarations don't become the
// program's: CRC's #run calls no crc32. A '}' too many in a branch, which
// closes it early, is one mistake too: the lines right of the #if after it,
// up to a '}' in the #if's column, were the branch's, and the #if is given
// up whole. No name a given-up #if might have declared is unknown.
#if OS == .WINDOWS
    crc :: #system_library "ntdll";
    crc32 :: (crc: u32, data: *u8, n: u32) -> u32 #foreign crc "RtlComputeCrc32";
} else {
    crc :: #system_library "z";
    crc32 :: (crc: u64, data: *u8, n: u32) -> u64 #foreign crc;
}
CRC :: #run crc32(0, "hello", 5);

#if OS == .LINUX
A :: 1;
f :: () {}
} else {
A :: 2;
f :: () {}
}

#if OS == .WINDOWS {
    B :: 1;
} else #if OS == .LINUX
    B :: 2;
} else {
    B :: 3;
}

#if OS == .WINDOWS {
    C :: 1;
} else
    C :: 2;
}

#if OS == .LINUX {
    #if OS == .WINDOWS
        D :: 1;
    }
    E :: 1;
}

#if OS == .WINDOWS {
    F :: 1;
}
    G :: 1;
} else {
    F :: 2;
    G :: 2;
}

#if OS == .WINDOWS {
    H :: 1;
    }
} else {
    H :: 2;
}

main :: () {
    #if OS == .WINDOWS
        x := 1;
    } else {
        x := 2;
    }
    n := x + A + B + C + D + E + F + G + H + CRC;
    f();
    wrong: int = "a string";
}
```

`tests/errors/if_missing_brace.err` holds exactly this, with LF line endings. It is what the prototype, with the new message, printed under both `rig check` and `rig build`, which are identical (`bin/run-tests --only if_missing_brace` passed its 5 with it). Every message is the parser's, or a type error outside the `#if`s, so it is the same on Linux.

```text
tests/errors/if_missing_brace.rig:11:5: error: expected '{', found identifier 'crc'
        crc :: #system_library "ntdll";
        ^
tests/errors/if_missing_brace.rig:20:1: error: expected '{', found identifier 'A'
    A :: 1;
    ^
tests/errors/if_missing_brace.rig:30:5: error: expected '{', found identifier 'B'
        B :: 2;
        ^
tests/errors/if_missing_brace.rig:38:5: error: expected '{', found identifier 'C'
        C :: 2;
        ^
tests/errors/if_missing_brace.rig:43:9: error: expected '{', found identifier 'D'
            D :: 1;
            ^
tests/errors/if_missing_brace.rig:50:1: error: '}' closes the #if's branch, but more of it follows, up to the '}' at tests/errors/if_missing_brace.rig:52:1
    }
    ^
tests/errors/if_missing_brace.rig:59:5: error: '}' closes the #if's branch, but more of it follows, up to the '}' at tests/errors/if_missing_brace.rig:60:1
        }
        ^
tests/errors/if_missing_brace.rig:66:9: error: expected '{', found identifier 'x'
            x := 1;
            ^
tests/errors/if_missing_brace.rig:72:18: error: a value of type 'string' doesn't convert to 'int' implicitly
        wrong: int = "a string";
                     ^
```

What the output shows:
- One message per mistake: seven `#if`s and the body's. The two `}` too many are said at themselves (50:1, and the indented 59:5), naming the `}` of the `} else {` after them, which says nothing.
- No `already declared`, no `unknown identifier` (for `A` to `H`, `CRC`, `f`), and no `#run failed` at `rig build`.
- `wrong` is reported, so `main` is read to its end.

- [x] **Step 3: Build and run both to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe if_missing_brace_is_one_mistake`.
Expected: FAIL. On the first row `messages` gets more lines after the first: `4:1: expected identifier, found '}'` and `7:1: expected identifier, found '}'`. The dump holds the branches' declarations. The `}`-too-many rows get their branches' declarations as top-level entries.

Run: `bin\run-tests.exe --only if_missing_brace`.
Expected: `FAIL tests/errors/if_missing_brace` and the `rig check` ones. Main prints 24 messages for this file.

- [x] **Step 4: Implement in `src/parser.cpp`**

1. **`struct Parser`:** after `if_given_up` (`:127`) add `s64 if_end;`. Its comment: the token after a top-level `#if` given up whole whose branch's `{` is missing, or that has a `}` too many (`parse_if_directive`), where `parse_top_level_declaration` resumes; -1 otherwise. Append `-1` to `parse_into`'s initializer (`:5489`).

2. **Helpers**, after `static Ast_Block *parse_top_level_block(Parser *p);` (`:1890`), each with a comment in the file's style:
   - `line_column(p, i)`: walk back to the first token of i's line (`begins_line`) and return its `pos.col`.
   - `after_block(p, open)`: the token after the `}` matching the `{` at `open`, counting braces; the `TOKEN_EOF` index if none.
   - `branch_close`, an algorithm the signature doesn't settle:
     ```cpp
     static s64 branch_close(Parser *p, s64 from, s32 col, bool extra) {
         s64 depth = 0;
         bool first_line = true;
         bool unindented = false;
         for (s64 i = from;; i++) {
             Token *t = &p->tokens[i];
             if (t->kind == TOKEN_EOF) return -1;
             if (depth == 0 && begins_line(p, i)) {
                 if (t->kind == TOKEN_RBRACE) {
                     if (t->pos.col < col || (extra && t->pos.col != col)) return -1;
                     return i;
                 }
                 if (t->pos.col < col) return -1;
                 if (t->pos.col == col) {
                     if (first_line && !extra) unindented = true;
                     if (!unindented) return -1;
                 }
                 first_line = false;
             } else if (depth == 0 && t->kind == TOKEN_RBRACE && !extra) {
                 return i;
             }
             if (t->kind == TOKEN_LBRACE) depth++;
             if (t->kind == TOKEN_RBRACE && depth > 0) depth--;
         }
     }
     ```
   - `missing_brace_close(p, brace, col)`: `branch_close(p, p->next, col, false)`, but when `brace == NO_BRACE` the result counts only if all of these hold (Decision 5); otherwise -1:
     - it is on `p->next`'s line;
     - it is at least two tokens after `p->next`;
     - the token before it is a `;` or a `}`;
     - the token after it begins a line, or is `else` or `TOKEN_EOF`.
   - `if_chain_end(p, i, col)`, `i` being the token after a branch's `}`. Loop:
     - a `{` that doesn't begin its line: `i = after_block(p, i)`, continue;
     - not `else`: return `i`;
     - otherwise step past the `else`:
       - `#if`: look for its `{` on its line, the first outside parentheses and brackets and not after a `.`. Found: `i = after_block(...)`. Not found: `close = branch_close(p, first token of the next line, col, false)`, `-1` → return -1, else `i = close + 1`.
       - `{`: `i = after_block(p, i)`.
       - anything else: `close = branch_close(p, i, col, false)`, `-1` → return -1, else `i = close + 1`.
   - `closed_too_early(p, if_at, said)`, Decision 6:
     ```cpp
     s32 col = line_column(p, if_at);
     s64 stray = branch_close(p, p->next, col, true);
     if (stray < 0) return false;
     s64 last = p->next - 1;  // the chain's last '}'
     if (stray == p->next && !(begins_line(p, last) && p->tokens[last].pos.col > col)) return false;
     if (p->diag->messages.count == said) {
         // Said at the '}' too many, naming the one meant to close the #if.
         Position at = p->tokens[stray].pos;
         diag_error(p->diag, p->tokens[last].pos,
                    "'}' closes the #if's branch, but more of it follows, up to the '}' at " STR_FMT ":%d:%d",
                    STR_ARG(p->diag->files[at.file].path), at.line, at.col);
     }
     s64 end = if_chain_end(p, stray + 1, col);
     p->if_end = end >= 0 ? end : stray + 1;
     p->if_given_up = true;
     return true;
     ```

3. **`parse_if_directive`:**
   - At its start: `s64 first_at = p->next;` and `s64 said = p->diag->messages.count;`. Before the loop: `s64 else_at = -1;`. At the top of the loop, before `advance`: `s64 directive_at = p->next;`.
   - Broken header, top level (`:1952-1953`): keep `p->if_given_up = brace >= 0 && !if_hides_block_declaration(p);`, then add:
     ```cpp
     if (brace < 0 && !if_hides_block_declaration(p)) {
         s32 col = line_column(p, directive_at);
         s64 close = missing_brace_close(p, brace, col);
         if (close >= 0) p->if_end = if_chain_end(p, close + 1, col);
         p->if_given_up = p->if_end >= 0;
     }
     ```
   - After the then block (`:1963`): when no `else` follows, `if (top_level && p->branches == 0 && closed_too_early(p, first_at, said)) return nullptr;` before `return finish_arms(p, first);`. Set `else_at = p->next;` right before the `advance` that takes the `else`.
   - After the body-only `else`-without-`{` check (`:1972-1976`), add the top level's:
     - `error_expected_or_load(p, token_kind_name(TOKEN_LBRACE));`
     - `s64 brace = header_brace(p);`
     - `col = line_column(p, else_at)`;
     - when `brace < 0`, `missing_brace_close` then `if_chain_end` as above;
     - `p->if_given_up = p->if_end >= 0; return nullptr;`.

     The message is the one `parse_top_level_block`'s `expect` printed.
   - Final else block (`:1977-1978`): return null when it failed; otherwise apply `closed_too_early` as above, then `finish_arms`.
   - Comment (`:1892-1933`): add a paragraph with Decisions 1-6.

4. **`parse_top_level_declaration`:**
   - After reading `if_given_up` (`:5290-5291`): `s64 if_end = p->if_end; p->if_end = -1;`. `:5309` stays: `if_given_up` is set whenever `if_end` is.
   - In the give-up path (`:5359-5360`), replace `skip_to_next_declaration(p, start);` with:
     ```cpp
     if (if_end >= 0) {
         for (s64 k = p->next; k < if_end; k++) {
             if (is_load_or_import(&p->tokens[k])) p->lost_a_file = true;
         }
         p->next = if_end;
     } else {
         skip_to_next_declaration(p, start);
     }
     ```
   - Extend the comment at `:5354-5358`: the `#if` given up up to the end of its chain (`p->if_end`), its `{` missing or a `}` too many.

5. **Comments elsewhere:**
   - `src/parser.cpp:16-19` (file header): a top-level `#if` whose branch's `{` is missing, or with a `}` too many, is given up whole up to the `}` its indentation says closes it, its else parts with it (`parse_if_directive`).
   - `src/parser.h:535-542`: "unless the `#if` is given up for an error in its condition, its branch's `{` on its line" becomes "…on its line, or for its branch's `{` missing, or a `}` too many in a branch".

- [x] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, then each of:
- `bin\unit-tests.exe if_missing_brace`
- `bin\unit-tests.exe if_condition`
- `bin\unit-tests.exe parse_if`
- `bin\unit-tests.exe a_name_a_failed`

Expected: all PASS.

Run: `bin\run-tests.exe --only if_missing_brace`.
Expected: 5 passed. If it fails, regenerate the `.err` with the build, strip `\r`, and compare it with Step 2's text.

- [x] **Step 6: Update the spec, `docs/rig-spec.md`**
   - **4.9, `:2271`:** replace "unless its `#if` was given up for a syntax error in its condition, whose branches aren't parsed" with "unless its `#if` was given up for a syntax error in its condition, its branch's `{` missing or a `}` too many in a branch (section 9.2), whose branches aren't parsed".
   - **9.2, `:5471`:** after the sentence ending "…so a syntax error inside one is reported once the condition is fixed." add:

     "So is one whose branch's `{` is missing, `expected '{'` after its condition (or after an `else`), when the `}` meant to close that branch is found. The branch is the lines after the header right of the column the `#if`'s line begins at, or every line when the first of them isn't right of it, as C's `#ifdef` is written. It ends at the first `}` that none of them opens, and the `else`s after it go with it, a `{` right after that `}` on its line being an `else`'s whose `else` was forgotten. A `}` on the header's own line after a `;` or a `}` (`#if OS == .WINDOWS X :: 1; }`) closes it too. With no such `}` before a line left of that column, before a line at it once one right of it came, or before the end of the file, the `#if` is given up as any declaration is. A `}` too many in a branch of an `#if` at a file's top level closes the `#if` early. When lines right of its column follow it (or its last `}` was right of its column) up to a `}` beginning a line at its column, the `}` that closed it is `'}' closes the #if's branch, but more of it follows, up to the '}' at PATH:L:C`, naming that later `}`, which says nothing (unless the `#if` reported an error already, its one message), and the `#if` is given up whole, up to the later `}` and its `else`s."
   - **9.2, its last sentence:** "unless its `#if` was given up for a syntax error in its condition" gains ", its branch's `{` missing or a `}` too many" (done in the implementation: that sentence says the same as 4.9's).

- [x] **Step 7: Run every test**

Run: `bin\unit-tests.exe`.
Expected: all pass, 2165 with the new test (on the prototype's scratch copy, 2160 passed and the same 5 environment-bound failures as main).

Run: `bin\run-tests.exe`.
Expected: 0 failed. That covers the spec examples and every existing `tests/errors/*.err`, unchanged.

Linux, in WSL's `~/rig-wt/362` (after pushing and `git pull --ff-only` there), driven by a stdin heredoc with `RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux` exported: `./build.sh && bin/unit-tests && bin/run-tests`. Expected: the same, and the new `.err` unchanged.

- [x] **Step 8: Commit**

```bash
git add src/parser.cpp src/parser.h docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/if_missing_brace.rig tests/errors/if_missing_brace.err docs/superpowers/plans/2026-12-20-if-missing-brace.md
git commit -m "A top-level #if missing its '{' is one error (#362)"
```

## Related issues

- **#353** (init statements in a body's `if`/`while`/`for` headers): not fixed, not changed. It is body recovery; this plan touches only the top level.
- **#354** (a body's `#if` with its keyword deleted): not fixed, not changed, for the same reason.
- **#355** (a column-1 `#if` among a struct's fields; the struct's `}` is a second error): not fixed, not changed. Its issue's shape gives the same messages and keeps the `#if`; with more fields after the `#if` (`    c: int;` then `}`) too, since an `#if` that ended a struct isn't checked for a `}` too many (Review Focus 3).
- **#356** (a column-1 procedure in a given-up `#if`'s unindented branch): not fixed, not changed (Decision 8). The variant that fixes it was measured worse.

## Follow-ups (pre-existing, same on main and with the fix, found by the fuzz)

1. **A branch's `}` deleted before its `else`** (filed as #365) (`} else {` to ` else {`): `expected identifier, found 'else'` and `expected '}'` at the end of the file. The rest of the file is the then branch's. A top-level declaration that starts with `else` inside a branch could be taken as that branch's `}` forgotten, as the body's rule takes an `else` in an `if`'s block (spec 9.2).
2. **The locale crash** (`tests/errors/locale_run_float_message.rig` with a `}` inserted in its `#if`'s header): compile-time C code given a bad argument, #326's unfiled "crash 4".

## Settled by the maintainer

1. **A `}` too many is reported at the `}` that was really added, with a new message**, not with main's `expected identifier, found '}'` at the later, correct-looking `}`. The stray `}` is the one that closed the branch while more of its lines (indented like the branch) follow. Suggested wording, to settle in the house style: `'}' closes the #if's branch, but more of it follows (the '}' at L:C)`, where L:C is the later `}` in the `#if`'s column. That later `}` then says nothing. The Global Constraint "messages don't change" is relaxed for this shape only. The implementer folds this into Task 1 (Decisions, the error test's .err, the unit test, and a spec 9.2 sentence if the spec lists recovery messages).

   Folded in by the pre-implementation check: the wording is `'}' closes the #if's branch, but more of it follows, up to the '}' at PATH:L:C` (the house's PATH:L:C, as `already declared at PATH:L:C`), at the chain's last `}`. Goal, Architecture, Global Constraints, Fact table, Decision 6, Review Focus 2, Step 1's rows, Step 2's `.err`, Step 4's `closed_too_early` and Step 6's spec sentence say so. A scratch build of the prototype with that change passed Step 1's test, the related unit tests and `bin/run-tests --only if_missing_brace` (5).
