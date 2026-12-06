# Paths joined to a file's directory keep one separator on Windows, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Windows, a `#library`'s path, a `#load`'s path, a file `add_build_file` adds, and a workspace's object and executable (Fact 2) are joined to their file's directory in that directory's separator. So a module's `foo :: #library "lib/foo";` that isn't there is `there's no library 'C:\...\modules\foo\lib\foo' (looked for C:\...\modules\foo\lib\foo.lib and C:\...\modules\foo\lib\foo.dll)`, with `\` throughout, as is `rig build --dynamic foo`'s message. Linux is unchanged.

**Architecture:**
- **One helper.** Every such path is made by `load_path` (`src/base.cpp:351-372`). It joins `from`'s directory and `written` byte for byte, so `C:\...\modules\foo\` + `lib/foo` gives `...\foo\lib/foo` (Fact 1).
- **The fix.** On Windows, when `load_path` joins, it writes each separator of `written` (`/` or `\`) as the separator that ends `from`'s directory. A module's directory always ends in `\` (Fact 4), so its paths get `\` only. A file named `tests/x/main.rig` still loads `tests/x/world/map.rig` (Decision 1).
- **Nothing else changes.** No message's text is touched. They show `written_base` or a `#load`'s resolved path, and both come from `load_path` (Facts 2 and 3). An absolute `written`, and one joined to no directory (`main.rig`'s `lib/raylib`), stay as written.

**Tech Stack:** C++ (unity build), the unit tests (`tests/unit/test_base.cpp`, `test_checker.cpp`), the run-test runner (`tests/runner.cpp`), Markdown spec.

**Spec:** GitHub issue #285 (`gh issue view 285 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These paragraphs change: 9.1's `PATH` paragraph (`:5296`) and 7.6's **Static or dynamic** (`:3793`).

## Global Constraints

- **Base:** `main` at `a502b7b1`. Every line number below was checked there.
  - Branch `issue/285-path-separators`, worktree `C:\dev\rig-wt\285` (WSL: `~/rig-wt/285`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-06-path-separators.md`.
- **Linux is unchanged byte for byte:** `load_path` with `windows` false does exactly what it does today. Linux's `\` is a character of a name.
- **Unchanged on both hosts:**
  - Every expected-output file, and every `.err`/`.out` under `tests/`.
  - The spec's message table, `:5473-5476`. Those messages come from `main.rig`, so nothing is joined there.
  - The runner names its programs with `/` (`tests/errors/...`, `tests/run/...`), so their joined paths keep `/` (Decision 1).
- **Messages:** no new message, and no message's wording changes. Only the separators inside joined paths change, and only on Windows.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - README and `site/features.md` don't change: neither shows a joined path's separators.
  - Comments follow the files' style: what the code does and why, edge cases included.
- **Release notes:** a list in the PR body under `## Fixed`:
  - On Windows, a path written in a file is joined to that file's directory in the directory's own separator. This covers a `#library`'s path in the "there's no library" messages, `#run`'s messages and `--dynamic`'s, and in the non-ASCII DLL message (`X can't be linked dynamically: ...`) and the copy clash (`two libraries would be copied beside the program as 'N': A and B`); a `#load`'s file in diagnostics and runtime errors, and in `#caller_location`'s `file` (`Source_Code_Location.file`); and a file `add_build_file` adds, and a workspace's object and executable (`rig build sub\build.rig`'s workspace writes `sub\.build\NAME.obj`, was `sub\.build/NAME.obj`). A module's `#library "lib/foo";` that isn't there was `...\modules\foo\lib/foo`, and is now `...\modules\foo\lib\foo`. `src\main.rig`'s `#load "world/map.rig";` is `src\world\map.rig` (was `src\world/map.rig`), in messages and in `#caller_location`'s `file`. A file named with `/` keeps `/`: `src/main.rig`'s `#load "world\\map.rig";` is `src/world/map.rig`, and its `#load "world/map.rig";` stays `src/world/map.rig`.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-285`, or `~/rig-scratch/cache-285`.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\285`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\285\build.bat
    $env:RIG_CACHE = "$env:TEMP\rig-cache-285"
    .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/285`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/285 issue/285-path-separators`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/285 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-285
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: the worktree's `scripts/get_raylib.*`, and on Windows `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\285\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #285` plus the `## Fixed` list.
  - Label `bug` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks the task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `a502b7b1`, 2026-12-06)

The probes used `C:\dev\rig\bin\rig.exe` (built from `a502b7b1`) and `~/rig/bin/rig`, in scratch directories.

1. **`load_path`**, `src/base.cpp:351-372`, documented at `src/base.h:376-391`:
   - It keeps `written` as it is when `written` is absolute, or when `from` has no directory (`:361`).
   - Otherwise it copies `from`'s text up to and including its last separator, then `written`'s bytes (`:362-365`).
   - With a `\\?\` `from` it resolves the result through `path_absolute`, which gives `\` only (`:370`).
   - `is_separator(c, windows)` is at `:231`. On Windows both `/` and `\` separate.
   - With `from = "C:main.rig"`, the directory is `C:`, which ends in no separator (`:360`).
2. **Its callers:**
   - `#library`: `check_library`, `src/checker.cpp:3902-3904`. It makes `written_base` with `load_path(..., HOST_IS_WINDOWS)`.
   - `#load`: `src/load.cpp:1114`. That gives the file's name in diagnostics, runtime errors, `'PATH' isn't a .rig file` and `cannot read 'PATH'`.
   - `add_build_file`: `src/compiler_module.cpp:153`. That gives the added file's name; the message for a file that isn't there shows the path as given (`:150,155`).
   - A workspace's `.build`, object and executable: `src/driver.cpp:935-942`. The object's `written` is `.build/NAME.obj` (`:936`) and the executable's may be the build program's `output_name` (`:941`), both of which can hold a separator, so these change too: `rig build sub\build.rig`'s workspace object is `sub\.build\NAME.obj`, was `sub\.build/NAME.obj`, as messages such as `cannot write 'X'` name it. `workspace_unwritable_test` runs `sub/build.rig`, so keeps `sub/.build` (Fact 7).
   - The runner's `module_places_of`, `tests/runner.cpp:865-869`. Its result is made absolute, so it doesn't change.
   - The rest join a name with no separator, so don't change: the runner's linker and runtime paths (`tests/runner.cpp:1344-1356`, `:1411`, `:5657-5671`) and `tests/unit/test_bindings.cpp:3981`.
3. **What shows `written_base`:**
   - `choose_linking`'s five not-found messages (`src/driver.cpp:589-613`).
   - `--dynamic NAME: NAME has no dynamic library (looked for X)` (`:666-671`).
   - The SONAME and the non-ASCII DLL messages, which show `looked` as `shown_file` (`:694-706`).
   - The copy clash (`:710-714`).
   - `#run`'s `has no dynamic library here (looked for X)` and `isn't an ELF file` (`interp_no_run_file`, `src/interp.cpp:375-389`), and `can't be loaded` (`interp_load_library`, `:408-`, the message at `:433-435`).
   - All of these take `library_find`'s `looked`, which appends `.lib`/`.dll` to `written_base` (`src/library.cpp:68-80`). Files are opened through `path_absolute`, which gives `\` only on Windows.
   - `lower.cpp:5592` dedups libraries by `written_base`'s text. Both sides come from `load_path`, so they stay consistent.
4. **Module paths are absolute with `\` on Windows:**
   - `project_find` makes the project's directory with `path_absolute` (`src/load.cpp:437-451`). The module file is `path_join(..., "modules")`, then the module's name, then `module.rig` (`:546-551`, `:69`).
   - `path_join` uses the host's separator (`base.cpp:374-379`).
   - So a module's `from` always ends in `\`.
5. **The bug, probed on Windows** (`r1/modules/foo/module.rig` = `foo :: #library "lib/foo";\nbar :: () #foreign foo;\n`, `r1/main.rig` = `#import "foo";\nmain :: () { bar(); }\n`):
   - `rig build main.rig` printed:
     ```
     C:\...\r1\modules\foo\module.rig:1:17: error: there's no library 'C:\...\r1\modules\foo\lib/foo' (looked for C:\...\r1\modules\foo\lib/foo.lib and C:\...\r1\modules\foo\lib/foo.dll)
         foo :: #library "lib/foo";
                         ^
     ```
     It exited 1, with nothing on stdout. `--dynamic foo` printed the same.
   - A relative case: `rig build tests\libraries\missing_library\main.rig -o out/x` printed `... 'tests\libraries\missing_library\lib/nowhere' (looked for tests\libraries\missing_library\lib/nowhere.lib and ...lib/nowhere.dll)`.
   - With `tests/libraries/missing_library/main.rig`, all `/`.
   - `#load` mixes too:
     - `rig check tests\errors\load_missing.rig` gives `tests\errors\load_missing.rig:7:7: error: cannot read 'tests\errors\load/nope.rig': ...`;
     - `rig build sub\lib.rig`, which loads `world/map.rig`, gives `sub\world/map.rig:1:10: error: ...`.
   - Linux, the same module: `/home/.../r1/modules/foo/lib/foo' (looked for .../lib/libfoo.a and .../lib/libfoo.so)`, with `/` throughout.
6. **Why `tests/libraries` and `tests/projects` can't show the bug:**
   - `with_module_placeholders` (`tests/runner.cpp:877-920`) replaces `@MODULES@`, `@BIN_MODULES@`, `@PROJECT@` and `@CACHE@`. On Windows it then turns each `\` after them into `/`, up to `:`, `'`, `)`, a space or a line break.
   - So `@PROJECT@\modules\foo\lib/foo` and `@PROJECT@\modules\foo\lib\foo` read alike.
   - `driver_test_shown` (`tests/unit/test_driver.cpp:82-87`) does the same for the unit tests.
   - A test that sees the separators must compare raw stderr: `expect_result` (`runner.cpp:5428-5443`), or `COMMAND_CASES`' `err_start` prefix (`:3725-3730`, `command_test` `:4007-4040`, run from the repository's root).
7. **What would break with "`\` for every joined path":**
   - `tests/errors` and `tests/run` are built as `tests/errors/NAME.rig` on Windows too (`runner.cpp:11416`).
   - 17 of their `.err`/`.out` files pin `tests/errors/load/...` and the like. Examples: `load_missing.err`, `load_error_in_loaded_file.err`.
   - `workspace_unwritable_test` (`:3237-`) expects `sub/.build`.
   - Decision 1 keeps all of them.
8. **Existing unit tests:**
   - `load_path_joins_and_keeps_absolute`, `tests/unit/test_base.cpp:609-657`. Its Windows cases join only `a.rig`, which has no separator, so none of them changes. `src\sub/main.rig` + `a.rig` → `src\sub/a.rig` (`:617-619`): `from`'s own text is kept.
   - `foreign_names_a_library`, `tests/unit/test_checker.cpp:19954-19982`, pins `written_base` for `main.rig` and `src/main.rig`.
9. **Spec:**
   - 9.1, `:5296`: "followed by the path the `#load`'s string gives, its escapes decoded". It pins nothing about Windows separators, except under `\\?\`.
   - 7.6, `:3793`: "The paths are as messages name the declaring file's (section 9.1): relative for a file named relatively, absolute for a module's."
   - 2.13, `:302`, and 7.9, `:4049`, refer to 9.1 and need no change.

## Decisions

1. **The joined part takes the separator of `from`'s directory**, not always `\`.
   - The separator is the byte that ends the directory, `from.data[directory - 1]`. Each `/` and `\` in `written` becomes that byte.
   - `from`'s own text is kept, as today (Fact 8).
   - Why not always `\`: a file the user named with `/`, `rig build src/main.rig` from Git Bash or the runner's `tests/errors/x.rig`, then names its loaded files with `/` as its own name does. That keeps all of Fact 7.
   - The issue's case, a module, always has `\` (Fact 4).
   - It's symmetric: `src/main.rig`'s `#load "world\\map.rig"` becomes `src/world/map.rig`, no longer `src/world\map.rig`. That's the same mixing bug in the other direction, and no test writes it (grep of `tests/`, `modules/`).
2. **Only when joining.**
   - An absolute `written` stays as written, and so does a `from` without a directory (`main.rig`'s `lib/raylib`, the spec's table, `tests/libraries/missing_library`).
   - So does a `from` whose directory is a bare drive (`C:main.rig` → `C:lib/foo`): nothing to follow.
   - That's the user's own text, unmixed by Rig.
   - The `\\?\` branch is untouched: it already gives `\` only, after the conversion.
3. **Fixed in `load_path`, not in `check_library` or the messages.** `#load` and `add_build_file` have the same mix (Fact 5). Fixing the shared helper fixes every caller at once (Fact 2), and every message that shows its result (Fact 3), with no message code touched.
4. **Tests that see the bytes:**
   - Unit tests of `load_path` with `windows` true and false, run on both hosts.
   - The checker's `written_base` with the host's rule.
   - A runner test that compares the issue's repro's stderr exactly, on both hosts, with no placeholders.
   - Windows-only `COMMAND_CASES` for a relative `\` main file, `#library` and `#load` alike.
   - A both-host `COMMAND_CASE` pinning that a `/`-named file keeps `/`.

## Review Focus

1. **A mixed `from`, `C:\a/b\main.rig` or `src\sub/main.rig`:** only the last separator decides, and `from`'s own text is kept. Pinned in Step 1: `src\sub/main.rig` + `x\a.rig` → `src\sub/x/a.rig`, and `src/sub\main.rig` + `x/y\a.rig` → `src/sub\x\y\a.rig`.
2. **A UNC `from`, `\\server\share\main.rig`:** it ends in `\`, so its `lib/foo` is `\\server\share\lib\foo`. Pinned in Step 1.
3. **Files compared by text:**
   - `lower.cpp:5592` dedups libraries by `written_base`. `lib/foo` and `lib\foo` from one module now give one text, which is one file anyway.
   - Identity of loaded files is by absolute path (`load.cpp:28`, `path_absolute`) and doesn't change.
   - The reviewer checks that no other `string_eq` compares a `load_path` result with a path made another way: grep `load_path(` and follow each result.
4. **`rig check --stdin-for` and the VS Code extension:** the extension sends absolute `\` paths (`editors/vscode/extension.js:1168-1176`) and resolves diagnostic paths from cwd with `path.resolve`, comparing them with `samePath` (`editors/vscode/diagnostics.js:38-40`, `:57`). A loaded file named `C:\x\world\map.rig`, where it was `C:\x\world/map.rig`, is still found. `check_stdin_for_a_loaded_file_test` (`runner.cpp:5010-5044`) still passes as it is.
5. **Linux:** `\` in a written path stays a name's character. Pinned in Step 1: `src/main.rig` + `world\map.rig`, `false`, gives `src/world\map.rig`.

---

### Task 1: Join a written path in its file's directory's separator

**Files:**
- Modify: `src/base.cpp:351-372` (`load_path`), `src/base.h:376-391` (its comment), `src/checker.cpp:3877-3880` (`check_library`'s comment: "joined ... as a #load's is (load_path)", add "in its directory's separator on Windows").
- Test: `tests/unit/test_base.cpp` (new `TEST` after `:657`), `tests/unit/test_checker.cpp:19954-19982`, `tests/runner.cpp` (`COMMAND_CASES` after `:3819`, a new test right after `write_test_file` at `:7519-7524`, and its two `report` lines after `workspace_unwritable_test`'s at `:11541-11542`). The new test can't go earlier: it calls `run_rig_in` (`:5415`), `expect_result` (`:5428`) and `write_test_file` (`:7519`), which are static, defined in that order, and declared nowhere before.
- Spec: `docs/rig-spec.md:5296`, `:3793`.

**Interfaces:**
- Consumes: nothing.
- Produces: `String load_path(Arena *a, String from, String written, bool windows)`. The signature doesn't change; only its Windows join does.

- [ ] **Step 1: Write the failing unit tests**

In `tests/unit/test_base.cpp`, add `TEST(load_path_joins_in_its_directorys_separator)`, using the file's `loaded` helper (`:605`):
```cpp
// Windows: the joined part takes the separator that ends from's directory.
CHECK_STR(loaded(&a, "C:\\r\\modules\\foo\\module.rig", "lib/foo", true), "C:\\r\\modules\\foo\\lib\\foo");
CHECK_STR(loaded(&a, "src\\main.rig", "world/map.rig", true), "src\\world\\map.rig");
CHECK_STR(loaded(&a, "src/main.rig", "world\\map.rig", true), "src/world/map.rig");
CHECK_STR(loaded(&a, "src/main.rig", "world/map.rig", true), "src/world/map.rig");
CHECK_STR(loaded(&a, "src\\sub/main.rig", "x\\a.rig", true), "src\\sub/x/a.rig");
CHECK_STR(loaded(&a, "src/sub\\main.rig", "x/y\\a.rig", true), "src/sub\\x\\y\\a.rig");
CHECK_STR(loaded(&a, "\\\\server\\share\\main.rig", "lib/foo", true), "\\\\server\\share\\lib\\foo");
// Not joined: as written.
CHECK_STR(loaded(&a, "main.rig", "lib/foo", true), "lib/foo");
CHECK_STR(loaded(&a, "main.rig", "lib\\foo", true), "lib\\foo");
CHECK_STR(loaded(&a, "C:main.rig", "lib/foo", true), "C:lib/foo");
CHECK_STR(loaded(&a, "src\\main.rig", "C:/x/a.rig", true), "C:/x/a.rig");
CHECK_STR(loaded(&a, "src\\main.rig", "/x/a.rig", true), "/x/a.rig");
// Linux: unchanged, a backslash is a name's.
CHECK_STR(loaded(&a, "src/main.rig", "world\\map.rig", false), "src/world\\map.rig");
CHECK_STR(loaded(&a, "/r/modules/foo/module.rig", "lib/foo", false), "/r/modules/foo/lib/foo");
```
In `foreign_names_a_library` (`test_checker.cpp:19966-19968`: `files`, `bases`, the loop), add a third file and its base, so `check_library` goes through the rule:
- the file is `"src\\main.rig"`;
- its base is `HOST_IS_WINDOWS ? "src\\lib\\greet" : "lib/greet"`. On Linux, `src\main.rig` has no directory.

Make the bases array's element type allow the expression: `const char *bases[] = {..., HOST_IS_WINDOWS ? ... : ...}`, and loop to 3.

- [ ] **Step 2: Write the failing run tests**

`tests/runner.cpp`:
- **`static String library_separators_test(Arena *a, String rig, bool dynamic)`**, with a comment in the file's style. It's the issue's repro, compared byte for byte, since a placeholder would turn the `\`s into `/` (Fact 6).
  - In `.build/tests/library-separators`, removed first (`os_remove_tree`), write with `write_test_file`:
    - `modules/foo/module.rig` = `foo :: #library "lib/foo";\nbar :: () #foreign foo;\n`;
    - `main.rig` = `#import "foo";\nmain :: () { bar(); }\n`.
  - Run `run_rig_in(a, rig, dir, &r, &why, "build", "main.rig", dynamic ? "--dynamic" : nullptr, dynamic ? "foo" : nullptr)`.
  - Expect `expect_result(a, "rig build", &r, 1, {}, err)`.
  - `err` is built from `M`, which is `path_absolute(a, os_current_directory(a), dir, HOST_IS_WINDOWS)` joined (`path_join`) with `modules`, then `foo`. With `S` the host's separator:
    - Windows: `M\module.rig:1:17: error: there's no library 'M\lib\foo' (looked for M\lib\foo.lib and M\lib\foo.dll)\n`;
    - Linux: `M/module.rig:1:17: error: there's no library 'M/lib/foo' (looked for M/lib/libfoo.a and M/lib/libfoo.so)\n`;
    - both then `    foo :: #library "lib/foo";\n` and 20 spaces and `^\n`.
  - On Windows, also fail if `r.err`'s first line holds a `/`, naming it. That guards the expectation itself. Only the first line: the source line under it, `foo :: #library "lib/foo";`, has a `/` of its own.
- **Report it twice** beside the other build tests, after `workspace_unwritable_test`'s report (`:11541-11542`):
  - `"rig build: a module's missing #library named in the host's separators"` (`false`);
  - `"rig build --dynamic foo: a module's missing #library named in the host's separators"` (`true`).
- **`COMMAND_CASES`** after `"--dynamic of a name of no library"` (`:3816-3819`):
  - Both hosts: `{"a missing #library of a file named with '/': its path keeps '/'", {"build", "tests/libraries/missing_library/main.rig", "-o", ".build/tests/missing_library_slashes"}, 1, "tests/libraries/missing_library/main.rig:4:21: error: there's no library 'tests/libraries/missing_library/lib/nowhere' (looked for tests/libraries/missing_library/lib/"}`.
  - `#ifdef _WIN32`:
    - `{"a missing #library of a file named with '\\': its path has '\\' only", {"build", "tests\\libraries\\missing_library\\main.rig", "-o", ".build/tests/missing_library_backslashes"}, 1, "tests\\libraries\\missing_library\\main.rig:4:21: error: there's no library 'tests\\libraries\\missing_library\\lib\\nowhere' (looked for tests\\libraries\\missing_library\\lib\\nowhere.lib and tests\\libraries\\missing_library\\lib\\nowhere.dll)\n"}`;
    - `{"a missing #load of a file named with '\\': its path has '\\' only", {"check", "tests\\errors\\load_missing.rig"}, 1, "tests\\errors\\load_missing.rig:7:7: error: cannot read 'tests\\errors\\load\\nope.rig': "}`.

- [ ] **Step 3: Run them to see them fail**
  - Windows, after `build.bat`:
    - `.\bin\unit-tests.exe` fails `load_path_joins_in_its_directorys_separator`, first at `C:\r\modules\foo\lib/foo`, and `foreign_names_a_library` at `src\lib/greet`.
    - `.\bin\run-tests.exe` fails both `library_separators` reports (`...\foo\lib/foo`) and the two Windows `COMMAND_CASES`.
    - The `/` case passes.
  - Linux: only the `windows`-true unit assertions fail. Every run test passes, since Linux doesn't change.

- [ ] **Step 4: Implement in `load_path` (`src/base.cpp:362-365`)**
  - After copying `written` into `out`, convert its bytes, when `windows` and `directory > 0` and `is_separator(from.data[directory - 1], true)`.
  - Every byte of the copied `written` that is `/` or `\` becomes `from.data[directory - 1]`.
  - Leave the `\\?\` branch as it is.
  - Comments:
    - The comment at `base.h:376-391` says the joined part takes the separator that ends `from`'s directory on Windows, so a module's paths, absolute with `\`, get `\` only, and a file named `src/main.rig` keeps `/`.
    - `check_library`'s comment (`checker.cpp:3877-3880`) gets the same, in a clause.

- [ ] **Step 5: Spec**
  - **9.1, `:5296`.** After "followed by the path the `#load`'s string gives, its escapes decoded", add: ", on Windows with each of its separators written as the one that ends that directory".
    Replace the example with: "`src/main.rig`'s `#load "world/map.rig";` names `src/world/map.rig`, on Windows `src\main.rig`'s names `src\world\map.rig`, and `main.rig`'s names `world/map.rig`". A module's files, named from its absolute path, so have `\` only on Windows: add that to the module sentence at the paragraph's end.
  - **7.6, `:3793`.** After "relative for a file named relatively, absolute for a module's", add: ", `PATH` joined as a `#load`'s path is there, so on Windows a module's `#library "lib/foo";` is `...\modules\foo\lib\foo`, `\` throughout".

- [ ] **Step 6: Run everything on Windows, then commit, push, Linux**
  - Expected:
    - `--self-test`: OK.
    - `unit-tests`: all pass.
    - `run-tests`: `0 failed`, the two new `library_separators_test` reports and the three new `COMMAND_CASES` (one on Linux) among the passes, with no `.err`/`.out` file changed (`git status` shows only the files above).
  - Then:
    ```bash
    git add src/base.cpp src/base.h src/checker.cpp tests/unit/test_base.cpp tests/unit/test_checker.cpp tests/runner.cpp docs/rig-spec.md
    git commit -m "Join a written path in its file's directory's separator"
    git push
    ```
  - Then run the Linux block: all pass, `0 failed`.

- [ ] **Step 7: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

## Settled by the maintainer

1. **A joined path takes its directory's separator** (option a): on Windows, a path written in source and joined to a directory uses the separator that ends the directory. `rig build src/main.rig` keeps `/` in its loaded files' paths; every module path, and `rig build src\main.rig`, gets `\` throughout.

## Questions for the maintainer

None.
