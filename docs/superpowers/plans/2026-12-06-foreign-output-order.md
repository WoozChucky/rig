# A library's output in order with a #run's printf on Windows, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Windows, what a library's C writes to standard output during a `#run`, or in an interpreted program (`bin/unit-tests --interpret`), comes out in the order the code printed it, mixed with the code's own `printf`s, as a compiled program's does. This holds on a console, a file or a pipe. The issue's repro, `rig check order.rig | cat` with raylib, prints `1 before`, `WARNING: 2 raylib's line`, `3 after`. Linux is unchanged: it is in order already (Fact 9).

**Architecture:**
- **Where it goes wrong.** Every compile-time C call goes through `interp_call_c` (`src/interp.cpp:631-643`). A `#run`'s `printf` is the compiler's own static copy, which writes into the compiler's stdout buffer. A library's C writes through `ucrtbase.dll`'s stdout, which has a buffer of its own (Facts 1-2).
- **The fix: flush around each C call that isn't the compiler's own.** On Windows, a call whose target lies outside the compiler's own executable image is bracketed by two flushes:
  - **before the call:** the compiler's own `stdout` and `stderr`, so what the code printed so far is written first;
  - **after the call:** `ucrtbase.dll`'s `stdout` and `stderr`, so what the library printed is written before anything the code prints next.

  Calls of the compiler's own copies (`printf`, `putchar`, `memcpy`, `malloc`: everything in `interp_c_functions.cpp`'s table) aren't touched, so they keep their buffering.
- **Two new OS functions,** `os_before_c_call` and `os_after_c_call`, in `src/os_windows.cpp`. They keep `errno` and the thread's last error across the flushes. On Linux, `os_before_c_call` gives false and does nothing, because the compiler and every library share glibc's one stdout.

**Tech Stack:** C++ (unity build), the unit tests (`tests/unit/test_os.cpp`, `unit.cpp`'s helper modes), the run-test runner's `tests/libraries` cases (`tests/runner.cpp`, no runner code changes), Markdown spec.

**Spec:** GitHub issue #287 (`gh issue view 287 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These change:
- 7.8's **Output** paragraph (`:3959`);
- 10.8's library bullet (`:6156`), its last two sentences on Windows;
- 10.8's "What C writes at compile time" paragraph (`:6162`).

## Global Constraints

- **Base:** `main` at `851648ed`. Every line number below was checked there.
  - Branch `issue/287-foreign-output-order`, worktree `C:\dev\rig-wt\287` (WSL: `~/rig-wt/287`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-06-foreign-output-order.md`.
- **Linux is unchanged in behaviour.** `os_before_c_call` returns false there and nothing is flushed. The new test case must pass on Linux before the fix and after it.
- **Unchanged on both hosts:**
  - No message, and no existing `.err`/`.out`/`expected.*` under `tests/`.
  - The compiler's link (`build.bat`'s `-fms-runtime-lib=static`) stays as it is (Decision 5).
  - README, which has one line per feature. `site/` has no page that talks about this.
- **Test C** is freestanding (`-ffreestanding`, no headers; the runner compiles it with `-Wall -Werror`): it declares what it calls, and uses no `= {0}` and no `memset`.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included.
- **Release notes:** a list in the PR body under `## Fixed`:
  - On Windows, what a library's C prints during a `#run`, or in a program `bin/unit-tests --interpret` runs, now comes out in order with the code's own `printf`s, as a built program's does, to a console, a file or a pipe.
    - Before, raylib's `TraceLog` lines (`WARNING: ...`) came out ahead of what the `#run` printed before them.
    - A library's unflushed `puts` came out after everything else.
    - Output the code printed just before a library called `exit` was lost.
  - Not covered: a library built with another C runtime, `msvcrt.dll` (as MinGW's older toolchains build them) or its own static copy (`/MT`). Its output is still buffered on its own, exactly as in a built program.
  - On Windows, a library that ends the compiler with `exit` during a `#run` now has the diagnostics found so far printed first, as the compiler's own `exit` does (spec 7.8); before, none were (Task 2).
  - PR #284's release notes say "On Windows, raylib's own log lines printed during a #run can come out of order (#287)". The maintainer strikes that line after the merge. Don't touch it here.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-287` on Windows, `~/rig-scratch/cache-287` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\287`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\287\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-287"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/287`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/287 issue/287-foreign-output-order`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/287 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-287
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\287\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #287` and the `## Fixed` list.
  - Label `bug` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks the task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `851648ed`, 2026-12-06)

Probes used `C:\dev\rig\bin\rig.exe` and `bin\unit-tests.exe` (release builds of `851648ed`), `~/rig/bin/rig` and `unit-tests` on Linux, and a test DLL built as the runner builds a case's C: the pinned `clang++ -x c -ffreestanding --target=x86_64-pc-windows-msvc`, linked `lld-link /dll /noentry /nodefaultlib` against `bin\ucrtbase.lib` and `bin\kernel32.lib` (`tests/runner.cpp:1297-1314`, `:5656-5720`). The probes' scratch files (`probe287plan\...` below) were never committed and aren't in the repository: Task 1's case is written out in full in Step 1, and `calls.rig`, which Step 6 runs again, in Step 6.

1. **Two C runtimes on Windows.**
   - The compiler links the C runtime statically (`build.bat:111-113`, `-fms-runtime-lib=static`): LLVM's release libraries are `/MT`, and mixing the two fails to link (LNK2038).
   - Compile-time code's standard C functions are the compiler's own copies (`src/interp_c_functions.cpp:9-39`, Windows' table at `:96-163`). So a `#run`'s `printf` writes into the compiler's stdout buffer.
   - Anything else is `kernel32.dll`'s, then `ucrtbase.dll`'s (`os_find_c_function`, `src/os_windows.cpp:1139-1147`, which `LoadLibraryW`s `ucrtbase.dll` once).
   - A library's procedure is found only in its DLL (`interp_library_function`, `src/interp.cpp:455-479`). A DLL built for Rig, raylib's included, imports `ucrtbase.dll` (spec `:6697`).
   - Spec 10.8 says this today (`:6156`): "what it prints is buffered apart from what a `#run`'s `printf` writes".
2. **Every compile-time call of C goes through `interp_call_c`** (`src/interp.cpp:612-643`):
   - direct calls of foreign procedures (`:862-870`, then `:888`);
   - calls through an address outside the Rig procedures' range (`:846-857`);
   - a C function run by itself (`:1222-1228`).

   It calls `rig_thunk_call(&call)` at `:640`. Its comment at `:627-630` says nothing is flushed before the call, so that `printf`s in a loop keep their buffering. The only flushes are:
   - `fflush(nullptr)` before each run (`src/run.cpp:514`, `:659`);
   - the crash hook (`os_flush_streams_on_crash`, `src/os_windows.cpp:1079-1131`). It flushes only the compiler's own streams.
3. **Probe: the issue's repro** (`probe287plan\order.rig`): `rig check order.rig | cat` prints `WARNING: 2 raylib's line`, `1 before`, `3 after`. raylib's `TraceLog` flushes its own stdout after each line. So its line goes out at once, while the `#run`'s lines wait in the compiler's buffer.
4. **Probe: a test DLL** (`probe287plan\case\`):
   - `say` writes a line with ucrtbase's `puts`. `say_flushed` also calls `fflush(__acrt_iob_func(1))`.
   - The program `#run`s, and its `main` runs, `printf 1; say 2; printf 3; say_flushed 4; printf 5; through := say; through 6; printf 7`.
   - **`rig build ... | cat`:** `2 4 1 3 5 7 6`. Line 2 rides out with 4's flush; line 6 waits for ucrtbase's exit.
   - **Redirected to a file:** the same order.
   - **The built program:** `1 2 3 4 5 6 7`. There, Rig's `printf` (Rig's runtime, over `ucrtbase.dll`) and the DLL share ucrtbase's one stdout.
   - **Without `say_flushed`:** `1 3 5 7 2 4`.
   - **`unit-tests --interpret`:** the same mix-up, for both the `#run` and `main`.
   - **`exit` from a library:** a DLL function that `puts`es and calls ucrtbase's `exit(3)` from a `#run` loses the `#run`'s earlier `printf` line. Only `library says bye` comes out, with status 3. The compiler's static runtime isn't flushed when ucrtbase's `exit` ends the process.
   - **Task 1's case, run as it is written** (`probe287plan\final\`, its C compiled with the runner's flags, `-Werror` included). `rig check` prints nothing and exits 0. The built program prints `expected.out` and exits 3.
     - `rig build | cat` prints `2 4 #1 #3 #5 #7 6`.
     - `unit-tests --interpret | cat` prints only the library's lines, `2 4 6 2 4 6 8`, and exits 3: `leave`'s `exit` loses every `printf` line, the `#run`'s and `main`'s.
5. **Probe: buffering on a pipe** (`probe287plan\bench\errbuf.cpp`, static CRT):
   - stdout is fully buffered in both runtimes. Ucrtbase's is written only when the process exits, after the static runtime's.
   - stderr is unbuffered in both: each write goes out at once, in order with `WriteFile`s.
   - On a console, both runtimes buffer each `printf` only for the length of the call and flush it at the call's end (UCRT's temporary buffering for a character device). So console output is in order already. Not probed: the probes' stdout was a pipe or a file.
6. **Probe: what's loaded in `rig.exe`** (`probe287plan\mods.rig`, `GetModuleHandleA` from a `#run`):
   - `ucrtbase.dll` and `msvcrt.dll` are both loaded (system DLLs bring in `msvcrt.dll`).
   - `vcruntime140.dll` isn't.
7. **Probe: the cost of the flushes** (`probe287plan\bench\bench.cpp`, built `-O2 -fms-runtime-lib=static`, 10M calls through a function pointer to `GetCurrentProcessId`; the same on a pipe, a file and NUL). Extra cost per call, in ns:
   - the compiler's own `fflush(stdout)` and `fflush(stderr)`, empty buffers: +3.8;
   - ucrtbase's `fflush` of its stdout and stderr, through cached pointers: +7.4;
   - msvcrt's pair (`__iob_func`): +28.6;
   - ucrtbase's `fflush(NULL)`: +127. It walks every stream slot.
   - `GetModuleHandleW` per call: about 2,100 ns. So anything looked up is looked up once.
   - **A flush that has bytes to write** is one `WriteFile`: about 1.1 µs per line to a pipe, 1.9 µs to a file, against about 140-180 ns per buffered line (`lines.cpp`).
   - **In the interpreter** (`probe287plan\calls.rig`, release `rig.exe`): a loop of 2M iterations takes 38 ns per iteration with a `kernel32` call in it, and 31 ns empty.
   - **Measured again after the change** (release builds of `851648ed` and of the branch, `rig check` of an expression `#run`, three runs each; the review's loop):
     - a `kernel32` call (`GetCurrentProcessId`) with nothing printed since the last one: 37 → 64-67 ns before the code has printed anything, 37 → 73-78 ns once it has printed to a file or a pipe (the flushes find an empty buffer, but one that's there);
     - `printf("line %d\n", it)` then `GetCurrentProcessId()`, 200k iterations, ns per iteration: to a file 151-163 → 1893-1987 (about 12x), to a pipe (`findstr`) 147-156 → 1066-1109 (about 7x), to `NUL` 302-308 → 340-347. Each call writes the line the code printed before it;
     - `printf` alone: unchanged, 135-172 → 139-172.
8. **Probe: errno and the last error across a flush** (`probe287plan\bench\le.cpp`):
   - A flush that succeeds leaves `GetLastError()` and `errno` as they were, in both runtimes.
   - A flush that fails (stdout's handle closed) returns -1 and sets `errno` 9 (EBADF) and last error 6 (ERROR_INVALID_HANDLE).
9. **Linux** (`~/rig-scratch/p287`, the same program, `libsay.so` linked `ld.lld -shared`): `rig build | cat` and `unit-tests --interpret | cat` print `1 2 3 4 5 6 7`. The compiler and the library share glibc's stdout. The Linux binary may predate a few of main's commits; none touches this path.
   - **Task 1's case, as Step 1 writes it,** checked again on both hosts with the branch's own build of `851648ed` (its C compiled with the runner's flags, `-Werror` included, static and dynamic): on Linux `rig check` prints nothing and exits 0, both builds print `expected.build.out`, both programs print `expected.out` and exit 3, and `unit-tests --interpret` prints both and exits 3, so it passes before the change. On Windows it gives Fact 4's results.
10. **Tests and docs today:**
    - **`tests/libraries`:** a case's builds must print `expected.build.out` (the top-level `#run`'s output, compared exactly after `\r\n` → `\n`). Its program must print `expected.out` and exit with `expected.exit` (0 without one). Its interpreted run must print both, in that order, and exit as the program does (`tests/runner.cpp:211-274`, `case_build_test` `:5904`, `case_interpreted_test` `:6042-6081`, `read_exit_file` `:1177-1188`).
    - **`rig check main.rig`** runs before the C is built and must print nothing. So the case's `#run` is a top-level one, which `rig check` never runs.
    - **`--dynamic NAME`** takes the `#library` constant's name (`bindings_per_platform/builds`).
    - **No test notes #287.** `modules/raylib/README.md:41` does: "On Windows, the lines raylib logs while compiling ... can come out of order ... (issue #287); a built program's are in order."
    - **Two existing tests lean on "nothing is flushed before a C call":**
      - `TEST(interpret_mode_leaves_c_output_buffered)` (`tests/unit/test_interp.cpp:4705-4741`): on Windows its program `printf("a")`s, then calls `kernel32`'s `GetStdHandle` and `WriteFile` to write `"b"` to the descriptor, and expects `"ba"`. With Decision 2 the `GetStdHandle` call flushes `"a"` first, so it gives `"ab"`: this test fails on Windows unless Task 1 changes it. Its comment ("A C call doesn't flush C's streams first, not even with a library loaded ... A flush before each call would give "ab"") becomes wrong there. Its Linux half (`write`, glibc's) is unchanged.
      - `c_stack_overflow_test` (`tests/runner.cpp:2001-2014`, its comment): on Windows "kept" comes out because the hook's filter flushes it. Once the `--c-library` DLL's `rig_test_recurse` call is flushed before, "kept" is out before the overflow, so "a filter that faulted again there would lose 'kept'" no longer holds: only the status (0xC00000FD) pins the filter there. The test still passes.
    - **The helper modes** for `test_os.cpp`'s child processes are in `tests/unit/unit.cpp:125-288` (`helper_mode`, which makes stdout and stderr binary). They're listed in `test_os.cpp:1-5`.

## Decisions

1. **Flush around the call, both sides, only when the target isn't the compiler's own.**
   - "Own" means the target address lies in the compiler's executable image, `[&__ImageBase, &__ImageBase + SizeOfImage)`. SizeOfImage is read once from the image's PE header. The table's copies are the only C in the image.
   - The test is on the address, so it also covers calls through a C function's value (`IR_CALL_INDIRECT`), `ucrtbase.dll`'s and `kernel32.dll`'s functions, and the unit tests' `--c-library` DLLs.
   - Before the call, the compiler's `stdout` and `stderr` are flushed. After it, `ucrtbase.dll`'s `stdout` and `stderr` are flushed.
   - So stdout's bytes come out in program order whether stdout is a console, a file or a pipe (Facts 4-5). The `exit` case is fixed too: nothing of the compiler's is pending when a library ends the process (Fact 4). What the compiler would do at its exit, the diagnostics found so far among it, is Decision 7's.
   - stderr is unbuffered in both runtimes by default (Fact 5). It is flushed anyway because a program may `setvbuf` it, and the cost is the same lock and check.
2. **`kernel32.dll`'s calls are included.**
   - A narrower test, which leaves out `kernel32`/`kernelbase`/`ntdll`, would match a built program just as well: there a raw `WriteFile` is unordered with the buffered `printf` too. But it needs three more ranges.
   - The cost, with nothing printed since the last such call, is 25-40 ns per call (Fact 7, measured again after the change): about +75-100% for a loop that does nothing but call `kernel32`, and nothing for calls of the compiler's own copies. Basic's hot calls are all the compiler's own (`putchar`, `memmove`, `memset`, `malloc`). Its `kernel32` calls are file, environment and process calls, which cost microseconds themselves.
   - A flush that has bytes to write costs one `WriteFile`: about 1 µs a line to a pipe, 2 µs to a file. That happens on every such call after which the code printed something, so code that prints between system or library calls in a loop writes each line on its own: a `printf` and a `GetCurrentProcessId` per iteration go from about 150 to about 1,100 ns per iteration to a pipe, and to about 1,950 to a file (Fact 7). Walking a directory and printing each name, or logging while writing a file with Basic's `file.rig`, is such a loop.
   - The maintainer kept this design after the review and asked for the cost to be stated (in `os.h` and the PR). The narrower test, which skips `kernel32`, `kernelbase` and `ntdll`, would also lose a side benefit: a `#run`'s code, or an interpreted program, that `printf`s and then calls `ExitProcess` keeps the line, as the built program does (there `ucrtbase.dll` flushes its streams as it's unloaded), where before the change it was lost.
3. **Only `ucrtbase.dll`, not `msvcrt.dll` or a DLL's own static runtime.**
   - The goal is the built program's order. In a built program, Rig's `printf` and a library's C share `ucrtbase.dll`'s one stdout, so that is the one stream to keep in step with.
   - A DLL built against `msvcrt.dll` (older MinGW) is buffered on its own in a built program too. So is a DLL with its own static runtime (`/MT`), whose buffer nothing outside it can even reach (its `fflush` isn't exported).
   - Flushing `msvcrt.dll` would add 29 ns per call (Fact 7) for an order the built program doesn't have. Such a library that flushes its own lines, as raylib does, is still in order: the before-flush handles the compiler's side.
   - The spec says so (Task 1, Step 5).
4. **Errno and the last error are kept.**
   - A flush can fail, for example on a closed stdout, and then it sets both (Fact 8).
   - The before-flush runs just before a call such as `GetLastError()` itself, and Rig code reads `errno` through the compiler's `_errno`. So both flushes save and restore:
     - before the call: the compiler's `errno` and `GetLastError()`;
     - after the call: ucrtbase's `errno` (its `_errno`) and `GetLastError()`.
5. **Rejected alternatives:**
   - **The compiler's stdout unbuffered while interpreting:** every `#run` `printf` becomes a `WriteFile`, about 8x slower on a pipe (Fact 7). It also doesn't order a library's unflushed output.
   - **Rig's `libc` stdio through `ucrtbase.dll`:** this breaks 10.8's promise that a `#run`'s `printf` is in order with the compiler's own output, and shares its heap and `FILE`s. UCRT's `printf` family is inline, not exported (`interp_c_functions.cpp:17-19`).
   - **`setvbuf(_IONBF)` on ucrtbase's stdout:** this changes a library's own buffering for its whole life, every `puts` becoming a `WriteFile`, and a library may set its own. It still needs the before-flush.
   - **The dynamic C runtime for the compiler:** LLVM's release libraries are `/MT` (`build.bat:111-112`, LNK2038). `rig.exe` would then need `vcruntime140.dll`, which Windows doesn't ship. Spec 10.8 `:6154` says the compiler links its C runtime statically; 10.6 is about the programs Rig builds.
   - **`fflush(NULL)` in ucrtbase:** 127 ns per call (Fact 7), and it flushes the library's files too.
   - **A peek at buffered bytes before flushing (`_get_stream_buffer_pointers`):** saves a few ns per call and adds reliance on stream internals. Not worth it at 25-40 ns.
6. **Not changed:** the crash hook. It still flushes only the compiler's streams. After each returned call ucrtbase's buffers are empty, so only the crashing call's own unflushed output is lost, as it would be in a built program. Flushing ucrtbase from inside a crash in a library could deadlock on the lock the library holds.
7. **A library's `exit` does the compiler's exit work.** Found by the review, and older than this change: the compiler registers its exit work (`diag_print_at_exit`'s handler, which prints the diagnostics found so far, spec 7.8) with its static C runtime's `atexit`. A library's `exit` is `ucrtbase.dll`'s, which runs only `ucrtbase.dll`'s own table, so a compile with errors ended by a library's `exit` printed none of them, with the library's status.
   - Probed (a static-runtime program, `-fms-runtime-lib=static`): `ucrtbase.dll` exports `_crt_atexit`, not `atexit`. A handler added there runs on `ucrtbase.dll`'s `exit` only: not on the static runtime's `exit`, a return from `main`, `ExitProcess`, `ucrtbase.dll`'s `_exit` or its `quick_exit`.
   - So the lookup of `ucrtbase.dll`'s streams (`os_ucrt_streams`) also adds a handler with its `_crt_atexit`. It runs once, at whichever comes first: the first library loaded (`os_load_library`, before the load: a `#run`'s library, `--interpret`'s `--c-library`, `rig bindings`' libclang), or the first call of C outside the image (`os_before_c_call`). Registering at the load was the round-2 review's fix: a library's function given to the compiler's own `qsort` or `bsearch` runs, and can call `exit`, with no call outside the image before it.
   - The handler flushes the compiler's stdout and stderr, then `ucrtbase.dll`'s, so what the code printed and then what the library wrote before its `exit` come out before the diagnostics. After a direct call the compiler's streams are already empty (`os_before_c_call` flushed them, and C can't call Rig code); from inside the compiler's `qsort` they hold what the `#run` printed before it. Then it calls the compiler's `_cexit`: the static runtime's exit work without the end of the process, its `atexit` table (the diagnostics), then its streams flushed and closed. `ucrtbase.dll`'s `exit` then ends the process with the library's status.
   - Nothing runs twice: the compiler's own exits never run `ucrtbase.dll`'s table, and `_cexit` empties the static runtime's table as it runs it. `print_at_exit` clears its pointer first too.
   - `ExitProcess`, `_Exit` and `quick_exit` print no diagnostics, the compiler's own as well as a library's, as spec 7.8 promises them only for `exit`.
   - Linux needs nothing: the compiler and every library share glibc's `exit`, which runs the compiler's `atexit` handlers.
   - A library built with `msvcrt.dll`, or its own static runtime, still ends the compiler without the diagnostics (Decision 3). The spec says so.
   - Not changed, and now in the spec: what a library's function writes while the compiler's own `qsort` or `bsearch` calls it has no flush around it, so it can come out after what the code prints after the call: it waits in `ucrtbase.dll`'s buffer until the next call of C outside the image flushes it.

## Review Focus

1. **Rig code reading `GetLastError()` or `errno` after a failing C call, with a `printf` between.** Basic does this in its file procedures: `CreateFileW`, then `GetLastError`. A flush must never change what it reads, including when the flush itself fails. Pinned in Step 1 by the `--c-call-keeps-errors` child, whose flushes fail on purpose.
2. **The compiler's own copies keep their buffering.** `printf` in a loop must not become a `WriteFile` per call. Pinned in Step 1: `os_before_c_call` is false for the table's `printf`, `putchar` and `memcpy`. The reviewer also checks that `interp_call_c` calls it once per call and nothing else flushes.
3. **A call through a C function's value** (`through := say; through(...)`), not only a direct call. Pinned in Step 1's case, line 6.
4. **A library that ends the process** (`exit` in a library, or a library calling ucrtbase's `exit`). What the code printed before must come out. Pinned in Step 1's case: `main` ends with `leave("8 leave", 3)`, `expected.exit` 3, and the interpreted run must print every line. The diagnostics found so far must come out too, after what the library wrote: pinned by Task 2's `library_exit_test`.
5. **Linux and the console are untouched.** On Linux `os_before_c_call` is false. On a console nothing pends, so the flushes find empty buffers. The reviewer checks that Linux's `os_after_c_call` is never reached. Fact 9 shows Linux in order before the change.

---

### Task 1: Flush both C runtimes' output around a C call that isn't the compiler's own

**Files:**
- Modify:
  - `src/os.h`: two declarations after `os_find_c_function` (`:367-379`);
  - `src/os_windows.cpp`: the two functions, after `os_find_c_function` (`:1139-1147`);
  - `src/os_linux.cpp`: the two functions, after `os_find_c_function` (`:880-889`);
  - `src/interp.cpp`: `interp_call_c` (`:631-643`) and its comment (`:612-630`, the paragraph at `:627-630`);
  - `src/interp.h`: the "C is called for real" paragraph (`:27-76`): one sentence before "A C function that ends the process" (`:75`);
  - `tests/runner.cpp`: `c_stack_overflow_test`'s comment (`:2001-2014`) only, no code (Step 5);
  - `src/interp_c_functions.cpp`: the header's second paragraph (`:9-19`): one sentence at its end;
  - `modules/raylib/README.md:41`: drop the sentence "On Windows, the lines raylib logs ... a built program's are in order.";
  - `docs/rig-spec.md`: `:3959`, `:6156`, `:6162`.
- Create:
  - `tests/libraries/foreign_output_order/`, with `libraries`, `builds`, `main.rig`, `lib/talk.c`, `expected.build.out`, `expected.out` and `expected.exit`.
- Test:
  - `tests/unit/test_os.cpp`: two `TEST`s after `crash_hook_installed_twice_flushes_and_dies_of_the_fault` (`:1465-1517`); its header list (`:2-5`) gets `--c-call-keeps-errors`.
  - `tests/unit/unit.cpp`: the helper mode `--c-call-keeps-errors`, Windows only, after `--crash-after-two-hooks` (`:263-286`).
  - `tests/unit/test_interp.cpp`: `TEST(interpret_mode_leaves_c_output_buffered)` (`:4705-4741`), its Windows expectation and its comment (Fact 10).

**Interfaces:**
- Consumes: `interp_c_library_function(String)` (`src/interp.h`), `os_find_c_function(String)` (`src/os.h:379`).
- Produces:
  - `bool os_before_c_call(const void *f);`
    - Windows: when `f` lies outside the compiler's own image, it flushes the compiler's own `stdout` then `stderr`, keeping `errno` and `GetLastError()`, and returns true. Otherwise it does nothing and returns false.
    - Linux: false, nothing done.
  - `void os_after_c_call();`
    - Windows: flushes `ucrtbase.dll`'s `stdout` then `stderr`, keeping ucrtbase's `errno` and `GetLastError()`.
    - Its `fflush`, `__acrt_iob_func(1)`, `__acrt_iob_func(2)` and `_errno` are looked up once, from `LoadLibraryW(L"ucrtbase.dll")`, as `os_find_c_function` does. The two `FILE *`s are cached; `_errno` is called each time, since it is per thread.
    - If `ucrtbase.dll` or a name is missing, it does nothing.
    - Linux: nothing. It is never called there, since `os_before_c_call` is false.

- [ ] **Step 1: Write the failing tests**
  - **`tests/libraries/foreign_output_order/`:**
    - `libraries`: `lib/talk both lib/talk.c`
    - `builds`: two lines, `:` and `--dynamic talk : talk`.
    - `lib/talk.c`: a header comment in the style of `run_constant/lib/greet.c`: no headers, `RIG_TEST_EXPORT`. Then:
      ```c
      int puts(const char *line);
      int fflush(void *stream);
      void exit(int status);
      #ifdef _WIN32
      void *__acrt_iob_func(unsigned index);
      #define C_STDOUT __acrt_iob_func(1)
      #else
      extern void *stdout;
      #define C_STDOUT stdout
      #endif
      RIG_TEST_EXPORT void say(const char *line) { puts(line); }
      RIG_TEST_EXPORT void say_flushed(const char *line) { puts(line); fflush(C_STDOUT); }
      RIG_TEST_EXPORT void leave(const char *line, int status) { puts(line); exit(status); }
      ```
      Its comment says why there are three:
      - `say` leaves its line in the C runtime's buffer;
      - `say_flushed` flushes it, as raylib's `TraceLog` does;
      - `leave` ends the process from the library.
    - `main.rig`: a header comment saying what it pins (spec 10.8, the order of a library's output in a `#run` and interpreted). Then:
      ```rig
      talk :: #library "lib/talk";
      say :: (line: *u8) #foreign talk;
      say_flushed :: (line: *u8) #foreign talk;
      leave :: (line: *u8, status: s32) #foreign talk;
      printf :: (format: *u8, ..) -> s32 #foreign libc;

      show :: (when: *u8) {
          printf("%s: 1 printf\n", when);
          say("2 say");
          printf("%s: 3 printf\n", when);
          say_flushed("4 say_flushed");
          printf("%s: 5 printf\n", when);
          through := say;
          through("6 say through a procedure value");
          printf("%s: 7 printf\n", when);
      }

      #run show("#run");

      main :: () {
          show("main");
          leave("8 leave", 3);
      }
      ```
    - `expected.build.out`: the seven lines in order, `#run: 1 printf`, `2 say`, `#run: 3 printf`, `4 say_flushed`, `#run: 5 printf`, `6 say through a procedure value`, `#run: 7 printf`.
    - `expected.out`: the same seven with `main:` in place of `#run:`, then `8 leave`.
    - `expected.exit`: `3`.
  - **`tests/unit/test_os.cpp`, `TEST(os_before_c_call_tells_the_compilers_own_c_from_the_rest)`.** Its comment says what each check pins.
    - `#ifdef _WIN32`:
      - `CHECK(!os_before_c_call(interp_c_library_function(str("printf"))))`, and the same for `"putchar"` and `"memcpy"`;
      - `CHECK(os_before_c_call(os_find_c_function(str("GetCurrentProcessId"))))` (kernel32's) and `CHECK(os_before_c_call(os_find_c_function(str("_getpid"))))` (ucrtbase's), each followed by `os_after_c_call()`;
      - `CHECK(!os_before_c_call((const void *)&os_before_c_call))`: the compiler's own code.
    - `#else`: `CHECK(!os_before_c_call(os_find_c_function(str("puts"))))` and `CHECK(!os_before_c_call(os_find_c_function(str("getpid"))))`.
  - **`tests/unit/test_os.cpp`, `TEST(c_call_flushes_keep_errno_and_the_last_error)`,** `#ifdef _WIN32` only. It runs `unit_tests_path(&a)` with `--c-call-keeps-errors` through `os_run`, as `touching_reserved_addresses_faults` does (`:1441-1463`). Expected:
    - `CHECK_EQ(result.exit_code, 0)`;
    - `CHECK_STR(result.out, "")`;
    - `CHECK_STR(result.err, ...)`, two lines, one for each round of the helper:
      - `"stderr: apart 1; own flush failed 1, last error 2, errno 2; ucrtbase flush failed 1, last error 2, errno 2
"`;
      - `"stdout: apart 1; own flush failed 1, last error 2, errno 2; ucrtbase flush failed 1, last error 2, errno 2
"`.
  - **`tests/unit/unit.cpp`, helper mode `--c-call-keeps-errors`,** inside `#ifdef _WIN32`. Its comment says the flushes fail on purpose, so that a restore is what keeps the values. In order:
    1. Look up ucrtbase's `fputs`, `setvbuf`, `ferror`, `__acrt_iob_func` and `_errno` with `GetProcAddress(LoadLibraryW(L"ucrtbase.dll"), ...)`, each into a variable of its function pointer's type.
    2. `DuplicateHandle` the stderr handle into `report`, which the lines the test expects are written through at the end, as stderr's own handle is about to be closed.
    3. Make both runtimes' stderr fully buffered (`setvbuf(..., _IOFBF, 512)`). stdout is `os_run`'s pipe, so it is already.
    4. Two rounds, stderr first, then stdout. In each:
       - `fputs("own
", ...)` into the compiler's stream and ucrtbase's `fputs("ucrtbase
", ...)` into ucrtbase's, so a line waits in each buffer;
       - `CloseHandle` of the stream's standard handle (`STD_ERROR_HANDLE`, then `STD_OUTPUT_HANDLE`): both runtimes' fd is that handle, so both flushes fail;
       - `SetLastError(2); errno = 2; *ucrt_errno() = 2;`
       - `bool apart = os_before_c_call(os_find_c_function(str("GetCurrentProcessId")));` Then record `GetLastError()`, `errno` and `ferror(own) != 0`;
       - `SetLastError(2);` then `os_after_c_call();` Then record `GetLastError()`, `*ucrt_errno()` and ucrtbase's `ferror(...) != 0`. ucrtbase's `errno` is still 2: the first flush touched only the compiler's streams;
       - append the round's line, `"NAME: apart %d; own flush failed %d, last error %lu, errno %d; ucrtbase flush failed %d, last error %lu, errno %d
"`, to a buffer.
    5. `WriteFile` the buffer to `report`. Return 0.
  - **The test's header list** (`test_os.cpp:2-5`) gets `--c-call-keeps-errors`.
  - **`tests/unit/test_interp.cpp`, `TEST(interpret_mode_leaves_c_output_buffered)`** (Fact 10). The program and the Linux half stay as they are.
    - On Windows it expects `"ab"`: `GetStdHandle` is `kernel32`'s, so the call flushes the compiler's stdout first (Decision 2), and `"a"` goes out before `WriteFile`'s `"b"`. On Linux it still expects `"ba"`. So the `CHECK_STR(r.out, ...)` takes the host's string, set in the existing `#ifdef _WIN32` branches.
    - Its comment says: a call of the compiler's own copy (the `printf`) flushes nothing, so `"a"` stays in stdout's buffer; on Linux `write` is glibc's, the same C library, and nothing is flushed, so `"b"` comes out first, `"ba"`; on Windows a call of any other C function, `kernel32`'s here, has the compiler's stdout flushed first (`os_before_c_call`), so `"ab"`. That printf's own buffering is kept is pinned by `os_before_c_call_tells_the_compilers_own_c_from_the_rest` too.

- [ ] **Step 2: Run them to see them fail**
  - **Windows,** after `build.bat`: the build fails to compile at `os_before_c_call` and `os_after_c_call`, which don't exist yet.
    - To see the case fail on its own, stash the two unit tests and the helper mode, then build and run `.\bin\unit-tests.exe interpret_mode_leaves` and `.\bin\run-tests.exe`.
    - `interpret_mode_leaves_c_output_buffered` fails: `"ba"` where `"ab"` is expected.
    - `run-tests` fails `tests/libraries/foreign_output_order`. `expected.build.out` differs at its first line, which is `2 say`.
    - Restore the tests.
  - **Linux:** the case passes before the code changes (Fact 9 ran it as written), and so does `interpret_mode_leaves_c_output_buffered`, so both fail on Windows only.

- [ ] **Step 3: Implement `os_before_c_call` and `os_after_c_call`**
  - **`src/os.h`:** both declarations, each with a comment in the file's style. Together the comments say:
    - **Purpose:** what C writes through a C runtime other than the compiler's own comes out in order with what the compiler's copies buffered (spec 10.8, issue #287).
    - **What counts as the compiler's own:** the image test (Decision 1), and why `kernel32` counts as another runtime's (Decision 2).
    - **What is kept:** `errno` and the last error (Decision 4).
    - **What isn't reached:** `msvcrt.dll`, and a DLL's own static copy (Decision 3).
    - **Linux:** one C library, so nothing to do.
  - **`src/os_windows.cpp`:**
    - `extern "C" IMAGE_DOS_HEADER __ImageBase;` at file scope.
    - The image's end, computed once in a function-local `static`: `(const u8 *)&__ImageBase + ((const IMAGE_NT_HEADERS *)((const u8 *)&__ImageBase + __ImageBase.e_lfanew))->OptionalHeader.SizeOfImage`.
    - A function-local `static` struct of ucrtbase's pointers, filled once by a helper: `fflush`, the two `FILE *`s, `_errno`.
    - `#include <errno.h>` if `errno` isn't reachable through the existing includes.
  - **`src/os_linux.cpp`:** `os_before_c_call` returns false; `os_after_c_call` is empty. Each has a one-line comment on why.

- [ ] **Step 4: Use them in `interp_call_c`**
  - Around `rig_thunk_call(&call)` (`src/interp.cpp:640`): `bool apart = os_before_c_call(target);` before it, and `if (apart) os_after_c_call();` after it.
  - Rewrite the comment paragraph at `:627-630`:
    - The compiler's own copies are called with nothing flushed, so `printf`s in a loop keep their buffering.
    - Any other C function's call has the compiler's stdout and stderr flushed first and ucrtbase's after, on Windows (`os_before_c_call`). So a library's output, and output from `kernel32` or ucrtbase, is in order with the code's, as in the built program, where both share ucrtbase's stdout.
    - Keep the crash-hook sentence.
  - **`src/interp.h:75`:** before "A C function that ends the process", one sentence saying the same in brief.
  - **`src/interp_c_functions.cpp`, end of `:9-19`'s paragraph:** "A library's C writes through ucrtbase.dll's stdout, with a buffer of its own, which the interpreter keeps in order with this one by flushing both around each call of C that isn't in this table (os_before_c_call)."

- [ ] **Step 5: Docs**
  - **Spec 10.8, `:6156`.** Replace "what it prints is buffered apart from what a `#run`'s `printf` writes" with: "what it prints goes through that runtime's buffer, which the compiler keeps in order with a `#run`'s `printf` when it is `ucrtbase.dll`'s (below)". The sentence names two runtimes, `ucrtbase.dll`'s "or the one it was built with", and only the first is kept in order (Decision 3), so the replacement says which. The heap clause stays.
  - **Spec 10.8, `:6162`.** After the paragraph's first sentence, add:

    > On Windows, a call of any C function that isn't the compiler's own copy (a library's, `kernel32.dll`'s or `ucrtbase.dll`'s, called directly or through its value) is made with the compiler's standard output and error flushed first, and `ucrtbase.dll`'s flushed after, `errno` and the thread's last error left as they were. So what a `#run`'s `printf` writes and what a library writes through `ucrtbase.dll`, as every library built for Rig and raylib does, come out in the order the code wrote them, to a console, a file or a pipe, as in the built program, where both write through `ucrtbase.dll`'s one buffer. A library built with another C runtime, `msvcrt.dll` or its own static copy, keeps its output in its own buffer until it flushes it, as it does in the built program. On Linux the compiler and every library share glibc's streams.
  - **Spec 7.8, `:3959`.** "in order with what the compiler prints" becomes: "in order with what the compiler prints, and with what the C libraries it calls print (section 10.8)".
  - **`modules/raylib/README.md:41`:** drop the sentence beginning "On Windows, the lines raylib logs while compiling".
  - **`tests/runner.cpp`'s header:** no change. The case uses only what the header already describes, `expected.exit` included.
  - **`tests/runner.cpp`, `c_stack_overflow_test`'s comment (`:2001-2014`), no code change** (Fact 10). On Windows "kept" is now flushed before the call of `rig_test_recurse`, a `--c-library` DLL's function (`os_before_c_call`), so it comes out whatever the filter does. What the Windows half pins is the status: the hook's filter runs in what is left of the stack past its guard page and doesn't fault again there, which would give another status. The Linux half is unchanged.

- [ ] **Step 6: Run everything on Windows**
  - Expected:
    - `--self-test`: OK.
    - `unit-tests`: all pass, the two new tests among them.
    - `run-tests`: `0 failed`, with `tests/libraries/foreign_output_order` passing.
  - `git status` shows only the files above.
  - **The issue's repro,** with the worktree's rig and raylib: `.\bin\rig.exe check order.rig | cat` (Git Bash, or `| Out-String` in PowerShell) prints `1 before`, `WARNING: 2 raylib's line`, `3 after`. `order.rig` is the issue's program, copied into a scratch directory.
  - **Cost:** run `calls.rig` (Fact 7), below, in a scratch directory, with `rig check` on a release build before and after. Put both lines in the PR body. The kernel32 loop is expected to go from about 38 to about 50 ns per iteration, and the `abs` loop (the compiler's own copy) not to move.
    ```rig
    printf :: (format: *u8, ..) -> s32 #foreign libc;
    GetCurrentProcessId :: () -> u32 #foreign libc;
    QueryPerformanceCounter :: (c: *s64) -> s32 #foreign libc;
    QueryPerformanceFrequency :: (c: *s64) -> s32 #foreign libc;
    abs :: (x: s32) -> s32 #foreign libc;
    seconds :: () -> float64 { c: s64; f: s64; QueryPerformanceCounter(*c); QueryPerformanceFrequency(*f); return cast(float64) c / cast(float64) f; }
    bench :: () -> s32 {
        N :: 2000000;
        sink: u32 = 0;
        t := seconds();
        for 0..N-1 { sink += GetCurrentProcessId(); }
        a := (seconds() - t) / N * 1e9;
        t = seconds();
        for 0..N-1 { sink += cast(u32) abs(cast(s32) it); }
        b := (seconds() - t) / N * 1e9;
        t = seconds();
        for 0..N-1 { sink += 1; }
        c := (seconds() - t) / N * 1e9;
        printf("ns per iteration: kernel32 call %.1f, own-copy abs %.1f, empty loop %.1f (%u)\n", a, b, c, sink);
        return 0;
    }
    X :: #run bench();
    main :: () {}
    ```
    Each `seconds()` itself calls `kernel32` twice, so after the change those calls flush too; they are outside the loops and don't count.

- [ ] **Step 7: Commit, push, Linux**
  ```bash
  git add src/os.h src/os_windows.cpp src/os_linux.cpp src/interp.cpp src/interp.h src/interp_c_functions.cpp tests/unit/test_os.cpp tests/unit/unit.cpp tests/unit/test_interp.cpp tests/runner.cpp tests/libraries/foreign_output_order modules/raylib/README.md docs/rig-spec.md
  git commit -m "Keep a library's output in order with a #run's printf on Windows"
  git push
  ```
  Then run the Linux block: all pass, `0 failed`, and `foreign_output_order` passes.

- [ ] **Step 8: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

### Task 2: A library's `exit` prints the diagnostics found so far (Decision 7)

**Files:**
- Modify: `src/os_windows.cpp` (`os_before_c_call`, `os_load_library`, the `ucrtbase.dll` lookup, the handler `os_exit_through_ucrtbase`), `src/os.h`, `src/diag.cpp` (`print_at_exit`'s comment), `src/interp.h`, `src/interp.cpp` (`interp_call_c`'s comment), `docs/rig-spec.md` (7.8's **Ending the compiler**, 10.8's `exit` sentence and the callback sentence).
- Test: `tests/runner.cpp`, `library_exit_test`, run four times: with `rig check` and with `bin/unit-tests --interpret`, each with the library's `exit` called directly and from a comparison the compiler's `qsort` calls.

- [ ] **Step 1: The failing test.** `library_exit_test` builds `.build/tests/c-link/leave.dll` (`libleave.so`) from a `rig_test_leave(line, status)` that `puts`es its line and calls the C runtime's `exit`, and checks a program with a type error whose constant's `#run` prints `p` and calls it. stdout and stderr are one pipe (`os_run_merged`), which must hold `p`, `bye`, then the type error, with status 4. On Windows both runs fail before the fix (the error is missing); on Linux both pass. The round-2 review added the comparison: the `#run` prints `p` and gives the library's `rig_test_compare_leave`, which `puts`es `compare bye` and calls `exit(5)`, to `qsort`. The pipe must hold `p`, `compare bye`, then the type error, with status 5. On Windows, with the handler registered only by `os_before_c_call`, both runs print only `compare bye`.
- [ ] **Step 2: The handler** (Decision 7), then the comments and the spec.
- [ ] **Step 3:** Mutation: the handler without its `ucrtbase.dll` flushes prints `bye` after the error, which the test catches; without its flushes of the compiler's streams, the comparison case prints `p` after `compare bye`, and without the registration in `os_load_library` it prints only `compare bye`, which the test catches under both `rig check` and `--interpret`. Then both hosts, debug and release.

## Questions for the maintainer

None. The issue's "Expected" settles the two choices that could have been the maintainer's: the target is the built program's order, so only `ucrtbase.dll` is flushed (Decision 3); and the narrower flush that skips `kernel32` buys 25-40 ns per call, and a write per line for code that prints between system calls, at the cost of more code and of `ExitProcess` keeping what `printf` wrote (Decision 2). After the review the maintainer kept the design, with its cost documented, and asked for Decision 7's fix in this PR.
