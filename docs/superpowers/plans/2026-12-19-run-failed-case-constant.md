# A #run reaching a case whose constant failed: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #350. A `#run` that reaches a switch's `case` whose value is a constant with an error at its declaration (`K :: 1 / 0;` used as `case K;`) doesn't run, and says nothing more. Today it runs, comparing with 0, and may add `#run failed: ...`. The same fix covers a body's `#if` whose condition had such an error. Today that one either runs silently or, when every branch returns, crashes rig with an internal error before any message is printed.

**Architecture:** The `#run` walk (`check_run.cpp`'s `walk_node`) refuses two statements whose code the checker couldn't finish:
- a switch whose value has no type or that is `failed` (a tagged union's too: it is `failed` only after an error said, `check_tagged_switch`), or one that isn't on a tagged union or a string whose case has no constant value;
- a body `#if` whose condition failed (`Ast_If_Directive.failed`).

No new AST field is needed: the checker already records both. Lowering asserts it never meets either, as #324 did for `Ast_Assign.unserved`. One task.

**Tech Stack:** C++ (the Rig compiler, a unity build), Rig test programs, the `run-tests` and `unit-tests` runners.

**Spec:**
- GitHub issue #350 (`gh issue view 350 </dev/null`).
- `docs/rig-spec.md`:
  - 7.8 (`:3895`): before a `#run` runs, "the constants and globals they name" are checked; "When any of that has errors, they are reported where they are, and the `#run` doesn't run. It says nothing more".
  - 6.14 (`:3169`): each case's value "must be known while compiling, and is never worked out at run time".
  - 4.9 (`:2269`): "A condition with an error takes neither branch".

  The spec already says what the fix does. It doesn't change.

## Global Constraints

- **Base:** `main` at `bcefa240`. Every line number below was checked there.
  - Branch `issue/350-run-failed-case`, worktree `C:\dev\rig-wt\350` (WSL: `~/rig-wt/350`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-19-run-failed-case-constant.md`.
- **Commits** as Nuno Silva (check `git config user.email` first). No `Claude-Session`, `Co-Authored-By` or session-link lines in commits or the PR.
- **Release notes:** label `bug`, milestone `7: Tools`. The PR body has a `## Fixes` line:
  - A `#run` that reaches a `case` whose constant has an error at its declaration, or a body's `#if` whose condition does, no longer runs. Only the declaration's error is printed: no extra `#run failed`, and no internal compiler error (#350).
- **LLVM** stays at the pinned 23.1.5.
- **Builds:** `build.bat` (Windows) and `./build.sh` (Linux, in WSL), with `RIG_LLVM_DIR` and `VCToolsInstallDir` set as for every build. Run one heavy build or test suite at a time. While iterating, use `bin/run-tests --only TEXT` and `bin/unit-tests FILTER`.
- **Comments** follow the house style: what the code means, in Rig's terms, naming the spec section.

## Facts (checked at `bcefa240`)

1. **The walk skips non-string case values.** `walk_node`'s `AST_SWITCH` (`src/check_run.cpp:450-463`) pushes each case's block, and a case's value only when the switch is on a string (`:459`). Its comment (`:450-453`) says any other case's value "is a constant, which reaches no code". That holds only when the value has a constant.
2. **Lowering reads the constant without looking.** `lower_switch` (`src/lower.cpp:4209`) builds an `IR_SWITCH` from `case_value->constant` (`:4283`) for every non-string, non-tagged case. A case whose constant failed has `is_constant` false and `constant` 0. So on main `case K;` compares with 0: the issue's repro runs `f`, and a program whose switched value is 0 takes that case. Two failed cases both become 0 in one `IR_SWITCH`.
3. **The checker already knows.** `check_switch` (`src/checker.cpp:3634-3648`) marks a case `fine` only when its value is `known`: constant data for a string, `is_constant` otherwise.
   - A case that isn't known is said there: "a case's value must be known while compiling". The exception is a value `has_failed_run` covers. That is a `#run` with no value, which said its own error, or never ran (untrusted `rig lsp-check`, `Ast_File.no_compile_time_code`).
   - A name of a failed constant takes the constant's `is_constant` (`src/check_expr.cpp:1255-1258`), which is false. It is reported nowhere else: the error was K's.
   - `.B` and `Q.B` for an enum member whose value failed get no constant either (`find_enum_member`, `src/check_expr.cpp:719-740`, `:877-885`).
   - `Ast_Switch.failed` (`src/ast.h:1062-1066`) is set when the switched value had an error, `#complete` was refused, or a `#complete` switch doesn't cover every value. For a tagged union's switch (`check_tagged_switch`, `src/checker.cpp:3414-3492`) it is set when a case's value had a mistake or a member has no case and there is no `case;`, each said (a case naming no member after its own error, or an `Ast_Error` value, says nothing more). The `#complete` one includes an enum with a failed member, since `check_enum_values` can't know every value (`src/checker.cpp:3680-3706`).
4. **Why `if x == K` already works.** `walk_expression` reaches a name's declaration (`src/check_run.cpp:282-292`). `walk_node`'s `AST_CONST` then refuses a constant with `had_errors` or no type (`:348-355`). A case's value is the one place a constant's name is never walked.
   - Walking the values would still miss `.B` and `Q.B`. A member is a leaf of the walk (`push_operands`, `:129-133`), and its enum's member declaration is no node the walk reaches. The walk deliberately doesn't look at enum members' values (`walk_type`'s comment, `:505-510`).
5. **A body `#if` whose condition failed.**
   - `decide_if` (`src/checker.cpp:3091-3113`) sets `Ast_If_Directive.failed` (`src/ast.h:1205`) and takes no branch.
   - `walk_node`'s `AST_IF_DIRECTIVE` (`src/check_run.cpp:413-419`) walks only `taken`, so the walk passes.
   - Lowering (`src/lower.cpp:4894-4907`) lowers nothing for it. A procedure whose branches all return is taken not to reach its end, so the interpreter meets the end-of-procedure unreachable. Release and debug both end with `src\interp.cpp:1169: internal compiler error: assertion failed: !"reached an unreachable"`, exit 127, and print nothing else: K's own error is lost.
6. **Positions checked on main** (`bin/rig.exe check`, every path through `f` dividing by zero, so a `#run` that ran says so). Positions in **bold** add a knock-on on main; the fix covers them all.
   - Run on main, adding `#run failed`:
     - **`case K`** on an `int`, `u8` or `bool` switch, and on a pointer switch;
     - **`case K + 1`** and **`case cast(int) K`**;
     - **a second failed case** beside a good one;
     - **`case .B` and `case Q.B`** (enum member failed);
     - **`case .R | .G`** (`enum_flags` member failed);
     - **`case R`** with `R :: #run broken();` that failed;
     - **`#complete`** on an enum with a failed member (with or without `case;`);
     - **`K :: Q.C`** (no such member) used as a case;
     - **a body's `#if K == 1`**, which crashes as in Fact 5 when every branch returns.
   - Already refuse on main, unchanged:
     - `if x == K`, `if q == .B`, `cast(int) Q.B`, `y: Q = .B`, `h(.B)`, `Q.[.A, .B]`, `return .B;`, `L.A | .B` in an expression;
     - an array count `a: [K]int`, `[K + 1]int`, a struct field `[K]int`, a parameter `[K]int`;
     - `size_of([K]int)`, `type_info([K]int)`, `cast(*T) null` for `T :: [K]int`;
     - a default value `(a: int = K)`, `(q: Q = .B)`, a global `G := K;`, a local constant `M :: K;` used as a case;
     - a string switch's `case K` (walked already, `:459`);
     - `while K > 0`, `for 0..K`.
   - Not in Rig: `case 1, 2;` (`expected ';', found ','`), struct field initial values (`expected ';', found '='`), `type_of`.
7. **Reached from every `#run` site.** The same knock-on appears through:
   - a constant's `#run`, a global's, an array count's, a body's (`y := #run f();`);
   - `#if #run f() == 1` in a body;
   - a generic's instance;
   - a `#modify` block (`#modify failed: ...`);
   - a build program's workspace (`rig build build.rig`);
   - trusted `rig lsp-check`.

   A top-level `#run f();` is checked, never run, by `rig check`, so it prints nothing either way. Untrusted `rig lsp-check` runs nothing, so it is already right.
8. **`ast_clone` doesn't copy `Ast_Switch.failed` or `Ast_If_Directive.failed`** (`src/ast.cpp:1096-1110`, `:1229-1239`). An instance's own check sets them, so a shadow's undecided `#if` on `T` never leaks into an instance.

## Decisions

1. **The walk checks what lowering reads; no new field.**
   - In `walk_node`'s `AST_SWITCH`, with `t = sw->value->type`:
     - `if (!t || sw->failed) return false;` first, for every switch, a tagged union's included (Fact 3: its `failed` follows an error said);
     - then `tagged = t->kind == TYPE_STRUCT && t->is_tagged` (as `lower_switch`, `src/lower.cpp:4213`; not before the `!t` test);
     - a tagged union's case values are skipped: lowering reads `Ast_Case.member`, not the value;
     - a string switch's case values are walked as today;
     - any other case whose value has no type or `!is_constant` fails the walk.
   - Every such case had an error said: at the case, at a declaration, or a `#run`'s own. Or nothing is run at all (Fact 3).
   - Rejected: walking every case's value as an expression. Members `.B` and `Q.B` slip through (Fact 4), and lowering never reads those nodes. The precondition lowering has is `is_constant`.
   - Rejected: a flag set by `check_switch` (like #324's `Ast_Assign.unserved`). `is_constant` and `failed` already carry it.
2. **The walk refuses a failed body `#if`:** `if (directive->failed) return false;` in `AST_IF_DIRECTIVE`. It is the same class of bug (a statement decided from a failed declaration, which the walk passed), and Fact 5 makes it a crash. It is wider than the issue, as #324's fix was.
3. **Lowering asserts**, as #324 did:
   - `RIG_ASSERT(tagged || case_value->is_constant);` before `src/lower.cpp:4283`;
   - `RIG_ASSERT(!((Ast_If_Directive *)s)->failed);` before `:4905`.

   A path that misses the walk then gets a named internal error, not a silent wrong comparison or the interpreter's unreachable.
4. **Unchanged on purpose:** an enum with a failed member, used only through its good members (`case .A`, `if q == .A`), still runs. The walk doesn't need enum members' values to hold one (Fact 4), and `if q == .A` already runs on main. `#complete`, which needs every member's value, now refuses.
5. **Untrusted `rig lsp-check` may stop its walk earlier.** A case `#run g()` has no value there, so the walk now stops at the switch, as it already stops at `x := #run g();` (`walk_expression`'s `AST_RUN`). Its diagnostics stay a subset of the trusted ones, which the runner's untrusted sweep requires.
6. **No spec change** (see Spec). The changelog line is in the PR body.

## Review Focus

1. **A sound constant's case still runs.** This covers `case K;` with `K :: 2;`, `K + 1`, a member, `Mode.B`, a flags `.R | .G`, a `case #run three();` and a string case. The unit test's `W`, `tests/run` and `tests/errors` (full suite) cover it. A hand program that sums them gives 100 on main and with the fix (Step 5).
2. **Tagged unions.** Their case values aren't constants. A `#run` switching on a tagged union must still run: `tests/run/tagged_union*.rig`, full suite.
3. **A pointer switch's `case null`** is the one constant pointer, and must still run (Step 5's table).
4. **Generic instances** whose `#if` on `T` the shadow couldn't decide still run: `tests/run/generic_rest.rig` (`kind`'s `#if #run type_info(T).tag == .ENUM`), full suite (Fact 8).
5. **The editor's check:** trusted `rig lsp-check` gives the declaration's diagnostics only, and no internal error for Fact 5's shape. The runner's lsp-check sweeps run the new error test both ways.

---

### Task 1: A #run doesn't run a case or a body #if that a failed constant decides

**Files:**
- Modify: `src/check_run.cpp:21-27` (the header's list of where the walk fails), `:413-419` (`AST_IF_DIRECTIVE`), `:450-463` (`AST_SWITCH` and its comment)
- Modify: `src/lower.cpp:4283` and `:4905` (the assertions)
- Modify: `src/checker.cpp:3536-3550` (`check_switch`'s comment: a case with no constant leaves lowering nothing to compare with, so a `#run` that reaches the switch doesn't run), `:3135-3141` (`check_if_directive`'s comment: a failed `#if` stops a `#run` that reaches it)
- Modify: `src/checker.h:785-791` (the walk's summary: add "a case's value with no constant, a body's `#if` whose condition failed")
- Create: `tests/errors/run_reaches_failed_case.rig`, `tests/errors/run_reaches_failed_case.err`
- Test: `tests/unit/test_checker.cpp`, a new `TEST(a_run_reaching_a_failed_case_doesnt_run)` after `TEST(a_run_reaches_through_a_switch)` (which ends at `:9450`)

**Interfaces:**
- Produces: nothing new. `walk_node` returns false for an `Ast_Switch` when `!sw->value->type` or `sw->failed` (a tagged union's too), and for one not on a tagged union when a non-string case's value has no type or no constant. It also returns false for an `Ast_If_Directive` with `failed`.

- [ ] **Step 1: Write the failing tests**

`TEST(a_run_reaching_a_failed_case_doesnt_run)` in `tests/unit/test_checker.cpp`. It uses `check_with_preload(&a, TEXT, &tree)` and `top_level_named` (`tests/unit/helpers.cpp:241`).
- The program:

  ```
  K :: 1 / 0;
  J :: 2;
  Q :: enum { A; B :: Nope; }
  zero :: () -> int { return 0; }
  f :: (x: int) -> int { if x == { case K; return 1 / zero(); } return 1; }
  g :: (q: Q) -> int { if q == { case .B; return 1 / zero(); } return 2; }
  h :: () -> int { #if K == 1 { return 1 / zero(); } return 3; }
  s :: (x: int) -> int { if x == { case J; return 40; case; return 4; } }
  X :: #run f(1);
  Y :: #run g(.A);
  Z :: #run h();
  W :: #run s(2);
  main :: () { }
  ```

- Expected messages:

  ```
  1:8: division by zero
  3:21: unknown identifier 'Nope'
  ```

- Assertions:
  - `!top_level_named(tree, N)->is_constant` for `X`, `Y` and `Z`;
  - `W` is constant, and its `constant` is 40.

The header comment says that on main X and Z ran silently and gave 1 and 3, and Y ran and failed. Y fails because `.B` compares as 0, which is `.A`.

`tests/errors/run_reaches_failed_case.rig`:

```rig
// A #run that reaches a switch whose case's value is a constant with an
// error where it's declared (issue #350, spec 7.8, 6.14): the case has no
// value to compare with, so the #run doesn't run, and says nothing more,
// as for any error in what it reaches. Each mistake is said once, at the
// declaration: a constant's value (a division by zero, an unknown name, a
// refused cast, a #run that failed), an enum's member's and an
// enum_flags' member's. Cases name them directly, as .B and as Q.B, in a
// constant expression, in a flags expression, and in a #complete switch,
// which needs every member's value. A body's #if whose condition is such
// a constant took no branch, so a #run that reaches it doesn't run either
// (it used to reach the end of a procedure that returns a value, an
// internal error). The procedures are reached from constants' #runs, a
// global's, an array's count's, a body's and a #modify block. Every way
// through each procedure divides by zero, so a #run that ran would say so.

zero :: () -> int { return 0; }
broken :: () -> int { return 1 / zero(); }

K :: 1 / 0;
N :: Nope.A;
C :: cast(int) "a";
R :: #run broken();
Q :: enum { A; B :: Nope; }
L :: enum_flags { R; G :: 1 / 0; }

by_name :: () -> int { x := 1; if x == { case K; return 1 / zero(); } return 1 / zero(); }
unknown :: () -> int { x: u8 = 1; if x == { case N; return 1 / zero(); } return 1 / zero(); }
refused :: () -> int { x := 1; if x == { case 2; return 1 / zero(); case C; return 1 / zero(); } return 1 / zero(); }
ran :: () -> int { x := 1; if x == { case R; return 1 / zero(); } return 1 / zero(); }
sum :: () -> int { x := 1; if x == { case K + 1; return 1 / zero(); } return 1 / zero(); }
member :: () -> int { q := Q.A; if q == { case .B; return 1 / zero(); } return 1 / zero(); }
named :: () -> int { q := Q.A; if q == { case Q.B; return 1 / zero(); } return 1 / zero(); }
flags :: () -> int { l := L.R; if l == { case .R | .G; return 1 / zero(); } return 1 / zero(); }
complete :: () -> int { q := Q.A; if #complete q == { case .A; return 1 / zero(); case; return 1 / zero(); } }
decided :: () -> int { #if K == 1 { return 1 / zero(); } else { return 1 / zero(); } }

A1 :: #run by_name();
A2 :: #run unknown();
A3 :: #run refused();
A4 :: #run ran();
A5 :: #run sum();
A6 :: #run member();
A7 :: #run named();
A8 :: #run decided();
g := #run flags();
counts: [#run complete()]int;

widen :: (v: $T) -> T #modify { n := decided(); return true; } { return v; }

main :: () {
    y := #run complete();
    z := widen(1);
}
```

`tests/errors/run_reaches_failed_case.err` (LF line endings, as the others):

```
tests/errors/run_reaches_failed_case.rig:19:8: error: division by zero
    K :: 1 / 0;
           ^
tests/errors/run_reaches_failed_case.rig:20:6: error: unknown identifier 'Nope'
    N :: Nope.A;
         ^
tests/errors/run_reaches_failed_case.rig:21:6: error: can't cast 'string' to 'int'
    C :: cast(int) "a";
         ^
tests/errors/run_reaches_failed_case.rig:22:6: error: #run failed: runtime error: division by zero
    R :: #run broken();
         ^
    in broken (tests/errors/run_reaches_failed_case.rig:17:32)
    in #run (tests/errors/run_reaches_failed_case.rig:22:6)
tests/errors/run_reaches_failed_case.rig:23:21: error: unknown identifier 'Nope'
    Q :: enum { A; B :: Nope; }
                        ^
tests/errors/run_reaches_failed_case.rig:24:29: error: division by zero
    L :: enum_flags { R; G :: 1 / 0; }
                                ^
```

`R`'s own `#run failed` is its declaration's error, the one `ran` reaches.
- On main the whole file crashes with `interp.cpp:1169` (`decided`, Fact 5).
- With `decided` left out, main adds a `#run failed` for each of the other eleven sites: `A1`-`A7`, `g`, `counts`, `y`, and `widen`'s `#modify failed`.
- So the test fails without either half of the fix.

These exact tests passed in the prototype (Step 4's numbers).

- [ ] **Step 2: Run the tests to see them fail**

Build: `build.bat`.

Run: `bin/unit-tests a_run_reaching_a_failed_case`
Expected: FAIL.
- `CHECK_STR` got a third message, `10:6: #run failed: runtime error: division by zero` (with `in g (test.rig:6:50)`).
- `CHECK(!top_level_named(tree, refused[i])->is_constant)` fails twice (X and Z).

Run: `bin/run-tests --only run_reaches_failed_case`
Expected: `1 passed, 4 failed`.
- `names`, `rig build`, `rig check` and `rig lsp-check` (trusted) fail: rig dies with `src\interp.cpp:1169: internal compiler error: assertion failed: !"reached an unreachable"` (`decided`).
- `rig lsp-check untrusted` passes.

- [ ] **Step 3: Implement**

- `walk_node`'s `AST_SWITCH` (`src/check_run.cpp:450-463`) as Decision 1. Rewrite its comment:
  - a tagged union's cases name members, and their values aren't code;
  - a string case's value is code (lowering writes its bytes), and is walked;
  - any other case's value must be a constant, read by lowering. One without (a constant whose declaration failed, an enum's member with no value, a `#run` with no value) has no value to compare with: its mistake was said where it is. So does a `failed` switch (`Ast_Switch.failed`).
- `walk_node`'s `AST_IF_DIRECTIVE` (`:413-419`): `if (directive->failed) return false;` before `taken`. The comment says the condition's error was said, and no branch is code (spec 4.9).
- Extend the header's list (`:21-27`) of where the walk fails: "... a switch's case with no constant to compare with, or a switch that failed, a body's #if whose condition failed, ...".
- The two assertions in `src/lower.cpp` (Decision 3), and the comments in `src/checker.cpp` and `src/checker.h` listed in Files.

- [ ] **Step 4: Run the tests to see them pass**

Run: `bin/unit-tests a_run_reach`
Expected: `6 passed, 0 failed` (the new test and the five others the filter matches; the prototype's count).

Run: `bin/run-tests --only run_reaches_failed`
Expected: `10 passed, 0 failed`: five for the new test (`names`, `rig build`, `rig check`, `rig lsp-check`, `rig lsp-check untrusted`), five for #324's.

Run: `bin/run-tests --only switch`, `bin/run-tests --only if_`
Expected: all pass (the prototype: 97 and 91).

- [ ] **Step 5: Check the issue's shapes by hand**

Run `bin/rig check FILE` on each, in a scratch directory with `RIG_CACHE` set. With the fix, each prints only the error named and exits 1.

| Shape (`f` as in the issue, `B :: #run f();`) | Main | Fixed: only this error |
|---|---|---|
| The issue's repro, `K :: 1 / 0;`, `case K;` | `+ #run failed: runtime error: division by zero` at `4:6` | `repro.rig:1:8: error: division by zero` |
| `K :: Nope.A;` | the same extra message | `1:6: error: unknown identifier 'Nope'` |
| `K :: cast(int) "a";` | the same | `1:6: error: can't cast 'string' to 'int'` |
| `E :: enum { A; B :: Q; }`, `case .B;` | the same | `1:21: error: unknown identifier 'Q'` |
| `f :: () -> int { #if K == 1 { return 1; } else { return 2; } }` | `interp.cpp:1169` internal error, exit 127, nothing else printed | `1:8: error: division by zero` |
| The same `#if` in a generic, `kind :: (v: $T) -> int { #if #run type_info(T).tag == .ENUM { return 1; } else { return 2; } }`, `K :: #run kind(Mode.A);` with `Mode :: enum { A; B :: Nope; }` | `interp.cpp:1169` internal error | `1:24: error: unknown identifier 'Nope'` |
| A pointer switch, `x: *int = null; if x == { case K; ... }`, `K :: Nope;` | `+ #run failed` | `unknown identifier 'Nope'` |

Then the editor's check and a build program, with the issue's repro as `prog.rig`:

| Shape | Main | Fixed |
|---|---|---|
| A build program `#import "Compiler"; #run { w := create_workspace("prog"); add_build_file(w, "prog.rig"); }` under `rig build build.rig` | `prog.rig:1:8: error: division by zero` and `prog.rig:4:6: error: #run failed: ...`, exit 1 | `prog.rig:1:8: error: division by zero`, exit 1 |
| The same with the `#if` shape as `prog.rig` | `interp.cpp:1169` internal error | `prog.rig:1:8: error: division by zero` |
| `rig lsp-check` with `{"main": REPRO, "mode": "program", "run_compile_time_code": true, "overlays": {}}` | exit 0: `division by zero` at bytes `[7, 8]`, and `#run failed: runtime error: division by zero` with its `in f` and `in #run` lines | exit 0, one diagnostic: `division by zero` at bytes `[7, 8]` |
| The `#if` shape, trusted | exit 127, internal error, no index | exit 0, one diagnostic: `division by zero` |
| Either, untrusted (`false`) | exit 0, one diagnostic: `division by zero` | the same |

Sound constants still run. This program builds and prints `100` on main and with the fix:

```rig
#import "Basic";
K :: 2;
Mode :: enum { A; B; C; }
L :: enum_flags { R; G; }
name :: (n: int) -> int { if n == { case K; return 20; case K + 1; return 30; case #run three(); return 40; case; return -1; } }
three :: () -> int { return 4; }
m :: (x: Mode) -> int { if #complete x == { case .A; return 1; case Mode.B; return 2; case .C; return 3; } }
fl :: (x: L) -> int { if x == { case .R | .G; return 7; case; return 0; } }
s :: (x: string) -> int { if x == { case "a"; return 1; case; return 0; } }
V :: #run (name(2) + name(3) + name(4) + m(.B) + fl(L.R | .G) + s("a"));
main :: () { print("{}\n", V); }
```

A pointer switch's `case null;`, a `bool` switch's `case true; case false;`, a tagged union's `case .circle; case .empty;` and a local constant's `case L;` (`L :: 3;`) all still run. In the hand checks each ran to its `#run failed: runtime error: division by zero`, on main and with the fix.

- [ ] **Step 6: Full suites, both systems**

Run on Windows: `bin/unit-tests`, then `bin/run-tests`.
Run on Linux, in WSL: `./build.sh && bin/unit-tests && bin/run-tests`.
Expected: everything passes. Linux wasn't run while planning. The prototype on Windows (debug):
- unit tests: `2162 passed, 0 failed`;
- with the walk and the switch assertion: `3782 passed, 0 failed, 4 skipped`;
- with both assertions: `3781 passed, 1 failed`. The failure was `tests/debug/basic_generic`, where cdb's output missed a line under load. It passed when run again alone (`--only basic_generic`), and no assertion is involved in a debugger test's compiled program.

The new error test is covered in five ways:
- `rig build` (the `.err`);
- `rig check`, from a file and from stdin;
- the names sweep;
- `rig lsp-check` trusted, whose diagnostics' heads must equal the `.err`'s (`lsp_index_error_test`, `tests/runner.cpp:9225`);
- `rig lsp-check` untrusted, whose diagnostics must be among the trusted ones (`lsp_index_untrusted_test`, `:9256`).

No `.check.err` is needed: `rig check` says what `rig build` says (checked: identical).

- [ ] **Step 7: Commit**

```bash
git add src/check_run.cpp src/lower.cpp src/checker.cpp src/checker.h \
        tests/errors/run_reaches_failed_case.rig tests/errors/run_reaches_failed_case.err \
        tests/unit/test_checker.cpp
git commit -m "Don't run a #run reaching a case or #if a failed constant decides"
```

## Fuzzing (for the reviewer: what was run, and what it found)

Main's release `C:\dev\rig\bin\rig.exe` against the prototype's debug build (this plan's fix and both assertions), `rig check` on each program, 6 at a time. A crash is an exit status other than 0 or 1, or an internal compiler error. A knock-on is a `#run failed` or `#modify failed` in a program that has another error.

**Campaign 1 (corpus).** 45 programs of `tests/run` and `tests/errors` have a `#run` and a switch or an `if x ==`. 14,885 mutants:
- 11,234 token deletions: every token of the 9 with a switch, 250 sampled of the others;
- 3,060 random insertions (`case`, `K`, `.B`, `1 / 0`, `Nope`, `#run`, `#if`, `#complete`, punctuation, ...);
- 552 constants' values replaced by `1 / 0`, `Nope`, `cast(int) "a"` or `Nope.A`;
- 39 enum members given `:: Nope`.

**Campaign 2 (generated).** 735 programs, from three lists:
- 5 failures: `K :: 1 / 0;`, `Nope.A`, `cast(int) "a"`, a failed `#run`, `1 +;`;
- 21 positions: Fact 6's, the `case` ones and the rest;
- 7 `#run` sites: a constant's, a global's, an array count's, a body's, a `#modify` block, `#if #run`, a generic's instance.

| | Main | Prototype |
|---|---|---|
| Campaign 2: programs with a knock-on | 357: all 35 of each of `case K` (`int`, `u8`, `bool`), `K + 1`, `cast(int) K`, a second case, the body `#if`; 28 of 35 of `.B`, `Q.B`, `.R \| .G`, `#complete` (not with `1 +;`, which gives the enum up) | 0 |
| Campaign 2: crashes | 0 | 0 |
| Campaign 1: programs with a knock-on | 43 | 43, the same, other causes (below) |
| Campaign 1: crashes | 2 | 1, unrelated (below) |
| Timeouts | 0 | 0 |

Campaign 2's silent positions stayed silent: `if x == K`, `if q == .B`, a local constant's case, a string case, an array count, `size_of`, a cast's target, a default value, `while`, `for`.

**Fixed crash (campaign 1):** `tests/run/generic_rest.rig` with `Mode :: enum { A; B :: Nope; }`. The generic `kind`'s `#if #run type_info(T).tag == .ENUM` fails for `Mode`, and `K :: #run kind(Mode.A)` reaches the unreachable: `interp.cpp:1169` internal error, exit 127, on main (debug too). With the prototype: `unknown identifier 'Nope'` alone. This is Fact 5.

**Unrelated, the same on main and with the fix:**
- **A `#run` whose earlier `#run` didn't run** (39 mutants of `tests/run/resizable_array_run.rig`). `SEEN :: #run seen_count();` reads `seen`, which `FILLED :: #run fill();` fills. With `FILLED` broken, `SEEN` fails with `index 1 is out of bounds (count 0)`. Its code reaches no error: it depends on the compile-time world's state, which the walk can't see. Not a bug in the walk's sense.
- **A foreign procedure whose `#system_library` declaration failed** (4 mutants of `tests/run/system_library.rig`). Examples: `crc :: #system_library ;`, or the `#if OS == .WINDOWS {` brace deleted. `CRC :: #run crc32(...)` still runs and fails with `#run failed: runtime error: 'RtlComputeCrc32' isn't in the C library at compile time` or `... crc has no dynamic library here`. That is a knock-on of a different cause: the walk doesn't refuse a `#foreign` procedure whose library's declaration failed. Filed as #360.
- **`tests/run/operators_generic.rig`** with `[N]float` made `[]float` (1 mutant): a `#modify` that genuinely fails at run time (`index 0 is out of bounds`) beside an unrelated error. Not a knock-on.
- **#325-like C abort:** `tests/errors/locale_run_float_message.rig` with a `{` deleted, exit `0xC0000409` (the Universal C Runtime's fail-fast on `setlocale(6, ...)`). Already described in #324's plan, unrelated. 1 mutant.

## Questions for the maintainer

None.
