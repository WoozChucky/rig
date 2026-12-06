# rig build makes its output's directory, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig build a.rig -o nodir/prog`, with no `nodir/`, makes `nodir` (and any missing directory above it) and builds the program into it, on both hosts. A workspace's `output_name` gets the same. Two related cases are refused by rig before the expensive work starts, each with its own message:
- an output whose last part names a directory (`-o out/`). On Windows this wrote a file named `out/.exe`.
- an executable path that is already a directory. On Linux this failed at link time with ld.lld's message.

This plan is written for the recommended option, **create**, which the maintainer has chosen (see "Settled by the maintainer"). The "Under refuse" notes record how the other option would have differed; they are not built.

**Architecture:**
- **Two path helpers** in `src/base.cpp`, next to `path_last_name`:
  - `path_directory` gives the text before a path's last name, without the separators that end it.
  - `path_names_directory` is true when the last name is empty, `.` or `..`.
- **Three checks in the driver:**
  - **Syntactic check.** `command_build` checks `-o`'s text before anything is read, as it already refuses `-o x.rig`. `set_build_options` does the same for `output_name`.
  - **Existing directory.** The executable path is checked after the program has been checked and before its top-level `#run`s run. That is the point where `-o` is already refused for a build program, so a build program's default name never counts. A workspace runs this check before it is loaded.
  - **Make the directory.** `emit_and_link` makes the executable's directory with `os_make_directories`, right after lowering succeeds and before `.build` and the object are written. So a failed build makes nothing, and every later write (object, link, PDB, `--dynamic` copies) has its directory.
- **Nothing else changes:** the linker's command line, `copy_libraries`, `.build`, `rig bindings`, `rig vendor`.

**Tech Stack:** C++ (unity build), the unit tests (`tests/unit/test_base.cpp`, `test_compiler_module.cpp`), the run-test runner (`tests/runner.cpp`), Markdown spec.

**Spec:** GitHub issue #286 (`gh issue view 286 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These change:
- 10.1's `-o` bullet (`:5759`) and its exit-status paragraph (`:5948`);
- 7.9's executable bullet (`:4050`) and its failures list (`:4058`);
- 9.3's message table (near `:5494`).

## Global Constraints

- **Base:** `main` at `23ff68d5`. Every line number below was checked there.
  - Branch `issue/286-output-directory`, worktree `C:\dev\rig-wt\286` (WSL: `~/rig-wt/286`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-06-output-directory.md`.
- **Messages,** exact, in rig's existing wording:
  - `rig: error: the output 'out/' names a directory, not a file`. Comes from `-o`, before the program is read, status 1. The path is `-o`'s text as given.
  - `the output 'bin/' names a directory, not a file`. Comes from `set_build_options`, so it is shown as `#run failed: runtime error: ...`. The name goes through `load_shown_name`, as the `.rig` refusal's does.
  - `rig: error: the program would be written to 'hello', which is a directory`, status 1. The path is the executable's as rig would write it: `executable_path`'s, with `.exe` on Windows; for a workspace, joined to the build program's directory by `load_path`.
  - `rig: error: cannot create 'DIR': MESSAGE`, status 1. This is `.build`'s existing wording (`src/driver.cpp:832-836`). `DIR` is `path_directory(executable)` and `MESSAGE` the system's reason.
  - Nothing else's text changes.
- **Unchanged:**
  - Every `.err`/`.out` under `tests/`.
  - `rig bindings -o` (Decision 6).
  - The usage text (`src/main.cpp:7-19`, `WHOLE_USAGE`).
  - README: one line per feature.
  - `site/`: no page documents `-o`'s directory.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included.
- **Release notes:** a list in the PR body under `## Fixed`:
  - `rig build -o` into a directory that isn't there makes it, with any missing directory above it, once the program has compiled. Before, it failed at link time with the linker's own `cannot open output file` and `rig: error: linking failed`. A workspace's `output_name` (`"bin/game"`) gets the same, and its dynamic libraries are copied into the new directory as before. A directory that can't be made is `rig: error: cannot create 'DIR': MESSAGE`, with nothing written.
  - An output that names a directory (`-o out/`, `-o .`; `out\` and `C:` on Windows) is refused before the program is read: `rig: error: the output 'out/' names a directory, not a file`. Before, on Windows it wrote a program named `.exe` inside `out` when `out` was there (in the current directory for `-o C:`), and otherwise it failed at link time, as it did on Linux.
  - A program whose file would be an existing directory (on Linux, `rig build hello.rig` beside a `hello/` directory) is refused once it has checked: `rig: error: the program would be written to 'hello', which is a directory`. Before, the linker failed after compiling.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-286` on Windows, `~/rig-scratch/cache-286` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\286`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\286\build.bat
    $env:RIG_CACHE = "$env:TEMP\rig-cache-286"
    .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/286`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/286 issue/286-output-directory`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/286 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-286
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: the worktree's `scripts/get_raylib.*`, and on Windows `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\286\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #286` and the `## Fixed` list.
  - Label `bug` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks the task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `23ff68d5`, 2026-12-06)

Probes used `C:\dev\rig\bin\rig.exe` (built from main) and `~/rig/bin/rig`, in scratch directories. The Linux binary is dated Dec 3, so it may predate a few of main's commits; none of them touches this path.

1. **How `-o` is parsed and used:**
   - `command_build`, `src/driver.cpp:1144-1221`, takes `-o`'s word as given (`:1183-1189`).
   - The only check on it refuses a name ending in `.rig` (`:1206-1209`), before `--link` files are opened (`:1213-1219`) and before anything is loaded.
   - `build_steps` (`:1039-1084`) refuses `-o` for a build program after `compilation_check` (`:1048-1066`), status 2. Then it chooses libraries, runs the top-level `#run`s, and calls `build_executable` (`:880-889`).
   - `build_executable` computes the path with `executable_path(a, output, name, target)` (`:126-134`). On Windows that appends `.exe` when the last name has no `.`. So `-o out/` gives `out/.exe`, `-o .` stays `.`, and `-o C:` gives `C:.exe`.
2. **`emit_and_link`, `src/driver.cpp:819-873`, in order:**
   - lowers the program (`:825`);
   - makes `objects` with `os_make_directory`, one level only, and on failure says `rig: error: cannot create '.build': MESSAGE` (`:832-836`);
   - has LLVM write the object, and on failure says `cannot write` (`:837-849`);
   - links (`:854-867`), where a linker failure prints the linker's own output, then `rig: error: linking failed`;
   - runs `copy_libraries` (`:869`).
   Nothing makes the executable's directory.
3. **`copy_libraries`** (`:776-804`, its comment from `:776`) writes each dynamic library as `directory + copy_as`, `directory` being the executable's text before its last name (`path_last_name`). Linux's `.build/libs/K` copies already use `os_make_directories` (`src/link.cpp:162`). Windows' `.build/imports` uses `os_make_directory` under `.build` (`src/link_windows.cpp:94`). The PDB goes beside the executable (`pdb_path`, `src/link.cpp:70-81`, passed as `/PDB:` at `:98`).
4. **Workspaces** (`workspace_steps`, `src/driver.cpp:893-947`):
   - `objects` is `load_path(program, ".build")`. It is one level below the build program's directory, which exists.
   - The executable is `executable_path(load_path(program, output_name))`, or the first file's name, computed after load, check and `#run`s (`:931-944`).
   - `set_build_options` (`src/compiler_module.cpp:117-134`) refuses an `output_name` that ends in `.rig` or holds a zero byte. Nothing else.
5. **Probe: Windows, `rig build a.rig -o X --quiet`** (`a.rig` = `#import "Basic"; main :: () { print("hi\n"); }`):

   | `-o X` | Result |
   |---|---|
   | `nodir/prog`, `n1/n2/prog`, `with space/prog`, `file.txt/prog` (a file) | `lld-link: error: cannot open output file X.exe: no such file or directory` then `rig: error: linking failed`, exit 1, after compiling. `.build/a.obj` written. |
   | `C:/Windows/rigprobe286` | `... permission denied`, same shape |
   | `C:/Windows/nodir286/prog`, `Z:/nodrive/prog` | `... no such file or directory` |
   | `out/`, `out2\` (missing) | `cannot open output file out/.exe` |
   | `existdir/`, `existdir\` (exists) | exit 0, wrote `existdir/.exe` and `existdir/.pdb` (a bug) |
   | `existdir` | exit 0, wrote `existdir.exe` beside the directory (fine) |
6. **Probe: Linux**, same program:
   - `nodir/prog`, `n1/n2/prog`, `with space/prog`, `back\slash/prog`: `ld.lld: error: cannot open output file X: No such file or directory` then `rig: error: linking failed`.
   - `file.txt/prog`: `Not a directory`.
   - `existdir`, `existdir/`, `out/`: `Is a directory`, or `No such file or directory` when it isn't there.
   - `ro/prog` (`ro` is mode 555): `Permission denied`.
   - All exit 1, after compiling.
7. **Probe: a workspace,** `output_name = "out/bin/game"`, `rig build ws/build.rig`:
   - Windows: `lld-link: error: cannot open output file ws/out/bin/game.exe: no such file or directory` then `rig: error: linking failed`, exit 1.
   - The second workspace (`output_name = "tool"`) still built.
   - `ws/.build` was made.
8. **Probe: `rig bindings h.h -o nodir/h.rig --library h`** (and `file.txt/h.rig`, `sp ace/h.rig`): `rig: error: cannot write 'nodir/h.rig': The system cannot find the path specified`, exit 1. That is rig's own message, said before anything is written (`src/bindings.cpp:241-251`; spec 10.10 `:6675`).
9. **What rig already makes:**
   - `.build`, "made if needed" (spec `:5764`), one level.
   - `.build/libs/K`, with `os_make_directories`.
   - `PROJECT/modules`, by `rig vendor` (`src/package.cpp:2246`, `os_make_directories`).
   - The cache (`src/cache.cpp:247`).
   - It never makes a directory named by the user.
10. **The OS helpers** (`src/os.h:80,102,107`):
    - `os_make_directory` is true when a directory is already there, a link to one too (Linux `stat`; Windows `GetFileAttributesW`). On Windows `GetFileAttributesW` reads the link itself, not its target, so a directory link or junction whose target is gone counts as a directory too (probed: a dangling junction's attributes are `Directory, ReparsePoint`).
    - `os_make_directories` is `mkdir -p`: true when the directory exists, false with the failing directory's reason. On Windows it never asks to make a drive's or share's root (`os_windows.cpp:405-416`), and making a root itself fails, so callers skip one that's there.
    - `os_file_kind` doesn't follow links.
    - `is_separator` is static in `base.cpp:231`; `path_last_name` is at `base.cpp:394-400`, declared at `base.h:404-409`.
    - In the unity build, `compiler_module.cpp` comes before `driver.cpp` (`src/all.cpp`), so a helper both use goes in `base.cpp`.
11. **Tests that depend on today's behaviour:**
    - `case_build_test` (`tests/runner.cpp:5867-5990`) makes the program's directory itself before running rig (`:5902-5911`, `os_make_directories(out_dir)`), for `out/I/main` and for a builds line's own `-o`.
    - So `tests/libraries/output directory`'s `-o elsewhere/deeper/main : greet` and `workspace_library`'s `output_name = "out/0/main"` never see a missing directory. CONTRIBUTING.md `:107` and the runner's header (`:236-239`) say the runner makes it.
    - No test or `.err` pins `cannot open output file`. The only `linking failed` is a missing linker (`runner.cpp:3465`).
    - `unwritable_test` (`:3196-3225`) and `workspace_unwritable_test` (`:3237-3280`) pin `cannot create '.build'` and `cannot create 'sub/.build'`.
    - `run_rig_in` (`:5438`) takes at most 4 words; `expect_result` is at `:5451`, `write_test_file` at `:7542`, and `workspace_separators_test` ends before `compare_tar_entry_names` (`:7698`).
12. **Other tools,** probed here (Windows; gcc/clang on Linux too):
    - `go build -o gonodir/a/prog.exe` (go1.25) **made** `gonodir/a`.
    - `clang -o cnodir/prog.exe`: lld's `cannot open output file`. gcc on Linux: ld's.
    - `rustc -o rsnodir/a/prog.exe`: `couldn't create a temp dir ... cannot find the path`, refused.
    - `zig build-exe -femit-bin=zignodir/a/prog.exe` (0.17-dev): `unable to open output directory 'zignodir/a': FileNotFound`, refused.
    - `cargo --artifact-dir` (unstable) and cargo's `target/` are made. So are `zig build`'s `zig-out`.
    - Pattern: compiler drivers refuse, build tools make. Jai wasn't checked (no compiler here).
13. **Spec today:**
    - 10.1 `:5758` says "The executable is written to the current directory".
    - `:5759` covers `-o`: `.exe` and the `.rig` refusal; nothing about directories.
    - `:5764` says `.build` is "made if needed".
    - 7.9 `:4050` says the executable goes in the build program's directory, "named `output_name`, made into an executable's name as `-o`'s is".
    - Docs: CONTRIBUTING `:58` and `:107`, `modules/Compiler/module.rig:46`, `modules/Compiler/README.md:40`. README and `site/` say nothing about `-o`'s directory.

## Decisions

1. **Create, as `mkdir -p` does** (settled by the maintainer, item 1).
   - `rig build` is the project's build tool too, and rig already makes the directories it writes into (Fact 9). A build program has no way to make one: the Compiler module has no such procedure, and a `#run` would need C's `system`.
   - `go build -o` makes the directory (Fact 12).
2. **Made late, after lowering, before anything is written.**
   - A program with errors, or a refused one, makes no directory. This matches "a build that fails makes no `.build`", which the runner checks.
   - The output's directory is made before `.build`, so when it can't be made, nothing at all is written.
   - A link that fails afterwards leaves the directory, as it leaves `.build`.
3. **What counts as the directory:** `path_directory(executable)`.
   - A path with no directory (`hello`), or one whose directory is already a directory (`os_file_kind == FILE_KIND_DIRECTORY`), makes nothing. That covers `/`, `C:\` and `\\server\share`, which can't be made.
   - Anything else goes to `os_make_directories`, whose `os_make_directory` takes a link to a directory as one.
   - The message names `DIR` without its trailing separators: `'nodir'`, not `'nodir/'`.
4. **An output that names a directory is refused, not taken as "write into it".**
   - `go build -o dir/` writes the default name into `dir`. That is a feature with its own spec; the maintainer settled that `-o dir/` doesn't mean "into dir" (item 2).
   - Refused when the last name (`path_last_name`, the host's rule) is empty, `.` or `..`: `out/`, `out\` on Windows, `.`, `..`, `a/.`, `C:` on Windows.
   - Checked on the text, before anything is read, as the `.rig` refusal is. On Linux `out\` is a file's name and is kept.
5. **An executable path that is already a directory is refused,** whether it came from `-o` or the default name.
   - Checked after the program has checked, where a build program is told apart. A build program's default name is never written: `rig build` with a `build/` directory beside `build.rig` must still work.
   - For a workspace, checked before it is loaded.
   - Only `FILE_KIND_DIRECTORY`: a link to a directory stays the linker's error (Review Focus 3).
   - On Windows `-o existdir` gives `existdir.exe` and is no clash.
6. **Not changed:**
   - `rig bindings -o` already refuses with rig's own `cannot write` message before writing (Fact 8). The maintainer settled that it stays so (item 3).
   - `rig vendor`, `get` and `fetch` write only where rig decides.
   - There is no `rig run`.
   - An existing directory that can't be written (`ro/prog`) stays the linker's `Permission denied`, which names the file. Probing write access first would be a second, racy check.
7. **The runner stops making a program's directory** (`case_build_test`). Every `tests/libraries` build then has rig make `out/I`, `elsewhere/deeper` or the workspace's `out/0`, so the `--dynamic` copies into a new directory are tested on both hosts with no new case.

## Review Focus

1. **Roots and drive forms on Windows:** `-o C:\prog`, `-o C:prog`, `-o \\server\share\prog`, `-o \prog`. Nothing is made for any of them, and none is refused. Pinned in Step 1 by `path_directory`'s values (`C:\`, `C:`, `\\server\share`, `\`) and by the rule that a directory that's there is never made. The reviewer checks that `emit_and_link` never calls `os_make_directories` on a root.
2. **A build program beside a directory of its default name** (`build/` next to `build.rig`, common on Linux): it must build. Pinned in Step 2 (`output_taken_test`'s build-program run).
3. **Links:**
   - A link to a directory as the output's directory is used as it is: `os_make_directory` follows it.
   - A dangling link there gives `cannot create 'DIR': ...` on Linux (`Not a directory`). On Windows a dangling directory link or junction counts as a directory (Fact 10), so nothing is made and the linker's `cannot open output file` stays.
   - A link to a directory as the output itself stays the linker's message (Decision 5).
   - The reviewer checks the comments say so.
4. **Two builds making the same directory at once:** `os_make_directory` is true when it's there already (`EEXIST`, `ERROR_ALREADY_EXISTS`), so a race between two `rig build`s gives no error. Nothing to pin. The reviewer checks that no code path calls `os_make_new_directory`.
5. **Linux names with `\`:** `-o 'a\b/prog'` makes the directory `a\b`, a single name, and `-o 'out\'` is a file named `out\`, not refused. Pinned in Step 1 (`path_directory("a\\b/prog", false)`, `path_names_directory("out\\", false)`).

---

### Task 1: Make the output's directory; refuse an output that is a directory

**Files:**
- Modify:
  - `src/base.h:404-409` and `src/base.cpp:394-400`: two helpers after `path_last_name`.
  - `src/driver.cpp`:
    - `command_build` `:1206-1209` and its comment `:1121-1143`;
    - `build_steps` `:1039-1084`, its comment `:1022-1038`, and the header comment `:39-43`;
    - `build_executable` `:875-889`, which takes the executable now;
    - `emit_and_link` `:819-873` and its comment `:806-818`;
    - `workspace_steps` `:893-947`, `build_workspace`'s comment `:948-962`.
  - `src/compiler_module.cpp:110-134` (`build_set_build_options` and its comment).
  - `modules/Compiler/module.rig:46`, `modules/Compiler/README.md:40`.
  - `CONTRIBUTING.md:58`, `:107`.
  - `tests/libraries/output directory/main.rig` (its comment).
- Test:
  - `tests/unit/test_base.cpp`: two `TEST`s after `path_last_name_after_the_last_separator` (`:574`).
  - `tests/unit/test_compiler_module.cpp`: in `compiler_procedures_fail_like_runtime_errors`, after `:294`.
  - `tests/runner.cpp`:
    - new tests after `workspace_separators_test`, before `:7698`;
    - their reports after `:11726`;
    - `case_build_test` `:5867-5911`, and the header comment `:236-239`.
- Spec: `docs/rig-spec.md` `:5759`, `:5948`, `:4050`, `:4058`, the table at `:5494`.

**Interfaces:**
- Consumes: `path_last_name`, `executable_path`, `program_name`, `load_path`, `os_file_kind`, `os_make_directories`, `load_shown_name`.
- Produces:
  - `String path_directory(String path, bool windows)`: what comes before the last name (`path_last_name`), its trailing separators dropped. If dropping them would leave nothing or a bare drive (`C:`), one separator is kept: `/`, `C:\`, `\`. A directory that ends in no separator stays as it is: `C:prog.exe`'s is `C:`. A path with no directory gives `""`. Nothing on disk is looked at.
  - `bool path_names_directory(String path, bool windows)`: the last name is `""`, `.` or `..`.
  - `static int build_executable(Compilation *c, String path, String executable, bool bounds_checks, Array<String> links, Array<Link_Library> libraries)`: `executable` is computed by `build_steps`.

- [ ] **Step 1: Write the failing unit tests**

`tests/unit/test_base.cpp`:
```cpp
TEST(path_directory_is_before_the_last_name) {
    CHECK_STR(path_directory(str("nodir/prog.exe"), true), "nodir");
    CHECK_STR(path_directory(str("n1/n2/prog"), false), "n1/n2");
    CHECK_STR(path_directory(str("with space/prog"), false), "with space");
    CHECK_STR(path_directory(str("a//prog"), false), "a");
    CHECK_STR(path_directory(str("a\\/prog"), true), "a");
    CHECK_STR(path_directory(str("a\\b/prog"), false), "a\\b");   // Linux: one name
    CHECK_STR(path_directory(str("prog"), true), "");
    CHECK_STR(path_directory(str("/prog"), false), "/");
    CHECK_STR(path_directory(str("//prog"), false), "/");
    CHECK_STR(path_directory(str("\\prog.exe"), true), "\\");
    CHECK_STR(path_directory(str("C:\\prog.exe"), true), "C:\\");
    CHECK_STR(path_directory(str("C:prog.exe"), true), "C:");
    CHECK_STR(path_directory(str("\\\\server\\share\\prog.exe"), true), "\\\\server\\share");
}

TEST(path_names_directory_by_its_last_name) {
    CHECK(path_names_directory(str("out/"), false));
    CHECK(path_names_directory(str("out\\"), true));
    CHECK(!path_names_directory(str("out\\"), false));            // Linux: a file named out backslash
    CHECK(path_names_directory(str("."), false));
    CHECK(path_names_directory(str(".."), true));
    CHECK(path_names_directory(str("a/."), false));
    CHECK(path_names_directory(str("bin/.."), false));
    CHECK(path_names_directory(str("C:"), true));
    CHECK(!path_names_directory(str("prog"), false));
    CHECK(!path_names_directory(str(".hidden"), false));
    CHECK(!path_names_directory(str("..."), false));
    CHECK(!path_names_directory(str("out/prog"), true));
}
```
In `test_compiler_module.cpp`, `compiler_procedures_fail_like_runtime_errors`, after the `game.rig` case, add the same program with `o.output_name = "bin/";`. It expects:

`"2:1: #run failed: runtime error: the output 'bin/' names a directory, not a file\n    in #run (PATH:6:5)\n"`

Add one with `"."` too.

- [ ] **Step 2: Write the failing run tests**

`tests/runner.cpp`. Each new test works in a directory under `.build/tests/`, removed first (`os_remove_tree`, and fail if it's still there), and writes its files with `write_test_file`. Each command runs in that directory via `run(a, argv, dir, &r, &why)`, with argv built as `case_build_test` builds it, since `run_rig_in` takes 4 words at most. stdout and stderr are compared raw with `expect_result`, with no placeholders, so the paths' separators are what rig printed.

- **`static String output_directory_made_test(Arena *a, String rig, bool workspace)`**, in `.build/tests/output-made`. This is the issue's case.
  - The program: `main.rig` = `puts :: (s: *u8) -> s32 #foreign libc;\n\nmain :: () { puts("made"); }\n`.
  - Not `workspace`: run `rig build main.rig -o "no dir/deeper/prog" --quiet`.
  - `workspace`: `build.rig` makes workspace `"prog"` from `main.rig` with `output_name = "no dir/deeper/prog"`. Run `rig build build.rig --quiet`.
  - Expect exit 0, nothing on stdout or stderr.
  - `no dir/deeper/prog` plus `EXE` must exist, and on Windows `no dir/deeper/prog.pdb` too.
  - The program, run by its absolute path, must print `made\n` and exit 0.
  - Reports: `"rig build -o into directories that aren't there makes them"` and `"a workspace's output_name in directories that aren't there makes them"`.
- **`static String output_names_directory_test(Arena *a, String rig, const char *output)`**, in `.build/tests/output-names-directory`.
  - The program has an error: `main :: () { x: int = "s"; }\n`. The exact stderr then proves the refusal comes before the program is read.
  - Run `rig build main.rig -o OUTPUT`.
  - Expect exit 1, stdout empty, stderr exactly `rig: error: the output 'OUTPUT' names a directory, not a file\n`.
  - Neither `out` nor `.build` may exist in the directory afterwards.
  - Reports for `"out/"`, `"."`, `"out/.."`; on Windows also `"out\\"`. Each is `"rig build -o OUTPUT: names a directory, refused before reading"`.
- **`enum Taken { TAKEN_OPTION, TAKEN_DEFAULT, TAKEN_WORKSPACE }`**, and **`static String output_taken_test(Arena *a, String rig, Taken taken)`**, in `.build/tests/output-taken`.
  - `main.rig` = `main :: () { }\n`. `NAME` is `taken` + `EXE`, the directory made with `os_make_directories`.
  - `TAKEN_OPTION`: run `rig build main.rig -o taken`.
  - `TAKEN_DEFAULT`: the directory is `main` + `EXE`; run `rig build main.rig`.
  - `TAKEN_WORKSPACE`: `build.rig` makes workspace `"w"` from `main.rig` with `output_name = "taken"`. A directory `build` + `EXE` is made too. Run `rig build build.rig --quiet`.
  - Expect exit 1, stdout empty, stderr exactly `rig: error: the program would be written to 'NAME', which is a directory\n`. Here `NAME` is `taken.exe`/`taken`, or `main.exe`/`main`. No `.build` may be made.
  - `TAKEN_WORKSPACE` then also covers Review Focus 2. Rewrite `build.rig` with `output_name = "game"` and run again. Expect exit 0 and `game` + `EXE` made, while the directory `build` + `EXE` is still there and untouched.
  - Three reports.
- **`static String output_directory_not_made_test(Arena *a, String rig, bool blocked)`**, in `.build/tests/output-not-made`.
  - `blocked`:
    - `file.txt` is a file, `main.rig` = `main :: () { }\n`. Run `rig build main.rig -o file.txt/prog --quiet`.
    - Expect exit 1 and stdout empty. stderr must start with `rig: error: cannot create 'file.txt': ` and hold no second line; the reason is the system's.
    - No `.build` may exist, since the output's directory is made first.
  - Not `blocked`:
    - `main.rig` has the error above. Run `rig build main.rig -o later/prog`.
    - Expect exit 1 and the type error on stderr.
    - Neither `later` nor `.build` may exist.
  - Reports: `"rig build -o under a file: cannot create, nothing written"` and `"rig build -o of a program with errors makes no directory"`.
- **`case_build_test`** (`:5902-5911`): delete `os_make_directories(out_dir);`. rig now makes `out/I`, a builds line's `-o` directory, and a workspace's.
  - Keep `out_dir`, which the copied-library listing uses.
  - Rewrite the comments at `:5867-5870` and `:236-239`: the program's directory is made by rig, not the runner.

- [ ] **Step 3: Run them to see them fail**
  - Windows, after `build.bat`:
    - `unit-tests.exe` doesn't compile until the two helpers exist. Add empty stubs if you want to watch the assertions fail; the stubs go in Step 4.
    - `run-tests.exe` fails:
      - both `made` reports, with `lld-link: error: cannot open output file`;
      - `out/` and `out\`, with the type error printed;
      - `.` and `out/..`, with the type error printed;
      - all three `taken` reports, with lld's own message after compiling (`taken.exe` and `main.exe` are the directories); `TAKEN_WORKSPACE`'s second run (`game`) already passes;
      - `blocked`, with lld's message where `cannot create` is expected, and a `.build` made;
      - `not blocked` passes already (a failed check makes nothing today) and must keep passing;
      - every `tests/libraries` build into a directory the case doesn't have, now that the runner makes none: each line without its own `-o` (`out/I/main`, `workspace_library`'s `out/0/main` included) of a case with no error file, and `output directory`'s build 1 (`elsewhere/deeper`). Those still passing: the error cases (no link), `output directory`'s build 0 (`lib/`), `copy_fails` (`blocked/`) and `dynamic_only`'s `-o main`.
  - Linux: the same, with ld.lld's words.

- [ ] **Step 4: Implement**
  - **`base.cpp`:** `path_directory` and `path_names_directory` as the Interfaces say, using `path_last_name` and `is_separator`. Document both in `base.h` in the file's style.
  - **`command_build`:** after the `.rig` output refusal, if `have_output && path_names_directory(output, HOST_IS_WINDOWS)`, print the `names a directory` message, naming `output`, and return 1.
  - **`build_steps`:**
    - After the build-program refusal and only for an ordinary program: `String executable = executable_path(c->arena, output, program_name(path), target_host());` (`build_steps` has no local `a`).
    - If `os_file_kind(executable) == FILE_KIND_DIRECTORY`: `compilation_end_runs(c)`, `fflush(stdout)` (as the refusal above it does), print `the program would be written to ...`, return 1.
    - This comes before `compilation_choose_linking`. Pass `executable` to `build_executable`.
  - **`workspace_steps`:**
    - Compute `objects`, `object` and `executable` first, before `compilation_load`. `program` and the first file's name are known then.
    - If `executable` is a directory: `fflush(stdout)`, print the same message, return false.
  - **`build_set_build_options`:** after the `.rig` check, if `output.count && path_names_directory(output, HOST_IS_WINDOWS)`, return `the output '...' names a directory, not a file`, with `load_shown_name`.
  - **`emit_and_link`:** right after `compilation_lower` succeeds and before `.build`:
    - `String directory = path_directory(executable, HOST_IS_WINDOWS);`
    - if `directory.count && os_file_kind(directory) != FILE_KIND_DIRECTORY && !os_make_directories(directory)`, print `rig: error: cannot create 'DIR': MESSAGE` with `os_error_message`, and return 1.
  - **Comments:** the driver's header (`:39-43`), `emit_and_link`'s, `build_steps`' and `build_workspace`'s say where the directory is made and why there (Decision 2), and what is refused and when. `copy_libraries`' comment notes that the directory exists by then.
  - **Under refuse** (if the maintainer picks it), `emit_and_link` makes nothing. Instead, `build_steps` and `workspace_steps` check `path_directory(executable)` beside the directory check:
    - a missing directory is `rig: error: the program would be written to 'nodir/prog.exe', but there's no directory 'nodir'`;
    - a non-directory is `..., but 'file.txt' isn't a directory`, using `os_file_exists` and `os_is_file`.
    - `output_directory_made_test` becomes `..._refused_test` with those exact lines.
    - `output_directory_not_made_test(blocked)` expects the second line before compiling.
    - `case_build_test` keeps `os_make_directories(out_dir)`.
    - Compiler's README says the directory must exist.

- [ ] **Step 5: Spec and docs**
  - **10.1 `-o` bullet (`:5759`).** After the `.rig` sentence, add:
    > So is an output that names a directory, its last part empty, `.` or `..` (`out/`, and `out\` on Windows, `.`, `bin/..`): `rig: error: the output 'out/' names a directory, not a file`. Both are refused before the program is read, status 1. The executable's directory is made if it isn't there, with every directory above it that's missing: `rig build hello.rig -o bin/x64/hello` makes `bin/x64`. It is made once the program has compiled with no errors, before anything is written, so a build that fails before then makes none. One that can't be made, because a file is in its place say, is `rig: error: cannot create 'bin/x64': MESSAGE`, status 1, with the system's reason, and nothing is written. Whether `-o` names it or not, an executable whose path is a directory already is refused once the program has checked with no errors, before its top-level `#run`s run: `rig: error: the program would be written to 'hello', which is a directory`, status 1. On Windows this is the `.exe`'s path, so a directory `hello` doesn't stop `hello.exe`. A directory that's there but can't be written is the linker's error (section 10.6).
  - **10.1 exit status (`:5948`).** After "has a `--dynamic` name that is a mistake (above)," add "has an output that names a directory, is a directory already, or whose directory can't be made,".
  - **7.9, `:4050`.** Append: "Its directory is made if it isn't there, and an executable whose path is a directory already is refused, as for `-o` (section 10.1), that workspace failing before it is loaded."
  - **7.9, `:4058`.** Add `the output 'bin/' names a directory, not a file`, from `set_build_options`: "an `output_name` whose last part is empty, `.` or `..`, as with `-o`".
  - **9.3's table.** Add three rows, each beside its kind (the table keeps a build program's `#run failed` rows together, `:5491-5500`, and `rig build`'s `rig: error:` rows together, `:5504-5506`):
    - after `:5494` (the `.rig` output row): `| \`#run failed: runtime error: the output 'bin/' names a directory, not a file\` | 7.9 |`
    - after `:5505` (`-o can't be used with a build program`), the two `rig: error:` rows:
      - `| \`rig: error: the output 'out/' names a directory, not a file\` | 10.1 |`
      - `| \`rig: error: the program would be written to 'hello', which is a directory\` | 10.1 |`
  - **CONTRIBUTING `:58`.** "`-o OUTPUT` names it otherwise, its directory made if it isn't there; on Windows ...".
  - **CONTRIBUTING `:107`.** "`-o PROGRAM`, whose directory is made first" becomes "whose directory rig makes, as it makes `out/I`".
  - **`modules/Compiler/module.rig:46` and `README.md:40`.** The executable's name, "relative to the build program's directory; its directory is made if it isn't there".
  - **`tests/libraries/output directory/main.rig`'s comment.** "into another directory, which rig makes, where it's copied".

- [ ] **Step 6: Run everything on Windows, then commit, push, Linux**
  - Expected:
    - `--self-test`: OK.
    - `unit-tests`: all pass.
    - `run-tests`: `0 failed`, with the new reports among the passes: 2 made, 3 (Windows 4) names-directory, 3 taken, 2 not-made.
    - `git status` shows only the files above.
  - Then:
    ```bash
    git add src/base.h src/base.cpp src/driver.cpp src/compiler_module.cpp modules/Compiler/module.rig modules/Compiler/README.md CONTRIBUTING.md "tests/libraries/output directory/main.rig" tests/unit/test_base.cpp tests/unit/test_compiler_module.cpp tests/runner.cpp docs/rig-spec.md
    git commit -m "Make rig build's output directory; refuse an output that's a directory"
    git push
    ```
  - Then run the Linux block: all pass, `0 failed`.

- [ ] **Step 7: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

## Settled by the maintainer

1. **rig makes a missing output directory** (and its parents), after the program checks and before anything is written, as this plan does. A directory that can't be made is `rig: error: cannot create 'DIR': MESSAGE`.
2. **The two related refusals are in this PR:** an output ending in a separator, `.` or `..` is refused before the program is read (`the output 'out/' names a directory, not a file`), and an output that is an existing directory is refused once the program checks (`the program would be written to 'hello', which is a directory`). `set_build_options` refuses the same for `output_name`. `-o dir/` doesn't mean "into dir".
3. **`rig bindings -o` is unchanged:** it keeps refusing a missing directory with its own `cannot write` message.

## Questions for the maintainer

None.
