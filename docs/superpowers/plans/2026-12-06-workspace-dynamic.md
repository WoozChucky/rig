# A workspace's libraries linked dynamically, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a build program can ask for a workspace's libraries to link dynamically, as `rig build --dynamic NAME` asks for a program's:

```rig
o := get_build_options(w);
o.dynamic = string.["raylib"];
set_build_options(w, o);
```

- **The option:** `Build_Options` gets a fourth field, `dynamic: []string`. It takes the names `--dynamic` takes: `NAME`, `MODULE.NAME` or `all`. It is empty by default, which leaves the default rule.
- **When the names are judged:** each workspace's names are judged by `choose_linking`, exactly as `--dynamic`'s are. That happens once the workspace's program has checked and before its top-level `#run`s run, the same place `--dynamic` is judged for a program.
- **Mistakes:** each is said in `--dynamic`'s words, with the workspace named in front.
- **Copies:** the chosen dynamic libraries are copied beside the workspace's executable by the code that already copies a program's. That includes a directory rig makes for it (#286).

**Architecture:**
- **Compiler module (`src/compiler_module.cpp`).**
  - `set_build_options` reads the `[]string` at offset 24 of `Build_Options`. It refuses an empty name, and a view or string with a negative count. It copies the names into the build state's arena, into the new `Build_Workspace.dynamic`.
  - `get_build_options` gives back a copy of them, as it does `output_name`.
- **Driver (`src/driver.cpp`).**
  - `choose_linking` takes a small struct, `Dynamic_Words`: the words, plus whether they are a workspace's and that workspace's name. That decides only how a mistake is worded.
  - `workspace_steps` passes `w->dynamic` where it passes `{}` today.
- **Unchanged:**
  - `copy_libraries` and `make_executable_directory`. They already serve a workspace's executable.
  - Linking itself, and `#run`'s own library loading. A `#run` always uses a library's dynamic file.
- **`rig build build.rig --dynamic NAME` stays refused** (exit 2). Its message drops "for now" and says, as `-o`'s does, that the build options do this (Decision 4).

**Tech Stack:** C++ (unity build), Rig (`modules/Compiler/module.rig`), the unit tests (`tests/unit/test_compiler_module.cpp`, `tests/unit/test_driver.cpp`), the run-test runner (`tests/runner.cpp`, `tests/libraries/`, `tests/build/`), Markdown spec.

**Spec:** GitHub issue #270 (`gh issue view 270 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These sections change:
- 7.9: the `Build_Options` block `:4006-4010`, its bullet `:4019`, the copies paragraph `:4024`, step 2 `:4037`, and the failures list `:4055-4061`;
- 7.6: **Static or dynamic** `:3793`;
- 10.1: the build-program paragraph `:5760`;
- 9.3's table, near `:5485` and `:5497-5510`.

10.6 is unchanged: its copy rule is "next to the executable", for any executable.

## Global Constraints

- **Base:** `main` at `fdf5a01a`. Every line number below was checked there.
  - Branch `issue/270-workspace-dynamic`, worktree `C:\dev\rig-wt\270` (WSL: `~/rig-wt/270`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-06-workspace-dynamic.md`.
- **Names:**
  - The field is `dynamic: []string`, the issue's name. It is the last field of `Build_Options`, so the other three keep their offsets: output_name 0, optimize 16, bounds_checks 17, dynamic 24. Probed: a struct of these four is 40 bytes.
  - C++: `Build_Workspace.dynamic`, `OPTIONS_DYNAMIC_OFFSET`, `Dynamic_Words` (see Interfaces).
- **Messages,** exact. `--dynamic`'s own messages are unchanged byte for byte.
  - **A workspace's mistakes,** printed as `rig: error: ...` on stderr, `WORD` and `NAME` shown by `load_shown_name`:
    - `rig: error: workspace 'game': dynamic 'rayblib' names no library of the program`
    - `rig: error: workspace 'game': dynamic 'shared' names libraries of two modules, a and b; write 'a.shared' or 'b.shared'`
    - When the program is one of the scopes: `... names libraries of two scopes, the program and a; write 'program.shared' or 'a.shared'`
    - `rig: error: workspace 'game': dynamic 'greet': greet has no dynamic library (looked for lib/greet.dll)`. On Linux the parenthesis is `(lib/libgreet.so isn't an ELF shared library)` when the `.so` isn't ELF.
  - **From `set_build_options`,** as `#run failed: runtime error: ...`:
    - `a dynamic name can't be empty`
    - `'set_build_options' was given a view with a negative count`
    - `'set_build_options' was given a string with a negative count` (an element's; the existing message).
  - **`rig build build.rig --dynamic X`:** `rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries`. Status 2, as now.
  - A workspace's copy clash and its `cannot copy` get the same prefix, so a build program's workspaces can be told apart (changed after review, see **After review** below): `rig: error: workspace 'game': two libraries would be copied beside the program as 'shared.dll': A and B`, `rig: error: workspace 'game': cannot copy 'A' to 'B': MESSAGE`. rig build's own program keeps the unprefixed text. The SONAME and non-ASCII DLL diagnostics stay as they are: they are at the library's string in the workspace's program, like every other diagnostic of it.
  - Nothing else's text changes.
- **Unchanged:**
  - The usage text.
  - Every existing `.err`/`.out`, but `build_program_options_test`'s `--dynamic` expectation (`tests/runner.cpp:2482`).
  - README: one line per feature, and it has none for build options.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included.
  - Freestanding test C uses no `= {0}` and no `memset`.
  - The runner rewrites `\` to `/` in compared output after placeholders.
- **Release notes,** in the PR body:
  - Under `## Added`: A build program can link a workspace's libraries dynamically. `Build_Options` has `dynamic: []string`, the names `rig build --dynamic` takes (`NAME`, `MODULE.NAME`, `all`): `o.dynamic = string.["raylib"];`. Each library chosen dynamic is copied beside the workspace's executable, as a program's is. A name that is a mistake fails that workspace, before its top-level `#run`s run, with `--dynamic`'s message and the workspace named: `rig: error: workspace 'game': dynamic 'rayblib' names no library of the program`. `set_build_options` refuses an empty name.
  - Under `## Changed`: `rig build build.rig --dynamic NAME` is still refused, now with `rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries`. Before, it ended `, for now`.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-270` on Windows, `~/rig-scratch/cache-270` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\270`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\270\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-270"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/270`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/270 issue/270-workspace-dynamic`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/270 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-270
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: the worktree's `scripts/get_raylib.*`, and on Windows `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\270\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #270` and the release notes above.
  - Label `compiler` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks the task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `fdf5a01a`, 2026-12-06)

Probes used `C:\dev\rig\bin\rig.exe` (built from main) and `~/rig/bin/rig`, in scratch directories. The Linux binary is dated Dec 3 and predates #286, so its probes write into directories made first. Libraries for the probes were built with the pinned clang and the bundled linker.

1. **`--dynamic` today** (`src/driver.cpp`):
   - **Parsing:** `command_build` (`:1238-1319`) collects each `--dynamic WORD` into an arena view (`:1247-1264`). A missing or empty word is a usage error (exit 2). Nothing else is checked before the program is read.
   - **Refused for a build program:** `build_steps` (`:1113-1174`) refuses `--dynamic` after the check, last of `-o`, `--no-bounds-checks` and `--link` (`:1122-1137`), with `rig: error: --dynamic can't be used with a build program, for now`, exit 2.
   - **Where it's judged:** for an ordinary program, `compilation_choose_linking(c, dynamic, &libraries)` (`:1157`). That is after the check and the executable-is-a-directory refusal, and before `compilation_run`.
   - **`choose_linking`** (`:578-735`, comment `:524-577`) finds every declared library and judges the words in order (`:631-685`):
     - `all` makes every library with a dynamic file dynamic.
     - A word naming no scope's library, and no library in a branch not taken (`branch_declares_library`, `:420-450`), is `--dynamic W names no library of the program`.
     - A word naming two or more scopes' libraries is `... names libraries of two modules|scopes, ...; write --dynamic S.W or ...`, built at `:651-668`.
     - A word naming a library with no dynamic file is `--dynamic W: NAME has no dynamic library (looked for F)`, or `(F isn't an ELF shared library)`, at `:673-682`.
     - Only the first mistake is said, in `*error`, without `rig: error: `. The words are judged only when every library was found (`ok = found_all`, `:631`).
     - Then it builds the link list. A library's `copy_as` comes from `copied_name`. The SONAME check (`:706-711`) and the non-ASCII DLL check (`:712-718`) are diagnostics at the library's string. A copy clash is `*error` (`:719-727`).
     - `dynamic_word_names` (`:406-417`) is NAME / MODULE.NAME matching, `program` naming the program's scope.
   - **`compilation_choose_linking`** (`:738-760`) prints diagnostics if any were added. Otherwise it does `fflush(stdout)` and prints `rig: error: ` + `*error`.
   - **Copies:** `emit_and_link` (`:847-926`) makes the executable's directory (`make_executable_directory`, `:841-845`, #286) right after lowering. After linking it copies each `copy_as` library beside the executable (`copy_libraries`, `:785-814`). It is shared by programs and workspaces.
2. **Workspaces** (`workspace_steps`, `:943-1009`):
   - **Order:** the executable path and its directory refusal come first, then load, the build-program error, check, `compilation_choose_linking(c, {}, &libraries)` (`:996-999`, commented "a build program can't ask for dynamic ones yet"), `#run`s, and `emit_and_link`.
   - **Context:** a workspace's own messages carry no workspace name today. The build program's errors about a workspace (`workspace 'game' has no files`, `... is a build program; ...`) name it with `load_shown_name`.
   - **Driver comments that say "can't yet":** the header (`:64-71`), `build_steps`' (`:1090-1112`), and the comment at `:996-997`.
3. **The Compiler module:**
   - `modules/Compiler/module.rig:43-50` declares `Build_Options { output_name: string; optimize: bool; bounds_checks: bool; }`.
   - `src/compiler_module.cpp` reads it at fixed offsets (`:17-21`: 0, 16, 17).
     - `build_string_at` (`:41-48`) reads a 16-byte string, uncopied, false on a negative count. `build_write_string` (`:50-54`) writes one.
     - `get_build_options` (`:96-108`) writes back a copy of `output_name` made in `s->arena`.
     - `set_build_options` (`:110-140`) checks, in order: the workspace, the output's negative count, a zero byte, `.rig`, names-a-directory. Only then does it assign all three fields, so a refused call changes nothing.
   - `Build_Workspace` (`src/compiler_module.h:53-61`) has no list but `files`, an `Array` freed by `build_state_free` (`compiler_module.cpp:23-27`).
   - The header comment (`compiler_module.h:20-45`) describes the layouts and lists every failure.
   - **No precedent** for reading a `[]T` from interpreter memory in C++. A view is laid out as a string is (count at 0, data at 8; spec 10.3, `VIEW_COUNT_OFFSET`/`VIEW_DATA_OFFSET`), and a `[]string`'s elements are 16-byte strings one after another. Precedent for the layout: Preload's `names: []string` (`modules/Preload/module.rig:203`). Precedent for an arena-held view that is never grown or freed: `command_build`'s `dynamic` (`driver.cpp:1247-1256`).
   - `arena_alloc(a, size, align)` (`src/base.cpp:58`) aligns as asked.
4. **Probe, Windows:** `lib/adder` has both files. Program `program.rig` calls `add`. `build.rig` makes workspace `program`, `output_name = "out/main"`.
   - `rig build build.rig --quiet`: exit 0. `out/` holds `main.exe` and `main.pdb`, no `adder.dll`: statically linked. It prints `7`.
   - `rig build build.rig --dynamic adder --quiet`: `rig: error: --dynamic can't be used with a build program, for now`, exit 2.
   - `rig build program.rig -o out2/main --dynamic adder --quiet`: exit 0, and `out2/` holds `adder.dll`.
   - `rig build program.rig -o out2/main --dynamic rayblib`: `rig: error: --dynamic rayblib names no library of the program`, exit 1.
   - `#if false { glfw :: #system_library "glfw"; }` with `--dynamic glfw`: builds, exit 0. `--dynamic glfx`: the names-no-library error.
   - A struct `{output_name: string; optimize: bool; bounds_checks: bool; dynamic: []string}` is 40 bytes. A `#run` assigning it `string.["greet", "all"]` sees count 2, and a zeroed one has count 0.
5. **Probe, Linux:** the same `adder`, with SONAME `libadder.so.1`.
   - The workspace links it statically: `out/` holds only `main`, which prints `7`.
   - `--dynamic adder` with the build program is the same refusal, exit 2.
   - `rig build program.rig -o out2/main --dynamic adder` copies `libadder.so.1` beside `main`.
   - `--dynamic program.rayblib`: `rig: error: --dynamic program.rayblib names no library of the program`, exit 1.
6. **Tests that cover this today:**
   - **Unit:** `tests/unit/test_driver.cpp`. The `choose` helper (`:150-178`) calls `choose_linking` with an `Array<String>`; `choose_linking_mistakes` (`:284-343`) pins every `--dynamic` message.
   - **`test_compiler_module.cpp`:**
     - `compiler_procedures_make_workspaces` (`:64-122`);
     - `build_options_start_as_rig_build_has_them` (`:124-151`), whose constant D is 1;
     - `build_options_keep_their_own_copy_of_the_name` (`:153-189`);
     - `compiler_procedures_fail_like_runtime_errors` (`:199-396`), where `set_build_options`' failures are at `:220-226` and `:284-345`.
   - **Runner:**
     - `build_program_options_test` (`tests/runner.cpp:2449-2530`, reports `:12172-12193`) pins the `--dynamic` refusal text at `:2482`.
     - `tests/libraries` cases. A build-program case has `build.rig` and is built with no `-o`; its `output_name` must be `out/INDEX/main` (`case_build_test`, `:5996-6120`). Each `builds` line lists the libraries copied beside it, and the runner fails on any other `.dll`/`.so` there (`:6082-6097`).
     - `workspace_library` covers the default rule for a workspace.
     - `module_library` covers `--dynamic NAME`, `all` and `MODULE.NAME`, and `ambiguous_dynamic` the two-modules mistake.
     - A build-program case gets no interpreted run.
     - `tests/build/NAME` cases (header `:164-184`) run `rig build --quiet` with no file and compare exit, stdout, stderr, `expected.programs` and `expected.absent`.
   - **Library sources:** `tests/libraries` lines are `PATH KIND SOURCE.c [soname=NAME]`, and C exports through `RIG_TEST_EXPORT` (`tests/libraries/workspace_library/lib/adder.c`).
7. **Docs that mention this:**
   - Spec, as listed under **Spec** above.
   - `modules/Compiler/module.rig:43-50`, `:59-63`; `modules/Compiler/README.md` ("Its declarations").
   - `CONTRIBUTING.md:61` ("`--link` and `--dynamic`, which no workspace can be given yet").
   - `site/features.md:41`, which lists the build options: "its output's name, optimised ... or not, bounds checks on or off".
   - `modules/raylib/README.md:29` (`--dynamic raylib`).
   - README has no build-options line. `examples/` has no build program.

## Decisions

1. **`dynamic: []string`, last in `Build_Options`.**
   - The issue's name, and `--dynamic`'s. It reads as the flag does: `o.dynamic = string.["raylib"];`.
   - `[]string` takes a literal, a fixed array or a view the program builds. Being last keeps the three existing offsets.
   - Default: the empty view, which `create_workspace`'s options and a zeroed `Build_Options` both have. It leaves the default rule.
2. **Judged where `--dynamic` is, by the same code.**
   - A name is a library's only once the workspace's program has loaded and checked, so `set_build_options` can't judge it.
   - `workspace_steps` passes the names to `compilation_choose_linking` at `:999`, the place `build_steps` does for a program: after the check, before the `#run`s. So a mistake fails that workspace before its `#run`s print anything, and the workspaces after it are still built.
   - The rules carry over unchanged:
     - the same word twice, or `all` beside names, is no mistake;
     - a word naming a library only in a branch not taken is taken and changes nothing;
     - a system library named changes nothing;
     - only the first mistake is said;
     - the words aren't judged when a library isn't found.
3. **The workspace's words in `--dynamic`'s messages.**
   - The text after the word is `--dynamic`'s, byte for byte.
   - The word is shown as the build option holds it, `dynamic 'W'`, not `--dynamic W`, because no `--dynamic` was given.
   - The message starts `workspace 'NAME': `. The name is needed because the mistake is in the build program, and the workspace's own program is where the libraries are.
   - The suggested names drop `--dynamic`: `write 'a.shared' or 'b.shared'`.
   - Both the name and the word go through `load_shown_name`, so a zero byte shows as `\0`.
   - **The alternative:** keep the text literal (`rig: error: --dynamic rayblib names ...`). That is Question 1.
4. **`rig build build.rig --dynamic NAME` stays refused.**
   - `-o` and `--no-bounds-checks` are refused for a build program because its build options do their work. `--dynamic` now joins them, so its message drops "for now" and takes their shape: `...; its build options choose the dynamic libraries`.
   - **Why not apply it to every workspace:**
     - A name would have to be judged against each workspace's program. One workspace's library would be a mistake for the next one.
     - The build program can't see the command line (a `#run` sees no command-line arguments, spec `:3497`), so there is no clean override story.
   - `--link` keeps "for now": a workspace still can't be given a file to link.
   - **The alternative** is Question 2.
5. **`set_build_options` checks only what needs no program.**
   - **An empty name** is refused (`a dynamic name can't be empty`), as `--dynamic ""` is a usage error.
   - **Negative counts:** a view with a negative count is refused, as is a string in it with one (the existing string message).
   - **Order:** after the output name's checks, element by element, and before anything is assigned, so a refused call changes nothing.
   - **A zero byte** is not refused. Unlike an output name it reaches no system call. It simply names no library, and the message shows it as `\0`.
6. **Copies.**
   - Each name, and the view, is copied into the build state's arena when set. `get_build_options` gives a fresh copy: an array of 16-byte strings in that arena, each string's bytes copied too. So writing into what it gave changes nothing kept, as with `output_name` (spec 7.9 `:4024`).
   - `Build_Workspace.dynamic` is a view into the arena, never grown or freed, and `build_state_free` needn't change.
7. **The library copies beside the workspace's executable need no new code.**
   - `emit_and_link` already makes the executable's directory and copies every `copy_as` library into it.
   - The skip when a copy's target is the library itself, the clash check and the SONAME/ASCII diagnostics all hold for a workspace already. `workspace_library`'s dynamic-only `greet` exercises them.
   - The new library case builds into `out/0`, which rig makes (#286), so the copy into a made directory is tested on both hosts.

## Review Focus

1. **`set_build_options` called twice:**
   - the second call's names replace the first's, not add to them;
   - a `get_build_options` → `set_build_options` round trip keeps them;
   - a refused call keeps the earlier ones.
   Pinned in Step 1 (`set_build_options_replaces_the_dynamic_names`).
2. **What the program does with memory after setting:** it changes the strings, the view's elements, or the copy `get_build_options` gave. The workspace keeps what was set. Pinned in Step 1 (`build_options_keep_their_own_copy_of_the_name`, extended).
3. **One workspace's mistake among several:** it fails before its `#run`s run, the next workspace still builds, and rig exits 1. Another workspace's names in a branch not taken pass. Pinned in Step 2 (`tests/build/workspace_dynamic_names`).
4. **Names of a module's library, with a SONAME, copied into a directory rig makes:**
   - On Linux the copy is the SONAME, `libdoubler.so.2`.
   - A library the names leave out stays static, with no `.dll`/`.so` beside the program.
   - A word given twice is fine.
   Pinned in Step 2 (`tests/libraries/workspace_dynamic`).
5. **Odd names and workspace names:** a word or a workspace name holding a zero byte, a workspace named `""`, and the program-and-module "scopes" wording, in the workspace's form. Pinned in Step 1 (`choose_linking_workspace_words`).

---

### Task 1: `Build_Options.dynamic`

**Files:**
- Modify:
  - `modules/Compiler/module.rig:43-50` (the field and its comment) and `:59-63` (`set_build_options`' comment);
  - `modules/Compiler/README.md` ("Its declarations": the field's bullet and `set_build_options`');
  - `src/compiler_module.h`: `:20-45` (layout and failures) and `Build_Workspace` `:53-61`;
  - `src/compiler_module.cpp`: offsets `:17-21`, new helpers after `build_negative_count` `:56-59`, `get_build_options` `:96-108`, `set_build_options` `:110-140` and their comments;
  - `src/driver.cpp`:
    - header comment `:64-71`;
    - `Dynamic_Words` and helpers before `choose_linking`, whose comment `:524-577` and body `:631-685` change;
    - `compilation_choose_linking` `:738-760`;
    - `workspace_steps` `:994-999`;
    - `build_steps` `:1090-1112` and `:1136`;
    - `build`'s and `command_build`'s comments, wherever they say `--dynamic` "can't be given yet".
  - `CONTRIBUTING.md:61`; `site/features.md:41`; `modules/raylib/README.md` after `:29`.
- Create:
  - `tests/libraries/workspace_dynamic/`: `build.rig`, `program.rig`, `builds`, `libraries`, `expected.out`, `lib/adder.c`, `lib/stays.c`, `modules/doubler/module.rig`, `modules/doubler/lib/doubler.c`;
  - `tests/build/workspace_dynamic_names/`: `build.rig`, `typo.rig`, `fine.rig`, `fine.out`, `expected.build.out`, `expected.err`, `expected.exit`, `expected.programs`, `expected.absent`.
- Test:
  - `tests/unit/test_compiler_module.cpp`;
  - `tests/unit/test_driver.cpp`;
  - `tests/runner.cpp` `:2449-2482` (`build_program_options_test`'s comment and the `--dynamic` text).
- Spec: `docs/rig-spec.md` `:3793`, `:4006-4010`, `:4019`, `:4024`, `:4037`, `:4055-4061`, `:5760`, and the 9.3 table.

**Interfaces:**
- **Consumes:** `choose_linking`, `compilation_choose_linking`, `load_shown_name`, `build_string_at`, `build_write_string`, `build_negative_count`, `arena_alloc`, `string_copy`.
- **Produces, in Rig:** `Build_Options.dynamic: []string`, at offset 24.
- **Produces, in `compiler_module.h`:** `Array<String> dynamic;` in `Build_Workspace`, after `bounds_checks`. It holds `Build_Options.dynamic`'s names, in order, copied into the state's arena: a view never grown or freed. Empty at first.
- **Produces, in `compiler_module.cpp`:**
  - `static const u64 OPTIONS_DYNAMIC_OFFSET = 24;`
  - `static String build_strings_at(Build_State *s, u64 address, String procedure, Arena *a, Array<String> *out)`. It reads the `[]string` at `address` and returns the failure message, `{}` when none:
    - the view's negative count first;
    - then, element by element, a string's negative count (`build_negative_count`) and an empty one;
    - only when all pass, copies them into `s->arena` as `*out`.
  - `static void build_write_strings(Build_State *s, u64 address, Array<String> names)`. It writes at `address` a view of fresh copies in `s->arena`: elements 16 bytes each, aligned to 8, written with `build_write_string`. An empty list is count 0 and data null.
- **Produces, in `driver.cpp`:**
  ```cpp
  // The words choose_linking judges: rig build's --dynamic words, or a
  // workspace's Build_Options.dynamic names (spec 7.9), which only changes
  // how a mistake names them.
  struct Dynamic_Words {
      Array<String> words;
      bool of_workspace;  // a workspace's build option, not --dynamic
      String workspace;   // that workspace's name, as given (shown by load_shown_name)
  };
  bool choose_linking(Arena *a, Ast_File *tree, Diagnostics *d, const Library_Host *host, Dynamic_Words dynamic,
                      Array<Link_Library> *libraries, String *error);
  static bool compilation_choose_linking(Compilation *c, Dynamic_Words dynamic, Array<Link_Library> *libraries);
  ```
  `build_steps` passes `{dynamic, false, {}}`. `workspace_steps` passes `{w->dynamic, true, w->name}`.
- **Produces, in `test_driver.cpp`:** `static String choose_words(Arena *a, String dir, Ast_File *tree, Diagnostics *d, const Library_Host *host, Dynamic_Words dynamic)`, which frees `dynamic.words`. `choose` becomes a wrapper passing `{dynamic, false, {}}`.

- [ ] **Step 1: Write the failing unit tests**

`tests/unit/test_compiler_module.cpp`:
- **`compiler_procedures_make_workspaces`:** add `o.dynamic = string.["greet", "m.lib", "all"];` before `set_build_options`. Then check:
  - `game->dynamic.count == 3`;
  - `game->dynamic[0] == "greet"`, `[1] == "m.lib"`, `[2] == "all"`;
  - `tools->dynamic.count == 0`.
  - The added line moves the calls after it down one: `tools->made_at.line` becomes 12 and `unnamed->made_at.line` 13 (columns unchanged).
- **`build_options_start_as_rig_build_has_them`:** add `n += o.dynamic.count * 1000;`. D stays 1.
- **`build_options_keep_their_own_copy_of_the_name`:** extend the program after `o.output_name = name;`:
  ```rig
      names : [2]string;
      names[0] = name;
      names[1] = "all";
      o.dynamic = names;
  ```
  - After `bytes[0] = 120;`, add `names[1] = "none";`.
  - After `again.output_name.data.* = 120;`, add `again.dynamic[0].data.* = 120;` and `again.dynamic[1] = "x";`.
  - Check `state.workspaces[0].dynamic.count == 2`, with `[0] == "game"` and `[1] == "all"`.
- **New `TEST(set_build_options_replaces_the_dynamic_names)`:** a build program with
  ```rig
  names :: () -> int {
      w := create_workspace("game");
      o := get_build_options(w);
      o.dynamic = string.["greet", "all"];
      set_build_options(w, o);
      again := get_build_options(w);
      n := again.dynamic.count * 100 + again.dynamic[0].count * 10 + again.dynamic[1].count;
      set_build_options(w, again);
      o.dynamic = string.["raylib"];
      set_build_options(w, o);
      return n;
  }
  D :: #run names();
  main :: () {}
  ```
  Expect no messages, `D == 253`, and the workspace's `dynamic` exactly `{"raylib"}`.
  Then run a second program in a fresh state: it sets `{"greet"}`, then calls `set_build_options` with `{""}`, which fails. Expect that `#run`'s failure, with `dynamic` still `{"greet"}`.
- **`compiler_procedures_fail_like_runtime_errors`,** after the zero-byte output case. Each block is the program, with `w := create_workspace("game"); o := get_build_options(w);` on lines 3-4 as in its neighbours, and `set_build_options(w, o);` on the line given:
  - `o.dynamic = string.["greet", ""];`, set on line 6: `2:1: #run failed: runtime error: a dynamic name can't be empty\n    in #run (PATH:6:5)\n`.
  - `names := string.["greet"]; v : []string = names; v.count = -1; o.dynamic = v;`, one statement a line, set on line 9: `... runtime error: 'set_build_options' was given a view with a negative count\n    in #run (PATH:9:5)\n`.
  - `s := "greet"; s.count = -1; names : [1]string; names[0] = s; o.dynamic = names;`, one a line, set on line 10: `... runtime error: 'set_build_options' was given a string with a negative count\n    in #run (PATH:10:5)\n`.
  - `o.output_name = "game.rig"; o.dynamic = string.[""];`, set on line 7. The output's check comes first: `... the output 'game.rig' ends in .rig; is it the source file?\n    in #run (PATH:7:5)\n`.

`tests/unit/test_driver.cpp`:
- **`choose`** becomes the wrapper (Interfaces).
- **New `TEST(choose_linking_workspace_words)`.** Same files and program as `choose_linking_mistakes`, with `Library_Host windows`, and `ws(words, name)` building `{words, true, name}`:
  ```cpp
  CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"rayblib"}), "game")),
            "error: workspace 'game': dynamic 'rayblib' names no library of the program");
  CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"shared"}), "game")),
            "error: workspace 'game': dynamic 'shared' names libraries of two modules, a and b; write 'a.shared' or "
            "'b.shared'");
  CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"greet"}), "game")),
            "error: workspace 'game': dynamic 'greet': greet has no dynamic library (looked for D/lib/greet.dll)");
  // The same word twice is no mistake, as with --dynamic.
  CHECK_STR(choose_words(&a, dir, tree, &d, &windows, ws(words({"a.shared", "a.shared"}), "game")),
            "D/lib/greet.lib static\n"
            "D/modules/a/lib/shared.dll dynamic as shared.dll\n"
            "D/modules/b/lib/shared.lib static\n");
  ```
  Also:
  - a word and a workspace name each holding a zero byte, `String{(const u8 *)"ray\0blib", 8}` in a workspace named `String{(const u8 *)"g\0", 2}`: `workspace 'g\0': dynamic 'ray\0blib' names no library of the program`, the `\0` being the two characters. Check it on `choose_linking`'s own `*error`, called directly, not through `choose_words`: its `driver_test_shown` turns every `\` into `/`, which would show `g/0`;
  - a workspace named `""`: `error: workspace '': dynamic 'rayblib' ...`;
  - after the program-and-module rewrite, as in `choose_linking_mistakes`: `error: workspace 'game': dynamic 'shared' names libraries of two scopes, the program and a; write 'program.shared' or 'a.shared'`.
  - The `--dynamic` expectations in `choose_linking_mistakes` stay as they are.

- [ ] **Step 2: Write the failing run tests**

**`tests/libraries/workspace_dynamic/`**, a build program's case:
- `libraries`:
  ```
  lib/adder both lib/adder.c
  lib/stays both lib/stays.c
  modules/doubler/lib/doubler both modules/doubler/lib/doubler.c soname=libdoubler.so.2
  ```
- `builds`: `: adder doubler`. `expected.out`: `7 5 42`.
- **The C,** in `workspace_library/lib/adder.c`'s style, with `RIG_TEST_EXPORT` and no headers:
  - `add(a, b)` returns `a + b`;
  - `stays_put()` returns 5;
  - `double_it(x)` returns `2 * x`.
- `modules/doubler/module.rig`: `doubler :: #library "lib/doubler";` and `double_it :: (x: s32) -> s32 #foreign doubler;`.
- **`program.rig`:**
  - `#import "doubler";`
  - `adder :: #library "lib/adder";` and `stays :: #library "lib/stays";`, with their foreign procedures;
  - `printf :: (format: *u8, ..) -> s32 #foreign libc;`
  - `main` prints `"%d %d %d\n"` of `add(3, 4)`, `stays_put()` and `double_it(21)`.
- **`build.rig`,** with a comment in the case's style. It names `adder` by NAME, twice (no mistake), and the module's library by MODULE.NAME. `stays` is left by the default rule, static and not copied. rig makes `out/0`, where the two are copied: `adder.dll` and `doubler.dll` on Windows, and on Linux `libadder.so` and `libdoubler.so.2`, its SONAME.
  ```rig
  #import "Compiler";

  #run {
      w := create_workspace("program");
      o := get_build_options(w);
      o.output_name = "out/0/main";
      o.dynamic = string.["adder", "doubler.doubler", "adder"];
      set_build_options(w, o);
      add_build_file(w, "program.rig");
  }
  ```

**`tests/build/workspace_dynamic_names/`:**
- **`build.rig`:**
  - Workspace `typo`, from `typo.rig`, with `dynamic = string.["rayblib"]`.
  - Then workspace `fine`, from `fine.rig`, with `dynamic = string.["all", "glfw"]`.
  - A comment says what each shows: a mistake fails its workspace before its `#run`s, said with its name, and the next is built; `all` with no library, and a name only a branch not taken declares, are no mistakes.
- **`typo.rig`:** `printf` from libc, `#run printf("typo's #run ran\n");`, `main :: () {}`.
- **`fine.rig`:** `#if false { glfw :: #system_library "glfw"; }`, `printf`, `#run printf("fine's #run ran\n");`, and `main :: () { printf("fine\n"); }`.
- **Expectations:**
  - `expected.build.out`: `fine's #run ran\n`.
  - `expected.err`: `rig: error: workspace 'typo': dynamic 'rayblib' names no library of the program\n`.
  - `expected.exit`: `1`.
  - `expected.programs`: `fine`, with `fine.out` = `fine\n`.
  - `expected.absent`: `typo` and `.build/typo`.

**`tests/runner.cpp` `build_program_options_test`:**
- `:2482` becomes `"rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries\n"`.
- The comment `:2449-2462` says the build options decide what `-o`, `--no-bounds-checks` and `--dynamic` would, and a workspace can't be given an object to link yet.

- [ ] **Step 3: Run them to see them fail**
  - Windows, after `build.bat`:
    - `unit-tests.exe` doesn't compile until `Dynamic_Words`, `choose_words` and `Build_Workspace.dynamic` exist. Add the declarations with the old behaviour to watch the assertions fail.
    - `--self-test` is unchanged.
    - **`run-tests.exe` fails:**
      - `tests/libraries/workspace_dynamic`, on `rig check build.rig` (`Build_Options` has no member `dynamic`);
      - `tests/build/workspace_dynamic_names`, the same way;
      - `rig build refuses --dynamic with a build program`, with the `, for now` text.
    - **These still pass and must keep passing:** `rig build refuses --link and --dynamic ...` (`--link`'s text) and every other case.
  - Linux: the same.

- [ ] **Step 4: Implement**
  - **`module.rig`:**
    - Add `dynamic: []string;` after `bounds_checks`, commented in the file's style. It holds the libraries to link dynamically, by the names `rig build --dynamic` takes (`NAME`, `MODULE.NAME`, `all`), judged once the program has checked. It is empty by default: each library by the default rule. A dynamic one is copied beside the executable.
    - `set_build_options`' comment adds: "A dynamic name can't be empty."
  - **`compiler_module.cpp`:**
    - The offset, and the two helpers (Interfaces).
    - `get_build_options` adds `build_write_strings(s, args[0] + OPTIONS_DYNAMIC_OFFSET, w->dynamic);`.
    - `set_build_options` reads the names with `build_strings_at` after the output name's checks, returning its message if any, and assigns `w->dynamic` with the other fields.
    - Empty is checked with `count == 0`, after the negative check.
    - Both comments name the new field and failures.
  - **`compiler_module.h`:**
    - The layout paragraph: a Build_Options is ..., then `dynamic`, a view of strings at offset 24: its count, then the address of its strings, 16 bytes each. The names are copied when given, and given back as copies.
    - The failures list adds `a dynamic name can't be empty (set_build_options)` and `'set_build_options' was given a view with a negative count`.
    - The `Build_Workspace` field.
  - **`driver.cpp`:**
    - **`Dynamic_Words`** goes before `choose_linking`, with two static helpers:
      - one gives the word as a mistake names it: `--dynamic W`, or `dynamic 'W'` with `load_shown_name`;
      - one gives a choice in the two-scopes message: `--dynamic S.W`, or `'S.W'`.
    - **The three `*error` sites** at `:649`, `:663` and `:677` use them. A workspace's message gets the prefix `workspace 'NAME': `, with `load_shown_name`.
    - **`choose_linking`'s comment** lists the workspace forms beside `--dynamic`'s.
    - **`compilation_choose_linking`** takes `Dynamic_Words`.
    - **`workspace_steps` `:996-999`** becomes `compilation_choose_linking(c, {w->dynamic, true, w->name}, &libraries)`. The comment says its libraries are chosen as rig build's are, its build options' `dynamic` naming those to link dynamically, judged here as `--dynamic`'s words are, a mistake failing the workspace before its top-level `#run`s run.
    - **`build_steps` `:1136`:** the new `--dynamic` refusal text.
    - **The header (`:64-71`) and `build_steps`' comment (`:1090-1112`):**
      - the build options decide what `-o`, `--no-bounds-checks` and `--dynamic` would;
      - `--link` is refused as no workspace can take it yet;
      - a workspace's libraries are chosen by the default rule and its `dynamic` names.
  - **Under literal messages** (Question 1, if the maintainer picks it):
    - `Dynamic_Words` keeps only `words`, and `choose_linking`'s signature and messages don't change.
    - `workspace_steps` passes `w->dynamic` as the words.
    - Step 1's `choose_linking_workspace_words` is dropped, and the tests/build case's `expected.err` becomes `rig: error: --dynamic rayblib names no library of the program`.
    - Spec 7.9 then says the messages are `--dynamic`'s as they are.

- [ ] **Step 5: Spec and docs**
  - **7.9 `:4006-4010`:** add `    dynamic: []string;` after `bounds_checks: bool;`.
  - **7.9 bullet `:4019`.** Append:
    > `dynamic` names the program's libraries to link dynamically, by the names `rig build --dynamic` takes (section 10.1): `NAME`, `MODULE.NAME`, or `all`, as in `o.dynamic = string.["raylib"];`. It is empty by default, and each library is then linked by the default rule (section 7.6). The names are judged as `--dynamic`'s are, once the workspace's program has checked and before its top-level `#run`s run, the same name twice or `all` beside others included. A mistake fails that workspace with `--dynamic`'s message, the workspace named first and the name as the option holds it: `rig: error: workspace 'game': dynamic 'rayblib' names no library of the program`, `rig: error: workspace 'game': dynamic 'shared' names libraries of two modules, a and b; write 'a.shared' or 'b.shared'`, `rig: error: workspace 'game': dynamic 'greet': greet has no dynamic library (looked for lib/greet.dll)`. A dynamic library is copied beside the workspace's executable, as a program's is (section 10.1).
  - **7.9 `:4024`:** "... and the `output_name` and `dynamic` that `get_build_options` gives are copies of the workspace's, the names and the view alike: ...".
  - **7.9 step 2 `:4037`:** "It refuses `-o`, `--no-bounds-checks` and `--dynamic`, whose work the build options do, and `--link`, which a workspace can't be given yet (section 10.1): status 2, before any top-level `#run` runs."
  - **7.9 failures (`:4058-4061`):**
    - after the output's bullets: "`a dynamic name can't be empty`, from `set_build_options`, as `--dynamic` needs a name;"
    - the last bullet: "`'create_workspace' was given a string with a negative count`, naming the procedure, and `'set_build_options' was given a view with a negative count`, for `dynamic`."
  - **7.6 `:3793`:** after "`--dynamic all` for every one that has a dynamic file (section 10.1)", add ", and a workspace's build options do the same with `dynamic` (section 7.9)".
  - **10.1 `:5760`:**
    - The `--dynamic` clause becomes "and `--dynamic` likewise, `rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries`". The `--link` clause stays.
    - The last sentence becomes "A workspace's libraries (section 7.6) are linked by the default rule, statically when there is a static file, but for those its build options' `dynamic` names (section 7.9)."
  - **9.3's table:**
    - after `:5485`: `| \`rig: error: workspace 'game': dynamic 'rayblib' names no library of the program\` | 7.9, 10.1 |`;
    - after `:5497` (the zero-byte output row): `| \`#run failed: runtime error: a dynamic name can't be empty\` | 7.9 |`;
    - after `:5510`: `| \`rig: error: --dynamic can't be used with a build program; its build options choose the dynamic libraries\` | 10.1 |`.
  - **`modules/Compiler/README.md`:**
    - a `dynamic: []string` bullet under `Build_Options`, saying what module.rig says, with the example `o.dynamic = string.["raylib"];` and the names-no-library message;
    - `set_build_options`' bullet gets the empty-name rule.
  - **`CONTRIBUTING.md:61`:** "It refuses `-o`, `--no-bounds-checks` and `--dynamic` for a build program, whose build options do their work (`o.dynamic` names the libraries a workspace links dynamically), and `--link`, which no workspace can be given yet (status 2)."
  - **`site/features.md:41`:** the options list becomes "(its output's name, optimised with LLVM's O2 pipeline or not, bounds checks on or off, the libraries it links dynamically)".
  - **`modules/raylib/README.md`,** after `:29`: "- A build program's workspace does the same with its build options: `o.dynamic = string.["raylib"];` (spec 7.9)."

- [ ] **Step 6: Run everything on Windows, then commit, push, Linux**
  - Expected:
    - `--self-test`: OK.
    - `unit-tests`: all pass.
    - `run-tests`: `0 failed`, with `tests/libraries/workspace_dynamic` and `tests/build/workspace_dynamic_names` among the passes.
    - `git status` shows only the files above.
  - Then:
    ```bash
    git add modules/Compiler modules/raylib/README.md src/compiler_module.h src/compiler_module.cpp src/driver.cpp CONTRIBUTING.md site/features.md docs/rig-spec.md tests/unit/test_compiler_module.cpp tests/unit/test_driver.cpp tests/runner.cpp tests/libraries/workspace_dynamic tests/build/workspace_dynamic_names
    git commit -m "Let a build program link a workspace's libraries dynamically"
    git push
    ```
  - Then the Linux block: all pass, `0 failed`. Check by hand once that `.build/tests/libraries/workspace_dynamic/out/0/` holds `libadder.so` and `libdoubler.so.2`, and no `libstays.so`. The runner checks the same.

- [ ] **Step 7: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

## After review

The independent review of PR #295 found three things, all fixed on the branch:

1. **A workspace's copy clash named no workspace.** `choose_linking` now puts `workspace 'NAME': ` before any `*error` of a workspace's, the clash included (`choose_linking_workspace_words`). `emit_and_link` takes the same prefix for `cannot copy` (`tests/libraries/workspace_copy_fails`). The runner takes a prefixed `cannot copy` as a copy failure too, which leaves the program made.
2. **Workspaces sharing a directory overwrote each other's copies.** `build_workspaces` keeps the copies of every workspace that built (`Workspace_Copy`: target, file, workspace). After `choose_linking` and before the `#run`s, `workspace_copy_clash` refuses a library whose target is an earlier copy's path (`load_same_file`: the earlier copy is there, so it's known by its id) from a different file (`load_same_file` again: the same file is fine). The later workspace fails, the earlier stays built, rig exits 1: `rig: error: workspace 'main': two libraries would be copied as 'out/0/shared.dll': A, by workspace 'one', and B`, A and B the libraries' absolute files. It is checked before the `#run`s, as the in-program clash is, so the later workspace writes nothing. Tests: `tests/libraries/workspace_copy_clash` (refused; a workspace copying the same file is fine) and `tests/libraries/workspace_shared_copy` (one file reached by two paths, both built).
3. **Null data with a count crashed rig.** `build_string_at` and `build_strings_at` refuse a string or view whose data is null though its count is above zero: `'set_build_options' was given a string with a count but no data`, `... a view with a count but no data`. This covers every procedure given a string. Tests in `compiler_procedures_fail_like_runtime_errors`.

The second review found two test gaps and two small things, all fixed on the branch:

4. **Copy paths compared by text would have passed the tests.** `tests/libraries/workspace_copy_clash` writes workspace main's output as `./out/0/main`, so its copy's path, `./out/0/shared.dll`, is one's only by the file it names.
5. **A workspace that failed after choosing its libraries could have been kept.** `tests/libraries/workspace_failed_copies`: workspace one's second copy fails, so one fails, and a later workspace copying a different file to one's first copy's path builds, as only a workspace that built has its copies kept.
6. **A workspace linking an earlier workspace's copy where it is was refused.** `workspace_copy_clash` skips a library whose file is its copy's target, as `copy_libraries` does, and such a library isn't kept as the workspace's copy, so the same file copied there again later stays fine. Test: `tests/libraries/workspace_shared_copy`'s workspace `in_place`, between the two that copy.
7. Three ragged comments in `driver.cpp` rewrapped.

Workspaces' executables and copies replacing each other, and two workspaces with one `output_name`, are left to a follow-up issue: the check covers copies replacing copies only.

Release notes for these, under `## Fixed`: workspaces whose executables share a directory no longer silently replace each other's library copies; a string or view with null data and a count no longer crashes `set_build_options` and the other Compiler procedures. Under `## Changed`: a workspace's copy clash and failed copy name the workspace.

## Settled by the maintainer

1. **Error text names the workspace (option b):** `--dynamic`'s message bodies, with the workspace named in front and the option's name, as in `rig: error: workspace 'game': dynamic 'rayblib' names no library of the program`.
2. **`rig build build.rig --dynamic NAME` stays refused,** reworded like `-o`'s refusal: `...; its build options choose the dynamic libraries`.

## Questions for the maintainer

None.
