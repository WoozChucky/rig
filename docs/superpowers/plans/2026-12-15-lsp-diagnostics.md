# rig lsp's diagnostics, its indexes in memory and positions through edits: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The second and last part of issue #311 (design section 4). `rig lsp` publishes diagnostics (`textDocument/publishDiagnostics`). Each file gets the diagnostics of every program whose index lists it, the same message at the same place once. They are published in every project file, open or not, and cleared once no check finds them. Positions are in the negotiated encoding, and an open document's diagnostics carry its version. A check that runs past its time limit, ends without an index, or can't load its program is shown on the program's main file, and the last index's diagnostics are kept. Each program's newest index is kept in memory in a compact form, read and checked once. Its offsets map through the edits made since its check began, both ways, which #313-#315's queries will use; the queries themselves aren't here. Trust (`runCompileTimeCode`) is already wired by #320; this part adds its protocol tests. A request of Rig's own, `rig/idle`, lets protocol tests wait for checks. After this plan an editor that starts `rig lsp` sees the program's errors as the user types. Hover, definition, completion and rename come with #313-#315.

**Architecture:**
- **Edits recorded** (Task 1, `src/lsp_text.*`). Each `Lsp_Document` keeps the byte ranges each change replaced (`Lsp_Edit`), numbered from its opening. Two pure functions map an offset or a range through them, forward (index to now) and back (now to index). An offset inside replaced text has no answer.
- **The index in memory** (Task 2, new `src/lsp_index.h`, `src/lsp_index.cpp`):
  - The worker that reads the child's answer decodes it into an `Lsp_Index`: flat arrays in one arena, every id and file index checked once.
  - The JSON tree, about ten times the text's size (Facts 6-7), is dropped when its run is.
  - The program's answer keeps the `Lsp_Index` and the text marks of its check: for each open document, the edit it was at and its text's hash.
  - `lsp_answer_file_map` gives, for an answer's file, the current text and the edits since. `lsp_programs_of` adds the programs whose index lists a file to the scan's.
- **Waiting for checks** (Task 3). `rig/idle` is answered with `null` once nothing is scanned, checked or waits. Every message after it waits for its answer, so a session's `.in` can say "now wait". The runner's sessions gain `@SESSIONS@` and folders of their own.
- **Publishing** (Task 4, new `src/lsp_diagnostics.h`, `src/lsp_diagnostics.cpp` for the pure parts; the rest in `lsp.cpp`):
  - After each check's end that changes a program's answer, and after a program goes, the files the old and new answer have diagnostics in are worked out again. Each file joins every program's diagnostics, mapped to the current text, sorted, repeats dropped.
  - A file's diagnostics are sent when they differ from what it was last sent.
- **What isn't an index** (Task 5). A timed-out, crashed, unloadable or unstartable check gives a diagnostic on its program's main file. An error in a read-only file is shown where the project reaches it (Question 1).
- **Six tasks**, each a commit run on both systems:
  1. edits and offset mapping;
  2. the compact index, text marks, belonging;
  3. `rig/idle` and the session harness;
  4. publishing;
  5. outcome and library diagnostics;
  6. the spec and docs.

**Tech Stack:** C++ (unity build), #320's `json.h`, `lsp_text.h`, `lsp_checks.h`, `lsp.h`; unit tests (`tests/unit/test_lsp_text.cpp`, new `test_lsp_index.cpp` and `test_lsp_diagnostics.cpp`, `test_lsp_checks.cpp`, `test_lsp.cpp`); the runner's sessions (`tests/lsp/session/`); Markdown spec.

**Spec:**
- GitHub issue #311 (`gh issue view 311 </dev/null`).
- Design `docs/superpowers/specs/2026-12-09-rig-lsp-design.md`: section 4 (Diagnostics, Between checks, Compile-time code, Robustness), section 3 (`files`, `diagnostics`), Testing (protocol tests).
- #320's plan `docs/superpowers/plans/2026-12-10-lsp-server-foundation.md`, "What #310 and #311's second part plug in".
- #321's plan `docs/superpowers/plans/2026-12-11-lsp-check.md`, "Notes for #311's second part, #313, #314 and #315".
- `docs/rig-spec.md` 10.1's **`rig lsp`** paragraph (`:5976`): "It doesn't yet publish diagnostics or answer questions about the code." becomes what Task 6 says.

## Global Constraints

- **Base:** `main` at `4b652df2`. Every line number below was checked there.
  - Branch `issue/311-lsp-diagnostics`, worktree `C:\dev\rig-wt\311` (WSL: `~/rig-wt/311`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-15-lsp-diagnostics.md`.
- **Unchanged:**
  - Every other command's behaviour and output, `rig lsp-check`'s input and index included (`lsp_check.h`), and `rig build`'s output byte for byte.
  - The VS Code extension (#312 moves it onto the server), README and `site/`.
  - The scheduler (`lsp_checks.*`) and the child (`lsp_os_*`, `lsp_check.*`).
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included. Each new header opens with what the file is for, as `lsp_text.h` does.
  - C-style C++, no STL, no exceptions; allocation through `base.h`'s arenas, `Array` and `Table`.
- **Release notes:** a list in the PR body under `## Added`:
  - `rig lsp` publishes the program's errors as you type, in every file of the project, open or not. A file in several programs shows each program's errors, the same one once. Errors move with the edits made since their check began, and an error inside an edited range waits for the next check. A check that takes longer than its time limit, crashes, or can't load the program says so on the program's main file (#311).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-311` on Windows, `~/rig-scratch/cache-311` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\311`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:VCToolsInstallDir = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\'; cmd /c C:\dev\rig-wt\311\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-311"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    $env:RIG_VSCODE_RIG_TESTS = 'required'; node editors\vscode\test\check.js
    ```
    While working on a task, run its own tests first: `.\bin\unit-tests.exe FILTER` runs the tests whose name or file holds FILTER (`unit.cpp:729-740`).
  - **Linux** (WSL, `~/rig-wt/311`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/311 issue/311-lsp-diagnostics`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/311 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-311
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    RIG_VSCODE_RIG_TESTS=required node editors/vscode/test/check.js
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\311\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the test commands.
  - New `.in`, `.out`, `.exit` and `.rig` files are LF (`.gitattributes`: `* text=auto eol=lf`).
  - The machine is short of memory: one build or one suite at a time.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #311` (this part finishes it) and the `## Added` list.
  - Label `tooling`. Milestone `7: Tools`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `4b652df2`, 2026-12-15)

The probes used a release `rig` built at `4b652df2`, copied with `modules/` into a scratch folder, and copies of Rig's repository and of rig-json, all on Windows. A small Python script drove `rig lsp` over its stdin and read the process's memory. It sent initialize with the folder, initialized, and waited for every check's end in the log. Nothing of it is in the repository.

1. **What #320 already does.**
   - **Answers.** Each program's newest answer is kept as the parsed JSON tree (`Program_Answer`, `lsp.h:253-264`; `lsp_keep_answer`, `lsp.cpp:1257-1277`), with the last check's outcome, exit status and why. A stopped check changes nothing.
   - **Parsing.** The worker parses the child's stdout off the main thread (`lsp_check_thread`, `lsp.cpp:1141-1189`, the parse at `:1169-1176`).
   - **Programs that go.** A program that goes has its answer dropped (`lsp_update_programs`, `:729-737`).
   - **Not done yet.** Nothing is published. `lsp.h:25-26` says "It publishes no diagnostics and answers no question about the code yet". `$/cancelRequest` is taken and dropped (`lsp.cpp:1819-1822`). Every request is answered at once (`lsp_request`, `:1463-1490`; anything unknown gets `-32601`).
2. **Trust is wired.**
   - `runCompileTimeCode` is read from `initializationOptions` and from each configuration change (`lsp_read_settings`, `lsp.cpp:560-563`), `true` by default (`:313`).
   - Each child's input carries it (`check_input`, `:1098-1099`).
   - When it turns from false to true, every program is checked again (`lsp_did_change_configuration`, `:1723-1725`).
   - Nothing in this part changes it; Task 4's `trust` session tests it end to end. Turning it false checks nothing again. VS Code can't take trust back without reloading the window, and the design asks only for "the check redone when trust is granted".
3. **Belonging today is the scan's.** The programs of a file are its scan closure's (`workspace_programs_of`, `lsp_programs.h:332-334`).
   - They are asked for after an edit (`lsp_request_edited`, `lsp.cpp:687-694`, `:690`), a close (`:1677`), a save (`:1700`) and a disk change (`lsp_files_changed`, `:822`).
   - #320's plan (Decision 5) leaves "the files each answer lists" to this part.
4. **Documents.**
   - `Lsp_Document` is `{uri, path, version, text}` (`lsp_text.h:87-95`).
   - `lsp_document_change` applies one change in place and records nothing (`lsp_text.cpp:128-160`). A change with no range replaces the whole text (start 0, end the old count).
   - `lsp_did_open` of a document already open replaces its text (`lsp.cpp:1594-1612`).
   - The child gets every open file document as an overlay (`check_input`, `:1100-1108`).
5. **The index's relevant fields** (`lsp_check.h:41-93`, written at `lsp_check.cpp:1089-1167`):
   - `loaded` false means only `files` and `diagnostics` follow, and the reason is on stderr as `rig: error: ...`. A bad lock, probed: `rig: error: PATH\rig.lock:1: rig.lock format 9 isn't one this rig reads; it reads 1`, with an index of one file and no diagnostics.
   - `files[i]` has `path` (absolute), `project`, `made`, and `hash`: `hash_string` (`base.h:223`, FNV-1a 64) of the text as loaded, 16 lower-case hex digits.
   - `diagnostics[i]` has `file` and `range` (both left out at no place), `message`, and `related` (`message`, and `file` and `at` when the line names a place).
   - A project's own `modules/` files are project files. Only rig's own module places and libraries are read-only (`lsp_check_project_file`, `lsp_check.cpp:207-212`; `diag.h:43`).
6. **Probed outputs** of the session fixtures (Tasks 4-5), from `rig lsp-check`, byte offsets:
   - `diagnostics/main.rig`, `#load "world.rig";\n\nmain :: () {\n    s := "é😀"; greet(nosuch);\n}\n` with `world.rig` `greet :: (x: int) {}\n`: `unknown identifier 'nosuch'` at `[58, 64]`. That is line 3, UTF-16 characters 22-28 and UTF-8 bytes 25-31: `é` is 1 unit and 2 bytes, `😀` 2 units and 4 bytes.
   - `shared/`: `a.rig` and `b.rig` each `#load "shared.rig";\nmain :: () {}\n`, `shared.rig` `f :: () { nosuch(); }\n`. Both programs say `unknown identifier 'nosuch'` at `[10, 16]` of `shared.rig`, (0,10)-(0,16).
   - `trust/main.rig`, `exit :: (status: s32) #foreign libc;\nstop :: () -> int { exit(3); return 0; }\nN :: #run stop();\nmain :: () { x := nosuch; }\n`:
     - trusted, `rig lsp-check` exits 3 with nothing on stderr;
     - untrusted, it answers `unknown identifier 'nosuch'` at `[114, 120]`, (3,18)-(3,24).
   - `related/main.rig`, `bigger :: (a: $T, b: T) -> T {\n    if b > a { return b; }\n    return a;\n}\nV :: struct { x: int; }\nmain :: () {\n    v: V;\n    w := bigger(v, v);\n}\n`: `'>' needs numbers, not 'V'` at `[40, 41]`, (1,9)-(1,10). Its `related` is `{"message": "in 'bigger' with T = V, called at main.rig:8:10", "file": 0, "at": 130}`, (7,9), where `bigger` is written (to (7,15)).
   - `hang/main.rig`, `loop :: () -> int { while true {} return 0; }\nN :: #run loop();\nmain :: () {}\n`: `rig check` never ends (killed after 5 s).
   - **Errors in read-only files are common**: a generic of Basic's given a type it can't take. `#import "Basic"; V :: struct { x: int; } main :: () { a: V; b: V; c := max(a, b); }` gives `'>' needs numbers, not 'V'` in `modules/Basic/math.rig` (file 5, `[3904, 3905]`, not a project file). Its related is `in 'max' with T = V, called at main.rig:5:10`, in file 0 at 79.
7. **Measured: time** (Windows release, a loaded machine):
   - **rig-json** (13 files, 2 programs: `module.rig` as `module`, `tests/main.rig` as `test`):
     - the scan took 15 ms; the first check ended 137 ms after initialize, the second at 186 ms;
     - an edit of `src/parse.rig` (both programs hold it) ended the module's check 259-274 ms later and the test program's 301-329 ms later, five edits;
     - that includes the 150 ms pause; the checks themselves took 94-109 and 141-157 ms.
   - **Rig's own repository**, without `exclude`: 776 programs, all checked in 9.6 s, 4 at a time, each 31-94 ms (median 47). With `exclude` `["tests/**","examples/**"]`: 28 files, 4 programs, all checked in 193 ms. In the copy, `modules/` wasn't rig's own module place; in place, rig skips it.
8. **Measured: memory** (Windows; working set and private bytes, MiB):

   | Server state | Working set | Private |
   |---|---|---|
   | rig-json, `check` off, no answers | 15.0 | 20.5 |
   | rig-json, 2 answers | 37.3 | 48.6 |
   | rig-json, after 10 more checks | 60.1 | 73.3 |
   | Rig's repository, 776 answers | 828.4 | 943.3 |

   - **Index text** (stdout bytes):
     - rig-json's test program: 569 KB (1568 declarations, 6802 references);
     - its module: 416 KB;
     - a `tests/run` program with Basic: 160 KB, 90% of it Basic's;
     - `hello.rig`: 26 KB;
     - all of `tests/run` and `tests/errors`: 523 programs, 519 answered, 39.8 MB in all, median 30 KB, largest 559 KB.
   - **The tree.** The JSON tree costs about ten times the text: a `Json` node is 48 bytes, and every number and string is one. The estimate for rig-json's test program is 5.9 MB, for the Basic program 1.2 MB, and 943 MiB / 776 is 1.2 MiB a program. Flat arrays cost about the text's size: about 550 KB and 150 KB.
9. **The runner's sessions** (`tests/runner.cpp:6106-6282`):
   - Each session gives `rig lsp` all its messages at once, then ends its input. A session can't wait for anything, so before this part every check is still running when `exit` comes.
   - `@WORKSPACE@` is the `file:` URI of `tests/lsp/session/workspace` (`:6257-6262`), made by `lsp_file_uri` (`:6129-6150`). That function keeps a drive letter's case. `lsp_uri_from_path` upper-cases it (`lsp_text.h:133-143`).
   - Sessions run one after another, `rig lsp` from the repository's root, within `TIMEOUT` (60 s, `:920`).
10. **The stand-in child** (`tests/unit/unit.cpp:276-405`):
    - Its modes are `echo`, `noisy`, `sleep MS` (then as echo), `exit N`, `crash`, `garbage`, `print TEXT`, `tell`, `kept` and `signals`.
    - `echo` writes its input, which isn't an index, and the server tests read it back from `run->index`. That is `checks_test_checked`, `test_lsp_checks.cpp:347-370`; `checks_answer_index` is at `:703-709`.
    - The server tests look for what the server sent with `contains` (`:535`), so a new message doesn't break them.
11. **Open documents of their own.** An open document the scan doesn't hold is a program of its own (`lsp_programs.cpp:1219-1225`, `lsp_list_program` `:993-1013`): a file under no folder, or one `exclude` leaves out. The design says it's checked "with its diagnostics only". `Lsp_Program` (`lsp_programs.h:219-228`) can't tell such a program from others yet.
12. **Unit tests filter by name** (`unit.cpp:729-740`). The runner includes `json.cpp`, `base.cpp` and the OS files, so a file needing only those can be included too (#321's plan, Fact 16).

## Decisions

1. **What is published, and when.**
   - **When.** A file's diagnostics are worked out again:
     - after every check's end that changes its program's answer (an index, or an outcome other than stopped);
     - after a program goes;
     - after a document opens with a URI other than the one its file was published under (Decision 10).
   - **Which files.** Those the old or the new answer gives a diagnostic, its main file for an outcome's diagnostic, in the byte order of their folded paths.
   - **Sending.** The diagnostics are written as the message's JSON, and the message is sent only when that differs from what was last sent for that file. A file with nothing sent counts as `[]`, and a file sent `[]` is forgotten. So `[]` is sent only to clear what was there.
   - **Not at all.** Nothing is published before `initialized`, after `shutdown`, or while `check` is `off`. Turning `check` off sends `[]` for every file holding diagnostics; turning it on checks everything again (#320), which publishes again.
   - **Answers stay.** While nothing is published, the answers are still kept, for #313's queries.
2. **A file's diagnostics** (design: "diagnostics for a file are those of all its programs, the same message at the same range shown once"):
   - **Its programs.** For each program in the workspace's order whose answer's index lists the file as a project file, that index's diagnostics in it, mapped to the current text (Decision 3).
   - **Alone programs.** For an open document checked alone (`Lsp_Program.alone`, Fact 11), only its main file's.
   - **No place.** A diagnostic with no place, `file` left out, goes on the program's main file at (0,0)-(0,0).
   - **Read-only files.** An error in a read-only file goes where the project reaches it (Decision 9).
   - **Outcomes.** The program's outcome diagnostic, if any (Decision 8), goes on its main file.
   - **Sorted, repeats dropped.** Sorted by start, then end, then message. A diagnostic whose range and message equal an earlier one's is dropped, its related lines with it.
   - **Severity.** Every one is `"severity":1` (Error; spec 9 has no other) and `"source":"rig"`.
3. **Positions.** An index's offsets go to the editor in three steps:
   - **The file's text now.** It is the open document's (`from_disk` false) or the disk's (`from_disk` true).
   - **Mapping.** The offsets are mapped through the edits since the index's text (Decision 4):
     - an open document whose text the index read maps through its edits since;
     - a closed file maps unchanged when the disk's text has the index's hash;
     - otherwise, or when the file can't be read, the index's entries there are stale and left out until the next check, which the change already asked for.
   - **Converting.** The mapped offsets become positions with `lsp_position(text, offset, encoding, from_disk)`.
   - **A range in an edit.** A range one of whose ends falls inside replaced text is left out (design, "one inside an edited range has no answer"). The next check, which that edit asked for, gives it again. A range around an edit grows with it.
4. **Edits and text marks.**
   - **Each document's edits.** `Lsp_Edit {start, end, inserted}` is recorded by `lsp_document_change` for each change applied, in the text before it. Edits are numbered from the document's opening, the first number being `edits_from`. A didOpen of an open document records a whole-text edit.
   - **Text marks.** At each check's start, `lsp_start_check` records a mark for every open file document: its serial (a number per opening, never reused), the number of the next edit, and `hash_string` of its text.
   - **Which edits apply.**
     - A document with a mark in the answer maps through its edits from the mark on, when the mark's hash is the index's hash for that file.
     - A document opened after the check began maps through all its edits, when its hash at opening (`open_hash`) is the index's.
     - Any other case is stale.
   - **Trimming.** After each kept answer, a document's edits before the lowest number any answer or running run still uses for it are dropped. An answer that has no mark for it and whose index lists its file uses number 0.
   - **Cost.** Hashing every open document's text at each check's start costs about 0.1 ms for rig-json's sizes. It replaces storing old texts.
5. **The index in memory: compact, decoded once** (Facts 7-8).
   - **On the worker.** After `json_parse`, the worker decodes the tree into an `Lsp_Index` (Task 2's Interfaces): flat arrays in its own arena, strings copied, hashes read as `u64`.
   - **Checked once.** Every file index, declaration id, scope parent, type declaration, member, call procedure, string target and module index is checked to be in range. Every range has `0 <= start <= end`, and every kind and `why` word must be known. A refusal is "no answer": the log says `rig lsp-check's output for PATH isn't an index: WHY`, the answer is kept as it was, and the outcome diagnostic says `rig lsp-check's output isn't an index: WHY`. So no query of #313-#315 can index out of range.
   - **Absent sections.** A section that is absent is empty, and an absent `loaded` is `true`. `rig lsp-check` always writes them all, and this keeps the stand-in's `echo` output an empty index, which #320's tests rely on (Fact 10).
   - **The tree stays with the run.** It stays in `run->arena` until the run is freed right after `LSP_EVENT_CHECKED`, so the `checked` hook can still read it, and only the `Lsp_Index` is kept.
   - **Expected size.** About the text's size: some 1 MiB for rig-json's two programs against 22-28 MiB now, and some 60-80 MiB for Rig's repository without `exclude` against 943 MiB.
   - **Not shared.** Read-only files' entries, 90% of a Basic program's index, are kept once per program. Sharing them by path and hash is left for later (Notes).
   - **No server code.** `lsp_index.cpp` needs only `base.h`, `json.h` and `os_fold_case`, so the runner includes it and decodes every real index its tests make (Task 2).
6. **Belonging.** `lsp_programs_of(s, path, ids)` gives the scan's programs (`workspace_programs_of`), then each program whose answer's index lists the path (any file, read-only too: an edit of a library file someone opened changes what every program importing it reads), each once, in the workspace's order. It replaces `workspace_programs_of` in `lsp.cpp` at `:690`, `:822`, `:1677` and `:1700`; `:848` (the changed files' programs once the programs are worked out again; `:822` has added their index's already) and `:828`'s `lsp_programs_below` (a directory gone) stay the scan's. #313 answers queries from the first.
7. **The not-loaded answer** (`loaded` false, #321's open choice). It is an answer: it replaces the last index, whose places no longer mean anything.
   - **Reasons.** The worker keeps the child's stderr lines that start with `rig: error: `, that prefix dropped, as the answer's `reasons`.
   - **Diagnostics.** The main file gets one diagnostic for each reason, at (0,0)-(0,0), or `the program couldn't be loaded` when there's none.
8. **Outcome diagnostics** on the program's main file, at (0,0)-(0,0), while its last check's outcome is:
   - **timed out:** `checking took longer than T s and was stopped`, T `lsp_seconds` of that check's limit (design: "checking took longer than 10 s and was stopped");
   - **no answer, with an exit status:** `rig lsp-check stopped without an answer (exit status N)`, N `lsp_exit_status`'s (hex `0xC0000005` on Windows for a crash; design: Robustness);
   - **no answer, output not JSON or not an index:** `rig lsp-check's output isn't an index: WHY`;
   - **not started:** `rig lsp-check couldn't be started: WHY`.

   The last index's diagnostics stay beside it (design: "keeping the last index"). A later answer clears it.
9. **Errors in read-only files** (default for Question 1). A diagnostic whose file is read-only (`project` false) is shown on the first of:
   - **The call.** The first of its `related` lines whose place is in a project file, at the name written there (Decision 11). This is a library generic's instance chain, "called at main.rig:5:10".
   - **The import.** The first `strings` entry in a project file whose target's module is the file's module or imports it, at any depth through `modules[].imports`. That is the `#import "NAME"` string, quotes included.
   - **The main file**, at (0,0)-(0,0).

   **Its message** is `PATH:L:C: MESSAGE`, with PATH the read-only file's absolute path and L:C Rig's 1-based line and byte column (`rig_offset`'s inverse through the file's disk text), so the true place is said. With `relatedInformation`, that place is also its first related location. A `made` file's diagnostics have no place already (Decision 2).
10. **URIs and versions.**
    - **The URI.** A file is published under its open document's URI, as the client gave it (#320, Decision 10). A closed file is published under the URI it was last published under, else `lsp_uri_from_path(path)`.
    - **A new spelling.** When a document opens under another URI than its file's diagnostics were last published under, that URI gets `[]` and the file is published again under the document's.
    - **The version.** `version` is the open document's current version (the positions are in its current text). It's left out for a closed file.
11. **Related lines.**
    - **With the capability.** With `capabilities.textDocument.publishDiagnostics.relatedInformation` true, each related line with a place becomes `{"location":{"uri":U,"range":R},"message":M}`. Its range runs from `at` over the name written there (ASCII letters, digits and `_`), or is empty when no name starts there. Its URI follows Decision 10's rule. Its file's text is read from the disk for a closed file and checked against the hash; a stale one is folded instead.
    - **Without it,** and for every line with no place (`... 12 more calls`), the line is added to the message after a `\n`, in order.
12. **Programs checked alone.** `Lsp_Program` gains `bool alone`, set for the open documents' programs (`lsp_programs.cpp:1219-1225`). Their published diagnostics are their main file's alone (design, section 4).
13. **`rig/idle`, a request of Rig's own** (for the protocol tests, and #312's).
    - **The answer.** `{"jsonrpc":"2.0","id":ID,"result":null}`, once `lsp_idle` (`lsp.cpp:1880-1882`) holds: no scan or walk, no check running or waiting. That is immediately when nothing is.
    - **Holding.** Until then, every message and the input's end or break the loop takes are held, in order, and handled after the answer. The checks' and scans' events are handled meanwhile, so what they publish comes before the answer.
    - **Before initialize and after shutdown** it's refused like any request (`-32002`, `-32600`).
    - **No time limit of its own.** Checks end by `checkTimeout`. With `checkTimeout` 0, a hanging check holds it, which the runner's `TIMEOUT` reports.
    - **Cancelling.** A `$/cancelRequest` can't reach it, being held. Requests that wait while later ones go on, and their cancelling, come with #315's rename, the first such request.
14. **The sessions' harness.**
    - `@SESSIONS@`, in `.in` and `.out`, is the `file:` URI of `tests/lsp/session`. Sessions with Rig files of their own name `@SESSIONS@/NAME`, a folder beside the `.in`. `@WORKSPACE@` stays, equal to `@SESSIONS@/workspace`.
    - The runner's `lsp_file_uri` upper-cases a drive letter, as `lsp_uri_from_path` does, so the URIs the server makes from the child's paths match.
    - **Fixtures.** Each session's folder holds only that session's files, so no other session changes when one is added.
15. **Determinism of the sessions.** Each session publishes only what is the same in any order of checks' ends:
    - one program per folder;
    - or, in `shared_file`, two programs whose diagnostics of the shared file are equal, so the second answer changes nothing, and after an edit the first answer already gives `[]`: the other's old entries there are stale (Decision 4).

    Where two programs give different diagnostics, order matters, so that's tested in unit tests by the final state.

## Review Focus

1. **Bounds** (Decision 5). After `lsp_index_read` succeeds, every id and file index in the `Lsp_Index` is in range. Look for a check missing in one section: `members`, `scope`, `type_declaration`, a type's declaration, a call's `procedure`, a string's `target`, `modules[].file` and `imports`, `files[].module` and `imports`, `preload`, and a scope's `parent` (earlier entries only). Pinned by `lsp_index_refuses` and by the runner decoding every real index.
2. **Mapping** (Decisions 3-4):
   - an insertion at a range's start or end;
   - an empty range;
   - a range whose end falls inside an edit;
   - an edit that replaces the whole text;
   - a document opened after the check began, closed after it began, or opened again;
   - a mark whose hash isn't the index's;
   - a closed file whose disk changed.

   Pinned by Task 1's tables and `lsp_diagnostics_follow_later_edits`.
3. **Clearing.** Every way a diagnostic must go sends `[]`:
   - fixed;
   - its file no longer in the program;
   - its program gone (a loose document closed);
   - stale;
   - `check` off;
   - a URI spelling replaced.

   And nothing is sent twice in a row with the same content.
4. **Threads.** The decode runs on the worker and touches only its run. Marks are made on the main thread with the run, and edit logs are only read and trimmed there.
5. **The barrier** (Decision 13): order kept, the input's end held, and `exit` still stopping every check once handled (`lsp_wait_for_the_threads`).
6. **Memory.** The tree is freed with its run; only `Lsp_Index`es are kept; edit logs are trimmed. Task 2's last step measures, and must stay under: rig-json's two answers at most 6 MiB of private bytes over `check: off`'s, and Rig's repository without `exclude` under 250 MiB (943 MiB today).

---

### Task 1: Each document's edits, and offsets mapped through them

**Files:**
- Modify `src/lsp_text.h`, `src/lsp_text.cpp`: `Lsp_Edit`, the document's edit log, the mapping functions.
- Modify `tests/unit/test_lsp_text.cpp`.

**Interfaces** (`src/lsp_text.h`):
- `struct Lsp_Edit { s64 start, end, inserted; };`: the bytes `[start, end)` of the text before it became `inserted` bytes.
- `Lsp_Document` gains:
  - `s64 serial;`: the server's, one per opening;
  - `u64 open_hash;`: `hash_string` of the text at opening;
  - `Array<Lsp_Edit> edits;` and `s64 edits_from;`: the number of `edits[0]`. The next edit's number is `edits_from + edits.count`.
- `lsp_document_change` appends one `Lsp_Edit` for each change it applies; none for one it refuses.
- `void lsp_document_forget_edits(Lsp_Document *d, s64 before);`: drops the edits numbered below `before`.
- `bool lsp_edits_map(const Lsp_Edit *edits, s64 count, s64 *start, s64 *end);`: forward, from the text before `edits[0]` to the text after the last.
  - Each edit `(s, e, n)`. A start `o`: `o < s` stays; `o >= e` becomes `o + n - (e - s)`; else none. An end `o`: `o <= s` stays; `o > e` shifts; else none.
  - An empty range (`*start == *end`) maps as its start, both ends.
  - False when either end has none.
- `bool lsp_edits_unmap(const Lsp_Edit *edits, s64 count, s64 *start, s64 *end);`: back, from the text after to the text before, the edits taken last first.
  - Each edit is new `[s, s+n)` from old `[s, e)`. A start `o`: `o < s` stays; `o >= s + n` becomes `o - n + (e - s)`; else none. An end `o`: `o <= s` stays; `o > s + n` shifts; else none. An empty range maps as its start.
  - For #313's queries: a position in text typed since the index has no answer.

- [ ] **Step 1: Write the failing tests** (`test_lsp_text.cpp`), with the text `abcdefghij` (10 bytes):
  - `lsp_edits_recorded`:
    - From `x := 1;\n`, a change `(0,5)-(0,6)` → `22` records `{5, 6, 2}`.
    - An insert at `(1,0)` of `y` records `{9, 9, 1}`.
    - A change with no range, `z`, records `{0, 10, 1}`: the text was `x := 22;\ny`, 10 bytes.
    - A refused change (no `text`) records nothing.
    - `lsp_document_forget_edits(d, 2)` with `edits_from` 0 leaves one edit and `edits_from` 2.
  - `lsp_edits_map_forward`, through E1 = `{2, 4, 3}` (`cd` → `XYZ`: `abXYZefghij`), then E2 = `{0, 0, 1}` (an insert at 0):
    - `[0,1]` → `[1,2]` (moved by E2's insert);
    - `[0,2]` → `[1,3]` (the end at E1's start stays before it);
    - `[4,6]` → `[6,8]`;
    - `[1,5]` → `[2,7]` (around E1: grows);
    - `[2,3]` → false; `[3,5]` → false; `[0,3]` → false (its end inside E1);
    - `[0,0]` → `[1,1]` (empty, at an insert: after it);
    - `[10,10]` → `[12,12]` (E1 and E2 each add a byte).
  - `lsp_edits_map_back`, the same two edits, from `_abXYZefghij` (12 bytes) back:
    - `[1,2]` → `[0,1]`; `[6,8]` → `[4,6]`;
    - `[3,4]` → false (`X`, typed since); `[0,1]` → false (the inserted `_`);
    - `[2,3]` → `[1,2]`; `[2,7]` → `[1,5]`; `[12,12]` → `[10,10]`.
  - `lsp_edits_round_trip`: for every pair `0 <= a <= b <= 10`, map then unmap gives `[a, b]` whenever the map succeeds.
- [ ] **Step 2: Run them to see them fail** (`.\bin\unit-tests.exe lsp_edits`: they don't compile).
- [ ] **Step 3: Write it.** `lsp_text.h`'s header gains a paragraph on edits: why offsets map through recorded edits rather than stored texts, and the start and end rules with an insert at a range's edge. `lsp_document_free` (`lsp.cpp:331-335`) frees `edits`.
- [ ] **Step 4: Both hosts' full commands.** Commit `Record each document's edits and map offsets through them`, push, Linux.

---

### Task 2: The compact index, text marks, and the programs of a file

**Files:**
- Create `src/lsp_index.h`, `src/lsp_index.cpp`; `src/all.cpp`: `#include "lsp_index.cpp"` after `lsp_text.cpp` (`:79`).
- Modify `src/lsp.h`:
  - `Check_Run` (`:217-251`) gains `Lsp_Index *decoded; Array<Lsp_Text_Mark> marks; String reasons;`.
  - `Program_Answer` (`:256-264`) becomes `{program, Lsp_Index *index, generation, marks, last, exit_status, why, limit, reasons}`.
  - New: `Lsp_Text_Mark`, `Lsp_File_Map`, `lsp_answer_file_map`, `lsp_programs_of`.
- Modify `src/lsp.cpp`:
  - the worker's decode (`:1164-1179`);
  - the marks in `lsp_start_check` (`:1304-1330`) and `lsp_keep_answer` (`:1257-1277`);
  - document serials and `open_hash` in `lsp_did_open` (`:1585-1616`), and the whole-text edit when a document opens again;
  - edit trimming after each kept answer;
  - `lsp_programs_of` at `:690`, `:822`, `:1677`, `:1700` (Decision 6);
  - the log line `rig lsp-check's output for PATH isn't an index: WHY`, written by `lsp_log_check` (`:1209-1252`) for a refusal; output that isn't a JSON object keeps its `isn't a JSON object: WHY` line, which `lsp_checks_no_json` holds it to.
- Create `tests/unit/test_lsp_index.cpp`; `unit.cpp`: after `test_lsp_text.cpp` (`:882`).
- Modify `tests/unit/unit.cpp`: the stand-in's mode `index DIR [MS]`. It reads the input's `main` (`json_parse`), sleeps MS, writes `DIR/NAME.json` on stdout and `DIR/NAME.err`, when there is one, on stderr, NAME being the main file's name without `.rig`; exit 0. With no `DIR/NAME.json` it writes `{}`, an empty index: `checks_begin` always writes `main.rig`, a program of its own beside the tests' `a.rig` and `b.rig`, and an open file outside the folder (`elsewhere.rig`) is checked alone. The mode list (`:277-303`) says so. `child_argv` (`test_lsp_os.cpp:28`) and `checks_begin` (`test_lsp_checks.cpp:373`) take one argument after the mode today: they gain a second, for MS. A test that changes the mode between checks, as `lsp_checks_answer_outlasts_a_failed_check` does with `t.checker[2]`, sets the arguments after it too. The tests that use it write each `NAME.json` themselves, with the absolute paths of the files they wrote and each file's `hash` their own `hash_string` of its text, so the entries aren't stale (Decision 3).
- Modify `tests/unit/test_lsp_checks.cpp`: `checks_answer_index` (`:703-709`) compares the answer's `generation` and that its `index` is the one kept before, since the tree isn't kept.
- Modify `tests/runner.cpp`:
  - `#include "../src/lsp_index.cpp"` beside `json.cpp`'s;
  - the runner's own `Lsp_Index_File`, `Lsp_Index_Declaration` and `Lsp_Index_Scope` (`:6496-6517`, `lsp_index_dump`'s) would clash with `lsp_index.h`'s: they're renamed `Lsp_Dump_File`, `Lsp_Dump_Declaration` and `Lsp_Dump_Scope`, nothing else changed;
  - `lsp_index_test` and the three sweeps (`lsp_index_run_test`, `lsp_index_error_test`, `lsp_index_untrusted_test`, all through `lsp_index_check_in`, `:8518`, which parses the index) also decode each index they read with `lsp_index_read`, a refusal failing the test with its `why`.

**Interfaces:**
- `src/lsp_index.h`, its header saying it is `lsp_check.h`'s index read into memory:
  - `template<typename T> struct Lsp_Slice { T *data; s64 count; T &operator[](s64 i) const; };`: in the index's arena.
  - `enum Lsp_Declaration_Kind { LSP_DECL_PROCEDURE, LSP_DECL_STRUCT, LSP_DECL_UNION, LSP_DECL_ENUM, LSP_DECL_ENUM_MEMBER, LSP_DECL_FIELD, LSP_DECL_CONSTANT, LSP_DECL_GLOBAL, LSP_DECL_LOCAL, LSP_DECL_PARAMETER, LSP_DECL_MODULE, LSP_DECL_LIBRARY };`, from `names_kind`'s words (`lsp_check.h:115-117`). The `LSP_` prefix is needed: `bindings.h:343`'s `Decl_Kind` has `DECL_STRUCT`, `DECL_UNION` and `DECL_ENUM`, in the unity build and the runner.
  - `enum Lsp_Visibility { LSP_VISIBILITY_NONE, LSP_VISIBILITY_EXPORT, LSP_VISIBILITY_MODULE, LSP_VISIBILITY_FILE };` (`ast.h:163`'s `Visibility` has `VISIBILITY_EXPORT`, `VISIBILITY_MODULE` and `VISIBILITY_FILE`)
  - One struct per entry, offsets `s64`, indexes `s32`, -1 for none:
    - `Lsp_Index_File {path, key /*os_fold_case*/, project, made, hash (u64), module, imports}`
    - `Lsp_Index_Module {name, file, imports}`
    - `Lsp_Index_Related {message, file, at}`
    - `Lsp_Index_Diagnostic {file, start, end, message, related}`
    - `Lsp_Index_Declaration {name, kind, file, at, start, end, scope, visibility, display, comment_start, comment_end, type_declaration, inferred, members, parameters}`
    - `Lsp_Index_Reference {file, declaration, at, length, flags}`
    - `Lsp_Index_String {file, target, at, length}`
    - `Lsp_Index_Scope {file, parent, start, end, names}`, each name `{declaration, from}`
    - `Lsp_Index_Type {file, declaration, start, end, type}`
    - `Lsp_Index_Call {file, procedure, open_paren, end, arguments}`, each argument `{start, end, parameter}`
    - `Lsp_Index_Unchecked {file, generic, start, end}`
    - `Lsp_Index_Unchecked_File {path, hash}`
  - `struct Lsp_Index { Arena arena; bool loaded; s32 preload; Lsp_Slice<...> files, modules, diagnostics, declarations, references, strings, scopes, types, calls, unchecked, unchecked_files; };`
  - `bool lsp_index_read(Arena *why_arena, const Json *j, Lsp_Index **out, String *why);`: on the heap, everything in its arena; false with `*why` (Decision 5).
  - `void lsp_index_free(Lsp_Index *);`
  - `s32 lsp_index_file(const Lsp_Index *, String key);`: the file whose folded path is `key`, or -1.
- `src/lsp.h`:
  - `struct Lsp_Text_Mark { s64 serial; s64 next_edit; u64 hash; };`
  - `struct Lsp_File_Map { String text; bool from_disk; s64 document; const Lsp_Edit *edits; s64 count; };`: `document` is the open document's index, -1 for a closed file.
  - `bool lsp_answer_file_map(Lsp_Server *, const Program_Answer *, s32 file, Arena *a, Lsp_File_Map *out);`: false when stale (Decision 3); a closed file's text is read into `a`.
  - `void lsp_programs_of(Lsp_Server *, String path, Array<s64> *ids);`

- [ ] **Step 1: Write the failing tests.**
  - `test_lsp_index.cpp`:
    - `lsp_index_reads_every_section`: a hand-written index, `{"loaded":true,"files":[...2...],"modules":[...],"preload":1,"diagnostics":[...],...}`, with one entry of each kind. It holds #321's plan's Decision 8 example made consistent: 2 files, 2 modules, a declaration of each of struct, field, local, procedure. Every field reads back. `lsp_index_file` of the folded second path is 1, of another -1.
    - `lsp_index_lean`: `{"loaded":false,"files":[{"path":P,"project":true,"hash":"f975e64136b58c55"}],"diagnostics":[]}` reads with `loaded` false, one file, `hash` `0xf975e64136b58c55`, `module` -1. `{"main":"x"}` (what `echo` writes) reads as an empty loaded index.
    - `lsp_index_refuses`, each text and its `why`:
      - `{"files":7}` → `files must be a list`;
      - a file without `path` → `files[0].path must be a string`;
      - a hash `abc` → `files[0].hash must be 16 hex digits`;
      - a diagnostic with `"file":2` of 2 files → `diagnostics[0].file must name one of the 2 files`;
      - `"range":[5,4]` → `diagnostics[0].range must be [start, end], 0 <= start <= end`;
      - a reference `[0,1,1,9]` with 3 declarations → `references[0] names declaration 9 of 3`;
      - a declaration of kind `widget` → `declarations[0].kind 'widget' isn't one rig lsp-check writes`;
      - a scope whose parent is itself → `scopes[0].parent must be an earlier scope or -1`;
      - a call argument `[1]` → `calls[0].arguments[0] must be [start, end, parameter]`;
      - `unchecked` `why` `maybe` → `unchecked[0].why must be "if" or "generic"`.
  - `test_lsp_checks.cpp`:
    - `lsp_checks_keep_a_compact_index`: `echo`; the answer's `index` isn't null and has no files; `run->index` (the tree) is still there in the `checked` hook. With `index DIR` and `main.json` holding `{"loaded":true,"files":5}`: `CHECK_NO_ANSWER`, the log says `rig lsp-check's output for PATH isn't an index: files must be a list`, and the earlier answer is kept.
    - `lsp_checks_mark_open_texts`: `check` `onSave`, the stand-in `index DIR 300`. Its `main.json` lists `main.rig`, with the hash of its text after the two edits below, and `world.rig`, with its disk's. After the start's check, `main.rig` is opened, edited twice (two `didChange`s, one change each) and saved, which starts its check. A third edit comes while it runs; with `onSave` it doesn't stop it. Then:
      - the answer's mark for `main.rig` has `next_edit` 2 and the hash of the text after two edits;
      - `lsp_answer_file_map` gives one edit, the third;
      - for `world.rig`, never opened, it gives the disk's text and no edits;
      - once `world.rig` is written on the disk with other bytes, it's stale (false);
      - opened after the check with its text from before that write (the index's hash), it maps through its edits from 0 (none yet).
    - `lsp_checks_trim_edits`: after two checks of the program holding `main.rig`, its document's `edits_from` is the second check's mark.
    - `lsp_checks_programs_of_an_index`: `index DIR`, its `main.json` listing `elsewhere.rig`, a file outside the workspace folder that no scan reaches. `lsp_programs_of(elsewhere.rig)` is that program. A didChange of `elsewhere.rig`, open, asks for its check (seen in the log).
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write `lsp_index.*` and wire it.**
  - **The worker** (Decision 5): `json_parse`, the object check, then `lsp_index_read` into `run->decoded`. On success, `reasons` from stderr's `rig: error: ` lines when `loaded` is false (Decision 7).
  - **The answer** takes `decoded`, the run's marks and its `milliseconds` (as `limit`, for Decision 8's T).
  - **Marks** are made with the input in `lsp_start_check`.
  - **Serials** come from a server counter at each didOpen of a new document.
  - **Trimming** after `lsp_keep_answer` (Decision 4).
  - **Comments.** `lsp.h`'s "Checks" comment (`:166-199`) says the index is decoded on the worker and checked there.
- [ ] **Step 4: Measure** (Review Focus 6). Use a release build and a short script that drives `rig lsp` over its stdin: initialize with a folder, initialized, wait until the log has a check's end for each program, then read the process's private bytes. Run it on a copy of rig-json, with `check` `off` and then on, and on a copy of Rig's repository without `exclude`. Record the three numbers in the PR body against Fact 8's table.
- [ ] **Step 5: Both hosts' full commands.** Commit `Keep each program's index compact and map it through later edits`, push, Linux.

---

### Task 3: rig/idle, and sessions that wait for checks

**Files:**
- Modify `src/lsp.cpp`:
  - `lsp_request` (`:1463-1490`): `rig/idle`;
  - the loop (`lsp_loop`, `:1960-1990`; `lsp_handle_event`, `:1885-1915`): the held events;
  - the header comment: the barrier.
- Modify `tests/runner.cpp`:
  - `lsp_session_test` (`:6249-6264`): `@SESSIONS@` in `.in` and `.out`;
  - `lsp_file_uri` (`:6129-6150`): a drive letter upper-cased;
  - the header's sessions paragraph (`:703-712`).
- Create `tests/lsp/session/idle.in`, `idle.out`.
- Modify `tests/unit/test_lsp_checks.cpp`: the tests need the stand-in checker, a folder with `main.rig` and the `checked` hook, which `Checks_Test` (`checks_begin`, `checks_initialize`) gives; `test_lsp.cpp` comes before `test_lsp_programs.cpp` and `test_lsp_checks.cpp` in `unit.cpp` and its `lsp_test_server` has no checker.
- Modify `tests/lsp/session/exclude.in`'s comment (it says this part publishes nothing; it now says nothing there has errors).

**Interfaces** (`lsp.cpp`, Decision 13):
- `Lsp_Server` gains `Json *idle_id; Arena idle_arena; Array<Lsp_Event> held;`.
- `static void lsp_answer_idle(Lsp_Server *)`.
- In the loop:
  - while `idle_id` is set, an event of kind `MESSAGE`, `INPUT_ENDED` or `INPUT_BROKEN` taken goes to `held`, the others are handled;
  - after each, once `lsp_idle(s)`, the answer is sent and `held` goes back in front of what's left to take, in order.

- [ ] **Step 1: Write the failing tests.**
  - `tests/lsp/session/idle.in` → `idle.out`, with `I` the foundation's initialize (`rootUri` null, `capabilities` `{}`):
    - `{"jsonrpc":"2.0","id":1,"method":"rig/idle"}` → `{"jsonrpc":"2.0","id":1,"error":{"code":-32002,"message":"rig lsp isn't initialized yet"}}`;
    - `I` with id 2 → `R16` with id 2;
    - `rig/idle` id 3 → `{"jsonrpc":"2.0","id":3,"result":null}`;
    - initialized, then `rig/idle` id 4 → `{"jsonrpc":"2.0","id":4,"result":null}`;
    - `S` → `SR`;
    - `rig/idle` id 10 → `{"jsonrpc":"2.0","id":10,"error":{"code":-32600,"message":"rig lsp is shut down"}}`;
    - `X`; exit 0.
  - `tests/unit/test_lsp_checks.cpp`, `lsp_idle_waits_for_the_checks`: the stand-in `sleep 400`, a workspace with `main.rig` (`checks_begin`). Posted at once: initialize, initialized, `rig/idle` (id 2), shutdown (9), exit, then `lsp_loop`. It returns 0. The bodies are `R16`, `{"jsonrpc":"2.0","id":2,"result":null}` and `SR`, in that order. The one check is `CHECK_ANSWERED`: without the barrier, the exit would have stopped it.
  - `lsp_idle_holds_the_input_end`: the same with `INPUT_ENDED` posted after `rig/idle` and no shutdown. The idle answer is written, then the loop returns 1.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it**, and the runner's `@SESSIONS@`: `path_absolute(cwd, "tests/lsp/session")` made a URI by `lsp_file_uri`.
- [ ] **Step 4: Both hosts' full commands.** Commit `Add rig/idle, answered once rig lsp has nothing left to check`, push, Linux.

---

### Task 4: Publishing each file's diagnostics

**Files:**
- Create `src/lsp_diagnostics.h`, `src/lsp_diagnostics.cpp` (pure: positions in, JSON out); `src/all.cpp`: after `lsp_checks.cpp`, before `lsp.cpp` (`:82-83`).
- Modify `src/lsp_programs.h`, `src/lsp_programs.cpp`: `Lsp_Program.alone` (Decision 12), set at `:1219-1225`, and compared by `workspace_programs`' change test.
- Modify `src/lsp.cpp`:
  - `lsp_initialize` (`:1376-1388`) reads `textDocument.publishDiagnostics.relatedInformation`;
  - the published state;
  - `lsp_publish_files`, called from `lsp_checked` (`:1283-1298`) after the answer is kept and before the `checked` hook, and from `lsp_update_programs` (`:721-742`) for a program that went;
  - `lsp_did_open` (Decision 10) and `lsp_did_change_configuration` (`check` off: clear).
- Modify `src/lsp.h`'s header (`:15-26`).
- Create `tests/unit/test_lsp_diagnostics.cpp`; `unit.cpp`: after `test_lsp_checks.cpp`.
- Create the sessions below, each with its folder.

**Interfaces:**
- `src/lsp_diagnostics.h`:
  - `struct Lsp_Diagnostic_Related { String uri; Lsp_Position start, end; String message; };`
  - `struct Lsp_Diagnostic { Lsp_Position start, end; String message; Array<Lsp_Diagnostic_Related> related; };`
  - `void lsp_diagnostics_join(Array<Lsp_Diagnostic> *ds);`: sorts and drops repeats (Decision 2).
  - `String lsp_publish_json(Arena *a, String uri, s64 version, Array<Lsp_Diagnostic> ds, bool related_information);`: version < 0 leaves it out; without `related_information`, related lines are folded into the message (Decision 11). The message: `{"jsonrpc":"2.0","method":"textDocument/publishDiagnostics","params":{"uri":U,["version":V,]"diagnostics":[{"range":{"start":{"line":L,"character":C},"end":{...}},"severity":1,"source":"rig","message":M[,"relatedInformation":[...]]},...]}}`.
  - `s64 lsp_name_end(String text, s64 at);`: past the ASCII letters, digits and `_` from `at`.
- `src/lsp.cpp`:
  - `struct Lsp_Published { String key; String uri; String sent; };`: `sent` is the last diagnostics array's JSON, so a repeat is never sent.
  - `static void lsp_publish_files(Lsp_Server *, Array<String> keys);`
  - `static void lsp_file_diagnostics(Lsp_Server *, String key, Arena *, Array<Lsp_Diagnostic> *);`: Decisions 2, 3, 11, 12 (Task 5 adds 8, 9).

**Notation** for the expected bodies below (the files hold them written out):
- `P(FILE; D, ...)` is `{"jsonrpc":"2.0","method":"textDocument/publishDiagnostics","params":{"uri":"@SESSIONS@/FILE","diagnostics":[D,...]}}`.
- `P(FILE v N; ...)` is the same with `"version":N` after the URI.
- `L1:C1-L2:C2 MSG` is `{"range":{"start":{"line":L1,"character":C1},"end":{"line":L2,"character":C2}},"severity":1,"source":"rig","message":"MSG"}`.
- `I(FOLDER[, OPTIONS])` is `{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"processId":null,"rootUri":null,"workspaceFolders":[{"uri":"@SESSIONS@/FOLDER","name":"FOLDER"}],"capabilities":{}[,"initializationOptions":OPTIONS]}}`.
- `W(N)` is `{"jsonrpc":"2.0","id":N,"method":"rig/idle"}`, answered `A(N)` = `{"jsonrpc":"2.0","id":N,"result":null}`.
- `N`, `S`, `SR`, `X`, `R16` and `R8` are the foundation's.

- [ ] **Step 1: Write the failing tests.**
  - **`test_lsp_diagnostics.cpp`** (pure):
    - `lsp_diagnostics_joined`: `[(2,0)-(2,3) b, (0,4)-(0,5) a, (2,0)-(2,3) b, (2,0)-(2,3) a, (0,4)-(0,6) a]` join to `[(0,4)-(0,5) a, (0,4)-(0,6) a, (2,0)-(2,3) a, (2,0)-(2,3) b]`. Of two equal ones, the first's related lines are kept.
    - `lsp_publish_written`:
      - `uri` `file:///p/a.rig`, version 3, one diagnostic with one related line at `file:///p/b.rig` (1,2)-(1,5), `related_information` true → the exact JSON above, with `"relatedInformation":[{"location":{"uri":"file:///p/b.rig","range":{...}},"message":"..."}]`;
      - false → no `relatedInformation`, message `M\nR`;
      - version -1 → no `"version"`;
      - no diagnostics → `"diagnostics":[]`.
    - `lsp_name_ends`: in `  bigger(v)`, from 2 → 8; from 8 → 8 (`(`); past the end → the end.
  - **`test_lsp_checks.cpp`**, the stand-in's `index` mode with indexes the test writes (absolute paths in them), `checkDelay` 10:
    - `lsp_diagnostics_published`:
      - `main.rig` and `world.rig`; `main.json` lists both as project files, a diagnostic at `[20,26]` of `main.rig`, one at `[0,5]` of `world.rig`.
      - After the scan, the bodies hold one `publishDiagnostics` for each file's `lsp_uri_from_path` URI, without `version`, positions from the disk's texts.
      - With `main.json` rewritten with no diagnostics and `main.rig`'s disk changed (`didChangeWatchedFiles`), both get `[]`.
      - A third check giving the same `[]` sends nothing more (the count of `publishDiagnostics` bodies is 4).
    - `lsp_diagnostics_two_programs`:
      - `a.rig` and `b.rig` both `#load "w.rig"`; `a.json` has `x` at `[0,1]` and `y` at `[2,3]` of `w.rig`, `b.json` has `y` at `[2,3]` and `z` at `[4,5]`.
      - Once idle, the last publish for `w.rig` holds `x`, `y`, `z`, one each, in that order.
      - Then `b.json` with nothing, `b.rig` touched on the disk: the last publish for `w.rig` holds `x`, `y`.
    - `lsp_diagnostics_follow_later_edits` (Decision 3):
      - `check` `onSave`, the stand-in `index DIR 500`. `main.json` has `unknown identifier 'q'` at `[22,23]` and `p` at `[5,9]` of `main.rig`, whose text is `main :: () {\n    x := q;\n}\n` (offset 22 is `q`, 5-9 is `:: (`).
      - `main.rig` opened with that text and saved (the check starts); 100 ms later, a didChange v2 inserts `\n\n` at (0,0), and another v3 replaces (2,5)-(2,7) (`::`) with `:=`.
      - The publish has `"version":3`; `q` at (3,9)-(3,10), moved two lines; `p` left out, its range inside the second edit.
    - `lsp_diagnostics_uri_spelling` (Decision 10):
      - `main.rig` with a diagnostic, published under `file:///...`.
      - Then opened as `file://localhost/...`, the same path, with the disk's text (no check): `[]` to the first URI, then the same diagnostics to the second, with `"version":1`.
    - `lsp_diagnostics_alone` (Decision 12):
      - `exclude` `["**/loose.rig"]`; `loose.json` has diagnostics in `loose.rig` and in `world.rig`, which it loads.
      - Opened, only `loose.rig` is published. Closed, its program goes: `[]` for it.
    - `lsp_diagnostics_check_off`: diagnostics published, then `check` `off` by `didChangeConfiguration`: `[]` for each file. Back `onType`: published again.
  - **Sessions** (`tests/lsp/session/`; fixtures as Fact 6 gives them):
    - `diagnostics` (folder `diagnostics/`: `main.rig`, `world.rig`). Each `.in` line → the bodies it brings:
      - `I(diagnostics)` → `R16`;
      - `N`;
      - `W(2)` → `P(diagnostics/main.rig; 3:22-3:28 unknown identifier 'nosuch')`, `A(2)`;
      - didOpen `main.rig` v1 with the disk's text (nothing: no check, the same text);
      - didChange v2, `(3,22)-(3,28)` → `1`; `W(3)` → `P(diagnostics/main.rig v 2;)`, `A(3)`;
      - didChange v3, `(3,22)-(3,23)` → `oops`; `W(4)` → `P(diagnostics/main.rig v 3; 3:22-3:26 unknown identifier 'oops')`, `A(4)`;
      - didClose `main.rig`; `W(5)` → `P(diagnostics/main.rig; 3:22-3:28 unknown identifier 'nosuch')` (the disk's text again), `A(5)`;
      - `S`, `X` → `SR`.
    - `diagnostics_utf8` (the same folder): `I` with `"capabilities":{"general":{"positionEncodings":["utf-8"]}}`, `N`, `W(2)`, `S`, `X` → `R8`, `P(diagnostics/main.rig; 3:25-3:31 unknown identifier 'nosuch')`, `A(2)`, `SR`.
    - `shared_file` (folder `shared/`), Decision 15:
      - `I(shared)`, `N`, `W(2)` → `R16`, `P(shared/shared.rig; 0:10-0:16 unknown identifier 'nosuch')` once, `A(2)`;
      - didOpen `shared.rig` v1 `f :: () { }\n`, `W(3)` → `P(shared/shared.rig v 1;)`, `A(3)`;
      - `S`, `X` → `SR`.
    - `related` (folder `related/`): `I(related)` with `"capabilities":{"textDocument":{"publishDiagnostics":{"relatedInformation":true}}}`, `N`, `W(2)` → `R16`, then the publish of `related/main.rig`, then `A(2)`. The publish's one diagnostic is `1:9-1:10 '>' needs numbers, not 'V'` with `"relatedInformation":[{"location":{"uri":"@SESSIONS@/related/main.rig","range":{"start":{"line":7,"character":9},"end":{"line":7,"character":15}}},"message":"in 'bigger' with T = V, called at main.rig:8:10"}]`.
    - `related_folded` (the same folder, `"capabilities":{}`): the message is `'>' needs numbers, not 'V'\nin 'bigger' with T = V, called at main.rig:8:10`, with no `relatedInformation`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 1-3, 10-12, 15). `lsp.cpp`'s header comment gains a paragraph walking a check's end to the publish. `lsp.h:25-26` says what is published.
- [ ] **Step 4: Measure** on a copy of rig-json, release: from a didChange of `src/parse.rig` to each `publishDiagnostics`, against Fact 7's check ends. Publishing must add under 5 ms to a check's end. On a copy of Rig's repository without `exclude`, the last publish must come within 1 s of the last check's end. Record both in the PR body.
- [ ] **Step 5: Both hosts' full commands.** Commit `Publish each file's diagnostics, joined from all its programs`, push, Linux.

---

### Task 5: Failed checks, unloadable programs and errors in libraries

**Files:**
- Modify `src/lsp.cpp`: `lsp_file_diagnostics` gains Decisions 7, 8 and 9; a program's outcome change publishes its main file.
- Modify `tests/unit/test_lsp_checks.cpp`, `tests/unit/test_lsp_diagnostics.cpp`.
- Create the sessions below.

**Interfaces:**
- `static bool lsp_relocate(const Lsp_Index *x, const Lsp_Index_Diagnostic *d, s32 *file, s64 *start, s64 *end, bool *name);`: Decision 9's three places, false for the main file's (0,0). `name` means "extend from `start` with `lsp_name_end` once the text is known".
- `static String lsp_outcome_message(Arena *, const Program_Answer *);`: Decision 8's, empty for none.

- [ ] **Step 1: Write the failing tests.**
  - **`test_lsp_diagnostics.cpp`**, `lsp_relocated`. The index has files `main.rig` (project), `lib/module.rig` and `lib/x.rig` (read-only, module 1), and `Preload` (read-only, module 2). The modules are program (imports 1), lib and Preload. `strings` has `[0, 8, 5, 1]`, the `"lib"` of `#import "lib";` at `main.rig`'s start, naming `lib/module.rig`.
    - A diagnostic in `x.rig` whose related is at `main.rig` 30 → `main.rig` at 30, `name` true.
    - One with no related → the string, `[8, 13]`.
    - One in Preload → false.
    - One whose related is in `x.rig` itself, then in `main.rig` → the second.
  - **`test_lsp_checks.cpp`** (extending #320's tests, which look with `contains`):
    - `lsp_checks_crash_costs_one_check` also finds `P` of `main.rig` with `0:0-0:0 rig lsp-check stopped without an answer (exit status 0xC0000005)` (`139` on Linux), and with `exit 3`, `(exit status 3)`.
    - `lsp_checks_time_limit` finds `0:0-0:0 checking took longer than 0.3 s and was stopped`.
    - `lsp_checks_no_json` finds `0:0-0:0 rig lsp-check's output isn't an index: byte 0: expected a value, found 'n'`.
    - `lsp_checks_not_started` finds `0:0-0:0 rig lsp-check couldn't be started: ` at the start of the message.
    - `lsp_diagnostics_keep_the_last_index`: the stand-in `index`, then `exit 3` (the checker changed between the two runs through the test's setup, as `lsp_checks_answer_outlasts_a_failed_check` does). The second publish holds the failure at (0,0) and the first index's diagnostic after it.
    - `lsp_diagnostics_not_loaded`: `main.json` is `{"loaded":false,"files":[{"path":MAIN,"project":true,"hash":H}],"diagnostics":[]}` and `main.err` is `rig: error: X:1: rig.lock format 9 isn't one this rig reads; it reads 1\n`. The publish has `0:0-0:0 X:1: rig.lock format 9 isn't one this rig reads; it reads 1`. With no `.err`, the message is `the program couldn't be loaded`.
    - `lsp_diagnostics_in_a_library`: `index` answers with Decision 9's cases, the library files written under the test's folder. The publishes are on `main.rig` only, at the call's name (`lsp_name_end`) and at the import string. Each message starts with the library file's `PATH:L:C: `.
  - **Sessions:**
    - `check_timeout` (folder `hang/`): `I(hang, {"checkTimeout":1})`, `N`, `W(2)`, `S`, `X` → `R16`, `P(hang/main.rig; 0:0-0:0 checking took longer than 1 s and was stopped)`, `A(2)`, `SR`. It takes about a second.
    - `trust` (folder `trust/`):
      - `I(trust, {"runCompileTimeCode":false})`, `N`, `W(2)` → `R16`, `P(trust/main.rig; 3:18-3:24 unknown identifier 'nosuch')`, `A(2)`;
      - `{"jsonrpc":"2.0","method":"workspace/didChangeConfiguration","params":{"settings":{"rig":{"runCompileTimeCode":true}}}}`, `W(3)` → `P(trust/main.rig; 0:0-0:0 rig lsp-check stopped without an answer (exit status 3), 3:18-3:24 unknown identifier 'nosuch')`, `A(3)` (the `#run` ran, called `exit(3)`, and the last index's diagnostic is kept);
      - `S`, `X` → `SR`.
    - `cancel` (folder `cancel/`, `main.rig` the hang's text). The edit must stop the check, or the session waits out the runner's `TIMEOUT`:
      - `I` with `"rootUri":null` and no folders, `"initializationOptions":{"checkDelay":0,"checkTimeout":0}`, then `N`;
      - didOpen `@SESSIONS@/cancel/main.rig` v1 with the hang's text: a program of its own, whose check starts at once, before the next message;
      - didChange v2, no range, `main :: () {}\n`;
      - `W(2)`, `S`, `X` → `R16`, `A(2)`, `SR`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Write it** (Decisions 7-9).
- [ ] **Step 4: Both hosts' full commands.** Commit `Show failed checks and library errors on the files they reach`, push, Linux.

---

### Task 6: The spec, CONTRIBUTING and the comments

**Files:**
- Modify `docs/rig-spec.md` 10.1, `rig lsp`'s paragraph (`:5976`).
- Modify `CONTRIBUTING.md`: the sessions bullet (`:123`).
- Modify `tests/runner.cpp`: the header's sessions paragraph, if Task 3 left anything out.

- [ ] **Step 1: The spec.** In `:5976`, "It doesn't yet publish diagnostics or answer questions about the code." becomes:
  > It publishes each file's diagnostics: those of every program whose check read it, the same message at the same place once, in every file of the project, open or not, and clears them once no check finds them. An error in a library's file, or in rig's own modules, is shown where the project reaches it: on the call its line names, else on the `#import` that reaches it, its own place said in the message. A file open in no workspace folder, or left out by `exclude`, shows its own diagnostics alone. Where a document was edited after its check began, its diagnostics move with the edits, and one inside an edited range waits for the next check. A check that runs past `checkTimeout`, or that ends without an index (its `rig lsp-check` crashed, or a `#run` called `exit`), is said on the program's main file, `checking took longer than 10 s and was stopped` or `rig lsp-check stopped without an answer (exit status N)`, with the last check's diagnostics kept; a program that can't be loaded says why there. With `check` set to `off`, nothing is shown. Its own request `rig/idle`, for tests, is answered with `null` once nothing is being scanned or checked or waits to be, every message after it waiting for that answer. It doesn't yet answer questions about the code.
- [ ] **Step 2: CONTRIBUTING.** The sessions bullet gains:
  - `@SESSIONS@` (the `file:` URI of `tests/lsp/session`, whose folders hold sessions' Rig files);
  - `rig/idle`, which a session sends to wait until `rig lsp` has published what its checks found.
- [ ] **Step 3:** Commit `Describe rig lsp's diagnostics in the spec`, push, Linux.
- [ ] **Step 4: By hand**, on both systems, with a release build: the rig-json checkout as the workspace, driven by the Task 2 script with an edit that breaks `src/parse.rig` and one that fixes it. The breaking edit publishes on `src/parse.rig`, once, from the two programs; the fixing edit publishes `[]`. Then the same in Rig's repository with `exclude` `["tests/**","examples/**"]`, which publishes nothing (it has no errors).

## Notes

- **Shared read-only entries.** 90% of a Basic program's index is Basic's (Fact 8). Sharing read-only files' entries among programs, by path and hash, would bring Rig's repository without `exclude` from some 70 MiB to some 15. That needs ids that aren't one index's. Left for when a workspace needs it; #312 gives Rig's own repository `exclude`.
- **For #313-#315:**
  - Answer from `lsp_programs_of`'s first program's `Lsp_Index`.
  - Map the query's position back with `lsp_answer_file_map` then `lsp_edits_unmap` (no answer when it fails), and each result forward with `lsp_edits_map`.
  - A read-only file's text is read from the disk and checked against its `hash`.
  - #315's rename, the first request that waits, adds the list of waiting requests and `$/cancelRequest`'s `-32800` (Decision 13).
- **The budget.** The design asks for under 100 ms from the pause's end to the publish for rig-json's tests. Fact 7's test-program checks (141-157 ms on a loaded machine; #321 measured 89 ms median) are the child's cost, which this part doesn't change. Task 4's measurement shows what publishing adds.

## Settled by the maintainer

1. **Where an error in a library's file is shown:** Decision 9 as planned. On the project's call that its instance chain names, else on the `#import` that reaches it, else at the main file's start, with the library's place at the front of the message. This refines the design's "on the `#import`" for the common case of a generic given a type it can't take.

## Deviations

1. **Review Focus 6's budget for rig-json isn't met** (Task 2). Measured on Windows, release build, private bytes: `check` off 20.5 MiB; two answers 40.6 MiB, 20 MiB over rather than at most 6; after 10 more checks 40.6-44.8 MiB. Rig's repository without `exclude` (778 programs) is 170.5 MiB, under its 250.
   - **Where it goes.** Not to the indexes: with none kept at all the figure is the same. The server's process heap holds under 1 MiB (`HeapSummary`). The rest is in fully committed 4 MiB regions of the allocator's: the Windows build's `malloc` is LLVM's rpmalloc (`LLVMSupport.lib`, linked in place of the C runtime's). It maps 4 MiB at a time for each thread's heap and keeps it for the threads that come later, and it keeps freed blocks under some 4 MiB in its caches.
   - **What was done.** The worker's arenas, the child's output and the JSON tree, use 4 MiB blocks (`LSP_RUN_BLOCK`), which rpmalloc maps from the system and gives back when freed. That took two answers from 48.6 to 40.6 MiB, and ten more checks from 56.9 to 44.8.
   - **What's left.** About 4 MiB for each thread that allocates while checks run: each check's worker, and its child's output readers. It doesn't grow with the workspace or with the index's size. Removing it needs threads that don't allocate, or an allocator setting rig can't make, since the C runtime allocates before `main`. Not worth either here.
