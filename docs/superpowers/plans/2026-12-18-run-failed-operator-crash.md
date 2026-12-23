# A #run reaching an op= whose operator failed: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #324. A `#run` whose code reaches a compound assignment (`r += b`) that no declared operator served doesn't run. Today it runs and crashes `rig` (access violation, or an internal compiler error in lowering). This happens when the operator's declaration was given up by the parser, was refused, or has a result type that is unknown. The fixed compiler prints the declaration's error and nothing else, as it already does for `return b + b;`.

**Architecture:** The checker records the failed compound assignment on its node. A new flag, `Ast_Assign.unserved`, is set by `check_assign` when `choose_assign_operator` decided the assignment but made neither a call nor a derived call. The `#run` walk (`check_run.cpp`'s `walk_node`) fails on that flag, as it fails on an expression with no type, so the `#run` doesn't run and has no value. Lowering asserts that it never meets such a node. One task.

**Tech Stack:** C++ (the Rig compiler, a unity build), Rig test programs, the `run-tests` and `unit-tests` runners.

**Spec:**
- GitHub issue #324 (`gh issue view 324 </dev/null`).
- `docs/rig-spec.md`:
  - 7.8 (`:3895`): "When any of that has errors, they are reported where they are, and the `#run` doesn't run. It says nothing more, and neither does what needs its value".
  - 7.13 (`:4958`): a use of an operator whose declaration failed "has no type and says nothing".

  The spec already says what the fix does. It doesn't change.

## Global Constraints

- **Base:** `main` at `c9f48cf8`. Every line number below was checked there.
  - Branch `issue/324-run-failed-operator`, worktree `C:\dev\rig-wt\324` (WSL: `~/rig-wt/324`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-18-run-failed-operator-crash.md`.
- **Commits** as Nuno Silva (check `git config user.email` first). No `Claude-Session`, `Co-Authored-By` or session-link lines in commits or the PR.
- **Release notes:** label `bug`, milestone `7: Tools`. The PR body has a `## Fixes` line:
  - `rig check`, `rig build` and a trusted `rig lsp-check` no longer crash when a `#run` reaches a compound assignment whose operator's declaration has an error. The declaration's error is said alone (#324).
- **LLVM** stays at the pinned 23.1.5.
- **Builds:** `build.bat` (Windows) and `./build.sh` (Linux, in WSL), with `RIG_LLVM_DIR` and `VCToolsInstallDir` set as for every build. Run one heavy build or test suite at a time. While iterating, use `bin/run-tests --only TEXT` and `bin/unit-tests FILTER`.
- **Comments** follow the house style: what the code means, in Rig's terms, naming the spec section.

## Facts (checked at `c9f48cf8`)

1. **`choose_assign_operator`** (`src/check_expr.cpp:2548-2595`) returns true when it has decided `x op= e`. When it returns true, `assign->call` and `assign->derived` may both still be null:
   - `return broken;` (`:2561`) and `return said || broken;` (`:2583`): a declaration of `op=` or `op` that the parser gave up on (`Checker.operators_broken`, `broken_operator_might_serve` `:2508-2511`) might have served it. Nothing is said. This is the issue's case.
   - `if (assign->call || said) return true;` (`:2577`) and `:2583` with `said` set by `use_operator`. That includes the quiet case at `:2381-2383`: a refused declaration, or one whose operand types are unknown, would have served.
   - `if (!call->type) return true;` (`:2584`): the operator's result type is unknown. Its mistake was said at its declaration.
   - The result type mismatch (`:2585-2592`), said at the `op=`.
2. **`check_assign`** (`src/checker.cpp:2861-2912`) returns at `:2874` (`if (choose_assign_operator(c, assign, to)) return;`) and records nothing.
3. **`had_errors` doesn't cover it.** A procedure's `had_errors` comes from the errors counted while its own body is checked (`src/checker.cpp:4016`). A broken declaration's syntax error, or a mistake said when the operator's declaration was checked earlier in the declaration pass, isn't counted to `grown`. So `walk_proc` (`src/check_run.cpp:213-215`) passes it.
   - This depends on order. With `operator + :: (a: Box, b: Nope)` declared *after* `grown`, the mistake is said while `grown`'s body is checked. `grown` then has errors, and main doesn't crash. Declared *before*, main crashes. The same goes for `-> Nope`.
4. **Why `return b + b;` works:** the failed binary use has no type (`Ast_Binary.type` null). `walk_expression` fails on it (`src/check_run.cpp:260`, `if (!e->type) return false;`). An `Ast_Assign` is a statement with no type of its own. `walk_node`'s `AST_ASSIGN` case (`src/check_run.cpp:376-392`) walks its target and value, which are typed, and passes.
5. **The crash:** `check_run` (`src/check_run.cpp:714-726`) runs the `#run` once `reach_run` passes. Lowering's `AST_ASSIGN` (`src/lower.cpp:4833-4839`) then treats the assignment as a built-in `x = x op e` on a struct. `lower_operation` meets a type it can't handle:
   - an access violation for a struct `+`/`-`;
   - `src\lower.cpp:938: assertion failed: bits == 0` for a float operand (`*=`);
   - `src\lower.cpp:758: assertion failed: !"not an integer type"` (`<<=`);
   - `src\lower.cpp:1703: assertion failed: !"not an operator"` (`/=`);
   - `src\lower.cpp:2606: assertion failed: made` (an enum target given `.B`).

   An enum target given an `int` (`m += 1`), and a flags value's `|= n`, lower as integer arithmetic and *run silently*, without the operator.
6. **`Ast_Assign`** (`src/ast.h:728-740`) has `call` and `derived`. Neither `ast_clone` (`src/ast.cpp:1033-1040`) nor the parser sets anything else, so a new field starts false in every instance's clone.
7. **The unary and binary uses are already safe.** A failed `-b`, `~b`, `a < b`, `a != b` (from a broken `==`) has no type. Rig has no `operator []`: `operator [] ::` is `'[' can't be overloaded; ...`.
8. **Untrusted `rig lsp-check`** never runs the `#run` (`c->file->no_compile_time_code`, `src/check_run.cpp:723`), so it doesn't crash on main. Trusted, it does.

## Decisions

1. **A flag on the node, set by the checker.** It is `bool unserved` on `Ast_Assign`. `check_assign` sets it to `!assign->call && !assign->derived` whenever `choose_assign_operator` returns true. Every true-return without a call is a failure (Fact 1), so that invariant is the whole rule. `choose_assign_operator`'s contract stays as it is.
   - Rejected: re-deriving in `walk_node` whether a built-in operator takes the target's type. That copies `builtin_operator_takes`' rules into the walk.
   - Rejected: marking `grown->had_errors`. `grown` has no error of its own, and the flag would say it has.
2. **The walk fails on it** in `walk_node`'s `AST_ASSIGN` case, after the `call`/`derived` branch: `if (assign->unserved) return false;`.
   - This covers expression `#run`s, constants', globals' and array counts' `#run`s, and procedures reached through other calls. It also covers `#modify` blocks (`reach_modify`) and build-program workspaces, which are compiled with the same checker.
   - A top-level `#run { }` block runs only in an error-free build, and every case here has an error.
3. **Lowering asserts** `RIG_ASSERT(!assign->unserved);` in its built-in `x op= e` branch (`src/lower.cpp:4834`). A future path that misses the walk then gets an internal compiler error, not an access violation.
4. **No spec change.** Spec 7.8 already says a `#run` that reaches errors doesn't run. The changelog line is in the PR body (Global Constraints).

## Review Focus

1. **A refused declaration that comes *before* the use** (Fact 3: `operator * :: (a: Box, k: Nope)` above `grown`). Only the declaration's error is said; the `#run` doesn't run. The error test has the declarations in that order.
2. **A flags value's built-in `|=` beside a broken `|`.** `f |= .G` stays built in and runs; `f |= n` (an `int`) is unserved. The unit test's `Look` lines cover both (Task 1, Step 1).
3. **A good operator still runs:** `r += b` with a sound `operator +` in a `#run` still gives its value. This is `tests/run/operator_assignments.rig` and every `tests/run` `#run`, in the full suite.
4. **Shapes that reach the assignment indirectly:** a call chain, a global's `#run`, an array count's `#run`. Each says only the declaration's errors (error test).
5. **The editor's check:** trusted `rig lsp-check` gives one diagnostic, not a crash. Untrusted, it gives the same diagnostic. The runner's lsp-check sweep runs both over the new error test.

---

### Task 1: A #run doesn't run an op= no operator served

**Files:**
- Modify: `src/ast.h:728-740` (`Ast_Assign`: the field)
- Modify: `src/checker.cpp:2843-2860` (`check_assign`'s comment), `:2874` (set the flag)
- Modify: `src/check_run.cpp:21-25` (the header's list of what the walk fails on), `:376-392` (`walk_node`'s `AST_ASSIGN`)
- Modify: `src/lower.cpp:4833-4839` (the assertion)
- Modify: `src/check.h:902-917` (`choose_assign_operator`'s doc: the caller marks `Ast_Assign.unserved` when it returns true with both calls null)
- Modify: `src/checker.h:1939-1947` (the compound-assignment bullet: one decided with neither call is unserved, and a `#run` that reaches it doesn't run)
- Create: `tests/errors/run_reaches_failed_operator.rig`, `tests/errors/run_reaches_failed_operator.err`
- Test: `tests/unit/test_checker.cpp`, a new `TEST(compound_operator_unserved)` after `TEST(compound_operator_mistakes)` (which ends at `:18504`)

**Interfaces:**
- Produces: `bool Ast_Assign::unserved`. It is true for `x op= e` with `op != TOKEN_EQUAL` that `choose_assign_operator` decided without a call or a derived call. It is false for every other assignment.

- [ ] **Step 1: Write the failing tests**

`tests/errors/run_reaches_failed_operator.rig`:

```rig
// A #run that reaches a compound assignment no declared operator served
// (issue #324, spec 7.8, 7.13): the declaration it would have called
// failed, so the use has no code and says nothing, and the #run doesn't
// run, as for any error in what it reaches. Each failure is said once,
// where it is: a declaration the parser gave up on (+, for +=, and a
// declared -=), one whose parameter's type is unknown (*, for *=), and one
// whose result's type is unknown (/, for /=). The procedures are reached
// through another's call, a global's value and an array's count too.

Box :: struct { w: float; }

operator * :: (a: Box, k: Nope) -> Box { return a; }
operator / :: (a: Box, b: Box) -> Nope { return a; }

grown :: (b: Box) -> Box { r := b; r += b; return r; }
shrunk :: (b: Box) -> Box { r := b; r -= b; return r; }
scaled :: (b: Box) -> Box { r := b; r *= 2.0; return r; }
halved :: (b: Box) -> Box { r := b; r /= b; return r; }
twice :: (b: Box) -> Box { return grown(grown(b)); }

A :: #run grown(.{1});
B :: #run shrunk(.{1});
C :: #run scaled(.{1});
D :: #run halved(.{1});
g := #run twice(.{1});
counts: [#run cast(int) grown(.{2}).w]int;

operator + :: (a: Box b: Box) -> Box { return a; }
operator -= :: (a: *Box b: Box) { }

main :: () { }
```

`tests/errors/run_reaches_failed_operator.err` (LF line endings, as the others):

```
tests/errors/run_reaches_failed_operator.rig:12:27: error: unknown type 'Nope'
    operator * :: (a: Box, k: Nope) -> Box { return a; }
                              ^
tests/errors/run_reaches_failed_operator.rig:13:35: error: unknown type 'Nope'
    operator / :: (a: Box, b: Box) -> Nope { return a; }
                                      ^
tests/errors/run_reaches_failed_operator.rig:28:23: error: expected ')', found identifier 'b'
    operator + :: (a: Box b: Box) -> Box { return a; }
                          ^
tests/errors/run_reaches_failed_operator.rig:29:25: error: expected ')', found identifier 'b'
    operator -= :: (a: *Box b: Box) { }
                            ^
```

Each of the six `#run`s alone crashes main: `A`, `B`, `g` and `counts` with an access violation, `C` with `lower.cpp:938`, `D` with `lower.cpp:1703`. So the test fails whichever one the fix missed.

`TEST(compound_operator_unserved)` in `tests/unit/test_checker.cpp`. It uses `check_with_preload(&a, TEXT, &tree)` and `main_assign(tree, i)` (`:18345`).
- The program:

  ```
  Box :: struct { w: float; }
  operator * :: (a: Box, k: Nope) -> Box { return a; }
  operator / :: (a: Box, b: Box) -> Nope { return a; }
  operator - :: (a: Box, b: Box) -> Box { return a; }
  operator % :: (a: Box, b: Box) -> int { return 1; }
  Look :: enum_flags { R; G; }
  main :: () {
      r := Box.{1};
      r += r;
      r *= 2.0;
      r /= r;
      r %= r;
      r -= r;
      n := 1;
      n += 1;
      f := Look.R;
      f |= .G;
      f |= n;
  }
  operator + :: (a: Box b: Box) -> Box { return a; }
  operator | :: (f: Look n: int) -> Look { return f; }
  ```

- Expected messages:

  ```
  2:27: unknown type 'Nope'
  3:35: unknown type 'Nope'
  12:7: '%=' needs an operator that returns a 'Box', and 'operator%(Box, Box)' returns a 'int'
  20:23: expected ')', found identifier 'b'
  21:24: expected ')', found identifier 'n'
  ```

- Assertions:
  - `main_assign(tree, i)->unserved` for `i` = 1, 2, 3, 4 (`+=`, `*=`, `/=`, `%=`) and 10 (`f |= n`).
  - `!unserved && derived` for 5 (`r -= r`).
  - `!unserved && !derived && !call` for 7 (`n += 1`) and 9 (`f |= .G`).

This exact test passed in the prototype (`bin/unit-tests compound_operator`: `3 passed, 0 failed`).

- [ ] **Step 2: Add the field alone (`bool unserved;` in `Ast_Assign`, its comment) and run the tests to see them fail**

Build: `build.bat`.

Run: `bin/unit-tests compound_operator_unserved`
Expected: FAIL on `CHECK(main_assign(tree, i)->unserved)` for `i` = 1, 2, 3, 4 and 10.

Run: `bin/run-tests --only run_reaches_failed_operator`
Expected: FAIL for `tests/errors/...`, `rig check ...` and `rig lsp-check ...`, with rig ending on an access violation (`0xC0000005` on Windows). `rig lsp-check untrusted ...` passes, since it runs no `#run`.

- [ ] **Step 3: Implement**

- `check_assign` (`src/checker.cpp:2874`): when `choose_assign_operator` returns true, set `assign->unserved = !assign->call && !assign->derived;`, then return. Add a sentence to its comment (`:2855-2860`): such an assignment is unserved and has no code.
- `walk_node`'s `AST_ASSIGN` (`src/check_run.cpp:376-392`): after the `call || derived` branch, `if (assign->unserved) return false;`, with a comment that its mistake was said, or a failed declaration's was. Extend the header's list (`:21-25`) of where the walk fails: "... a compound assignment no declared operator served (Ast_Assign.unserved) ...".
- `src/lower.cpp:4834`: `RIG_ASSERT(!assign->unserved);` at the top of the built-in `x op= e` branch.
- The doc comments: `src/check.h:902-917` and `src/checker.h:1939-1947`, as in Files.

- [ ] **Step 4: Run the tests to see them pass**

Run: `bin/unit-tests compound_operator`
Expected: `3 passed, 0 failed`.

Run: `bin/run-tests --only run_reaches_failed_operator`
Expected: `5 passed, 0 failed`. The five are `names`, the build test, `rig check`, `rig lsp-check` and `rig lsp-check untrusted`.

Run: `bin/run-tests --only operator`, then `bin/run-tests --only run_`
Expected: all pass. With `RIG_LLVM_DIR` unset, `tests/libraries/run_constant` fails for want of clang++; that isn't this change.

- [ ] **Step 5: Check the issue's shapes by hand**

Run `bin/rig check FILE` on each, in a scratch directory with `RIG_CACHE` set. Each prints only the error named and exits 1. On main, each crashes.

| Shape | Main | Fixed: only this error |
|---|---|---|
| The issue's repro (`r += b`, `operator + :: (a: Box b: Box)`) | access violation | `repro.rig:4:23: error: expected ')', found identifier 'b'` |
| `r -= b` with a broken `-` | access violation | the `-` declaration's `expected ')'` |
| `r *= 2.0` with a broken `operator * :: (a: Box b: float)` | `lower.cpp:938` ICE | its `expected ')'` |
| `r <<= 2` with a broken `<<` | `lower.cpp:758` ICE | its `expected ')'` |
| A broken `operator += :: (a: *Box b: Box) { }` | access violation | its `expected ')'` |
| A refused `operator + :: (a: Box, b: Nope)` declared before the use | access violation | `unknown type 'Nope'` |
| `r.* += b` in `grow`, called by `grown`, called by `twice`, in the `#run` | access violation | the `+` declaration's `expected ')'` |
| The same through `x := #run grown(.{1});` in `main`'s body, `g := #run ...`, and a `#modify` block that calls `grown` | access violation | the same |
| A generic `operator + :: (a: $T b: T)`; a generic `grown($T)` given a `Box` | access violation | the same |
| Enum `r += .B` with a broken `operator + :: (a: Mode b: Mode)` | `lower.cpp:2606` ICE | its `expected ')'` |
| Enum `m += 1`, or flags `f \|= n`, with a broken operator | ran silently as integer arithmetic | its `expected ')'`, and the `#run` doesn't run |
| A broken unary `operator - :: (a Box)` used as `-b` | its error (no crash) | unchanged |
| `operator [] :: ...` | `'[' can't be overloaded; ...` plus `'[]' needs an array, ...` | unchanged |

Then the editor's check and a build program:

| Shape | Main | Fixed |
|---|---|---|
| A build program whose workspace is the repro (`#import "Compiler"; #run { w := create_workspace("prog"); add_build_file(w, "prog.rig"); }`), under `rig build build.rig` | access violation | `prog.rig:4:23: error: expected ')', found identifier 'b'`, exit 1 |
| The same build program under `rig check build.rig` | exit 0: a check doesn't compile workspaces | exit 0 |
| `rig lsp-check` with `{"main": REPRO, "mode": "program", "run_compile_time_code": true, "overlays": {}}` | access violation, no index | exit 0, one diagnostic: `expected ')', found identifier 'b'` at bytes `[128, 129]` |
| The same untrusted (`false`) | exit 0, one diagnostic: `expected ')', found identifier 'b'` at bytes `[128, 129]` | the same |

A sound `operator +` still works. `N :: #run cast(int) grown(.{3}).w;` with `operator + :: (a: Box, b: Box) -> Box { return .{a.w + b.w}; }` builds, and `a: [N]int` has 6 elements.

- [ ] **Step 6: Full suites, both systems**

Run on Windows: `bin/unit-tests`, then `bin/run-tests`.
Run on Linux, in WSL: `./build.sh && bin/unit-tests && bin/run-tests`.
Expected: everything passes.

The new error test is covered in five ways:
- `rig build` (the `.err`);
- `rig check` from a file and from stdin;
- `rig lsp-check` trusted, whose diagnostics' heads must equal the `.err`'s first lines (`lsp_index_error_test`, `tests/runner.cpp:9207`);
- `rig lsp-check` untrusted, whose diagnostics must be among the trusted ones (`lsp_index_untrusted_test`, `:9238`);
- the names sweep.

No `.check.err` is needed: `rig check` says what `rig build` says.

- [ ] **Step 7: Commit**

```bash
git add src/ast.h src/checker.cpp src/check_run.cpp src/lower.cpp src/check.h src/checker.h \
        tests/errors/run_reaches_failed_operator.rig tests/errors/run_reaches_failed_operator.err \
        tests/unit/test_checker.cpp
git commit -m "Don't run a #run that reaches an op= no operator served (#324)"
```

## Fuzzing (for the reviewer: what was run, and what it found)

**Campaign 1.** A token fuzzer over every `tests/run` and `tests/errors` program that has a `#run` or declares an operator: 140 programs, 38,691 mutants.
- **Deletions:** every token of a program that declares operators; 250 sampled tokens of the others.
- **Insertions:** 60 random insertions per program, 120 for one with operators.

**Campaign 2.** Operator-focused, over the nine `tests/run` programs that declare operators: 2,358 mutants.
- Each program's `main` was made reachable from a `#run`: renamed `__m`, and `__R :: #run __r();` added, with `__r` calling `__m`.
- Then each token on each `operator` line was deleted, and random tokens were inserted on those lines.

Both campaigns ran `rig check` with main's `bin/rig.exe` and with the prototype of this plan's fix, built from a copy. A crash is an exit status other than 0 or 1, or an internal compiler error.

| Crash on main | Mutants (campaign 1 / 2) | Fixed by this plan |
|---|---|---|
| Access violation: `#run` reaches `x op= e` on a struct whose operator failed (#324) | 31 / 84 | yes |
| `lower.cpp:758` ICE `!"not an integer type"`: the same, `<<=`/`>>=` | 0 / 20 | yes |
| `lower.cpp:938` ICE `bits == 0`: the same, a float operand (`operators_generic.rig`'s `*=`) | 0 / 23 | yes |
| (By hand) `lower.cpp:1703` ICE `!"not an operator"` (`/=`); `lower.cpp:2606` ICE `made` (enum `+= .B`) | n/a | yes |

With the prototype, campaign 2 gave no crashes. Campaign 1 gave only the unrelated ones below, the same mutants as on main. The 127 + 31 fixed mutants then print only the mutant's own errors: syntax errors, the operator declarations' mistakes, and the original error test's messages. No `#run failed` and no extra message appeared.

**Unrelated crashes**, the same on main and with the fix:
- **#325** (excluded, its own issue): `tests/errors/run_negative_count.rig` with a count's `-` deleted or doubled, a string or view with null data and a count. 3 mutants.
- **A `#run` reading through a wrong pointer:** `tests/run/type_info_while_compiling.rig` with `next: *Later` made `next: Later`. The code casts a struct member's description to `Type_Info_Pointer` and reads `pointer_to.size` through what is now garbage. Spec 10.8 ("Memory") says such a memory error "may corrupt the compiler or stop it". By design, not a bug. 1 mutant.
- **A C function's invalid-parameter abort in a `#run` (Windows):** `tests/errors/locale_run_float_message.rig` with the `{` after `#if OS == .WINDOWS` deleted. Parser recovery keeps the `else` branch's `LC_ALL :: 6;`. Then `setlocale(6, ...)`, an invalid category for the Universal C Runtime, ends `rig` with `0xC0000409` (fail-fast) and no message. A three-line repro: `setlocale :: (category: s32, locale: *u8) -> *u8 #foreign libc; comma :: () -> int { setlocale(6, "de-DE"); return 1; } C :: #run comma();`. Spec 10.8 counts C given bad arguments as a memory error that may stop the compiler. It is worth a separate issue if a `#run failed` message is wanted: the interpreter could install an invalid-parameter handler around foreign calls. 1 mutant in campaign 1, plus 70 of a stray copy of it in the prototype's run.

No other path that reaches the walk or lowering with an untyped node turned up.
- These failed nodes already have no type, so the walk stops: a broken procedure's call, a broken struct, global or enum, a broken `==` behind `!=`, a comparison in an `if`, a unary use.
- Multiple targets (`x, y := two(b); x += y;`) and a pointer target (`p.* += b`) are the same `Ast_Assign` path, and the fix covers them.

## Questions for the maintainer

None.
