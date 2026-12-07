# A build's written files never replace each other: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a workspace that would write a file where an earlier workspace of the same build wrote a different one fails before its top-level `#run`s run, and names both workspaces. Today the earlier file is silently replaced. The files are the workspace's executable, its PDB on Windows and its library copies:

```text
rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'
```

- **One set of written paths.** Each workspace writes a set of files: its program, its PDB (Windows) and its library copies. Every pair of kinds is checked against the files of the earlier workspaces that built.
- **What stays as it is:**
  - #270's copy-over-copy message, word for word.
  - The same library file copied to one path by two workspaces is still no mistake.
- **A program's own files** (rig build's program and each workspace's), checked at the same point:
  - **A library copy over its own executable** is refused: `rig: error: the library copy 'out/shared.dll' would replace the program`. Today `rig build two.rig -o out/shared.dll` with `shared` dynamic exits 0 and leaves only the DLL there.
  - **An executable over a file the program links** is refused: `rig: error: the program would be written to 'lib/shared.dll', which is a file it links`. That covers a library's file and, for rig build, a `--link` file. Today rig destroys that file and exits 0.

**Architecture:**
- **Driver only (`src/driver.cpp`).**
  - `Workspace_Copy` becomes `Written_File`, which records a kind: program, PDB or copy.
  - `program_writes` lists what a program will write. It is computed once the libraries are chosen.
  - `written_clash` checks that list, first against the program's own files, then against the earlier workspaces' files.
  - It replaces `workspace_copy_clash` and is called at the same place in `workspace_steps`. `build_steps` calls it too, for rig build's program, with no earlier files.
  - After a workspace builds, its whole list is kept, not only its copies.
- **`src/link.cpp`/`link.h`:** `pdb_path` becomes the public `link_pdb_path`, so the driver names the PDB exactly as the linker writes it.
- **Unchanged:**
  - `copy_libraries`, `emit_and_link` and `make_executable_directory`;
  - the object file and `.build`;
  - `rig test`;
  - the Compiler module.

**Tech Stack:** C++ (unity build), unit tests (`tests/unit/test_driver.cpp`), run-test cases (`tests/build/`, `tests/libraries/`), Markdown spec.

**Spec:** GitHub issue #298 (`gh issue view 298 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These sections change:
- 7.9: the `Build_Options` bullet's last sentences `:4021`, step 6 `:4043`, and the **Paths** list `:4052-4053`;
- 10.1: the copies bullet `:5880`;
- 9.3's table, near `:5582` and `:5607`.

## Global Constraints

- **Base:** `main` at `b94503fe`. Every line number below was checked there.
  - Branch `issue/298-workspace-writes`, worktree `C:\dev\rig-wt\298` (WSL: `~/rig-wt/298`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-07-workspace-writes.md`.
- **Messages,** exact. Each is printed as `rig: error: ` + the text on stderr, after `fflush(stdout)`. A workspace's gets `workspace 'NAME': ` after `rig: error: `, with the name from `load_shown_name`. Paths are shown as the program writes them: the executable path as `workspace_steps` or `build_steps` computed it, with `.exe` on Windows, and the copy path from `library_copy_target`.
  - **Against an earlier workspace,** `KIND` and `EARLIER` each one of `program`, `PDB`, `library copy`, and `KIND` also `object` (added after review):
    - `its KIND 'PATH' would replace the EARLIER of workspace 'E'`, E through `load_shown_name`;
    - except copy over copy of a different file, which keeps #270's text: `two libraries would be copied as 'PATH': A, by workspace 'E', and B`.
  - **Against the program's own files:**
    - `the program would be written to 'PATH', which is a file it links`;
    - `the library copy 'PATH' would replace the program`;
    - `the library copy 'PATH' would replace the program's PDB` (no library is copied by a PDB's name, see Facts 6; found after review to be reachable on Windows, where a copy is written through a link at its path to the PDB);
    - `the program's object would be written to 'PATH', which is a file it links` (added after review).
  - Nothing else's text changes.
- **Unchanged:**
  - Every existing `.err`/`.out` and every existing case passes as it is (Facts 8).
  - The README has no line for this.
  - The usage text.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments say what the code does and why, edge cases included, in the files' style.
  - Freestanding test C uses no `= {0}` and no `memset`; C exports through `RIG_TEST_EXPORT`.
- **Release notes,** in the PR body, under **Fixed:**
  - A build program's workspaces no longer silently overwrite each other's files. Before, the build exited 0 and the earlier program was gone or couldn't start. Now a workspace whose executable, PDB (Windows) or library copy would be written where an earlier workspace wrote its executable, PDB or a library copy fails before its top-level `#run`s run, naming both: `rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'`. This catches two workspaces with one `output_name`, or with first files of one name and no `output_name`. The same library copied to one path by two workspaces is still fine.
  - `rig build` no longer writes a program over its own library copy or over a file it links. Before, it exited 0 with a broken program or a destroyed input.
    - `rig build game.rig -o out/shared.dll --dynamic shared` is now `rig: error: the library copy 'out/shared.dll' would replace the program`.
    - `-o lib/shared.dll` with that library, or `-o x.o --link x.o`, is now `rig: error: the program would be written to 'lib/shared.dll', which is a file it links`.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-298` on Windows, `~/rig-scratch/cache-298` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\298`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\298\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-298"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/298`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/298 issue/298-workspace-writes`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/298 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-298
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: the worktree's `scripts/get_raylib.*`, and on Windows `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\298\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #298` and the release notes above.
  - Label `bug` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks the task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `b94503fe`, 2026-12-07)

The Windows probes used `C:\dev\rig\bin\rig.exe` (main). The Linux probes used a scratch build of `b94503fe` in `~/rig-scratch/p298/rig`, because `~/rig/bin/rig` is from Dec 3. The library was `lib/shared`, dynamic only (`shared.dll` / `libshared.so`), with `two.rig` calling it and `one.rig` linking nothing.

1. **Where a workspace's paths come from** (`src/driver.cpp`):
   - `workspace_steps` (`:1051-1142`) computes the executable before anything is loaded: `executable_path(load_path(program, w->output_name))`, or the first file's `program_name` (`:1065-1067`).
   - The object is `.build/NAME.obj` (or `.o`) in the build program's directory, NAME from the first file (`:1060-1062`).
   - The order after that:
     1. the directory refusal (`:1074-1078`);
     2. load and check;
     3. `compilation_choose_linking` (`:1111`);
     4. `workspace_copy_clash` (`:1114-1119`);
     5. `compilation_run`;
     6. `emit_and_link`;
     7. the copies are recorded, only `if (built)` (`:1129-1138`).
   - **The PDB:** `pdb_path` (`src/link.cpp:71-82`, static) gives `X.pdb` for `X.exe` in any case, else the output + `.pdb`. `link_command_windows` passes it as `/PDB:` (`:100`).
   - Nothing else is written beside the program: `/INCREMENTAL:NO`, no import library.
2. **Nothing can change a workspace's paths once workspaces are built:**
   - Options come only from the build program's `#run`s, which have all run by then (`build_steps` `:1299-1308`).
   - A workspace's own program can't make or reach workspaces: `create_workspace` in a program with `main` fails (`src/compiler_module.cpp:139`), and the handles belong to the build program's state.
   - So the executable, the PDB and the copies (once the libraries are chosen) are final before the workspace's `#run`s.
3. **#270's check** (`:1008-1045`):
   - `Workspace_Copy {target, file, workspace}`.
   - `workspace_copy_clash` builds each target with `library_copy_target` and skips a library whose file is its own target (`load_same_file && os_file_exists`, as `copy_libraries` `:864` does). It refuses a target that `load_same_file` matches to an earlier copy's target when the files differ.
   - The text is `two libraries would be copied as 'T': A, by workspace 'E', and B`, A and B the absolute library files.
   - `build_workspaces` (`:1197-1227`) owns the array, and `build_workspace` (`:1165-1185`) passes it through.
4. **How files are compared:** `load_same_file` (`src/load.cpp:35-41`). Each path is keyed by its file id (`os_file_id`) when the file exists, else by its absolute path (`path_absolute`, which drops `.` and `..` and on Windows takes `\` and `/` alike), with its case folded on Windows (`os_fold_case`). An id key never equals a path key.
   - Every earlier workspace's file exists when a later workspace is checked, unless a `#run` deleted it. So an earlier file is matched by id however either path is spelled: `./out/x`, `out/y/../x`, through a link, `OUT\X.EXE` on Windows.
   - A deleted earlier file and a not-yet-written target both get path keys, so the same spelled path still matches.
   - A program's own exe and its own copy targets share one directory text (`library_copy_target`), so before anything exists they match by path.
   - **The gap:** `os_file_id` is asked with the path as written. On Linux the kernel walks every name in it, so `out/new/../x`, where `out/new` doesn't exist yet, has no id, though `out/x` exists. `make_executable_directory` later makes `out/new` and the linker writes `out/x`. `load_same_file` alone would miss that clash. Windows resolves `..` in the text first, so it finds the id.
5. **Probes, Windows.** Every one of these exits 0 today:
   - **The same `output_name`, `out1/same`, for two workspaces:** `out1/same.exe` prints `two 42`, so one's program is gone. The same holds for `OUT8\\X.EXE` against `out8/x` and for `./out9/y/../x` against `out9/x`.
   - **Default names:** two workspaces whose first files are `one.rig` and `sub/one.rig`, with no `output_name`, both write `one.exe`. They share `.build/one.obj` too.
   - **An executable over an earlier copy:** two (dynamic) writes `out3/two`, then one writes `out3/shared.dll`. `out3/two.exe` then exits 127: its DLL is one's program.
   - **A copy over an earlier executable:** one writes `out4/shared.dll`, then two's copy replaces it.
   - **An executable over an earlier PDB:** one writes `out5/a`, then two writes `out5/a.pdb`. `out5/a.pdb` is two's program, 41984 bytes, and two's PDB is `a.pdb.pdb`.
   - **Own copy over own executable:** `rig build two.rig -o out6/shared.dll` leaves `out6/shared.dll` as the 2048-byte DLL.
   - **Own executable over own library:** `-o lib/shared.dll` writes the program over the library (41984 bytes).
   - **Over a `--link` file:** `rig build one.rig --link lib/k.obj -o lib/k.obj` writes the program over `k.obj`.
   - **Over its own object:** `-o .build/one.obj` works. The object is only scratch, and the program runs.
6. **Probes, Linux:**
   - The same results for p1, p3 and p4, and for default names. `out3/two` fails with `libshared.so: cannot dynamically load executable`, exit 127, as the issue says.
   - `OUT11/X` against `out11/x` are two files, and both programs run.
   - `-o out6/libshared.so` is replaced by the copy (it segfaults when run). `-o lib/libshared.so` destroys the library.
   - **What can collide on each host:**
     - Windows copies are always `*.dll` (`copied_name`) and PDBs `*.pdb`, so a copy can never meet a PDB. A program can meet anything, since `output_name` may have any extension.
     - Linux writes no PDB.
7. **rig build's program** (`build_steps` `:1253-1315`):
   - The order: the executable is computed and refused if it's a directory (`:1287-1295`), then `compilation_choose_linking` (`:1298`), then `compilation_run`.
   - `links` holds the `--link` paths as given. `emit_and_link` passes them absolute to the linker.
   - `rig test` (`:1709`) writes `.build/NAME-test` and takes no `-o`. It is left alone.
8. **Tests today:**
   - `tests/libraries`:
     - `workspace_copy_clash`: copy over copy refused, the same file twice fine, output spelled `./out/0/main`;
     - `workspace_shared_copy`: one file by two paths, and a library linked in place;
     - `workspace_failed_copies`: a failed workspace's copies don't count;
     - `workspace_copy_fails`.
   - `tests/build`: no case has two workspaces with one output path (checked every `build.rig`), so no existing case changes.
   - **How the runner checks a case:**
     - `tests/build` (`tests/runner.cpp:166-185`, `build_directory_test` `:2686-2759`) compares exit, stdout and stderr (host `.err` variants). `expected.programs` (no host variant) names programs to run, which must print `PROGRAM.out`. `expected.absent` lists files that must not exist.
     - A `tests/libraries` error case (`:282-290`, `case_build_test` `:6498-6560`) must exit 1 with the `.err`, print nothing on stdout, and leave no `out/I/main` (or `-o` program).
     - `builds` lines are host-agnostic. A `soname=` on a `libraries` line is used on Linux only.
   - **Unit:** `test_driver.cpp` has `driver_test_directory`/`driver_test_write` (`:78-92`). It tests `copy_libraries` but nothing of `workspace_copy_clash`.
9. **Docs that state #270's narrower rule:**
   - spec 7.9 `:4021` (its last sentence) and the 9.3 row `:5582`;
   - `modules/Compiler/README.md:43` (last sentence);
   - the driver's header comment `:64-77` and `build_workspaces`' comment `:1187-1196`.

## Decisions

1. **One record for every file a workspace writes.**
   ```cpp
   enum Written_Kind { WRITTEN_PROGRAM, WRITTEN_PDB, WRITTEN_COPY };
   struct Written_File {
       Written_Kind kind;
       String path;       // as the program writes it: the executable, link_pdb_path's, library_copy_target's
       String file;       // a copy's library file, absolute; {} for the others
       String workspace;  // the workspace's name, as given; {} until it is kept
   };
   ```
   It replaces `Workspace_Copy`. `.build` isn't in it: it is rig's scratch directory.
   - **Objects** (revised after review): the object is a fourth kind, `WRITTEN_OBJECT`, listed last. It is checked against the files the program links and against the earlier workspaces' files: rig build's object over a `--link` file in `.build` destroyed that file. It is never kept: two workspaces whose first files have one name share `.build/NAME.obj` one after the other (driver.cpp `:109-112` says so for programs), which harms nothing (Facts 5), and a program, PDB or copy written over an object replaces only scratch. So an `output_name` inside `.build` that a later workspace's object would overwrite is now refused too.
2. **When the check runs:** where #270's does, right after `compilation_choose_linking` and before `compilation_run`, for workspaces and for rig build's program alike.
   - That is the first point where the copies are known, and the issue asks for "before its top-level `#run`s".
   - The program and PDB could be checked before loading, as the directory refusal is. Keeping all of it in one place gives one function and one order of messages.
   - A program with errors reports those first, as it does for a copy clash today.
3. **The order of the checks.** Only the first clash is said.
   - **First, the program's own files:**
     - its executable against each file it links (libraries' `file`s; for rig build, each `--link` path too);
     - then each own copy against its own program and PDB.
   - **Then the earlier workspaces' files:** each own file in order (program, PDB, copies) against each earlier file in the order kept (workspace by workspace; each workspace's program, PDB, copies).
   - So two workspaces with one output report the program, not the PDB.
4. **What counts as a clash against an earlier file.** `same_written_path(own.path, earlier.path)` is true, and it isn't copy over copy of one file (`load_same_file(own.file, earlier.file)`), which stays fine as in #270.
   - **`same_written_path`** (revised during the work and after review) compares where the files are, as the system resolves the paths, not their text:
     - **Where a path leads** (`written_place`): its longest leading part that exists by `os_real_path`, the rest joined by text, `..` taking away a name, and the path followed again wherever it exists. So links among the directories are followed, `link/../x` included, and a directory that isn't made yet is where `make_executable_directory` will make it. That closes Facts 4's gap.
     - **A place** (`written_place_of`) is the directory, by its file id when it exists, and the last name, both case-folded on Windows (`os_fold_case`).
     - **How each file is written decides whether a link at its last name is followed** (`written_through`). The linkers write the program and the PDB to a temporary file and rename it over the path, as `write_library_copy` does on Linux: a link there, symbolic or hard, is replaced, and its target is untouched. The object (LLVM) and a Windows copy (`os_write_file`) are written into whatever the path leads to, through a symbolic link and into a hard-linked file. Checked on both hosts with main's rig before the change.
     - So `x` is over `y` when `x`'s own name is `y`'s place; or, `x` written through, when the file `x` leads to is `y`'s place or, for a file that is there and stays, has `y`'s file id.
     - **`y`'s place:** a file that is there and must stay (an earlier workspace's, a linked one) is where its path leads, a final link followed, as a reader opens it. A file of the program's own, written before `x` (its program or PDB, against its copies), is its own name, since by then the rename has replaced any link there.
     - **An earlier workspace's file is both places** (revised after the second review): its name, by which its program is run or loads it, and the file the name leads to, which holds its bytes. They differ only for a Windows copy written through a link at its name. So `x` clashes with an earlier `y` when `x`'s own name, or, `x` written through, the file `x` leads to (or its file id), is either `y`'s name or the file `y`'s name leads to. `written_clash` asks `same_written_path` both ways (`followed` true and false). Before, a later program at an earlier copy's link name, `out/shared.dll` to `out/real.dll`, renamed over the link, and the earlier program loaded the later one's executable. A file the program links stays one place, the file its name leads to: a program written at a `--link` file's link replaces only the link.
     - **Whether `x`'s last name is a link** (revised after the second review) is asked of the name in its directory, the directory resolved first (`written_place`), made or not. On Linux `out/new/../latest` can't be looked at while `out/new` isn't made, so asking of the whole path took `latest`, a link, for no link, followed it, and refused a program there as written over what it led to, while `out/latest` built.
     - **Not covered:** a link at `x`'s name that leads nowhere is not followed. A file written through it can land on no kept file, but a Windows copy through such a link to where the program will be would replace the program.
     - The program-against-linked-file check uses it too, and so does the object's.
   - Program over program is always a clash, even when the two programs would be identical, as from one first file: two workspaces making one output is a mistake.
   - A copy skipped because its target is its library's own file isn't written. It is never in the list, as #270 had it, so linking an earlier copy in place stays fine.
5. **Only workspaces that built are kept** (as #270). After `emit_and_link` succeeds, the list is appended to `*written`, in `build->arena`, with `workspace = w->name`.
   - A workspace that failed anywhere, its copy failing after the link included, adds nothing. Its files may be replaced.
   - Files from an earlier `rig build` run don't count either.
6. **The wording.**
   - The issue's example, `'out/libshared.so' would replace the program of workspace 'one'`, gets the later file's kind in front: `its library copy 'out/libshared.so' would replace the program of workspace 'one'`. The reader then knows whether the later workspace's `output_name` or one of its libraries is to blame.
   - The own-file messages follow the existing `the program would be written to 'PATH', which is a directory`.
   - Copy over copy keeps #270's text, which names both library files, the point there.
7. **The program's own files, for every program.**
   - The same `written_clash` runs in `build_steps` with no earlier files, so `rig build` gets the own-file refusals (exit 1, before the `#run`s).
   - **"A file it links":** a library's `file` (static, dynamic, or system) or a `--link` path. A workspace has no `--link`.
   - `rig test` (revised after review) runs the same own-file check, its object `.build/NAME-test.obj` (`.o`) included, since it takes `--link`: `rig: error: the program's object would be written to '.build/main-test.obj', which is a file it links`.
8. **What isn't covered**, so that a reviewer knows it was weighed:
   - a later workspace writing over a library file an earlier workspace links in place, which no workspace wrote;
   - a program written over a file it neither writes nor links (a `.rig` is already refused by name).

## Review Focus

1. **Paths spelled differently but one file:** `./same` against `same`, `out/y/../x` against `out/x`, and on Windows `SAME.exe` against `same.exe` or `\` against `/`. These must clash. Distinct ones must not: `sub/same` against `same`, and on Linux `SAME` against `same`. Pinned in Step 1 (`tests/build/workspace_same_output`) and Step 2 (`written_clash_compares_files`).
2. **A failed workspace's files don't count:** a workspace that passes the clash check and then fails at its top-level `#run`, with output `z`, followed by one that writes `z`, which builds. (One that fails checking never gets as far as `program_writes`, so it couldn't show that its files are dropped.) #270's `workspace_failed_copies` covers a failure after linking. Pinned in Step 1 (`tests/build/workspace_same_output`, workspaces `broken` and `after`). `broken` returns before the files are kept, so it shows the order, not the `built &&` guard; after review `unlinked` was added between them, which passes its `#run`s and fails at its link, so the guard alone keeps its `z` from `after`.
3. **The PDB on Windows, both ways:**
   - a program over an earlier PDB: end to end, Step 1;
   - a PDB over an earlier program: Step 2, with `TARGET_WINDOWS_X64`;
   - on Linux the same outputs build.
4. **#270's cases still pass:** the same library copied twice, one file reached by two paths, a library linked in place. These are the existing `tests/libraries/workspace_copy_clash` and `workspace_shared_copy`, unchanged. Step 2 adds the in-place skip to `program_writes`' test.
5. **The earlier workspace's program survives and the later one writes nothing:** the earlier programs still run with their own output, and the refused workspace's `#run` never prints. Pinned in Step 1 (`expected.programs` and `expected.build.out`).

---

### Task 1: Written paths, checked across workspaces and within a program

**Files:**
- Modify:
  - `src/driver.cpp`:
    - the header comment `:20-30` and `:64-77`;
    - `Workspace_Copy`/`workspace_copy_clash` `:1008-1045` (replaced);
    - `workspace_steps` `:1047-1142`;
    - `build_workspace` `:1143-1185`;
    - `build_workspaces` `:1187-1227`;
    - `build_steps` `:1229-1315` (comment and body).
  - `src/link.cpp:71-82,100` and `src/link.h` (near `link_command_windows`' declaration and its comment, `:84-97`): `link_pdb_path`.
  - `docs/rig-spec.md`: `:4021`, `:4043`, `:4052`, `:5880`, the 9.3 rows.
  - `modules/Compiler/README.md:40,43`; `modules/Compiler/module.rig:46-47` (the `output_name` comment).
- Create:
  - `tests/build/workspace_same_output/`: `build.rig`, `one.rig`, `two.rig`, `second.rig`, `broken.rig`, `sub/one.rig`, `expected.exit`, `expected.build.out`, `expected.windows.err`, `expected.linux.err`, `expected.programs`, `expected.absent`, `same.out`, `one.out`, `y.out`, `sub/same.out`, `z.out`;
  - `tests/libraries/workspace_written_clash/`: `build.rig`, `program.rig`, `libraries`, `builds`, `lib/shared.c`, `expected.windows.err`, `expected.linux.err`;
  - `tests/libraries/copy_over_program/`: `main.rig`, `libraries`, `builds`, `lib/shared.c`, `expected.err`.
- Test: `tests/unit/test_driver.cpp`.

**Interfaces:**
- **Consumes:**
  - `library_copy_target`, `executable_path`, `load_same_file`, `os_file_exists`, `load_shown_name`;
  - for `same_written_path`: `os_absolute_path`, `os_real_path`, `os_file_id`, `os_file_kind`, `os_fold_case` (`os.h`);
  - `Link_Library {file, dynamic, system, copy_as}`, `compilation_choose_linking`.
- **Produces, in `link.h`:** `String link_pdb_path(Arena *a, String output);`, the old `pdb_path`, renamed and declared. `link_command_windows` uses it.
- **Produces, in `driver.cpp`:**
  - `Written_Kind`, `Written_File` (Decision 1).
  - `static Array<Written_File> program_writes(Arena *a, String executable, String object, Array<Link_Library> libraries, Target t);` lists the files in this order (the object added after review):
    - the program, `executable`;
    - on `TARGET_WINDOWS_X64` the PDB, `link_pdb_path(a, executable)`;
    - each library with a `copy_as`, in order, as `{WRITTEN_COPY, library_copy_target(...), l.file, {}}`. A library whose target is its own file (`load_same_file(l.file, target) && os_file_exists(target)`) is left out;
    - the object, `{WRITTEN_OBJECT, object, {}, {}}`.
    The array and its strings are in `a`; the caller frees the array.
  - `static bool written_clash(Arena *a, Array<Written_File> earlier, Array<Written_File> own, Array<String> linked, String *error);` is true when a file of `own` clashes (Decisions 3 and 4). The first clash goes in `*error`, without `rig: error: ` and the workspace prefix (Global Constraints). `linked` holds the files the program links.
  - `static const char *written_kind_name(Written_Kind k);` gives `"program"`, `"PDB"`, `"library copy"` or `"object"`.
  - `static bool same_written_path(Arena *a, String x, bool through, String y, bool followed);` (Decision 4; `kept` renamed `followed` after the second review).
  - `workspace_steps`, `build_workspace` and `build_workspaces` take `Array<Written_File> *written` where they took `Array<Workspace_Copy> *copies`.

- [ ] **Step 1: Write the failing run tests**

**`tests/build/workspace_same_output/`.** In `build.rig`, a helper `ws :: (name: string, output: string, file: string)` makes the workspace, sets `output_name` (left `""` when `output` is `""`) and adds the file, as `tests/libraries/workspace_copy_clash/build.rig` does. A header comment says what each workspace shows. One `#run` makes the workspaces in this order:

| workspace | output | file | Windows | Linux |
|---|---|---|---|---|
| `first` | `same` | `one.rig` | builds | builds |
| `second` | `./same` | `second.rig` | program over first's program | same |
| `third` | `""` | `one.rig` | builds `one` | builds |
| `fourth` | `""` | `sub/one.rig` | program over third's program | same |
| `upper` | `SAME` | `two.rig` | program over first's program | builds (another file) |
| `debugged` | `y` | `one.rig` | builds `y.exe`, `y.pdb` | builds |
| `pdb` | `y.pdb` | `two.rig` | program over debugged's PDB | builds |
| `other` | `sub/same` | `two.rig` | builds | builds |
| `broken` | `z` | `broken.rig` | its top-level `#run` fails (after the clash check) | same |
| `after` | `z` | `one.rig` | builds (broken counts for nothing) | builds |

- **The programs:**
  - `one.rig`: `#run printf("one's #run ran\n");` and `main` prints `one\n`.
  - `two.rig`: no `#run`, so the host differences don't reach stdout. `main` prints `two\n`.
  - `second.rig`: `#run printf("second's #run ran\n");`, and `main` prints `second\n`.
  - `sub/one.rig`: `#run printf("sub/one's #run ran\n");`, and `main` prints `sub one\n`.
  - `broken.rig`: as `tests/build/workspace_errors/failing.rig`: a three-line header comment, then `#run { a : [1]int; i := 2; a[i] = 0; }` on line 4 and `main :: () { }`. It checks, so `program_writes` lists `z` and the clash check passes, and only then does it fail. That is what makes the "keeping a failed workspace's files" mutation (Step 5) fail on `after`.
- `expected.exit`: `1`.
- `expected.build.out`: `one's #run ran\n` four times (first, third, debugged, after). second's and fourth's `#run` lines must not appear.
- `expected.programs`: `same`, `one`, `y`, `sub/same`, `z`. `same.out`, `one.out`, `y.out` and `z.out` hold `one\n`; `sub/same.out` holds `two\n`.
- `expected.absent`: `.build/second` and `.build/broken` (neither wrote its object).
- `expected.windows.err`:
  ```text
  rig: error: workspace 'second': its program './same.exe' would replace the program of workspace 'first'
  rig: error: workspace 'fourth': its program 'one.exe' would replace the program of workspace 'third'
  rig: error: workspace 'upper': its program 'SAME.exe' would replace the program of workspace 'first'
  rig: error: workspace 'pdb': its program 'y.pdb' would replace the PDB of workspace 'debugged'
  broken.rig:4:1: error: #run failed: runtime error: index 2 is out of bounds (count 1)
      #run { a : [1]int; i := 2; a[i] = 0; }
      ^
      in #run (broken.rig:4:29)
  ```
- `expected.linux.err`: the first two lines without `.exe`, then broken's four lines.

**`tests/libraries/workspace_written_clash/`**, a build program's error case:
- `libraries`: `lib/shared both lib/shared.c`. The C is `RIG_TEST_EXPORT int shared_value(void) { return 42; }`, with the usual header comment.
- `builds`: `:`.
- `program.rig`: `shared :: #library "lib/shared";`, `shared_value`, `printf`, and `main` printing it. It has no `#run`: an error case's stdout must be empty.
- **`build.rig`:**
  - Host paths come from `#if OS == .WINDOWS { COPY0 :: "out/0/shared.dll"; COPY1 :: "out/1/shared.dll"; LIBRARY :: "lib/shared.dll"; } else { ... "libshared.so" ... }`.
  - A helper `ws(name, output, dynamic: bool)` sets `o.dynamic = string.["shared"]` when `dynamic`.
  - The workspaces, in order:

    | workspace | output | linked | result |
    |---|---|---|---|
    | `a` | `COPY0` | static, by the default rule | builds |
    | `b` | `out/0/main` | dynamic | its copy over a's program: the issue's repro |
    | `c` | `out/1/c` | dynamic | builds |
    | `d` | `COPY1` | static | its program over c's copy |
    | `e` | `LIBRARY` | dynamic | its program over its own library's file |
- `expected.windows.err`:
  ```text
  rig: error: workspace 'b': its library copy 'out/0/shared.dll' would replace the program of workspace 'a'
  rig: error: workspace 'd': its program 'out/1/shared.dll' would replace the library copy of workspace 'c'
  rig: error: workspace 'e': the program would be written to 'lib/shared.dll', which is a file it links
  ```
- `expected.linux.err`: the same, with `libshared.so` in place of `shared.dll` in all three.

**`tests/libraries/copy_over_program/`**, rig build's own program:
- `libraries`: `lib/shared both lib/shared.c soname=shared.dll`. On Linux the SONAME makes the copy `shared.dll` too, so one `builds` line and one `.err` serve both hosts. Say so in `main.rig`'s comment.
- `main.rig`: as `program.rig` above.
- `builds`: `-o out/0/shared.dll --dynamic shared :`.
- `expected.err`: `rig: error: the library copy 'out/0/shared.dll' would replace the program\n`. The runner also checks that `out/0/shared.dll` plus the host's suffix wasn't made. On Linux that is the program's path. On Windows it is `out/0/shared.dll.exe`, which rig would never write (`executable_path` keeps the `.dll`), so there the `.err` alone pins the refusal.

- [ ] **Step 2: Write the failing unit tests** (`tests/unit/test_driver.cpp`, after `copy_libraries_replaces_a_copy`'s `#endif` at `:907`: that test is inside `#ifndef _WIN32`, and these must run on both hosts)
  - **`TEST(program_writes_lists_program_pdb_and_copies)`:**
    - **Setup:** `driver_test_directory(&a, "program_writes")` as D, `D/lib/shared.dll` written.
    - **Windows** (`TARGET_WINDOWS_X64`), libraries: a static `{file "D/lib/s.lib"}`, a system one with no `copy_as`, and `{file "D/lib/shared.dll", dynamic, copy_as "shared.dll"}`. For executable `D/out/game.exe`, the list is `[PROGRAM D/out/game.exe, PDB D/out/game.pdb, COPY D/out/shared.dll (file D/lib/shared.dll)]`. Check kind, path and file of each.
    - **The same with `TARGET_LINUX_X64`:** no PDB entry, two entries.
    - **`D/out/GAME.EXE`:** its PDB is `D/out/GAME.pdb`.
    - **The executable `D/lib/game.exe`, Windows:** the copy's target is the library's own file, so the list is `[PROGRAM, PDB]`.
  - **`TEST(written_clash_says_each_pair)`.** The paths are under D and don't exist, so they compare by path. A helper `written(kind, path, file, workspace)` builds one entry, `clash(earlier, own, linked)` returns `*error` or `"none"`, and the output goes through `driver_test_shown`. One earlier list: workspace `one`'s `[PROGRAM D/p.exe, PDB D/p.pdb, COPY D/c.dll file D/lib/a.dll]`. With own lists:
    - `[PROGRAM D/p.exe]` → `its program 'D/p.exe' would replace the program of workspace 'one'`
    - `[PROGRAM D/./x/../p.pdb]` → `its program 'D/./x/../p.pdb' would replace the PDB of workspace 'one'`
    - `[PROGRAM D/c.dll]` → `... the library copy of workspace 'one'`
    - `[PROGRAM D/q.exe, PDB D/p.exe]` → `its PDB 'D/p.exe' would replace the program of workspace 'one'`
    - `[PROGRAM D/q.exe, COPY D/p.pdb file D/lib/b.dll]` → `its library copy 'D/p.pdb' would replace the PDB of workspace 'one'`
    - `[PROGRAM D/q.exe, COPY D/c.dll file D/lib/b.dll]` → `two libraries would be copied as 'D/c.dll': D/lib/a.dll, by workspace 'one', and D/lib/b.dll`
    - `[PROGRAM D/q.exe, COPY D/c.dll file D/lib/a.dll]` → `none` (the same file)
    - `[PROGRAM D/q.exe, PDB D/q.pdb]` → `none`
    - **Own files**, with `earlier` empty:
      - `[PROGRAM D/c.dll, COPY D/c.dll file D/lib/a.dll]` → `the library copy 'D/c.dll' would replace the program`;
      - `[PROGRAM D/q.exe, PDB D/q.pdb, COPY D/q.pdb file D/lib/a.dll]` → `the library copy 'D/q.pdb' would replace the program's PDB`.
    - **Order:** `[PROGRAM D/p.exe, PDB D/p.pdb]` against the earlier list names the program, not the PDB.
    - **A zero byte:** a workspace named `String{(const u8 *)"o\0", 2}` shows as `workspace 'o\0'`. Check it on `*error` directly, as `choose_linking_workspace_words` does, since `driver_test_shown` turns `\` into `/`.
  - **`TEST(written_clash_compares_files)`:**
    - **Setup:** under a fresh D, write `D/out/x` and `D/lib/k.obj`.
    - **One file by any spelling:** earlier `[PROGRAM D/out/x]` from workspace `one` clashes with own `[PROGRAM D/out/sub/../x]` and with `[PROGRAM D/./out/x]`. `sub` doesn't exist: on Linux that path has no id, and only `same_written_path`'s text comparison catches it.
      - On Windows (`#ifdef _WIN32`) it also clashes with `D\OUT\X`.
      - On Linux, `D/OUT/X` is `none`.
    - **Distinct files:** `[PROGRAM D/out/x2]` and `[PROGRAM D/x]` are `none`.
    - **A file the program links:** own `[PROGRAM D/lib/k.obj]` with `linked = {D/lib/./k.obj}` → `the program would be written to 'D/lib/k.obj', which is a file it links`. With `linked` holding another file, it is `none`.
    - **Ordinary call:** `linked` empty and `earlier` empty → `none`.

- [ ] **Step 3: Run them to see them fail**
  - Windows, after `build.bat`:
    - `unit-tests.exe` doesn't compile until `Written_File`, `program_writes`, `written_clash` and `link_pdb_path` exist. Add stubs that return an empty list and false, and watch every new assertion with a clash fail.
    - `run-tests.exe` fails these three cases:
      - `tests/build/workspace_same_output`, on its stderr: rig already exits 1 there, for `broken` alone, so the exit code matches;
      - `tests/libraries/workspace_written_clash` and `tests/libraries/copy_over_program`, because rig exits 0.
    - Every other case passes.
  - Linux: the same.

- [ ] **Step 4: Implement**
  - **`link.cpp`/`link.h`:**
    - Rename `pdb_path` to `link_pdb_path` and make it non-static.
    - Declare it in `link.h` with its comment moved there: "The PDB beside a program: its name with .pdb for its .exe (in any case), hello.exe's hello.pdb, or .pdb added to a name with another extension."
    - `link_command_windows` calls it.
  - **`driver.cpp`:**
    - **Types and helpers:** `Written_Kind`, `Written_File`, `written_kind_name`, `program_writes`, `written_clash` replace `Workspace_Copy` and `workspace_copy_clash`, with comments in the file's style: what is compared, how (`load_same_file`, Facts 4), and which pairs are fine.
    - **`written_clash`'s loops,** in Decision 3's order:
      1. the own program against `linked`;
      2. each own copy against the own program and PDB;
      3. each own file against each earlier file. Copy over copy of a different file uses #270's text; any other pair uses `its KIND 'PATH' would replace the EARLIER of workspace 'E'`.
    - **`workspace_steps`:**
      - after `compilation_choose_linking`, `Array<Written_File> own = program_writes(a, executable, libraries, target)`;
      - `linked` is the libraries' `file`s;
      - `written_clash(a, *written, own, linked, &error)` with the existing `fflush` and `workspace 'NAME': ` print, freeing `own`, `linked` and `libraries` on failure;
      - after a successful `emit_and_link`, append each of `own` to `*written`, its strings copied into `build->arena` and `workspace = w->name`. That replaces the copies loop `:1129-1138`.
      - The comment at `:1102-1109` says the program, its PDB and its copies are checked against its own files and those of the workspaces built before it.
    - **`build_workspace` and `build_workspaces`:** pass `written` through. `build_workspaces` frees it at the end. Their comments say "the files the workspaces built before it wrote".
    - **`build_steps`:**
      - for an ordinary program, after `compilation_choose_linking`: `program_writes(c->arena, executable, libraries, target_host())`;
      - `linked` is the libraries' `file`s, then each `links[i]` as given;
      - `written_clash(c->arena, {}, own, linked, &error)`. On a clash: `fflush(stdout)`, `rig: error: ` + error, free, return 1.
      - Its comment (`:1243-1248`) adds: "an executable that would be written over a file it links, or a library copy that would be written over the executable, stops it there too".
    - **The header comment:**
      - `:20-30`: the own-file refusals beside "two libraries would be copied as one name";
      - `:70-75`: a workspace whose program, PDB or library copy would replace a file an earlier workspace wrote fails before its top-level #runs run.

- [ ] **Step 5: Run the tests to see them pass**
  - Windows: `unit-tests.exe` and `run-tests.exe` pass in full. That includes the three new cases and the #270 cases `workspace_copy_clash`, `workspace_shared_copy`, `workspace_failed_copies` and `workspace_copy_fails`, whose expectations are unchanged.
  - **Check by hand once that the tests can fail:**
    - comparing paths as raw text (`string_eq`) in place of `same_written_path` fails `tests/build/workspace_same_output` (`./same`) and `written_clash_compares_files`. Dropping its text fallback fails `written_clash_compares_files` on Linux (`out/sub/../x`);
    - keeping a failed workspace's files fails it on `after`;
    - dropping the PDB entry fails it on Windows;
    - dropping the own-file loops fails both libraries cases.

- [ ] **Step 6: Spec and docs**
  - **7.9 `:4021`:** replace the last sentence, from "Workspaces whose executables share a directory share the copies there: ..." to "... the same file copied there again is no mistake.", with "What a workspace writes may not replace what an earlier one wrote (see **What a workspace writes** below)."
  - **7.9, a new paragraph after the Paths list (`:4053`):**
    > **What a workspace writes** is its executable, on Windows its PDB beside it, and its library copies (a copy whose target is the library's own file is no copy). A workspace that would write one of these where an earlier workspace of the build wrote one fails once its program has checked and its libraries are chosen, before its top-level `#run`s run, and writes nothing. The earlier one stays built. The message names both: `rig: error: workspace 'tools': its program 'out/game.exe' would replace the program of workspace 'game'`, with `program`, `PDB` or `library copy` on either side, as in `rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'`. Two workspaces with one `output_name`, or with first files of one name and no `output_name`, are such a clash. The same library file copied to one path by two workspaces is no mistake; two different files are `rig: error: workspace 'tools': two libraries would be copied as 'out/shared.dll': A, by workspace 'game', and B`. Paths are compared as files: the same file however its path is written (`./out/game`, `out/x/../game`, through a link, and on Windows in another case or with `\`). Only the workspaces that built count, and only in this build. The object files in `.build` are rig's own: two workspaces whose first files have one name share one, one after the other. A workspace's own files are checked as a program's are (section 10.1): `rig: error: workspace 'game': the library copy 'out/shared.dll' would replace the program`.
  - **7.9 step 6 `:4043`:** after "A workspace that fails doesn't stop the ones after it.", add "One whose executable, PDB or library copy would replace a file an earlier workspace wrote fails before its top-level `#run`s run (see **What a workspace writes** below)."
  - **10.1 copies bullet `:5880`:** after "... `A and B`, status 1,", add:
    > and so are a copy that would be written over the executable, `rig: error: the library copy 'out/shared.dll' would replace the program`, and an executable that would be written over a file the program links, a library's file or a `--link` file, `rig: error: the program would be written to 'lib/shared.dll', which is a file it links`, both before the top-level `#run`s run, status 1;
  - **9.3:**
    - after `:5582`: `| \`rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'\` | 7.9 |`;
    - after `:5607`: `| \`rig: error: the program would be written to 'lib/shared.dll', which is a file it links\` | 10.1 |` and `| \`rig: error: the library copy 'out/shared.dll' would replace the program\` | 10.1 |`.
  - **`modules/Compiler/README.md`:**
    - `:43`'s last sentence becomes "Its executable, PDB and copies can't replace what an earlier workspace wrote: `rig: error: workspace 'two': its library copy 'out/libshared.so' would replace the program of workspace 'one'`; the same library copied to one path twice is fine."
    - `:40` adds "Two workspaces can't write one output."
  - **`modules/Compiler/module.rig:46-47`:** the comment adds "; no two workspaces may write one".
  - The new paragraph is referred to by its bold name, not by a link, so no anchor is added. The PR's `docs.yml` run must still pass.

- [ ] **Step 7: Run everything on Windows, then commit, push, Linux**
  - Expected: `--self-test` OK; `unit-tests` all pass; `run-tests` `0 failed`, with the three new cases among the passes; `git status` shows only the files above.
  - Then:
    ```bash
    git add src/driver.cpp src/link.cpp src/link.h docs/rig-spec.md modules/Compiler tests/unit/test_driver.cpp tests/build/workspace_same_output tests/libraries/workspace_written_clash tests/libraries/copy_over_program
    git commit -m "Refuse a build's files replacing each other's"
    git push
    ```
  - Then the Linux block: all pass, `0 failed`. Check by hand once that in `.build/tests/build/workspace_same_output/` both `same` and `SAME` exist and run (Linux only), and that `y.pdb` is a program.

- [ ] **Step 8: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

## Questions for the maintainer

None.
