# A #run calling a foreign procedure whose library failed: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #360. A `#run` that calls a `#foreign` procedure, or takes its value, when the procedure's library declaration failed doesn't run, and says nothing more. Today it runs, and adds `#run failed: runtime error: 'RtlComputeCrc32' isn't in the C library at compile time` or `... crc has no dynamic library here (looked for ...)` after the declaration's own error.

**Architecture:** The `#run` walk's `walk_proc` (`src/check_run.cpp`) refuses a foreign procedure that has no usable library. That covers two cases:
- its `#foreign` names something other than `libc` but the checker found no library (`Ast_Proc.library` null);
- the library it found had an error in its own check, or was kept by the parser after its missing `;` (a new `Ast_Library.syntax_error`, set by `parse_library`), recorded in a new `Ast_Library.had_errors`, which `check_library` sets the way `resolve_global` sets `Ast_Var.had_errors` (and `check_body` folds in `Ast_Proc.syntax_error`).

Lowering asserts it never meets either, as #324 and #350 did. One task.

**Tech Stack:** C++ (the Rig compiler, a unity build), Rig test programs, the `run-tests` and `unit-tests` runners.

**Spec:**
- GitHub issue #360 (`gh issue view 360 </dev/null`).
- `docs/rig-spec.md`:
  - 7.8 (`:3895`): "Before it runs, everything it reaches is checked: the procedures its operand calls or takes as values, ... When any of that has errors, they are reported where they are, and the `#run` doesn't run. It says nothing more".
  - 7.6's **`#run`** paragraph (`:3810`): a library's procedure is looked for only in its library's dynamic file.
  - 7.6, **Libraries** (`:3758`, the paragraph starting "`rig build` looks for these files"): "The string is checked with the program, before any `#run` runs (section 7.8)".

  The spec already implies the fix: a foreign procedure's library declaration is part of what its call needs. Decision 5 adds a few words to 7.8 to say so.

## Global Constraints

- **Base:** `main` at `e2454e5f`. Every line number below was checked there.
  - Branch `issue/360-run-failed-library`, worktree `C:\dev\rig-wt\360` (WSL: `~/rig-wt/360`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-19-run-failed-foreign-library.md`.
- **Commits** as Nuno Silva (check `git config user.email` first). No `Claude-Session`, `Co-Authored-By` or session-link lines in commits or the PR.
- **Release notes:** label `bug`, milestone `7: Tools`. The PR body has a `## Fixes` line:
  - A `#run` that calls a `#foreign` procedure whose `#library` or `#system_library` declaration has an error no longer runs. Only the declaration's error is printed, with no extra `#run failed` (#360).
- **LLVM** stays at the pinned 23.1.5.
- **Builds:** `build.bat` (Windows) and `./build.sh` (Linux, in WSL), with `RIG_LLVM_DIR` and `VCToolsInstallDir` set as for every build.
  - Run one heavy build or test suite at a time.
  - While iterating, use `bin/run-tests --only TEXT` and `bin/unit-tests FILTER`.
- **Comments** follow the house style: what the code means, in Rig's terms, naming the spec section.

## Facts (checked at `e2454e5f`)

1. **How `#foreign` finds its library.**
   - The parser keeps the name after `#foreign` (`Ast_Proc.foreign_library`, `src/parser.cpp:4080`).
   - `check_signature` calls `find_foreign_library` (`src/checker.cpp:4657`, body `:4174-4187`). That sets `Ast_Proc.library` (`src/ast.h:355-357`) only when the name finds an `Ast_Library`.
   - `libc` is never looked up (`:4175`). The library stays null, meaning the C runtime.
2. **Where the link fails.** For every other name, `find_foreign_library` leaves `library` null in these cases:
   - **Silently, because the mistake was said elsewhere:**
     - the name finds a broken entry (`:4182`). The parser gave up on `crc :: #system_library ;`, `#library,static "x"` or `#system_library,dynamic "x"` (`parse_library`, `src/parser.cpp:4571-4618`, returns null and the broken entry keeps the name). Any other declaration of that name that the parser gave up on does the same.
     - the name was found nowhere, and the program lost a file (`:4183`, `Checker.lost_a_file`). That happens after a failed `#load`, a top-level `#if` whose condition failed, or a top-level `#if` given up for its missing `{` that swallowed the library's line.
     - an ambiguous name already said (`check_said_ambiguous`).
     - a decider's name declared in a branch (`check_in_a_branch`).
   - **With an error at the name:** "'kernel' isn't a library; declare one with #library or #system_library" (`:4185-4187`). That error is counted to the signature, so `Ast_Proc.had_errors` is set (`resolve_signature`, `:4740`). `walk_proc` already refuses it (`src/check_run.cpp:217`).
3. **A library whose string was refused is still linked.** `check_library` (`src/checker.cpp:4207-4231`) runs before the declaration pass (`check()`, `:6524-6529`). It reports:
   - an empty string;
   - a zero byte;
   - a slash in a system library's name;
   - a library called `libc`.

   It still makes `written_base`, and nothing records the error. So `Ast_Proc.library` points at a library with an error.

   Likewise a library missing only its `;` (`crc :: #system_library "nope"` and a newline) is kept whole by `parse_library` (`src/parser.cpp:4569-4570`'s comment, the `else` at `:4613-4620`): `expected ';', found identifier 'f'` at the next line's first token, and nothing records it on the library. On main a `#run` calling into it then adds `#run can't call 'h': semi has no dynamic library here (looked for C:\WINDOWS\system32\nope.dll)` (checked).
4. **Why the `#run` goes ahead.**
   - `walk_proc` (`src/check_run.cpp:216-234`) checks `is_broken`, the signature and `had_errors`, and nothing about the library. A foreign procedure has no body to walk.
   - Lowering (`declare_proc`, `src/lower.cpp:6053-6055`) gives the procedure a library index only when `source->library` is set. Otherwise it stays -1: libc.
   - The interpreter (`interp_c_function`, `src/interp.cpp:502-520`) then looks the C name up in the C runtime. That gives `'RtlComputeCrc32' isn't in the C library at compile time`, on Windows and on Linux alike.
   - When the C runtime does have that name, the call **runs silently in the wrong library**. Example: `m :: #system_library ; cbrt :: (x: float64) -> float64 #foreign m; R :: #run cbrt(27.0); a: [cast(int) R - 4]int;`. On main this prints the declaration's error and then `an array's count can't be negative (-1)`, so `cbrt` ran and gave 3.
   - With Fact 3's library, the interpreter loads its bad path. That gives `#run can't call 'RtlComputeCrc32': crc has no dynamic library here (looked for C:\WINDOWS\system32\.dll)`, or on Linux `(looked for lib.so and lib.so.N in /usr/lib/x86_64-linux-gnu, ...)`. A zero byte cuts the name: `nt\0dll` looks for `nt.dll`.
5. **`Ast_Proc.had_errors` is the wrong place to record this.** It means the procedure's own signature or body reported an error (`src/ast.h:369-371`). Other code reads it:
   - a bound name of a procedure with errors has no type (`src/check_expr.cpp:1296`);
   - an operator's declaration rules read it (`src/checker.cpp:4742-4750`).

   The library's mistake belongs to another declaration, as a constant's does when a `#run` names it (`Ast_Const.had_errors`, read by `walk_node`).
6. **Shapes checked on main** (`bin/rig.exe check`, and the Linux `~/rig-scratch/base360` debug build of `e2454e5f`). Each has `crc32 :: (crc: u32, data: *u8, n: u32) -> u32 #foreign crc "RtlComputeCrc32"; CRC :: #run crc32(0, "hello", 5);`. On main each adds a `#run failed` after the error shown. With the prototype, only the error shown is printed. Windows and Linux give the same errors. The `#run failed` texts differ by system only for the string shapes.
   - `crc :: #system_library ;`: `1:24: expected a string after #system_library, as in opengl :: #system_library "opengl32";`. On both systems main adds `'RtlComputeCrc32' isn't in the C library at compile time`. The issue's Linux text, `crc has no dynamic library here`, comes from the empty-string and given-up-`#if` shapes.
   - `crc :: #library,static "lib/crc";`: `unknown #library modifier 'static'; the one there is is 'dynamic'`.
   - `crc :: #system_library,dynamic "ntdll";`: `#system_library takes no modifier: ...`.
   - `#if OS == .WINDOWS` with its `{` missing, the library on the next line: `expected '{', found identifier 'crc'`.
   - `#if NOPE == 3 { crc :: ...; }`: `unknown identifier 'NOPE'`.
   - `#load "missing.rig";` declaring nothing else: `cannot read 'missing.rig': ...`.
   - `crc :: (a: int {` (a broken procedure of that name): `expected ')', found '{'`.
   - `crc :: #system_library "";`, `"a/ntdll"`, `"nt\0dll"`, `#library ""`: the string's error. Main adds `crc has no dynamic library here (looked for ...)`.
   - `crc :: #system_library "nope"` with no `;` (the settled question): `expected ';', found identifier ...` at the next line. Main adds `crc has no dynamic library here (looked for ...nope...)`. Not in the prototype: Task 1 adds it.
   - A module `crcmod` declaring `crc :: #system_library ;` or `""` and `crc32`, with `CRC :: #run crc32(...)` in the main file: the module's error.
   - **Already refused on main, unchanged:** `crc :: 3;` ("'crc' isn't a library"), a library in a branch not taken ("isn't a library"), and an ambiguous `crc` from two imports ("'crc' is both a's ... and b's").
   - **Not refused, rightly:** a library named `libc` with an error. `#foreign libc` never looks it up, so the C runtime is called.
7. **Reached from every `#run` site.** The same knock-on appears through:
   - a constant's `#run`, a global's, an array count's, a body's (`x := #run crc32(...)`);
   - a body's `#if #run ... == 1`;
   - a generic's `#run`;
   - a procedure value (`f := crc32; return f(...);`);
   - a `#modify` block (`#modify failed: ...`);
   - a build program's workspace (`rig build build.rig` with `create_workspace`/`add_build_file`);
   - trusted `rig lsp-check`.

   With the prototype, every one of them gives only the declaration's error, on both systems. Untrusted `rig lsp-check` runs nothing, so it is already right. A top-level `#run` is never run by `rig check`, and `rig build` doesn't run it when the program has errors. It printed nothing extra on main either.
8. **A whole-program build has no knock-on.** `rig build` of `crc :: #system_library ; empty :: #library ""; ... main :: () { crc32(0, "hello", 5); e(); }` prints the two declaration errors and exits 1, on main and with the fix. It stops before lowering, and looks for no library files.

## Decisions

1. **The walk refuses a foreign procedure with no usable library.** In `walk_proc`, right after the signature line (`src/check_run.cpp:217`), `find_foreign_library` has run by then. Add:

   ```cpp
   if (proc->is_foreign && (proc->library ? proc->library->had_errors : !string_eq(proc->foreign_library, str("libc")))) return false;
   ```

   - A null library for a name other than `libc` always follows an error that was said: at the name (Fact 2, already `had_errors`), or elsewhere (Fact 2's silent cases).
   - Rejected: setting `proc->had_errors` in `find_foreign_library`'s silent paths. Fact 5 says why.
   - Rejected: a new `Ast_Proc` flag. `library` and `foreign_library` already carry it, as `is_constant` carried #350's.
   - Rejected: refusing every `#run` in a program that lost a file. That is too broad: it would hide genuine `#run` failures in code that has nothing to do with the lost file.
2. **`Ast_Library.syntax_error` and `Ast_Library.had_errors`** (the settled question, below).
   - `bool syntax_error;` after `is_dynamic` (`src/ast.h:1167`), the parser's. Its comment: its `;` was missing, said by the parser (`parse_library`); it's kept, its name declared and its string checked, but a `#run` never calls into it (spec 7.8, 9.2), as for a procedure with a syntax error (`Ast_Proc.syntax_error`).
   - `parse_library` sets `library->syntax_error = true;` in its `else` (`src/parser.cpp:4613`), where `expect(p, TOKEN_SEMICOLON)` failed. The library is still returned, so its name stays declared and nothing else of the recovery changes.
   - `bool had_errors;` after it. Its comment: the checker's; its check (`check_library`) said a mistake (its name, or its string's), or the parser did (`syntax_error`), so a `#run` that calls one of its procedures doesn't run (spec 7.8).
   - `check_library` takes `s64 errors = c->diag->error_count;` first, and ends with `library->had_errors = c->diag->error_count != errors || library->syntax_error;`, as `check_body` folds in `Ast_Proc.syntax_error` (`src/checker.cpp:4028`). That is an assignment, so a re-check (the server's) recomputes it.
   - `Ast_Library` is never cloned (`ast_clone`'s `case AST_LIBRARY: break;` falls to its assertion, `src/ast.cpp:1289-1291`), so `ast_clone` needs nothing. The dump (`src/ast.cpp:806`) doesn't show the flag; it needs nothing either.
   - Rejected: returning null from `parse_library` after the missing `;` (a broken entry, as a constant's). The maintainer settled that the library stays declared and is recorded as having the error; the recovery after a missing `;` stays as it is.
3. **Lowering asserts**, as #324 and #350 did. Before `src/lower.cpp:6055`:

   ```cpp
   RIG_ASSERT(!source->is_foreign || (source->library ? !source->library->had_errors
                                                       : string_eq(source->foreign_library, str("libc"))));
   ```

   - `rig build` never lowers a program with errors, and the walk now guards every `#run` and `#modify`.
   - Checked in the prototype: with the walk's line disabled, the issue's repro ends with `src\lower.cpp:6056: internal compiler error: assertion failed: ...`, not a wrong call.
4. **Comments to update:**
   - `src/check_run.cpp:21-28`, the header's list of where the walk fails: add "a foreign procedure whose library isn't there to call (its declaration given up, its `;` missing or its string refused, or a name that found no library)".
   - `:204-215`, `walk_proc`'s comment: a foreign procedure has no body, but needs its library. It has none when its declaration was given up or found nowhere (said, Fact 2). It is unusable when the library's check said a mistake, or the parser kept it after its missing `;` (`Ast_Library.had_errors`). Lowering would call the C runtime's function of that name instead.
   - `src/checker.cpp:4153-4173`, `find_foreign_library`'s comment: "The procedure then has no library" (`:4172`) gains "and a `#run` that calls it doesn't run (check_run.cpp's walk_proc): it isn't libc's".
   - `:4189-4206`, `check_library`'s comment: whether it said a mistake, or the parser did (its missing `;`, `Ast_Library.syntax_error`), is kept (`Ast_Library.had_errors`), so a `#run` that calls one of the library's procedures doesn't run.
   - `src/parser.cpp:4569-4570`, `parse_library`'s comment: a library missing only its `;` is reported, and kept, so its name is declared, but marked (`Ast_Library.syntax_error`): a `#run` never calls into it, as it never runs a procedure with a syntax error.
   - `src/parser.h:496-497`: "one missing only its ';' is kept, as a #load is" gains "but marked, so a #run never calls into it".
   - `src/ast.h:355-357`, `Ast_Proc.library`: null for libc, and for a name that found no library (an error said), which a `#run` never calls.
   - `src/checker.h:786-791`, the walk's summary: add "a foreign procedure whose library's declaration had an error, or that found none" to "code the checker couldn't finish because of an error elsewhere".
5. **Spec.**
   - **7.8 (`:3895`):** "the procedures its operand calls or takes as values" becomes "the procedures its operand calls or takes as values (a foreign one's library's declaration with it, section 7.6)". The rest of the sentence already says the `#run` doesn't run and says nothing more. A library missing its `;` is a declaration with an error, so these words cover it too.
   - **9.2 (`:5441`, the paragraph starting "An identifier found is named"):** after "so one mistake gives one message.", add: "A library's declaration missing only its `;` (section 7.6) is kept, its name declared and its string checked, but a `#run` never calls its procedures (section 7.8): it has an error, as a procedure with a syntax error in its body does." The spec says nothing of the kept library today (checked: 2.13's `#load` line, `:307`, and 9.2 only).
6. **Unchanged on purpose:**
   - **A sound library whose file is missing** still runs and fails at the call: `#run can't call 'f': lib has no dynamic library here (looked for ...)`. That is a runtime error, not a declaration's. It is pinned by `TEST(no_compile_time_code_opens_no_library)` (`tests/unit/test_checker.cpp:21028`) and `tests/libraries/run_constant`, `missing_library`.
   - **A library declared twice:** the first declaration is sound and is the one used. The duplicate error is at the second.
   - **The parser's recovery after a library's missing `;`:** unchanged (`library_mistakes` in `tests/unit/test_parser.cpp` pins it); only the flag is new.
   - **A top-level `#if` given up for its missing `{`, when the `#if` has an `else`:** spec 9.2's recovery reads the rest of both branches as top-level declarations. So the other system's `crc :: #system_library "z";` becomes the program's `crc`, sound, and the `#run` reaches only sound code. It fails at run time (`z.dll` isn't on Windows; `RtlComputeCrc32` isn't in `libz.so`). This is a recovery effect, not #360's cause (fuzz, below).

## Review Focus

1. **Sound foreign calls still run**, all as on main:
   - a `#system_library` (ntdll's `RtlComputeCrc32`, Linux's zlib and libm);
   - a module's `#library` with its dynamic file;
   - `#foreign libc` calls, also through a procedure value;
   - struct-by-value C calls;
   - `#c_call` callbacks (`qsort`).

   Covered by `tests/run/system_library`, `foreign_by_value_run`, `qsort_callback`, `tests/libraries/module_library`, `run_constant`, the full suites, and the unit test's `Z`.
2. **`#foreign libc` with a library called `libc` that has an error** still calls the C runtime: the condition tests `foreign_library`, never the library named libc.
3. **The editor's check:** trusted `rig lsp-check` gives only the declaration's diagnostics. The untrusted check is unchanged. The runner's lsp-check sweeps run the new error test both ways.
4. **A re-check of the same tree** (the language server) recomputes `Ast_Library.had_errors` with `=`, never `|=`, so a library fixed in an overlay is usable again.
5. **Linux system libraries:** the walk refuses before any `dlopen`, so no library is loaded for a refused `#run`. Linux's suites, run with the prototype, pass.
6. **A library missing its `;`** (settled): the parser's output and recovery are unchanged (`library_mistakes`), only `syntax_error` is new; `check_library` folds it into `had_errors` with `||`, still an assignment, so a fixed overlay (re-parsed) is usable again.

---

### Task 1: A #run doesn't call a foreign procedure whose library failed

**Files:**
- Modify: `src/check_run.cpp:21-28` (header list), `:204-217` (`walk_proc` and its comment)
- Modify: `src/ast.h:1167` (`Ast_Library.syntax_error`, `Ast_Library.had_errors`), `:355-357` (`Ast_Proc.library`'s comment)
- Modify: `src/parser.cpp:4569-4570` (comment), `:4613` (`parse_library` sets `syntax_error`)
- Modify: `src/parser.h:496-497` (comment)
- Modify: `src/checker.cpp:4153-4173` (comment), `:4189-4231` (`check_library` and its comment)
- Modify: `src/lower.cpp:6053-6055` (the assertion)
- Modify: `src/checker.h:786-791` (the walk's summary)
- Modify: `docs/rig-spec.md:3895` (7.8) and `:5441` (9.2) (Decision 5)
- Create: `tests/errors/run_reaches_failed_library.rig`, `tests/errors/run_reaches_failed_library.err`
- Test: `tests/unit/test_checker.cpp`: a new `TEST(a_run_reaching_a_failed_library_doesnt_run)` after `TEST(foreign_names_a_broken_library)` (which ends at `:20779`)

**Interfaces:**
- Produces: `Ast_Library.syntax_error` (`bool`, set by `parse_library` when its `;` is missing) and `Ast_Library.had_errors` (`bool`, set by `check_library`, `syntax_error` folded in). `walk_proc` returns false for a foreign procedure when `library ? library->had_errors : foreign_library != "libc"`.

- [ ] **Step 1: Write the failing tests**

`TEST(a_run_reaching_a_failed_library_doesnt_run)` in `tests/unit/test_checker.cpp`. It uses `check_with_preload(&a, TEXT, &tree)` and `top_level_named`.
- The program:

  ```
  broken :: #system_library ;
  empty :: #library "";
  semi :: #system_library "nope"
  f :: () -> s32 #foreign broken;
  g :: () -> s32 #foreign empty;
  h :: () -> s32 #foreign semi;
  strlen :: (s: *u8) -> u64 #foreign libc;
  X :: #run f();
  Y :: #run g();
  W :: #run h();
  Z :: #run strlen("abc");
  main :: () { }
  ```

- Expected messages, exactly:

  ```
  1:27: expected a string after #system_library, as in opengl :: #system_library "opengl32";
  2:19: a library's path can't be empty
  4:1: expected ';', found identifier 'f'
  ```

- Assertions:
  - `!top_level_named(tree, "X")->is_constant` and the same for `"Y"` and `"W"`;
  - `semi` (`(Ast_Library *)top_level_named(tree, "semi")`, which finds libraries) has `syntax_error` and `had_errors`; `empty` has `had_errors` and not `syntax_error`;
  - `Z` is constant, and its `constant` is 3.

The comment says that on main X ran and looked `f` up in the C runtime, Y ran and looked for `empty`'s `.dll` or `.so`, and W ran and looked for `nope`'s, each adding a `#run failed`; and that a library missing only its `;` is kept, its name declared, but never called into (the settled question).

`tests/errors/run_reaches_failed_library.rig` (the prototype's text, with the settled question's `semi`, `semi_f` and `A4` added; this text was run on main's code):

```rig
// A #run that calls a foreign procedure whose library's declaration has an
// error (issue #360, spec 7.6, 7.8) doesn't run, and says nothing more, as
// for any error in what it reaches. The procedure has no library to call
// into: one given up by the parser (no string, a modifier refused), one
// kept missing its ';', one whose string was refused (empty, a slash, a
// zero byte), or one declared in a top-level #if given up for its missing
// '{'. Each mistake is said once, at the declaration. The procedures are
// reached from a constant's #run, a global's, an array count's, a body's,
// a body's #if's, a generic's, a #modify block's, and through a procedure
// value. A call of libc's strlen beside them still runs.

crc :: #system_library ;
fast :: #library,static "lib/fast";
gl :: #system_library,dynamic "GL";
semi :: #system_library "nope"
empty :: #library "";
slash :: #system_library "GL/gl";
zero :: #library "lib/gr\0eet";
#if OS == .WINDOWS
    lost :: #system_library "ntdll";
}

crc32 :: (crc: u32, data: *u8, n: u32) -> u32 #foreign crc "RtlComputeCrc32";
fast_add :: (a: s32, b: s32) -> s32 #foreign fast;
gl_flush :: () #foreign gl "glFlush";
semi_f :: () -> s32 #foreign semi;
empty_f :: () -> s32 #foreign empty;
slash_f :: () -> s32 #foreign slash;
zero_f :: () -> s32 #foreign zero;
lost_f :: () -> s32 #foreign lost;
strlen :: (s: *u8) -> u64 #foreign libc;

flush :: () -> int { gl_flush(); return 1; }
through :: () -> s32 { f := slash_f; return f(); }
widen :: (v: $T) -> T #modify { n := zero_f(); return true; } { return v; }
generic :: (v: $T) -> T { return cast(T) #run lost_f(); }

A1 :: #run crc32(0, "hello", 5);
A2 :: #run flush();
A3 :: #run through();
A4 :: #run semi_f();
N :: #run strlen("hello");
g := #run fast_add(1, 2);
counts: [#run empty_f() & 3]int;

main :: () {
    y := #run crc32(0, "a", 1);
    #if #run empty_f() == 1 { }
    z := widen(1);
    w := generic(1);
}
```

`tests/errors/run_reaches_failed_library.err` (LF line endings, as the others; the same on Windows and Linux):

```
tests/errors/run_reaches_failed_library.rig:12:24: error: expected a string after #system_library, as in opengl :: #system_library "opengl32";
    crc :: #system_library ;
                           ^
tests/errors/run_reaches_failed_library.rig:13:18: error: unknown #library modifier 'static'; the one there is is 'dynamic'
    fast :: #library,static "lib/fast";
                     ^
tests/errors/run_reaches_failed_library.rig:14:23: error: #system_library takes no modifier: a system library is always linked dynamically
    gl :: #system_library,dynamic "GL";
                          ^
tests/errors/run_reaches_failed_library.rig:16:1: error: expected ';', found identifier 'empty'
    empty :: #library "";
    ^
tests/errors/run_reaches_failed_library.rig:16:19: error: a library's path can't be empty
    empty :: #library "";
                      ^
tests/errors/run_reaches_failed_library.rig:17:26: error: 'GL/gl' can't be a system library's name: it has a slash
    slash :: #system_library "GL/gl";
                             ^
tests/errors/run_reaches_failed_library.rig:18:18: error: a library's path can't contain a zero byte
    zero :: #library "lib/gr\0eet";
                     ^
tests/errors/run_reaches_failed_library.rig:20:5: error: expected '{', found identifier 'lost'
        lost :: #system_library "ntdll";
        ^
```

- One `.err` serves both systems: with the fix, no message depends on the system. On main the extra messages differ by system, which is why there is no per-OS file.
- Main adds nine `#run failed` messages and one `#modify failed`: the `#modify failed` at `35:23` (`widen`), the others at `36:42`, `38:7`, `39:7`, `40:7`, `41:7`, `43:6`, `44:10`, `47:10` and `48:9` (checked on main's code, Windows).
- Each library shape is needed:
  - without the walk's null-library half, `crc`, `fast`, `gl` and `lost` still knock on;
  - without `had_errors`, `empty`, `slash` and `zero` do;
  - without `syntax_error`, `semi` does (`A4`).

- [ ] **Step 2: Run the tests to see them fail**

Build: `build.bat`.

Run: `bin/unit-tests a_run_reaching_a_failed_library`
Expected: FAIL to compile until `Ast_Library.syntax_error` and `had_errors` exist (the test reads them). With the two fields declared but nothing setting them, `CHECK_STR` got three more messages, then `0 passed, 1 failed`:
- `8:6: #run failed: runtime error: 'f' isn't in the C library at compile time`;
- `9:6: #run failed: runtime error: #run can't call 'g': empty has no dynamic library here (looked for .dll)` (`lib.so` on Linux);
- `10:6: #run failed: runtime error: #run can't call 'h': semi has no dynamic library here (looked for C:\WINDOWS\system32\nope.dll)` (`libnope.so` on Linux).

Run: `bin/run-tests --only run_reaches_failed_library`
Expected: `1 passed, 4 failed`.
- `names`, `rig build`, `rig check` and `rig lsp-check` fail at stderr line 25 (the ninth diagnostic) with `#modify failed: runtime error: #run can't call 'zero_f': zero has no dynamic library here (looked for tests/errors/lib/gr.dll)`.
- `rig lsp-check untrusted` passes.

- [ ] **Step 3: Implement**

Decisions 1-5: the walk's line, `Ast_Library.syntax_error` and `parse_library`'s line setting it, `Ast_Library.had_errors` and `check_library`'s two lines, the lowering assertion, the comments, and the spec's words.

- [ ] **Step 4: Run the tests to see them pass**

Run: `bin/unit-tests a_run_reach`
Expected: `8 passed, 0 failed` (the prototype's count, on both systems).

Run: `bin/unit-tests library`
Expected: `59 passed, 0 failed` (the prototype, Windows; 58 before the new test). `os_loads_a_library` (`tests/unit/test_os.cpp`) failed once in this filter's parallel run on the unchanged branch and passed alone: rerun it alone before treating it as a failure.

Run: `bin/unit-tests library_mistakes` (the parser's recovery after a library's missing `;`, unchanged).
Expected: `1 passed, 0 failed`.

Run: `bin/run-tests --only run_reaches_failed`
Expected: `15 passed, 0 failed`: five each for the new test, #350's and #324's (the prototype, on both systems).

Run: `bin/run-tests --only system_library`, `--only foreign`, `--only library`
Expected: all pass.

- [ ] **Step 5: Check the issue's shapes by hand**

On Windows (`bin/rig check FILE`, `RIG_CACHE` set to a scratch directory) and in WSL, each of Fact 6's shapes prints only its declaration's error and exits 1. Then check these:
- **Fact 7's sites** each give only the declaration's error. Use the issue's repro with `CRC` replaced by `g := #run ...`, `a: [#run ... & 3]int;`, `x := #run ...` in `main`, `#if #run ... == 1 { }`, a generic `f :: (x: $T) -> T { return cast(T) #run crc32(...); }`, a struct `#modify` that calls `crc32`, and a procedure value.
- **A build program** with the repro as `prog.rig`: `#import "Compiler"; #run { w := create_workspace("prog"); add_build_file(w, "prog.rig"); }`, under `rig build build.rig`. Main prints the declaration's error and the `#run failed`. Fixed, it prints the declaration's error only, on both systems.
- **`rig lsp-check`** with `{"main": REPRO, "mode": "program", "run_compile_time_code": true, "overlays": {}}`. Main gives two diagnostics, the second the `#run failed`. Fixed, one: the declaration's. With `false`, both give one.
- **The settled question's shape:** the issue's repro with `crc :: #system_library "nope"` and no `;` prints only `expected ';', found identifier 'crc32'`, on both systems.
- **Fact 4's silent wrong call** (`m :: #system_library ; cbrt ... #foreign m; R :: #run cbrt(27.0); a: [cast(int) R - 4]int;`): fixed, it prints only `expected a string after #system_library`. Main adds `an array's count can't be negative (-1)`.
- **Sound shapes still run:** `tests/run/system_library.rig` (`rig build`, then run: its `.out`), and the unit test's `Z`.

- [ ] **Step 6: Full suites, both systems**

Run on Windows: `bin/unit-tests`, then `bin/run-tests`.
Run on Linux, in WSL: `./build.sh && bin/unit-tests && bin/run-tests`.
Expected: everything passes. The prototype (debug, every change in this task):
- Windows: unit tests `2162 passed, 2 failed`. The two failures were `vscode_grammar_is_current` and `vscode_grammar_reads_a_dereference_as_the_lexer_does`: the prototype's copy had no `editors/` directory, so they don't count. The worktree has `editors/`, so expect `2164 passed, 0 failed`. Run-tests `3787 passed, 0 failed, 4 skipped`.
- Linux: unit tests `2143 passed, 0 failed`; run-tests `3765 passed, 0 failed, 6 skipped`.

The new error test is covered in five ways:
- `rig build` (the `.err`);
- `rig check`;
- the names sweep;
- `rig lsp-check` trusted, whose diagnostics' heads must equal the `.err`'s;
- `rig lsp-check` untrusted, whose diagnostics must be among the trusted ones.

`rig check` prints exactly what `rig build` prints (checked), so no `.check.err` is needed.

- [ ] **Step 7: Commit**

```bash
git add src/check_run.cpp src/ast.h src/parser.cpp src/parser.h src/checker.cpp src/checker.h src/lower.cpp docs/rig-spec.md \
        tests/errors/run_reaches_failed_library.rig tests/errors/run_reaches_failed_library.err \
        tests/unit/test_checker.cpp
git commit -m "Don't run a #run calling a foreign procedure whose library failed"
```

## Fuzzing (for the reviewer: what was run, and what it found)

Main against the prototype (this plan's fix and assertion, debug), `rig check` on each mutant, 4 at a time:
- Windows: main's release `C:\dev\rig\bin\rig.exe`;
- Linux: a debug build of `e2454e5f` against the prototype's.

A **crash** is an exit status other than 0 or 1, or an internal compiler error. A **knock-on** is a `#run failed` or `#modify failed` in a mutant that has another error.

**Corpus.**
- `tests/run/system_library.rig`, every token;
- `tests/libraries/module_library`, its `main.rig` and its module's `module.rig`, every token. `main.rig` gained `TWICE :: #run greet_twice(21);` and a `greet_scale` constant, since `rig check` doesn't run its top-level `#run`, and `greet.dll`/`libgreet.so` were built beside it;
- a synthetic program, every token: per-OS `crc` libraries in an `#if`, `crc32` called from a constant's, a global's, an array count's and a body's `#run`, through a wrapper procedure, and as a procedure value;
- 150 sampled token deletions each of:
  - `tests/run/foreign_by_value_run`, `qsort_callback`;
  - `tests/errors/run_fails_in_c`, `run_gives_c_a_procedure`, `run_failed_c_string_argument`, `library_checked_before_runs`, `library_bad_name`, `foreign_not_a_library`.

**Mutations:**
- every token deleted;
- random insertions (`#system_library`, `#library`, `"ntdll"`, `""`, `,static`, `#foreign`, `crc`, `libc`, `#run`, `#if`, braces, `;`, `#load "missing.rig";`, ...);
- each library string replaced by nothing, `""`, `"a/b"`, `"x\0y"`, `"nope_library_360"` or `42`;
- `,static` added to each library;
- each `#foreign` name replaced by `libc`, an unknown name or a procedure's name;
- each `#if`'s `{` removed.

| | Windows main | Windows prototype | Linux main | Linux prototype |
|---|---|---|---|---|
| Mutants | 3,669 | | 1,464 (the first three programs) | |
| With a knock-on | 232 | 194 | 47 | 8 |
| Knock-ons of #360's cause | 38 | 0 | 39 | 0 |
| Crashes | 0 | 0 | 0 | 0 |
| Timeouts | 0 | 0 | 0 | 0 |

- Every mutant whose output differs (39 on each system) differs only by `#run failed` lines removed, beside an unchanged other error.
- No mutant lost a `#run failed` that was its only error. The 20 mutants with a sound library string naming a missing library, such as `"nope_library_360"`, still say `#run can't call ...: crc has no dynamic library here` alone, on both builds.

**Remaining knock-ons, all unrelated to #360:**
- **176 + 48 + 20 (Windows):** the base programs' own `#run` failures, `tests/errors/run_failed_c_string_argument` (`index 5 is out of bounds`), `run_fails_in_c` (`'rig_no_such_function' isn't in the C library`) and `run_gives_c_a_procedure`. They are in those tests' `.err` files, so they aren't knock-ons.
- **6 on Windows, 6 on Linux: a top-level `#if OS == .WINDOWS` with an `else`, given up for its missing `{`** (also `#if ... } {`, and a `}` inserted inside a branch).
  - Spec 9.2's recovery reads the rest of both branches as top-level declarations. So the other system's `crc :: #system_library "z";` (or `"ntdll"`) is the program's `crc`, sound.
  - `crc32` then calls into it, and the `#run` fails for real: `#run can't call 'RtlComputeCrc32': crc has no dynamic library here (looked for C:\WINDOWS\system32\z.dll)`, or `'RtlComputeCrc32' isn't in crc's dynamic library /usr/lib/x86_64-linux-gnu/libz.so`.
  - The code the walk reaches has no error. That is a recovery effect: a given-up `#if` leaks the other branch's declarations. It could be filed on its own.
  - The issue's own given-up-`#if` shape, with no `else`, loses the library's name and is fixed.
- **2 on Linux: a library kept after its missing `;`** (`crc :: #system_library "ntdll" "z";` is `expected ';', found string literal`, the library kept as `"ntdll"`). The `#run` then fails for real on the prototype: `crc has no dynamic library here (looked for libntdll.so ...)`. Settled below: Task 1 refuses these too (`Ast_Library.syntax_error`), so they are no longer knock-ons once it is done.

## Settled by the maintainer

1. **A library missing only its `;` is refused, not kept whole for a `#run`.** The parser records the missing `;` on the library (it stays declared, so its name isn't unknown), and the library has `had_errors`, so a `#run` calling a foreign procedure from it doesn't run and only `expected ';'` is printed, as for a constant missing its `;`. The implementer adds this to Task 1, with a test case in `run_reaches_failed_library` (e.g. `crc :: #system_library "nope"` without `;`) and a unit check, and updates the spec 9.2/7.8 wording and the plan's Facts and Decisions that said such a library is kept whole for a `#run`.
   - **Folded into Task 1** by the pre-implementation check: Fact 3's last paragraph, Decision 2 (`Ast_Library.syntax_error`), Decisions 4 and 5 (the parser's comments, spec 9.2), the unit test's `semi`/`W`, and the error test's `semi`/`semi_f`/`A4`.

The `#if ... else` missing `{` knock-on found by the fuzz is filed as #362; don't fix it here.
