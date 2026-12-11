# rig lsp's foundation: the protocol, documents, programs and checks, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The first part of issue #311 (design section 4): `rig lsp`, a server over standard input and output that speaks JSON-RPC 2.0 with LSP's `Content-Length` framing, goes through LSP 3.17's lifecycle, picks UTF-8 or UTF-16 positions, keeps the editor's open documents through incremental edits, finds every program of the workspace, and checks each in a child process: after a 150 ms pause, the newest edit stopping a running check, killed at the time limit (10 s), at most 4 at once, a crash costing one check, the Workspace Trust flag passed through. The child is `rig lsp-check`, which #310 writes; until then every check ends without an answer, which is logged. Diagnostics and every query (the rest of #311, then #313-#315) read the answers this part keeps; none is published or answered here. Today `rig lsp` is `usage: ...`, status 2; after this plan an editor can start it, initialize it, edit documents and shut it down, and its log on stderr shows the programs it found and each check.

**Architecture:**
- **New files only**, so nothing clashes with #309 (`issue/309-name-links`, in progress), plus a few lines in shared files on lines #309 doesn't touch (Global Constraints):
  - `src/json.h`, `src/json.cpp`: a JSON reader into a tree and a writer (#310 writes its index with it);
  - `src/lsp_os.h`, `src/lsp_os_windows.cpp`, `src/lsp_os_linux.cpp`: threads, a lock with a wake-up, and a child process another thread can stop, reusing `os_windows.cpp`'s and `os_linux.cpp`'s pipe code (the unity build sees their `static` functions);
  - `src/lsp_text.h`, `src/lsp_text.cpp`: positions in UTF-8 and UTF-16, Rig's line and column, documents and their edits, file URIs;
  - `src/lsp_programs.h`, `src/lsp_programs.cpp`: the workspace scan and its programs;
  - `src/lsp_checks.h`, `src/lsp_checks.cpp`: the scheduler, a pure state machine;
  - `src/lsp.h`, `src/lsp.cpp`: the server: framing, messages, the event loop, the child's input and answer, `command_lsp`.
- **One process, a few threads, one owner of the state** (Decision 1). The main thread (the compiler's thread `main.cpp` starts) owns every piece of the server's state and is the only writer of stdout. Other threads only post events to a locked queue: the stdin reader (one framed message each), the scan thread (the workspace's files), and one worker per running check (the child's end and its parsed answer).
- **Programs by a scan, not by the checker** (Decision 5): each `.rig` file under the workspace folders is lexed with Rig's own lexer for its `#load` and `#import` strings, `main ::`, `#test` and `#import "Compiler"`; roots are the files no other project file reaches, plus the projects' own modules and `rig.main`.
- **The scheduler is pure** (`Checks`): requests, polls and finishes in, start and stop actions out, every time given by the caller. The server carries the actions out with real children, so the scheduler's rules are tested to the millisecond and the children with a stand-in, `bin/unit-tests --lsp-child`.
- **Six tasks**, each a commit run on both systems:
  1. JSON (Task 1);
  2. threads and a stoppable child (Task 2);
  3. positions, documents and URIs (Task 3);
  4. the protocol and the `rig lsp` command, with the runner's session tests (Task 4);
  5. the programs of the workspace (Task 5);
  6. the checks (Task 6).

**Tech Stack:** C++ (unity build), Win32 (SRW locks, condition variables, jobs, `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`) and POSIX (pthreads, `posix_spawn`, `poll`, process groups), unit tests (`tests/unit/test_json.cpp`, `test_lsp_os.cpp`, `test_lsp_text.cpp`, `test_lsp.cpp`, `test_lsp_programs.cpp`, `test_lsp_checks.cpp`), the runner's protocol tests (`tests/lsp/session/`), Markdown spec.

**Spec:** GitHub issue #311 (`gh issue view 311 </dev/null`), #310 for the child's side, design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md` sections 3 (the child's input and output), 4 (the server), Testing, "Settled after a builder's read" and "Left to the builder", and `docs/rig-spec.md`. These change:
- 10.1's command list (`:5892-5902`): `rig lsp [--stdio]`, after `rig check` (Task 4);
- 10.1, a paragraph **`rig lsp`** after **`rig check`**'s (`:5973`), and in 10.1's paragraph on `rig build`'s and `rig check`'s exit statuses, which lists the malformed command lines (`:6107`; `:6109`, after it, is the other commands' statuses), the malformed `rig lsp` lines (Task 4); Tasks 5 and 6 add their sentences to the **`rig lsp`** paragraph.

## Global Constraints

- **Base:** `main` at `cd1f9920`. Every line number below was checked there.
  - Branch `issue/311-lsp-foundation`, worktree `C:\dev\rig-wt\311` (WSL: `~/rig-wt/311`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-10-lsp-server-foundation.md`.
- **#309 runs in parallel** (branch `issue/309-name-links`, worktrees `C:\dev\rig-wt\309`, `~/rig-wt/309`). This work neither touches nor depends on what #309 changes:
  - never edited here: `src/parser.*`, `src/check.h`, `src/checker*`, `src/check_*`, `src/ast.*`, `src/diag.*`, `src/lexer.*`, `src/names.*`, `src/run.cpp`, `tests/unit/test_parser.cpp`, `test_checker.cpp`, `test_diag.cpp`, `test_names.cpp`, `names_mode.cpp`, `tests/names/`;
  - used, unchanged by #309: `lex` (`lexer.h:180`), `diag_add_file`, `diag_free` (`diag.h:88`, `:138`), `project_find` (`load.h:333`), `load_path`, `path_absolute`, `os_fold_case`, `module_places`, `cache_directory`, `build_stamp`;
  - shared files, each edit on lines #309's diff leaves alone (`git diff main...origin/issue/309-name-links`): `src/all.cpp` (ours at the end, after `bindings_clang.cpp`, `:65`; #309's after `check_generic.cpp`, `:30`), `tests/unit/unit.cpp` (ours: one block in `helper_mode` before `--sleep`, `:191`, and test files after `test_bindings_clang.cpp`, `:547`; #309's: the header `:1-16`, `main`'s `--names`, `:465-499`, `names_mode.cpp` after `interpret_mode.cpp`, `:505`, and `test_names.cpp` after `test_checker.cpp`), `tests/runner.cpp` (ours: a header paragraph before `:686`, `WHOLE_USAGE` and `COMMAND_CASES` `:5503-5803`, functions after `version_test` `:5964-6028`, calls after `:14498`; #309's hunks at `:86`, `:1075-1110` (`run_within` split into `run_as_written`), `:6467`, `:7031`, `:14250`), `CONTRIBUTING.md` (ours: the usage block `:45-54` and a bullet after `tests/debug`'s, `:119`; #309's: a bullet after `:103`). `src/main.cpp` and `docs/rig-spec.md` aren't in #309's diff.
  - **The machine is low on memory.** Before any build or test run, check that no `clang++`, `run-tests` or `unit-tests` of `C:\dev\rig-wt\309` (`Get-CimInstance Win32_Process | Where-Object CommandLine -like '*rig-wt*309*' | Select-Object Name, CommandLine`: by the command line, since `clang++`'s path is the shared `deps` one) or of `~/rig-wt/309` (`pgrep -af 'rig-wt/309'`) is running; if one is, wait and look again. Never run alongside one.
- **Unchanged:**
  - Every other command's behaviour and output, and `rig build`'s output byte for byte, but for the usage a malformed command line prints, which gains `rig lsp`'s line (as it gained each new command's; no expected-output file holds the usage: only `tests/runner.cpp`'s `WHOLE_USAGE` and `COMMAND_CASES` do).
  - `os.h`, `os_windows.cpp`, `os_linux.cpp`: the new OS code is in `lsp_os_*.cpp`, which call their `static` helpers (Decision 2).
  - The VS Code extension (#312 moves it onto the server), README and `site/` (a page comes with #316; README gets its line when the server is usable, #312).
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included. Each new header opens with what the file is for, as `load.h` and `package.h` do.
  - C-style C++, no STL, no exceptions (`build.bat`'s `-fno-exceptions -fno-rtti`); allocation through `base.h`'s arenas, `Array` and `Table`.
- **Release notes:** a list in the PR body under `## Added`:
  - `rig lsp` starts Rig's language server, which editors run over its standard input and output (the Language Server Protocol 3.17). This version is its foundation: it initializes and shuts down as the protocol says, takes UTF-8 positions when the editor offers them and UTF-16 otherwise, keeps the editor's unsaved texts through incremental edits, finds every program of the workspace (the files no other file loads, test and build programs, the project's own module, the `main` setting; the `exclude` setting's globs leave files out), and checks each in a child process after a pause in typing, a newer edit stopping a check that runs, at most 4 at once, a check that runs past its time limit (10 s) stopped. It publishes no errors and answers no questions yet: those come with the next versions (#311).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-311` on Windows, `~/rig-scratch/cache-311` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\311`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\311\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-311"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/311`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/311 issue/311-lsp-foundation` (it exists already). Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/311 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-311
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\311\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - The VS Code extension's tests (`node editors/vscode/test/check.js`) don't change: nothing here reaches the extension.
  - New `.in`, `.out` and `.exit` files are LF (`.gitattributes`: `* text=auto eol=lf`).
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Part of #311` (not `Fixes`: diagnostics and queries remain) and the `## Added` list.
  - Label `tooling` (the issue's; "Tooling and editor" in `.github/release.yml`). Milestone `7: Tools` (the issue's).
  - Push after each commit. If `main` moves (#309 landing), `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `cd1f9920`, 2026-12-10)

The probes used a prototype: a copy of the repository without `.git`, with a rough JSON reader and writer, `lsp_run_child` on both systems, a server with framing, the lifecycle, documents and a scheduler, and a scan, built debug on Windows and in WSL. None of its files is in the repository: the tasks write out what they need.

1. **Processes today.** `os_run_with_input` and its family (`os.h:269-295`) run a child to its end with a timeout, from the calling thread, and nothing else can stop them. Windows (`os_windows.cpp:747-918`, `run_process` from `:761`, the wrappers `:1024-1035`): `CreatePipe`, a job when there's a timeout (`TerminateJobObject` kills the tree), one thread per pipe (`read_pipe`, `write_pipe`, `:672-715`, because anonymous pipes can't be waited on), `time_left` (`:717`), `append_quoted` (`:640`), `to_wide` (`:24`), `os_fail` (`:18`). Linux (`os_linux.cpp:493-680`, `run_process` from `:507`, the wrappers `:783-794`): `pipe2(O_CLOEXEC)`, `posix_spawnp` with a process group of its own when there's a timeout (`kill(-pid, SIGKILL)` kills the tree), a `poll` loop, `read_some` (`:469`), `milliseconds_now` (`:480`); it ignores SIGPIPE process-wide while it writes, "so os_run_with_input shouldn't run in two threads at once" (`:583-588`). `rig test` stops its child's tree the same ways (`os_run_attached`, `:704-781`, Windows `:934-1022`). Threads: `os_run_on_stack` only (start and wait). `os_last_error` is a plain global on both systems (`os_windows.cpp:16`, `os_linux.cpp:23`).
2. **Handles leak between children started at once on Windows.** `CreateProcessW(..., TRUE, ...)` gives the child every inheritable handle of the process, so a child started while another thread holds the write end of another child's pipe keeps that pipe open. Prototype, 8 children at once, one sleeping 3 s and 7 echoing: without `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, 6 or 7 of the 7 quick ones took 3,062-3,125 ms (they waited for the slow one's end), in three runs out of three; with it, 47-78 ms. On Linux `pipe2(O_CLOEXEC)` already prevents it: 1-51 ms.
3. **SIGPIPE on Linux.** A child that exits without reading its input (`unit-tests --fail-with 3` given 8 MiB) killed the prototype's `unit-tests` with SIGPIPE (status 141) when `lsp_run_child` ran on a thread that didn't block it. Blocking SIGPIPE in the calling thread for the call's duration (`pthread_sigmask`), and taking the pending signal with `sigtimedwait` after an `EPIPE`, fixed it: exit 3, the process alive. A child started from such a thread inherits its mask, so `posix_spawn` is given `POSIX_SPAWN_SETSIGMASK` (empty) and `POSIX_SPAWN_SETSIGDEF` (SIGPIPE).
4. **The stoppable child, measured** (prototype `lsp_run_child`, debug): 8 MiB in and out 93 ms (Windows), 60-67 ms (Linux); a 300 ms time limit ended at 328 ms / 301 ms; a stop from another thread 200 ms in ended at 219 ms / 200 ms; a crash's status is `0xC0000005` (as an `s32`, -1073741819) on Windows and 139 (128 + SIGSEGV) on Linux, reported as an ordinary exit.
5. **The server, prototyped**, run with a stand-in child: with 6 programs and children that sleep 1 s, three edits 300 ms apart then one after 1.5 s gave 18 starts, 14 stopped, at most 4 at once, each later edit stopping the running ones at once. `exit` with a check running and stdin still open ended the server in 8 ms (Windows) and 12 ms (Linux), the child stopped. In that run, the two programs that weren't running when the edits came were started last: every edit pushed every waiting program's pause back, and among equal ranks the lower index won. Hence Decision 7's order (the longest-unchecked first).
6. **The scan, prototyped** (Rig's lexer, `project_find` per file, debug build, Windows): rig-json (`C:\dev\rig-json`, 13 files, 3,290 lines) in 0.7-1.1 ms of listing and 7.5-12.2 ms of lexing, giving exactly the design's two programs: `module module.rig` (beside `rig.lock`'s `module json`, imported by `tests/main.rig`) and `tests/main.rig`, which loads the files with `#test` procedures. Rig's own repository: 412 directories, 871 files, 43,215 lines, in 260 ms of listing and 289 ms of lexing, and 794 roots (each of `tests/run/*.rig`, `tests/errors/*.rig`, `examples/*.rig` is a program of its own): see "Settled by the maintainer" (the `exclude` setting).
7. **Lines.** Rig ends a line at LF or CRLF, a lone CR is white space, and columns are bytes, counted after a byte-order mark on line 1 (spec 2.2, `docs/rig-spec.md:109-111`). LSP ends one at `\n`, `\r\n` or `\r`, and counts UTF-16 code units unless both sides agree on UTF-8 (`positionEncoding`, LSP 3.17). So a Rig position becomes an LSP one through its byte offset (Decision 9).
8. **The editor's side today.** The live check runs `rig` in the workspace folder, or the file's directory without one (`editors/vscode/extension.js:267-269`, `:1201`); `rig.checkTimeout` is in seconds, `0` for no limit (`package.json:288-294`); `rig.main` is per workspace folder, relative to it (`:295-300`); `program.js:33-100` (`declaresMain`) judges `main ::` at brace depth 0, outside comments and strings.
9. **The usage** is in `src/main.cpp:7-18`, `tests/runner.cpp`'s `WHOLE_USAGE` (`:5503-5512`, "as spec 10.1 gives it"), spec 10.1 (`:5892-5902`) and CONTRIBUTING's "Using rig" (`:45-54`, which has no `rig test` line). `editors/vscode/test/check.js:4067-4073` holds an old rig's usage on purpose, and doesn't change.
10. **The runner** normalises `\r\n` to `\n` in what `run` and `run_with_input` capture (`tests/runner.cpp:1081-1115`), which would break `Content-Length` frames: the session tests call `os_run_with_input` themselves. It knows `@VERSION@` for the `VERSION` file's line: `version_file_line` (`:7813`, used at `:7881` and `:8410`), defined after `version_test` (`:5964-6028`), so the session functions placed after `version_test` declare it first (`static String version_file_line(Arena *a);`).
11. **Crash dialogs.** The runner and the unit tests' crashing helpers call `SetErrorMode(SEM_NOGPFAULTERRORBOX)` (`tests/runner.cpp:14191`, `tests/unit/unit.cpp:245`); a child inherits its parent's error mode. rig itself never sets it.

## Decisions

1. **Threads, not a poll loop, on both systems.** On Windows neither the editor's stdin nor a child's anonymous pipes can be waited on with `WaitForMultipleObjects` or read overlapped, which is why `os_windows.cpp` already reads each pipe on a thread of its own (Fact 1). Linux could `poll` everything, but one design on both keeps the server's logic one code path, and the threads are few: the stdin reader, the scan, one worker per running check (at most 4; on Windows each with its 3 pipe threads, as `os_run_with_input` has today). Every piece of state belongs to the main thread; the others post `Lsp_Event`s to one queue under one lock, and touch nothing else. So no other lock exists, and nothing a worker does can race with a message being handled. `os_last_error` is shared (Fact 1): an `os_` failure on two threads at once can name the other's reason. The workers don't use it (`lsp_run_child` reports its own, from the thread's `GetLastError`/`errno`); the scan's failures are only logged, so a wrong reason there is accepted.
2. **The OS code in new files**, `lsp_os_windows.cpp` and `lsp_os_linux.cpp`, after `os_*.cpp` in the unity build, calling their `static` helpers (`append_quoted`, `to_wide`, `read_pipe`, `write_pipe`, `Pipe_Reader`, `Pipe_Writer`, `time_left`, `os_fail`; `read_some`, `milliseconds_now`, `os_fail`, `os_last_error`): os.h's runners can't be stopped by another thread, and the maintainer's scope is new files. A later change may move them into `os.h`.
3. **A child another thread can stop** (`lsp_run_child`, Interfaces of Task 2):
   - Windows: three pipes; `STARTUPINFOEXW` with `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` naming the child's three ends, so a child inherits nothing else (Fact 2); `CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT` (no console window flashes under an editor that has none); a job with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, joined before it runs, so the child and what it starts die with the job, and so with the server if the server dies; the three pipe threads of `os_windows.cpp`; `WaitForMultipleObjects` on the process and the stop's event, with the time left; after the process, the pipes' threads (a grandchild may hold them), again with the stop and the time left; stopped or late, `TerminateJobObject`, then `CancelSynchronousIo` on the pipe threads as `run_process` does (`:889-898`).
   - Linux: `pipe2(O_CLOEXEC)` three times; `posix_spawn` with `POSIX_SPAWN_SETPGROUP` (group 0), `SETSIGMASK` (empty), `SETSIGDEF` (SIGPIPE), and `addchdir_np` for the directory; SIGPIPE blocked in the calling thread for the call and a pending one taken after `EPIPE` (Fact 3); one `poll` over stdout, stderr, the input (non-blocking, written as room comes) and the stop's pipe, with the time left; stopped or late, `kill(-pid, SIGKILL)` and `waitpid`; after the pipes end, `waitpid(WNOHANG)` every 10 ms with the stop and the time left, as `run_process` does (`:651-667`).
   - `Lsp_Stop` is an event (Windows, manual reset) or a pipe (Linux, non-blocking): `lsp_stop` sets it from any thread, any number of times; it is made before the worker starts and freed by the main thread after the worker's event, so it never dangles.
4. **The server is never stopped by what it runs.** `command_lsp` sets `SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX)` on Windows, which its children inherit, so a crashing `rig lsp-check` (or a crashing `#run` in it) never waits on a dialog box (Fact 11); on Linux it ignores SIGPIPE for the whole process, so an editor that closes the pipe ends the server through `EPIPE`, which ends its input, not by a signal; children get the default back (Decision 3). It writes nothing but protocol messages to stdout, with `WriteFile`/`write` on the handle, bypassing the C library's buffering and text mode; its log goes to stderr through `fprintf`.
5. **Programs by a scan, without the checker.** Roots must be known before anything is checked, so the checker can't find them; running today's `rig check` wouldn't either, since it prints diagnostics, not the files a program reads. The scan reads what decides roots and modes from each file's tokens, by Rig's own lexer (so comments, nested block comments, strings and escapes are as the compiler reads them), and nothing more:
   - `#load "PATH"`: the file `load_path` makes of it, absolute (`path_absolute`), wherever it is in the file (in any `#if` branch: a file any branch loads isn't a root);
   - `#import "NAME"` (NAME a module's name, `is_module_name`, `program` none): the file `module_find` gives, asked of the disk from the project of the program's main file, as the compiler asks it for every file of the program, on the importing file's side (the program's, or a lock line's whose copy in `modules/` it is: a library's copy sees only its own lock's names and rig's places): the project's own module, `PROJECT/module.rig`, when NAME is the lock's `module` line and that file is there (excluded or not), else `PROJECT/modules/NAME/module.rig` when its directory is named NAME byte for byte, and so on; when that's a scanned file, it's what the import reaches; a library's module in the cache or rig's own is no project file;
   - `#import "Compiler"`: the file may make a build program;
   - `main` followed by `::`, at the top level: every brace open around it is a branch of an `#if` itself at the top level (the `{` after `#if COND`, after `else`, or after `else #if COND`); a `main` inside a procedure, a struct or a string isn't;
   - `#test`, anywhere.
   A file's **project** is `project_find`'s, once per directory (cached until a `rig.lock` changes). Roots and modes (Task 5, Interfaces):
   - **Scan roots**: each scanned file that no program's main file reaches. Since what a file reaches depends on the program it's in, they're found from the outside in: what the project modules and `rig.main`'s files reach is covered first; then, round by round, the files no other uncovered file reaches (the source components of the graph of each file's `#load`s and own imports) are roots, but for one another such root's program reaches, and what each reaches is covered. Every file of a cycle of `#load`s that no other file reaches is a root.
   - **Mode**, over the files the root reaches, itself included (its **closure**): `program` when one declares `main`; else `build` when one imports `Compiler`; else `test` when one has `#test`; else `program` (it will say it has no `main`, which is true of a file nothing loads). A root named `module.rig` that is its project's own module or a `PROJECT/modules/NAME/module.rig` is `module`.
   - **Project modules**: each project's own `module.rig` (a lock with a `module` line, the file there) is a `module` program, reached or not (design: "plus the project's own module").
   - **`rig.main`** (the `main` setting): each path, made absolute from the first workspace folder, is a `program`, whatever the scan says.
   - **Open documents the scan doesn't hold**: a `file:` document under no workspace folder, or one the `exclude` setting leaves out ("Settled by the maintainer"; never added to the scanned files, so no program's closure reaches it), is a `program` of its own while it's open, unless it is a library's or rig's own (under `module_places`' places or the cache directory, `cache_directory`), which is never checked alone.
   - Order: scan roots by path (byte order of the path relative to its folder, `/` between names, as `program.js:101-115`, `pathOrder`, orders them), then project modules by path, then `rig.main`'s, then open documents'. A path already listed keeps its place; `rig.main`'s makes it `program`. A program keeps its id while its mode and folded path (`os_fold_case`) stay.
   - A file **belongs** to a program whose closure holds it. Task 6 asks for checks by that; #311's second part adds the files each answer lists (design section 4: "a file belongs to every program whose index lists it").
6. **What the scan walks:** each workspace folder, recursively, skipping every directory whose name starts with `.` (`.git`, `.build`, `.vscode`), every directory holding a `.rig-vendor` file (a vendored library's copy: `VENDOR_MARKER`, `load.h:437`), and rig's own module places and the cache directory when a folder holds them (Rig's repository holds `modules/`, the second of `module_places`' places for its `bin/rig`, `load.cpp:47-53`): those are libraries, never the project's; `.rig` files by `is_rig_file`; at most 10,000 files, then it stops and logs `rig lsp: stopped looking for .rig files at 10000`. It runs on a thread of its own at `initialized` and after `workspace/didChangeWorkspaceFolders`, reading the disk only; the main thread then scans each open document's text in place of its file's. A single file is scanned again on the main thread: an open document's text when a check is due (Task 6), a file named by `workspace/didChangeWatchedFiles` from the disk; a `rig.lock` named there drops the cached project of its directory and every file below it is scanned again. A `didChangeWatchedFiles` is read as one batch, its deleted paths first: a directory deleted takes the files below it away, costing nothing when the workspace holds none there (a count of files per directory says so), and a path under a directory the walk leaves out costs nothing either; the open documents' texts are put back, and the programs worked out, once per batch. Directories made are walked on the scan thread, as a folder is, once each (none below another), at most 100,000 directories (`rig lsp: stopped looking in the directories made at 100000 directories`), their files counted against the 10,000 but for those the workspace holds below them already; the paths that change while a scan or a walk runs wait for it, and the exit stops it. Each scanned file owns an arena, freed when it is scanned again or removed; lexing uses a scratch arena freed at once.
7. **The scheduler's rules** (`Checks`, Task 6):
   - A request names a program, the time it may start (`due`) and a rank (0: the program the editor answers from, the edited document's first program; 1: any other).
   - Idle, it becomes waiting. Waiting, its `due` becomes the request's (the newest request decides; a later edit pushes the pause back) and its rank the lower of the two. Running, it emits a stop for the running generation and is marked to run again at the request's `due`, with the lower rank.
   - A poll at `now` starts waiting programs whose `due` has come, while fewer than the limit run, in order: rank, then the earliest `finished_at` (never checked first: -1), then `due`, then id (Fact 5).
   - A finish (one for each start: a program runs once at a time, so the generation finishing is always its current one, which the scheduler asserts) frees the slot, records `finished_at`, and makes the program waiting again (if marked) or idle. It returns false for a forgotten program, whose answer is dropped, true otherwise.
   - Forgetting a program (it's gone from the workspace) emits a stop if it runs, and drops it at once otherwise; a running one is dropped at its finish, which only frees the slot.
   - The limit is `min(processors, 4)`, at least 1 (`lsp_processor_count`).
   - Who requests what, when (Task 6): every program at start (`due` now, rank 1) once the scan is in, and when the programs change, the new ones; after `didOpen`, `didChange` and `didClose`, the programs the document belongs to (`due` now + `checkDelay`, rank 0 for its first program); after `didChangeWatchedFiles` for a `.rig` file, the programs it belongs to (`due` now + `checkDelay`, rank 1), and for a `rig.lock`, every program of that project; after `didSave` in `onSave` mode, the document's programs (`due` now); after `runCompileTimeCode` turns from false to true, every program (`due` now). `check: off` requests nothing; `onSave` requests nothing on edits.
8. **The child's contract** (what #310's `rig lsp-check` meets; design section 3):
   - Command line: the server's own executable (`lsp_executable_path`), then `lsp-check`, nothing else. Directory: the workspace folder holding the main file, else the main file's directory (as the live check runs today, Fact 8).
   - Standard input, closed once written: one JSON object, keys in this order: `{"main":PATH,"mode":"program"|"test"|"module"|"build","run_compile_time_code":BOOL,"overlays":{PATH:TEXT,...}}`, each `PATH` absolute with the host's separators, `overlays` holding every open `file:` document's text, in the order they were opened.
   - Standard output: the index, one JSON object. The answer is: exit status 0 and an output that parses as a JSON object. Anything else is "no answer": the status, or why the output isn't one.
   - Standard error: anything else (a `#run`'s output, as design section 3 asks the child to arrange): the server logs it, each line as `rig lsp: PATH: LINE`, at most 64 KiB, then `rig lsp: PATH: ... (N more bytes)`.
   - It is killed, with whatever it started, when stopped or late; on Windows also when the server dies (the job). On Linux a server killed by SIGKILL can't kill it: #310's child should call `prctl(PR_SET_PDEATHSIG, SIGTERM)` first thing, exit if `getppid()` is then 1, and kill its own process group from that signal's handler (its spawning thread, the worker, outlives it, so the signal comes only when the server dies; "What #310 and #311's second part plug in" says how). Noted for #310; nothing here depends on it.
9. **Positions.** A document's text is bytes (UTF-8 as the client sends it). An LSP position becomes a byte offset by LSP's lines (`\n`, `\r\n`, `\r`) and the negotiated units; a character past the line's end is the line's end, a line past the text's end is the text's end, and a position inside a character (UTF-16: between a surrogate pair's halves; UTF-8: inside a multi-byte sequence) is that character's start. A byte that isn't valid UTF-8 counts as one unit in both. A byte-order mark at the text's start is no character of line 0 (editors drop it; the client's texts never hold one, a file read from the disk may), so offset 3 of a text that starts with one is `(0,0)`. Rig's line and column (1-based, bytes, Rig's lines, after a byte-order mark on line 1) become a byte offset by Rig's rules (`rig_offset`), and that offset an LSP position by LSP's (`lsp_position`), so a lone CR is a line to the editor and not to Rig, and both are right (Fact 7). #311's second part uses `rig_offset` then `lsp_position` for each diagnostic.
10. **URIs.** `file://` URIs only. Percent-escapes are decoded (`%zz` malformed: not a path). On Windows `file:///c%3A/x/y.rig` and `file:///C:/x/y.rig` are `C:\x\y.rig` (the drive letter upper-cased, `/` made `\`), and `file://server/share/y.rig` is `\\server\share\y.rig`; a path with no drive and no server isn't a Windows path. On Linux `file:///home/u/y.rig` is `/home/u/y.rig`, and a URI with a host isn't a local path. A path becomes `file:///C:/x/a%20b.rig` (Windows) or `file:///home/u/%C3%A9.rig` (Linux): every byte but the unreserved ones (`A-Z a-z 0-9 - . _ ~`), `/` and a drive's `:` percent-encoded, upper-case hex. A document keeps the URI the client gave, which is what anything about it is sent with later (#311's second part), so two spellings of one URI never meet.
11. **The protocol's answers** (Task 4):
    - Framing: header lines `Name: value\r\n`, names case-insensitive, then `\r\n`. `Content-Length` (decimal digits, at most 1 GiB) is required; `Content-Type` and any other header are ignored. A header that breaks these (no `Content-Length`, two, not a number, too big, a line without `:`, more than 8 KiB of headers) ends the server: its framing is lost. The input ending inside a message ends it too. Each message the server writes has the header `Content-Length: N\r\n\r\n` and nothing else (the runner's `lsp_bodies` takes no other).
    - Errors, `{"jsonrpc":"2.0","id":ID,"error":{"code":CODE,"message":TEXT}}`:
      - `-32700`, id `null`: `the message isn't JSON: ` and `json_parse`'s reason;
      - `-32600`: a message that is JSON but no request, notification or response (not an object, no `"jsonrpc":"2.0"`, a `method` that isn't a string, an `id` that isn't a number, a string or absent): `the message isn't a JSON-RPC 2.0 request or notification`, with its id when it has a valid one, else `null`;
      - `-32002` before `initialize`: `rig lsp isn't initialized yet` (a notification then is dropped, except `exit`);
      - `-32600` after `shutdown`: `rig lsp is shut down`; `-32600` for a second `initialize`: `rig lsp is initialized already`;
      - `-32602` for an `initialize` whose `params` isn't an object: `initialize's params must be an object`;
      - `-32601` for any other request it doesn't know, `$/` ones included: `unknown method 'METHOD'`.
    - A notification it doesn't know, or whose params are wrong, is dropped (the latter logged). A response from the client (an object with `id` and `result` or `error`, no `method`) is dropped (an error one logged).
    - `$/cancelRequest` is taken and dropped: every request is answered as it arrives in this part, so none is pending. #311's second part, whose rename may wait for checks, keeps waiting requests in a list this notification answers with `-32800`.
    - `exit`: status 0 after a `shutdown`, else 1. The input ending: 0 after a `shutdown`, else 1. A broken frame: 1.
    - The `initialize` result: `{"capabilities":{"positionEncoding":ENC,"textDocumentSync":{"openClose":true,"change":2,"save":{"includeText":false}},"workspace":{"workspaceFolders":{"supported":true,"changeNotifications":true}}},"serverInfo":{"name":"rig lsp","version":VERSION}}`, `ENC` `"utf-8"` when the client's `capabilities.general.positionEncodings` lists it, else `"utf-16"`, `VERSION` `build_stamp().version`.
    - After `initialized`, when the client's `capabilities.workspace.didChangeWatchedFiles.dynamicRegistration` is true, the server asks to watch: `{"jsonrpc":"2.0","id":"rig/watch","method":"client/registerCapability","params":{"registrations":[{"id":"rig/watch","method":"workspace/didChangeWatchedFiles","registerOptions":{"watchers":[{"globPattern":"**/*.rig"},{"globPattern":"**/rig.lock"}]}}]}}`.
12. **Settings**, from `initializationOptions` and again from `workspace/didChangeConfiguration`'s `params.settings.rig` (VS Code's `synchronize.configurationSection: "rig"`); a key that is absent keeps its value, one with the wrong type is logged and kept:
    - `runCompileTimeCode`, boolean, default `true` (design: "true when an editor doesn't say");
    - `check`: `"onType"` (default), `"onSave"` or `"off"`;
    - `checkTimeout`: seconds, a number, default 10, `0` for no limit (`rig.checkTimeout`'s meaning, Fact 8), read to the millisecond (`json_scaled(j, 3, ...)`);
    - `checkDelay`: milliseconds, an integer, default 150;
    - `main`: a path or a list of paths, absolute or relative to the first workspace folder (`rig.main`);
    - `exclude`: a list of globs relative to a workspace folder, default empty ("Settled by the maintainer"; read from Task 5 on, which adds it).
13. **The log** (stderr, `rig lsp: ` first): the start (version, encoding, folders, `runCompileTimeCode`), each scan (files, directories, milliseconds), the programs (`MODE PATH`, one a line, `program C:\p\main.rig`, whenever they change), each check's end: `checked PATH (MODE) in N ms`; `checking PATH took longer than T s and was stopped` (T from milliseconds, `10`, `0.3`, `1.25`); `rig lsp-check stopped without an answer (exit status N), checking PATH` (on Windows a status of `0xC0000000` and above in hex, `0xC0000005`); `rig lsp-check's output for PATH isn't a JSON object: REASON`; `couldn't start rig lsp-check for PATH: REASON`; and the child's stderr (Decision 8). A stopped check logs nothing. The design's two diagnostics (`checking took longer than 10 s and was stopped`, `rig lsp-check stopped without an answer (exit status N)`) are #311's second part, from the outcome each program keeps (`Program_Answer`).

## Review Focus

1. **Threads.** Only the main thread reads or writes `Lsp_Server`'s state and stdout; a worker owns its `Check_Run` until it posts it, and then never touches it again; `Lsp_Stop` lives until the main thread has the worker's event. Look for state read on a worker (a document's text read after the input was made), for an event posted after the loop stopped reading (exit waits for every worker), and for a lock held across a call that blocks.
2. **Children always end.** Every way a check ends (answer, no answer, crash, time limit, stop, server exit, server death on Windows) leaves no child or grandchild running and no handle or descriptor open. Pinned by `lsp_child_*` (Task 2) and `lsp_checks_exit_stops_the_children` (Task 6).
3. **Handle and signal hygiene** (Facts 2, 3): the handle list on Windows, the signal mask and defaults on Linux. Pinned by `lsp_child_eight_at_once` and `lsp_child_that_never_reads`.
4. **Positions** (Decision 9): surrogate pairs, a position inside a character, past a line's end, past the text's end, `\r\n` and lone `\r`, a byte-order mark. Pinned by Task 3's tables.
5. **The scan's roots and modes** (Decision 5): a file loaded only in an `#if` branch, `main` inside `#if` and inside a procedure, a project module imported or not, `modules/NAME`, vendored copies, two projects in one folder, a cycle.
6. **The scheduler's order** (Decision 7) and what each notification requests.

---

### Task 1: JSON

**Files:**
- Create `src/json.h`, `src/json.cpp`.
- Modify `src/all.cpp`: after `#include "bindings_clang.cpp"` (`:65`, the file's last line), a commented block that this and Tasks 2-6 extend:
  ```cpp
  // rig lsp, the language server (lsp.h), and JSON, which it speaks and which
  // rig lsp-check writes its index in (json.h); then the server's threads and
  // children (lsp_os.h), the host's, its documents (lsp_text.h), its programs
  // (lsp_programs.h), its scheduler (lsp_checks.h) and the server (lsp.h).
  #include "json.cpp"
  ```
- Create `tests/unit/test_json.cpp`; modify `tests/unit/unit.cpp`: `#include "test_json.cpp"` after `#include "test_bindings_clang.cpp"` (`:547`, the file's last line).

**Interfaces** (`src/json.h`):
- `enum Json_Kind { JSON_NULL, JSON_FALSE, JSON_TRUE, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT };`
- `struct Json_Member { String key; Json *value; };`
- `struct Json { Json_Kind kind; String text; Json **items; Json_Member *members; s64 count; };` — `text`: a number's text as written, a string's bytes with its escapes decoded; `items` an array's, `members` an object's in the order written, `count` theirs. Everything in the arena given to `json_parse`.
- `const s32 JSON_MAX_DEPTH = 512;`
- `bool json_parse(Arena *a, String text, Json **out, String *why)`: RFC 8259, the whole text one value with white space around it. False with `*why`, `byte N: MESSAGE`, N the 0-based offset where the problem is found. Messages, `X` being `'c'` for a byte from `!` to `~`, `the end of the text`, or `byte 0xNN` (lower-case hex) for any other:
  - `expected a value, found X`; `expected ':', found X`; `expected ',' or '}', found X`; `expected ',' or ']', found X`; `expected a string as a key, found X`; `expected '"', found the end of the text`; `expected a digit, found X`; `expected the end of the text, found X`;
  - `a control character (0xNN) in a string`; `'\' followed by X isn't an escape`; `'\u' needs four hex digits`; `invalid UTF-8 in a string`; `nested deeper than 512`.
  - A `\uD800-\uDBFF` followed by `\uDC00-\uDFFF` is one character; a lone surrogate is U+FFFD. Duplicate keys are kept.
- `Json *json_get(const Json *object, const char *key)`: the first member named `key`, or null (also for a null or non-object `object`).
- `bool json_string(const Json *j, String *out)`, `bool json_bool(const Json *j, bool *out)`: false for null or another kind.
- `bool json_s64(const Json *j, s64 *out)`: a number written as an integer (no `.`, no exponent) within `s64`.
- `bool json_scaled(const Json *j, s32 decimals, s64 *out)`: the number times 10^decimals when that is an integer within `s64` (exponents allowed): for settings in seconds read as milliseconds.
- `struct Json_Writer { Array<u8> out; bool after_value; };` and `json_begin_object`, `json_end_object`, `json_begin_array`, `json_end_array`, `json_write_key(Json_Writer *, String)`, `json_write_string(Json_Writer *, String)`, `json_write_s64`, `json_write_bool`, `json_write_null`, `json_write_json(Json_Writer *, const Json *)`, `String json_take(Arena *, Json_Writer *)` (the text, copied, the writer emptied). Compact, commas placed by `after_value`. A string escapes `"` and `\`, writes `\b \f \n \r \t` so, any other byte below 0x20 as `\u00XX` (lower-case hex), everything else as it is, but a byte that isn't part of valid UTF-8, written as U+FFFD (EF BF BD): the output is always valid JSON. A number is written as its `text`.

- [ ] **Step 1: Write the failing tests** (`tests/unit/test_json.cpp`):
  - `json_reads_every_kind_and_writes_it_back`: `{"a": [1, -2.5e3, true, false, null, "x"], "b": {}, "c": [], "d": ""}` parses, and written back is `{"a":[1,-2.5e3,true,false,null,"x"],"b":{},"c":[],"d":""}`; `json_get(j, "a")->count` is 6; `json_get(j, "z")` and `json_get(json_get(j, "d"), "x")` are null.
  - `json_reads_escapes`: `"\"\\\/\b\f\n\r\t\u00e9\ud83d\ude00\u0000"` is the 15 bytes `{'"','\\','/','\b','\f','\n','\r','\t',0xC3,0xA9,0xF0,0x9F,0x98,0x80,0x00}`, written back `"\"\\/\b\f\n\r\té😀\u0000"`; `"\ud83d"` is `EF BF BD`; `"\ude00x"` is `EF BF BD 78`; `"\ud83dA"` is `EF BF BD 41`; `"\ud83d\u0041"` is `EF BF BD 41`.
  - `json_refuses_with_a_place`, each text and its `why`:
    - `{"a":}` → `byte 5: expected a value, found '}'`;
    - `[1,]` → `byte 3: expected a value, found ']'`;
    - `01` → `byte 1: expected the end of the text, found '1'`;
    - `{"a" 1}` → `byte 5: expected ':', found '1'`;
    - `{"a":1 "b":2}` → `byte 7: expected ',' or '}', found '"'`;
    - `[1 2]` → `byte 3: expected ',' or ']', found '2'`;
    - `{1:2}` → `byte 1: expected a string as a key, found '1'`;
    - `"abc` → `byte 4: expected '"', found the end of the text`;
    - `"a\qb"` → `byte 2: '\' followed by 'q' isn't an escape`;
    - `"\u12G4"` → `byte 1: '\u' needs four hex digits`;
    - `"a` TAB `b"` → `byte 2: a control character (0x09) in a string`;
    - `"a` FF `"` (the byte 0xFF) → `byte 2: invalid UTF-8 in a string`;
    - `-` → `byte 1: expected a digit, found the end of the text`; `1.` → `byte 2: ...`; `1e+` → `byte 3: ...`;
    - `tru` → `byte 0: expected a value, found 't'`; the empty text → `byte 0: expected a value, found the end of the text`; `é` → `byte 0: expected a value, found byte 0xc3`;
    - 512 `[` then 512 `]` parses; 513 of each → `byte 512: nested deeper than 512`.
  - `json_reads_numbers`: `json_s64` of `0`, `-7`, `9223372036854775807`, `-9223372036854775808` gives them; of `9223372036854775808`, `1.0`, `1e2` and `"1"` it is false. `json_scaled(.., 3, ..)`: `10` → 10000, `0.3` → 300, `1.25` → 1250, `2e1` → 20000, `-0.5` → -500; `0.0001` false (not an integer); `1e30` false (too big).
  - `json_keeps_duplicate_keys`: `{"a":1,"a":2}` has `count` 2; `json_get` gives `1`; written back as it was.
  - `json_writes_strings_validly`: `"a\x01b"` → `"a\u0001b"`; `"\x7f"` written raw; `"a\xffb"` → `"a` EF BF BD `b"`; `"\xe2\x82"` (cut short) → EF BF BD EF BF BD; `"€"` (E2 82 AC) raw.
  - `json_writer_places_commas`: object `{"k":[1,true,null,"s",{}]}` built by calls is exactly that.
- [ ] **Step 2: Run them to see them fail** (they don't compile: no `json.h`).
- [ ] **Step 3: Write `json.h` and `json.cpp`.** Recursive descent with a depth count; the string reader with a fast path for strings without escapes (a view of the text, copied into the arena), and a validating UTF-8 check of each multi-byte sequence (the same rules as `utf8_valid`, `base.h:485`). The file's header says the subset of RFC 8259 it is (all of it), how surrogates and duplicate keys are taken, and why the writer never writes invalid JSON.
- [ ] **Step 4: Run everything on Windows.** All pass. Then commit (`Add a JSON reader and writer`), push, Linux.

---

### Task 2: Threads, a lock and a child another thread can stop

**Files:**
- Create `src/lsp_os.h`, `src/lsp_os_windows.cpp`, `src/lsp_os_linux.cpp`.
- Modify `src/all.cpp`: after `json.cpp`, `#ifdef _WIN32` / `#include "lsp_os_windows.cpp"` / `#else` / `#include "lsp_os_linux.cpp"` / `#endif`.
- Modify `tests/unit/unit.cpp`: in `helper_mode`, before `--sleep` (`:191`), `--lsp-child MODE [ARG]`, the stand-in for `rig lsp-check`, commented as such: it first reads its stdin whole (`os_read_stdin`), then:
  - `echo`: writes the input to stdout, `a #run printed this\n` to stderr, exit 0;
  - `sleep MS`: sleeps MS milliseconds, then as `echo`;
  - `exit N`: writes nothing, exit N;
  - `crash`: `SetErrorMode(SEM_NOGPFAULTERRORBOX)` on Windows (as `:245`), `setrlimit(RLIMIT_CORE, {0, 0})` on Linux (as `--touch-reserved` does, `:247-251`, so no core file is left in the directory it runs in), then writes through a `volatile` null pointer (so the compiler can't drop the write);
  - `garbage`: writes `not json\n`, exit 0.
- Create `tests/unit/test_lsp_os.cpp`; `unit.cpp`: `#include "test_lsp_os.cpp"` after `test_json.cpp` (it uses `test_os.cpp`'s `unit_tests_path`, included earlier).

**Interfaces** (`src/lsp_os.h`):
- `struct Lsp_Lock;` `Lsp_Lock *lsp_lock_make();` `void lsp_lock_free(Lsp_Lock *);` `void lsp_lock(Lsp_Lock *);` `void lsp_unlock(Lsp_Lock *);` `void lsp_wake(Lsp_Lock *);` (all waiters) `void lsp_wait(Lsp_Lock *, s64 milliseconds);` (with the lock held: until woken, the time passes (−1: never) or spuriously; callers loop on their condition). Windows: `SRWLOCK` and `CONDITION_VARIABLE`; Linux: a mutex and a condition variable on `CLOCK_MONOTONIC`.
- `bool lsp_thread_start(void (*fn)(void *), void *data)`: a detached thread, false with the reason for `os_error_message`.
- `s64 lsp_milliseconds()`: `GetTickCount64` / `milliseconds_now` (the clock the time limits use).
- `s32 lsp_processor_count()`: `GetSystemInfo` / `sysconf(_SC_NPROCESSORS_ONLN)`, at least 1.
- `String lsp_executable_path(Arena *)`: `GetModuleFileNameW` (grown until it fits) / `readlink("/proc/self/exe")`.
- `struct Lsp_Stop;` `Lsp_Stop *lsp_stop_make();` `void lsp_stop(Lsp_Stop *);` `void lsp_stop_free(Lsp_Stop *);` (Decision 3).
- `enum Child_End { CHILD_EXITED, CHILD_TIMED_OUT, CHILD_STOPPED, CHILD_NOT_STARTED };`
- `Child_End lsp_run_child(Arena *a, Array<String> argv, String directory, String input, s64 milliseconds, Lsp_Stop *stop, Process_Result *result, String *why)`: Decision 3. `argv[0]` a path, used as it is; `directory` empty for this process's; `milliseconds` 0 for no limit; `result->out`, `err`, `exit_code` (128 + the signal on Linux, as `os_run_for`), `timed_out`; `*why` set only for `CHILD_NOT_STARTED`, from this thread's own error code.
- `void lsp_stdio_binary()` (Windows: `_setmode` of the C library's `stdin` and `stdout` to binary, so nothing in the process ever reads or writes them as text; nothing on Linux), `s64 lsp_read_stdin(u8 *buffer, s64 size)` (0 at the end, a broken pipe included; -1 on an error), `bool lsp_write_stdout(String bytes)` (all of them, or false).

- [ ] **Step 1: Write the failing tests** (`tests/unit/test_lsp_os.cpp`, a helper `child_argv(a, mode, arg)` = `{unit_tests_path, "--lsp-child", mode, arg?}`; time limits generous for slow CI):
  - `lsp_child_echoes`: `echo` with `{"main":1}`, limit 10000: `CHILD_EXITED`, `out` `{"main":1}`, `err` `a #run printed this\n`, `exit_code` 0, `timed_out` false.
  - `lsp_child_eight_megabytes`: 8 MiB of `a`-`z` through `echo`, limit 30000: the same 8,388,608 bytes back.
  - `lsp_child_exit_status`: `exit 7`: `CHILD_EXITED`, 7, `out` empty.
  - `lsp_child_crash`: `crash`: `CHILD_EXITED`, `exit_code` `(s32)0xC0000005` on Windows, 139 on Linux.
  - `lsp_child_time_limit`: `sleep 10000`, limit 300: `CHILD_TIMED_OUT`, `timed_out` true, in under 2000 ms.
  - `lsp_child_stopped`: `sleep 10000`, no limit, `lsp_stop` from another thread (`lsp_thread_start`) after 200 ms: `CHILD_STOPPED` in under 2000 ms; `lsp_stop` again after it returns does nothing.
  - `lsp_child_grandchild_killed`: `unit-tests --spawn-sleeper 30` (an existing helper: starts `--sleep 30` holding the pipes, then exits), limit 500: `CHILD_TIMED_OUT` in under 2000 ms (the pipes end only because the tree was killed).
  - `lsp_child_eight_at_once` (Fact 2): 8 threads, one `sleep 3000`, seven `echo`, each with `hello`: every one `CHILD_EXITED`, each `echo` in under 2000 ms.
  - `lsp_child_that_never_reads` (Fact 3): `unit-tests --fail-with 3` given 8 MiB: `CHILD_EXITED`, 3, `err` `oops\n`, and the test goes on (the process isn't killed).
  - `lsp_child_in_a_directory`: `unit-tests --cwd` (an existing helper: prints its directory) with `directory` `.build`: `out` ends with `.build` (Windows `\.build`, Linux `/.build`) and a newline as `--cwd` prints it.
  - `lsp_child_not_started`: `argv[0]` `.build/no-such-program`: `CHILD_NOT_STARTED`, `why` not empty.
  - `lsp_lock_wakes_a_waiter`: a thread sets a flag and `lsp_wake`s after 100 ms; the test waits in a loop with `lsp_wait(lock, -1)` and sees the flag; then `lsp_wait(lock, 50)` with nothing to wake it returns after at least 40 ms.
  - `lsp_processor_count_and_path`: the count is at least 1; `lsp_executable_path` ends with `unit-tests.exe` (Windows) or `/unit-tests` (Linux).
- [ ] **Step 2: Run them to see them fail** (they don't compile).
- [ ] **Step 3: Write the three files** (Decision 3), each `static` helper of `os_*.cpp` it calls named in its header comment. The Linux file's SIGPIPE handling says why it blocks the signal in the thread rather than ignoring it process-wide (Fact 3: other threads, the tests' own).
- [ ] **Step 4: Run everything on Windows.** All pass. Then commit (`Add a child process another thread can stop`), push, Linux.

---

### Task 3: Positions, documents and URIs

**Files:**
- Create `src/lsp_text.h`, `src/lsp_text.cpp`; `src/all.cpp`: `#include "lsp_text.cpp"` after the `lsp_os` block.
- Create `tests/unit/test_lsp_text.cpp`; `unit.cpp`: after `test_lsp_os.cpp`.

**Interfaces** (`src/lsp_text.h`, Decisions 9 and 10):
- `enum Lsp_Encoding { LSP_UTF16, LSP_UTF8 };` `struct Lsp_Position { s64 line, character; };` (0-based, LSP's)
- `s64 lsp_offset(String text, Lsp_Position p, Lsp_Encoding e)`; `Lsp_Position lsp_position(String text, s64 offset, Lsp_Encoding e)` (an offset inside a character is that character's; past the end, the end).
- `s64 rig_offset(String text, s32 line, s32 col)`: Rig's 1-based line and byte column (spec 2.2), past a line's end its end, past the text the text's end.
- `struct Lsp_Document { String uri; String path; s64 version; Array<u8> text; };` (`path` empty for a URI that isn't a local file)
- `bool lsp_document_change(Lsp_Document *d, const Json *change, Lsp_Encoding e, String *why)`: one `TextDocumentContentChangeEvent`: with `range`, its start and end through `lsp_offset` (an end before the start is the start), replaced by `text`; without, the whole text. False with `why` (`a change needs a string 'text'`, `a range needs 'start' and 'end' positions`) and the document unchanged.
- `bool lsp_path_from_uri(Arena *a, String uri, String *path)`; `String lsp_uri_from_path(Arena *a, String path)`.

- [ ] **Step 1: Write the failing tests** (`tests/unit/test_lsp_text.cpp`), with `T` = `a` `é` (C3 A9) `😀` (F0 9F 98 80) `z\r\nline2\rline3\n`, 22 bytes: `a` 0, `é` 1-2, `😀` 3-6, `z` 7, `\r\n` 8-9, `line2` 10-14, `\r` 15, `line3` 16-20, `\n` 21:
  - `lsp_offsets`: UTF-16 `(0,0)`→0, `(0,1)`→1, `(0,2)`→3, `(0,3)`→3 (inside 😀: its start), `(0,4)`→7, `(0,5)`→8, `(0,99)`→8, `(1,0)`→10, `(1,5)`→15, `(2,0)`→16, `(2,1)`→17, `(3,0)`→22, `(9,0)`→22; UTF-8 `(0,1)`→1, `(0,2)`→1 (inside é), `(0,3)`→3, `(0,7)`→7, `(0,8)`→8.
  - `lsp_positions`: UTF-16 offset 0→`(0,0)`, 3→`(0,2)`, 5→`(0,2)` (inside 😀), 7→`(0,4)`, 8→`(0,5)`, 9→`(0,5)` (inside `\r\n`: the line's end), 10→`(1,0)`, 16→`(2,0)`, 22→`(3,0)`, 99→`(3,0)`; UTF-8 7→`(0,7)`, 2→`(0,1)`.
  - `rig_offsets`: in `\xEF\xBB\xBFab\ncd\re\n` (a BOM; 11 bytes: BOM 0-2, `a` 3, `b` 4, `\n` 5, `c` 6, `d` 7, `\r` 8, `e` 9, `\n` 10), `(1,1)`→3, `(1,2)`→4, `(2,1)`→6, `(2,4)`→9 (`e`: a lone CR isn't a line break for Rig), `(2,99)`→10, `(3,1)`→11 (the end); then in UTF-16 `lsp_position` of 9 is `(2,0)` (Rig's 2:4 is the editor's line 2), of 3 is `(0,0)` (the BOM is no character), and `lsp_offset` of `(0,0)` is 3, of `(0,1)` is 4.
  - `lsp_document_changes`: from `x := "é😀";\nmain :: () {}\n` (UTF-16): insert `!` at `(0,7)` → `x := "é!😀";...`; replace `(1,0)-(1,4)` with `start` → `...\nstart :: () {}\n`; delete `(0,0)-(1,0)` → `start :: () {}\n`; a range `(5,0)-(9,9)` with `// end` appends it; no range, text `y` → `y`; an end before its start inserts at the start; `{"range":...}` without `text` → false, `a change needs a string 'text'`, unchanged.
  - `lsp_uris` (host-specific): Windows: `file:///c%3A/dev/a%20b.rig` → `C:\dev\a b.rig`; `file:///C:/dev/x.rig` → `C:\dev\x.rig`; `file://server/share/x.rig` → `\\server\share\x.rig`; `file:///home/x.rig` → false; `C:\dev\a b.rig` → `file:///C:/dev/a%20b.rig`; `C:\é.rig` → `file:///C:/%C3%A9.rig`. Linux: `file:///home/u/a%20b.rig` → `/home/u/a b.rig`; `file://host/x.rig` → false; `/home/u/é.rig` → `file:///home/u/%C3%A9.rig`. Both: `untitled:Untitled-1`, `file:///x%zz.rig` and `https://x/y.rig` → false; a path made a URI and back is itself.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write `lsp_text.h` and `lsp_text.cpp`.** The header holds Decision 9's rules, with the lone CR's case and why positions go through offsets.
- [ ] **Step 4: Run everything on Windows.** All pass. Then commit (`Convert LSP positions and apply incremental edits`), push, Linux.

---

### Task 4: The protocol and the rig lsp command

**Files:**
- Create `src/lsp.h`, `src/lsp.cpp`; `src/all.cpp`: `#include "lsp.cpp"` last (Tasks 5 and 6 put theirs before it).
- Modify `src/main.cpp`:
  - `print_usage` (`:9-17`): `"       rig lsp [--stdio]\n"` after the `rig check` line;
  - `run_command`: after the `check` branch (`:69-73`), a `lsp` branch, commented (`rig lsp: the language server, over stdin and stdout (lsp.cpp)`), calling `command_lsp(&a, words, print_usage)`;
  - `#include "lsp.h"` with the others (`:3-5`).
- Modify `docs/rig-spec.md` 10.1: the usage block (`:5892-5902`), after `rig check ...`: `rig lsp [--stdio]`; after **`rig check`**'s paragraph (`:5973`), a paragraph:
  > **`rig lsp`** is Rig's language server, which an editor starts and talks to over its standard input and output with the Language Server Protocol 3.17: JSON-RPC 2.0 messages, each after a `Content-Length` header. It writes a log to its standard error, which editors show as the server's output, and nothing but messages to its standard output. `--stdio`, which some editors add, changes nothing. It takes positions in UTF-8 when the editor offers them, and in UTF-16 otherwise. It keeps the text of each document the editor has open, through every edit, in place of the file's. The settings it reads, from `initializationOptions` and from the `rig` section of a configuration change, are `runCompileTimeCode` (`true` unless the editor says otherwise; `false` in a workspace the editor doesn't trust), `check` (`onType`, `onSave` or `off`), `checkTimeout` (seconds, `0` for no limit, 10 by default), `checkDelay` (milliseconds of pause before a check, 150 by default) and `main` (a program's main file, or a list of them, relative to the first workspace folder). It doesn't yet publish diagnostics or answer questions about the code. After `shutdown` and then `exit` it exits with status 0; with 1 after an `exit` with no `shutdown` before it, when its input ends with no `shutdown`, and when a message's header isn't right (it then can't tell where the next message starts).
  
  and in the exit statuses paragraph's malformed command lines (`:6107`, not the last paragraph: `:6109` follows it), after ``anything but `--verbose` after `rig version`,``: ``anything but `--stdio`, once, after `rig lsp`,`` (the paragraph writes each word in backticks).
- Modify `CONTRIBUTING.md`: the usage block (`:45-54`): `rig lsp [--stdio]` after `rig check ...`; after the block's bullets, one: "- `bin/rig lsp` is the language server an editor starts (section 10.1 of the specification); its log, on stderr, says what it found and checked."; and after the `tests/debug/NAME.rig` bullet (`:119`), one for `tests/lsp/session/NAME.in` (Step 1's format, in a sentence or three).
- Modify `tests/runner.cpp` (Global Constraints' places):
  - the header, before "Then rig check on every program" (`:686`), a paragraph: the sessions and the framing cases (below), reported as `lsp session tests/lsp/session/NAME` and `lsp: CASE`;
  - `WHOLE_USAGE` (`:5503-5512`): `"       rig lsp [--stdio]\n"` after `rig check`'s line;
  - `COMMAND_CASES` (before `:5803`): `{"rig lsp with a file", {"lsp", "main.rig", nullptr}, 2, WHOLE_USAGE}` and `{"rig lsp --stdio twice", {"lsp", "--stdio", "--stdio", nullptr}, 2, WHOLE_USAGE}` (`err_start` is what stderr starts with: here all of it);
  - after `version_test` (`:5964-6028`), with `version_file_line` declared before them (Fact 10): `lsp_frames` (frames each line of a `.in`), `lsp_bodies` (reads `Content-Length: N\r\n\r\n` frames, exactly that header each, into lines; any other byte is a failure: `rig lsp wrote something that isn't a message at byte N`), `lsp_session_test`, `lsp_session_tests`, `struct Lsp_Frame_Case` and `LSP_FRAME_CASES`, `lsp_frame_test`;
  - in `main`, after `report("rig version --verbose", ...)` (`:14498`): `lsp_session_tests(&a, rig, &passed, &failed);` then the frame cases' loop.
- Create `tests/lsp/session/` (Step 1).
- Create `tests/unit/test_lsp.cpp`; `unit.cpp`: after `test_lsp_text.cpp`.

**Interfaces** (`src/lsp.h`; Tasks 5 and 6 add fields):
- `enum Frame_Result { FRAME_MORE, FRAME_MESSAGE, FRAME_BROKEN };`
- `Frame_Result lsp_frame_take(Array<u8> *buffer, String *body, String *why)`: the first whole message of `buffer` (its body copied to the heap, which the caller frees), removed from it; `FRAME_MORE` when the buffer holds less; `FRAME_BROKEN` with `why` (Decision 11): `a message's header has no Content-Length`, `a message's header has two Content-Length lines`, `Content-Length isn't a number: 'VALUE'`, `a message of N bytes is more than rig lsp takes (1 GiB)`, `a header line without ':': 'LINE'`, `a message's header is longer than 8192 bytes`.
- `enum Lsp_Event_Kind { LSP_EVENT_MESSAGE, LSP_EVENT_INPUT_ENDED, LSP_EVENT_INPUT_BROKEN, LSP_EVENT_SCANNED, LSP_EVENT_CHECKED, LSP_EVENT_QUIT_WHEN_IDLE };` (`SCANNED`: Task 5; `CHECKED`: Task 6; `QUIT_WHEN_IDLE`: for the unit tests, the loop returning, status 0, once no scan or check runs or waits)
- `struct Lsp_Event { Lsp_Event_Kind kind; String body; String why; void *data; };`
- `struct Lsp_Setup { Array<String> checker; s32 max_children; bool (*write)(void *, String); void *write_data; void (*log)(void *, String); void *log_data; };` (`checker`: `{lsp_executable_path(), "lsp-check"}` in `command_lsp`; `write`/`log`: stdout and stderr there, arrays in the tests)
- `struct Lsp_Server` (opaque outside `lsp.cpp` but for the tests, which include it whole): its setup, the queue (`Lsp_Lock *`, `Array<Lsp_Event>`), a scratch arena reset after each message, `enum Lsp_State { LSP_STARTING, LSP_RUNNING, LSP_SHUT_DOWN }`, `bool exited; int status;`, `Lsp_Encoding encoding`, `Array<Lsp_Document> documents`, `Array<String> folders`, `bool watch_files`, the settings (Decision 12).
- `Lsp_Server *lsp_server_make(const Lsp_Setup *)`, `void lsp_server_free(Lsp_Server *)`, `void lsp_post(Lsp_Server *, Lsp_Event)` (any thread), `void lsp_handle(Lsp_Server *, String body, s64 now)` (one message, main thread; every message it sends, answers and requests alike, is written with `setup.write` before it returns, so the unit tests that call it alone see them), `int lsp_loop(Lsp_Server *)` (events until `exit`, the input's end or break, or `QUIT_WHEN_IDLE`; the exit status), `int command_lsp(Arena *, Array<String> words, void (*usage)())` (`words` empty or `--stdio`, else the usage and 2; Decision 4; starts the reader thread, which posts each message and the input's end; logs the start; `lsp_loop`; it never frees the server, since the reader thread may still be blocked on stdin, and post, until the process ends).

- [ ] **Step 1: Write the failing tests.**
  - **`tests/unit/test_lsp.cpp`**:
    - `lsp_frames`: `Content-Length: 2\r\n\r\n{}Content-Length: 4\r\n\r\nnull` given a byte at a time: `FRAME_MORE` until the 23rd byte is in, then `{}`; then `FRAME_MORE` until the 48th, then `null`; given whole, both at once; `content-LENGTH:2\r\nContent-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n{}` → `{}`; a body holding `\r\n\r\n` (`Content-Length: 6\r\n\r\n[\r\n\r\n]`) → `[\r\n\r\n]`; each `FRAME_BROKEN` of Interfaces with its `why`: `Content-Type: x\r\n\r\n{}`, `Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}`, `Content-Length: 1x\r\n\r\n`, `Content-Length: 1073741825\r\n\r\n`, `Content-Length: 2\r\nnonsense\r\n\r\n{}`, 1366 `X: y\r\n` lines (8196 bytes) with no blank line.
    - `lsp_lifecycle`: a server with `write` into an array; `lsp_handle` of each `lifecycle.in` line gives the `lifecycle.out` bodies below (`@VERSION@` replaced by `build_stamp().version`), then `exited` and `status` 0.
    - `lsp_documents_follow_edits`: `initialize` (UTF-16), then `documents.in`'s didOpen and three didChanges, with the URI `file:///c%3A/p/a.rig` on Windows and `file:///p/a.rig` on Linux: the server's document holds `x := "é!😀";\nstart :: () {}\n`, version 4, and its `path` is `C:\p\a.rig` (`/p/a.rig`); the didChange of `never.rig` changes nothing; after `didClose` it's gone, and a second `didClose` changes nothing; the `untitled:` document is kept with an empty `path`. The same with `utf-8` positions and the insert at `(0,8)` (`é` is two bytes): the same text.
    - `lsp_settings`: `initializationOptions` `{"runCompileTimeCode":false,"check":"onSave","checkTimeout":0.5,"checkDelay":20,"main":"src/main.rig"}` with `rootUri` of `.build/tests/lsp/settings` gives `false`, `onSave`, 500, 20, and `main` that folder's `src/main.rig`, absolute; then `workspace/didChangeConfiguration` `{"settings":{"rig":{"runCompileTimeCode":true,"checkTimeout":"x"}}}` gives `true` and keeps 500 (the wrong type logged: `rig lsp: the setting checkTimeout must be a number of seconds`).
  - **`tests/lsp/session/`**, each `NAME.in` (one message a line; empty lines and lines starting with `//` skipped; `@WORKSPACE@` the `file:` URI of `tests/lsp/session/workspace`, absolute), `NAME.out` (the server's message bodies, one a line, `@VERSION@` for the `VERSION` file's line, `@WORKSPACE@` as above), `NAME.exit` (when not 0). The runner runs `rig lsp` from the repository's root with the `.in`'s messages framed on its stdin, within `TIMEOUT`, compares the bodies with the `.out` and the status with the `.exit`; stderr isn't compared (it's the log). With `I` = `{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"processId":null,"rootUri":null,"capabilities":{}}}`, `R16` = `{"jsonrpc":"2.0","id":1,"result":{"capabilities":{"positionEncoding":"utf-16","textDocumentSync":{"openClose":true,"change":2,"save":{"includeText":false}},"workspace":{"workspaceFolders":{"supported":true,"changeNotifications":true}}},"serverInfo":{"name":"rig lsp","version":"@VERSION@"}}}`, `R8` the same with `"utf-8"`, `S` = `{"jsonrpc":"2.0","id":9,"method":"shutdown"}`, `SR` = `{"jsonrpc":"2.0","id":9,"result":null}`, `X` = `{"jsonrpc":"2.0","method":"exit"}`, `N` = `{"jsonrpc":"2.0","method":"initialized","params":{}}` (the files hold them written out):
    - `lifecycle`: `I`, `N`, `S`, `X` → `R16`, `SR`.
    - `utf8`: `I` with `"capabilities":{"general":{"positionEncodings":["utf-16","utf-8"]}}` and `"id":"first"`, `N`, `S`, `X` → `R8` with `"id":"first"`, `SR`.
    - `utf16_only`: `"positionEncodings":["utf-32","utf-16"]` → `R16`, `SR`.
    - `before_initialize`: `{"jsonrpc":"2.0","id":1,"method":"textDocument/hover","params":{}}`, a didOpen, `S`, `X` → `{"jsonrpc":"2.0","id":1,"error":{"code":-32002,"message":"rig lsp isn't initialized yet"}}`, `{"jsonrpc":"2.0","id":9,"error":{"code":-32002,"message":"rig lsp isn't initialized yet"}}`; exit 1.
    - `after_shutdown`: `I`, `N`, `S`, `{"jsonrpc":"2.0","id":10,"method":"textDocument/hover","params":{}}`, `I` with id 11, a didOpen, `X` → `R16`, `SR`, `{"jsonrpc":"2.0","id":10,"error":{"code":-32600,"message":"rig lsp is shut down"}}`, `{"jsonrpc":"2.0","id":11,"error":{"code":-32600,"message":"rig lsp is shut down"}}`; exit 0.
    - `initialize_twice`: `I`, `I` with id 2, `S`, `X` → `R16`, `{"jsonrpc":"2.0","id":2,"error":{"code":-32600,"message":"rig lsp is initialized already"}}`, `SR`.
    - `initialize_params`: `{"jsonrpc":"2.0","id":1,"method":"initialize","params":[]}`, then `I` with id 2, `S`, `X` → `{"jsonrpc":"2.0","id":1,"error":{"code":-32602,"message":"initialize's params must be an object"}}`, `R16` with id 2, `SR`.
    - `exit_without_shutdown`: `I`, `N`, `X` → `R16`; exit 1.
    - `input_ends`: `I`, `N` → `R16`; exit 1. `input_ends_after_shutdown`: `I`, `N`, `S` → `R16`, `SR`; exit 0.
    - `unknown_methods`: `I`, `N`, `{"jsonrpc":"2.0","id":2,"method":"textDocument/hover","params":{}}`, `{"jsonrpc":"2.0","id":3,"method":"$/rig","params":{}}`, `{"jsonrpc":"2.0","method":"textDocument/didFrob","params":{}}`, `{"jsonrpc":"2.0","method":"$/cancelRequest","params":{"id":2}}`, `{"jsonrpc":"2.0","method":"$/setTrace","params":{"value":"off"}}`, `S`, `X` → `R16`, `{"jsonrpc":"2.0","id":2,"error":{"code":-32601,"message":"unknown method 'textDocument/hover'"}}`, `{"jsonrpc":"2.0","id":3,"error":{"code":-32601,"message":"unknown method '$/rig'"}}`, `SR`.
    - `malformed`: `I`, `N`, then `{"jsonrpc":"2.0","id":2,"method":`, `[1,2]`, `{"jsonrpc":"1.0","id":3,"method":"shutdown"}`, `{"jsonrpc":"2.0","id":4}`, `{"jsonrpc":"2.0","id":5,"method":7}`, `{"jsonrpc":"2.0","id":[6],"method":"shutdown"}`, `{"jsonrpc":"2.0","id":"rig/watch","result":null}`, `{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{"textDocument":{"uri":7}}}`, `S`, `X` → `R16`, `{"jsonrpc":"2.0","id":null,"error":{"code":-32700,"message":"the message isn't JSON: byte 33: expected a value, found the end of the text"}}`, then `{"jsonrpc":"2.0","id":ID,"error":{"code":-32600,"message":"the message isn't a JSON-RPC 2.0 request or notification"}}` with ID `null`, `3`, `4`, `5`, `null`, then `SR`.
    - `documents`: `I`, `N`, a didOpen of `file:///p/a.rig` version 1 with `x := \"é😀\";\nmain :: () {}\n`, a didChange version 2 inserting `!` at `(0,7)`, a didChange version 3 replacing `(1,0)-(1,4)` with `start`, a didChange version 4 with the range `(9,0)-(9,9)` and the text `""`, a didChange of `file:///p/never.rig`, a didClose of `a.rig`, a second didClose, a didOpen of `untitled:Untitled-1`, `S`, `X` → `R16`, `SR` (no answer to any notification; nothing breaks).
    - `watched_files`: `I` with `"capabilities":{"workspace":{"didChangeWatchedFiles":{"dynamicRegistration":true}}}`, `N`, the client's `{"jsonrpc":"2.0","id":"rig/watch","result":null}`, `{"jsonrpc":"2.0","method":"workspace/didChangeWatchedFiles","params":{"changes":[{"uri":"file:///p/a.rig","type":2}]}}`, `S`, `X` → `R16`, Decision 11's `client/registerCapability` request, `SR`.
    - `workspace`: `I` with `"rootUri":null,"workspaceFolders":[{"uri":"@WORKSPACE@","name":"workspace"}]`, `N`, `S`, `X` → `R16`, `SR`; `tests/lsp/session/workspace/` holds `main.rig` (`#load "world.rig";` and `main :: () { greet(); }`) and `world.rig` (`greet :: () {}`): from Task 5 on, the scan finds them and Task 6 checks `main.rig`, which (until #310) ends without an answer; the session still ends as written.
    - `empty`: an `.in` holding only a comment → nothing; exit 1.
  - **The frame cases** (`LSP_FRAME_CASES`, in the runner: what, `rig lsp`'s words, the raw input, the status, the bodies):
    - `a header with no Content-Length`: `Content-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n{}` → 1, nothing;
    - `a Content-Length that isn't a number`: `Content-Length: 1x\r\n\r\n{}` → 1, nothing;
    - `the input ends inside a message`: `Content-Length: 10\r\n\r\n{}` → 1, nothing;
    - `a header line without ':'`: `Content-Length: 2\r\nnonsense\r\n\r\n{}` → 1, nothing;
    - `headers in any case, with Content-Type, then shutdown and exit`: `I` framed with `content-length: N\r\nContent-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n`, then `S` and `X` framed as usual → 0, `R16`, `SR`;
    - `rig lsp --stdio`: words `--stdio`, `I`, `S`, `X` framed → 0, `R16`, `SR`.
- [ ] **Step 2: Run them to see them fail** (`rig lsp` is the usage, status 2, so every session fails on its status and output; the unit tests don't compile).
- [ ] **Step 3: Write `lsp.h` and `lsp.cpp`** (Decisions 4, 11, 12). The loop: under the lock, wait while the queue is empty (until the next wake-up time, from Task 6; −1 now); take every event; unlock; handle each (a message through `lsp_handle`, which writes what it sends); after `exit`, stop and wait as Tasks 5 and 6 add. The reader thread reads 64 KiB at a time, appends (bulk, not byte by byte), and posts each `lsp_frame_take` message; at a broken frame it posts `INPUT_BROKEN` with the reason (logged: `rig lsp: ` and it) and ends; at the end of the input, `INPUT_ENDED` (logged `the input ended inside a message` when bytes were left). The file's header comment walks a message through: the reader, the queue, `lsp_handle`, the writer.
- [ ] **Step 4: Run everything on Windows.** All pass. Then commit (`Add rig lsp: the protocol, its lifecycle and documents`), push, Linux.

---

### Task 5: The programs of the workspace

**Files:**
- Create `src/lsp_programs.h`, `src/lsp_programs.cpp`; `src/all.cpp`: before `lsp.cpp`.
- Modify `src/lsp.h`, `src/lsp.cpp`: the workspace in the server; the scan thread at `initialized` and `didChangeWorkspaceFolders`; `didChangeWatchedFiles`; the programs logged; `main` (Decision 12) and open documents feeding the programs.
- Modify `docs/rig-spec.md`: the **`rig lsp`** paragraph, before "It doesn't yet publish": "It finds the programs of the workspace's folders: each `.rig` file no other file there loads or imports is a program's main file, checked as a build program when it or a file it loads imports `Compiler` and none of them declares `main`, else as a test program when it has `#test` procedures or loads a file that does; so is each project's own module and the `main` setting's file. Directories whose names start with `.`, vendored libraries (section 10.9), and the files the `exclude` setting's globs match, relative to a workspace folder, are left out: an excluded file is checked, alone, only while it is open." (the settings' list in the paragraph gains `exclude`, a list of globs, empty by default).
- Create `tests/unit/test_lsp_programs.cpp`; `unit.cpp`: after `test_lsp.cpp`.

**Interfaces** (`src/lsp_programs.h`, Decisions 5 and 6):
- `enum Program_Mode { PROGRAM_MODE_PROGRAM, PROGRAM_MODE_TEST, PROGRAM_MODE_MODULE, PROGRAM_MODE_BUILD };` `const char *program_mode_name(Program_Mode);` (`program`, `test`, `module`, `build`: the child's words)
- `struct Lsp_Projects;` (the projects found, by folded directory: `Project` and `project_find`'s failure, in an arena of their own) `Lsp_Projects *lsp_projects_make();` `void lsp_projects_free(Lsp_Projects *);` `void lsp_projects_forget(Lsp_Projects *, String directory);` (a `rig.lock` changed there: every cached project at or below it)
- `struct Scanned_File { Arena arena; String path; String key; bool declares_main, has_tests, imports_compiler; Array<String> reaches; String project; bool project_module, modules_module; };` (`key`: `os_fold_case(path)`; `reaches`: absolute paths of project files; `project_module`: it is its project's own `module.rig`; `modules_module`: it is `PROJECT/modules/NAME/module.rig`)
- `void scan_text(Scanned_File *f, String path, String text, Lsp_Projects *projects)`: fills `f` (its arena made here) from `text`'s tokens (`lex` on a `Diagnostics` of its own, freed).
- `bool lsp_glob_match(String glob, String relative, bool windows)`: the `exclude` setting's globs ("Settled by the maintainer"), `relative` a path from the workspace folder: `*` within one segment, `**` across segments (none included), `?` one character; on Windows `\` and `/` both separate and case doesn't count.
- `struct Scan_Result { Array<Scanned_File *> files; s64 directories; s64 milliseconds; bool capped; Lsp_Projects *projects; };` `void scan_folders(Array<String> folders, Array<String> exclude, const Module_Places *places, String cache, Scan_Result *out);` (any thread; the disk only; it makes its own `Lsp_Projects`, `out->projects`, which `workspace_take_scan` takes over: the main thread's is never touched off it; `places` and `cache` are the directories Decision 6 skips, copied by the caller for the thread)
- `struct Lsp_Program { s64 id; String main; String key; Program_Mode mode; Array<String> files; };` (`files`: its closure's keys)
- `struct Lsp_Workspace { Array<String> folders; Array<String> mains; Array<String> exclude; Table<Scanned_File *> files; Lsp_Projects *projects; Array<Lsp_Program> programs; s64 next_id; Module_Places places; String cache; };` (`base.h`'s `Table` has no removal and doesn't copy its keys: a removed file's value becomes null, skipped by every walk, and each key is copied into an arena of the workspace's, since a `Scanned_File`'s own arena goes when it is scanned again)
- `void workspace_take_scan(Lsp_Workspace *, Scan_Result *)`, `void workspace_rescan_file(Lsp_Workspace *, String path, String text, bool exists)` (a path under no folder, in a directory the walk skips, or one `exclude` leaves out is ignored, as the scan would ignore it), `void workspace_lock_changed(Lsp_Workspace *, String lock_path)` (the files below it read again from the disk, Decision 6).
- `bool workspace_programs(Lsp_Workspace *, Array<String> open_paths, Array<s64> *added, Array<s64> *removed)`: recomputes `programs` (Decision 5's order and ids) from the files, `mains` and the open documents' paths; true when anything changed, with the ids added and removed.
- `void workspace_programs_of(Lsp_Workspace *, String path, Array<s64> *ids)`: the programs whose closure holds `path`, in `programs`' order.
- `bool workspace_is_library(Lsp_Workspace *, String path)`.

- [ ] **Step 1: Write the failing tests** (`tests/unit/test_lsp_programs.cpp`). Each case writes a workspace under `.build/tests/lsp/NAME` (emptied first; Rig's repository has no `rig.lock` above it), scans it, and checks `dump(workspace)` (named `programs_dump` in the code: `ast.cpp` has a `static dump` of its own in the unity build): a line for each program, `MODE MAIN: FILE, FILE`, paths relative to the folder with `/`, files sorted:
  - `programs_of_a_library_project` (rig-json's shape, Fact 6): `rig.lock` `rig.lock 1\nmodule json\n`; `module.rig` `#load "src/parse.rig";`; `src/parse.rig` `parse :: () {}`; `tests/main.rig` `#import "json";\n#load "parse_tests.rig";`; `tests/parse_tests.rig` `test_parse :: (t: *int) #test {}` →
    ```
    test tests/main.rig: module.rig, src/parse.rig, tests/main.rig, tests/parse_tests.rig
    module module.rig: module.rig, src/parse.rig
    ```
  - `programs_modes`: `a.rig` `main :: () {}` (program); `b.rig` `#import "Compiler";\nbuild :: () {}` (build); `c.rig` `#load "c_main.rig";\n#import "Compiler";` with `c_main.rig` `main :: () {}` (program: a loaded file's `main`); `d.rig` `#if OS == .WINDOWS {\n    main :: () {}\n} else {\n    main :: () {}\n}` (program); `e.rig` `f :: () {\n    main :: () {}\n}` (program: no `main` at the top level, and nothing else either); `g.rig` `// main :: () {}\nx := "main :: ()";` (program, by the last rule) and `h.rig` `/* /* */ main :: () {} */` (program, same: a nested comment); `t.rig` `#load "t_tests.rig";` with `t_tests.rig` `x :: () #test {}` (test) →
    ```
    program a.rig: a.rig
    build b.rig: b.rig
    program c.rig: c.rig, c_main.rig
    program d.rig: d.rig
    program e.rig: e.rig
    program g.rig: g.rig
    program h.rig: h.rig
    test t.rig: t.rig, t_tests.rig
    ```
    and `scan_text`'s flags for each (`declares_main` true for `a`, `c_main`, `d`; false for `e`, `g`, `h`).
  - `programs_loaded_in_a_branch`: `main.rig` `#if OS == .LINUX { #load "linux.rig"; }\nmain :: () {}`, `linux.rig` `x :: 1;` → `program main.rig: linux.rig, main.rig` (a file any branch loads is no root).
  - `programs_of_modules`: `rig.lock` `rig.lock 1\n`; `main.rig` `#import "shapes";\nmain :: () {}`; `modules/shapes/module.rig` `#load "circle.rig";`; `modules/shapes/circle.rig`; `modules/unused/module.rig` `u :: 1;`; `modules/json/.rig-vendor` (empty) and `modules/json/module.rig` `j :: 1;` →
    ```
    program main.rig: main.rig, modules/shapes/circle.rig, modules/shapes/module.rig
    module modules/unused/module.rig: modules/unused/module.rig
    ```
  - `programs_skip_dot_directories`: `.build/x.rig` and `.git/y.rig` with `main`, and `main.rig` → only `program main.rig: main.rig`.
  - `programs_of_two_projects`: `a/rig.lock` `rig.lock 1\nmodule a\n`, `a/module.rig`, `a/main.rig` `#import "a";\nmain :: () {}`; `b/main.rig` `main :: () {}` →
    ```
    program a/main.rig: a/main.rig, a/module.rig
    program b/main.rig: b/main.rig
    module a/module.rig: a/module.rig
    ```
  - `programs_cycle`: `x.rig` `#load "y.rig";`, `y.rig` `#load "x.rig";` → `program x.rig: x.rig, y.rig` and `program y.rig: x.rig, y.rig` (unreached, each its own).
  - `programs_main_setting`: `src/main.rig` `#load "world.rig";` (no `main` written: a root, `program`), `src/world.rig`, and `main` = `src/world.rig` → `program src/main.rig: src/main.rig, src/world.rig` then `program src/world.rig: src/world.rig`.
  - `programs_follow_changes`: from `programs_of_a_library_project`, each step's whole dump, and its `added` and `removed` ids (a program whose mode or path changes is removed and added; the others keep their ids). Each step changes the disk as it says, then calls the function, since the last step's `workspace_lock_changed` reads the files below the lock from the disk again:
    - `tests/extra.rig` written (new, `main :: () {}`) and `workspace_rescan_file` of it adds it, first (by path):
      ```
      program tests/extra.rig: tests/extra.rig
      test tests/main.rig: module.rig, src/parse.rig, tests/main.rig, tests/parse_tests.rig
      module module.rig: module.rig, src/parse.rig
      ```
    - `tests/main.rig` written as `#import "json";` (its `#load` gone) and given that text:
      ```
      program tests/extra.rig: tests/extra.rig
      program tests/main.rig: module.rig, src/parse.rig, tests/main.rig
      test tests/parse_tests.rig: tests/parse_tests.rig
      module module.rig: module.rig, src/parse.rig
      ```
    - `tests/extra.rig` deleted and rescanned with `exists` false: the first line goes, `removed` its id;
    - `rig.lock` written as `rig.lock 1\n` and `workspace_lock_changed`: `json` is no module of the project any more, so `tests/main.rig`'s import reaches nothing of it, and `module.rig` is a root like any:
      ```
      program module.rig: module.rig, src/parse.rig
      program tests/main.rig: tests/main.rig
      test tests/parse_tests.rig: tests/parse_tests.rig
      ```
  - `programs_of_open_documents`: a document at `.build/tests/lsp/elsewhere/loose.rig` (under no folder) adds `program LOOSE: LOOSE` last, LOOSE its absolute path (the dump writes a path outside the folders whole); one at `Basic/module.rig` in `module_places`' second place (the repository's `modules/`, for `bin/unit-tests`) adds nothing, and `workspace_is_library` is true for it.
  - `programs_of_a_file`: in `programs_of_a_library_project`, `workspace_programs_of("src/parse.rig")` is the test program, then the module.
  - `programs_scan_cap`: not written as a test (10,000 files); the cap is a constant, `SCAN_MAX_FILES`, named in Decision 6 and the log.
  - `lsp_globs` ("Settled by the maintainer"): `*` within one segment (`tests/*.rig` matches `tests/a.rig`, not `tests/x/a.rig`), `**` across segments, none included (`tests/**` matches `tests/a.rig` and `tests/x/y/a.rig`; `**/gen.rig` matches `gen.rig`), `?` one character; on Windows `tests\**` matches `tests/a.rig` and `TESTS/A.RIG`, on Linux neither the `\` form nor the case.
  - `programs_exclude`: `programs_of_a_library_project`'s files with `exclude` `["tests/**"]` → only `module module.rig: module.rig, src/parse.rig`; then `tests/parse_tests.rig` open (`open_paths`; it loads nothing) → `program tests/parse_tests.rig: tests/parse_tests.rig` after it, as a loose file is (Decision 5: `program`, whatever it holds), gone again once it's closed.
  - The session test `exclude` (Settled): `workspace`'s messages with `"initializationOptions":{"exclude":["**/world.rig"]}` and a didOpen of `world.rig`: the answers are `workspace`'s, since this part publishes nothing; what the setting drops shows in the log, which Task 6's `lsp_checks_exclude` pins (the log's programs: `main.rig`, then `world.rig` alone while it is open).
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write `lsp_programs.h` and `.cpp`, and wire them into the server.** At `initialized`, with folders, the scan thread starts (`LSP_EVENT_SCANNED` carries the `Scan_Result`); the server then scans each open document's text over its file, computes the programs and logs them (Decision 13). `didOpen`/`didClose` change the open paths (a loose document's program comes and goes); `didChangeWatchedFiles` rescans (`type` 3: `exists` false) or forgets a project; `didChangeWorkspaceFolders` rescans everything, and so does an `exclude` setting change (Decision 12, read here); a `main` setting change recomputes. The scan thread can't be stopped and posts to the server's queue, so at `exit`, `INPUT_ENDED` or `INPUT_BROKEN`, `lsp_loop` waits for a running scan's `LSP_EVENT_SCANNED` (and frees its result) before it returns, as Task 6 waits for the checks: no thread posts to a server the unit tests free. The open document's text is scanned again in Task 6, when its check is due (not at every keystroke).
- [ ] **Step 4: The spec** (Files).
- [ ] **Step 5: Run everything on Windows.** All pass, the session tests unchanged (`workspace` now scans). Then commit (`Find every program of rig lsp's workspace`), push, Linux.

---

### Task 6: The checks

**Files:**
- Create `src/lsp_checks.h`, `src/lsp_checks.cpp`; `src/all.cpp`: after `lsp_programs.cpp`, before `lsp.cpp`.
- Modify `src/lsp.h`, `src/lsp.cpp`: the scheduler's requests (Decision 7), its actions carried out (`Check_Run`, the workers), the answers, the exit's stop and wait, the next wake-up in the loop.
- Modify `docs/rig-spec.md`: the **`rig lsp`** paragraph: "It checks each program in a child process of its own, `rig lsp-check`, with the editor's unsaved texts: every program once it has found them, and again when a file it holds changes, `checkDelay` milliseconds after the last edit; a newer edit stops a check that runs and starts it again, a check that runs past `checkTimeout` is stopped, and at most as many run at once as the machine has processors, up to 4. With `runCompileTimeCode` false, the child runs no compile-time code (section 7.8)."
- Create `tests/unit/test_lsp_checks.cpp`; `unit.cpp`: after `test_lsp_programs.cpp`.

**Interfaces:**
- `src/lsp_checks.h` (Decision 7):
  - `enum Check_State { CHECK_IDLE, CHECK_WAITING, CHECK_RUNNING };`
  - `struct Program_Check { s64 program; Check_State state; s64 due; s32 rank; s64 generation; s64 finished_at; bool again; s64 again_due; s32 again_rank; bool forgotten; };`
  - `enum Check_Action_Kind { CHECK_START, CHECK_STOP };` `struct Check_Action { Check_Action_Kind kind; s64 program; s64 generation; };`
  - `struct Checks { Array<Program_Check> programs; s32 limit; s32 running; Array<Check_Action> actions; };` (the caller takes and empties `actions`)
  - `void checks_request(Checks *, s64 program, s64 due, s32 rank)`, `void checks_forget(Checks *, s64 program)`, `void checks_poll(Checks *, s64 now)`, `bool checks_finished(Checks *, s64 program, s64 generation, s64 now)`, `s64 checks_next_wake(const Checks *)` (the earliest `due` of a waiting program while a slot is free; −1 for none), `bool checks_idle(const Checks *)`, `void checks_free(Checks *)`.
- `src/lsp.h`:
  - `enum Check_Outcome { CHECK_ANSWERED, CHECK_NO_ANSWER, CHECK_TIMED_OUT, CHECK_STOPPED, CHECK_NOT_STARTED };`
  - `struct Check_Run { s64 program; s64 generation; Array<String> argv; String directory; String input; s64 milliseconds; Lsp_Stop *stop; Arena arena; Child_End end; Process_Result result; String why; Json *index; Check_Outcome outcome; s64 took; };` (made by the main thread; the worker fills the rest and posts `LSP_EVENT_CHECKED`)
  - `struct Program_Answer { Arena arena; Json *index; s64 generation; Check_Outcome last; s32 exit_status; String why; };` per program: the newest answer (its arena the run's, taken over), and the last outcome, for #311's second part.
  - `String check_input(Lsp_Server *, const Lsp_Program *)`: Decision 8's JSON.

- [ ] **Step 1: Write the failing tests** (`tests/unit/test_lsp_checks.cpp`).
  - **The scheduler**, with a helper `trace(checks)` that writes and empties `actions` as `start P#G` / `stop P#G`, space-separated, and limit 2 unless said:
    - `checks_wait_for_the_pause`: request 1 at due 150: poll 0 → ``; poll 149 → ``; `next_wake` 150; poll 150 → `start 1#1`; `next_wake` −1 (nothing waits).
    - `checks_newest_request_decides`: request 1 due 150, request 1 due 250: poll 200 → ``; poll 250 → `start 1#1`.
    - `checks_an_edit_stops_a_running_check` (limit 1): request 1 due 0, poll 0 → `start 1#1`; request 1 due 300 → `stop 1#1`; poll 300 → `` (the stopped check holds its slot until its finish); `finished(1, 1, 310)` → true; poll 310 → `start 1#2`. And a finish that comes before the pause ends: request 1 due 400 → `stop 1#2`; `finished(1, 2, 320)`; poll 399 → ``; poll 400 → `start 1#3`.
    - `checks_limit`: requests 1, 2, 3 due 0; poll 0 → `start 1#1 start 2#1`; `next_wake` −1 (no slot); `finished(2, 1, 50)`; `next_wake` 0; poll 50 → `start 3#1`.
    - `checks_rank_first` (limit 1): request 1 due 0 rank 1, request 2 due 10 rank 0: poll 10 → `start 2#1`; and a request of a waiting program with a higher rank keeps the lower: request 3 due 20 rank 0, request 3 due 30 rank 1, `finished(2, 1, 30)`, poll 30 → `start 3#1`.
    - `checks_longest_unchecked_first` (Fact 5; limit 1): program 1 checked (`start 1#1`, finished at 100), then program 2 (`start 2#1`, finished at 200); then requests 2, 1 and 3, each due 300 rank 1: poll 300 → `start 3#1` (never checked); `finished(3, 1, 310)`, poll 310 → `start 1#2` (finished longest ago); `finished(1, 2, 320)`, poll 320 → `start 2#2`.
    - `checks_forget`: request 1 due 0, poll 0 → `start 1#1`; forget 1 → `stop 1#1`; `finished(1, 1, 10)` → false, and the slot is free: request 2 due 10, poll 10 → `start 2#1`; request 3 due 50 then forget 3 → `` and poll 50 → `` (a waiting one goes at once).
    - `checks_idle`: true at first; false after a request; false while running; true after the finish.
  - **The server with the stand-in child**, each with `checker` = `{unit_tests_path, "--lsp-child", MODE, ARG?}`, a workspace under `.build/tests/lsp/NAME` holding `main.rig` (`#load "world.rig";\nmain :: () {}`) and `world.rig` (`greet :: () {}`), `write` and `log` into arrays, the messages posted with `lsp_post`, `checkDelay` 10, then `QUIT_WHEN_IDLE`, and `lsp_loop` run on the test's thread:
    - `lsp_checks_run_the_child`: `echo`; `initialize` (`rootUri` the folder), `initialized`: one check of `main.rig`, `CHECK_ANSWERED`; its index (the echoed input) has `main` the absolute `main.rig`, `mode` `program`, `run_compile_time_code` true, `overlays` `{}`; the log has `rig lsp: program PATH` and `rig lsp: checked PATH (program) in ` and `rig lsp: PATH: a #run printed this`.
    - `lsp_checks_send_the_open_texts`: as above, then a didOpen of `world.rig` with `greet :: () { x := 1; }` and `QUIT_WHEN_IDLE` again: a second check, whose index's `overlays` maps the absolute `world.rig` to that text.
    - `lsp_checks_untrusted`: `initializationOptions` `{"runCompileTimeCode":false}`: `run_compile_time_code` false; then `didChangeConfiguration` with `true`: another check, with true.
    - `lsp_checks_crash_costs_one_check`: `crash`: `CHECK_NO_ANSWER`, exit status `0xC0000005` / 139, the log `rig lsp: rig lsp-check stopped without an answer (exit status 0xC0000005), checking PATH` (`139` on Linux); no index; the server goes on (a `shutdown` answered).
    - `lsp_checks_no_json`: `garbage`: `CHECK_NO_ANSWER`, the log `rig lsp: rig lsp-check's output for PATH isn't a JSON object: byte 0: expected a value, found 'n'`. `exit 0` (writes nothing): `... byte 0: expected a value, found the end of the text`.
    - `lsp_checks_time_limit`: `sleep 5000`, `checkTimeout` 0.3: `CHECK_TIMED_OUT` within 2 s, the log `rig lsp: checking PATH took longer than 0.3 s and was stopped`.
    - `lsp_checks_an_edit_stops_the_check`: `sleep 1000`; `main.rig` opened; after 400 ms (the loop on its own thread, the test posting), a didChange: the first run `CHECK_STOPPED`, the second `CHECK_ANSWERED` with the newer text in its overlays.
    - `lsp_checks_off_and_on_save`: `check` `off`: no check at all, at start, after a didOpen, a didChange or a didSave; `onSave`: the start's check runs, a didChange starts none, a `didSave` starts one (Decision 7).
    - `lsp_checks_exclude` (Settled): `echo`; `initializationOptions` `{"exclude":["**/world.rig"]}`: the log's programs are `program PATH/main.rig` alone, and one check, of it; a didOpen of `world.rig` adds `program PATH/world.rig`, checked alone (its index's `main` `world.rig`); after its didClose that program is gone.
    - `lsp_checks_exit_stops_the_children`: `sleep 5000`; once the check runs, `shutdown` and `exit` posted: `lsp_loop` returns 0 within 2 s, the run `CHECK_STOPPED`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write `lsp_checks.h` and `.cpp`**, then wire them: the requests of Decision 7; after each event and message, `checks_poll(now)` and the actions carried out (`CHECK_START`: the program's open document texts scanned again (Task 5), `check_input`, a `Check_Run`, a worker thread; `CHECK_STOP`: `lsp_stop`); `LSP_EVENT_CHECKED`: `checks_finished`, the outcome logged (Decision 13), an answer kept when it is the program's newest, the run freed; the loop's wait until `checks_next_wake`; at `exit`, `INPUT_ENDED` or `INPUT_BROKEN`, every running check stopped and its event awaited before `lsp_loop` returns. The worker: `lsp_run_child`; then, for an exit with status 0, `json_parse` of stdout into the run's arena (off the main thread: an index can be megabytes); the child's stderr cut to 64 KiB.
- [ ] **Step 4: The spec** (Files).
- [ ] **Step 5: Run everything on Windows**, then `build.bat release` and the same. All pass. Then commit (`Check rig lsp's programs in child processes`), push, Linux, then `./build.sh release` and the same.
- [ ] **Step 6: By hand**, on both systems: `rig lsp` started by hand with a session's messages piped in (`tests/lsp/session/workspace.in` framed by a few lines of shell), its stderr showing the scan, `program .../main.rig` and the check's end (`rig lsp-check stopped without an answer (exit status 2)` until #310); and the rig-json checkout (`C:\dev\rig-json`, `~/rig-json`) as a workspace folder: the log names its two programs (Fact 6).

## What #310 and #311's second part plug in

- **#310** adds `rig lsp-check` (a branch in `main.cpp`, its own file) that meets Decision 8: it reads the input with `json_parse`, writes the index with `Json_Writer`. Nothing here changes; the session test `workspace` and Task 6's by-hand step then show real answers.
- **#310's child and its own children on Linux.** `prctl(PR_SET_PDEATHSIG, SIGKILL)` kills `rig lsp-check` when the server dies, but not what it started: a `#run` that runs a program (`os_run`), a build program's workspaces, live on, since on Linux nothing kills a dead process's children (Windows' job, which the server puts each child in, kills them all). `lsp_run_child` already starts the child as a process group's leader (`POSIX_SPAWN_SETPGROUP`), and kills that whole group, `kill(-pid, SIGKILL)`, when it stops one; so `rig lsp-check` must take its parent's death as `SIGTERM` rather than `SIGKILL` (`prctl(PR_SET_PDEATHSIG, SIGTERM)`, then exit at once if `getppid()` is already 1), with a handler that does `kill(0, SIGKILL)`: the whole group, itself and every process it started that stayed in it, dies at once. A child that makes a group of its own (a `setsid` in a `#run`'s program) escapes it, as it escapes the server's stop; Linux has nothing short of a cgroup to hold those, and the design doesn't ask for one. Testable there as `test_lsp_os.cpp`'s `--run-child-and-wait` is: a server process killed by SIGKILL while its child runs a grandchild, then no grandchild left.
- **#311's second part** reads `Program_Answer`: the diagnostics of every program a file belongs to, deduplicated, positions through `rig_offset` and `lsp_position` (Decision 9) and mapped through the edits made since the index; the two diagnostics of Decision 13; each index's `files` joined to `workspace_programs_of`; the waiting requests `$/cancelRequest` answers. Its protocol tests extend `tests/lsp/session/` with the design's cases (a hanging `#run` at a short `checkTimeout`, a crashing child, an untrusted workspace, both encodings).

## Notes

- The prototype ran on Windows and Linux (WSL) for `lsp_run_child`, the server's lifecycle and scheduling; the scan only on Windows. The Linux blocks of each task are the scan's check there.
- `rig lsp` starts `rig lsp-check` children before #310 exists; each ends with the usage and status 2, logged. Nothing runs `rig lsp` until #312, which lands after #311 is done.

## Settled by the maintainer

1. **A workspace can leave files out of the scan: option (b).** A setting `exclude` (in `initializationOptions` and the configuration's `rig` section; `rig.exclude` in VS Code, wired up by #312): a list of globs relative to a workspace folder (`*`, `**`, `?`), default empty, whose files the scan leaves out. A glob that names a directory covers everything under it, as `.gitignore` and VS Code's `files.exclude` do (`examples`, `**/node_modules`), and the walk doesn't enter a directory every file of which is excluded: one a glob matches, or one whose `DIR/**` is a glob (`tests/**`); the scan's log line counts the directories it did walk. An excluded file is checked only while it is open, alone, as a loose file is (Decision 5), and references and rename don't search it. Task 5 gains the glob matcher, with unit tests (`*` within one path segment, `**` across segments including none, `?`, `\` and `/` both accepted on Windows, case-insensitive on Windows only) and a session test where `exclude: ["tests/**"]` drops `tests/` roots and an open excluded file is still checked alone. Rig's own `.vscode/settings.json` gets `"rig.exclude": ["tests/**", "examples/**"]` with #312, not here.
