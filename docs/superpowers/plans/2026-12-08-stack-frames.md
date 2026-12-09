# Smaller frames for procedures that return aggregates, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In an unoptimised build (the default), a procedure's stack frame no longer holds a temporary for every aggregate it returns, builds or passes. The issue's shape, `forward :: (depth: int) -> Json_Value, bool` passing on what its recursive call gave it, goes from 400 bytes a level to 96 on Windows, and from 368 to 64 on Linux, as clang's `-O0` C takes. A recursive parser of the shape rig-json had goes from 1232 to 464 bytes a level on Windows, and from 1184 to 416 on Linux.

**Architecture:**
- **What fills the frame.** Lowering gives every aggregate temporary its own `IR_LOCAL`, and the backend makes each one an alloca at the top of the entry block (Facts 2-4). Unoptimised, no LLVM pass shares stack slots (Fact 5). So a procedure's frame is the sum of everything it ever builds:
  - a literal is built in a temporary and then copied into the result pointer;
  - a call's result goes into a temporary, which is then copied into the variable;
  - an argument that is already a fresh temporary is copied into a second one;
  - no temporary is ever used again by a later statement.
- **The fix is in lowering,** in four tasks, with the backend changed only to describe Task 4's variable to a debugger. The interpreter, which lays out one slot per `IR_LOCAL`, gets the same smaller frames for `#run` code (Fact 9).
  1. **Returns write into the result pointer** (Task 1). A literal is built straight into the hidden result pointer. A call whose result is returned is given that pointer as its own result pointer. A literal, a call's result or a string literal passed as an argument is passed as the temporary it was built in, which is already the caller's own copy.
  2. **Declarations take results in place** (Task 2). `v := f();`, `v : T = f();`, `a, v := g();` and `v := T.{...}` give the variable's own slot to the call, or build the literal there. This applies only when the program never takes the variable's address, which the checker records as `Ast_Var.address_taken`. Without that condition, a loop that kept a pointer or a view to the previous iteration's variable would see it overwritten while the call still reads it (Fact 7). `array_add`'s item that is such a variable is passed where it is.
  3. **Statements share temporaries** (Task 3). A temporary that lasts only to the end of its statement comes from a pool kept per procedure, and its slot is free again once the statement ends. A later statement reuses a free slot of the same type, size and alignment.
  4. **A returned local lives in the result memory** (Task 4, NRVO, settled by the maintainer). A local whose scope's every `return` gives it as the same aggregate result has no slot of its own: it is that result's memory, so `return v` copies nothing and `v, ok := forward(d - 1)` passes the caller's own result pointer down. It also needs no `defer` in its scope and no address taken (Decision 3). A debugger finds it through `result$`.

**Tech Stack:** C++ (unity build), unit tests (`tests/unit/test_ir.cpp`, `tests/unit/test_checker.cpp`), run-test cases (`tests/build`, `tests/run`, `tests/debug` expectations; no runner changes), Markdown spec.

**Spec:** GitHub issue #274 (`gh issue view 274 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These change:
- 10.4's **Aggregates** bullet (`:6127`): what the result pointer points at, and which arguments are copied (Tasks 1, 2);
- 10.3's **Local variables** bullet (`:6118`) and 10.8's **Locals** bullet (`:6272`): temporaries share slots between statements (Task 3);
- 10.4's **Aggregates** bullet, 10.3's **Local variables** bullet and 10.7's **Variables** bullet (`:6245`): a returned local lives in the result memory, and how a debugger shows it (Task 4).

Nothing else in the spec changes. 3.16 (`:954`) still says an `Any`'s copy lasts to the end of its statement, and 5.17 says a view of a temporary lasts until the procedure returns. Neither of those temporaries joins the pool (Decision 5).

## Global Constraints

- **Base:** `main` at `9c2aa8cd`. Every line number below was checked there.
  - Branch `issue/274-stack-frames`, worktree `C:\dev\rig-wt\274` (WSL: `~/rig-wt/274`), draft PR #302.
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-08-stack-frames.md`.
- **Unchanged:**
  - How Rig and C pass arguments and results across C's boundary: the registers and memory C reads (spec 7.6, 10.4).
  - The debug information of every parameter, of `result$`, and of every local but Task 4's, which lives in the caller's memory and is described there (Decision 3).
  - Optimised builds' pipeline (`default<O2>`) and the unoptimised codegen level (`LLVMCodeGenLevelNone`).
  - Messages, and every `.out`/`.err` under `tests/`, except the four debugger expectations Task 2 names.
  - README, `site/` and the modules' READMEs: none of them describes frames or temporaries.
- **Shapes and numbers.** All measurements are bytes of stack a recursion level takes. They come from `tests/build/stack_frames/frames.rig` (Task 1 writes it out in full), built unoptimised.
  - A bound is set from the Windows number, which is the larger one, plus at least 32 bytes of headroom. (After the review, the bounds became each system's own number plus 32, `#if OS == .WINDOWS`, since CI runs only on Linux.)
  - The test prints the same lines on both hosts.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included.
  - `lower.cpp`'s header (`:1-330`) describes each lowering rule. Each task updates the paragraphs it makes wrong.
- **Release notes:** a list in the PR body under `## Fixed`:
  - Unoptimised builds take far less stack in procedures that return structs, unions, tagged unions, strings or arrays. A call's result goes straight into the variable it declares, a returned literal is built where the caller wants it, and temporaries are shared between statements. A local a procedure returns lives in the memory its caller gave for the result, as C compilers do it ("named return value optimisation"). A recursive procedure returning a 96-byte tagged union and a `bool` took 400 bytes of stack a level on Windows, and now takes 96, as clang's C does (368 and 64 on Linux). A recursive JSON parser of that shape went from 1232 to 464 bytes a level (#274).
  - `#run` code takes less of the interpreter's 8 MB stack in the same way: a fuller parser of that shape went from 3840 to 2688 bytes a level, and the procedure above from 576 to 256.
  - Optimised builds gain too, as LLVM is left fewer copies to remove: that fuller parser went from 640 to 512 bytes a level.
  - Stepping out of a call whose result now goes straight into a variable (gdb's `finish`), or reading cdb's backtrace while that call is under way, shows the line after the call's, as clang's C does for a function returning a struct in memory, and as a call of a procedure with no result already did.
  - A local a procedure returns is shown through its caller's memory, `result$`. gdb shows it by value, as any local. On Windows it is shown as a pointer to its struct, as a struct parameter is: cdb's `dv /t` gives `struct Pair * p = 0x...`, and `p->b` names a field.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-274` on Windows, `~/rig-scratch/cache-274` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\274`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\274\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-274"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/274`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/274 issue/274-stack-frames`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/274 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-274
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\274\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #274` and the `## Fixed` list.
  - Labels `compiler` (the issue's) and `bug`; both go under "Compiler" in `.github/release.yml`. Milestone `6: Libraries` (the issue's).
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `9c2aa8cd`, 2026-12-07)

The probes used `C:\dev\rig\bin\rig.exe` and `~/rig/bin/rig` (main's builds) and the pinned clang. They also used a scratch clone with this plan's four changes, roughly written and each behind an environment variable, so that each step could be measured alone. None of the probe files is in the repository: the tasks write out what they need.

1. **The frames, measured** (`frames.rig` of Task 1, `rig build`, unoptimised; Windows / Linux, bytes a level):

   | shape | main | after Task 1 | after Task 2 | after Task 3 | after Task 4 | clang `-O0` |
   |---|---|---|---|---|---|---|
   | `forward` (the issue's: `v, ok := forward(d - 1); return v, ok;`) | 400 / 368 | 304 / 272 | 192 / 160 | 192 / 160 | 96 / 64 | 96 / 64 |
   | `single` (`-> Json_Value`, `v := single(d - 1); return v;`) | 400 / 368 | 304 / 272 | 192 / 160 | 192 / 160 | 96 / 64 | 80 / 48 |
   | `literals` (a literal returned on each way out) | 624 / 592 | 336 / 304 | 240 / 208 | 240 / 208 | 240 / 208 | 240 / 208 |
   | `chatty` (eight `say("...")` statements) | 336 / 304 | 208 / 176 | 208 / 176 | 96 / 64 | 96 / 64 | — |
   | `parse_value` (a recursive parser of nested arrays) | 1232 / 1184 | 704 / 656 | 512 / 464 | 464 / 416 | 464 / 416 | — |
   | a procedure with scalar results only, for comparison | 96 / 64 | 96 / 64 | 96 / 64 | 96 / 64 | 96 / 64 | 80 / 64 |

   - The clang column is the same C, compiled `-O0 -g`, with the `bool` result returned through a pointer. In it:
     - `return (Value){...}` is built straight into the `sret` memory;
     - `Value v = f(...)` passes `&v` as the `sret` pointer;
     - clang also applies NRVO, so `v` itself lives in the caller's `sret` memory. Task 4 does the same. `forward` then matches clang; the 16 bytes `single` still has over clang are slots C has no counterpart for, the context's among them (spec 7.10), and alignment (not broken down further).
     - `literals` and `parse_value` return a literal on some way out, so their variables are no NRVO candidates, in clang either.
   - **The issue's 752** was a larger procedure than `forward`. A fuller parser (bool, number and error branches, `sprint` for a message) measured 1648 / 1600 on main, and 576 / 528 with Tasks 1-3 (Task 4 doesn't apply: it returns literals too).
   - **Optimised (`optimize = true`), Windows:** `literals` 208 → 160 and the fuller parser 640 → 512 with Tasks 1-3; `forward` stays at 160 until Task 4, which brings it to 64.
2. **Where `forward`'s 400 bytes go** (the IR, dumped with `ir_print` from the probe build). The slots are:
   - the context's slot (8), `depth`'s (8), `marker` (1) and `ok` (1);
   - `v` (96);
   - the call's result temporary (96), copied into `v` after the call;
   - the literal's temporary (96), copied into `%0` by `return .{number = 1}, true;`;
   - `result$`'s slot for the debugger (8, `llvm_backend.cpp:1922-1926`).

   On top of those come Windows' 32 bytes of shadow space, the return address, the saved `rbp`, and FastISel's spills. Task 1 removes the literal's temporary and Task 2 the call's, which leaves `v` (Decision 3).
3. **Lowering makes a temporary for each of these:**
   - **The literal:** `lower_literal` (`src/lower.cpp:2292`) builds in `emit_slot` (`:1106`).
   - **The return:** `AST_RETURN` (`:4465-4505`) works the value out with `lower_value`, then `emit_put` copies it into the hidden pointer, `hidden++`.
   - **The call:** `lower_call_results` (`:3290`) gives every aggregate result an `emit_slot` (`:3318`, "never the place the result is going", header `:159-172`). `lower_multi_var` (`:4274-4300`) and `AST_VAR` (`:4367-4392`) then copy it into the variable.
   - **The argument:** `pass_argument` (`:2717`) copies every aggregate argument into a temporary of its own, a literal's or a call's temporary included.
   - **The item:** `lower_builtin_call` (`:2944-2948`) copies an item into a temporary of its own, a local variable included (comment `:2836-2840`: so that one of the array's own elements is read before the helper grows the array).
   - **Everything else:**
     - `emit_view` (`:1319`), a string literal's view among its uses;
     - `lower_view_of_resizable` (`:1398`);
     - `lower_value_address` (`:1462`): an `Any`'s copy, or `push_context`'s;
     - `lower_any`'s slot (`:1488`);
     - `lower_source_location` (`:1564-1572`);
     - `lower_logical`'s `i1` (`:1921`);
     - `lower_variadic_argument` (`:2812-2826`);
     - `emit_piece_slot` (`:1213`) where a call or a return uses it (`pass_c_argument`, `lower_call_results`' C result in registers, `AST_RETURN`'s pieces), and `pass_c_argument`'s memory copy (`:2770-2776`);
     - `emit_no_case`'s message buffer (`:3742`).
   - **The ones that must last longer:**
     - `view_of_copy` (`:1359`): the array a view of a temporary sees, which spec 5.17 keeps until the procedure returns;
     - the variables (`:4281`, `:4382`), the loops' iterators and indexes (`:4148-4149`, `:4202-4204`), the switch's `it` slot (`:3893`), and `push_context`'s slot (`:3596`);
     - `receive_c_parameter`'s slot (`:1228-1241`, an `emit_piece_slot` or an `emit_slot`): a `#c_call` procedure's aggregate parameter, which lives in it for the whole body and a debugger shows there.
4. **The backend** (`src/llvm_backend.cpp`):
   - It makes every `IR_LOCAL`'s alloca at the top of the entry block, whatever block the `IR_LOCAL` is in, and `build_instr` skips it (`:2026-2061`, `:1644`). So an `IR_LOCAL`'s value can be used in any block of its procedure.
   - The interpreter does the same: every `IR_LOCAL` is a slot of the frame, laid out at the call (`src/interp.cpp:19`, `:238-310`, `:964`).
   - `ir.h:13-19` still states the general rule that a value used outside its block comes from a block that dominates it.
5. **No pass shares slots unoptimised:**
   - The unoptimised build runs no IR pass at all and generates code at `LLVMCodeGenLevelNone` (`:2341`); `run_passes` (`:2481-2491`) runs `default<O2>` only with `optimize`.
   - LLVM's StackColoring, which shares the slots of allocas whose lifetimes don't overlap, belongs to the machine passes that run only above `-O0` (`TargetPassConfig::addMachineSSAOptimization`), and it needs `llvm.lifetime.start`/`end` markers, which Rig never emits (no `lifetime` anywhere in `src/`).
   - That is why the optimised parser still takes 640 bytes.
6. **The debuggers, with Tasks 1-3** (the probe's full runs: `run-tests` with `RIG_DEBUGGER_TESTS=required` on both hosts, and `unit-tests`):
   - **Windows:** 1951 passed, 2 failed. Both failures are cdb backtrace lines:
     - `tests/debug/operators` expects `operators.rig @ 54]` for `c := 2 * b;` and gets 55;
     - `tests/debug/break_at_allocation` expects `@ 21]` for `second := make_name();` and gets 22.
   - **Linux:** 1946 passed, 2 failed, both gdb `finish` lines:
     - `tests/debug/aggregates` expects `aggregates.rig:46` (then `:47`, `:48`, `:49`) and gets `:47` (then `:48`, `:49`, `:50`);
     - `tests/debug/c_by_value` expects `c_by_value.rig:50` and gets `:51`.
   - **Why:** each such call is now its statement's last instruction, so its return address is the next statement's first. cdb's `k` names the line of the return address, and gdb's `finish` stops there.
   - **clang's C does the same** (`kline/kc.c`): `Pair p = make();`, with a 32-byte `Pair` returned in memory, shows the next line in cdb's `k` and after gdb's `finish`. So does a call of a `void` function, in Rig today (`noisy();` shows line 7 for line 6) and in C.
   - **Everything else in `tests/debug` passes unchanged:** locals, `result$`, `print make(&q, context, 7)`, `ptype`, the `#c_call` and C by-value cases.
   - **Unit tests:** 17 fail, all on expected IR text that changes shape (Task 1's to Task 3's). (Read against the code, Task 1 also changes `a_runtime_error_call_is_a_panic`: its string literal argument is fresh, so its copy, `%5`, goes. Fact 11 counts it.) `struct_result_goes_through_a_hidden_pointer`, `view_of_a_literal_or_a_result_sees_a_copy`, `variadic_arguments_are_gathered_into_a_temporary`, `a_default_after_the_dots_is_passed_after_the_view`, `an_any_holds_a_places_address_or_a_copys`, `the_context_comes_after_the_result_pointers`, `an_array_procedure_calls_its_preload_helper`, `a_call_fills_in_its_own_place`, `a_builtin_passes_its_place`, `baked_arguments_have_no_code`, `symmetric_operands_are_worked_out_left_to_right`, `and_evaluates_its_right_side_only_when_needed`, `compiler_made_procedures_have_no_source`, `ir_passes_structs_to_c_on_linux`, `ir_passes_structs_to_c_on_windows`, `ir_lowers_c_call_bodies_by_value` and `ir_calls_c_call_values_with_their_own_signature`.
7. **Why Task 2 needs `address_taken`** (`alias/alias.rig`). The first loop does `cur := step(prev); prev = *cur;` with `step :: (p: *Pair) -> Pair { return .{p.b, p.a + p.b}; }`. The second does `next := step_view(seen); seen = next;`, with `seen : []int`.
   - Main prints `1 2 3 5 8 13` twice.
   - With the result written into `cur` (and `next`) directly, the first loop prints `1 0 0 0 0 0`: the literal zeroes `cur` while `p` still points at it. The second prints `1 2 4 8 16 32`.
   - Spec 8.6 (`:5356`) calls a pointer invalid only once its procedure has returned, so these programs are correct today, and must stay so.
   - `view_of_copy`'s comment (`lower.cpp:1341-1358`) guards the same hazard for views.
8. **What 3.16 says and what a test relies on.** With `Any` copies in the pool too, `tests/run/basic_print_values` crashed: `a : Any = "top"; show(a);` (`:146-147`) reads the copy after its statement, whose slot a later statement had taken.
   - Spec 3.16 (`:954`) says that copy "lives until the end of the statement holding the conversion", and using it later "is a memory error".
   - So the test relies on more than the spec promises. Kept out of the pool (Decision 5), the copy keeps a slot of its own, and the test passes.
9. **The interpreter** (`unit-tests --interpret`, the data stack's bytes a level): the fuller parser 3840 → 2688 and `forward` 576 → 368 with Tasks 1-3, and `forward` 256 with Task 4.
10. **Tests and helpers:**
    - **`tests/build/NAME/`:** `build.rig`, `expected.programs`, and `PROGRAM.out` for each program. A workspace's executable takes its first file's name, and nothing there is interpreted (`tests/runner.cpp:166-186`; `tests/build/options/build.rig`).
    - **`tests/run/NAME.rig`:** built and interpreted, with the same `.out` (`tests/runner.cpp:1-90`).
    - **IR tests:** `lower_source` (`tests/unit/helpers.cpp:195`) and `proc_ir` (`tests/unit/test_ir.cpp:172`). `lower_source` checks one file without Preload: a program using `array_add` or `Any` needs `lower_with_preload` (`helpers.cpp:220`), as `a_builtin_passes_its_place` does.
    - **Checker tests:** `check_src` (`tests/unit/test_checker.cpp:311`) and `local_named` (`:378`), which finds an `Ast_Var` by name in the last procedure. `check_src` has no Preload either: a program using `Any` or `push_context` (Preload's `Context`) needs `check_with_preload(&a, text, &tree)` (`helpers.cpp:205`), its `main` found with `top_level_named(tree, "main")` (`helpers.cpp:234`) and its locals with `find_local(main->body, name)` (`test_checker.cpp:369`).
    - **`Ast_Var`** is at `src/ast.h:457-472`. Generic instances get their own copies of it (`ast_clone`, `src/check_generic.cpp:1856`).
    - **The checker's places:**
      - `check_unary`'s `*` (`src/check_expr.cpp:2555`);
      - `convert_to_any` (`:649`);
      - `check_convert` (`:880`), with the array to view conversion in `type_converts` (`:1034`);
      - `expr_is_place` (`:3910`);
      - a declared `op=`'s `*x`, which `choose_assign_operator` (`:2485`) makes at `:2505-2511` and never checks again, so `check_unary` never sees it;
      - `check_push_context` (`src/checker.cpp:3058`, its place at `:3068`);
      - the `for` by pointer over a sequence: `check_sequence` (`checker.cpp:2966`), its place check at `:2978` (`:2938` is `check_range`'s refusal of `for *` over a range);
      - `check_tagged_switch` (`:3159`, its place at `:3160`);
      - an array's `.data`: `check_sequence_member` (`check_expr.cpp:4260`), its place check at `:4291` (`:4783` refuses `.data` through a pointer, and takes no address).
11. **Task 4, probed** (the scratch clone, NRVO roughly written in `lower_body`, `AST_VAR`, `lower_multi_var` and `declare_variables`; the rule of Decision 3 but for the address, which the clone has no mark for). Its numbers are Fact 1's last column.
    - **The full runs, all four tasks:**
      - Windows: `run-tests` 1951 passed, 2 failed, the same two cdb lines as Fact 6, with the local described either way (by value, and as a pointer: Fact 12).
      - Linux: 1946 passed, 2 failed, the same two gdb lines.
      - No other debugger expectation changes (no existing `.cdb.expect` or `.gdb.expect` names a local that Task 4 moves): `aggregates.rig`'s `make`, `little` and `both` each return a local, which Task 4 puts in the result memory, and both debuggers' scripts still pass. That includes cdb's `dv /t` in `make` and `.call aggregates!make(&q, context, 9)`, and gdb's `print make(&q, context, 7)`.
      - `unit-tests`: 18 fail on expected IR, Fact 6's 17 and `a_runtime_error_call_is_a_panic`.
    - **The rule matters** (`alias.rig` with the clone): without the address mark, Fact 7's loops break, as with Task 2 alone. Decision 3's `outlive` example shows why the address mark is needed for Task 4 itself.
12. **What a debugger shows for a local in the result memory** (`nrvo/nr.rig`: `make :: (n: int) -> Pair { p: Pair; p.a = n; p.b = n + 1; return p; }`, `Pair` four `int`s, 32 bytes, returned in memory on both systems; stopped at `return p;`; `q := make(5);` in `main`).
    - **Described by value through `result$`** (`#dbg_declare` on `result$`'s slot with `DIExpression(DW_OP_deref)`, as clang describes its NRVO variables):
      - **gdb (Linux):** `info locals` gives `p = {a = 5, b = 6, c = 0, d = 0}`, `print p.b` gives `6`, and `print &p` is `result$`'s value. `set var p.c = 42`, then `finish`, then `print q` gives `{a = 5, b = 6, c = 42, d = 0}`: what gdb writes is the caller's variable. Everything is right.
      - **cdb (Windows):**
        - LLVM writes CodeView's `S_DEFRANGE_REGISTER_REL_INDIR` (read from the object with a small parser of `.debug$S`).
        - `dv /t /v` gives `struct Pair p = struct Pair`, at the caller's `q`.
        - `?? p` and `dx p` show the four fields right, as do `dx p.b` (`6`) and `dx &p` (`result$`). `dx p.c = 42` writes `q.c`.
        - But cdb's C++ evaluator gets a field past offset 0 wrong:
          - `?? p.a` gives 5, while `?? p.b` gives `Memory access error`;
          - `?? &p` shows the right address but `??` for every field;
          - `?? p.c = 42` says 42, but `q.c` stays 0 and a later `?? p.c` reads 42 from somewhere else: the write went to some other memory.
        - A local in its own slot has none of these problems.
      - **Visual Studio's debugger (VS Code's on Windows):** not run here. `vsdbg` only starts with VS Code's signed handshake, and Visual Studio wasn't driven by hand. `llvm_backend.cpp:1847-1850` records that it doesn't read `S_DEFRANGE_REGISTER_REL_INDIR`, so it would leave `p` out of its Variables view.
    - **Described as a pointer** (the variable typed `*Pair`, on `result$`'s slot, plain, as an aggregate parameter is):
      - **cdb:** `dv /t` gives `struct Pair * p = 0x...` (`result$`'s value), and `?? p` and `dx p` show the fields under it. `?? p->b` and `dx p->b` give 6, and `?? p->c = 42` writes `q.c`. `dx p.b` is `Error: -> must be used on pointers and . on structures`, as for a parameter.
      - **Visual Studio:** as for an aggregate parameter, a pointer whose fields it shows (`llvm_backend.cpp:1838-1846`).
      - **gdb:** as for a parameter, `p = 0x...`, with `p.b`, `p->b` and `*p`.
13. **clang's C at `-O0` puts NRVO in C too** (the `forward` C of Fact 1: no alloca for `v`, `f` called with its own `sret` pointer). Its rule is the one Decision 3 takes: a return outside the variable's scope may return something else.

## Decisions

1. **Lowering, not LLVM passes.**
   - **StackColoring can't run unoptimised.** It is not in the `-O0` codegen pipeline, and it needs lifetime markers (Fact 5).
   - **`LLVMCodeGenLevelLess` for debug builds was rejected.** It would bring StackColoring, but also SelectionDAG in place of FastISel, MachineCSE, and branch folding and tail merging. Those merge code from different lines and move what a debugger steps through, and they slow every debug build.
   - **The interpreter benefits only from lowering.** It runs the same IR, and with lowering's changes `#run` recursion gets the same smaller frames (Fact 9).
   - **Lifetime markers for optimised builds** would help the optimised numbers too. That is a separate change, which this plan doesn't make.
2. **Only memory nothing else reaches becomes a destination.**
   - **A result pointer** points at a temporary of the caller's, or (Task 2) at a variable whose address the program never takes. A `#c_call` procedure's `sret` pointer is C's, which C's ABI makes noalias.
   - **So the callee's code can't read what `return` writes there,** and building a literal there, or passing the pointer on to a call it returns, gives exactly today's results.
   - **Assignments keep their temporaries.** `x = f(x)`, `a, b = f(b, a)` and `p.* = f()` may write a place the callee reads.
   - **Escape analysis, not a spec change,** for Task 2. The alternative was C's rule: the previous iteration's variable is gone. That rule would make Fact 7's programs, correct today, undefined. `address_taken` costs a flag and a handful of marks in the checker, and keeps every program's meaning.
3. **NRVO (Task 4), and which locals qualify.** A local `v` of procedure `P` lives in the memory of `P`'s `k`-th aggregate result (its `result$`, the IR's parameter `%k`) when all of these hold:
   - **`P` is a Rig procedure with a body.** A C signature's `sret` pointer is left alone: it has no `result$`, and C describes it.
   - **`v` is a local declared with `:=`, `:` or a multiple declaration,** not a global, an iterator or a case's `it`. Its type is the `k`-th aggregate result's type, the same `Type *`.
   - **Every `return` inside `v`'s scope gives `v` itself, by its name, as that result,** and there is at least one. The scope is the statements after `v`'s declaration in its block, and every block inside them. A return outside the scope, before the declaration or after the block, may return anything: `v` isn't alive there. This is clang's rule (Fact 13). It is what lets `forward`'s first `return .{number = 1}, true;` and `v`'s `return v, ok;` share the result memory.
   - **No `defer` inside `v`'s scope.** A return works its values out and then runs the defers (spec 6.12), so a deferred statement that changes `v` must not change what was returned, and with `v` in the result memory it would.
   - **`v`'s address is never taken** (`Ast_Var.address_taken`, Task 2). A pointer kept past `v`'s block is valid until `P` returns (spec 8.6). A return outside the scope then writes the result memory, which is `v`'s, while the pointer still reads it:
     ```rig
     outlive :: (c: bool) -> Pair {
         keep: *Pair;
         { r := Pair.{1, 2}; keep = *r; if c { return r; } }
         return .{keep.b, keep.a};   // with r in the result memory: zeroed, then read as 0, 0
     }
     ```
   - **`v` takes one result only:** with `return v, v`, the first.

   Two such locals for one result have scopes that don't overlap: if one's scope held the other's returns, those returns wouldn't give it.

   **Why the result memory is safe for `v`.** By Decision 2 it is memory `P`'s code can't reach any other way:
   - a temporary of the caller's;
   - a variable whose address the caller never takes (Task 2);
   - or the caller's own result memory, passed on by Task 1 or by Task 4, which is in turn one of these.

   So `P` sees `v` change only through `v`, as with a slot of its own, and the caller can't look before `P` returns:
   - `cur = build(*cur)` is an assignment, so it gets a temporary (Task 2 never gives an assignment's target);
   - in `cur := build(prev); prev = *cur;`, `cur`'s address is taken, so it gets a temporary too.

   Only a debugger sees the difference: stopped in `P`, it sees the caller's variable change as `v` does.

   **Its debugger description,** the one decision the maintainer settled (Settled by the maintainer, 2):
   - `v` is described on `result$`'s own slot, the one the backend already keeps (`llvm_backend.cpp:1921-1953`).
   - **On Linux** it is by value, with `DW_OP_deref`, and gdb is right in every way (Fact 12).
   - **On Windows** it is a pointer to its type, plain, as an aggregate parameter is: every Windows debugger reads that right (Fact 12). By value it would be wrong in cdb's `??` and, as recorded, missing in Visual Studio's.
4. **`array_add`'s item may be passed where it is** when it is a local variable whose address the program never takes. The comment's hazard (`lower.cpp:2836-2840`) is an item inside the array's own memory, and such a variable never is. The allocator the helper calls can't reach it either.
5. **The pool takes only what lasts to the end of its statement**, as 5.10 and 3.16 put it:
   - argument copies, call results, literals, views (a string literal's, an array place's, a resizable array's), `Any` slots, the gathered `..` arrays and their views, `#caller_location`'s temporaries, piece slots and C's memory copies, `lower_logical`'s `i1`, and `emit_no_case`'s buffer.
   - Not in it: variables, `view_of_copy`'s array (5.17: until the procedure returns), the loops' and the switch's slots, `push_context`'s slot, `receive_c_parameter`'s slot (a `#c_call` parameter's, for the whole body: so `emit_piece_slot` itself stays as it is, and its callers that make a temporary take one from the pool), and `lower_value_address`'s copy, the one an `Any` points at and `push_context`'s copy (Fact 8).
   - A temporary made by a compound statement's header (an `if`'s or `while`'s condition, a `for`'s range, a switch's value, a `push_context`'s copy) is held until the whole statement ends, so the statements inside it never take it.
   - `tests/run/basic_print_values.rig:146-147` relies on an `Any`'s copy past its statement, so the test and 3.16 disagree. The code here changes nothing about it. The documentation issue is filed as #301 (Notes); the plan files none.
6. **Debugger lines** (Fact 6): the four expectations change to what clang's C gives. Nothing is added after the call, such as a `nop` at its line. A `void` call already behaves this way, and gdb's `bt` and `up`, which look up the address before the return address, still show the call's own line.

## Review Focus

1. **A variable's address escaping in a way the checker doesn't mark.** Then Task 2 writes into memory the callee reads (Fact 7). The ways are `*v` and `*v.f`/`*v[i]`, a view of `v` or of an array inside it, an `Any` of it as a place, `push_context v`, `for *` over it, a switch on it (its `it`), an array's `.data`, and `v op= e` calling a declared `op=`, which is given `*v` (the checker makes that `*v` itself, `choose_assign_operator`, and `check_unary` never sees it). Pinned by Task 2's checker test, one check for each, and by `tests/run/results_in_place.rig`'s loops.
2. **Writing results in place.**
   - **Assignments keep their temporaries.** `cur = step(*cur)` and `a, b = rot(*a, *b)` read the target while the result is being built. Pinned by `results_in_place.rig`.
   - **C's boundary.** A C function returning in memory now writes straight into a variable: raylib's `Matrix`, and `tests/debug/c_by_value`'s `twice`. A `#c_call` procedure returning in memory builds its literal in C's `sret` memory. A result C returns in registers still goes through its piece slot. Pinned by `tests/run/c_by_value`, `c_call_by_value`, `tests/build/optimised_c` and the raylib tests, unchanged, and by Task 1's IR test of a `#c_call` return.
3. **A temporary that outlives its statement.**
   - **Sources:** `view_of_copy`'s array kept in a view variable, an `Any`'s copy kept in a variable, a switch on a call's result whose cases read `it`, a `for` over a call's result, and `push_context` of a literal.
   - **Pinned by:** Task 3's IR tests and `results_in_place.rig`'s Task 3 lines, plus the whole of `tests/run` built and interpreted.
4. **The debugger still shows every local, and `result$`.**
   - Only the four line expectations of Fact 6 may change, and only in Task 2.
   - Task 1, Task 3 and Task 4 leave every existing `tests/debug` expectation as it is.
   - Task 4's local is shown as Decision 3 says, on each system. Pinned by `tests/debug/returned_variable`.
5. **Task 4's rule** (Decision 3), each condition a way to return the wrong value:
   - a `defer` in the local's scope that changes it after `return v` (`results_in_place`'s `nrvo defer`);
   - a pointer to it kept past its block (`nrvo outlive`);
   - a return in its scope giving something else, which must keep it out;
   - a destination the callee reads through a pointer (`nrvo assigned`, `nrvo kept`, `nrvo swapped`).

   Pinned by Task 4's IR tests and those lines.

---

### Task 1: Returns write into the result pointer

**Files:**
- Modify `src/lower.cpp`:
  - `lower_literal` (`:2292-2330`) becomes `lower_literal_into` plus a wrapper;
  - the new helpers go after `lower_call` (`:3463-3470`), with `is_fresh_value` and `lower_value_into` declared before `lower_builtin_call` (`:2930`), which uses both for its item, as `lower_call_results` uses `is_fresh_value`;
  - `lower_call_results` (`:3290-3460`) takes destinations and passes fresh arguments uncopied;
  - `lower_builtin_call`'s item (`:2944-2948`);
  - `AST_RETURN` (`:4465-4505`);
  - the header: `:159-172` (struct results and parameters), `:286-293` (defers: "its aggregates copied into the caller's temporaries"), and `lower_call_results`' comment example `v := make(3);` (`:3236-3241`).
- Modify `docs/rig-spec.md:6127`.
- Create:
  - `tests/build/stack_frames/build.rig`, `frames.rig`, `expected.programs` and `frames.out`;
  - `tests/run/results_in_place.rig` and `.out`.
- Test: `tests/unit/test_ir.cpp`: new tests after `struct_result_goes_through_a_hidden_pointer` (`:2178`), and that test's expected `make` updated.

**Interfaces:**
- Produces, all `static` in `src/lower.cpp`:
  - `s32 lower_literal_into(Lowering *l, Ast_Literal *literal, s32 at)`:
    - builds the literal at `%at`, zeroing it first as today (a struct's, union's or tagged union's), and gives `at`;
    - `lower_literal(l, literal)` is `lower_literal_into(l, literal, emit_slot(l, literal->type))`.
  - `Ast_Literal *made_literal(Ast *e)`: the literal `e` is, `AST_LITERAL` itself, or `Ast_Member.made` or `Ast_Dot_Name.made` (`Shape.empty`, `.none`); null otherwise.
  - `Ast_Call *aggregate_call(Ast *e)`:
    - the call `e` is: an `AST_CALL`, or a declared operator's `Ast_Unary.call`, or `Ast_Binary.call` when not `negated`;
    - only a call with exactly one result (`call_result_count`) that isn't a built-in's (`call->builtin`); null otherwise.
  - `bool is_fresh_value(Ast *e, Type *t)`: `e`'s value, lowered at type `t`, is a temporary of its own that nothing else sees. All of these must hold:
    - `t` is an aggregate;
    - `e->type == t`;
    - `e` isn't a constant;
    - `e->to_any == ANY_NONE`;
    - `e` is a `made_literal`, an `aggregate_call`, or an `AST_STRING`.
  - `void lower_value_into(Lowering *l, Ast *e, Type *t, s32 at)`: `e`'s value, of aggregate type `t`, put into `%at`, which nothing `e` reads can reach.
    - A `made_literal` is built there.
    - An `aggregate_call` is given `at` as its result pointer (`lower_call_results`' `into`). When the result came back elsewhere (a C result in registers, in its piece slot), it is copied.
    - Anything else is `emit_put(l, t, lower_value(l, e, t), at)`.
  - `lower_call_results(Lowering *l, Ast_Call *call, Array<s32> *results, s32 first, const s32 *into = nullptr)`:
    - `into`, when given, holds one entry per result: an address for that aggregate result's pointer (a Rig result's, or a C `sret`'s), or -1 for a temporary;
    - `results[i]` is then `into[i]`.

- [ ] **Step 1: Write the failing tests**
  - **`tests/build/stack_frames/`.**
    - `build.rig`: `#import "Compiler";` and `#run { w := create_workspace("frames"); add_build_file(w, "frames.rig"); }`. Its comment says: the frames of an unoptimised build, the default, which is what issue #274 is about.
    - `expected.programs`: `frames`.
    - `frames.rig` (as probed, Fact 1), with these bounds in Task 1: `forward` 336, `single` 336, `literals` 368, `chatty` 240, `parse_value` 768.
      ```rig
      // How much stack a level of recursion takes in an unoptimised build
      // (issue #274): procedures that return aggregates, in the shapes whose
      // frames grew, each measured as the distance between a local's address
      // at two depths of the same recursion. Each line says the frame is within
      // its bound, or how big it is. A bound is Windows' frame (Linux's is
      // smaller) and some room, so a frame that grows past it is a regression.
      #import "Basic";

      Json_Member :: struct { name: string; value: Json_Value; }
      Json_Object :: struct { members: [..]Json_Member; index: [6]int; }
      Json_Value :: union #tagged {     // 96 bytes, as rig-json's
          none: void;
          boolean: bool;
          number: float64;
          text: string;
          array: [..]Json_Value;
          object: Json_Object;
      }

      OUTER :: 300;
      INNER :: 200;
      outer_at: s64;
      inner_at: s64;

      note :: (depth: int, at: s64) {
          if depth == OUTER { outer_at = at; }
          if depth == INNER { inner_at = at; }
      }

      report :: (name: string, bound: int) {
          bytes := (outer_at - inner_at) / (OUTER - INNER);
          if bytes <= bound {
              print("{}: at most {} bytes a level\n", name, bound);
          } else {
              print("{}: {} bytes a level, more than {}\n", name, bytes, bound);
          }
      }

      forward :: (depth: int) -> Json_Value, bool {
          marker: u8;
          note(depth, cast(s64) *marker);
          if depth == 0 { return .{number = 1}, true; }
          v, ok := forward(depth - 1);
          return v, ok;
      }

      single :: (depth: int) -> Json_Value {
          marker: u8;
          note(depth, cast(s64) *marker);
          if depth == 0 { return .{number = 1}; }
          v := single(depth - 1);
          return v;
      }

      literals :: (depth: int) -> Json_Value, bool {
          marker: u8;
          note(depth, cast(s64) *marker);
          if depth == 0 { return .{number = 1}, true; }
          elements: [..]Json_Value;
          child, ok := literals(depth - 1);
          if !ok { return .none, false; }
          return .{array = elements}, true;
      }

      said := 0;
      say :: (s: string) { said += s.count; }
      chatty :: (depth: int) -> int {
          marker: u8;
          note(depth, cast(s64) *marker);
          say("one"); say("two"); say("three"); say("four");
          say("five"); say("six"); say("seven"); say("eight");
          if depth == 0 { return 0; }
          return chatty(depth - 1) + 1;
      }

      Parser :: struct { text: string; position: int; depth: int; message: string; }

      peek :: (p: *Parser) -> u8 {
          if p.position >= p.text.count { return 0; }
          return p.text[p.position];
      }

      fail :: (p: *Parser, message: string) {
          if p.message.count == 0 { p.message = message; }
      }

      parse_value :: (p: *Parser) -> Json_Value, bool {
          marker: u8;
          note(OUTER - p.depth, cast(s64) *marker);
          c := peek(p);
          if c == "["[0] {
              p.position += 1;
              p.depth += 1;
              elements: [..]Json_Value;
              while true {
                  element, ok := parse_value(p);
                  if !ok { return .none, false; }
                  array_add(*elements, element);
                  c = peek(p);
                  if c == ","[0] { p.position += 1; continue; }
                  if c == "]"[0] { p.position += 1; break; }
                  fail(p, "expected ',' or ']' after an array's element");
                  return .none, false;
              }
              p.depth -= 1;
              return .{array = elements}, true;
          }
          if c == "1"[0] {
              p.position += 1;
              return .{number = 1}, true;
          }
          fail(p, sprint("unexpected byte {}", c));
          return .none, false;
      }

      main :: () {
          forward(OUTER);
          report("forward", 336);
          single(OUTER);
          report("single", 336);
          literals(OUTER);
          report("literals", 368);
          chatty(OUTER);
          report("chatty", 240);
          b: String_Builder;
          builder_init(*b);
          for 0..OUTER { append_string(*b, "["); }
          append_string(*b, "1");
          for 0..OUTER { append_string(*b, "]"); }
          p: Parser;
          p.text = builder_to_string(*b);
          parse_value(*p);
          report("parse_value", 768);
      }
      ```
      The `say` calls go one to a line in the file, as eight statements. The source above folds them for length only. Add a comment at each shape saying which temporaries it pins: `forward` the issue's, `single` the `sret` one, `literals` a literal on each way out, `chatty` a statement's temporaries, and `parse_value` all of them.
    - `frames.out`: the five lines `forward: at most 336 bytes a level`, `single: at most 336 bytes a level`, `literals: at most 368 bytes a level`, `chatty: at most 240 bytes a level` and `parse_value: at most 768 bytes a level`.
  - **`tests/run/results_in_place.rig`,** compiled and interpreted. Its header comment says: results and literals written straight where they go, whatever the callee reads (issue #274, spec 10.4). Every line passes on `main` already: it guards Decision 2 against Tasks 1-3. It declares `Pair :: struct { a: int; b: int; }`, `step :: (p: *Pair) -> Pair { return .{p.b, p.a + p.b}; }` and `step_view :: (v: []int) -> [2]int { return .[v[1], v[0] + v[1]]; }`, and each part prints one line, its name, a colon and the numbers, each loop running `for 1..6`:
    - **`pointer: 1 2 3 5 8 13`:** `first := Pair.{0, 1}; prev := *first;`, then in the loop `cur := step(prev); prev = *cur;`, printing `cur.b`.
    - **`view: 1 2 3 5 8 13`:** `start : [2]int = .[0, 1]; seen : []int = start;`, then `next := step_view(seen); seen = next;`, printing `next[1]`.
    - **`assigned: 1 2 3 5 8 13`:** `cur := Pair.{0, 1};`, then `cur = step(*cur);`: an assignment's target, read by the callee while it builds the result.
    - **`swapped: 3 1`:** `rot :: (p: *Pair, q: *Pair) -> Pair, Pair { return .{q.a, q.b}, .{p.a, p.b}; }`; `a := Pair.{1, 2}; b := Pair.{3, 4}; a, b = rot(*a, *b);`, printing `a.a` and `b.a`: targets the callee reads.
    - **`returned: 1 1 1 0 true`:** `again :: (p: *Pair) -> Pair { return step(p); }` and `flip :: (p: *Pair) -> Pair, bool { return .{p.b, p.a}, true; }`, each given `*first` (`{0, 1}`), printing `again`'s `a b`, then `flip`'s `a b` and its bool.
    - Task 2 and Task 3 add lines (below).
  - **`tests/unit/test_ir.cpp`:**
    - **`TEST(a_return_builds_its_literal_in_the_result)`.** Source: `Vec2`, `make :: (x: int) -> Vec2 { return Vec2.{cast(float) x, 2}; }`, `pair :: (x: int) -> bool, Vec2 { return true, .{1, 2}; }` and `main`.
      - `proc_ir(ir, "make")` has no `local 8 align 4` and no `copy %0`, and has `zero %0, 8` and `store f32 %4, %0` (the values renumbered: `%3` the load of `x`, `%4` its `sitofp`). Write its whole text with `CHECK_STR`, as `:2198` does.
      - `pair`'s literal is built at `%0` the same way.
    - **`TEST(a_return_passes_its_result_pointer_on)`.** `again :: (x: int) -> Vec2 { return make(x); }`: `proc_ir(ir, "again")` contains `call @make(%0, ` and no `local` and no `copy`.
    - **`TEST(a_fresh_argument_is_passed_as_its_own_copy)`.** With `use :: (v: Vec2, s: string) -> float { return v.x; }`:
      - `use(Vec2.{1, 2}, "hi")` and `use(make(1), "hi")` each make exactly one `local 8 align 4` (counted in `main`'s IR) and one `local 16 align 8`, with no `copy` between the literal or the call and the call of `use`;
      - `use(v, s)` with variables still copies each, `copy %` twice.
    - **`TEST(a_c_call_procedure_builds_its_memory_result_in_place)`.** A `#c_call` procedure returning a 64-byte struct, which C returns in memory on both targets (`lower_source(&a, ..., TARGET_WINDOWS_X64)` and `TARGET_LINUX_X64`): its `return .{...}` stores at `%0`, with no `copy %0`.
    - **`TEST(an_array_add_builds_a_literal_item_in_its_temporary)`.** `array_add(*a, Vec2.{1, 2});` makes one `local 8 align 4` for the item, and no `copy` into it. `array_add` is Preload's: lowered with `lower_with_preload` (Fact 10).

- [ ] **Step 2: Run them to see them fail**
  - `run-tests` fails `tests/build/stack_frames`: `forward: 400 bytes a level, more than 336`, and the other four the same way. On Linux the numbers are 368, 368, 592, 304 and 1184.
  - `tests/run/results_in_place`, compiled and interpreted, passes.
  - The five unit tests fail on their IR.

- [ ] **Step 3: The helpers and `lower_literal_into`** (Interfaces), in `src/lower.cpp`. Each comment says:
  - what "fresh" means: a temporary of the expression's own, which nothing else has seen;
  - why a destination must be memory nothing the expression reads can reach (Decision 2).

- [ ] **Step 4: Use them**
  - **`AST_RETURN`:** an aggregate result of a Rig procedure, or a C signature's `sret` one, is `lower_value_into(l, ret->values[i], t, hidden++)`. The order stays as it is: each value in turn, then the defers.
  - **`lower_call_results`:**
    - `into` (Interfaces);
    - in the fixed-arguments loop and the defaults' loop, a Rig parameter (`!c_params`) whose argument `is_fresh_value` is passed as `lower_value`'s temporary, with no `pass_argument`;
    - `first` (a derived op=) and a `#symmetric` operator's `left` stay as they are.
  - **`lower_builtin_call`'s item:** a fresh item is `lower_value_into` the item's temporary.
  - **The comments:**
    - the header's `:159-172`: the result pointer is "memory of the caller's that the callee can't reach otherwise: `return` writes there, building a literal there or passing it on as a returned call's", and a literal or call result passed as an argument is "the caller's copy already";
    - `:286-293`: "its aggregates written into the caller's result memory";
    - `lower_call_results`' example (`:3236-3241`) and `AST_RETURN`'s comment.

- [ ] **Step 5: The spec, 10.4's Aggregates bullet (`:6127`).**
  - "An aggregate argument is passed as a pointer to a copy the caller makes; the callee only reads it." gains: "A literal, a call's result or a string literal is passed as the temporary it was built in, which is such a copy already."
  - "each pointing at a temporary of the caller's that `return` copies the value into, and that the caller copies to its destination after the call" becomes: "each pointing at memory of the caller's that the callee's code can't reach any other way, a temporary that the caller copies to its destination after the call: `return` writes the value there, a literal built there, and a call whose result it returns given that pointer as its own."

- [ ] **Step 6: Update the expected IR, and run everything on Windows**
  - **The unit tests** of Fact 6 that fail now, and `a_runtime_error_call_is_a_panic` (its string argument's copy), fail only on the literal or argument temporaries that went away. Update each expected text, and check that each change is only that.
  - **Expected:**
    - `--self-test`: OK;
    - `unit-tests`: all pass;
    - `run-tests`: `0 failed`, `tests/build/stack_frames` printing `at most` five times, and `tests/run/results_in_place` passing, built and interpreted;
    - every `tests/debug` case passes unchanged.
  - **Mutation check,** made, built and run, then undone: the single assignment (`AST_ASSIGN` with `TOKEN_EQUAL`) uses `lower_value_into` its target's address, and `lower_multi_assign` passes each target's address as `into`. `results_in_place`'s `assigned` and `swapped` lines change.

- [ ] **Step 7: Commit, push, Linux**
  ```bash
  git add src/lower.cpp docs/rig-spec.md tests/unit/test_ir.cpp tests/build/stack_frames tests/run/results_in_place.rig tests/run/results_in_place.out
  git commit -m "Build returned literals and results in the caller's result memory"
  git push
  ```
  Then run the Linux block: all pass. `frames.out` is the same on Linux (Fact 1's Task 1 column: 272, 272, 304, 176 and 656, all within their bounds).

### Task 2: Declarations take their results in place

**Files:**
- Modify:
  - `src/ast.h:457-472`: `Ast_Var.address_taken`;
  - `src/checker.h`: `mark_address_taken`'s declaration, beside `expr_is_place`'s (`:2068`);
  - `src/check_expr.cpp`: `mark_address_taken` after `expr_is_place` (`:3910`), and its calls at `:2555`, `:649`, `:880-1040` (the array-to-view conversion of a place), the `.data` member (`check_sequence_member`, `:4291`) and a declared `op=`'s `*x` (`choose_assign_operator`, `:2505-2511`);
  - `src/checker.cpp`: its calls at `:3068`, `:2978` (`check_sequence`'s `for *`) and `:3160`;
  - `src/lower.cpp`:
    - `AST_VAR` (`:4367-4392`) and `lower_multi_var` (`:4274-4300`) and their comments;
    - `lower_builtin_call`'s item (`:2944-2948`) and its comment (`:2836-2840`);
    - the header `:159-172`.
  - `docs/rig-spec.md:6127`.
  - `tests/build/stack_frames/frames.rig` and `frames.out`: the bounds.
  - `tests/run/results_in_place.rig` and `.out`: three lines more.
  - The four debugger expectations of Fact 6: `tests/debug/aggregates.gdb.expect`, `c_by_value.gdb.expect`, `operators.cdb.expect` and `break_at_allocation.cdb.expect`.
- Test: `tests/unit/test_checker.cpp` (after the tests using `local_named`, `:378`) and `tests/unit/test_ir.cpp`.

**Interfaces:**
- Consumes Task 1's `is_fresh_value`, `lower_value_into` and `lower_call_results(..., into)`.
- Produces:
  - **`bool address_taken;`** in `Ast_Var`: a local's address becomes a value of the program somewhere in its procedure, so something other than its name may reach it. The checker sets it, and lowering reads it. An instance's copy starts with the generic's (`ast_clone`), which errs only toward true.
  - **`void mark_address_taken(Ast *place);`** (`check_expr.cpp`, declared in `checker.h`): sets `address_taken` on the variable `place` is part of.
    - It walks `AST_MEMBER` whose operand isn't a pointer, `AST_INDEX` whose operand is an array (not a view, a resizable array or a pointer), and a `using` name's `through`, down to an `AST_NAME` whose `decl` is an `Ast_Var`.
    - Any other place (through a pointer, a view's element) reaches no variable's own memory, and marks nothing.
  - **It is called at each way an address escapes** (Review Focus 1):
    1. `*e`, in `check_unary` (`:2555`), once `check_addressable` passes;
    2. an array place converted to a view, implicitly (`check_convert`, wherever `type_converts`' array-to-view rule applies to an `e` that is `expr_is_place`) or by a cast, and a spread `..e`;
    3. `convert_to_any`, when `to_any` is `ANY_PLACE` (`:649`);
    4. `check_push_context`, when `is_place` (`checker.cpp:3068`);
    5. a `for` by pointer over a place (`check_sequence`, `checker.cpp:2978`);
    6. `check_tagged_switch` on a place (`checker.cpp:3160`): its cases' `it` is the member's address;
    7. an array place's `.data` (`check_sequence_member`, `check_expr.cpp:4291`);
    8. `x op= e` calling a declared `op=`, which is given `*x`: `choose_assign_operator` makes that `*x` itself (`check_expr.cpp:2505-2511`) and never checks it, so `check_unary` never marks it. The `op=` may keep the pointer, as any procedure given one may.

- [ ] **Step 1: Write the failing tests**
  - **`tests/unit/test_checker.cpp`, `TEST(a_variables_address_is_taken_by_each_way_it_escapes)`.** One program, which uses Preload's `Any` and `Context`, so checked with `check_with_preload` (Fact 10), each variable found in `main` (`top_level_named`, `find_local`):
    - **true for:** `p := *a;`; `q := *b.x;` (`b` a struct); `r := *c[1];` (`c` an `[2]int`); `v : []int = d;` (`d` an `[2]int`); `sum(e)` (`sum :: (xs: []int) -> int`); `x : Any = f;`; `push_context g { }` (`g` a `Context` copy); `for * h { }`; `if k == { case .a; case; }` (`k` a tagged union); `ptr := m.data;` (`m` an `[2]int`); `o += 1;` (`o` a struct with `operator += :: (p: *T, n: int)` declared);
    - **false for:** `n` read, assigned, passed by value (`use(n)`), indexed (`n[0]` of an array read), its field read (`s.x`), iterated by value (`for t { }`), switched on through a pointer (`if u.* == ...` with `u` a pointer: `u` itself isn't a struct), and given an `Any` of a copy (`show(n.x + 1)`).
  - **`tests/unit/test_ir.cpp`:**
    - **`TEST(a_declaration_takes_its_calls_result_in_place)`.** Source as `struct_result_goes_through_a_hidden_pointer`'s (`:2185-2196`).
      - `main`'s `v := make(3);` is `call @make(%0, ...)`, `%0` being `v`'s `local 8 align 4`, with no other `local 8 align 4` before the next statement and no `copy %0`.
      - `ok, w := split(v);` passes `w`'s slot as `split`'s result pointer.
      - A third declaration, `u := Vec2.{1, 2};`, builds at `u`'s slot.
    - **`TEST(a_variable_whose_address_is_taken_gets_its_result_through_a_temporary)`.** `v := make(3); p := *v;`: a temporary, `call @make(%t, ...)`, then `copy %v, %t, 8`.
    - **`TEST(an_assignment_gets_its_result_through_a_temporary)`.** `v = make(3);` and `a, b = swap(b, a);` keep their temporaries and copies, as today.
    - **`TEST(array_add_passes_a_local_item_where_it_is)`,** with `lower_with_preload`.
      - `array_add(*a, v);` passes `v`'s slot, with no `local 8 align 4` for the item;
      - `array_add(*a, a[0]);` and `array_add(*a, w)` with `w`'s address taken (`q := *w;`) still copy.
  - **`tests/build/stack_frames`:** the bounds become `forward` 224, `single` 224, `literals` 272 and `parse_value` 560, in `frames.rig` and `frames.out`. `chatty` keeps 240.
  - **`tests/run/results_in_place.rig`,** lines that pass on `main` too and guard the marks (Review Focus 1). Each prints its name and `1 2 3 5 8 13`, as `pointer` does:
    - **`any`:** `kept : Any = first;`, then in the loop `cur := step_any(kept); kept = cur;`, with `step_any :: (a: Any) -> Pair { p := cast(*Pair) a.value_pointer; return .{p.b, p.a + p.b}; }`;
    - **`data`:** `d := start.data;`, then `next := step_data(d); d = next.data;`, with `step_data :: (p: *int) -> [2]int { return .[p[1], p[0] + p[1]]; }`;
    - **`by pointer`:** `q := start.data;`, then `next := step_data(q); for * next { if it_index == 0 { q = it; } }`.

- [ ] **Step 2: Run them to see them fail**
  - Add the field first, false everywhere, so the checker test compiles: it then fails at its first `true`.
  - The IR tests fail on the temporaries.
  - `tests/build/stack_frames` fails with `forward: 304 bytes a level, more than 224` and three more such lines.

- [ ] **Step 3: The mark** (Interfaces), with the field's comment saying what reads it and why (issue #274: a result written in place must be memory nothing else reaches; `lower.cpp`'s `AST_VAR`).

- [ ] **Step 4: Lowering**
  - **`AST_VAR`:** with a value, `!var->address_taken` and `is_fresh_value(var->value, var->type)`, the value is `lower_value_into(l, var->value, var->type, slot)`, at the same point the value is worked out today (before the hiding scope), and no `emit_put` follows.
  - **`lower_multi_var`:** `into[i]` is `slots[i]` for each aggregate variable whose address isn't taken (the checker made each name's type its result's), and -1 otherwise. A result that came back in its own slot isn't copied.
  - **`lower_builtin_call`'s item:** an `AST_NAME` with no `through` whose `decl` is a local `Ast_Var` (not `is_global`, not a case's `it`, `is_case_member`, which is the member inside the switched union, not memory of its own), not `address_taken`, of the element's type and with no `to_any`, is passed as `lower_address`. Its comment says why that is safe (Decision 4).
  - **The header's `:159-172`:** "or the variable a declaration gives it to, when the program never takes that variable's address (Ast_Var.address_taken)".

- [ ] **Step 5: The spec, 10.4 (`:6127`).** After the result-pointer sentence of Task 1, add:

  > A declaration that takes the call's result, `v := f();` or `n, v := g();`, gives the variable's own memory instead, and nothing is copied after the call, when the program never takes the variable's address (with `*`, as a view, as an `Any`, by `push_context`, `for *`, a switch's `it`, `.data` or a declared `op=`), so the callee's code still can't reach it; a declaration of a literal, `v := Vec2.{1, 2};`, builds it there.

- [ ] **Step 6: The debugger expectations** (Fact 6, Decision 6). On each host, run `run-tests` and change only these lines:
  - `aggregates.gdb.expect`: the four `finish` locations of `make`, `little`, `name` and `both` each move one line on (`aggregates.rig:47` with `l := little(7);`, and so on, the last `aggregates.rig:50` with `s := sum(q);`);
  - `c_by_value.gdb.expect`: `twice`'s `finish` at `c_by_value.rig:51`, and the source line gdb prints under it, `u := UIF.{i = 41};`;
  - `operators.cdb.expect`: `operators.rig @ 55]`;
  - `break_at_allocation.cdb.expect`: `break_at_allocation.rig @ 22]`.

  Each test's header comment gains one sentence: a call whose result goes straight into its variable is its statement's last instruction, so the caller is shown at the next statement's line, as clang's C is.

- [ ] **Step 7: Update the expected IR, and run everything on Windows**
  - **The unit tests** of Fact 6 that fail on a declaration's temporary: update each expected text, and check that each change is only that.
  - **Expected:** all pass, with `tests/build/stack_frames` within the new bounds (Windows 192, 192, 240, 208 and 512).
  - **Mutation checks,** each made, built and run, then undone:
    - **`AST_VAR` and `lower_multi_var` ignoring `address_taken`:** `results_in_place`'s "pointer" line prints `1 0 0 0 0 0`, and "view" prints `1 2 4 8 16 32` (Fact 7).
    - **Each of the eight `mark_address_taken` calls taken out in turn:** the checker test fails at that way's check. The mark that guards it fails a `results_in_place` line too: `*` "pointer", the view "view", `Any` "any", `.data` "data" and `for *` "by pointer".

- [ ] **Step 8: Commit, push, Linux**
  ```bash
  git add src/ast.h src/checker.h src/check_expr.cpp src/checker.cpp src/lower.cpp docs/rig-spec.md tests/unit/test_checker.cpp tests/unit/test_ir.cpp tests/build/stack_frames tests/run/results_in_place.rig tests/run/results_in_place.out tests/debug/aggregates.gdb.expect tests/debug/c_by_value.gdb.expect tests/debug/operators.cdb.expect tests/debug/break_at_allocation.cdb.expect
  git commit -m "Give a declaration's result its variable when no address escapes"
  git push
  ```
  Then run the Linux block: all pass (160, 160, 208, 176 and 464).

### Task 3: Statements share their temporaries

**Files:**
- Modify:
  - `src/lower.cpp`:
    - `Lowering` (`:466-611`): the pool;
    - `emit_temporary` and `emit_temporary_bytes` after `emit_slot` (`:1100-1112`);
    - `lower_statement` (`:4364`): marks and releases;
    - `lower_body` (`:5760-5765`, which `ir_lower_modify` uses too) and `ir_lower_run`'s own set-up (`:6155`), beside `l->locals.count = 0`: the pool emptied, `temporaries` and `held` both. `lower_body` asserts `held.count == 0` once its body is lowered. The set-up can't assert it: `#run e`'s operand, which `ir_lower_run` lowers outside any statement (`:6165-6176`), keeps what it took held, and `lower_waiting` then lowers other bodies;
    - every site of Decision 5's list (Fact 3) moved to `emit_temporary` or `emit_temporary_bytes`;
    - the header: `:23-29`, `:215-225` (a literal's temporary and `..`'s arrays: "one per call lowered"), and `:250-266` (`Any`: "Both slots are the procedure's, one per conversion lowered");
  - `src/ir.h:13-19`: an `IR_LOCAL`'s value is the frame's from the call's start, usable in any block;
  - `docs/rig-spec.md:6118` and `:6272`;
  - `tests/build/stack_frames/frames.rig` and `frames.out`: the bounds;
  - `tests/run/results_in_place.rig` and `.out`: three lines more.
- Test: `tests/unit/test_ir.cpp`.

**Interfaces:**
- Consumes Task 1's helpers, which take their temporaries from here once the sites move.
- Produces, `static` in `src/lower.cpp`:
  - In `Lowering`:
    - `struct Temporary { s32 slot; Ir_Type type; s64 size; u32 align; bool held; };`
    - `Array<Temporary> temporaries;`: every pooled `IR_LOCAL` of the procedure being lowered;
    - `Array<s32> held;`: indexes into `temporaries`, in the order taken.
    - A linear search is enough: the pool only ever holds as many as one statement needs at once, per type, size and alignment.
  - `s32 emit_temporary_bytes(Lowering *l, Ir_Type type, s64 size, u32 align)`:
    - a free pooled slot of that `IR_LOCAL` type (`IR_VOID` for bytes, `size` and `align` then its), now held;
    - or a new `IR_LOCAL`, held;
    - its address.
  - `s32 emit_temporary(Lowering *l, Type *t)`: `emit_temporary_bytes` for a slot of `t`, as `emit_slot` makes one.
  - `lower_statement` records `l->held.count` on entry. On every way out it frees what was taken after that (`held` set false, popped). Its body moves to `lower_statement_body` with the same parameters.

- [ ] **Step 1: Write the failing tests**
  - **`tests/unit/test_ir.cpp`:**
    - **`TEST(temporaries_are_shared_between_statements)`.** `use(Vec2.{1, 2}, "a"); use(Vec2.{3, 4}, "b");` in `main`: one `local 8 align 4` and one `local 16 align 8` in `main`'s IR, each used by both calls.
    - **`TEST(a_statements_temporaries_are_its_own)`.** `both(Vec2.{1, 2}, Vec2.{3, 4});` makes two `local 8 align 4`.
    - **`TEST(a_compound_statements_header_keeps_its_temporaries)`.** `if near(Vec2.{1, 2}) { use(Vec2.{3, 4}, "a"); }` and `for xs(Vec2.{5, 6}) { use(Vec2.{7, 8}, "b"); }`: the header's literal and the body's are different slots. The two statements may share theirs with each other.
    - **`TEST(a_view_or_an_anys_copy_keeps_its_own_slot)`,** with `lower_with_preload` (`Any` is Preload's).
      - `s : []int = pair(); t : []int = pair();` (`pair :: () -> [2]int`): two `local 16 align 8` arrays that each view sees (`view_of_copy`), different;
      - `a : Any = 1; b : Any = 2;`: two `local i64` copies.
  - **`tests/build/stack_frames`:** `chatty` 128 and `parse_value` 496, in `frames.rig` and `frames.out`.
  - **`tests/run/results_in_place.rig`,** lines that pass on `main` and pin Review Focus 3:
    - **`view kept: 1 2 2 3`:** `pair :: (n: int) -> [2]int { return .[n, n + 1]; }`; `s : []int = pair(1); t : []int = pair(2);`, printing both views' elements: each still sees its own array;
    - **`any kept: 7 x`:** `a : Any = 7; b : Any = "x";`, then printing both (Fact 8);
    - **`switched: 2`:** `Circle :: struct { r: int; }`, `Shape :: union #tagged { circle: Circle; empty: void; }`, `shape :: (r: int) -> Shape { return .{circle = .{r}}; }`; `if shape(2) == { case .circle; step(*first); print(..., it.r); case; }` (a tagged union's switch must handle every member, so `case;` takes `.empty`): the switched call's temporary still holds the circle while the case's statement makes temporaries of its own.

- [ ] **Step 2: Run them to see them fail**
  - The IR tests fail on the counts.
  - `tests/build/stack_frames` prints `chatty: 208 bytes a level, more than 128` and `parse_value: 512 bytes a level, more than 496`.
  - `results_in_place` passes.

- [ ] **Step 3: The pool** (Interfaces).
  - The fields' comment says:
    - what a statement's temporaries are and why they can be shared (5.10, 3.16, 5.17's exceptions);
    - that a header's are held by its statement;
    - that slots are per procedure, emptied by the set-up, and that every statement frees what it took, so a body ends with nothing held (asserted), while `#run e`'s operand, lowered outside any statement, holds its own until the next set-up.
  - `emit_temporary`'s comment says which temporaries never come from it (Decision 5).

- [ ] **Step 4: Move the sites** of Decision 5 to `emit_temporary`/`emit_temporary_bytes`: the list in Fact 3, minus the ones it says must last longer. `lower_value_address`'s copy stays `emit_slot`, with a sentence saying why (Fact 8).

- [ ] **Step 5: The IR's rule, and the spec**
  - **`ir.h:13-19`:** after "A value used outside its own block must come from a block that runs before it ...", add: "but an IR_LOCAL's, its slot's address, which is the frame's from the call's start (the backend's allocas are all in the entry block, the interpreter lays the slots out at the call), so lowering may use one slot again in a later statement, in any block (lower.cpp's temporaries)."
  - **10.3 (`:6118`):** after "however often the block that declares it runs.", add:

    > The temporaries a statement makes, a call's result, a literal, an argument's copy, a string's or an array's view, an `Any` and the array a call's `..` arguments are gathered into, last until the statement ends, and the statements after it use the same slots for theirs; a statement holding others (an `if`, a loop, a switch, a `push_context`) keeps its own condition's, range's or value's until it ends. An array a view of a temporary sees (section 5.17), and the copy an `Any` of a value that isn't a place points at (section 3.16), keep slots of their own.

  - **10.8 (`:6272`):** "one slot per local and per temporary" becomes "one slot per local and per temporary slot (temporaries share slots between statements, section 10.3)".

- [ ] **Step 6: Update the expected IR, and run everything on Windows**
  - **The unit tests** of Fact 6 that still fail on shared temporaries: update each expected text, and check that each change is only a slot used again.
  - **Expected:** all pass, `tests/build/stack_frames` at 96 and 464 for `chatty` and `parse_value`, and every `tests/debug` case passes as after Task 2.
  - **Mutation checks,** each made, built and run, then undone:
    - **`lower_statement` freeing nothing:** the IR tests' shared-slot counts fail, and `chatty` is 208 again.
    - **`lower_value_address`'s copy from the pool:** `results_in_place`'s "any kept" line fails, and so does `tests/run/basic_print_values` (Fact 8).
    - **`view_of_copy` from the pool:** "view kept" fails.

- [ ] **Step 7: Commit, push, Linux**
  ```bash
  git add src/lower.cpp src/ir.h docs/rig-spec.md tests/unit/test_ir.cpp tests/build/stack_frames tests/run/results_in_place.rig tests/run/results_in_place.out
  git commit -m "Share a statement's temporaries with the statements after it"
  git push
  ```
  Then run the Linux block: all pass (64 and 416).

- [ ] **Step 8: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

- [ ] **Step 9: The issue's repro.** Run the issue's repro (`forward` alone, printing its bytes a level) on both hosts: 192 on Windows, 160 on Linux.

### Task 4: A returned local lives in the result memory

**Files:**
- Modify:
  - `src/ir.h`:
    - `Ir_Var_Kind` (`:524-536`): `IR_VAR_RESULT`;
    - the header's "Variables" paragraph (`:172-200`): such a variable, and that it has no `IR_LOCAL`;
  - `src/ir.cpp:470-477`: its name, `result`, for `ir_print_debug`;
  - `src/lower.cpp`:
    - `Lowering` (`:466-611`): the returned locals;
    - `add_local_var` (`:732`);
    - `lower_body` (`:5760`): finds them;
    - `AST_VAR` (`:4367`) and `lower_multi_var` (`:4274`);
    - `lower_value_into` (Task 1): nothing to copy when the value is already at `at`;
    - the header's `:159-172`;
  - `src/llvm_backend.cpp`:
    - `declare_variables` (`:1901-1990`): `result$`'s slots made before the variables' storage, then such a variable declared on its result's slot;
    - the comment `:1805-1880`: a bullet for it;
  - `docs/rig-spec.md`: 10.3 `:6118`, 10.4 `:6127`, 10.7 `:6245`;
  - `tests/build/stack_frames/frames.rig` and `frames.out`: the bounds;
  - `tests/run/results_in_place.rig` and `.out`: the `nrvo` lines.
- Create `tests/debug/returned_variable.rig`, `.gdb`, `.gdb.expect`, `.cdb` and `.cdb.expect`.
- Test:
  - `tests/unit/test_ir.cpp`, after Task 2's tests;
  - `tests/unit/test_llvm.cpp`, beside the debug-information tests that read `llvm_ir_text` for a given target (`:2551`, `:3215`).

**Interfaces:**
- Consumes:
  - Task 1's `lower_value_into` and `lower_call_results(..., into)`;
  - Task 2's `Ast_Var.address_taken`, and its `AST_VAR` and `lower_multi_var`, which give a fresh value's call or literal the variable's slot.
- Produces:
  - **`IR_VAR_RESULT`:** a local living in an aggregate result's memory. `Ir_Var.value` is the result pointer, a `ptr` parameter, `%k`.
  - **In `Lowering`:** `struct Returned_Local { Ast_Var *var; s32 pointer; };` and `Array<Returned_Local> returned_locals;`, emptied and filled by `find_returned_locals` at each `lower_body`.
  - **`static void find_returned_locals(Lowering *l, Ast_Proc *source)`:** Decision 3's rule, for a Rig procedure (`!l->proc->c_abi`) with aggregate results.
    - It walks `source->body`'s statements and the blocks inside them: a block, an `if`'s and an `else`'s, a loop's body, a switch's cases, a `push_context`'s block and a taken `#if` branch.
    - A taken `#if` branch makes no block of its own (spec 4.9; `lower_statement`'s `AST_IF_DIRECTIVE`): a variable it declares is in scope until the enclosing block ends, so that variable's scope takes in the statements after the `#if` too, their returns and defers included.
    - At each `AST_VAR`, and each name of an `AST_MULTI_VAR`, of an aggregate type, it collects the `return`s and finds any `defer` in the statements after it in its block, and in the blocks inside them.
    - Before that, a first walk keeps only the variables some `return` names, so the second walk looks at few.
  - **`static s32 returned_local_pointer(Lowering *l, Ast_Var *var)`:** the result pointer `var` lives at, or -1.
  - **`AST_VAR` and `lower_multi_var`:** the slot of a variable with a result pointer is that parameter, `%k`, and no `IR_LOCAL` is made for it. Everything after is as for any slot: the zeroing, Task 2's call or literal given it in place, `Lowering.locals`.
  - **`add_local_var`:** gives `IR_VAR_RESULT` for such a variable.
  - **`declare_variables`:** for an `IR_VAR_RESULT` variable, the storage is `pointer_slots[v->value]`, `result$`'s slot.
    - On `TARGET_LINUX_X64` it is declared with its type and the expression `DW_OP_deref`, built with `LLVMDIBuilderCreateExpression` of the one operation `0x06`.
    - On `TARGET_WINDOWS_X64` it is declared as `debug_pointer` of its type, with the plain expression (Decision 3, as the maintainer settled).

- [ ] **Step 1: Write the failing tests**
  - **`tests/unit/test_ir.cpp`:** with `Vec2` and `lower_source`, each test checks `proc_ir` of the procedure, and `ir_print_debug`'s variable line where it says where the local is.
    - **`TEST(a_returned_local_lives_in_the_result)`.** `make :: (x: int) -> Vec2 { p: Vec2; p.x = cast(float) x; return p; }`: no `local 8 align 4`, `zero %0, 8`, the store at `%0`, `ret` with no `copy`. `p` is `result %0`.
    - **`TEST(a_returned_local_takes_its_own_result)`.** `two :: () -> bool, Vec2, Vec2 { a: Vec2; b: Vec2; return true, a, b; }`: `a` is `result %0` and `b` `result %1`. `same :: () -> Vec2, Vec2 { a: Vec2; return a, a; }`: `a` is `result %0`, and `copy %1, %0, 8`.
    - **`TEST(a_return_before_a_locals_declaration_doesnt_count)`.** `either :: (c: bool) -> Vec2 { if c { return .{9, 9}; } r: Vec2; return r; }`: `r` is `result %0`.
    - **`TEST(a_local_some_return_in_its_scope_doesnt_give_keeps_its_slot)`.** `r: Vec2; if c { return .{1, 1}; } return r;`: `r` has its `local 8 align 4`.
    - **`TEST(a_returned_local_with_a_defer_or_its_address_taken_keeps_its_slot)`.** `r: Vec2; defer r.x = 2; return r;` keeps its slot, and so does `r: Vec2; p := *r; return r;`. A `defer` before `r`'s declaration doesn't count: `defer g = 1; r: Vec2; return r;` puts `r` at `%0`.
    - **`TEST(a_returned_local_passes_its_result_pointer_down)`.** `forward :: (d: int) -> Vec2, bool { if d == 0 { return .{1, 1}, true; } v, ok := forward(d - 1); return v, ok; }`: the call is `call @forward(%0, ` and the procedure has no `local 8 align 4`.
  - **`tests/unit/test_llvm.cpp`, `TEST(a_returned_local_is_described_through_result)`.** `make` above, `llvm_ir_text` for each target:
    - **`TARGET_LINUX_X64`:** `p`'s `#dbg_declare` is on the same `ptr` as `result$`'s, with `!DIExpression(DW_OP_deref)`, and `p`'s `DILocalVariable` has the `Vec2` struct type;
    - **`TARGET_WINDOWS_X64`:** on the same slot, with `!DIExpression()`, and its type a `DW_TAG_pointer_type` to `Vec2`.
  - **`tests/debug/returned_variable`.** Its header comment says what it pins: a local the procedure returns lives in the caller's memory, `result$` (spec 10.4, issue #274); gdb shows it by value and cdb as a pointer to it (spec 10.7); what a debugger writes there is the caller's.
    - `returned_variable.rig`:
      ```rig
      Pair :: struct { a: int; b: int; c: int; d: int; }
      puts :: (s: *u8) -> s32 #foreign libc;

      make :: (n: int) -> Pair {
          p: Pair;
          p.a = n;
          p.b = n + 1;
          return p;
      }

      main :: () {
          q := make(5);
          puts("made");
      }
      ```
      Add the comment above the code: 32 bytes, so C and Rig return it in memory on both systems.
    - `.gdb`: `break returned_variable.rig:L` (`L` the line of `return p;`), `run`, `info locals`, `print p.b`, `print &p == result$`, `set var p.c = 42`, `finish`, `print q`.
    - `.gdb.expect`: `p = {a = 5, b = 6, c = 0, d = 0}`, `= 6`, `= 1`, `{a = 5, b = 6, c = 42, d = 0}`.
    - `.cdb`: the three `l+` lines the other `.cdb` files start with, `bp` at the same line, `g`, `dv /t`, `?? p->b`, `?? p == result$`, `?? p->c = 42`, `gu`, `?? q`.
    - `.cdb.expect`: `struct Pair * p = 0x`, `int64 0n6`, `bool true`, then `+0x010 c                : 0n42`.
  - **`tests/build/stack_frames`:** `forward` 128 and `single` 144, in `frames.rig` and `frames.out`.
  - **`tests/run/results_in_place.rig`,** lines that pass on `main` and pin Decision 3, compiled and interpreted, with `build :: (p: *Pair) -> Pair { r: Pair; r.a = 7; r.b = p.a + p.b; return r; }`:
    - **`nrvo assigned: 7 3`:** `cur := Pair.{1, 2}; cur = build(*cur);`, printing `cur.a cur.b`. `r` is written before `p` is read, and `p` is the assignment's target.
    - **`nrvo kept: 3 10 17 24 31 38`:** `prev := *first;` (`first` `{1, 2}`), then for 1..6 `cur := build(prev); prev = *cur;`, printing `cur.b`.
    - **`nrvo swapped: 3 1`:** `build_two :: (p: *Pair, q: *Pair) -> Pair, Pair { x: Pair; y: Pair; x.a = q.a; y.a = p.a; return x, y; }`; `a := Pair.{1, 2}; b := Pair.{3, 4}; a, b = build_two(*a, *b);`.
    - **`nrvo defer: 1`:** `deferred :: () -> Pair { r: Pair; r.a = 1; defer r.a = 2; return r; }`.
    - **`nrvo other return: 9 5`:** `either :: (c: bool) -> Pair { if c { return .{9, 9}; } r: Pair; r.a = 5; return r; }`, printing `either(true).a` and `either(false).a`.
    - **`nrvo outlive: 2 1 1 2`:** Decision 3's `outlive`, given `false` and then `true`.
    - **`nrvo recursion: 4 10 true`:** `count_down :: (n: int) -> Pair, bool { if n == 0 { return .{0, 0}, true; } v, ok := count_down(n - 1); v.a += 1; v.b += n; return v, ok; }`, given 4.

- [ ] **Step 2: Run them to see them fail**
  - The IR and LLVM tests fail on the slots and the declares.
  - `tests/debug/returned_variable` fails under both debuggers: `p` is shown by value from its own slot, and `q.c` stays 0.
  - `tests/build/stack_frames` prints `forward: 192 bytes a level, more than 128` and `single: 192 bytes a level, more than 144`.
  - `results_in_place` passes.

- [ ] **Step 3: Lowering** (Interfaces).
  - `find_returned_locals`'s comment gives Decision 3's conditions, each with the program it keeps right.
  - `Returned_Local`'s comment says why the result memory is safe for the local: no code of the procedure reaches it any other way (Decision 2).

- [ ] **Step 4: The IR and the backend**
  - **`IR_VAR_RESULT`:** its comment says the local has no `IR_LOCAL`, and its value is the result pointer.
  - **`declare_variables`:** make `pointer_slots` first, so the storage loop can use them.
  - **The comment `:1805-1880`** gains a bullet:
    - what each debugger shows, from Fact 12;
    - why Windows describes it as a pointer: cdb's `??` misplaces a field of an `S_DEFRANGE_REGISTER_REL_INDIR` variable and writes elsewhere, and Visual Studio leaves such a variable out;
    - why Linux describes it by value: gdb reads `DW_OP_deref` right, as for clang's NRVO.

- [ ] **Step 5: The spec**
  - **10.4 (`:6127`),** after Task 2's sentence:

    > A local the procedure returns has no memory of its own when every `return` in its scope gives it, by its name, as the same aggregate result, no `defer` is in its scope, and the program never takes its address: it lives in that result's memory, so `return v` copies nothing, and `v, ok := f(n - 1);` gives `f` the procedure's own result pointer. A `return` outside its scope may give that result anything else.

  - **10.3 (`:6118`),** after "however often the block that declares it runs.": "A local the procedure returns may live in its caller's memory instead (section 10.4)."
  - **10.7 (`:6245`):**
    - "It points at the caller's temporary, which holds the value only once `return` has copied it there." becomes: "It points at the caller's memory for the result, a temporary or the variable the call declares, which holds the value once `return` has written it there, or, when a local the procedure returns lives there (section 10.4), as that local changes."
    - Add: "Such a local is described where it lives, through `result$`. On Linux it is by value, so gdb's `info locals` and `print p.b` show it as any local's. On Windows it is a pointer to its type, as a struct parameter is, so cdb's `dv /t` is `struct Pair * p = 0x...` and `?? p->b` its field: described by value, cdb's `??` would misplace its fields, and Visual Studio's debugger would leave it out. On both, `&p` is `result$`, and what a debugger writes into it is the caller's variable."

- [ ] **Step 6: Update the expected IR, and run everything on Windows**
  - **The unit tests** that fail on a returned local's slot, if any: update each expected text, and check that each change is only that. (Neither of the two this step once named is one: `struct_result_goes_through_a_hidden_pointer`'s `split` returns a parameter, which Task 4 leaves alone, and `a_runtime_error_call_is_a_panic` changes in Task 1.)
  - **Expected:**
    - all pass;
    - `tests/build/stack_frames` at 96 and 96 for `forward` and `single`;
    - `tests/debug/returned_variable` passes under cdb, and every other `tests/debug` case as after Task 2.
  - **Mutation checks,** each made, built and run, then undone:
    - **`find_returned_locals` ignoring `defer`:** `nrvo defer` prints 2.
    - **Ignoring `address_taken`:** `nrvo outlive` prints `0 0 1 2`.
    - **Requiring nothing of a return in the local's scope:** with `either` changed so that one such return gives a literal, the IR test `a_local_some_return_in_its_scope_doesnt_give_keeps_its_slot` fails.
    - **Windows described by value:** the `.cdb.expect` fails at `struct Pair * p`.

- [ ] **Step 7: Commit, push, Linux**
  ```bash
  git add src/ir.h src/ir.cpp src/lower.cpp src/llvm_backend.cpp docs/rig-spec.md tests/unit/test_ir.cpp tests/unit/test_llvm.cpp tests/build/stack_frames tests/run/results_in_place.rig tests/run/results_in_place.out tests/debug/returned_variable.rig tests/debug/returned_variable.gdb tests/debug/returned_variable.gdb.expect tests/debug/returned_variable.cdb tests/debug/returned_variable.cdb.expect
  git commit -m "Keep a returned local in its caller's result memory"
  git push
  ```
  Then run the Linux block: all pass, `forward` 64 and `single` 80, and `tests/debug/returned_variable` passes under gdb.

- [ ] **Step 8: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

- [ ] **Step 9: The issue's repro.** On both hosts: 96 on Windows, 64 on Linux. Put the table of Fact 1, with the Task 4 column and clang's, in the PR body.

## Notes

**The documentation issue** (Decision 5, Fact 8) is filed as #301: `basic_print_values` reads an `Any`'s copy after its statement, which spec 3.16 calls a memory error.

## Settled by the maintainer

1. **NRVO is in #274, as Task 4:** a local the procedure returns lives in the caller's result memory, to bring the issue's shape to clang's frame (96 bytes a level on Windows, 64 on Linux).
2. **Windows describes an NRVO'd local as a pointer** (`Pair *`, read with `p->b`), as a large struct parameter is, so cdb reads and writes it correctly; Linux describes it by value through `result$`, which gdb shows as the struct.

## Questions for the maintainer

None.
