# Stray-token recovery crash (`l:W::`), Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig check`, `rig build` and `rig lsp-check` stop crashing with `src\parser.cpp:5105: internal compiler error: assertion failed: p->next <= resume` (issue #322). A '::' after a top-level global's type or value (`l:W::`, `x := W :: 5;`) is one syntax error at the '::', the global keeping its name. A `#run` or an `#if` in front of a declaration on its line (`#run g :: () {}`) is a stray directive, and the declaration after it is read whole.

**Architecture:** One function decides which tokens were stray: `declaration_after_stray_tokens` (`src/parser.cpp`). Today it returns the first `IDENT '::'` on the failed declaration's line, even one the failed attempt already read. It learns which of those the attempt owned. A name a failed global read as its type or value is the global's, and the search goes on past it. A name a `#run`'s or an `#if`'s expression read is a declaration behind a stray directive, and the recovery goes back to it. The assertion in `parse_top_level_declaration` says the same. One task, in the parser only; messages keep their words.

**Tech Stack:** C++ (unity build), unit tests (`tests/unit/test_parser.cpp`), error tests (`tests/errors`), which the runner also checks with `rig check`, `unit-tests --names` and `rig lsp-check` (trusted and untrusted).

**Spec:** Issue #322 (`gh issue view 322 </dev/null`) and `docs/rig-spec.md` 9.2 (`:5440`): "the compiler gives up on the declaration it was in and goes on at the next one ... The declaration given up on keeps its name when the text still looks like a declaration of it, and nothing more is reported about it or its uses, so one mistake gives one message." Also 7.13 (`:4910`): "later on a line after stray tokens it is still read". The spec's words don't change: it never promised a crash, and the fix makes the parser do what 9.2 says.

## Global Constraints

- **Base:** `main` at `fb8caab6`. Every line number below was checked there.
  - Branch `issue/322-stray-token-crash`, worktree `C:\dev\rig-wt\322` (WSL: `~/rig-wt/322`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-11-stray-token-crash.md`.
- **Unchanged:**
  - Every message's words. No new message.
  - Recovery inside bodies (#317's `parse_statements`, `recover_statement`). It already says `expected ';', found '::'` for `main :: () { x: W :: 5; }` (1:19) and doesn't crash.
  - `skip_to_next_declaration`, `parse_load`, `parse_library` and `resume_after_stray_tokens`. `parse_load` and `parse_library` call the search too, but no name they read can be followed by '::' (Fact 5).
  - The spec, README and `site/`.
- **Repository rules:**
  - Comments follow the file's style: what the code does and why, edge cases included.
  - Commits as Nuno Silva, `nuno.levezinho@live.com.pt`. No AI attribution anywhere: no `Co-Authored-By`, no session trailers, no session links.
  - The PR gets the `bug` label (release notes) and milestone `7: Tools`, the issue's. It closes #322.
  - Tests pass on Windows (`build.bat`, `bin\unit-tests.exe`, `bin\run-tests.exe`) and on Linux (WSL clone, `./build.sh`, `bin/unit-tests`, `bin/run-tests`).

## Facts

1. **Where it crashes.** `parse_top_level_declaration` (`src/parser.cpp:5062`). After `parse_declaration` fails with no `p->resume` (`:5096-5116`), it asks `declaration_after_stray_tokens(p, start)` (`:5097`) for a declaration later on the line. If there is one, it asserts `RIG_ASSERT(p->next <= resume)` (`:5105`): "The failed attempt stopped before resume". Then `resume_after_stray_tokens(p, start, resume)` (`:5107`) sets `p->next = resume` (`:4886-4891`). If the failed declaration began `IDENT ':'` or `IDENT ':='`, the caller also adds a broken entry named by it (`:5108-5113`). The assertion came with a23fcb37 (top-level `#if`). The search came with ac5aff3d (stray tokens before a name). 79d02c5d made it pass over `#load`s. The crash is in 0.6.0 too.
2. **The search.** `declaration_after_stray_tokens` (`:4855-4879`) scans the line of token `start` from `start`. It returns -1 at a '(' or '{', and at a '}' inside a top-level `#if`'s branch. It returns the first `IDENT '::'` (or `operator_at`) if that comes after `start`, and -1 if it is at `start` (`:4875-4876`). It never looks at `p->next`, so it can return a name the failed attempt already read.
3. **Why `NAME : TYPE ::` reads past resume.** `l:W::` is the tokens `l : W :: EOF`. `l :` starts a global, `W` is read as its type, and the global fails at the '::' (`expected ';', found '::'`), so `p->next` is 3. The search finds `W ::` at 2 and returns 2. So `p->next` (3) > resume (2), and the assertion fires. The same holds whenever the failed attempt's last token read is a name and its error is at a '::' right after it:
   - a global's type: `x: W ::`, `x: int :: 5;`, `x: W.T :: 5;`, `x: [W :: 5]int;`, in which the array's count reads `W` and the error is `expected ']'`;
   - a global's value: `x := W :: 5;`, `x : int = W :: 5;`;
   - a `#run`'s expression: `#run main :: () {}`, `#run N :: #run f();`, `#run a.b :: 1;`;
   - an `#if`'s condition: `#if main :: () {`, `#if OS == .WINDOWS :: 2; } else {...`, in which the deletion left `.WINDOWS ::`.

   Anything after the '::' (nothing, `;`, `5`, a whole procedure) makes no difference: the crash comes before any of it is read. So the issue's "with nothing after" is the shape an editor sees, not a condition. Inside a top-level `#if`'s branch it crashes the same way (`#if OS == .WINDOWS { l: W :: }`).
4. **What the parser says nearby, today.**
   - `x: W :` gives `1:6: expected ';', found ':'`.
   - `x: W = ` gives `expected an expression, found end of file`.
   - In a body, `main :: () { x: W :: 5; }` gives `1:19: expected ';', found '::'`, once (#317).
   - `counter : int = 1 2; f :: () {}` gives `1:19: expected ';', found integer literal`. The recovery then resumes at `f`, and `counter` keeps a broken entry. This is the case the assertion's comment names.
   - `* W ::` gives `expected identifier, found '*'`. The recovery resumes at `W`, whose own `expected an expression, found end of file` follows. A declaration behind stray tokens is read whole, its own errors too.
5. **The other callers can't hit this.** `parse_load` (`:4343`, stray path `:4376-4382`) and `parse_library` (`:4412`, stray path `:4454-4460`) take this path only after their string was read. They pass `start` = the directive. What they read before `p->next` is the directive, the string, and for `#library` a `, dynamic`, none of them an `IDENT '::'`.
6. **Rewinding is safe for a `#run` or an `#if`.**
   - The parser is token-indexed. `parse_top_level_declaration` sets `p->declaration` for each declaration, and the failed attempt's nodes are dropped.
   - The search stops at any '(' or '{', so the attempt never opened a block, a branch (`p->branches`), a parameter list or a body that set `p->resume`.
   - Its diagnostic, at the '::', stays. `p->lost_a_file`, if it set it, stays set, which is conservative.
7. **Tests that see this.**
   - `tests/runner.cpp` (its header comment): every `tests/errors/NAME.rig` is run through `bin/unit-tests --names` (`:89-104`), `rig build` (`:165`), then `rig check` (from the file and from stdin) and `rig lsp-check` trusted and untrusted (`:731-753`). lsp-check's diagnostics must be the head lines of rig check's.
   - Unit tests of the same recovery: `stray_tokens_before_a_name_are_skipped` (`tests/unit/test_parser.cpp:174`), `a_declaration_inside_a_broken_one_is_not_a_fresh_start` (`:197`) and `parse_load_before_a_declaration_on_its_line` (`:2705`). The first two use `parse_dump()` on token descriptions; the third uses `src()` + `parse()` + `messages()` + `ast_dump()` (`tests/unit/helpers.cpp`) over a local `struct Case` table, the pattern the new test follows.

## Decisions

1. **A name a failed global read is the global's.** When the declaration at `start` begins with a name (`p->tokens[start].kind == TOKEN_IDENT`), an `IDENT '::'` before `p->next` is passed over, and the search goes on along the line. This is the body's answer (Fact 4): one message, `expected ';', found '::'` (`expected ']'` in an array's count), at the '::'. The caller's existing rule gives the global a broken entry, so its uses say nothing.
   - Resuming at `W` instead would declare a constant `W`. That is `'W' is already declared at ...` beside `W :: struct`, and for `l:W::` a second message, `expected an expression`.
   - The search goes on rather than giving up, so `y: W :: 5; f :: () {}` still reads `f`, as `counter : int = 1 2; f :: () {}` does. Giving up (-1) would lose `f`, and every call to it would be `unknown identifier 'f'`.
2. **A name a `#run`'s or an `#if`'s expression read is a declaration behind a stray directive.** When the declaration at `start` begins with anything but a name, the first `IDENT '::'` after `start` is returned even before `p->next`, and the recovery goes back to it.
   - This is what ac5aff3d does for a stray `*` (`* main :: () {}`), and 9.2's "one mistake gives one message": `#run stop :: () -> int {...}` keeps `stop`, so its calls aren't `unknown identifier 'stop'`.
   - Under Decision 1's rule instead, the 60k fuzz found knock-ons on main's own test programs: `unknown type 'Entity'` and every field error after it (`using_fields.rig`), `unknown identifier 'stop'`.
   - As with `* W ::`, the declaration's own errors follow: `#run N :: ;` is `expected ';', found '::'` and then N's `expected an expression, found ';'`.
3. **The assertion stays, as an invariant that holds:** `RIG_ASSERT(p->next <= resume || p->tokens[start].kind != TOKEN_IDENT)`, its comment saying why a directive may have read past the name. `resume > start` still holds (the search returns -1 at `start`), so the top level always moves on.
4. **Where the rule lives:** in `declaration_after_stray_tokens`, which decides what was stray. Its header comment gains both rules. No new function.

## Review Focus

1. **A `#run` or an `#if` whose expression ends a line, the name on the next** (`#run` then `main :: () {}`). The search keeps to `start`'s line, so this is not resumed. It gives `2:6: expected ';', found '::'` and `main` is lost silently, on main and after the fix alike. It doesn't crash and isn't changed here. The test pins only "no crash, one message".
2. **Inside a top-level `#if`'s branch.** `#if OS == .WINDOWS { k: W :: } else { k: W :: }` must give one message per branch, and the search must still stop at the branch's '}' (Fact 2). It is line 15 of the error test. `#if OS == .WINDOWS { #run g :: () {} }` followed by `main :: () { g(); }` was checked by hand while planning: one message, `1:29: expected ';', found '::'`, and no `unknown identifier 'g'`. It is not pinned; pin it in the error test if the reviewer wants it.
3. **A qualified or array type before the '::'** (`x: Basic.T :: 5;`, `counter: [W :: 5]int;`): one message each. In the tests.
4. **The editor's path.** `rig lsp-check` on `l:W::` must answer with an index, not exit 127. The error test is in the runner's lsp-check sweep (Fact 7). Step 5 also runs it by hand on the issue's two-line repro.
5. **A declaration later on the line after a failed global** (`y: W :: 5; f :: () -> int { return 1; }`) is still read: `f()` in main says nothing. In the error test.

---

### Task 1: The recovery owns what the failed declaration read

**Files:**
- Modify: `src/parser.cpp:4855-4879` (`declaration_after_stray_tokens` and its comment), `:5098-5105` (the caller's comment and assertion)
- Test: `tests/unit/test_parser.cpp`, new `TEST(a_name_a_failed_declaration_read_is_not_a_fresh_start)` right after `a_declaration_inside_a_broken_one_is_not_a_fresh_start` (`:197-207`)
- Test: `tests/errors/double_colon_after_a_global.rig` and `.err` (new)

**Interfaces:**
- Consumes: nothing new.
- Produces: no new function. `static s64 declaration_after_stray_tokens(Parser *p, s64 start)` keeps its signature. It now reads `p->next`, which must be where the failed attempt stopped, as it is at all three call sites.

- [ ] **Step 1: Write the failing unit test**

`src()`, `parse()`, `messages()` and `ast_dump()` as in `parse_load_before_a_declaration_on_its_line`, a table of `{text, errors, dump}`:

```cpp
TEST(a_name_a_failed_declaration_read_is_not_a_fresh_start) {
    // (comment: Decisions 1 and 2, in the file's style)
    Arena a = arena_make();
    struct Case {
        const char *text;
        const char *errors;
        const char *dump;
    };
    Case cases[] = {
        {"l:W::\n", "1:4: expected ';', found '::'\n", "(broken l)\n"},
        {"main :: () {}\nx: W ::\n", "2:6: expected ';', found '::'\n", "(proc main (params) (block))\n(broken x)\n"},
        {"x: int :: ;\n", "1:8: expected ';', found '::'\n", "(broken x)\n"},
        {"x := W :: 5;\n", "1:8: expected ';', found '::'\n", "(broken x)\n"},
        {"x: Basic.T :: 5;\n", "1:12: expected ';', found '::'\n", "(broken x)\n"},
        {"x: [W :: 5]int;\n", "1:7: expected ']', found '::'\n", "(broken x)\n"},
        {"y: W :: 5; f :: () {}\n", "1:6: expected ';', found '::'\n", "(broken y)\n(proc f (params) (block))\n"},
        {"#run main :: () {}\n", "1:11: expected ';', found '::'\n", "(proc main (params) (block))\n"},
        {"#if main :: () {}\n", "1:10: expected '{', found '::'\n", "(proc main (params) (block))\n"},
        {"#run N :: ;\n", "1:8: expected ';', found '::'\n1:11: expected an expression, found ';'\n", "(broken N)\n"},
        {"#run\nmain :: () {}\n", "2:6: expected ';', found '::'\n", "(broken)\n"},
    };
    // each: src(), parse(), CHECK_STR(messages(...), errors);
    // CHECK_STR(ast_dump(...), dump); token_list_free(); then arena_free(&a)
}
```

Every line above is what the prototype printed (Windows, release build). The last two cases need a word of explanation:
- `#run N :: ;` is the directive's error and then N's own. N's failed constant keeps its name, as `* N :: ;` does.
- `#run` then `main` on the next line pins Review Focus 1: it doesn't crash, and `main` is lost as it is today.

- [ ] **Step 2: Write the failing error test**

`tests/errors/double_colon_after_a_global.rig`:

```rig
// A '::' after a global's type or value, as an editor sees `l: W ::` while
// it is typed (issue #322), is the global's mistake, said once, at the '::',
// in an #if's branch too. The name before the '::' was read as the global's
// type or value, so the recovery doesn't resume there as at a declaration
// stray tokens hid: the global keeps its name, and its uses say nothing
// more. A declaration later on the line, after what the global read, is
// still read whole.
W :: struct { a: int; }

l: W ::
v: int :: ;
x := W :: 5;
counter: [W :: 5]int;
y: W :: 5; f :: () -> int { return 1; }
#if OS == .WINDOWS { k: W :: } else { k: W :: }

// A #run or an #if in front of a declaration reads its name as an
// expression, then stops at the '::': it was a stray directive, as a stray
// '*' would be, and the declaration is read whole, from its name.
#run g :: () -> int { return 2; }
#if h :: () -> int { return 3; }

main :: () {
    n := f() + g() + h();
    m := l.a + v + x.a + y.a + counter[0] + k.a;
}
```

`tests/errors/double_colon_after_a_global.err` holds exactly this, as the prototype printed it, with `\n` line endings (a `.err` written from Windows' stderr has `\r\n`; convert it):

```text
tests/errors/double_colon_after_a_global.rig:10:6: error: expected ';', found '::'
    l: W ::
         ^
tests/errors/double_colon_after_a_global.rig:11:8: error: expected ';', found '::'
    v: int :: ;
           ^
tests/errors/double_colon_after_a_global.rig:12:8: error: expected ';', found '::'
    x := W :: 5;
           ^
tests/errors/double_colon_after_a_global.rig:13:13: error: expected ']', found '::'
    counter: [W :: 5]int;
                ^
tests/errors/double_colon_after_a_global.rig:14:6: error: expected ';', found '::'
    y: W :: 5; f :: () -> int { return 1; }
         ^
tests/errors/double_colon_after_a_global.rig:15:27: error: expected ';', found '::'
    #if OS == .WINDOWS { k: W :: } else { k: W :: }
                              ^
tests/errors/double_colon_after_a_global.rig:15:44: error: expected ';', found '::'
    #if OS == .WINDOWS { k: W :: } else { k: W :: }
                                               ^
tests/errors/double_colon_after_a_global.rig:20:8: error: expected ';', found '::'
    #run g :: () -> int { return 2; }
           ^
tests/errors/double_colon_after_a_global.rig:21:7: error: expected '{', found '::'
    #if h :: () -> int { return 3; }
          ^
```

Each branch reports its own error: 4.9 says "A branch not taken is parsed and nothing more. Its syntax errors are reported (section 9.2)" (`docs/rig-spec.md:2271`). There is no `unknown identifier`, no `a procedure called 'main' is needed` and no `already declared`. That shows each global kept its name and `f`, `g` and `h` were read whole.

- [ ] **Step 3: Run both to verify they fail**

Run: `build.bat` then `bin\unit-tests.exe a_name_a_failed_declaration_read`
Expected: FAIL. The run stops at `src\parser.cpp:5105: internal compiler error: assertion failed: p->next <= resume` on the first case: a RIG_ASSERT aborts the process.

Run: `bin\rig.exe check tests\errors\double_colon_after_a_global.rig`
Expected: the same internal compiler error, exit 127.

- [ ] **Step 4: Implement the rule in `declaration_after_stray_tokens`**

Replace the two returns at `:4875-4876` with one test for "`IDENT '::'` or `operator_at`":
- at `start`: return -1, as now;
- before `p->next` and `p->tokens[start].kind == TOKEN_IDENT`: pass over it and go on (Decision 1);
- otherwise: return it (Decision 2).

Rewrite the header comment (`:4855-4867`) to say both cases, with the issue's shapes as examples (`l: W ::`, `#run main :: () {}`). At the caller (`:5098-5105`), change the assertion to `RIG_ASSERT(p->next <= resume || p->tokens[start].kind != TOKEN_IDENT);`. Its comment says a failed global stopped before resume, while a `#run`'s or an `#if`'s expression may have read the name resumed at, which the recovery goes back to.

Prototyped as:
```cpp
        if ((kind == TOKEN_IDENT && p->tokens[i + 1].kind == TOKEN_COLON_COLON) || operator_at(p, i)) {
            if (i == start) return -1;
            if (i >= p->next || p->tokens[start].kind != TOKEN_IDENT) return i;
        }
```

- [ ] **Step 5: Run the tests to verify they pass**

Run: `bin\unit-tests.exe parser`
Expected: `206 passed, 0 failed` (the prototype's count at `fb8caab6` plus this test).

Run: `bin\rig.exe check tests\errors\double_colon_after_a_global.rig`
Expected: exactly the `.err` above, exit 1.

Run, by hand, the issue's repros, each in a scratch file `t.rig`:
- `l:W::` gives `t.rig:1:1: error: a procedure called 'main' is needed` and `t.rig:1:4: error: expected ';', found '::'`, exit 1.
- `main :: () {}` + `x: W ::` gives `t.rig:2:6: error: expected ';', found '::'`, exit 1.
- `rig lsp-check` with `{"main": "<abs t.rig>", "mode": "program", "run_compile_time_code": true, "overlays": {}}` on stdin answers JSON with `"loaded":true`, exit 0.

Run: `bin\run-tests.exe` (Windows), then in WSL `./build.sh && bin/unit-tests && bin/run-tests`
Expected: all pass. The new error test appears as built, checked, `names` and `lsp-check` (trusted and untrusted).

- [ ] **Step 6: Commit**

```bash
git add src/parser.cpp tests/unit/test_parser.cpp tests/errors/double_colon_after_a_global.rig tests/errors/double_colon_after_a_global.err
git commit -m "Recover after a '::' a failed global or a stray #run read (#322)"
```

---

## Fuzz results (for the PR description)

Fuzzed while planning, on Windows. Every count below was measured. The two binaries were main's release `rig.exe` (`fb8caab6`) and a release build of this plan's change (Decisions 1-3, the prototype).

**Corpus.** The 523 programs directly in `tests/run` (303) and `tests/errors` (219), and `examples/raylib_window.rig`.

**How each mutant was checked.** `rig check FILE --stdin`, run from the repository's root with the original file's name, so `#load`s resolve and nothing is written beside the programs. A crash is an exit other than 0 or 1, any `internal compiler error`, or more than 20 s.

**Mutations.**
- Random, with each kind equally likely:
  - the rest of a line deleted from a token on, as when typing mid-line;
  - one token deleted;
  - 2 to 7 tokens deleted;
  - one of 37 tokens inserted (`::`, `:`, `#run`, `#if`, `}`, a name and so on);
  - the file cut at a token;
  - a line cut and the next deleted.

  Three runs: seed 2 (20,000 mutants, main only, its crashes re-run on the fix), and seeds 7 and 11 (60,000 each, both binaries).
- Systematic, both binaries: for every token of every program, the rest of its line deleted (146,713 mutants), and the token alone deleted (146,713 more).

**Crashes found on main, by cause.** The counts cover every run.

1. **This issue: `parser.cpp:5105: assertion failed: p->next <= resume`.** 65 mutants, all at the top level. No line truncation hit it: it needs a name followed by a '::' that the failed declaration read (Fact 3).
   - Most were a `#run` or an `#if` inserted before a declaration (`#run stop :: () -> int {`, `#if main :: () {`).
   - The others were an `#if` condition cut to `#if OS == .WINDOWS :: 2;`, `#run SECOND:: ;`, and a global's type before a '::' (`exit : u8 :: () {`).
   - **Covered.** None of the 65 crashes on the fix. 64 check cleanly. One goes on to crash 4: once its parse recovers, its `#run` calls `setlocale` with Linux's `LC_ALL` on Windows.
   - With the fix, none of its ~413,000 checks hit any `internal compiler error`.

   Unrelated to this issue (same on the fix; not in this plan):

2. **Access violation: a `#run` reaches a compound assignment whose operator's declaration failed.** 67 mutants, from `tests/run/operator_assignments.rig` and `tests/errors/operator_assignments.rig`: any edit that breaks `operator + :: (...)`. `rig check` dies before printing even the syntax error. Minimal:
   ```rig
   Box :: struct { w: float; }
   grown :: (b: Box) -> Box { r := b; r += b; return r; }
   B :: #run grown(.{1});
   operator + :: (a: Box b: Box) -> Box { return a; }
   main :: () {}
   ```
   With `return b + b;` in place of `r += b` it says only the syntax error. Spec 7.13 says such a use "has no type and says nothing", but the `#run` still runs `grown`, and the interpreter or lowering meets the untyped `+=`.
3. **Access violation: baking a `#run`'s string or view whose data is null and whose count isn't 0.** 5 mutants (`tests/run/context.rig`, `tests/errors/run_negative_count.rig` with a count's `-` deleted). The compiler already refuses a negative count (`#run failed: its result holds a string with a negative count`), but not this. Minimal:
   ```rig
   made :: () -> string { s: string; s.count = 3; return s; }
   MADE :: #run made();
   main :: () {}
   ```
4. **Compile-time code with undefined behaviour takes the compiler down.** These are the program's own faults, not the compiler's: a `#run` runs in the compiler's process, on its memory and its C library.
   - 0xC0000409, 14 mutants, `tests/errors/locale_run_float_message.rig`: `setlocale(6, ...)` on Windows, the UCRT's invalid-parameter fast fail.
   - 0xC0000005, 2 mutants:
     - `tests/run/preload_heap_allocator.rig`: the `.RESIZE` deleted, so the `#run` writes past its block;
     - `tests/run/type_info_while_compiling.rig`: `next: *Later` made `next: Later`, and the `#run` still casts the member's type to `*Type_Info_Pointer`.
   - Timeouts, 5 mutants: `#run` loops made endless by deleting their increment (`tests/run/run_tables.rig`, `tests/run/ecs.rig`), and a double free under the heap (`tests/run/memory_debugger_run.rig`).
   - Crashes 2, 3 and 4 all need a `#run` to run, so `rig lsp-check` untrusted (`run_compile_time_code: false`) meets none of them.

No edit inside a body crashed the parser, on main or with the fix: #317's statement recovery held. The body edits that crashed did so in compile-time code (crashes 3 and 4). The fuzz ran on Windows only; the parser has no platform-specific code.

## Settled by the maintainer

1. **A `#run` or an `#if` in front of a declaration:** go back to the declaration (Decision 2). It follows the choice made for #308: one mistake gives one message, with no knock-on errors.
2. **Crashes 2 and 3:** filed as their own issues, #324 and #325, in milestone 7, to be fixed after this one. Crash 4 isn't filed: compile-time code is trusted and runs natively, and `rig lsp` already stops a check after 10 s.
