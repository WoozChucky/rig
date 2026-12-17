# bin/run-tests and bin/unit-tests in parallel: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #334. `bin/run-tests` (`tests/runner.cpp`) and `bin/unit-tests` (`tests/unit/unit.cpp`) run independent tests at the same time, `-j N` / `--jobs N` of them, by default as many as the machine has processors. They report the same tests, with the same names, in the same order, with the same `N passed, M failed` line and exit code as a serial run. Each test's lines are printed whole, never mixed with another's. `-j 1` is today's serial run, kept for debugging. CI's `linux` job's end-to-end step (159-166 s today) gets measurably faster, and the `release` and `without-libc6-dev` jobs with it. The job list is shaped so #332's `--only TEXT` becomes a small filter over it: every test is a job with its reported name, its group, and explicit dependencies on the setup jobs it needs.

**Architecture:**
- **Process runners safe on threads** (Task 1, `src/os_windows.cpp`, `src/os_linux.cpp`). Today `os_run_*` are safe one at a time only, as `lsp_os.h:17-31` says. They take `lsp_run_child`'s two fixes: on Windows a child inherits only its own three handles (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`); on Linux SIGPIPE is blocked on the writing thread alone and every child starts with SIGPIPE's default action. `os_last_error` becomes per thread. A Windows child run with a time limit also gets `SEM_NOGPFAULTERRORBOX` from its job, whatever the runner's own error mode has become (Fact 9).
- **Jobs** (Task 2, new `tests/jobs.h`, `tests/jobs.cpp`, shared by both runners). A `Job` is a test: its reported name, its group, a function, whether it runs *alone*, the *keys* it holds while it runs, and the earlier jobs it *needs*. `run_jobs` runs a list with N worker threads. It starts the lowest-numbered job that is ready, and prints each job's text whole, in list order, once it and every job before it have ended. An alone job waits until nothing runs, and nothing starts until it ends. With `-j 1` every job runs on the main thread, in order, as today.
- **The runner's tests as jobs** (Task 3). `main`'s 111 `report` calls and the group functions' loops become `add_*` functions that fill one `Job_List`. Each job gets an arena of its own, freed once its text is printed. Every job is still alone, so the output is byte for byte today's at any `-j`.
- **Into the pool, a few groups at a time** (Tasks 4-7):
  - tests/run compiled, interpreted and names, and tests/errors (Task 4);
  - the `rig check` and `rig lsp-check` sweeps and tests/debug (Task 5);
  - the spec's examples, the lsp sessions and indexes, tests/build, tests/test, tests/libraries, tests/bindings and tests/projects (Task 6);
  - the lock cases, with a per-job environment for the programs they start, and tests/network (Task 7).
  - The rest, about 260 one-off tests in `main` (Fact 12), stay alone.
- **`bin/unit-tests -j`** (Task 8). Each test file's chosen tests run in a process of their own, `bin/unit-tests --in-file FILE [FILTER]`, `-j` at a time. Their output is printed whole, in the files' registration order, and the counts are summed. `-j 1` runs in process, as today. The compiler's state is global, so threads inside one process are out (Fact 14).
- **Docs, timings, ten runs** (Task 9): CONTRIBUTING, `.vscode/tasks.json`, the PR's before-and-after times, ten consecutive CI runs.
- **Nine tasks**, each a commit run on both systems.

**Tech Stack:** C++ (unity builds), `lsp_os.h`'s `Lsp_Lock`, `lsp_thread_start` and `lsp_processor_count` (already in `src/all.cpp`, so in `bin/unit-tests`; the runner doesn't include them yet: Task 3 adds `lsp_os_windows.cpp` or `lsp_os_linux.cpp` to its includes), unit tests (`tests/unit/test_os.cpp`, new `tests/unit/test_jobs.cpp`), Markdown docs.

**Spec:**
- GitHub issue #334 (`gh issue view 334 </dev/null`), and #332 for the job list's shape (`gh issue view 332 </dev/null`).
- `CONTRIBUTING.md` "Tests" (`:96-129`), `tests/runner.cpp`'s header comment (`:1-898`), `tests/unit/unit.cpp`'s (`:1-25`).
- `src/lsp_os.h:9-31`, which explains the two hazards of `os_run_*` that Task 1 removes.

## Global Constraints

- **Base:** `main` at `ce84a7a1`. Every line number below was checked there.
  - Branch `issue/334-parallel-tests`, worktree `C:\dev\rig-wt\334` (WSL: `~/rig-wt/334`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-17-parallel-tests.md`.
- **Unchanged:**
  - Every test's name, its `PASS`/`FAIL`/`SKIP` line and failure text, their order, the summary line, the exit code, and the counts: at the base, 3677 passed and 4 skipped on Windows without Mesa and `RIG_NETWORK_TESTS`; 3655 passed and 6 skipped in WSL without raylib's libraries and `RIG_NETWORK_TESTS`.
  - What any test checks. No expectation file changes.
  - `rig` itself. The `os_*.cpp` changes keep every caller's results the same. The two behaviour changes, SIGPIPE's default in a child and `SEM_NOGPFAULTERRORBOX` for a child with a time limit, reach only test callers: `rig` calls `os_run` alone, with no limit (`src/link.cpp:276`), and gets SIGPIPE's default only where it had it already.
  - CI's workflow. The default `-j` is the runner's 4 processors (Decision 10); `ci.yml` needs no `-j`.
- **Repository rules:**
  - Comments follow the files' style: what the code does and why, edge cases included. `tests/jobs.h` opens with what it is for, as `src/lsp_os.h` does. The runner's header comment gains a paragraph on jobs.
  - C-style C++, no STL, no exceptions. Threads, locks and the processor count come from `lsp_os.h`.
- **Release notes:** a list in the PR body under `## Changed`:
  - `bin/run-tests` and `bin/unit-tests` run tests at the same time, as many as the machine has processors, or `-j N` (`--jobs N`). `-j 1` runs them one at a time, as before. The output, its order and the counts are the same (#334).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-334` on Windows, `~/rig-scratch/cache-334` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\334`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\334\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-334"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; .\bin\unit-tests.exe -j 1; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe; .\bin\run-tests.exe -j 1
    ```
    While working on a task, run its own unit tests first: `.\bin\unit-tests.exe jobs` (`unit.cpp:768`'s filter).
  - **Linux** (WSL, `~/rig-wt/334`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/334 issue/334-parallel-tests`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/334 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-334
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && bin/unit-tests -j 1
    RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests -j 1
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\334\deps\mesa-windows`. In WSL the window needs WSLg's display.
  - **The same output, checked.** From Task 3 on, each task's last step compares the run's `PASS`/`FAIL`/`SKIP` lines and summary with `-j 1`'s, and with `main`'s runner's (`C:\dev\rig\bin\run-tests.exe`, `~/rig/bin/run-tests`, built at the base), byte for byte, with `fc /b` or `cmp`. Two lines may differ on a machine and must be the same in all three runs: a `SKIP` whose reason names a path.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - The machine is short of memory: one build or one suite at a time, across both systems. Never two suites at once.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #334` and the `## Changed` list.
  - Label `tooling`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `ce84a7a1`, 2026-12-17)

The probes used a copy of the tree at `ce84a7a1` without `.git`, built debug on both systems. A prototype in that copy (not on the branch) ran every `run_directory` sweep and tests/debug on a pool of threads, the rest one at a time as today. It used Task 1's three fixes and Decision 4's arena rule. A small Python script ran each suite and sampled, every 200 ms, the summed working sets (Windows, the processes of a job object around the run) or resident sets (Linux, the processes of the run's session).

1. **How the runner runs today.**
   - `main` (`runner.cpp:16059-16399`) calls 111 `report`s and 15 group functions in one fixed order (169 is the whole file's count of lines with `report(`, its declaration, definition and the group functions' calls included), all on the main thread, with one arena, `a`, freed at the end.
   - `report` (`:7904-7913`) prints `PASS NAME`, or `FAIL NAME` and the reason indented on the next line, counts it, and flushes stdout.
   - `run_directory` (`:7919-7936`) is the sweep of a directory of programs: tests/run compiled, interpreted and names, tests/errors and its names, and the six `rig check` and `rig lsp-check` sweeps (`check_tests`, `:9346-9378`).
   - Seven places print a `SKIP` line themselves, bumping `*skipped`: `:9493`, `:10142`, `:10342`, `:10985`, `:11477`, `:15371`, `:16049`. One test can print a `SKIP` line and then its `PASS` line: a library case, or a raylib program, whose debugger is missing (`:10138-10145`, `:11473-11480`).
   - Its only argument is the `rig` to test (`:16098`). `bin/unit-tests` is always `bin/unit-tests` (`:16101`), from the root, whatever the `rig`.
2. **Where the time goes** (serial, debug builds, from the timed runs):

   | Group | Tests | Windows s | WSL s |
   |---|---|---|---|
   | tests/run compiled | 303 | 42.5 | 16.5 |
   | interpreted | 303 | 21.4 | 15.7 |
   | names (run, errors, tests/names, lines) | 532 | 13.3 | 5.3 |
   | tests/errors | 220 | 3.9 | 1.0 |
   | `rig check` (run, errors) | 523 | 22.4 | 7.4 |
   | `rig lsp-check`, trusted and untrusted | 1046 | 27.7 | 12.6 |
   | tests/debug | 31 | 8.6 | 6.7 |
   | the spec's examples | 158 | 15.2 | 5.4 |
   | tests/network | 7 | 14.2 | 5.4 |
   | the lock cases | 60 / 62 | 17.6 | 1.4 |
   | tests/libraries | 30 | 12.2 | 2.4 |
   | tests/build, tests/test, projects, bindings, lsp sessions, framing and index | 205 / 206 | 16.7 | 7.0 |
   | the one-off tests, raylib and the archives (Fact 12) | 263 / 240 | 19.7 | 4.5 |
   | **all** | 3681 / 3661 | **235.3** | **91.3** |

   The `run_directory` sweeps and tests/debug are 139.8 s of Windows' 235 s (59%) and 64.7 s of WSL's 91 s (71%). The slowest single tests: `interpreted tests/run/loop_aggregates` (7.2 s Windows), `tests/network/tcp` and `timeouts` (4.7 s, 4.6 s), `get_no_connection` (4.1 s, a connection refused on Windows).
3. **Windows' process runner leaks handles between threads.** `run_process` (`os_windows.cpp:761-918`) makes its pipes inheritable (`:777`) and starts the child with `bInheritHandles` TRUE and no handle list (`:836`). CreateProcessW then gives the child every inheritable handle of the process: another thread's pipe ends among them. That other child's output doesn't end until this one exits. `lsp_os_windows.cpp:225-310` already does it right: pipes made not inheritable, only the child's three ends made inheritable and listed in `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`. `lsp_child_eight_at_once` (`test_lsp_os.cpp:469-498`) is its test.
   - The runner starts three children itself, with `bInheritHandles` TRUE and no list: `fast_fail_code` (`runner.cpp:2878`), `rig_test_stopped_test` (`:8092`) and `rig_test_break_test` (`:8261`). Each also opens inheritable handles of its own (`NUL`, `out.txt`, `err.txt`). They stay alone (Decision 3), so no other thread's handles exist while they start.
4. **Linux's process runner changes SIGPIPE for the whole process.** `run_process` (`os_linux.cpp:507-680`) makes its pipes `O_CLOEXEC` (`:534-555`), which is right. But with input it ignores SIGPIPE for the whole process while writing and puts it back after (`:586-594`, `:649`), and its comment says "os_run_with_input shouldn't run in two threads at once" (`:589`). Two threads would each put back what the other set. `lsp_os_linux.cpp:299-320` blocks SIGPIPE on the writing thread alone and takes a pending one with `sigtimedwait`. `lsp_os_linux.cpp:268-283` starts each child with SIGPIPE's default action (`POSIX_SPAWN_SETSIGDEF`) and no signal blocked (`POSIX_SPAWN_SETSIGMASK`). `os_linux.cpp:559-566` does neither, so a child inherits an ignored SIGPIPE.
5. **`os_last_error` is one for the process** (`os_windows.cpp:16`, `os_linux.cpp:23`), behind `os_error_message`. A thread's message can be another thread's reason (`lsp_os.h:30-31`).
6. **What the tests share on disk.**
   - **rig writes in the directory it runs in.** `rig build X/NAME.rig` writes `.build/NAME.obj` or `.o` there (`driver.cpp:42-45`, `:854-858`). `driver.cpp:112-116` says "at the same time, one could link the other's object". Dynamic libraries' import libraries go to `.build/imports/I-STEM.lib` (`link_windows.cpp:51`) and Linux's copies to `.build/libs/K` (`link.h:107-112`), numbered by the library's place on the line. `rig test X/NAME.rig` writes `.build/NAME-test` (`driver.cpp:2021`).
   - **The sweeps run rig from the root.** tests/run compiled (`run_test`, `:1632-1663`) builds `tests/run/NAME.rig -o .build/tests/NAME[.exe]`, writing `.build/NAME.obj` in the root. tests/errors (`error_test`, `:3923-3958`) removes `.build/tests/NAME[.exe]` and `.build/NAME.obj` first and fails if either is there after (`:3929-3931`, `:3950-3951`). The check sweeps remove `.build/NAME.obj` and fail if it, or `NAME[.exe]` in the root, appears (`check_both_ways`, `:8463-8487`; `check_wrote`, `:8445-8451`; `lsp_index_check`, `:8644-8658`). tests/debug builds into `.build/tests/NAME[.exe]` (`:16026`), the same path as tests/run's program of that name.
   - **Names in common:** 26 names are in two of tests/run (303), tests/errors (220) and tests/debug (31). Examples: `defer`, `enums` and `switch` in run and debug; `basic_table_keys` and `modify_structs` in run and errors.
   - **Per-test directories, rig run inside:** tests/build (`.build/tests/build/NAME`, `:4264-4290`), tests/test (`.build/tests/test/NAME`, `:4363-4380`), tests/libraries (`.build/tests/libraries/NAME`, `:10068`), tests/bindings (`.build/tests/bindings/NAME`, `:10211-10221`), the spec's examples (`.build/tests/spec/LINE`, `:15657-15695`), the lock cases (`.build/tests/lock/CASE`, `lock_case_start`, `:12515-12526`).
   - **The interpreted run's C** goes to `.build/tests/NAME_c_library.obj` and `NAME_c.dll` or `libNAME_c.so`, the compiled run's to `NAME_c.obj` (`build_test_c`, `:1549-1575`): distinct.
   - **The programs write files themselves.** tests/run programs run from the root, compiled and interpreted alike, and several write fixed paths under `.build/tests/` (none in a `#run`): `basic_file` (`basic_file_*.txt`, `basic_file_empty_dir`), `basic_file_utf8` (`café_日本/`), `basic_directory` (`basic_directory_dir/`), `basic_libc` (`basic_libc.bin`), `basic_command_output` (`basic_command_output.txt`, `basic_command_日本.txt`). The compiled and interpreted runs of one program write the same files, so they mustn't overlap (Decision 5).
   - **Shared by a group:** build programs of tests/errors (`build_*.rig`) all empty `tests/errors/.build` and fail if it appears (`:3932-3935`, `:3952-3954`). `tests/run/system_library.rig` links `#system_library`s from the root, so writes `.build/imports` there, as every `tests/network` program does on Windows (`modules/Network/system_windows.rig:62`, `ws2_32`).
   - **tests/projects' programs** are built from the root as tests/run's are (`project_tests`, `:9509-9545`): `.build/NAME.obj` with NAME the program's file name, `main` or others, shared across projects and with tests/run's names.
7. **Ordering dependencies.**
   - `pack_test_archives` (`:12442`) must come before the lock cases, the projects with a `fetch.out`, and any spec example whose lock names the archives (`main`'s comment, `:16121-16122`). It also fills `bad_archives` (`:12286`, `:12301`), which `fetch_refuses_bad_archives_test` reads (`:12729-12743`).
   - A project's `rig fetch` test (`project_fetch_test`) comes before its programs (`:9524-9527`).
   - `lsp_index_untrusted_test` reads what the trusted test of the same program put in `lsp_index_trusted` (`:8525`, `:8671`, `:8715`), or runs the trusted check again when it isn't there.
   - Two memoised builds are kept in function statics for the whole run: `fltused_object` (`:1469-1487`, every interpreted run with C on Windows) and `gs_program` (`:2173-2186`). Their strings are in the first caller's arena.
   - The library cache (`src/cache.h:27-37`) is safe for rigs fetching at once: a tree is written into its own temporary directory and renamed into place, and a rename that finds the tree there already counts as done.
8. **The environment.** At its start `main` sets the `RIG_BASIC_TEST*` variables and, on Linux, `LIBC_FATAL_STDERR_` (`:16080-16095`), and `RIG_CACHE` (`:16117`). These are before any test, and every program inherits them. Then tests change it while they run, through `variable_set` (`:1213-1223`) or `SetEnvironmentVariableW`:
   - `gs_program`: `CL` and `_CL_` unset around clang-cl (`:2813-2821`);
   - `command_input_test`: `LINE` unset on Windows (`:4803-4805`, `:4844`);
   - `comspec_test`: `COMSPEC`, four values (`:4890-4927`);
   - `no_libclang_test`: `PATH` on Windows, `LD_LIBRARY_PATH` on Linux (`:5561-5571`);
   - `raylib_tests`: `GALLIUM_DRIVER`, `MESA_SHADER_CACHE_DISABLE`, and on Linux `LIBGL_ALWAYS_SOFTWARE` and `__GLX_VENDOR_LIBRARY_NAME`, set and never put back (`:11438-11442`);
   - every lock case: `RIG_CACHE` to its own cache (`lock_case_start`, `:12524`), put back after each (`lock_tests`, `:15365`, `:15377`);
   - `cache_variables_unset` (`:13017-13028`): `RIG_CACHE` and `LOCALAPPDATA`, or `XDG_CACHE_HOME` and `HOME`, for three cases;
   - `fetch_with_a_relative_cache_test`: `RIG_CACHE=cache` (`:13969`);
   - `network_untrusted_ca_test`: `SSL_CERT_FILE` (`:15262-15268`).
9. **Windows' error mode changes while threads run.** `main` sets `SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX`, 0x3 (`:16064`), which every child inherits, so a crash ends the child at once and Windows Error Reporting stays out.
   - In the prototype's `-j 2` and default runs the process's mode was 0x8001 (`SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX`) within half a second of the first pool. Some call inside Windows saves and restores the process's mode, and two threads doing so at once leave the other's value. An 8-thread probe of CreateProcessW (with and without a job and a handle list), CreateFileW, GetFileAttributesW, LoadLibraryW, SearchPathW and DeleteFileW each left 0x3, so the call isn't known.
   - From then on every crashing child went through Windows Error Reporting. The 10 smashed-cookie scenarios (`:16154-16161`), each a few runs of `gs.exe`, took 4.0-5.4 s each instead of 0.15-0.2 s; `c_stack_overflow_test` 4.4 s instead of 0.1. The one-off tests took 86.5 s instead of 36 s. Serial runs logged no report at all.
   - A check in the prototype's `report` caught the mode at 0x8001 once in a serial stretch of a `-j 2` run too, put back to 0x3 37 ms later: some Windows call sets it for a moment and restores it. Two threads in such calls at once can each restore the other's moment.
   - With the prototype's fix, `JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION` on each timed child's job and the mode put back before the serial tests, no report was logged and the default run took 112.7 s.
10. **Other state the runner shares across tests.**
    - `lsp_index_trusted` (`:8525`), a `Table` written and read by the lsp-check sweeps.
    - `setrlimit(RLIMIT_CORE)`, the process's own, lowered and put back around a run in `c_stack_cookie_test` (`:3512-3520`) and `c_stack_overflow_test` (`:3689-3697`).
    - `lsp_editor_gone_test` (`:6442-6518`, Linux): `pipe()` without `O_CLOEXEC` and `fork`, and SIGPIPE ignored for the whole process around its write (`:6475-6483`). Its child sets SIGPIPE's default itself (`signal(SIGPIPE, SIG_DFL)`) before `execl`.
    - On Linux `rig_test_stopped_test` starts rig itself with `posix_spawn` (`:8108-8120`), with `POSIX_SPAWN_SETPGROUP` alone: rig inherits the runner's SIGPIPE action and signal mask.
    - `rig_test_stopped_test` (`:8068-8184`) ends rig, and on failure the test program, by process id (`end_all`, `:8099-8106` and `:8131-8136`), and polls `os_process_alive(program)` (`:8161-8162`). Windows reuses ids quickly, so under load another test's process could take the number.
    - `rig_test_break_test` (`:8223-8290`, Windows) runs rig in a console of its own (`CREATE_NEW_CONSOLE`, `:8261`); the Ctrl+Break it sends reaches only that console.
    - `interrupted_read_test` (Linux) raises SIGALRM in its own program only.
    - tests/network (`:8003-8027`) binds ports 0 on the loopback (`tests/network/poll.rig:79-86`), so no fixed port. They check times: at least 50-450 ms waited, and at most 1-6 s (`timeouts.rig:216-400`, `poll.rig:342-719`).
    - The raylib window opens on the one X display `xvfb-run` gives CI.
    - Debugger tests run gdb or cdb on a built program, within `TIMEOUT`, 60 s (`:934`). In the prototype all 31 passed at `-j 2`, 4 and 24 on Windows.
11. **Memory and time of the prototype.** Only the sweeps and tests/debug were in the pool; the rest ran one at a time.

    | Run | Windows wall | Windows peak | WSL wall | WSL peak |
    |---|---|---|---|---|
    | `main`, serial | 244.0 s | n/a | 91.3 s | 223 MiB |
    | `-j 1` | 235.3 s | 194 MiB | 89.8 s | 223 MiB |
    | `-j 2` | 162.8 s | 183 MiB | 59.2 s | 226 MiB |
    | `-j 4` | 134.4 s | 310 MiB | 45.6 s | 375 MiB |
    | default (24) | 112.7 s | 1272 MiB | 36.3 s | 1927 MiB |

    Every run passed every test. The Windows runs at `-j 2`, 4 and 24 have Fact 9's fix; without it they took 212.6 s, 185.6 s and 160.8 s. Moving the remaining groups (Tasks 6-7) takes the most from Windows' default run: the lock cases' 17.6 s and the spec's 15.2 s are still serial in it.

    "Peak" is the most memory the run's processes held at once, sampled every 200 ms: the sum of their working sets on Windows, of their resident sets in WSL, which counts the pages they share (LLVM's code in each rig) once per process, so overstates. Windows' peak *committed* memory is 5-8 GB at every `-j`, `-j 1` included: one test reserves and commits a large region, which costs no RAM. The most processes alive at once were 6 at `-j 1` and 48 at 24.
12. **The one-off tests.** About 260 `report` calls in `main` and in `check_tests`' tail, `raylib_tests` and others. Many build from the root files whose names collide with the sweeps' (`hello_report_test` builds `tests/run/hello.rig` by way of `report_test`, `:7675-7676`, as `run_test` does), change the environment (Fact 8), or use process-wide state (Fact 10). Auditing each costs more than it gives: they take 18.6 s on Windows and 4.5 s in WSL, alone.
13. **The unit-test runner** (`tests/unit/unit.cpp`):
    - Tests register by `TEST` (`test.h:31-34`) in a static array (`unit.cpp:38-51`), in the order the files are included (`:870-917`), each with its `__FILE__`.
    - `run_tests` (`:764-781`) runs every test whose name or file contains the filter, on the compiler's stack (`os_run_on_stack`, `:848`). It prints `SKIP NAME: WHY` and `FAIL NAME` on stdout. A failing check's text goes to stderr as it fails (`test_fail`, `:54-57`).
    - The harness's state is global: `current_test_failed`, `current_test_skip` (`:46-47`).
    - Its 1999 tests on Windows (1975 on Linux) in 40 files took 79.7 s here on Windows, the one process holding up to 2673 MiB, and 39.0 s in WSL (2113 MiB); CI's `linux` job 49-51 s.
14. **The compiler's state is global, so unit tests can't share a process.** `test_net.cpp`'s gate must still be closed when `network_refused_unless_permitted` runs (`unit.cpp:874-876`). `test_os.cpp` saves and restores environment variables (`variable_save`). The interpreter, the checker and LLVM keep statics. Tests that start children use the same `os_run_*` as the runner.
    - Run each file in a process of its own. A Python prototype ran `bin/unit-tests FILE.cpp` for each file (the filter matching that file alone), N at a time, and summed the counts: the same counts at every `-j`, every test passing.

      | Run | Windows wall | Windows peak | WSL wall | WSL peak |
      |---|---|---|---|---|
      | today, one process | 79.7 s | 2673 MiB | 39.0 s | 2113 MiB |
      | a process a file, 1 at a time | 58.8 s | 1894 MiB | 37.7 s | 1476 MiB |
      | 2 at a time | 30.3 s | 2108 MiB | 20.8 s | 1616 MiB |
      | 4 at a time | 21.4 s | 2377 MiB | 16.5 s | 1822 MiB |
      | 24 at a time | 13.9 s | 3086 MiB | 12.7 s | 1861 MiB |

    - The slowest file, `test_lsp_os.cpp` (12.6 s, mostly children it waits for), bounds the wall time. The biggest, by its process's peak resident set in WSL: `test_ir.cpp` 1465 MiB, `test_lsp_programs.cpp` 584 MiB, `test_llvm.cpp` 417 MiB, `test_parser.cpp` 402 MiB, `test_checker.cpp` 372 MiB; every other file under 60 MiB. The four biggest at once are 2.8 GiB, under CI's 4 GiB, and less than today's one process holds on Windows.
    - Files share `.build/tests/lsp/` (`test_lsp.cpp:452-580`, `test_lsp_programs.cpp:3`) and `.build/tests/` itself, each test under its own subdirectory name; `.build/no-such-program` is never made.
    - No file needs another file's tests to have run: `test_driver.cpp:9-10`'s "after test_library.cpp" and `test_bindings_clang.cpp`'s are about helpers compiled earlier, not files written.
15. **CI** (`.github/workflows/ci.yml`): `linux` and `release` run `bin/unit-tests --self-test && bin/unit-tests` and `xvfb-run -a ... bin/run-tests`; `without-libc6-dev` runs both inside `debian:stable-slim` on the same 4-processor runner. Each runner has 4 CPUs and 4 GiB. The two runs on `main` at `98b3fd43` and `ce84a7a1` took, in seconds: `linux` unit tests 49 and 51, end-to-end 166 and 159; `release` 37 and 38, 116 and 106; `without-libc6-dev`'s one step, both suites, 200 and 198.

## Decisions

1. **A job** (`tests/jobs.h`):
   - `name`: the name its `PASS`/`FAIL` line shows, which #332's `--only` will match. A job that prints only a `SKIP` line has the name it would pass under.
   - `group`: a constant string, the group the README and #332's summary can name: `archives`, `tests/run`, `interpreted`, `names`, `tests/errors`, `rig check`, `rig lsp-check`, `tests/debug`, `spec`, `lsp`, `tests/build`, `tests/test`, `tests/libraries`, `tests/bindings`, `tests/projects`, `lock`, `tests/network`, `raylib`, `one-off`.
   - `run(Job *job, Arena *a)`: runs the test and fills `job->text` and the counts, with `data` and `number` its own.
   - `alone`: runs with nothing else running (Decision 3). True unless the job is moved into the pool.
   - `keys`: up to four strings; no two running jobs hold the same key (Decision 5).
   - `needs`: earlier jobs, by index, that must have ended before it starts: setup jobs and the trusted check before the untrusted one. A need is always earlier in the list, so `-j 1`'s order satisfies it.
   - **What it prints and counts.** `text`, every line it prints (a `SKIP` line, then a `PASS` or a `FAIL` and its reason), and `passed`, `failed`, `skipped`, what it adds to the counts. The runner's `job_report(job, why)` writes today's `report` lines; `job_skip(job, text)` today's `SKIP` line.
2. **Scheduling** (`run_jobs`):
   - `-j N` starts N worker threads (`lsp_thread_start`), at most the number of jobs. Under `Lsp_Lock`, a worker takes the lowest-numbered job not started that is ready, runs it with no lock held, and records its end.
   - **Ready:** its needs have ended; no running job holds one of its keys; no alone job runs; and, if it is alone, nothing runs.
   - **Barrier:** a worker never takes a job past the first alone job not started. So an alone job runs when everything before it has ended, and nothing after it starts before it ends.
   - **Printing** is the main thread's. It waits for job 0, prints its text whole, flushes stdout, frees its arena, then job 1, and so on. A job's text is printed only once every job before it has been, so the output is the list's order whatever the order of ends.
   - **The end.** `run_jobs` returns once every job is printed and every worker has left the lock, so nothing touches the list after.
   - **`-j 1`** makes no thread: each job runs on the main thread, in order, and is printed as it ends. That is today's run, with today's stack and today's thread for the debugger loop in `fast_fail_code`.
3. **Alone by default.** A job is alone unless a task moves it into the pool after an audit. Alone, it may do what today's tests do: set the environment, change process limits, start children with inherited handles, end processes by id.
   - `variable_set` asserts (`RIG_ASSERT`) that the job running on its thread is alone, until Task 7 makes it per job.
   - Alone stay: the one-off tests (Fact 12), raylib (one display, Mesa's variables), `rig test, stopped` and Ctrl+Break, the stack-cookie and `setrlimit` tests, `lsp_editor_gone_test`, the lsp framing cases, `tests/names`, and `tests/archives` (a setup job).
4. **Arenas.** Each job runs in an arena of its own, freed once its text is printed, so a run's memory doesn't grow with its tests as today's one arena does. What a job leaves for others is copied into the runner's arena, `runner_arena`, under `runner_lock`: `lsp_index_trusted`'s entries, `fltused_object`'s and `gs_program`'s results (each built once, under the lock), and `bad_archives`. The prototype crashed (0xC0000005) when `lsp_index_trusted` held strings of a freed job arena.
5. **Keys** for what rig writes in the root (Fact 6):
   - `object:NAME`, NAME the main file's name without `.rig`: held by every job that runs rig on a file named NAME from the root, uses `.build/tests/NAME`, or runs tests/run's program NAME. That is tests/run compiled and interpreted, tests/errors, tests/debug, `rig check`, `rig lsp-check` and tests/projects' programs. The interpreted run builds nothing there, but the program it runs writes what the compiled run's writes (Fact 6, "The programs write files themselves"). Names runs write nothing and hold none.
   - `object:NAME-test` for `rig test` of NAME from the root: tests/network.
   - `root-libraries`: a job that links a dynamic library from the root: `tests/run/system_library`, and tests/network on Windows.
   - `tests/errors/.build`: tests/errors' `build_*` programs.
   - `tests/network`: the network tests hold it too, so they run one at a time (Decision 9).
   - A key is a short string; equal keys exclude. A job that needs several holds several.
6. **Thread-safe process runners** (Task 1, Facts 3-5):
   - **Windows:** `run_process` makes its pipes and `NUL` not inheritable, makes the child's ends inheritable after, and names exactly those, two or three, in a `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, with `EXTENDED_STARTUPINFO_PRESENT`, as `lsp_run_child` does.
   - **Its job** (made when `seconds > 0`) gets `JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION`, which sets `SEM_NOGPFAULTERRORBOX` in every process of the job, whatever the caller's mode (Fact 9). Only tests pass a time limit: `rig`'s own `os_run` has none.
   - **The runner's mode back.** `run_jobs`' caller hook puts the runner's mode back (`SetErrorMode(0x3)`) before each alone job, when nothing else runs, for the alone jobs' own `CreateProcessW` calls (Fact 3).
   - **Linux:** `run_process` starts the child with SIGPIPE's default and no signal blocked (`POSIX_SPAWN_SETSIGDEF`, `POSIX_SPAWN_SETSIGMASK`). It blocks SIGPIPE on the calling thread while it writes input, takes a pending one with `sigtimedwait`, and puts the mask back, as `lsp_run_child` does. The whole-process `sigaction` goes.
   - **Both:** `os_last_error` is `thread_local`.
   - **Comments.** `os.h`'s runners' comment says they may run on several threads at once. `lsp_os.h:9-31` keeps why `lsp_run_child` exists (a stop, a capped stderr) and drops the two hazards, now gone.
7. **The runner's own Linux children.** `lsp_editor_gone_test` uses `pipe2(..., O_CLOEXEC)` (its child's `dup2`s clear the flag on its own copies). The runner ignores SIGPIPE for the whole process from `main`'s start, before any thread, so that test's write and any other in the runner fail with EPIPE. Its save and restore go. Every child still starts with the default: `os_run_*`'s by Decision 6, `lsp_editor_gone_test`'s by its own `signal(SIGPIPE, SIG_DFL)`, and `rig_test_stopped_test`'s `posix_spawn` (`:8108-8120`, Fact 10) gains `POSIX_SPAWN_SETSIGDEF` for SIGPIPE and `POSIX_SPAWN_SETSIGMASK` with no signal, as `lsp_run_child` has, or rig would start with SIGPIPE ignored.
8. **Debugger tests in the pool.** They passed at `-j 2`, 4 and 24 in the prototype on Windows. They run in the pool with their `object:NAME` keys. Task 9's ten runs, and twenty at twice the processors (`-j 48`) in WSL with gdb, check that they stay stable. If one fails there, tests/debug takes the key `debugger` too, one at a time, and the plan's Fact 11 table gains the cost.
9. **tests/network in the pool, one at a time.** They time waits with bounds of 1-6 s. Holding the `tests/network` key, one runs at a time beside the rest of the pool, which keeps them from competing with each other for the loopback. The network lock cases (`network_*`, github.com) hold it too.
10. **The default `-j`** is `lsp_processor_count()`: 4 on CI's runners, 24 here.
    - **Memory.** It isn't capped, and CI needs nothing more. End-to-end at `-j 4` the run's peak was 310 MiB on Windows and 375 MiB in WSL, a fraction of CI's 4 GiB (the repository is public, and GitHub's standard Linux runner for a public repository has 16 GB). 24 at once on this machine held 1272 MiB on Windows and 1927 MiB in WSL.
    - **Unit tests** at `-j 4` peaked at 2377 MiB on Windows and 1822 MiB in WSL, below today's single process on Windows (2673 MiB); the worst four files at once would be 2.8 GiB (Fact 14).
    - **Running both suites at once** is what ran this machine out of memory before; `-j` doesn't change that, and CONTRIBUTING says to run them one after the other.
    - **Options.** `-j N` and `--jobs N`, N from 1 to 1024. Anything else is refused, with `bin/run-tests: -j needs a number from 1 to 1024, not 'X'` (or `--jobs`) on stderr and exit 2, as an unknown option: `bin/run-tests: unknown option '-x'`. The `rig` path stays the one argument that isn't an option.
    - Nothing new is printed: the first line is still the first test's.
11. **`bin/unit-tests -j`** (Task 8, Facts 13-14):
    - With `-j 1`, or when one file is chosen, everything runs in process, as today.
    - **Otherwise** each file with chosen tests, in registration order, is a job: `bin/unit-tests --in-file FILE [FILTER]`, run with `os_run_merged` (its stdout and stderr in one pipe, in the order written). `FILE` is the `__FILE__` the tests carry. That run's `run_tests` takes only tests from FILE that match FILTER and ends with `in-file: P passed, F failed, S skipped`. The job prints the child's output without that line, whole, and adds the counts. A child that exits otherwise (a crash, a time limit of 600 s) is a failure of its file: `FAIL FILE: bin/unit-tests --in-file exited with STATUS`, its output before it.
      - *Deviation (Task 8):* the line says which of three ways it ended. Counts its exit status disagrees with: `FAIL FILE: bin/unit-tests --in-file exited with STATUS`. No counts (a crash, an early exit): the same, then `, without its counts`. The time limit, which leaves no status of the child's own: `FAIL FILE: bin/unit-tests --in-file took longer than 600 seconds`. STATUS is the exit code in decimal, or on Windows, outside 0-255, in hex (`0xC0000005`).
    - **The output.** The same `SKIP` and `FAIL` lines and summary. A failing check's text, today on stderr, comes on stdout just before its `FAIL` line, as a terminal shows them today.
    - No file holds a key; none is alone. `--self-test`, `--interpret`, `--names` and the helper modes are unchanged.
    - Files start in registration order. `test_lsp_os.cpp`, the slowest, starts late at `-j 4`, which costs ~4 s in WSL (16.5 s against its 12.6 s floor); not worth a second order.
12. **The proof of stability.** Task 9:
    - ten consecutive default runs of both suites in WSL with `RIG_DEBUGGER_TESTS=required` and `RIG_NETWORK_TESTS=required`, and three on Windows;
    - twenty runs of `bin/run-tests -j 48` in WSL, twice the processors, as load;
    - then the PR's `linux` job run ten times on CI's runner (`gh run rerun RUN --job JOB`), each passing. CI's workflow doesn't change for it.

## Review Focus

1. **The scheduler** (Decision 2): no job starts before its needs end, two jobs with a key never overlap, an alone job never overlaps another, nothing starts past an unstarted alone job. Output is in list order, each job's text whole. `run_jobs` returns only after every worker has left. Pinned by Task 2's tests.
2. **Freed memory read** (Decision 4): nothing a job leaves for another points into its arena. Check every static and global the runner writes after `main`'s setup: `lsp_index_trusted`, `bad_archives`, the two memos.
3. **Keys complete** (Decision 5): every pool job that runs rig from the root holds its object key. `grep` each moved test's commands for a root `rig build`/`rig test`/`rig check` and match it to a key.
4. **Windows handles** (Decision 6): a child gets exactly its own ends; a merged run lists two, not the stderr pipe's; every early return frees the attribute list.
5. **SIGPIPE** (Decisions 6-7): no `sigaction(SIGPIPE, ...)` in `os_linux.cpp`'s runners; the pending signal is taken before the mask is put back; `lsp_editor_gone_test`'s child still starts with the default.
6. **Same output**: Task 3-7's byte-for-byte comparisons, on both systems, at `-j 1` and the default.

---

### Task 1: os_run_* safe on several threads at once

**Files:**
- Modify `src/os_windows.cpp`: `os_last_error` (`:16`); `run_process` (`:761-920`).
- Modify `src/os_linux.cpp`: `os_last_error` (`:23`); `run_process` (`:507-685`).
- Modify `src/os.h`: the runners' comment (`:200-296`), `os_error_message`'s (`:297-298`).
- Modify `src/lsp_os.h:9-31`.
- Modify `tests/unit/test_os.cpp`; `tests/unit/unit.cpp`: a helper mode `--error-mode` (Windows) that prints its process's `GetErrorMode()` as `0x%x\n`, listed in the helper modes' comment.

**Interfaces:** none new. Behaviour per Decision 6.

- [ ] **Step 1: Write the failing tests** (`test_os.cpp`, after `os_run_reports_missing_program`, `:526`):
  - `os_run_eight_at_once`: eight threads (`lsp_thread_start`) each run, at once, one of: `unit-tests --sleep 3` with `os_run_for(..., 30, ...)`, or `--echo-stdin` with `os_run_with_input(..., "hello")`, seven of those. Each echo run returns in under 2000 ms with `hello` on stdout. As `lsp_child_eight_at_once`, the checks are made on the test's thread after all end, and five rounds run, so a leak shows. Fails on Windows today (Fact 3).
  - `os_run_with_input_on_threads` (Linux): with SIGPIPE's default in the process, four threads each give 8 MiB to `unit-tests --fail-with 3`, which never reads it. Each gets exit 3 and `oops\n` on stderr, and the process lives. Today one thread can put back SIGPIPE's default while another writes, so this fails now and then: twenty rounds.
  - `os_run_gives_sigpipe_back` (Linux): with SIGPIPE ignored and blocked on the calling thread, `os_run_for` of `unit-tests --lsp-child signals` prints `SIGPIPE not blocked, default\n` (`unit.cpp:420`). Fails today (`ignored`).
  - `os_error_message_is_the_threads_own`: a thread fails `os_read_file` of `.build/tests/no-such-dir/x` and waits; the test's thread then fails `os_make_directory` of a path under a file (`.build/tests/thread_error/file/sub`); the thread's `os_error_message` is still the missing file's reason, and the test thread's the other. Fails today.
  - `os_run_for_child_has_no_error_reporting` (Windows): with this process's mode set to 0 and put back after, `os_run_for(..., 30, ...)` of `unit-tests --error-mode` prints a mode with `SEM_NOGPFAULTERRORBOX` (2) set. Fails today (`0x0`).
- [ ] **Step 2: Run them to see them fail** (`.\bin\unit-tests.exe os_run`, `bin/unit-tests os_run`).
- [ ] **Step 3: Write it** (Decision 6). Every early return in Windows' `run_process` frees the attribute list (`DeleteProcThreadAttributeList`) and closes what it opened, as today's do.
- [ ] **Step 4: Both hosts' full commands** (the base's suites, no `-j` yet). Commit `Make os_run_* safe to call from several threads at once`, push, Linux.

---

### Task 2: Jobs and the scheduler

**Files:**
- Create `tests/jobs.h`, `tests/jobs.cpp`.
- Modify `tests/unit/unit.cpp`: `#include "../jobs.cpp"` after `test.h` (`:27`); `#include "test_jobs.cpp"` after `test_lsp_check.cpp` (`:917`).
- Create `tests/unit/test_jobs.cpp`.

**Interfaces** (`tests/jobs.h`, its header saying what a job is, Decisions 1-2, and that both runners use it):
- `struct Job { String name; const char *group; void (*run)(Job *job, Arena *a); const void *data; s64 number; bool alone; String keys[4]; s32 key_count; Array<s64> needs; Array<u8> text; s64 passed, failed, skipped; };` plus the scheduler's own fields (`started`, `ended`, `printed`), which only it touches.
- `struct Job_List { Array<Job> jobs; };`
- `s64 job_add(Job_List *list, String name, const char *group, void (*run)(Job *, Arena *), const void *data = nullptr, s64 number = 0);` gives the new job's index; alone by default.
- `void job_in_pool(Job_List *, s64 job);`, `void job_hold(Job_List *, s64 job, String key);` (asserts at most four), `void job_need(Job_List *, s64 job, s64 needed);` (asserts `needed < job`).
- `void job_print(Job *job, const char *format, ...);` appends to `text`.
- `struct Job_Counts { s64 passed, failed, skipped; };`
- `Job_Counts run_jobs(Job_List *list, s32 workers, FILE *out, void (*before_alone)(void *context), void (*printed)(const Job *job, void *context), void *context);`
  - `out` is where each job's text is written and flushed: `stdout` for both runners; null writes nothing (the unit tests, which read each job's text in `printed`, so `bin/unit-tests`' own output stays its `SKIP`/`FAIL` lines and summary).
  - `printed` is called on the main thread, in list order, after the job's text is written to `out` and flushed, before the job's text and arena are freed. `before_alone` (may be null) is called on the thread that runs an alone job, before it, with nothing else running.
- `const Job *job_running();`: the job on this thread, or null (thread-local).
- `bool jobs_option(Arena *a, Array<String> args, s64 *i, s32 *jobs, String *why);`: at `args[*i]`, `-j N` or `--jobs N`. True and `*i` past it when it is one, with `*why` set, in `a`, when N is wrong: Decision 10's message without the program's name (`-j needs a number from 1 to 1024, not 'X'`, or `--jobs`), which the caller puts after `bin/run-tests: ` or `bin/unit-tests: `. False, `*why` empty, when `args[*i]` is neither.
- `void job_list_free(Job_List *);`

- [ ] **Step 1: Write the failing tests** (`test_jobs.cpp`). Each job records, under a lock of the test's, its start and end (`lsp_milliseconds`) and how many jobs ran at its start. Jobs sleep with `pause_for` (`test_lsp_os.cpp:38-46`, moved to `helpers.cpp`, which `unit.cpp` includes before `test_lsp_os.cpp` and `test_lsp_checks.cpp`, its other users). Each runs `run_jobs` with `out` null. The checks run on the test's thread after `run_jobs` returns:
  - `jobs_print_in_order`: 8 pool jobs, job k sleeping `(8 - k) * 30` ms and printing `k\n`, 4 workers. `printed` sees 0 to 7 in order, and their texts, joined in that order, are `0\n1\n...7\n`; at some moment more than one ran, never more than 4.
  - `jobs_one_worker_is_serial`: the same with 1 worker: starts in list order, never two at once, every job on the main thread (`job_running()` checked in it).
  - `jobs_alone_runs_alone`: `[p, p, A, p, p]`, A alone, 4 workers: A starts after both earlier ones end, nothing overlaps A, both later ones start after A ends. `before_alone` ran once, on A's thread, just before it.
  - `jobs_keys_exclude`: 4 pool jobs of 100 ms, jobs 0 and 2 holding `object:x`, 1 and 3 `object:y`, 4 workers: 0 and 2 never overlap, 1 and 3 never overlap, 0 and 1 overlap.
  - `jobs_need_waits`: job 0 of 200 ms, jobs 1-3 of 20 ms, job 3 needing 0, 4 workers: 3 starts after 0 ends; 1 and 2 end before 0 does.
  - `jobs_counts_summed`: a pass, a fail, a skip and a job printing a skip then a pass: counts 2, 1, 2.
  - `jobs_option`: `-j 4` → 4; `--jobs 1` → 1, each true with `*i` past N and no `*why`; `-j 0`, `-j x`, `-j 1025` and `-j` last → true with the message in `*why`; `-x` and a filter word → false, `*i` and `*why` untouched.
- [ ] **Step 2: Run them to see them fail** (`bin/unit-tests jobs`: they don't compile).
- [ ] **Step 3: Write `tests/jobs.*`** (Decision 2). The workers wait on `Lsp_Lock` for a ready job or the end; the main thread waits for the next job to print.
- [ ] **Step 4: Both hosts' full commands.** Commit `Add a job list that runs tests at once and prints them in order`, push, Linux.

---

### Task 3: The runner's tests as jobs, every one alone

**Files:**
- Modify `tests/runner.cpp`:
  - includes (`:900-917`): `../src/lsp_os_windows.cpp` or `../src/lsp_os_linux.cpp` (each after its `os_*.cpp`, whose static helpers it calls), then `"jobs.cpp"` (beside `runner.cpp` in `tests/`);
  - `report` (`:7904-7913`) becomes `job_report(Job *, String why)`, writing the same lines into the job; the seven `SKIP` printfs (Fact 1) become `job_skip`;
  - `run_directory` (`:7919-7936`), each group function (`:6300`, `:7460`, `:7940`, `:7958`, `:8003`, `:8838`, `:9346`, `:9509`, `:10158`, `:10331`, `:11437`, `:15285`, `:15766`, `:16037`) and `main`'s list (`:16123-16394`) become `add_*` functions filling one `Job_List`, in today's order; a directory that can't be listed becomes one job failing with today's `can't list it` text;
  - setup a group does before its loop (`os_make_directory(".build/tests/build")`, `:7947`; `.build/tests/test`, `:7964`; `CHECK_DIR`, `:9347-9351`; `.build/tests/projects`, `:9516`; `.build/tests/lock`, `:15362`; `SPEC_DIR`, `:15778`) is done by the `add_*` function, before any job runs, as now before the group's first test;
  - `runner_arena` and `runner_lock`; `lsp_index_trusted`, `bad_archives`, `fltused_object` and `gs_program` per Decision 4;
  - `variable_set` (`:1213`): `RIG_ASSERT(!job_running() || job_running()->alone)`;
  - `main`: options (Decision 10), `run_jobs` with `before_alone` putting back the Windows error mode, the summary from its counts;
  - the header comment: a paragraph on jobs, `-j`, alone, keys and needs.
- Modify `CONTRIBUTING.md` only in Task 9.

- [ ] **Step 1: The conversion.** Each `report(NAME, TEST(&a, rig, ARGS), ...)` becomes `add_test(list, NAME, GROUP, thunk, data, number)`, the runner's own wrapper of `job_add` (its thunk's job reports the test's `String` with `job_report`). A thunk is a captureless lambda calling the test with `runner_rig` (`:1410`), `runner_unit_tests` (new, beside it, set in `main` from `:16101`) and the job's `data` and `number`. Loops over case tables (`COMMAND_CASES`, `NAMES_LINE_CASES`, `LSP_FRAME_CASES`, `CHECK_CASES`, the smash scenarios, `directory_outputs`, the lock cases) pass the case's address as `data`. `archives`' job is index 0 and every job that fetches from the archives needs it (`job_need`), alone or not, for #332.
- [ ] **Step 2: Same output.** On both systems, `bin/run-tests`, `bin/run-tests -j 1` and `main`'s runner, with the same three variables: the outputs are byte for byte the same (Global Constraints). Wall time within 2% of `-j 1`'s (everything is alone). Then once more on both, against `main`'s runner, without `RIG_NETWORK_TESTS` and `RIG_RAYLIB_TESTS`, so the `SKIP` paths and the summary's `, N skipped` are compared too (the network cases' SKIPs; on Windows without Mesa the raylib gate's); on Linux also with gdb off `PATH` and `RIG_DEBUGGER_TESTS` unset (tests/debug's, the project debugger's and the library case's SKIPs): byte for byte the same.
- [ ] **Step 3: Both hosts' full commands.** Commit `Run the end-to-end tests as a list of jobs, still one at a time`, push, Linux.

---

### Task 4: tests/run, interpreted, names and tests/errors into the pool

**Files:**
- Modify `tests/runner.cpp`: the `add_*` of tests/run compiled, interpreted, names of tests/run and tests/errors, and tests/errors (`main`'s `:16124-16127` and `:16197`).

- [ ] **Step 1: Move them** with `job_in_pool` and Decision 5's keys: tests/run compiled, interpreted and tests/errors `object:NAME`; tests/errors' `build_*` also `tests/errors/.build`; `tests/run/system_library` also `root-libraries`. Names hold no key. The interpreted runs with C build `fltused_object` once, under the lock (Decision 4).
- [ ] **Step 2: Same output, and time.** Default and `-j 1` byte for byte the same as Task 3's, on both systems. Record each run's wall time; the default's must be under `-j 1`'s.
- [ ] **Step 3: Both hosts' full commands.** Commit `Run tests/run, its interpreted and names runs and tests/errors at once`, push, Linux.

---

### Task 5: The rig check and rig lsp-check sweeps and tests/debug into the pool

**Files:**
- Modify `tests/runner.cpp`: `check_tests`' six sweeps (`:9352-9357`); `debug_tests` (`:16037-16057`).

- [ ] **Step 1: Move them.** All hold `object:NAME`. Each untrusted lsp-check job of DIR/NAME needs the trusted one of DIR/NAME (`job_need`), so `lsp_index_trusted` holds its entry (`:8715` then finds it, as at `-j 1`). tests/debug's jobs keep their `SKIP debug NAME` lines (`:16049`).
- [ ] **Step 2: The debugger under load.** In WSL with `RIG_DEBUGGER_TESTS=required`: five runs at the default and five at `-j 48`, every tests/debug test passing; on Windows three default runs. A failure here goes to Decision 8's fallback.
- [ ] **Step 3: Same output, and time** (as Task 4).
- [ ] **Step 4: Both hosts' full commands.** Commit `Run the check sweeps and the debugger tests at once`, push, Linux.

---

### Task 6: The spec's examples, lsp, tests/build, tests/test, libraries, bindings and projects

**Files:**
- Modify `tests/runner.cpp`: `spec_tests` (`:15766-15811`), `lsp_session_tests` (`:6300-6314`), `lsp_index_tests` (`:7460`), `build_directory_tests` (`:7940-7954`), `rig_test_cases` (`:7958-7970`), `library_case_tests` (`:10158`), `bindings_case_tests` (`:10331`), `project_tests` (`:9509-9541`) and `project_debug_tests` (`:9482-9501`).

- [ ] **Step 1: Audit each** against Fact 6 before moving it, and write what was found in the task's commit body: a case that runs rig from the root gets its `object:` key; one that writes outside its own directory stays alone.
  - The spec's examples, tests/build, tests/test, libraries and bindings run in their own directories (Fact 6). An example whose files hold a `rig.lock` naming the archives needs the archives' job.
  - The lsp sessions run `rig lsp` from the root over `tests/lsp/session/*`, reading only; the index inputs run `rig lsp-check`, which writes nothing.
  - A project's programs hold `object:NAME` for their file names, its errors' `build_*` programs `PROJECT/errors/.build`, and every job of a project with a `fetch.out` needs its `rig fetch` job, which needs the archives'. Its debugger runs keep their `SKIP` lines.
- [ ] **Step 2: Same output, and time** (as Task 4).
- [ ] **Step 3: Both hosts' full commands.** Commit `Run the spec's examples, lsp and project tests at once`, push, Linux.

---

### Task 7: The lock cases and tests/network, with each job's own environment

**Files:**
- Modify `src/os.h`, `src/os_windows.cpp`, `src/os_linux.cpp`: the environment of the children a thread starts.
- Modify `tests/runner.cpp`: `variable_set` (`:1213`), `lock_tests` (`:15285-15380`), `network_tests` (`:8003-8027`), `raylib_tests` (`:11437-11442`).
- Modify `tests/unit/test_os.cpp`.

**Interfaces** (`src/os.h`, beside the runners):
- `struct Os_Variable { String name; String value; bool unset; };`
- `void os_child_environment(const Os_Variable *changes, s64 count);`: the changes, on top of this process's environment, that `os_run_*` give the programs this thread starts from now on, until called again (count 0: none). Thread-local; the caller keeps `changes` alive. Windows: an environment block, `CREATE_UNICODE_ENVIRONMENT`, names compared case-insensitively, sorted as Windows sorts a block; Linux: an `envp` for `posix_spawnp`, which still searches this process's `PATH`. For tests: rig never calls it.

- [ ] **Step 1: Write the failing tests** (`test_os.cpp`):
  - `os_child_environment_is_the_threads`: with `RIG_TEST_CHILD=one` set on one thread for its children and unset on another, each thread's `unit-tests --print-variable RIG_TEST_CHILD` (new helper mode, prints the value or `(unset)`) prints its own; this process's own environment is unchanged (`os_environment`).
  - `os_child_environment_unsets`: `PATH`-like: a variable this process has, unset for the child, prints `(unset)`; its value outside ASCII (`日本`) comes through whole on Windows.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it,** then make `variable_set` change the running job's list (in its arena) and call `os_child_environment`, rather than the process's. `run_jobs`' worker calls `os_child_environment(nullptr, 0)` before each job. The assert of Task 3 goes. Outside any job (`job_running()` null: `main`'s setup, `set_rig_cache` at `:16117`, before any thread), `variable_set` still sets the process's environment. A job's changes end with it, so a group that sets variables once for its later jobs sets them in each job instead: `raylib_tests`' four Mesa variables (`:11438-11442`, set once today and never put back) are set by each raylib job that starts a program. `os_environment` reads in the tests (saves before a change) still read the process's, which no test changes now; putting a saved value back sets it for the job's children, which is the same.
- [ ] **Step 4: Move them.** The lock cases into the pool, each in its own directory with its own cache, needing the archives' job; `fetch_refuses_bad_archives` reads `bad_archives`, in `runner_arena`. The network lock cases and tests/network hold `tests/network` (Decision 9); tests/network also `object:NAME-test` and, on Windows, `root-libraries`.
- [ ] **Step 5: Same output, and time** (as Task 4), with `RIG_NETWORK_TESTS=required`.
- [ ] **Step 6: Both hosts' full commands.** Commit `Run the lock cases and tests/network at once, each with its environment`, push, Linux.

---

### Task 8: bin/unit-tests -j

**Files:**
- Modify `tests/unit/unit.cpp`: `Test_Run` and `run_tests` (`:757-781`), `main` (`:801-858`), the header comment (`:1-25`).
- Modify `tests/unit/test_harness.cpp`: the in-file mode's tests.

**Interfaces** (Decision 11):
- `Test_Run` gains `const char *in_file;` (null: every file).
- `bin/unit-tests [-j N | --jobs N] [FILTER]`; `bin/unit-tests --in-file FILE [FILTER]` (for the parent: ends with `in-file: P passed, F failed, S skipped`).

- [ ] **Step 1: Write the failing tests** (`test_harness.cpp`):
  - `harness_in_file_runs_one_file`: `os_run_merged` of `unit-tests --in-file FILE harness_checks_pass` (FILE `test_harness.cpp`'s `__FILE__`, `harness_checks_pass` the test there that passes, `:8`) prints only that test's lines (none: it passes) and ends with `in-file: 1 passed, 0 failed, 0 skipped`.
  - `harness_parallel_counts_as_serial`: `unit-tests -j 4 stray_tokens` and `unit-tests -j 1 stray_tokens` print the same output, ending `2 passed, 0 failed`. The filter matches one test in each of two files (`stray_tokens_before_a_name_are_skipped` in `test_parser.cpp`, `a_declaration_after_stray_tokens_is_checked` in `test_checker.cpp`), so `-j 4` takes the two-process path (one file chosen runs in process), and not this test's own name, which would start itself again. (`harness_` would do neither: its tests are all in `test_harness.cpp`, this one among them.)
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it.** One job per file with chosen tests, in the pool, none alone. The parent reads the chosen tests itself, so a file with none starts no process; with one file chosen, it runs in process.
- [ ] **Step 4: Same output, and time.** On both systems, `bin/unit-tests` and `-j 1`: the same `SKIP`/`FAIL` lines in the same order and the same summary; `--self-test` unchanged. Record both wall times.
- [ ] **Step 5: Both hosts' full commands.** Commit `Run each unit test file in a process of its own, -j at a time`, push, Linux.

---

### Task 9: Docs, timings and the ten runs

**Files:**
- Modify `CONTRIBUTING.md` "Tests" (`:96-129`), `.vscode/tasks.json` (`:42-51`), `tests/runner.cpp`'s header comment (finished).

- [ ] **Step 1: CONTRIBUTING.** In "Tests":
  - `-j N` / `--jobs N` for both programs, the default, and `-j 1` for a failure that needs one test at a time.
  - **A new end-to-end test stays safe in parallel** when it is added as a job (`add_test` and its group's `add_*`), and:
    - it writes only under `.build/tests/<its own name>` and the files its commands write there;
    - when it runs rig from the root on a file NAME.rig, or runs tests/run's program NAME, compiled or interpreted, it holds `object:NAME` (rig writes `.build/NAME.obj` in the root; the program may write its own files under `.build/tests`), and `root-libraries` when the program links a dynamic library;
    - it doesn't change the environment, process limits or the error mode, or start a process itself rather than through `os_run_*`;
    - it says what it needs from an earlier job (`job_need`), the archives above all;
    - otherwise it stays alone, the default.
  - A new unit test file runs in a process of its own: it may not count on another file's tests having run.
- [ ] **Step 2: `.vscode/tasks.json`:** "end-to-end tests: one at a time" (`-j 1`), beside "end-to-end tests".
- [ ] **Step 3: The ten runs** (Decision 12), recorded in the PR body: each run's result and wall time.
- [ ] **Step 4: Before and after.** The PR body's table: CI `linux` job's end-to-end and unit-test steps on `main` (three runs' times from `gh run view --log`) and on the branch (the ten runs' median), and both systems' local times and peaks at `-j 1`, 2, 4 and the default.
- [ ] **Step 5: Both hosts' full commands,** then the release builds'. Commit `Document -j and how a test stays safe in parallel`, push, Linux.

## Questions for the maintainer

None.
