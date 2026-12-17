# bin/run-tests --only: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Issue #332. `bin/run-tests [RIG] [-j N] [--only TEXT]...` runs only the tests whose reported name contains one of the `TEXT`s, plus the earlier jobs they need, and nothing else. The summary says the run was filtered and how many tests didn't run: `6 passed, 0 failed (--only tests/run/hello; 3675 not run)`. An `--only` that matches no test is an error that names it, before any test runs. Without `--only` the output, summary and exit code stay byte for byte what they are. A rig word that names no file, or a second rig word, is refused before anything runs, and `bin/unit-tests` refuses a filter that matches no test (both settled by the maintainer, below). CONTRIBUTING describes it, and `.vscode/tasks.json` gets "end-to-end tests: some".

**Architecture:**
- **The filter is a list transform** (`tests/jobs.h`, `tests/jobs.cpp`). `job_list_only` keeps the jobs whose name contains a text, and the jobs they need, transitively. It compacts the list in order and renumbers the needs. `run_jobs` and the scheduler don't change: they get a shorter list whose needs all point at kept, earlier jobs.
- **Two small helpers beside it.** `job_name_has` is the match: a substring, case-sensitive, and on Windows `\` and `/` are the same character. `only_option` reads `--only TEXT` at `args[*i]`, as `jobs_option` reads `-j N`. Both are unit tested without a process.
- **The runner** (`tests/runner.cpp` `main`). It collects the `--only` texts and builds the whole list as today. Then it filters the list, refuses texts that matched nothing (exit 2, stderr), and runs what is left. The summary line gets the `(--only ...; N not run)` suffix only when filtered.
- **Docs:** the runner's header comment, CONTRIBUTING "Tests" and "Working in VS Code", `.vscode/tasks.json`.
- **Two tasks**, each a commit run on both systems.

**Tech Stack:** C++ (unity builds), the job list of #334 (`tests/jobs.h`), unit tests (`tests/unit/test_jobs.cpp`), Markdown, VS Code's `tasks.json`.

**Spec:**
- GitHub issue #332 (`gh issue view 332 </dev/null`).
- `docs/superpowers/plans/2026-12-17-parallel-tests.md`, Decision 1: a job's `name` is "the name its `PASS`/`FAIL` line shows, which #332's `--only` will match. A job that prints only a `SKIP` line has the name it would pass under."
- `tests/jobs.h:1-37` (what a job is, its keys and needs), `tests/runner.cpp:1-4` and `:900-939` (usage, jobs).

## Global Constraints

- **Base:** `main` at `86181e18`. Every line number below was checked there.
  - Branch `issue/332-run-tests-only`, worktree `C:\dev\rig-wt\332` (WSL: `~/rig-wt/332`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-17-run-tests-only.md`.
- **Unchanged:**
  - Without `--only` (and with no rig word, or one rig word that names a file): every line, the order, the summary and the exit code. At the base that is 3681 tests on Windows and 3661 in WSL. Checked byte for byte against `main`'s runner (Task 2).
  - `run_jobs`, the scheduler and every job's keys, needs and alone flag.
  - `bin/unit-tests`' matching rule and its output for a filter that matches some test (only a filter that matches nothing changes: settled item 2), and CI's workflows (`ci.yml` runs `bin/run-tests` with no options).
- **Repository rules:**
  - Comments follow the files' style: what the code does and why, edge cases included.
  - C-style C++, no STL, no exceptions.
- **Release notes:** a list in the PR body under `## Added`:
  - `bin/run-tests --only TEXT` runs only the end-to-end tests whose names contain `TEXT`, and what they need. Several `--only`s run the tests that match any of them. The summary says how many didn't run, and a filter that matches nothing is an error (#332).
  - `bin/run-tests` refuses a rig that isn't there, or a second rig, before anything runs (`bin/run-tests session/hover` used to run every test against a rig named `session/hover`), and `bin/unit-tests` refuses a filter that matches no test (#332).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-332` on Windows, `~/rig-scratch/cache-332` on Linux.
  - **While working on a task,** run only what it touches: `.\bin\unit-tests.exe jobs` (`bin/unit-tests jobs`), and the runner with `--only` (Task 1, Step 4). The full suites run once, at the task's end.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\332`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\332\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-332"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/332`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/332 issue/332-run-tests-only`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/332 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-332
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests
    RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\332\deps\mesa-windows`. In WSL the window needs WSLg's display.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - The machine is short of memory: one build or one suite at a time, across both systems. Never two suites at once.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #332` and the `## Added` list.
  - Labels `enhancement` and `tooling`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `86181e18`, 2026-12-17)

The probes used a copy of the tree at `86181e18` without `.git`, built debug on both systems, with a prototype of this plan's filter (`job_list_only`, `job_name_has`, the option and the summary, as below).

1. **Every reported name is the job's name.**
   - The only `PASS`/`FAIL` line is `job_report`'s (`runner.cpp:1504-1512`), which prints `job->name`. No other code prints `PASS` or `FAIL` (`grep -n '"PASS \|"FAIL ' tests/runner.cpp`: those two lines).
   - Every name is known when the list is built. The directory sweeps list their directories in their `add_*` functions, before any job runs (`add_directory`, `:8142-8166`; `add_build_directory_tests`, `add_rig_test_cases`, `add_network_tests`, `:8173-8292`; the lsp sessions and indexes, `:6451`, `:7615`; tests/names, `:9121`; projects, `:9893`; libraries, `:10567`; bindings, `:10747`; spec examples, `:16246`, named `docs/rig-spec.md:LINE`; tests/debug, `:16543`). A directory that can't be listed is one job named after it (`add_failure`, `:1535-1539`).
   - A job reports one `PASS` or `FAIL` line, except a job that only skips.
2. **SKIP lines name things their own way.** `job_skip` (`:1515-1518`) prints any text. Five kinds of job can print only a `SKIP`:
   - tests/debug: `SKIP debug NAME: why` for the job `tests/debug/NAME` (`:16559-16561`), a text that doesn't contain the job's name;
   - the network lock cases: `SKIP network NAME: ...` for the job `NAME` (`:15828-15830`);
   - raylib's programs: `SKIP tests/raylib/NAME: why` for the job `tests/raylib/NAME` (`raylib_gate`, `:11406-11412`);
   - tests/bindings: `SKIP tests/bindings/NAME: ...` for the job of that name (`:10763-10766`);
   - a project's debugger run: `SKIP NAME: why` (`:9857`).

   Two more print a `SKIP` before their `PASS`: a library case's debugger (`debug tests/libraries/NAME`, `:10546-10547`) and a raylib program's (`debug tests/raylib/NAME`, `:11873`). So the job's name is the one thing every job has, and the name a skipped test would pass under.
3. **Needs** (`job_need`, `jobs.h:87-89`, an earlier job only, `jobs.cpp:27-30`). Every one in the runner:
   - each lock case but the network ones needs the archives' job (`:15822`), job 0 (`:16693`);
   - each project's `rig fetch` needs the archives' job and the fetch before it (`:9918-9919`). A project's programs need its fetch (`:9940`);
   - a project's debugger run needs its program's compiled run (`:9867`);
   - each `rig lsp-check untrusted DIR/NAME` needs `rig lsp-check DIR/NAME` (`need_trusted_checks`, `:9643-9662`);
   - a spec example whose `rig.lock` names a `file://` URL needs the last fetch (`:16304`). None does today.

   Chains are transitive: `tests/projects/via_hidden/...` needs via_hidden's fetch, which needs the three fetches before it and the archives' job.
4. **Hidden needs: none found.** The archives' job is alone, so every job after it ran after it at any `-j`. That hid any missing `job_need` from #334's runs. In the prototype every job's name was given to `bin/run-tests --only NAME`, one run each, and every run passed: all 3661 in WSL (164 s), and on Windows the 605 that are alone or in `lock`, `tests/projects`, `tests/libraries`, `tests/build`, `tests/test`, `tests/bindings`, `tests/network`, `tests/debug` or `lsp` (121 s). That includes the names with quotes and backslashes. So the needs of Fact 3 are all there are.
5. **What a filtered run costs.** Building the list and the setup before it (emptying `.build/tests/cache`, the `add_*` functions' directories) is the same as today. A filter that matches nothing is refused in 115 ms on Windows and 16 ms in WSL. Debug builds, default `-j`, wall time of the whole process:

   | `--only` | Jobs run | Windows | WSL |
   |---|---|---|---|
   | `tests/run/hello` | 6: compiled, interpreted, names, rig check, lsp-check trusted and untrusted | 275 ms | 46 ms |
   | `tests/errors/double_colon` | 5 (`double_colon_after_a_global`) | 108 ms | 30 ms |
   | `session/hover` | 3 (`hover`, `hover_plaintext`, `hover_preference`) | 120 ms | 37 ms |
   | `session/definition` | 1 | 287 ms | 97 ms |
   | `tests/projects/locked/tests/uses_greet` | 5: the archives, locked's fetch, compiled, interpreted, rig check | 442 ms | 140 ms |
   | `tests/projects/via_hidden/` | 10: the archives, four fetches, five of via_hidden's | 444 ms | 280 ms |
   | `fetch_fills_the_cache` | 2: the archives, the case | 315 ms | 105 ms |
   | `fetch_verify` | 2 on Windows, 3 in WSL (`fetch_verify_link` too) | 345 ms | 96 ms |
   | `tests/debug/defer` | 3 (`defer`, `defer_jumps`, `defer_return`) | 891 ms | 251 ms |

   The full run takes about 113 s on Windows and 36 s in WSL (#334's Fact 11).
6. **Names that hold a backslash.** On Windows only, six: `#caller_location's file in a file loaded from src\main.rig: '\' throughout`, `a workspace's object of sub\build.rig named with '\' throughout` (`:16904-16907`), `rig build -o out\: names a directory, refused before reading` (`:16924-16928`), and three of `COMMAND_CASES` (`:5793-5796`, `:5834-5845`, each reported as `rig: WHAT`, `:17017-17021`): `rig: --link of a directory with a trailing '\'`, `rig: a missing #library of a file named with '\': its path has '\' only` and `rig: a missing #load of a file named with '\': its path has '\' only`. Every other path in a name is written with `/`, on both hosts.
7. **The options today** (`runner.cpp:16638-16661`):
   - `jobs_option` reads `-j N` or `--jobs N` (`jobs.cpp:274-298`).
   - Any other word starting with `-` is refused: `bin/run-tests: unknown option '-x'`, exit 2.
   - The first other word is the rig. Later ones are ignored. So `bin/run-tests session/hover`, the unit tests' habit, runs every test against a rig named `session/hover`, and they all fail.
   - `jobs_option_refused_by_run_tests` (`test_jobs.cpp:454-482`) runs `bin/run-tests` beside `bin/unit-tests` with wrong options and checks exit 2, the stderr line and an empty stdout.
8. **The summary** (`runner.cpp:17046-17048`): `%lld passed, %lld failed`, then `, %lld skipped` when there are skips, then a newline. Exit 1 when anything failed, else 0 (`:17052`).
9. **`bin/unit-tests`' filter** (`unit.cpp:821-826`, `:1128-1149`): the first word that isn't `-j N` is the filter. A test is chosen when its name or its file contains it (`strstr`), case-sensitive. A second word is ignored. A filter that matches nothing prints `0 passed, 0 failed` and exits 0.
10. **No agent guidance in the repository.** There is no `CLAUDE.md`, `AGENTS.md` or other instructions file (`git ls-files | grep -i -E 'claude|agents|copilot|cursor|instructions'`: nothing). CONTRIBUTING is the one place that says how to run the tests: "Tests" (`:96-137`), "Working in VS Code" (`:144`), and "Rules for a change", "Tests, on both systems" (`:178`).
11. **VS Code** (`.vscode/tasks.json`): "unit tests: some" (`:32-41`) runs `bin/unit-tests ${input:testFilter}`. The input `testFilter` (`:64-69`) asks "Run the tests whose names, or files' names, contain:", default `base`. "end-to-end tests" and "end-to-end tests: one at a time" are `:42-61`.

## Decisions

1. **What `--only TEXT` matches:** the job's name, the name its `PASS` or `FAIL` line shows (Fact 1). A test that only skips is chosen by the name it would pass under, not by its `SKIP` text (Fact 2): `--only tests/debug/defer`, never `--only "debug defer"`.
   - **A substring, case-sensitive,** as `bin/unit-tests`' filter is (Fact 9). So `--only tests/run/hello` runs every test of that program: compiled, interpreted, names, `rig check`, both `rig lsp-check`s. `--only "interpreted tests/run/hello"` runs one. CONTRIBUTING says so, with examples.
   - **On Windows `\` and `/` are one character,** in both the name and the text, so `--only tests\errors\double_colon` works as PowerShell users type it. Every path in a name is written with `/` (Fact 6). The six Windows-only names with a `\` still match a text with either. On Linux a `\` is an ordinary character, as in a file name there.
   - **The group is not matched.** The issue asks for the reported name, and every group but `one-off` and `archives` is spelled in its tests' names already.
2. **What it pulls in:** every earlier job a chosen job needs, transitively (Fact 3). A pulled-in job runs, prints its own `PASS` or `FAIL` line, and is counted, as it is in a full run. If the archives can't be packed, `--only fetch_verify` must show why. The scan runs from the list's end to its start, marking each kept job's needs as kept. Needs always point earlier, so one pass is the closure.
3. **The kept list** keeps the jobs in their order, with their keys, alone flags and needs, renumbered to the kept indexes. So a filtered run prints its tests in a full run's order, and `-j` means what it means today: N workers, at most one a job (`run_jobs`, `jobs.cpp:219`). Alone jobs stay alone. A dropped job's `needs` are freed by `job_list_only`. Its name and data are the caller's (`runner_arena`), as today.
4. **The summary line.** Without `--only` it is byte for byte today's. With it, a suffix before the newline:
   - `N passed, M failed[, K skipped] (--only A[ --only B]...; R not run)`.
   - Each text as given, in the order given, unquoted, as the issue's example shows.
   - `R` is the number of jobs dropped: the list's count before the filter less after. It is tests, since every job is one test (Fact 1).
   - Exit code as today: 1 when anything failed, else 0.
   - Example: `2 passed, 0 failed (--only fetch_fills_the_cache; 3679 not run)`.
5. **A text that matches nothing is an error,** each such text named, before any test runs. Every `--only` must match on its own, so a typo among several is caught too.
   - `bin/run-tests: --only 'TEXT' matches no test`, one line per text that matches nothing, on stderr, then exit 2, as the option errors exit (Fact 7). Nothing on stdout.
   - It is decided after the list is built, so the setup before it (`main`'s directories, the emptied cache, the `add_*` functions' directories) has run. That is harmless and takes 16-115 ms (Fact 5).
6. **The option.** `--only TEXT`, as many as wanted, in any order with `-j N` and the rig: `bin/run-tests [-j N | --jobs N] [--only TEXT]... [RIG]`.
   - The word after `--only` is its text, whatever it is, as `-j` takes its word.
   - `--only` last, or with an empty text: `bin/run-tests: --only needs a text`, exit 2. An empty text would match every test, which is a run without `--only`.
   - `--only=TEXT` isn't taken. It is an unknown option, as `--jobs=4` is.
7. **Environment-gated tests.** A chosen test that is gated runs as it does in a full run. It skips (`SKIP`, counted) or, with `RIG_*_TESTS=required`, fails. `--only network_get` without `RIG_NETWORK_TESTS` prints `SKIP network network_get_rig_json: ...` and `0 passed, 0 failed, 1 skipped (--only network_get; N not run)`.
8. **Where the code goes.** `only_option`, `job_name_has` and `job_list_only` go in `tests/jobs.*`, beside `jobs_option`, so `test_jobs.cpp` tests them without a process. The summary's suffix and the refusal are `main`'s, tested by running `bin/run-tests` (as `jobs_option_refused_by_run_tests` does).
9. **`bin/unit-tests` refuses a filter that matches nothing** (settled, item 2): `bin/unit-tests: no test's name or file contains 'X'`, on stderr (as its `-j` refusal), exit 2, nothing run. Its matching rule doesn't change, nor `--in-file`'s run of a file none of whose tests match (`harness_in_file_runs_one_file` expects `in-file: 0 passed, 0 failed, 0 skipped`, exit 0). Task 2, Step 3 adds it.
10. **The rig word is checked** (settled, item 1). The loop refuses a second plain word as soon as it reads it: `bin/run-tests: one rig only, not 'a' and 'b'`, exit 2, so `a b` gets that line, not `no rig at 'a'`. After the loop, before `main`'s setup, a rig word that names no file is refused: `bin/run-tests: no rig at 'X' (to choose tests: --only X)`, exit 2, nothing on stdout. Only a rig given on the command line is checked: the default, `bin/rig`, is left as today. On Windows `X` and `X.exe` are both tried (`os_file_exists`): `CreateProcessW` adds `.exe` to a bare name it searches for, though a path with a slash is started as written (`os_windows.cpp:922-930`), so `bin/rig` passes the check and fails to start, as today; the check is a guard against a filter typed as a rig, not a test of whether the rig starts.
11. **Guidance for agents and people alike** goes in CONTRIBUTING, the one place that says how to run the tests (Fact 10). While working on something, run the tests it touches: `bin/unit-tests FILTER` and `bin/run-tests --only TEXT`. Run both whole suites before a push. No new agent-only file: the repository has none.

## Review Focus

1. **The closure** (Decision 2): a kept job's needs are all kept, transitively; a dropped job is needed by no kept job; renumbered needs point at the same jobs as before, and earlier. Pinned by Task 1's tests.
2. **Unchanged without `--only`:** the summary line and the output byte for byte (Task 2's comparison). `job_list_only` is never called without a text.
3. **Every text refused that matches nothing,** not just the first, and nothing run then.
4. **The match:** case-sensitive; the separator rule on Windows alone; an empty text never reaches it.
5. **The other refusals** (settled items 1 and 2): a missing rig, a second rig word and a `bin/unit-tests` filter that matches nothing each exit 2 before anything runs, and a valid run is unchanged.

---

### Task 1: --only: the filter, the option and the summary

**Files:**
- Modify `tests/jobs.h`: after `jobs_option` (`:133-139`), `only_option`, `job_name_has` and `job_list_only`, with comments. The header's opening comment (`:1-37`) gains a sentence: a list can be cut to the jobs some texts choose, and what they need (`job_list_only`), before it runs.
- Modify `tests/jobs.cpp`: after `jobs_option` (`:274-298`).
- Modify `tests/runner.cpp`:
  - the usage, `:1-4`: `bin/run-tests [-j N | --jobs N] [--only TEXT]... [RIG]`, and a sentence on `--only`;
  - the jobs paragraph, `:900-939`: a sentence on `--only` choosing jobs by name, with what they need;
  - `main`'s options, `:16638-16661`, the comment and the loop, with the second rig word refused, and after the loop the given rig checked (Decision 10);
  - after the list is built and before `run_jobs`, `:17044`: the filter and the refusal;
  - the summary, `:17046-17048`.
- Modify `tests/unit/test_jobs.cpp`: the header comment (`:1-10`) names `--only`'s parts; new tests after `jobs_option_refused_by_run_tests` (`:454-482`), which gains cases.

**Interfaces** (`tests/jobs.h`):
- `bool only_option(Array<String> args, s64 *i, Array<String> *only, String *why);`
  - At `args[*i]`, `--only TEXT`: true, `*i` past both, `TEXT` added to `*only`, `*why` empty.
  - `--only` last or with an empty text: true, `*i` past what was read, `*why` `--only needs a text` (constant, no arena), `*only` untouched.
  - Anything else: false, nothing touched.
- `bool job_name_has(String name, String text);` `name` contains `text`, byte for byte; on Windows a `\` in either is read as `/`. An empty `text` is contained in every name.
- `s64 job_list_only(Job_List *list, Array<String> only, Array<bool> *matched);`
  - Keeps the jobs whose names contain one of `only`'s texts (`job_name_has`), and every job a kept job needs, transitively, in the list's order, their needs renumbered.
  - Frees the dropped jobs' needs.
  - Adds `only.count` entries to `*matched`, entry k whether text k is in some job's name.
  - Gives how many jobs it dropped.
  - Called before `run_jobs` only.

- [ ] **Step 1: Write the failing tests** (`test_jobs.cpp`):
  - `jobs_only_option`: `--only x` → true, next 2, `only` = {`x`}; `bin/rig --only "a b" -j 4` read from 1 → true, next 3, `a b`; `--only -j` → true, text `-j`; `--only` last → true, next 1, `*why` `--only needs a text`, `only` empty; `--only ""` → the same, but next 2; `-j` and `lex` → false, nothing touched.
  - `jobs_name_has`: `tests/run/hello` has `run/hel`, `tests/run/hello`, and `""`, not `Tests/run` (case) or `hello!`. `tests/errors/x` has `tests\errors\x` on Windows only (`HOST_IS_WINDOWS`). `sub\build.rig` has `sub/build` on Windows only.
  - `jobs_only_keeps_what_is_needed`: a list of 7 jobs, `setup` (0), `fetch a` (1, needs 0), `fetch b` (2, needs 1), `test a` (3, needs 1), `test b` (4, needs 2), `other` (5, alone), `other b` (6, in the pool, holding `object:b`), every job but `other` in the pool, with `only` = {`test b`}:
    - 3 dropped (`test a`, `other`, `other b`), 4 kept, matched {true};
    - the kept names, in order, `setup`, `fetch a`, `fetch b`, `test b`;
    - needs renumbered: `fetch a` needs {0}, `fetch b` {1}, `test b` {2};
    - then `run_jobs` of the kept list with 4 workers (`jobs_run`): texts `0\n1\n2\n4\n`, every need ended before its job started (the `Jobs_Test` records, `t.start[4] > t.end[2]` and so on).
    - The jobs are `timed_job`s added with `job_add` under these names (`add_timed` names every job `timed`), `data` the `Jobs_Test`, `number` the job's index in the full list. `timed_job` prints its number, and `Jobs_Test` and `note_printed` record by it, so a kept job keeps its number through the renumbering: the texts and records name the jobs by their old indexes. `check_printed_in_order` expects numbers 0 to count - 1, so the texts are checked with `jobs_texts`.
  - `jobs_only_several_texts`: the same list, `only` = {`other`, `nothing`, `fetch b`}: kept `setup`, `fetch a`, `fetch b`, `other`, `other b`, in that order; `other` still alone; `other b` still holds its key; matched {true, false, true}; 2 dropped. And `only` = {`setup`}: the job only needed by others is chosen itself: kept {`setup`}, matched {true}.
  - `jobs_option_refused_by_run_tests` gains (each exit 2, stdout empty):
    - `--only` → `bin/run-tests: --only needs a text`;
    - `--only ""` → the same;
    - `--only no_test_has_this_name` → `bin/run-tests: --only 'no_test_has_this_name' matches no test`;
    - `--only "rig version" --only no_test_has_this_name --only nor_this` → two lines, naming the second text and then the third;
    - `session/hover` → `bin/run-tests: no rig at 'session/hover' (to choose tests: --only session/hover)` (Decision 10);
    - `a b` → `bin/run-tests: one rig only, not 'a' and 'b'`.

    The table's rows become a word list, so a row can have up to six words. Each expected stderr line ends as `HARNESS_LINE` writes it (`\r\n` on Windows).
  - `run_tests_only_runs_its_tests`: `bin/run-tests --only fetch_fills_the_cache -j 2`, through `os_run_for` with 120 s. Exit 0. Stdout:
    ```
    PASS tests/archives, packed into .build/tests/archives
    PASS fetch_fills_the_cache
    2 passed, 0 failed (--only fetch_fills_the_cache; N not run)
    ```
    N a number over 3000, read from the line; each line ends as `HARNESS_LINE` writes it (`\r\n` on Windows). This is the one test in the unit tests that runs end-to-end jobs: it shows the needed job pulled in, printed and counted, and the suffix. It writes only what a full run writes, under `.build/tests` (the archives, `.build/tests/lock/fetch_fills_the_cache`, the runner's cache), which no unit test file uses. Nor do they use the directories the runner's `add_*` functions make or empty (`.build/tests/build`, `test`, `projects`, `spec`, `libraries`, `bindings`, `check`): `grep -rnE '\.build/tests/(build|test|projects|spec|libraries|bindings|check|lock|archives|cache)\b' tests/unit` finds none.
- [ ] **Step 2: Run them to see them fail:** `.\bin\unit-tests.exe jobs` (`bin/unit-tests jobs`). The new functions don't compile yet.
- [ ] **Step 3: Write `jobs.*`** (Decisions 1-3, 6). `job_list_only`: a `keep` flag a job; from the last job to the first, a job whose name has a text is kept (and its texts matched), and a kept job's needs are kept; then one pass forward moves each kept job to the next free index, recording old → new, and renumbers its needs through that map (a need is earlier, so already mapped). `list->jobs.count` becomes the kept count.
- [ ] **Step 4: Write the runner** (Decisions 4-6, 10). In `main`'s loop `only_option` goes after `jobs_option`, with the same error handling; a second plain word is refused there. After the loop, a given rig that isn't there is refused. After the list is built: when `only.count`, `job_list_only`, then each text not matched refused, then `return 2` when any was. The summary's suffix only when `only.count`. Then try, on the host:
  - `bin/run-tests --only tests/run/hello`, `--only session/hover`, `--only tests/projects/locked/tests/uses_greet` (the archives and locked's fetch pulled in), `--only "rig lsp-check untrusted tests/run/hello"` (the trusted one pulled in), `--only tests/debug/defer -j 1`, and on Windows `--only tests\errors\double_colon`: each the jobs of Fact 5's table, the summary with its suffix.
  - `--only nope --only tests/run/hello`: exit 2, `nope` named, nothing on stdout.
  - `bin/run-tests session/hover` and `bin/run-tests a b`: exit 2, Decision 10's lines, nothing on stdout; and `bin/run-tests bin/rig.exe --only tests/run/hello` (`bin/rig` in WSL) runs as without the word.
- [ ] **Step 5: Both hosts' full commands.** Commit `Run only the end-to-end tests --only names, with what they need`, push, Linux.

---

### Task 2: Docs, the VS Code task, bin/unit-tests' refusal, and the same output

**Files:**
- Modify `CONTRIBUTING.md`: "Tests" (`:98`, `:100`, `:102`), "Working in VS Code" (`:144`), "Rules for a change", "Tests, on both systems" (`:178`).
- Modify `.vscode/tasks.json`: a task after "end-to-end tests: one at a time" (`:52-61`), an input after `testFilter` (`:64-69`).
- Modify `tests/unit/unit.cpp`: the usage comment (`:10`), and `main`, after the loop that fills `files` (`:1151-1167`) and before `run_files` (settled item 2, Decision 9).
- Modify `tests/unit/test_harness.cpp`: `harness_parallel_counts_as_serial` (`:95-136`), a row beside its `-j 0` one.

- [ ] **Step 1: CONTRIBUTING.**
  - In "Tests", after `:102`'s paragraph on `bin/run-tests`, a paragraph:
    - `bin/run-tests --only TEXT` runs only the tests whose name, as their `PASS` or `FAIL` line shows it, contains `TEXT`, case and all. Several `--only`s run the tests any of them matches.
    - Examples: `--only tests/run/hello` (that program's six tests: built and run, interpreted, names, `rig check`, both `rig lsp-check`s), `--only "interpreted tests/run/hello"`, `--only session/hover`, `--only tests/projects/locked/`. A skipped test is chosen by the name it would pass under: `--only tests/debug/defer`. On Windows `\` matches `/`.
    - The tests a chosen test needs run before it, and are reported: the test archives' packing before a lock case or a project's fetch, a project's fetches before its programs, a program's trusted `rig lsp-check` before its untrusted one.
    - The summary ends with `(--only TEXT; N not run)`. An `--only` that matches no test is an error, naming it, and nothing runs.
    - The one word that isn't an option is the rig to test, which must be there: `bin/run-tests session/hover` is refused, pointing at `--only session/hover`.
  - In "Tests", `:100`'s paragraph on `bin/unit-tests`: a name that no test's name or file contains is an error.
  - In "Working in VS Code", `:144`: add "end-to-end tests: some" (`--only`).
  - In "Rules for a change", "Tests, on both systems", `:178`, a sentence before "Windows is checked locally": "While working on a change, run the tests it touches, `bin/unit-tests FILTER` and `bin/run-tests --only TEXT`; before each push, both suites whole."
- [ ] **Step 2: `.vscode/tasks.json`.**
  - After "end-to-end tests: one at a time":
    ```json
    {
        "label": "end-to-end tests: some",
        "detail": "Only the end-to-end tests whose names contain what you type (tests/run/hello, session/hover, ...), and what they need",
        "type": "shell",
        "dependsOn": "build",
        "windows": { "command": "bin\\run-tests.exe" },
        "linux": { "command": "bin/run-tests" },
        "args": ["--only", "${input:endToEndFilter}"],
        "group": "test",
        "problemMatcher": []
    }
    ```
    The text goes in `args`, not in the command line: a name can hold spaces (`interpreted tests/run/hello`), and VS Code quotes each of a shell task's `args` for the shell it runs, PowerShell, cmd or bash. So a text with spaces reaches the runner as one word whatever the user's shell. VS Code doesn't escape a quote mark inside the text, though: it wraps a string argument in the shell's strong quote (`'` in PowerShell and bash, `"` in cmd) only when it finds a space outside quotes, so in PowerShell or bash a text holding `'` (`caller_location's file`, `trailing '\'`) can leave the command line unterminated or mangled. Its `"quoting": "escape"` form escapes the quotes in PowerShell and bash but passes the text unquoted in cmd, splitting it at a space, so no one form serves all three shells. The task keeps the plain string, and its comment says to type a text holding a quote mark at the command line.
  - An input after `testFilter`: `"id": "endToEndFilter"`, `"type": "promptString"`, `"description": "Run the end-to-end tests whose names contain:"`, `"default": "tests/run/hello"`.
  - With VS Code at hand, run "end-to-end tests: some" with `interpreted tests/run/hello`: one test runs. Otherwise the reviewer or the maintainer checks it.
- [ ] **Step 3: `bin/unit-tests` refuses a filter that matches nothing** (settled item 2, Decision 9).
  - The test first: in `harness_parallel_counts_as_serial`, beside the `-j 0` row, `-j 4 no_test_has_this_name` → exit 2 and, merged (`os_run_merged`), `HARNESS_LINE("bin/unit-tests: no test's name or file contains 'no_test_has_this_name'")`. See it fail (today: `0 passed, 0 failed`, exit 0).
  - Then `main`: when `files` is empty and the filter isn't, that line on stderr, the arena and arrays freed, `return 2`. `--in-file`, `--self-test` and the helper modes are untouched.
  - `.\bin\unit-tests.exe harness` (`bin/unit-tests harness`) passes.
- [ ] **Step 4: The same output without `--only`.** On both systems, with the three `RIG_*_TESTS` variables, run `main`'s runner (`C:\dev\rig\bin\run-tests.exe`, `~/rig/bin/run-tests`, built at the base) and the branch's, default `-j`. Each run's `PASS`/`FAIL`/`SKIP` lines and summary must be byte for byte the same (`fc /b`, `cmp`). Use the branch's `bin/rig` for both: `C:\dev\rig\bin\run-tests.exe C:\dev\rig-wt\332\bin\rig.exe`, from the worktree.
- [ ] **Step 5: Every job on its own** (Fact 4), once, on both systems.
  - The names come from a full run's output: its `PASS` and `FAIL` lines, less the prefix. A test that skipped has no such line; run it with its variable `required` (the full commands set all three).
  - For each name, run `bin/run-tests --only "NAME"` and record any run that exits non-zero or prints a `FAIL`. Every run must pass. A failure is a missing `job_need`: fix it in the job's `add_*` function, with a comment on what the job reads.
  - It took 164 s in WSL for 3661 names. On Windows 605 names took 121 s, so all 3681 take about 15 minutes.
  - Record both counts and times in the PR body.
- [ ] **Step 6: Both hosts' full commands.** Commit `Document --only, add its VS Code task, refuse unmatched unit filters`, push, Linux.

## Settled by the maintainer

1. **A word that isn't an option, and isn't a rig, is refused** (option B). Before any test runs, a rig path that doesn't exist gives `bin/run-tests: no rig at 'session/hover' (to choose tests: --only session/hover)`, exit 2; on Windows `RIG` and `RIG.exe` are both tried, as `CreateProcessW` adds `.exe` (to a bare name only: Decision 10). A second word that isn't an option gives `bin/run-tests: one rig only, not 'a' and 'b'`, exit 2. Both are in Task 1, with two rows in `jobs_option_refused_by_run_tests`.
2. **`bin/unit-tests` refuses a filter that matches nothing, in this PR** (option B): `bin/unit-tests: no test's name or file contains 'X'`, exit 2, in `unit.cpp`'s `main` when `files` is empty and the filter isn't; a row in a harness test and a clause in CONTRIBUTING. `--in-file`, `--self-test` and the helper modes are untouched. Decision 9 changes accordingly, and this is a step of Task 2.
