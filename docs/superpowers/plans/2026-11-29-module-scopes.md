# Module scopes and a project's own modules Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Each module becomes a scope of its own, and so does the program. `#scope_module`, `#scope_file` and `#scope_export` set what the declarations after them are visible to. `#import` makes a module's public names visible, and `J :: #import "json";` reaches them only as `J.name`. A program's own name now takes precedence over an imported one, which replaces #230's rule. A project is found by its `rig.lock`, and it can have a module of its own (`module NAME`) and modules in `PROJECT/modules`. Linker symbols never collide. Debug information puts a module's declarations in a namespace named after the module. Basic's internal helpers go under `#scope_module`. All of it works compiled, interpreted, in `#run` and in gdb and cdb, on Windows and Linux.

**Architecture:**
- **The loader** (`src/load.cpp`) finds the project and the modules, and gives every file a scope. The tree carries the scopes (`Ast_File.scopes`, `Ast_File.file_scope`), and every `Ast_Load` names the scope it imports.
- **The parser** records each top-level declaration's visibility from the `#scope_*` directive before it, the name of a named import, and a qualifier on a written type (`J.Json_Value`).
- **The checker** replaces its one `top_level` table with one table per scope and one per file, and a lookup that starts from the position of the name being looked up. Generics are then checked in the scope that declares them, with no special case: their nodes sit in their own file.
- **Lowering** gives every declaration a unique symbol (`MODULE.name`, plus `$N` on a collision). The backend puts a module's functions, globals, constants and types in a `DINamespace`. The interpreter's frames print the same qualified names.

**Tech Stack:** C-style C++23 (`src/`, `tests/`), LLVM 23.1.5's C API (`LLVMDIBuilderCreateNameSpace`), Rig (modules, tests), gdb and cdb, and Node for `editors/vscode/test/check.js` and the site build.

**Spec:** GitHub issue #252 (`gh issue view 252 </dev/null`). Its Decisions are binding. Also read:
- section 1 of `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`, with its "Settled after a builder's read";
- the design's scope, non-goals and anti-goals:
  - a library's private helper name must never break a program that imports it, or another library;
  - nothing may work compiled but not in `#run`;
  - every program that builds today still builds, except one that relied on #230's error.

Then read `docs/rig-spec.md`:
- 2.7, 2.13 and 2.14;
- 4.6, 4.7 and 4.9;
- 7.9 and 7.13;
- 9.1;
- 10.1, 10.7 and 10.8;
- Appendices A and B.

## Global Constraints

- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task changes it in the same commit as the behaviour it describes. That includes Appendix A's grammar, Appendix B's directive index and 2.7's directive list, which goes from fifteen directives to eighteen. The old design doc is not updated.
  - Every user-visible change also goes in:
    - `site/features.md`;
    - `modules/Basic/README.md` and `modules/Compiler/README.md`, and `modules/Preload/README.md` where it repeats the "one top level" rule;
    - at most one `README.md` line (Task 6).
  - The VS Code grammar learns the new directives and the named import (Task 2). `editors/vscode/package.json` and `vsix/extension.vsixmanifest` go from `0.13.0` to `0.14.0`, as #229 did.
  - Code is study material. Every new function, struct field and rule gets a comment in the style of its file: what it does, its edge cases and why. `load.h`'s and `checker.h`'s rule headers get rewritten where they state the one-top-level rules (`load.h:58-111`, `checker.h:22-27`).
- **Changed behaviour goes in a release-notes list in the PR body,** under `## Changed`, kept up to date by every task. It starts with the entries below, and each task adds its own:
  - A program may declare a name that a module it imports also declares (`min`, `Table`, `sort`, `hash`). The program's own is the one its code uses, and the module's code keeps using its own. This replaces #230's rule, which reported the program's declaration as an error.
  - Basic's internal helpers are no longer visible to programs (Task 6 lists them).
  - `#import "NAME"` looks in the project first: its own module, then `PROJECT/modules/NAME`, then Rig's places. "there's no module" lists every place it looked.
  - `rig build` and `rig check` read the nearest `rig.lock` above the main file. A malformed one is an error.
  - A `#load` of a module's `module.rig` is now an `#import`. A file loaded from two scopes is an error.
  - In cdb and Visual Studio, Basic's declarations are named `Basic::print_line`, so the breakpoint is `bp app!Basic::print_line`, and a Basic constant is printed with `?? Basic::TIME_TEXT_MAX`. gdb is unchanged (Fact 9).
  - The frames of a failed `#run` name a module's procedures qualified: `in Basic::assert (...)`.
  - A module's linker symbols are `MODULE.name`.
  - A diagnostic qualifies two types that read alike: `'paint.Color'`.
- **Tests:**
  - Programs go in `tests/run`, or in a project of `tests/projects` (Task 1). Each one is built and run compiled, interpreted (`bin/unit-tests --interpret`), and checked by `rig check`.
  - Compile errors go in `tests/errors`, or in a project's `errors/`.
  - Unit tests go in `tests/unit/test_load.cpp`, `test_parser.cpp`, `test_checker.cpp`, `test_ir.cpp` and `test_llvm.cpp`.
  - `#run` is used where a rule applies to it: a module's code run while compiling, generics, and failure frames.
  - The debugger tests are Task 5's, gdb and cdb.
  - `tests/run`'s modules for scope tests live in `tests/run/modules/NAME/`. The project of every `tests/run` program is `tests/run` (Fact 5), and the same holds for `tests/errors/modules` and `tests/debug/modules`. Never put a module named `Basic`, `Preload` or `Compiler` there: it would shadow Rig's for every test in the directory. Shadowing tests go in `tests/projects`.
  - Paths are written with placeholders: `@MODULES@/Basic/FILE.rig:L:C` for Rig's modules, and `@PROJECT@/...` for the program's project directory (Task 1).
- **Expected files.** Generate each one only once the behaviour is right, then read it line by line against this plan. Use LF line endings. An existing `.out`, `.err` or `.expect` changes only where its task says so.
- **Same output on both hosts.** No test prints an address, `OS` or anything else that differs between them.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. A Linux failure gets fixed in a new commit. Debugger tests must PASS, not SKIP (`RIG_DEBUGGER_TESTS=required`).
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\252`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; .\bin\run-tests.exe
    node editors/vscode/test/check.js
    ```
  - **Linux** (WSL, in `~/rig-wt/252`, tracking `origin/issue/252-module-scopes`). If the worktree doesn't exist yet, run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/252 issue/252-module-scopes`. Never go through `/mnt/c`. From Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl -e bash -s <<'EOF'
    cd ~/rig-wt/252 && git pull -q --ff-only
    RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    $(ls -d ~/.vscode-server/bin/*/node | head -1) editors/vscode/test/check.js
    EOF
    ```
    `~/rig/bin/rig` is a stale build (from 2026-11-21: it can't parse today's Preload). Always build in the worktree.
  - **Release builds.** Before the final review, run `build.bat release` and `./build.sh release`, each followed by both test programs. Then run `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Branch `issue/252-module-scopes`, worktree `C:\dev\rig-wt\252`, from `main` at 2facc45 or later. This plan is the first commit, as `docs/superpowers/plans/2026-11-29-module-scopes.md`.
  - Push and open a draft PR at once:
    - Body: `Fixes #252` and the `## Changed` list.
    - Labels `compiler` and `language`, the issue's own, plus `editor` (Task 2 changes the extension, as #249 had it) and `library` (Task 6 changes Basic, as #250 had it). Milestone `6: Libraries`.
  - Push after each commit. If anything merges into `main`, run `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:**
    - A summary line of at most 72 characters, in the imperative, then a blank line, an optional body, and nothing else.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.name` and `git config user.email` before the first commit: never the work address.
    - Mention no assistant, no tool that wrote the code and no session anywhere: code, comments, tests, docs, commits, the PR. No `Co-Authored-By`, no trailers, no session links.
  - After each task, a reviewer checks it before the next one starts. After the last task, an independent review of the whole branch runs before the PR is marked ready. Every finding in code and tests gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes issues labelled `documentation`.
  - Tasks 1 and 2 touch different files, except for one field each in `src/ast.h` (`Ast_Load`) and `docs/rig-spec.md`, where both rewrite 2.13 and 2.14 (and 9.3's message list), so running them in parallel worktrees means merging those sections by hand. Tasks 3 to 6 run in order.

## Facts (verified at 2facc45)

1. **The loader reads one program into one tree** (`load.h:1-167`):
   - `load_program` is at `load.cpp:520-601`.
   - `module_places` (`load.cpp:58-64`) and `module_lookup` (`:66-84`) look only beside rig.
   - `no_module_message` is at `:213-216`, and its message is `there's no module 'json' (looked in C:\dev\rig\bin\modules and C:\dev\rig\modules)`.
   - `load_target` is at `:224-256`. It resolves an `#import` to the module's absolute `module.rig`, and from there on it is a `#load` of that path.
   - `follow_load` is at `:264-299`, and reads a file once per identity (`File_Key`, `:29-44`).
   - `add_preload` is at `:310-332`.
   - `in_a_place` (`:92-102`) sets `Source_File.in_module` (`diag.h:43-45`): the file is inside one of Rig's places. `#compiler` is allowed only there (`checker.cpp:3765`).
   - `Load_Options` is at `load.h:193-214`. The driver calls `load_program` once (`driver.cpp:170`), and so does every workspace (`driver.cpp:416-`).
2. **The checker has one top level.**
   - `Checker.top_level` is at `check.h:34-40`.
   - `declare_top_level` is at `checker.cpp:4744-4911`. #230's rule is at `:4795-4816`: `module_takes_it` uses `in_module`.
   - Preload's names are found by name in "a module's file" at `:4826-4888`: `Type_Info`, `Any`, `Context`, `default_context`, `__runtime_init`, `__save_command_line`, `__runtime_error`, `Resizable_Array`, `Source_Code_Location` and the array helpers.
   - `find_name` (`:549-563`) and `check_lookup` (`:581-607`) end at `table_get(&c->top_level, name)`.
   - Other direct `top_level` lookups:
     - `checker.cpp:502, 518, 528, 4058, 5288` (`main`);
     - `check_expr.cpp:1928, 4105`;
     - `check_generic.cpp:250, 2329, 2799`.
   - `check_lookup` and `find_name` are called at:
     - `check_expr.cpp:631, 1127, 1335, 1644, 2880, 2889, 2934, 3024, 3151, 3744, 4446`;
     - `check_generic.cpp:400, 531`;
     - `checker.cpp:298`.

     Every caller has a node with a `pos` at hand.
   - The deciding checker (`check_decider_new`, `:4920`) runs `declare_top_level` too.
   - Operators are listed program-wide in `Checker.operators` (`check.h:123-125`).
   - Besides the #230 rule and the Preload finds, `in_module` decides which operator serves when the program's and a module's are declared twice (`checker.cpp:4514-4515`), and where `#compiler` is allowed (`checker.cpp:3765`, `check_generic.cpp:894`).
   - Trees the unit tests parse without the loader (`tests/unit/helpers.cpp`'s `src`, `parse_into` alone) go to `check()` too, so they will have no scopes.
3. **`main` is recognised by name alone** at `ast.cpp:1271` (`ast_is_build_program`), `check_expr.cpp:1063, 1389`, `check_run.cpp:307`, `checker.cpp:3234, 5288` and `lower.cpp:1066, 1078, 5134, 5205` (`is_entry`). `checker.cpp:3436` is another thing: a foreign procedure's C name may not be `main`, which stays a check of the name.
4. **Symbols.**
   - `proc_symbol` (`lower.cpp:949-952`) gives an operator's or an instance's symbol, or else the plain name.
   - `proc_index` is keyed by symbol (`:440`).
   - `global_index` is keyed by a global's plain name (`:443, 931, 5074`), and `constant_index` by a constant's (`:742`). `hides_a_name` (`:757-769`) reads all three.
   - `instance_symbol` (`check_generic.cpp:1701-1715`) makes a symbol unique among one generic's instances only. `operator_symbol` (`checker.cpp:4399-4417`) makes one unique program-wide.
   - Internal globals already carry a `.` in their names (`type_info.N`, `lower.cpp:4171`; `const.N`, `:4643`). No Rig name has a `.` or a `$`.
   - `compiler_module_call` matches a `#compiler` procedure by `Ir_Proc.name`, its symbol (`compiler_module.cpp:188`).
   - The interpreter finds a foreign procedure by `ir_c_name` (`interp.cpp:341`). It names a frame by `Ir_Proc.source_name` (`interp.cpp:482`).
5. **No `rig.lock` exists** in the repository or above `C:\dev\rig`, `C:\dev\rig-wt\252` or WSL's `~/rig-wt/252`. So a `tests/run` program's project would be `tests/run`, a `tests/errors` program's `tests/errors`, and so on. A spec example's is `.build/tests/spec/LINE` (runner header, `runner.cpp:177-216`). A unit test's `test.rig` sits in the repository's root, whose `modules/` is Rig's own place 2, so its project modules and Rig's are the same directory.
6. **Today's compiler** (`C:\dev\rig\bin\rig.exe`, rig 0.5.0, 8d23d08):
   - `#scope_file` at the top level gives `expected identifier, found directive`.
   - `B :: #import "Basic";` gives `#import can only be at the top level`, at the `#import`.
   - A program declaring `min` beside `#import "Basic";` gives `'min' is already declared at C:\dev\rig\modules\Basic\math.rig:59:1`.
   - `(cast(*Type_Info_Struct) type_info(T)).name` gives `Vec2`, `Table(string, int)` and `Allocator`: plain names, which stay.
7. **Tests that rely on today's rules:**
   - `tests/run/basic_import_and_load.rig` and `basic_print.rig` `#load "../../modules/Basic/module.rig"`. After this issue that is an import, and both still pass. `basic_print` declares C's `putchar` itself, which still works.
   - `tests/run/preload_imported_too.rig` imports Preload twice and `#load`s it by path.
   - `tests/errors/basic_name_taken.rig` (with `load/basic_name_taken_outer.rig` and `_inner.rig`) pins #230's rule, and so does the unit test `a_module_keeps_a_name_against_the_program` (`tests/unit/test_load.cpp:2420`). Task 3 moves the first to `tests/run` and rewrites the second. Its neighbour `a_module_keeps_an_operator_against_the_program` (`:2458`) pins Decision 10's kept rule.
   - `tests/errors/import_unknown_module.err` and `import_wrong_case.err` gain the project's place, and so do the three "there's no module" expectations of `tests/unit/test_load.cpp` (`:1220, 1312, 1345`), whose main files are in their test directories. The Preload one (`:2671`, and `runner.cpp:1999`) stays: Preload is looked for in Rig's places alone (Decision 3).
   - `tests/errors/basic_assert_run.err:4,10` and `generic_run.err:4` show `in assert (@MODULES@/Basic/assert.rig:66:5)`.
   - `tests/debug/basic_generic.cdb:4-10` uses `x basic_generic!table_set*` and `bp @!"basic_generic!table_set(K = string, V = int)"`. `break_at_allocation.cdb:4` uses `bp break_at_allocation!memory_debugger_break`, and its `.cdb.expect` names Basic's `alloc`, `sprint`, `free`, `resize` and memory debugger procedures in `k`. `constants.cdb` prints Basic's `TIME_TEXT_MAX` (`?? TIME_TEXT_MAX`, `time.rig:36`), and `constants.gdb` prints it too (`print TIME_TEXT_MAX`). Only these three debugger tests import Basic.
   - Seven `.cdb.expect` files name Preload's `Context` (`aggregates`, `basic_generic`, `generics`, `implicit_context`, `operators`, `procedure_constant`, `procedure_values`), and two more name its `Allocator` or `heap_allocator_proc` (`constants`, `resizable_array`): nine name a Preload declaration.
8. **The DWARF unit's language is C99** (`llvm_backend.cpp:756`; spec 10.7 at `rig-spec.md:5475`).
   - Functions are made at `:1404-1405` with the file as their scope and no linkage name.
   - Structs are made at `:945-972`, with the file as their scope and an empty unique id; a struct's stand-in, a forward declaration of its name, at `:909`; an enum at `:1163`.
   - Globals' debug names are `Ir_Global.name` (`:2235`), and top-level constants' are their `Ir_Var.name` in `Ir_Module.constants` (`:2115`), both scoped in the unit.
   - The C API has `LLVMDIBuilderCreateNameSpace`.
9. **gdb with a C99 unit ignores namespaces.** Probe: IR with `DINamespace`s for `json`, `paint` and `Basic`, linked with clang 23.1.5 and run under gdb 17.1 in WSL (`~/rig-scratch/probe252`).
   - With `DW_LANG_C99`:
     - `break skip_spaces` sets 2 locations, and `break print_line` works.
     - `break json::skip_spaces` is `Function "json::skip_spaces" not defined`.
     - Backtraces and `info functions` show plain names (`skip_spaces (x=1)`).
     - `print json::red` is `No symbol "red" in namespace "json"`, so the namespace exists but holds nothing gdb can name; `print red` and `ptype red` find json's global (probe `ns2c`, `c3.gdb`).
     - `ptype struct Color` with two modules' `Color` shows one of them.
   - With `DW_LANG_C99` and a qualified `DW_AT_name` (`json::skip_spaces`), the backtrace is qualified, but `break skip_spaces` and `break print_line` fail.
   - With `DW_LANG_C_plus_plus` and parameterless Itanium linkage names (`_ZN4json11skip_spacesE`):
     - gdb shows `json::skip_spaces`, and both `break skip_spaces` and `break json::skip_spaces` work;
     - even `_Z14pick(T = Vec2)` demangles to `pick(T = Vec2)`.

     Without linkage names, gdb appends parameter lists (`sort([]int *)`).
   - **The cost of switching Rig to C++.** A Linux build of 2facc45 with only the unit's language changed to C++ changes the output of 18 of the 28 gdb debugger tests:
     - `struct` disappears from types (`type = Pair(int, bool)`, `(Context *, ...)`);
     - enums show their base type (`enum Mode : int {...}`);
     - bools print `true`;
     - a procedure value prints `<add(int, int)>`;
     - `Source language is c++`;
     - `print new` in `aggregates.gdb:34` is a syntax error, because `new` is a C++ keyword.
10. **cdb qualifies namespaced names whatever the unit's language.** Probe: the same IR for `x86_64-pc-windows-msvc` with CodeView, linked by `bin\lld-link.exe` against `rig_runtime.lib`, `ucrtbase.lib` and `kernel32.lib`, run under cdb 10.0.26100.1:
    - `x app!*skip_spaces*` lists `app!json::skip_spaces (int)` and `app!paint::skip_spaces (int)`.
    - `bp app!json::skip_spaces` works, and `k` shows `app!Basic::print_line`.
    - `bp app!print_line` is `Couldn't resolve error`, while `bm app!*print_line` works.
    - `x app!*red*` is `app!json::red = struct json::Color`.
11. **cdb resolves a pointer's struct by its display name.** Probe `p1`: two structs both named `Color` at file scope, of different layouts, each behind a global pointer.
    - `?? json::pr` shows paint's layout (`+0x000 g : 0n255`), and `?? json::pr->r2` is `Type does not have given member`.
    - Giving each struct a distinct `identifier:` (probe `p2`) changes nothing.

    So debug names of types must be unique program-wide. Module namespaces make that true for module types. Same-named `#scope_file` types, and generic instances whose arguments read alike, need more (Decision 14, Question 5).
12. **Basic's README lists about every top-level name** of Basic's 333. Among the names that no test, spec example or site page uses are:
    - the C layer, documented as public;
    - helpers of Basic's own procedures: `format_u64_after`, `format_float_word`, `gather_directory_name`, `memory_debugger_bad_call`, `memory_debugger_gives_back_all`, `memory_debugger_less`, `memory_debugger_plural`, `memory_debugger_write`, `run_through_shell`, `shell_command_line`, `to_wide_path`, `print_formatted`, `print_enum`, `Arena_Block`, `Pool_Slot`, `Table_Entry_State`, `FILE_PIECE_MAX`, `PCG_MULTIPLIER`.
    - Three of them are in a top-level `#if OS == .WINDOWS` branch: `shell_command_line` and `run_through_shell` alone in `environment.rig:266-385`'s, and `to_wide_path` in `wide.rig:44-117`'s, beside the public `to_wide_string` and `from_wide_string`.
    - `memory_debugger_bad_call` is a frame name in `break_at_allocation`'s `.gdb.expect` and `.cdb.expect`, no use of the name.

    Tests use some of the per-system C layer: `c_get_file_attributes_w`, `C_INVALID_FILE_ATTRIBUTES` and `C_FILE_ATTRIBUTE_DIRECTORY` in `basic_directory` and `basic_file_utf8`, and `c_fileno` in `basic_directory` and `basic_file`. Compiler's six names are all public.
13. **The runner** (`tests/runner.cpp`):
    - `run_test` (`:672`), `interpreted_test` (`:704`), `error_test` (`:851`) and the check tests (`:3000-3446`) hard-code `tests/run` and `tests/errors`.
    - `with_module_placeholders` (`:408`) knows `@MODULES@` and `@BIN_MODULES@`.
    - `file=NAME.rig` spec blocks allow no `/` (`:192-203`).
    - `build_directory_test` (`:1159`) copies `tests/build/NAME` to `.build/tests/build/NAME` and builds there.
14. **Where the spec states the rules this issue replaces:**
    - 2.14's "One top level" (`rig-spec.md:337`), "Where modules are" (`:333`) and "A module's file" (`:362`);
    - 4.6 (`:1966-1970`);
    - 4.9's "at the program's when the other is a module's" (`:2050`);
    - 7.13's "Declared twice" (`:4581`);
    - 10.7's compile unit (`:5475`).

## Decisions this plan makes

The issue's Decisions are binding. These are the rest. A decision marked **(Q n)** waits on the maintainer's answer to question n at the end. The plan is written for the recommended answer.

1. **The project directory.**
   - `project_find(path)` makes the main file's directory absolute and walks up to the root, taking the first directory that holds a regular file named `rig.lock`. A directory named `rig.lock` doesn't count.
   - With none found, the project is the main file's own directory, which needn't exist (`rig check --stdin`).
   - `rig build` with no file uses `build.rig`, so the walk starts from the current directory.
   - A workspace takes its build program's `Project`, passed in `Load_Options.project`. The driver learns the build program's through `Load_Options.project_found`, which `load_program` fills in, and keeps it in its `Compilation`.
2. **`rig.lock`, read in this issue:**
   - Blank lines and lines whose first non-blank character is `#` are skipped.
   - The first other line must be `rig.lock 1`, words separated by spaces or tabs.
   - If the next such line's first word is `module`, its second word is the project's own module's name, which must be a module's name.
   - Every later line is left for #253.
   - Each error is said as `rig: error: LOCK:LINE: MESSAGE` and exits with status 1, alone and before anything is checked, as a Preload that can't be found is (`Ast_File.load_failure`). `LOCK` is the lock file's absolute path. The messages:
     - `expected 'rig.lock 1', the lock file's format` (at line 1 when the file has no other line);
     - `rig.lock format N isn't one this rig reads; it reads 1`;
     - `expected 'module NAME'`;
     - `'x-y' isn't a module's name`;
     - `cannot read 'LOCK': MESSAGE`, without a line.
3. **Finding module NAME** (`module_find`), in order:
   1. `PROJECT/module.rig`, when the lock's `module` line names NAME;
   2. `PROJECT/modules/NAME/module.rig`, the directory's name matched byte for byte, as `module_lookup` matches it;
   3. *(lock dependencies, #253)*;
   4. Rig's two places.
   - `Preload` is always Rig's own, even with a project module of that name, since every program imports it before anything of the project is known.
   - The message lists each place once, in order, each absolute: `there's no module 'Nope' (looked in @PROJECT@/modules, @BIN_MODULES@ and @MODULES@)`. Two places read `A and B`, three `A, B and C`. A place equal to an earlier one (Fact 5's root case) is left out.
   - The project's own module is named in the list only when the lock names NAME but `PROJECT/module.rig` is missing: `PROJECT/module.rig` comes first then.
4. **Module files are named by their absolute paths,** as spec 2.14 has it today, project modules included.
   - `Source_File.in_module` keeps its meaning, "inside Rig's places". So `#compiler` stays allowed in Rig's own modules, Preload's `__runtime_error` and Compiler's procedures included, and in no project module.
   - The issue says "only in Rig's own Compiler module", but Preload's `__runtime_error` is `#compiler` too (limitation 3 below).
5. **Scopes on the tree.**
   - Scope 0 is the program's, named `program`.
   - Each module gets its scope when its `module.rig` is first reached, named after the module. A project's own module is named by its lock line.
   - Preload's scope is marked, and is first in load order. Preload is reached right after the main file (`add_preload`, before any `#load` is followed), so it is `scopes[1]`, before every other module.
   - A file's scope is the scope of the load that first reads it:
     - a `#load`'s holder's scope;
     - for an `#import`, or a `#load` whose target is by identity the `module.rig` that `module_find` gives for its directory's name, or the project's own module, the module's scope.
     - The main file and a workspace's further files are the program's. A main file that is Preload's `module.rig` (`rig check modules/Preload/module.rig`) makes `preload_scope` 0.
   - A tree no loader made (a unit test's `parse_into` alone) has no `scopes`: every file is then the program's, scope 0, and `preload_scope` is -1. Every stage that reads a file's scope reads it so.
6. **A file reached from two scopes** is an error at the later load's string, and that load fails: `'PATH' is loaded by both json and the program; a file belongs to one module` (`by both json and paint` for two modules). PATH is the file's absolute path (`Source_File.absolute_path`), so one message serves however each load spells it. "Later" is in reading order (`follow_load`): a file's own loads are followed when it is parsed, so the main file's `#load` reads a file before a module that the main file imports is parsed, whatever their order in the main file. The scope that has the file comes first. The failed load sets `lost_a_file`, so no names cascade.
7. **Visibility in the parser.**
   - Each file starts at `VISIBILITY_EXPORT`. `#scope_module`, `#scope_file` and `#scope_export` at a file's top level each set the visibility of every declaration after them in that file: procedures, structs, unions, enums, constants, globals, named imports, and `#import`s (which become file-only after `#scope_file`). That includes the declarations inside a later top-level `#if`'s branches, which take the visibility in force before the `#if`.
   - Operators, `#load`s and `#run`s ignore it. An operator is in no scope.
   - A directive takes no `;`.
   - Anywhere but a file's top level, the message is `#scope_file can only be at the top level` (and the same for `#scope_module` and `#scope_export`).
   - In a top-level `#if`'s branch, the message is `#scope_file can't be in an #if's branch, for now`. **(Q 4)**
8. **Lookup** (`check_lookup(c, name, at, through)`), for the scope and file of `at.file`:
   1. the blocks, the using parameters' fields and the instance's bindings, as today;
   2. the predeclared names (`OS`, `Operating_System`, the array procedures), which no scope can take;
   3. the file's `#scope_file` names, then the scope's own names (public and `#scope_module`);
   4. the public names of the file's file-only imports and of the scope's plain imports, together;
   5. Preload's public names.
   - Two different declarations found at step 4 are an error at the use, said once per use:
     ```
     'Color' is both raylib's (at PATH:L:C) and paint's (at PATH:L:C); import one by name, as in R :: #import "raylib";
     ```
     The two are the first two in load order. The letter is the first module's name's first letter, uppercased. The use then means neither, with no further error.
   - One module imported twice, plainly or by name, is one declaration.
   - A scope never imports itself: a module that `#import`s its own name adds nothing.
9. **Declaring.**
   - A scope's own names, and its files' `#scope_file` names, share one set per file. A `#scope_file` name in one file and a public name in another file of the same scope clash, `'x' is already declared at PATH:L:C`, at the later in load order. Two files' `#scope_file` names never meet.
   - Any scope's declaration of a Preload name or a predeclared name is today's error, at the declaration.
   - Names of different scopes never clash.
   - A named import's name is a declaration of its scope, with its visibility.
10. **Operators** stay program-wide. 7.13's "declared twice" rule is kept as it is today: between the program and a module, it is said at the program's and the module's serves. Its wording stops citing 4.6's replaced rule. "A module's" is now a file outside the program's scope (`Ast_File.file_scope`), not `Source_File.in_module` (`checker.cpp:4514`), so a project's module serves as Rig's do.
11. **`main`.**
    - The entry point is the program scope's `main`, whatever its visibility. A module's `main` is an ordinary procedure.
    - The checker sets `Ast_Proc.is_program_main`, and Fact 3's sites read it.
    - `ast_is_build_program` asks for a procedure `main` in a program-scope file.
12. **Named imports.**
    - `J.x` reaches json's public names only.
    - `J.x` with `x` declared nowhere in json: `'x' isn't one of json's public names`.
    - With `x` under `#scope_module` or `#scope_file` there: `'x' isn't one of json's public names; it's #scope_module, at PATH:L:C`.
    - `J` alone, where a value or a type goes: `'J' is a module, not a value; name one of its declarations, as in J.x`, with the member that followed if any, else `J.name`. Where a type goes, Task 4 says `not a type` instead (`t: J;`, `size_of(J)`, `cast(J) 1`), as spec 2.14 documents: the message names what the place wants.
    - In a type, `J.T` and `J.T(args)` are written types (`Ast_Type.qualifier`).
13. **Diagnostics qualify** only in a message that names two different types, or declarations, that read alike. Each one is then written `MODULE.Name`, and the program's `program.Name`, at every depth: `'*paint.Color'`, `'Table(string, program.Item)'`. A message naming one thing never qualifies it.
14. **Symbols.**
    - The base is the name, an instance's symbol (`max$T$int`) or an operator's (`operator$add$Vec2$Vec2`). A module's declaration then gets `MODULE.` before it: `json.skip_spaces`, `Basic.max$T$int`, `json.operator$add$Color$Color`.
    - Program and Preload declarations get no prefix. Preload's names are reserved everywhere, so they can't collide.
    - A base that another declaration's symbol already has gets `$2`, `$3`, ... in load order. That covers two files' `#scope_file` names.
    - The program's `main` stays `main`, exported.
    - A foreign procedure keeps its C name through `Ir_Proc.c_name`, which is set whenever the symbol differs from the Rig name.
    - A `#c_call` procedure is never exported (it is passed by address), so its symbol is mangled like any other. The design's "keep their C names" holds for foreign procedures.
    - A `#compiler` procedure's `c_name` is its Rig name, and `compiler_module_call` matches `ir_c_name`.
    - Globals and constants follow the same rule. `global_index` and `constant_index` are keyed by symbol, and `hides_a_name` reads a set of plain debug names.
15. **Debug information.**
    - A module's procedures, instances, operators, globals, constants, structs, unions and enums are in `LLVMDIBuilderCreateNameSpace(b->debug, nullptr, NAME, len, false)`, one namespace per module, made once.
    - The program's declarations and Preload's are outside every namespace. **(Q 2)**
    - A generic struct's instance is in its generic's namespace. Its debug name writes module types' arguments qualified, `Basic::Table(string, json::Value)`. `Type_Info.name` stays `Table(string, Value)`.
    - The unit's language stays C99. **(Q 1)**
    - A type whose debug name would repeat another's in the same namespace gets `$2`, `$3`, ... after its name, in load order: `Node$2`. **(Q 5)**
    - The CodeView and DWARF writers make the rest: cdb's `app!json::skip_spaces`, and gdb's plain `skip_spaces` (Fact 9).
16. **The interpreter's frames** print `NAMESPACE::name` for a module's procedure, `in Basic::assert (...)`, as cdb names it. The program's and Preload's stay plain.
17. **Basic's private names** are Fact 12's helper list, and none of the C layer. **(Q 3)** Compiler has none to hide. Preload is unchanged.
18. **`tests/projects/NAME/`** is a project, made by Task 1:
    - `NAME/tests/*.rig` follow `tests/run`'s rules, compiled, interpreted and checked;
    - `NAME/errors/*.rig` follow `tests/errors`' rules;
    - each is reported as `tests/projects/NAME/tests/P`;
    - `@PROJECT@` stands for `NAME`'s absolute path;
    - outputs go to `.build/tests/projects/NAME/`.
19. **Spec examples** may write `file=modules/NAME/F.rig` (segments of letters, digits, `_`, `-` and `.`, never `..`) and `file=rig.lock`. Each is written under the example's directory. The `modules/` and `rig.lock` an earlier run left there are removed first, as its `.rig` files are (`runner.cpp:183`).

## Review Focus

1. **Project directory edge cases.** A main file given relative from another directory, `--stdin` with a file that doesn't exist (its directory may not either), `rig build` with no file, a `rig.lock` that is a directory, a lock two levels up, and the walk stopping at `C:\` or `/`. Each should give the nearest lock, or else the file's directory, and never crash or read outside. Tests: Task 1's `project_*` unit tests.
2. **Same names in several scopes link and run side by side.** Two modules and the program each declare:
   - a `helper` procedure, a `count` global and a `Color` struct;
   - an operator `+` on their own `Color`;
   - a generic `pick`, instantiated with `int` in each;
   - a foreign `puts`, and a `#c_call` `compare` handed to C's `qsort`.

   Each scope's code calls its own, compiled, interpreted and in a `#run`. Test: Task 5's `tests/run/module_same_names` (the checker side in Task 3's `module_scopes`).
3. **Generics across scopes.** A module's generic calls its `#scope_module` helper and uses a `#scope_file` type, with a `#modify`. The program instantiates it with its own `Item` while the module declares an `Item` too. A generic struct of the module has a private field type. The instances work. An error inside one names its chain, and qualifies `'program.Item'` against `'shapes.Item'` when one message names both. Tests: Task 3's `module_generics` run test and Task 4's `module_generic_mistakes` error test.
4. **Loading by path.** Each of these must do what its rule says, and one mistake gives one message:
   - a `#load` of a module's `module.rig` beside an `#import` of it;
   - a program loading a module's file that isn't `module.rig`;
   - a project module whose `module.rig` loads a file outside its directory;
   - a file both a module and the program load: one error, and no unknown names after it.

   Tests: Task 1.
5. **cdb shows the right layout behind a pointer** to same-named types: two modules' `Color`, two files' `#scope_file` `Node`, and `Box(Color)` instances of each. gdb's `break helper` stops in both modules'. Test: Task 5's debugger test `module_scopes`.

---

### Task 1: The project, finding modules, and each file's scope

**Spec sections:**
- 2.13: a `#load` of a module's `module.rig` is an `#import`.
- 2.14:
  - "Where modules are" becomes "Finding a module" (Decision 3);
  - "The module's files" covers project modules (Decision 4);
  - "A module's file" keeps `#compiler` to Rig's own places;
  - a new bullet, "Which scope a file belongs to" (Decisions 5 and 6), with the scope rules themselves left to Task 3.
- 7.9: a workspace uses its build program's project.
- 10.1:
  - a new paragraph, **The project**, with Decisions 1 and 2;
  - the exit status list gains a malformed `rig.lock`.
- 9.3: the new messages.

**Files:**
- Modify:
  - `src/load.h` and `src/load.cpp`: `Project`, `project_find`, `project_read_lock`, `module_find`, the scopes, `follow_load`, `add_preload`;
  - `src/ast.h`: `Ast_Scope`, `Ast_File.scopes`, `.file_scope`, `.preload_scope`, `Ast_Load.imports`;
  - `src/driver.cpp`: a workspace's `Load_Options.project`;
  - `tests/runner.cpp`: `tests/projects`, `@PROJECT@`, the spec's `file=` paths.
- Create:
  - `tests/run/modules/scoped_a/module.rig` and `scoped_a/part.rig`, and `tests/run/module_import_project.rig` with its `.out`;
  - `tests/projects/own_module/`: `rig.lock`, `module.rig`, `area.rig`, `modules/util/module.rig`, `tests/uses_own.rig` with its `.out`, `errors/loaded_by_both.rig` with its `.err`;
  - `tests/projects/shadow_basic/`: `rig.lock` (`rig.lock 1` only), `modules/Basic/module.rig`, `tests/project_basic.rig` with its `.out`;
  - `tests/projects/bad_lock/`: `rig.lock` (`rig.lock 2`), `errors/any.rig` with its `.err`;
  - `tests/build/workspace_project/`: `rig.lock`, `modules/greet/module.rig`, `build.rig`, `src/main.rig`, a decoy `src/rig.lock` naming `module decoy`, a decoy `src/modules/greet/module.rig`, `expected.programs` and `main.out`.
- Modify: `tests/errors/import_unknown_module.err` and `import_wrong_case.err`.
- Test: `tests/unit/test_load.cpp`, whose three "there's no module" expectations (Fact 7) gain the project's place.

**Interfaces:**
- Produces:
```cpp
// load.h
// A program's project (spec 10.1): the directory of the nearest rig.lock above its main file, or the
// main file's own directory. All absolute, the host's separators.
struct Project {
    String directory;
    String lock_path;   // its rig.lock; empty when there is none
    String own_module;  // the lock's `module NAME`; empty when there is none
};
// Finds the project of the main file at `path` (from the directory rig runs in), reading the lock
// found (project_read_lock). False with *why, "LOCK:LINE: MESSAGE" (Decision 2), in the arena.
bool project_find(Arena *a, String path, Project *project, String *why);
// Reads lock file `text` (from `lock_path`) into project->own_module; false with *why as above.
bool project_read_lock(Arena *a, String lock_path, String text, Project *project, String *why);
// Module NAME's module.rig for a program of `project` (Decision 3); {} when none, *looked then
// holding every place looked, in order, each once, for the message.
String module_find(Arena *a, const Project *project, const Module_Places *places, String name,
                   Array<String> *looked);
// Load_Options gains:  const Project *project;  // null: project_find on the main file's path
//                      Project *project_found;  // when given, set to the project used (the one given or found),
//                                               // its strings in the tree's arena

// ast.h
struct Ast_Scope {   // the program's or a module's (spec 2.14)
    String name;     // "program", or the module's name
    s32 module_file; // its module.rig's file index; -1 for the program
    bool is_preload;
};
// Ast_File gains: Array<Ast_Scope> scopes;  // [0] the program's, then each module as first reached
//                                           // (Preload's first of them, [1]); empty for a tree no loader made
//                 Array<s32> file_scope;    // file_scope[f]: file f's scope; a file past its end is the program's
//                 s32 preload_scope;        // -1 without Preload
// Ast_Load gains: s32 imports;  // the scope an #import, or a #load of a module's module.rig, imports;
//                               // -1 for a plain #load or a failed one
```

- [ ] **Step 1: Write the failing unit tests** in `test_load.cpp`. Each writes under `.build/tests/load/NAME/`, and each is exact:
  - `project_is_the_nearest_lock`: `p/rig.lock` holds `rig.lock 1`, and `p/a/b/main.rig` exists. `project_find` gives `p`'s absolute path, with `lock_path` `p/rig.lock` and no `own_module`.
  - `project_without_a_lock_is_the_files_directory`: a missing `q/x/main.rig` gives `q/x`. A directory `q/x/rig.lock` doesn't count.
  - `project_lock_module_line`: the lock `# c\n\nrig.lock 1\nmodule shapes\njson https://x v1 sha256-0\n` gives `own_module` `shapes`.
  - `project_lock_mistakes`, each giving its `*why` exactly:
    - an empty lock → `LOCK:1: expected 'rig.lock 1', the lock file's format`;
    - `rig.lock 2` → `LOCK:1: rig.lock format 2 isn't one this rig reads; it reads 1`;
    - `rig.lock 1\nmodule` → `LOCK:2: expected 'module NAME'`;
    - `rig.lock 1\nmodule x-y` → `LOCK:2: 'x-y' isn't a module's name`.
  - `module_find_order`: a project with lock `module own`, `module.rig`, `modules/util/module.rig` and `modules/own/module.rig`, plus places holding `util` and `Basic`:
    - `own` → `PROJECT/module.rig`;
    - `util` → `PROJECT/modules/util/module.rig`;
    - `Basic` → place 1's;
    - `Nope` → `{}`, with `looked` holding `PROJECT/modules` and the two places.
    - `Preload` through `load_program` is the places' own even with `PROJECT/modules/Preload/module.rig` present.
  - `scopes_of_files`: `main.rig` loads `b.rig` and imports `m`, whose `module.rig` loads `c.rig` and `../shared/d.rig`. `scopes` is `program`, `Preload` and `m`, in that order (Decision 5), and `file_scope` puts main and b in 0, and `module.rig`, c and d in `m`'s. `Ast_Load.imports` is set on the `#import` and -1 on the `#load`s.
  - `load_of_a_module_file_is_an_import`: `#load "modules/m/module.rig";` beside `#import "m";` reads one file, and both loads have `imports` set to `m`'s scope.
  - `file_loaded_from_two_scopes`: main loads `shared.rig` and imports `m`, whose `module.rig` loads `../../shared.rig`. That gives exactly one error, at `m`'s `#load` string: `'.../shared.rig' is loaded by both the program and m; a file belongs to one module`. `lost_a_file` is set.
  - `workspace_uses_the_given_project`: `Load_Options.project` pointing at `p` makes `p/q/main.rig`'s `#import "util"` find `p/modules/util`, though `p/q/rig.lock` exists.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe project_` and `bin\unit-tests.exe scopes_of_files`. Expected: they don't compile, since `Project` and `project_find` are undeclared.
- [ ] **Step 3: Implement.**
  - The loader: `project_find`, `project_read_lock` and `module_find`.
  - `load_target` calls `module_find`, and `no_module_message` takes the `looked` list.
  - Files and scopes:
    - Scopes are made in `follow_load` and `add_preload`.
    - `Seen_Files` keeps each file's scope.
    - A known file reached from another scope is the error.
    - A `#load` resolves to a module when its target's key equals the key of `module_find`'s result for its parent directory's name, or of the project's own module.
  - `load_program` sets `tree->load_failure` from `project_find`'s `*why`.
  - The driver passes the build program's `Project` to every workspace.
  - The runner:
    - a `tests/projects` section after `tests/build`. Make `run_test`, `interpreted_test`, `error_test` and the check tests take the program's directory and its output directory, instead of their literals;
    - `@PROJECT@` in `with_module_placeholders`, its path given per test: `tests/run`'s, `tests/errors`', and each project's, absolute;
    - the spec's `file=` paths (Decision 19).
- [ ] **Step 4: Write the end-to-end tests.**
  - `tests/run/module_import_project.rig` imports `scoped_a` (from `tests/run/modules`) and prints a value from `module.rig` and from `part.rig`. Until Task 3, the module's names join the one top level.
  - `tests/projects/own_module`:
    - its lock is `# rig.lock\nrig.lock 1\nmodule shapes\n`, and its `module.rig` loads `area.rig`;
    - `tests/uses_own.rig` imports `shapes` and `util` and prints `square_area(3)`;
    - `errors/loaded_by_both.rig` holds `#import "shapes"; #load "../area.rig";`. The program's `#load` reads `area.rig` first (Decision 6's reading order), so its `.err` is Decision 6's message at `@PROJECT@/module.rig`'s `#load "area.rig"` string: `'@PROJECT@/area.rig' is loaded by both the program and shapes; a file belongs to one module`.
  - `tests/projects/shadow_basic`: `#import "Basic"; main :: () { greet(); }` prints the project Basic's `greet` line, and Rig's Basic isn't read.
  - `tests/projects/bad_lock/errors/any.rig`: the `.err` is `rig: error: @PROJECT@/rig.lock:1: rig.lock format 2 isn't one this rig reads; it reads 1`, alone, with exit 1.
  - `tests/build/workspace_project`: the workspace's `src/main.rig` imports `greet` and prints `greet from the build program's project`. The decoys print something else, and the lock's `module decoy` isn't found.
  - `import_unknown_module.err` and `import_wrong_case.err` become `... (looked in @PROJECT@/modules, @BIN_MODULES@ and @MODULES@)`.
- [ ] **Step 5: Write the spec, then run the tests.** Write the spec sections above, with a ```` ```rig ```` example using `file=modules/greet/module.rig` (Decision 19). Then run both hosts' full commands (Global Constraints). Expected: everything passes, and `basic_import_and_load`, `basic_print` and `preload_imported_too` are unchanged.
- [ ] **Step 6: Commit.** `git commit -m "Find a project's modules and give each file a scope"`, then push.

### Task 2: The syntax: `#scope_*`, named imports, qualified types

**Spec sections:**
- 2.7: eighteen directives, the three new ones placed and their misplacement messages (Decision 7).
- 2.13 and 2.14: `ImportDecl = [ identifier "::" ] "#import" string_lit ";"`.
- Appendix A:
  - `ScopeDirective = "#scope_module" | "#scope_file" | "#scope_export" .` as a `TopLevel`;
  - a `QualifiedName = identifier "." identifier` in `TypeName` and in the generic struct's instance.
- Appendix B: the three directives (2.14).

**Files:**
- Modify:
  - `src/ast.h`: `Visibility`, a `visibility` field on `Ast_Proc`, `Ast_Var`, `Ast_Const`, `Ast_Struct`, `Ast_Enum` and `Ast_Load`, plus `Ast_Load.alias` and `.alias_pos`, `Ast_Type.qualifier` and `.qualifier_pos`;
  - `src/parser.cpp`: `parse_top_level_declaration`, `parse_load`, `parse_type`, the directives' recovery (`is_top_level_directive`, `parser.cpp:148`);
  - `src/parser.h`;
  - `src/ast.cpp`: printing and copying the new fields;
  - `editors/vscode/syntaxes/rig.tmLanguage.template.json` and its generated `rig.tmLanguage.json`;
  - `editors/vscode/test/check.js`;
  - `editors/vscode/package.json` and `vsix/extension.vsixmanifest` (`0.14.0`);
  - `editors/vscode/README.md`.
- Create: `tests/errors/scope_directive_mistakes.rig` and its `.err`.
- Test: `tests/unit/test_parser.cpp`, `tests/unit/test_grammar.cpp`.

**Interfaces:**
- Produces:
```cpp
// ast.h
enum Visibility : u8 { VISIBILITY_EXPORT, VISIBILITY_MODULE, VISIBILITY_FILE };  // spec 2.14
// on each top-level declaration kind above:  Visibility visibility;  // the #scope_* before it in its file
// Ast_Load gains:  String alias; Position alias_pos;  // J in J :: #import "json"; empty for a plain one
// Ast_Type gains:  String qualifier; Position qualifier_pos;  // J in J.Json_Value or J.Table(K, V)
//                                                            // (AST_TYPE_NAME, AST_TYPE_INSTANCE); empty when none
```

- [ ] **Step 1: Write the failing parser tests**, in `test_parser.cpp`:
  - `scope_directives_set_visibility`: in `a :: 1; #scope_module b :: () {} #scope_file S :: struct {} #import "m"; operator + :: (x: S, y: S) -> S { return x; } #scope_export E :: enum { A; }`, the visibilities are `a` EXPORT, `b` MODULE, `S` FILE, the import FILE and `E` EXPORT. The operator's is EXPORT, which is ignored.
  - `named_import`: `J :: #import "json";` is an `Ast_Load` with `is_import`, `path` `json`, `alias` `J` at 1:1, and `path_pos` at the string.
  - `qualified_types`: `x: J.Value; y: *J.Map(int, J.Key); f :: (v: J.Value) -> J.Value {}` gives `AST_TYPE_NAME` with `qualifier` `J`, `name` `Value`, and an `AST_TYPE_INSTANCE` `Map` with `qualifier` `J` and an argument qualified too.
  - `scope_directive_mistakes`, each alone, exactly:
    - in a body → `#scope_file can only be at the top level`, at the `#`;
    - in a top-level `#if` branch → `#scope_module can't be in an #if's branch, for now`;
    - among a struct's fields → `#scope_export can only be at the top level`, and the struct is given up unless the directive is in column 1, where it is the next declaration and the struct's message is today's `expected '}', found directive`, as for a `#load` there;
    - after a signature → `expected '{', found directive`;
    - `J :: #import;` → `expected a string after #import, as in #import "Basic";`;
    - `J : #import "x";` → today's message for `:` followed by a directive.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe scope_directives`. Expected: FAIL, with the directive read as `expected identifier, found directive`.
- [ ] **Step 3: Implement the parser.**
  - A per-file current visibility in `Parser`, set by the three directives.
  - `parse_load` takes an optional `IDENT ::` before `#import`.
  - In `parse_type`, an identifier followed by `.` and an identifier is a qualified name. An expression's `J.x` stays an `Ast_Member`, which Task 4 resolves.
  - The recovery treats the three directives as top-level directives, so one in column 1 ends an unclosed body or struct.
- [ ] **Step 4: The editor.**
  - The grammar colours the three directives as `keyword.other.directive.rig`, which the generic rule may already do, and the named import's `J` as `entity.name.namespace.rig`.
  - `check.js` gains `the grammar colours a named import and the scope directives`, with `assertScopes('J :: #import "json";', { J: 'entity.name.namespace.rig', '#import': 'keyword.other.directive.rig' })` and `assertScopes('#scope_file', { '#scope_file': 'keyword.other.directive.rig' })`.
  - Bump the version.
- [ ] **Step 5: Write `tests/errors/scope_directive_mistakes` and the spec, then run the tests.** The error test has one of each mistake from Step 1. Then run both hosts' full commands and `node editors/vscode/test/check.js`. Expected: everything passes.
- [ ] **Step 6: Commit.** `git commit -m "Parse #scope_module, #scope_file, #scope_export and named imports"`, then push.

### Task 3: The checker's scopes

**Spec sections:**
- 2.14: "One top level" becomes **Scopes**, with the issue's Scopes, Visibility, Imports and Lookup decisions and Decisions 8 and 9. It gets a ```` ```rig ```` example with `file=modules/...` blocks: a module with a `#scope_module` helper, a `#scope_file` name, an import not passed on, and a program declaring its own `min` beside `#import "Basic";`. It also gets a ```` ```rig error ```` example with the ambiguity message.
- 4.6: rewritten. The top level is per scope, and the program's own name precedes an import's (the #230 paragraph goes). Preload's and the predeclared names are reserved everywhere.
- 4.7: the lookup order.
- 4.9: the sentence at `:2050` (Fact 14).
- 7.4: `main` is the program scope's. 7.9: "none of its files declares main" becomes the program's files.
- 7.11 and 7.12: a generic is checked, instantiated and `#modify`-run in the scope that declares it.
- 7.13: operators are in no scope, program-wide, and "Declared twice" is reworded (Decision 10).
- 9.3: the new messages.

**Files:**
- Modify:
  - `src/check.h`: `Check_Scope`, the `Checker` fields that replace `top_level`, the new `check_lookup`;
  - `src/checker.h`: the rules header;
  - `src/checker.cpp`: `declare_predeclared`, `declare_top_level`, `find_name`, `check_lookup`, the Preload finds, the decider, `main`;
  - `src/check_expr.cpp` and `src/check_generic.cpp`: Fact 2's call sites;
  - `src/check_run.cpp:307`, `src/ast.cpp:1271`, `src/ast.h` (`Ast_Proc.is_program_main`), `src/lower.cpp`: Fact 3's sites.
- Create:
  - `tests/run/modules/shapes/` and `tests/run/modules/paint/`, each with `module.rig` and one loaded file;
  - `tests/run/module_scopes.rig` with its `.out` and `.build.out`;
  - `tests/run/module_generics.rig` with its `.out`;
  - `tests/run/basic_name_free.rig` with its `.out`: the old `basic_name_taken` program, now running;
  - `tests/errors/module_names.rig` with its `.err`.
- Delete:
  - `tests/errors/basic_name_taken.rig` and `.err`, and `tests/errors/load/basic_name_taken_outer.rig` and `_inner.rig`. Move the `load/` files to `tests/run/load/`.
- Test: `tests/unit/test_checker.cpp`; and `tests/unit/test_load.cpp`, whose `a_module_keeps_a_name_against_the_program` (`:2420`, #230's rule) becomes `the_program_keeps_its_names_against_a_module`: the same files, but the program's `widget` and `gadget` taking and returning an `int` (today's take nothing, which only Alpha's taking the calls made work); no messages, main's calls finding the program's, and Alpha's `use_both` Alpha's own.

**Interfaces:**
- Consumes:
  - Task 1's `Ast_File.scopes`, `.file_scope`, `.preload_scope` and `Ast_Load.imports`;
  - Task 2's `visibility`.
- Produces:
```cpp
// check.h
struct Check_Scope {
    Table<Ast *> names;    // its own names, public and #scope_module, visible in all its files
    Array<s32> imports;    // the scopes its plain, scope-wide #imports import, each once
};
// Checker: `top_level` goes; in its place:
//   Table<Ast *> predeclared;           // OS, Operating_System, the array procedures (declare_predeclared)
//   Array<Check_Scope> check_scopes;    // by Ast_File.scopes index
//   Array<Table<Ast *>> file_names;     // by file: its #scope_file names
//   Array<Array<s32>> file_imports;     // by file: the scopes its file-only #imports import
// The declaration `name` means at `at` (Decision 8), steps 1-5; the ambiguity said there once.
Ast *check_lookup(Checker *c, String name, Position at, Using_Name *through);
// Steps 2-5 alone, for a top-level lookup with no blocks around it (Fact 2's direct table_gets).
Ast *check_top_level_name(Checker *c, String name, Position at);
// The scope of file `file` (Ast_File.file_scope).
s32 check_scope_of(Checker *c, s32 file);
// ast.h: Ast_Proc gains  bool is_program_main;  // the program scope's main (Decision 11), set by declare_top_level
```

- [ ] **Step 1: Write the failing checker tests**, in `test_checker.cpp`. Each loads files written under `.build/tests/checker/NAME/` with Preload and expects exact messages. The modules `m` and `n` are in `NAME/modules/`.
  - `scopes_hide_and_show`:
    - `m` declares `pub :: () {}` and `#scope_module hid :: () {}`, plus `#scope_file own :: () {}` in its `part.rig`.
    - In main, `#import "m";` and `main :: () { pub(); hid(); own(); }` give `unknown identifier 'hid'` and `unknown identifier 'own'`.
    - Inside `m`, `module.rig` calling `hid()` and `part.rig` calling `own()` say nothing. `module.rig` calling `own()` is `unknown identifier 'own'`.
  - `program_name_precedes_import` (replaces #230): `#import "Basic"; min :: (a: int, b: int) -> int { return a; } hash :: (x: int) -> int { return x; } main :: () { x := min(1, 2); t: Table(string, int); table_set(*t, "a", 1); }` gives no messages. The call's `proc` is the program's `min`, and Basic's `table_set(K = string, V = int)` instance still calls Basic's generic `hash` (its `hash(T = string)` instance), not the program's. (No Basic procedure calls `min`: `clamp` compares directly.)
  - `imports_not_passed_on`: `m` imports `n`, whose `deep` is public. main imports `m` and calls `deep()` → `unknown identifier 'deep'`. Code inside `m` calling `deep()` says nothing.
  - `import_ambiguity`: `m` and `n` each declare public `Color :: struct { v: int; }`. main imports both, and `c: Color;` gives exactly:
    ```
    'Color' is both m's (at .../modules/m/module.rig:1:1) and n's (at .../modules/n/module.rig:1:1); import one by name, as in M :: #import "m";
    ```
    It is said once though `Color` is used twice on one line, and `main` declaring its own `Color` instead says nothing.
  - `file_only_import`: `a.rig` has `#scope_file #import "m";` and uses `pub`, and `b.rig` using `pub` is `unknown identifier 'pub'`.
  - `scope_clashes`:
    - `#scope_file x :: 1;` in `a.rig` and `x :: 2;` in `b.rig`, both program files, give `'x' is already declared at .../a.rig:L:1`, at `b.rig`'s.
    - Two files' `#scope_file x` say nothing.
    - `m` declaring `Allocator :: struct {}` gives `'Allocator' is already declared at .../Preload/module.rig:L:C`.
    - `m` declaring `OS :: 1;` gives today's predeclared message.
  - `module_main_is_no_entry`: `m` declares `main :: () {}`, the program declares its own `main`, and there are no messages. Only the program's has `is_program_main`. A program without `main` that imports `m` is `a procedure called 'main' is needed` (today's message, `tests/errors/load_no_main.err`).
  - `generic_in_its_scope`: `m` declares `#scope_module helper :: (x: int) -> int { return x + 1; }`, then `bump :: (v: $T) -> T #modify { return helper(1) == 2; } { return cast(T) helper(cast(int) v); }`. Then `#scope_file Inner :: struct { a: int; }` and `make :: (v: $T) -> Inner { return .{cast(int) v}; }`. main calls `bump(3)`, `bump(cast(u8) 4)` and `make(5)`, with no messages.
  - `preload_found_by_scope`: `m` declaring `Context :: struct {}` is the Preload error, and `c->file->context_type` stays Preload's.
  - `decider_sees_its_scope`: `m` holds `LEVEL :: 2; #if LEVEL > 1 { deep :: 1; }`, and the program's own `LEVEL` is 0. The branch is taken in `m`.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe scopes_` and `bin\unit-tests.exe program_name_precedes`. Expected: FAIL, since the names still join one top level.
- [ ] **Step 3: Implement.**
  - `declare_top_level` fills the tables by the decl's file scope and visibility.
  - `Check_Scope.imports` and `file_imports` come from the tree's `Ast_Load`s (`imports >= 0`, file-only by `visibility`).
  - The lookup follows Decision 8. Ambiguity is said once per `at`, kept in a `Table` of positions.
  - Fact 2's callers pass the node's `pos`.
  - The Preload finds test `file_scope == preload_scope` instead of `in_module`.
  - `is_program_main` is set and read at Fact 3's sites.
  - The decider gets the same tables.
- [ ] **Step 4: Write the end-to-end tests.** Each run test passes compiled, interpreted and under `rig check`.
  - `tests/run/module_scopes.rig` imports `shapes` and `paint`.
    - Each module has a `#scope_module helper`, a `#scope_file` `count` global and a public procedure that uses them.
    - The program declares its own `helper` and `count`.
    - A top-level `#run` calls `shapes`' public procedure, and its `.build.out` holds what that prints.
    - `main` prints each module's result and the program's own.
  - `tests/run/module_generics.rig` covers Review Focus 3's run cases, a `#run` among them.
  - `tests/run/basic_name_free.rig`, the old `basic_name_taken` program, rewritten to run:
    - its `min`, `Table`, `sort` (outer) and `hash` (inner) are the program's. Its `Table` is `#scope_file` in the main file, so `load/basic_name_taken_inner.rig` can still name Basic's `Table(string, int)` (Decision 8's step 3 then step 4), there being no named import before Task 4;
    - the inner file's procedure fills a Basic `Table(string, int)` with `table_set` and gives `table_find`'s result: Basic's `table_set` still hashes with Basic's own `hash`;
    - `sort_me` calls the program's own `sort`, which now takes precedence over Basic's (the old one called Basic's `sort(items, less_int)`), while Basic's own calls of its `sort` still find Basic's;
    - `main` prints `min(1, 2)`, `Table.{7}.x`, `sort_me()` and the inner procedure's `table_find` result.
  - `tests/errors/module_names.rig` holds the ambiguity message and one each of `hid` and `own` unknown.
- [ ] **Step 5: Write the spec, then run the tests.** Write the sections above, and add this task's `## Changed` entries (Global Constraints). Then run both hosts' full commands. Expected: everything passes, `basic_*` unchanged.
- [ ] **Step 6: Commit.** `git commit -m "Give each module and the program a scope of its own"`, then push.

### Task 4: Named imports, qualified names, and messages that tell types apart

**Spec sections:**
- 2.14: **Named imports** (Decision 12), with a ```` ```rig ```` example (`J.parse`, `J.Value`, `J.Mode.A`, `J.Vec2.{1, 2}`, `J.Box(int)`), a plain and a named import of one module together, and a ```` ```rig error ```` example with the `#scope_module` message.
- 3.23: a written instance may be qualified.
- 5.12: member access through a module's name.
- 5.17: a qualified type before `.{`.
- 9.1: Decision 13's qualifying rule, with an example.

**Files:**
- Modify:
  - `src/check_expr.cpp`: `check_member`, the names-a-type sites `631, 2880, 2889, 2934`, `check_named`, and every two-type message;
  - `src/checker.cpp`: `resolve_type_or_void` (`:367`), a qualified `AST_TYPE_NAME`;
  - `src/check_generic.cpp`: a qualified `AST_TYPE_INSTANCE`;
  - `src/types.h` and `src/types.cpp`: `type_name_qualified`, `Type.scope_name`.
- Create:
  - `tests/run/module_named_import.rig` with its `.out`;
  - `tests/errors/module_named_mistakes.rig` with its `.err`;
  - `tests/errors/module_generic_mistakes.rig` with its `.err`.
- Test: `tests/unit/test_checker.cpp`.

**Interfaces:**
- Consumes: Task 2's `Ast_Load.alias` and `Ast_Type.qualifier`, and Task 3's `check_lookup`.
- Produces:
```cpp
// check.h
// The declaration that e names, when e is a name or a module's member J.x (an Ast_Member whose operand
// names a named import); null otherwise. What the sites that ask "is this a type's name" call.
Ast *check_named_decl(Checker *c, Ast *e);
// types.h
// Type gains: String scope_name;  // a declared struct's, union's or enum's scope (Ast_Scope.name); an
//                                 // instance's, its generic's; empty for the language's own types
// type_name with every declared type in it written SCOPE.Name (Decision 13).
String type_name_qualified(Arena *a, Type *t);
// check.h
// Two types' names for one message: plain, unless they differ but read alike, then both qualified.
void check_type_names(Checker *c, Type *a, Type *b, String *a_name, String *b_name);
```

- [ ] **Step 1: Write the failing checker tests:**
  - `named_import_reaches_public_names`: `m` declares `parse :: (s: string) -> int`, `Value :: struct { n: int; }`, `Mode :: enum { A; B; }`, `Box :: struct (T: Type) { v: T; }` and `#scope_module hidden :: 1;`. main has `J :: #import "m";` and uses `J.parse("1")`, `v: J.Value;`, `w := J.Value.{2};`, `k := J.Mode.A;`, `b: J.Box(int);`, `f := J.parse;` and `p: *J.Value;`, with no messages.
  - `named_import_mistakes`, each alone, exactly:
    - `J.nope()` → `'nope' isn't one of m's public names`;
    - `J.hidden` → `'hidden' isn't one of m's public names; it's #scope_module, at .../modules/m/module.rig:L:1`;
    - `x := J;` → `'J' is a module, not a value; name one of its declarations, as in J.name`;
    - `J :: 1;` beside the import → `'J' is already declared at ...`;
    - `t: J.Nope;` → `'Nope' isn't one of m's public names`.
  - `plain_and_named_together`: `#import "m"; J :: #import "m";`, then `parse("1")` and `J.parse("1")` give no messages.
  - `messages_qualify_alike_types`, each exactly:
    - `m` and the program each declare `Color :: struct { v: int; }`, and the program's `a: Color = m_color();` (with `M :: #import "m"; m_color :: () -> M.Color`) gives today's conversion message, qualified: `a value of type 'm.Color' doesn't convert to 'program.Color' implicitly`;
    - with the program's type renamed `Hue`, the message is today's plain one;
    - `*m.Color` against `*program.Color` is qualified at depth.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe named_import`. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - `check_member` resolves `J.x` through the alias's scope, public names only.
  - `resolve_type_or_void` and the instance resolution handle a `qualifier`.
  - Fact 2's names-a-type sites call `check_named_decl`.
  - `check_type_names` goes into every diagnostic that formats two or more `type_name()` results. Find them with `grep -n 'type_name(c->arena' src/check*.cpp` (98 calls at 2facc45, 67 in `check_expr.cpp`, 27 in `checker.cpp`, 4 in `check_generic.cpp`; many messages span lines, so read each): the conversion, argument, assignment, return, operand-mismatch, cast, switch and `#symmetric` messages among them.
  - `Type.scope_name` is set in `new_struct_type`, `declare_enum_type` and `make_struct_instance`.
- [ ] **Step 4: Write the end-to-end tests.**
  - `tests/run/module_named_import.rig` imports `tests/run/modules/paint` by name as `P` and plainly, and uses every form of Step 1, printing each.
  - `tests/errors/module_named_mistakes.rig` holds one of each mistake from Step 1.
  - `tests/errors/module_generic_mistakes.rig`, Review Focus 3's error: a generic of `shapes` instantiated with the program's `Item`, whose body assigns an `Item` (the program's) to a `shapes.Item`. It gives `a value of type 'program.Item' doesn't convert to 'shapes.Item' implicitly`, then `    in 'make' with T = Item, called at ...`.
- [ ] **Step 5: Write the spec, then run the tests.** Run both hosts' full commands. Expected: everything passes.
- [ ] **Step 6: Commit.** `git commit -m "Reach a module by name, and qualify types that read alike"`, then push.

### Task 5: Symbols, debug namespaces and the interpreter's frames

**Spec sections:**
- 10.7:
  - the compile unit stays C (Fact 9 says why);
  - each module's namespace, with what gdb and cdb show and how to break in them (`break skip_spaces` in gdb, `bp app!json::skip_spaces` or `bm app!*skip_spaces` in cdb);
  - Preload and the program outside every namespace;
  - the instance argument rule;
  - the `$2` suffix of a repeated type name (Decision 15);
  - symbols (Decision 14).
- 7.11: an instance's symbol in a module. 7.13: an operator's symbol in a module.
- 7.8 and 10.8: the frames' names (Decision 16).

**Files:**
- Modify:
  - `src/lower.cpp`: `proc_symbol`, `declare_proc`, `lower_global`, `constant_index`, `hides_a_name`, a program-wide symbol table;
  - `src/ir.h`: `Ir_Proc.debug_scope`, `Ir_Global.debug_scope` and `.source_name`, and `Ir_Var.debug_scope` (a top-level constant's, in `Ir_Module.constants`);
  - `src/llvm_backend.cpp`: namespaces at `:1404` (functions), `:909` (a struct's stand-in), `:945-972` (structs and unions), `:1163` (enums), `:2115` (constants) and `:2235` (globals, named by `source_name`); `:1800`, a procedure's own data constant, stays in its block;
  - `src/interp.cpp:482`;
  - `src/compiler_module.cpp:188`.
- Modify:
  - `tests/errors/basic_assert_run.err:4,10` and `generic_run.err:4` (`in Basic::assert`);
  - `tests/debug/basic_generic.cdb` (`x basic_generic!Basic::table_set*`, `bp @!"basic_generic!Basic::table_set(K = string, V = int)"` and the rest) and its `.cdb.expect`, `tests/debug/break_at_allocation.cdb` (`bp break_at_allocation!Basic::memory_debugger_break`) and its `.cdb.expect`, and `tests/debug/constants.cdb` (`?? Basic::TIME_TEXT_MAX`; its `.cdb.expect` should stay, and `constants.gdb`'s `print TIME_TEXT_MAX` keeps working, Fact 9). Only the qualified names change.
- Create:
  - `tests/run/module_same_names.rig` with its `.out` and `.build.out`, using `tests/run/modules/shapes` and `paint` grown as Review Focus 2 says;
  - `tests/debug/module_scopes.rig` with its `.gdb`, `.gdb.expect`, `.cdb` and `.cdb.expect`, and `tests/debug/modules/shapes/` and `tests/debug/modules/paint/`.
- Test: `tests/unit/test_ir.cpp`, `tests/unit/test_llvm.cpp`.

**Interfaces:**
- Consumes: Task 1's `Ast_File.scopes`, `.file_scope` and `.preload_scope` (lowering has the tree but no `Checker`, so it can't call Task 3's `check_scope_of`), Task 3's `Ast_Proc.is_program_main`, and Task 4's `Type.scope_name`.
- Produces:
```cpp
// ir.h
// Ir_Proc gains:   String debug_scope;  // the namespace a debugger names it in: its module's name; empty for
//                                       // the program's and Preload's (Decision 15)
// Ir_Global gains: String debug_scope; String source_name;  // name stays the symbol
// Ir_Var gains:    String debug_scope;  // a top-level constant's (Ir_Module.constants), as Ir_Global's; empty
//                                       // for every other variable
```

- [ ] **Step 1: Write the failing unit tests.**
  - `test_ir.cpp`, `module_symbols_are_unique`: the IR of a program with modules `m` and `n`, each with `helper`, `count`, a generic `pick` used with `int`, `operator +` on its own `Color` and a foreign `puts`, plus the program's own `helper`. The procedures are named:
    - `m.helper`, `n.helper`, `helper`;
    - `m.pick$T$int`, `n.pick$T$int`;
    - `m.operator$add$Color$Color`, `n.operator$add$Color$Color`;
    - `m.puts` and `n.puts`, each with `c_name` `puts`.

    The globals are `m.count` and `n.count`, each with `source_name` `count` and `debug_scope` its module's. Two program files' `#scope_file helper` are `helper` and `helper$2`.
  - `test_llvm.cpp`, `module_declarations_in_namespaces`: the module's debug metadata, printed, has one `!DINamespace(name: "m"` with `m`'s `DISubprogram(name: "helper"` scoped in it, `m`'s `DICompositeType` `Color` scoped in it, and the program's `helper` scoped in the file. Two `#scope_file` `Node`s of one scope have the names `Node` and `Node$2`.
  - `compiler_procedures_by_rig_name`: a build program's `create_workspace` call reaches `build_create_workspace` with a module of the program also declaring `create_workspace`.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe module_symbols` and `bin\unit-tests.exe module_declarations`. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - Lowering follows Decision 14, with a `Table<s32> symbols_taken` to number collisions.
  - The backend makes one namespace per `debug_scope`, as the scope of functions, globals, constants and types (Decision 15, Q 1 and Q 2). Types get theirs from `Type.scope_name`.
  - The interpreter's frames print `debug_scope::source_name`.
  - `compiler_module_call` matches `ir_c_name(proc)`.
- [ ] **Step 4: Write the end-to-end and debugger tests.**
  - `tests/run/module_same_names.rig` covers Review Focus 2, compiled and interpreted. Its top-level `#run` calls each module's `helper` and each `pick` instance.
  - `tests/debug/module_scopes.rig`: `shapes` and `paint` each declare a `#scope_module helper`, a `Color` of a different layout, a `#scope_file` `Node`, and a global pointer to each. `shapes` has a second file with its own `#scope_file` `Node` of another layout (`Node$2`). The program declares a generic `Box :: struct (T: Type)` and, through `S :: #import "shapes";` and `P :: #import "paint";`, globals pointing at a `Box(S.Color)` and a `Box(P.Color)`, debug-named `Box(shapes::Color)` and `Box(paint::Color)` (Review Focus 5, Decision 15). `main` calls a public procedure of each module, which calls its `#scope_module` helper: `main` itself can't name the helpers.
    - The gdb script:
      - `break helper` → `Breakpoint 1 at ...: helper. (2 locations)`;
      - `run` and `bt` → `helper (...) at .../tests/debug/modules/shapes/module.rig:L`;
      - `print *shapes_color` → shapes' fields, and `print *paint_color` → paint's;
      - `info functions helper` lists both files.
    - The cdb script:
      - `x module_scopes!*helper*` lists `module_scopes!shapes::helper` and `module_scopes!paint::helper`;
      - `bp module_scopes!shapes::helper`, `g` and `k` → `module_scopes!shapes::helper`;
      - `?? shapes::shapes_color->r2` → shapes' field;
      - `?? paint::paint_color->g` → paint's field;
      - the same for each `Node` pointer, `Node$2`'s included, and each `Box(Color)` pointer. This pins Fact 11.
  - Update the five `.cdb`/`.cdb.expect` files and the two `.err` files (Files). Diff each against `git show HEAD:...` and confirm that only qualified names changed.
- [ ] **Step 5: Write the spec, then run the tests.** Run both hosts' full commands, with `RIG_DEBUGGER_TESTS=required`. Expected: everything passes, and every other `.gdb.expect` and `.cdb.expect` is unchanged (Q 2's recommendation).
- [ ] **Step 6: Commit.** `git commit -m "Give module declarations unique symbols and debug namespaces"`, then push.

### Task 6: Basic's and Compiler's private helpers, the READMEs, the site

**Spec sections:**
- 2.14's list of the modules that ship with rig: each lists only its public names, and its README says which.
- 1.3 and any other example that relied on the one top level: re-check with `bin/run-tests`' spec tests.

**Files:**
- Modify:
  - `modules/Basic/*.rig`: `#scope_module` before Decision 17's names, each file's header saying which of its names are the module's own and why;
  - `modules/Basic/README.md`:
    - "Importing it" says what a program sees: its own names first, Basic's public names, none of the private ones;
    - the private names are gone from every list and code span;
  - `modules/Compiler/README.md`: "An imported file's declarations join the program's one top level" becomes the scope rule, with nothing to hide;
  - `modules/Preload/README.md`: the same sentence, if it has one;
  - `site/features.md`, the **Modules** bullet (`:15`): scopes, `#scope_module` and `#scope_file`, named imports, a project's own module and its `modules/`;
  - `README.md:93`, the one line: `- **Programs and modules:** several files with `#load`, modules with `#import` and scopes of their own, a project's own `modules/`, conditional compilation with `#if`.`
- Test: `tests/unit/test_checker.cpp`.

**Interfaces:**
- Consumes: Task 2's `visibility` and Task 1's `Ast_File.scopes`.
- Produces:
```cpp
// ast.h
// The top-level names that scope `scope` of `file` makes public (visibility EXPORT, its files' alone),
// sorted, in the arena: what a README lists.
Array<String> ast_public_names(Ast_File *file, s32 scope, Arena *a);
```

- [ ] **Step 1: Write the failing test** `module_readmes_list_their_public_names`. It loads a program importing `Basic` and `Compiler` with rig's own places. For each module:
  - every name from `ast_public_names` appears in the module's `README.md` as a code span starting with it: `` `NAME` ``, `` `NAME(``, `` `NAME :: `` or `` `NAME: ``;
  - no `#scope_module` name of the module appears as such a code span;
  - each of Decision 17's 18 names is a `#scope_module` declaration of Basic's, none of them in `ast_public_names`.

  It fails on Basic today through the last check, since Fact 12's helpers are public. (The first two alone pass today: the README lists every top-level name, and nothing is `#scope_module` yet.)
- [ ] **Step 2: Run it to see it fail.** Run `bin\unit-tests.exe module_readmes`. Expected: FAIL, naming `format_u64_after` first.
- [ ] **Step 3: Move Decision 17's names under `#scope_module`, and rewrite the READMEs.**
  - Group the private declarations at each file's end where they can move, so one `#scope_module` serves a file. Where a private declaration must stay in place for its comment's sake, use `#scope_module` before it and `#scope_export` after it.
  - The three in `#if` branches (Fact 12) can't have a directive inside the branch (Decision 7, Settled 4). `environment.rig`'s branch holds only its two, so `#scope_module` goes before that `#if` and `#scope_export` after it. `wide.rig`'s branch also holds public procedures, so `to_wide_path` moves into an `#if OS == .WINDOWS` of its own, after a `#scope_module`.
  - Add the `## Changed` entry listing the private names.
- [ ] **Step 4: Run the tests.** Run both hosts' full commands, then both release builds with both test programs, then `cd site && npm ci && npm run docs:build`. Expected: everything passes, and no `tests/run` program needed a change: none uses a private name (Fact 12).
- [ ] **Step 5: Commit.** `git commit -m "Hide Basic's internal helpers under #scope_module"`, then push. Mark the PR ready after the independent review.

## Not in this plan

- `rig.lock`'s dependency lines, the cache, checksums, `rig get`, `rig fetch`, `rig vendor`, `rig remove` and `via` (#253 to #255). Task 1's `module_find` leaves step 3 for #253.
- `#library` and `#system_library` (#257).
- Hiding Preload's `__` helpers. They stay reserved names, as today.
- Two versions of one library in one program (a non-goal).

## Limitations found

1. **gdb doesn't show the namespaces** while Rig's DWARF unit is C99 (Fact 9). `break skip_spaces` and `break print_line` work, as the issue requires. But gdb names the function `skip_spaces`, not `json::skip_spaces`, can't take `json::skip_spaces`, and picks one of two modules' same-named types for `ptype struct Color`. The design's "gdb shows `json::skip_spaces`" holds only with a C++ unit, which changes 18 of 28 gdb tests' output (Fact 9, Question 1).
2. **cdb needs the qualified name.** `bp app!print_line` no longer finds Basic's `print_line`: it is `bp app!Basic::print_line`, or `bm app!*print_line` (Fact 10). The design promises only gdb's short form, and the cdb tests change where they name Basic.
3. **`#compiler` "only in Rig's own Compiler module"** can't be literal: Preload's `__runtime_error` is `#compiler` (spec 7.9). The plan keeps today's rule, Rig's own places (Decision 4), which keeps project and fetched modules out as the issue intends.
4. **The design's "#c_call procedures keep their C names"** would let two modules' `#c_call compare` share a symbol, against the issue's binding "two declarations never share one". A `#c_call` procedure is never exported, so Decision 14 mangles it.
5. **Unique debug names are needed for cdb's sake** (Fact 11): cdb resolves a pointer's struct by its name, and a unique identifier doesn't help. Module namespaces cover module types. Same-named `#scope_file` types, and instances whose arguments read alike, need a rule the issue doesn't give (Question 5, Decision 15).
6. **`Type_Info.name` stays plain,** so two modules' `Color`s describe themselves alike at run time. That's the issue's decision, and Basic's `print` of an `Any` shows the same name for both.

## Questions for the maintainer

1. **Should gdb show `json::skip_spaces`?** The issue requires `break skip_spaces` to work in gdb, and cdb to name `app!json::skip_spaces`. Both hold with Rig's C99 unit and namespaces (Facts 9 and 10). But gdb then shows plain names, which the design expected to be qualified.
   - **(a) Keep C99.** gdb shows `skip_spaces`, cdb `json::skip_spaces`, and no existing gdb test changes. The interpreter's frames follow the debug information and cdb: `in Basic::assert`.
   - **(b) Switch the unit to C++**, with parameterless Itanium linkage names (`_ZN4json11skip_spacesE`) so gdb doesn't append parameter lists. gdb shows and takes `json::skip_spaces`. But gdb drops `struct` from every type, shows enums' base types, prints bools as `true` and procedure values as `<add>`, and a Rig variable named `new`, `this`, `class`, `delete` or `template` can't be printed in gdb. 18 of 28 gdb expectations change, and spec 10.7's "C, whose expression syntax a debugger uses" is rewritten.
   - **(c) Qualified `DW_AT_name`s under C99.** gdb's backtraces show `json::skip_spaces`, but `break skip_spaces` and `break print_line` stop working, against the issue.
   - **Recommendation: (a).** It meets every binding decision, keeps the debugger tests stable, and leaves (b) open as a later issue if gdb's display matters.
2. **Does Preload get a namespace in the debug information?** The issue says "a module's declarations are in a namespace", and Preload is a module. But its names are reserved everywhere, so they never need telling apart.
   - **(a) No namespace.** cdb keeps `struct Context *`, `heap_allocator_proc` and so on, and nine `.cdb.expect` files stay as they are (Fact 7).
   - **(b) `Preload::`.** cdb shows `struct Preload::Context * context` in every frame of every program, and those nine files change.
   - **Recommendation: (a).** Preload's names are the language's own, written without a qualifier everywhere.
3. **Which of Basic's names become private?** The issue says "internal helpers", and today the README lists about every name (Fact 12).
   - **(a) Only the helpers of Basic's own procedures** that no test, spec example or site page uses (Fact 12's list of 18). No program in the repository changes.
   - **(b) (a), plus the per-system C layer** (`libc.rig`'s `#if` block: the kernel32 wide calls, `C_Find_Data`, `c_stat`, `c_popen` and the rest). Four tests that call `c_get_file_attributes_w` or `c_fileno` would then declare their own foreign procedures.
   - **(c) (b), plus the whole C layer.** The `c_` prefix's reason, letting programs declare C's names, is gone with scopes. But programs that call `c_malloc` or `c_putchar` (two tests) break, against the anti-goal of not making today's programs harder.
   - **Recommendation: (a)** now. Revisit the C layer, perhaps dropping its `c_` prefix, in its own issue.
4. **May a `#scope_*` directive be inside a top-level `#if`'s branch?** The issue doesn't say.
   - **(a) Refuse it for now:** `#scope_file can't be in an #if's branch, for now`.
   - **(b) Allow it, with effect from there to the file's end**, as if written in place of the `#if` (spec 4.9's rule for a taken branch). That needs the visibility decided with the branches, in the loader rather than the parser.
   - **(c) Allow it, with effect to the branch's end.** That is simple, but unlike anything else in Rig.
   - **Recommendation: (a).** It can be relaxed later without breaking anything.
5. **What debug name does a type get when another type of its namespace already has its name?** Two files of one scope, the program's or a module's, may each declare a `#scope_file` `Node`, and cdb then shows the wrong layout behind a pointer (Fact 11).
   - **(a) The later one in load order is `Node$2`**, like an operator's repeated symbol (spec 7.13). cdb shows `struct Node$2`, and so does gdb. No name a program writes has a `$`, so it never reads as one of the program's.
   - **(b) A nested namespace named after the file's name without `.rig`**, `json::lexer::Node`. This is systematic, but two files named alike in different directories still collide, and the names grow for every file-scoped type.
   - **(c) Nothing.** cdb may show a wrong layout for such types.
   - **Recommendation: (a).** It costs nothing until two such types meet, and it is already Rig's way of telling repeated symbols apart.

## Settled by the maintainer

1. **gdb names:** (a) keep the C99 unit. gdb shows and takes plain names (`break skip_spaces`, `break print_line`), while cdb and the interpreter's frames use `json::skip_spaces`. Switching the debug information to C++ is #260 (milestone 7).
2. **Preload:** (a) no namespace in the debug information.
3. **Basic's private names:** (a) only the 18 internal helpers of Fact 12. The C layer stays public.
4. **`#scope_*` in a top-level `#if` branch:** (a) refused for now, `#scope_file can't be in an #if's branch, for now`.
5. **Same-named debug types in one namespace** *(settled without asking, as the recommendation)*: (a) the later one in load order is `Node$2`.

Also: `#compiler` keeps today's rule (Rig's own modules), and `#c_call` procedures are mangled like any other (Limitations 3 and 4); the design's wording is superseded by these.
