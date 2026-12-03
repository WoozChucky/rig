# Dependencies of dependencies, rig remove and rig vendor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig get` follows a library's own `rig.lock`: its dependency lines, at any depth, join the program's lock, each marked `via` the direct dependencies that need it, and are fetched in turn. A clash stops `rig get` with nothing written. A `via` dependency can be imported only by the libraries that need it. A fetched library's `#import`s look only in the lock and in rig's own modules. `rig remove NAME` drops a direct dependency and the lines left serving nothing. `rig vendor` copies every locked tree into `PROJECT/modules/NAME`.

**Architecture:**
- **One pure function decides the lock.** `lock_resolve` (`src/package.cpp`) rebuilds every `via` line from the direct lines and each library's own lock. Those locks are read through a callback: from the cache, from freshly fetched files, or from a unit test's table. `rig get` and `rig remove` both call it, then write the result with one generalized lock writer. So a `via` line never goes stale, and a clash is found before anything is written.
- **The loader learns who imports.** Each scope of the tree is either on the program's side or one locked library, by its lock index (`Loading.scope_library`). `module_find` gains an `importer` parameter:
  - the program's side looks as today, plus the `via` check;
  - a library looks only at lock names (`PROJECT/modules/NAME` first, its vendored copy, then the cache) and rig's places.
- **`rig remove` and `rig vendor`** are new commands in `package.cpp`. They're offline: neither calls `net_permit`.

**Tech Stack:** C-style C++23 (`src/`, `tests/`), Rig (test libraries and programs), Node for the site build.

**Spec:** GitHub issue #255 (`gh issue view 255 </dev/null`). Its Decisions are binding. Also read:
- `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`, sections 3 and 4, with its scope, non-goals ("Two versions of one library in one program") and anti-goals. Two anti-goals bind this plan: a build never opens a connection, and a library's helper name never breaks another;
- `docs/rig-spec.md`: 2.14 ("Finding a module", `:340`), 10.1 (`:5650`) and 10.9 (`:6052`);
- the plans `docs/superpowers/plans/2026-12-01-lock-cache-offline.md` (#253: Decisions 8, 11, 14, 15, and "Settled" 4 to 7) and `2026-12-02-https-fetch.md` (#254: Decision 3, the `gitea` marker).

## Global Constraints

- **Base.** `main` at `cb463b7d` (#254 merged as PR #278, #257 as #276, #253 as #269). Every line number below is checked there.
  - Branch `issue/255-deps-remove-vendor`, worktree `C:\dev\rig-wt\255`.
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-03-deps-remove-vendor.md`.
- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task changes it in the same commit as the behaviour it describes.
  - User-visible changes also go in `site/features.md` and `CONTRIBUTING.md` (usage, "Using rig", and the runner's rules).
  - **README.md:** one line changes, `:94` (Libraries), in Task 5. No new line.
  - **VS Code grammar:** unchanged, since there's no new keyword or directive.
  - **Appendix A:** unchanged. The lock's EBNF lives in 10.9 (#253 Settled 7), and it already has `via`, `rig-spec.md:6074-6075`. The issue's "grammar in the Appendix" is met there, as #253's was.
  - Code is study material. Every new function, struct field and rule gets a comment in its file's style: what, the edge cases, and why.
- **Network.** `rig remove` and `rig vendor` never call `net_permit()`, so #254's gate stops any connection they'd open. `rig get` fetches through `fetch_files` alone. Every test is offline: `file://` archives packed by the runner. `RIG_NETWORK_TESTS=required` changes nothing here.
- **Release notes:** a release-notes list goes in the PR body, under `## Changed`, kept current by every task. It starts with:
  - `rig get` follows a library's own `rig.lock`: its dependency lines, at any depth, join the project's lock marked `via` the direct dependencies that need them, and are fetched in turn.
  - A clash stops `rig get` and writes nothing, neither the lock nor the cache: two tags or two URLs under one name, as in `json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get URL@TAG to choose one`.
  - A direct `rig get` of a `via` dependency settles a clash: its line loses `via`, and every library uses it.
  - `#import` of a `via` dependency works only in the libraries that need it. The program's is `'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly`.
  - **Changed:** a fetched library's `#import`s look only in the project's `rig.lock` (at `PROJECT/modules/NAME` first, then the cache) and in rig's own modules. Before, they used the program's lookup, `modules/` included. A project's own `modules/Basic` no longer replaces Basic for its libraries.
  - New command `rig remove NAME`, and new command `rig vendor`.
  - A relative `file://` URL in a library's own lock is resolved against that library's `file://` directory (Q 2).
- **Tests:**
  - Unit tests go in `tests/unit/test_package.cpp` and `tests/unit/test_load.cpp`.
  - Programs and errors go in `tests/projects/NAME/{tests,errors}`, not `tests/run` or `tests/errors`, since a `rig.lock` there would be every program's lock (#253 Settled 7).
  - The commands are tested by the runner's lock cases (`lock_tests`, `runner.cpp:7311`) and by `COMMAND_CASES` (`:3215`).
  - Each case uses its own `RIG_CACHE` under `.build/tests/lock/CASE`, and the projects use the runner's `.build/tests/cache`. Never the user's cache.
- **Expected files.** Generate each one only once the behaviour is right, then read it line by line against this plan. Use LF line endings. `tests/archives/**` stays byte-identical (`.gitattributes:1`), since the checksums below pin it.
- **Both hosts for every commit.** Run Windows before the push and Linux right after.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\255`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\255\build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/255`; never `/mnt/c`). If it's missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/255 issue/255-deps-remove-vendor`. From Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/255 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required bin/run-tests
    EOF
    ```
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by both test programs, then `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #255` and the `## Changed` list.
  - Labels `tooling` (the issue's) and `compiler` (the loader's lookup). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then a blank line and an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - No assistant, tool or session is mentioned anywhere: no `Co-Authored-By`, no trailers, no session links, in commits or in the PR.
  - A reviewer checks each task before the next starts. An independent review of the whole branch runs before the PR is marked ready.
    - Every code and test finding gets fixed, minor ones included, and so does any wrong comment.
    - Doc polish never holds the PR: it becomes `documentation` issues.
  - **Order:** Task 1 first. Task 2 needs 1. Task 3 needs only Task 2's test archives. Tasks 4 and 5 need 1 and 3.

## Facts (verified 2026-12-03 at `cb463b7d`)

1. **The lock already reads and writes `via`.**
   - `Lock_Dependency` (`load.h:250-258`) has `Array<String> via`, commented "(#255 uses it)".
   - `read_dependency` (`load.cpp:202-325`) reads `via LIST`. It checks each name is a module's and none is empty (`:263-288`), and nothing more.
   - `lock_set_dependency` (`package.cpp:501-641`) writes `via` as the last column (`:621-627`), after the checksum and after any `gitea` marker column (`:619`). The EBNF in 10.9 (`rig-spec.md:6074-6075`) has `[ blank "gitea" ]` after the URL and `[ blank "via" ... ]` last.
   - So the lock's grammar needs no change: an old lock without `via` reads as it does today.
   - The spec still says `via` "is read and kept for a later rig: this one finds a library by its name alone" (`rig-spec.md:6096`).
2. **`rig get` today** (`get_library`, `package.cpp:767-938`):
   1. it fetches the files (`fetch_files`, `:789`);
   2. it names the library (`library_name`, `:677`, which reads the library's lock but "not followed (#255 follows them)", `package.h:228`);
   3. it checks the name and the URL against the lock (`same_library`, `:708`);
   4. it installs the tree (`:883`), then writes the lock through `rig.lock.partial-PID` and `os_replace_file` (`:903-924`).
   - `get_lock_line` (`:742`) gives `GET_DIRECT` when a line with `via` is asked for at its tag (spec `:5781`).
   - Messages go through `command_get_in` (`:951`) as `*said` and `*error`, for the unit test `command_get_https` (`test_package.cpp:736`).
3. **`rig fetch`** (`command_fetch`, `package.cpp:416-459`) fetches every line in the lock's order, `via` lines included (`fetch_dependency`, `:350`). Only a test is new here.
4. **The loader's lookup** (`load.cpp`):
   - `module_find` (`:506-550`) tries, in order:
     1. the project's own module;
     2. `dirs[]`: `PROJECT/modules`;
     3. the lock's line of NAME (`locked_module`, `:470`), at `first_place`;
     4. rig's two places.
   - It has three callers: `module_loaded` (`:712`), `load_target` (`:744`, which `follow_load` `:790` and `note_not_taken` `:981` call), and `add_preload` (`:883`). `tests/unit/test_load.cpp` calls it 16 times, mostly in `module_find_order` (`:3375`) and `module_find_through_lock` (`:3477`).
   - A load knows its holder file, whose scope is `tree->file_scope[holder]`. `new_scope(l, name)` (`:680`) makes a scope, and `Loading` (`:602-657`) is the loader's own state.
   - Every module, fetched or not, gets the program's whole lookup. So a library's `#import "Basic"` finds a project's `modules/Basic`, as the program's does (`tests/projects/shadow_basic` tests the program's).
   - Two scopes can share a name. Symbols get `$2` (`lower.cpp:1028-1061`), and scopes are kept by index.
5. **The test archives** (runner header `:43-61`, `pack_test_archives` `:5628`, `pack_library` `:5439`):
   - Each `tests/archives/LIB/TAG/` is packed into `.build/tests/archives/LIB/TAG.tar.gz`, with a top directory `LIB-TAG/`.
   - `pack_library`'s `changed_file`/`change`/`to` make the tampered copies.
   - The checksums are pinned as constants (`:5361-5369`, `GREETINGS_V010` to `NO_TREE`, the checksum no archive has: `sha256-` and `0f` 32 times).
   - `ARCHIVES_URL` and `archives_url` (`:5761`) give the archives' directory as a lock writes it (spaces as `%20`, `%` as `%25`); `archives_get_url` (`:6256`) gives it as typed, unescaped, for `rig get`'s word.
   - Projects name the archives by `file://../../../.build/tests/archives/LIB` (`tests/projects/locked/rig.lock`).
   - Projects run in name order. Only the first project that names a library fetches it (`fetch.out`, header `:184-196`).
   - Two of #253's lock cases run `rig get` in a lock with another direct line whose tree no archive holds and the cache lacks, at `NO_TREE`: `get_updates` (`:6441`, `longer_name` at `greetings/longer`) and `get_keeps_a_hand_written_lock` (`:6852`, `abc` at `file:///nowhere/rig-abc`). `get_keeps_a_hand_written_lock`'s `shout` line is also not in its cache, though its archive is there.
6. **The new test libraries,** byte for byte as Task 2 gives them, were packed with `tar czf` and got with this `main`'s `bin/rig.exe` from a scratch project. Its tree hashes agree with the `sha256sum` recipe of 10.9 (with `sha256sum -t` in Git Bash, whose default prints `*`):
   - `bytes/v1.0.0`: `sha256-49af697d7ddd45a16edfb8fdbf03239deb4f76de9f05be1c96712439f02aaf45`;
   - `utf8/v1.2.0`: `sha256-3b4d4cf081d87ec14e98d864208ea3916e51c6ef875e432f8252ab5892718222`;
   - `utf8/v2.0.0`: `sha256-abadc1ee8565c170713a46587b2487fadf63972f4c98896b738e0cc874cd007f`;
   - `json/v0.1.0`: `sha256-11aa08ac0df0889aca8a2dcbd2ee06341ef20136cabd5f0bc4c9dd97b3287dcb`;
   - `chess/v1.0.0`: `sha256-2172569817450f9e2db534a1e1f018be41540a472664e5ee4c6133b34de9a7bc`;
   - `chess/v1.1.0`: `sha256-c5b444b0e896724488ce4b707057f55c2ab9574fe1368da579405faee3b25494`;
   - `sneaky/v1.0.0`: `sha256-3f466cd2412a727b9fce460f2aa8b0179d993d027ae0148574f2f9297981c950`.

   Built from `modules/` copies, `json_describe("ação")` prints `4 characters, by utf8 1.2.0`, and in a `#run` `json_describe("while compiling")` prints `15 characters, by utf8 1.2.0`. `chess_describe()` with utf8 v2.0.0 prints `chess counts with utf8 2.0.0`, compiled and interpreted.
7. **The command line.**
   - `print_usage` is at `main.cpp:6-14`, and the dispatch at `:47-81`.
   - The runner's `COMMAND_CASES` check a prefix of the usage's first line. `CHECK_CASES` (`:4559`) checks its first two lines. So new lines after `rig fetch` break neither.
   - The usage is repeated in `rig-spec.md:5652-5658` and `CONTRIBUTING.md:39-46`.
8. **The debugger tests.**
   - `run_under_debugger` (`runner.cpp:7976`) and `read_debugger_expectations` (`:7955`, which replaces `@ROOT@`) serve `tests/debug` and `tests/libraries`. `project_tests` (`:4787`) runs no debugger.
   - A library's files are named by their absolute paths in the cache (spec `:351`), and its declarations are in its module's namespace (#252).
9. **Spec places.**
   - 2.14 "Finding a module": `:340-349`.
   - 9.3: `:5332`.
   - 10.1: the usage `:5652`, `rig get` `:5770-5781` (its examples `:5772-5779`, the `via` sentence `:5781`), `rig fetch` `:5783`, the exit statuses `:5818-5820`.
   - 10.9: `via` `:6096`, **Fetching** `:6186`, **Getting a library** `:6190`, **Editing the lock** `:6194`.
   - Docs: `site/features.md:16` (Libraries), `README.md:94`.

## Decisions this plan makes

The issue's Decisions are binding. These are the rest. **(Q n)** marks a decision that is question n at the end; the plan follows its recommendation until the maintainer answers.

1. **The `via` lines are rebuilt, never patched (Q 1).** The lock is the direct lines, which the user chose, plus what follows from them. `lock_resolve` rebuilds that:
   - For each direct line D, its **closure** is read breadth-first from D's own lock, then from the locks of the lines it adds, at any depth (the issue's "a dependency's dependency's dependencies"). The nearer lock wins: a name already in D's closure is skipped. So D's own lock settles its own clashes, as a direct line settles the program's.
   - A line in D's closure joins the program's lock with D in its `via`. `via` names direct dependencies only. Its names are sorted by bytes and written joined by `,`.
   - A closure line named D, or named as any line on the way to it (a cycle), is skipped.
   - A closure line named as a direct line is settled by that line (Decision 2) and isn't followed: its own lock isn't read (nor, in `rig get`, its tree fetched), since the direct line's own closure stands for it. So json's closure, with `utf8` v2.0.0 direct, never reads utf8 v1.2.0's lock.
   - The direct lines are walked in name order, but `rig get`'s own target comes last, so a clash names the library being got second, as the issue's message does.
   - **Why rebuild:** patching (add `X` to `via`, drop it on remove) loses one fact. If `utf8` is direct and `json` also needs it, its line has no `via`, so `rig remove utf8` would delete a line `json` still needs. Rebuilding also repairs a hand-merged `via`.
2. **One version of each** (the issue's rule, made exact). A closure line L of direct D meets the line R already named `L.name`:
   - **R is direct and the same library** (`same_library`, any tag): R settles it, so nothing changes.
     - When `rig get`'s target is D or R, and the tags differ, `rig get` prints the note `kept utf8 v2.0.0, which json wants at v1.2.0`.
   - **R is direct and another library:** `json wants utf8 from file://A/utf8, but this project's utf8 is file://B/utf8; to have both, rig remove utf8, then rig get file://B/utf8@v1 as NAME`.
   - **R came from an earlier D':** each message names D' first, with R's values, then D, with L's. So `rig get`'s target, walked last, is named second, and in `rig remove` the direct line first in name order is named first.
     - The same library, tag and checksum: D joins R's `via`.
     - The same library at another tag: `json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get URL@TAG to choose one`. URL is R's, written as the lock writes it, with `--gitea ` before it when the line has the marker. D' is R's first `via` name.
     - The same library and tag with another checksum: `json and chess want utf8 v1.2.0 with different checksums, sha256-A and sha256-B; its tag has moved since one of them locked it`.
     - Another library: `json wants utf8 from file://A/utf8 but chess wants it from file://B/utf8; two libraries can't share a name in a project`.
   - **L is the same library as a line of another name** (`same_library`, or the same checksum): `json wants file://A/utf8 v1.2.0 as 'utf8', which rig.lock has as 'unicode'; a library has one name in a project` (#253 Q 5).
   - **L is named as the project's own module:** `json wants a library named 'chess', which is this project's own module`.
   - Each of these stops `rig get`, or `rig remove`. Nothing is written: neither the lock nor the cache (Decision 5).
3. **The URLs of a library's own lock lines** (`library_lock_url`):
   - An `https://` URL is taken in its lock form (`repo_url_normal`).
   - An absolute `file://` URL is taken as it is (`file_url_written`).
   - **(Q 2)** A relative `file://` URL is resolved against the directory of the library's own `file://` URL, by text alone: the two decoded, joined with `/`, `.` and `..` folded, a leading `..` kept, then written back with `file_url_written`.
     - `file://../utf8` in the lock of `file://ARCH/json` is `file://ARCH/utf8`.
     - In the lock of `file://../../archives/json`, a project-relative URL, it's `file://../../archives/utf8`.
     - A mirror then works as the library's own checkout does: its dependencies sit beside it.
   - A relative `file://` URL in the lock of an `https://` library is `'file://../utf8' is a relative file:// URL, which only a library from a file:// directory can use`, after the lock's place as Decision 4 gives every library lock message: `SOURCE's rig.lock:3: ` for fetched files (SOURCE `fetch_files`' `*source`, here the archive's URL), or `CACHE/sha256-X/rig.lock:3: ` for a cached tree.
   - The name a closure line joins under is the one the library's lock gives it, because that's the name the library's `#import` uses. Its `gitea` marker is kept.
4. **Reading a library's own lock** (the reader `lock_resolve` calls):
   - **Rig get's target:** from its fetched files (`rig.lock` at their top).
   - **A tree in the cache:** `CACHE/sha256-X/rig.lock`, trusted by its directory's name, as a build trusts it. The lock path in messages is that file's.
   - **Otherwise,** in `rig get` only: the tree is fetched (`fetch_files`, rig fetch's words, so messages name the line) and its checksum checked against the line's. A mismatch is `'utf8' (v1.2.0) from URL has the checksum sha256-X, but json's rig.lock says sha256-Y; nothing was stored`. The files are kept in memory, by checksum, for Decision 5.
   - **In `rig remove`,** a tree the cache lacks is `'chess' (v1.1.0) isn't in the cache, and rig remove reads its rig.lock; run rig fetch first`.
   - A library with no `rig.lock` has no dependencies.
   - A library lock that isn't right is `SOURCE's rig.lock:LINE: MESSAGE`, as `library_name` says it today. Its `module` line and its own `via`s are ignored.
5. **`rig get` is all or nothing.**
   - It resolves first.
   - Then it installs every tree it fetched (the target's and its dependencies'), in name order. A failed install stops it before the lock is written, and trees already installed stay: they're checksummed and harmless, as #253's concurrent install allows.
   - Then it writes the lock once (`lock_write_dependencies`, through `rig.lock.partial-PID`, as today).
   - A clash, or a dependency that can't be fetched or checked, writes nothing, neither the lock nor the cache. The runner checks this.
   - **Nothing is written** when the rebuilt dependency lines equal those read (same words; the lines aren't compared as text), even in a lock that isn't aligned. That's #253's rule, widened to every line.
6. **What `rig get` and `rig remove` print** on stdout, after the target's own line (#253's `Get_Change` texts, or `removed json v0.1.0`). Each line that changed is listed, in name order (`lock_changes`):
   - `added utf8 v1.2.0 via json`;
   - `updated utf8 v1.3.0 (was v1.2.0) via json`;
   - `changed utf8 v1.2.0: file://B/utf8 sha256-B (was file://A/utf8 sha256-A) via json` (the same tag with another URL, marker or checksum: a mirror, or a tag that moved since; ` gitea` follows a marked line's URL);
   - `utf8 v1.2.0 is via chess,json now` (its `via` changed alone);
   - `removed utf8 v1.2.0, which nothing needs now`;
   - `utf8 v1.2.0 is no longer a direct dependency; it stays via json` (`rig remove` of a direct line a library needs);
   - and for `rig get` of a `via` line at another tag, GET_UPDATED's text plus `; it's a direct dependency now`.

   Decision 2's `kept` notes come last.
7. **Who may import a locked library** (`lock_import_allowed`). For a lock line D with a `via` list V, and an importer I:
   - **I is a library** (a lock line): it may import D when D has no `via`, when I ∈ V, or when I's own `via` shares a name with V. That last is "the dependencies those modules reach": utf8 (via json) may import bytes (via json).
   - **I is on the program's side:** the program's files, its own module (the lock's `module` line), its `PROJECT/modules/X` whose X isn't a lock name, and rig's own modules. It may import D only when D has no `via`.
   - **The messages,** at the `#import`'s string, in the importer's file (a library's is in the cache, `@CACHE@/sha256-…/module.rig`):
     - from the program's side: `'utf8' is json's dependency, not this program's; rig get URL@TAG to use it directly`. URL is the line's URL as the lock writes it, and `--gitea ` comes before it when the line is marked. With several names: `json's and chess's`, or `a's, b's and c's`, in `via`'s order;
     - from a library: `'utf8' is json's dependency, not sneaky's`.
   - This check comes before the tree is looked for. So a spec example shows it with no cache, and a vendored copy gets the same answer.
   - Reading stays lenient. A `via` name that names no direct line, after a hand edit, is no error. It just grants nothing, and the next `rig get` or `rig remove` rewrites it.
8. **A name in the lock is that library throughout the project.**
   - `PROJECT/modules/NAME`, for a lock name, is its vendored copy. Every importer that may import it tries that copy first, then the cache. That's today's order for the program (2.14 already says "a library the project keeps a copy of in modules builds without the cache").
   - So a scope's library is decided by its name: `scope_library[s]` is the index of the lock line named as scope s, else the program's side (`IMPORTER_PROGRAM`). Preload and the own module can never be lock names, since #253's reading refuses both.
9. **A library's `#import` lookup** (`module_find` with a library importer), the issue's "never the program's `modules/` or the library's own":
   - a lock name: Decision 7's check, then `PROJECT/modules/NAME`, then the cache (`locked_module`'s messages);
   - any other name: rig's two places alone.
   - The "there's no module" list is `PROJECT/rig.lock, DIR1 and DIR2`.
   - The project's own module is never found from a library.
   - A library and the program can then each have a module of one name: the program's `modules/Basic` and the library's rig Basic. They're two scopes, linked side by side (`$2`), each in its own namespace. `tests/projects/own_basic_and_library` pins this.
10. **`rig remove NAME`** (`command_remove`, `package.cpp`):
    - Its words: exactly one, else the usage and status 2.
    - Its project: the nearest lock from the current directory up. With none: `there's no rig.lock in 'DIR' or above it; there's nothing to remove`, status 1.
    - NAME not in the lock: `there's no 'json' in rig.lock` (NAME shown as `load_shown_name` shows it).
    - NAME a `via` line: `'utf8' is json's dependency, not this program's; rig remove takes it out once nothing needs it`. The names are listed as in Decision 7.
    - Otherwise the lock is rebuilt (Decision 1) from the other direct lines, its locks read from the cache (Decision 4). A missing tree, or a clash NAME used to settle, says why, with nothing written. For a clash: `utf8 can't go: ` + Decision 2's message.
    - The lock is written as `rig get` writes it, and the result printed (Decision 6).
    - **The cache is never touched.** It's shared by every project and never pruned (#253 Decision 10).
    - **A vendored copy:** when `PROJECT/modules/NAME/.rig-vendor` exists for a line that went, `rig remove` prints `modules/json, which rig vendor made, is still there; delete it, or the project keeps using it`. It doesn't delete it.
11. **`rig vendor`** (`command_vendor`, `package.cpp`):
    - Its words: none, else the usage and status 2.
    - Its project: as for `rig remove`, with `...; rig get makes one` when there's no lock. A lock with no dependency lines does nothing and exits 0.
    - **Offline (Q 4).** A tree the cache lacks is `'json' (v0.1.0) isn't in the cache; run rig fetch, then rig vendor`.
    - **Each tree is checked before it's copied.** It's hashed from the disk (`tree_hash_directory`), since a copy gets committed. A changed tree is `--verify`'s message.
    - **An existing `PROJECT/modules/NAME` (Q 3):**
      - with a `.rig-vendor` marker whose checksum is the line's, and files unchanged: `json v0.1.0 is vendored already`, left alone;
      - with a marker and unchanged files at another checksum: it's replaced, `vendored json v0.2.0 (was v0.1.0)`;
      - with a marker but files that changed since: `'PROJECT/modules/json' has changed since rig vendor wrote it; move it away to vendor json again`;
      - with no marker: `'PROJECT/modules/json' isn't a copy rig vendor made; move it away to vendor json`.
      - "Unchanged" means `tree_hash_directory` of the copy, the marker left out, equals the marker's checksum.
    - **The marker** is `PROJECT/modules/NAME/.rig-vendor`, one line: `# made by rig vendor; NAME URL TAG CHECKSUM`. It isn't a `.rig` file, so no build reads it.
    - **All or nothing.** Every line is checked first. Any refusal means status 1 with nothing written.
    - **Then each line in the lock's order:**
      1. the files go into `modules/.NAME.partial-PID/` (no module's name, so never found), then the marker;
      2. an old copy is renamed to `modules/.NAME.old-PID`;
      3. the new one is renamed to `modules/NAME`;
      4. the old one is removed.
      - It prints `vendored json v0.1.0`.
      - A failure removes the partial directory and puts the old copy back.
    - `rig.lock` is never written.
    - Lines the lock no longer has are left in `modules/`. `rig remove` says so (Decision 10).
12. **The debugger** (the issue's "where it applies"):
    - A `via` library is a module like any other. Its files are named by their cache paths in PDB and DWARF, and its declarations are in its namespace (`utf8::utf8_length`). A vendored copy's files are its `PROJECT/modules/NAME` paths. Nothing in the backend changes.
    - The runner learns debugger scripts for project programs, `NAME/tests/P.gdb` and `P.cdb` with their `.expect`s, as `tests/debug`'s are. Expectations get `@CACHE@` beside `@ROOT@`.
    - One test (Task 3) pins a `via` library's frame and its cache path.
13. **`#run`:** the loader serves `#run` and the build alike, so nothing is special. `via_dependencies/tests/uses_json.rig` calls through json into utf8 and bytes in a top-level `#run`, and it's interpreted too.

## Review Focus

1. **Locks edited or merged by hand.** A `via` naming a library that's gone, a direct line that also has `via`, two branches each adding a library, `via` names out of order. A build must read them, and grant nothing to a stale name. The next `rig get` or `rig remove` rewrites the `via` lines from the libraries' locks. Tests: Task 1's `lock_resolve_repairs_via`, Task 3's `module_find_via_rules` (stale name).
2. **Two modules of one name in one program:** a project's `modules/Basic` with a library that uses rig's Basic. It must check, build, link (`$2`), interpret and run, each Basic seen only by its own importers. Test: Task 3's `tests/projects/own_basic_and_library`.
3. **Relative `file://` URLs joined on both hosts:**
   - drive letters, `file:///C:/`, `%20` and `%25` in either part;
   - `..` past the base's start (kept), `..` past a drive or the root (refused, `'file://../../../x' reaches above file://C:/m's root`);
   - a library from `https://`.

   Test: Task 1's `library_lock_url_rules`.
4. **Cycles and diamonds in libraries' locks:**
   - utf8's lock naming json;
   - two direct libraries that need one at the same tag (a `via` of two);
   - a library deep in a closure at another tag than the direct library's own lock says (the nearer wins);
   - a library's lock naming the project's own module.

   Tests: Task 1's `lock_resolve_cycles_and_diamonds` and `lock_resolve_refusals`.
5. **Interrupted or failing writes.**
   - `rig vendor` with a file held open on Windows, or a `modules/` that can't be written. No `.partial-*` or `.old-*` may be left, and the old copy is put back.
   - `rig remove` writes through `rig.lock.partial-PID`.

   Tests: Task 5's `vendor_cannot_write` (Linux: a read-only `modules/`; Windows: a file of the old copy held open), Task 4's `remove_writes_nothing_on_refusal`.

---

### Task 1: Resolving a lock from its libraries' locks, and writing it

**Spec sections:** none yet. Task 2 writes them with `rig get`.

**Files:**
- Modify: `src/package.h`, `src/package.cpp`.
- Test: `tests/unit/test_package.cpp`.

**Interfaces:**
- Consumes: `Lock_Dependency`, `project_read_lock` (`load.h`), `same_library` (`package.cpp:708`), `file_url_path` (`:29`), `file_url_written`, `repo_url_normal`.
- Produces:
```cpp
// package.h
// The dependency lines of the library `library`'s own rig.lock (Decision 4), their URLs made the project's
// (library_lock_url), into *lines, in the arena; none for a library with no lock. False with *why, the whole
// message.
typedef bool (*Lock_Reader)(void *context, Arena *a, const Lock_Dependency *library, Array<Lock_Dependency> *lines,
                            String *why);
// The URL a line of `library_url`'s own lock, `line_url`, is in the project's lock (Decision 3); false with *why
// (without the lock's path and line, which the caller adds).
bool library_lock_url(Arena *a, String library_url, String line_url, String *url, String *why);
// The project's lock lines rebuilt (Decisions 1, 2): `direct`, its direct lines (their via ignored), and every
// line their libraries' locks reach, each via the direct lines that need it (names sorted), all sorted by name,
// into *lines. `last`: the direct line rig get asked for, walked last; empty for rig remove. `own_module`: the
// project's own module's name. *notes gets Decision 2's `kept ...` notes. False with *why, the clash's message
// or the reader's; nothing in *lines then.
bool lock_resolve(Arena *a, String project_directory, String own_module, Array<Lock_Dependency> direct, String last,
                  Lock_Reader read, void *context, Array<Lock_Dependency> *lines, Array<String> *notes, String *why);
// Lock text `text` with its dependency lines replaced by `lines` (any order): sorted into the old lines' places, one
// more place after the last for each extra line (after the module line, else the format line, when there's none),
// the places left over dropped; aligned, everything else byte for byte (#253 Decision 14). A text with no format
// line (none, or `touch rig.lock`'s) is a new lock, the header lock_set_dependency writes today, then the lines.
// lock_set_dependency becomes: text's lines with `dependency`'s set, then this.
String lock_write_dependencies(Arena *a, String text, Array<Lock_Dependency> lines);
// Decision 6's lines for the change from `before` to `after`, in name order, but `skip`'s (the target, said on
// its own, by the caller).
Array<String> lock_changes(Arena *a, Array<Lock_Dependency> before, Array<Lock_Dependency> after, String skip);
// Whether two lock lines' word sets are one (Decision 5's "nothing to write").
bool lock_lines_equal(Array<Lock_Dependency> x, Array<Lock_Dependency> y);
```

- [ ] **Step 1: Write the failing tests** in `test_package.cpp`. Each uses a fake `Lock_Reader` over a table from a library's name and tag to its lines.
  - `library_lock_url_rules`:
    - `file://C:/m/json` with `file://../utf8` → `file://C:/m/utf8` (Windows); `file:///srv/m/json` with `file://../utf8` → `file:///srv/m/utf8` (Linux);
    - `file://../../a/json` with `file://../utf8` → `file://../../a/utf8`;
    - `file://m%20x/json` with `file://../u%25/v` → `file://m%20x/u%25/v`;
    - an absolute `file:///x/u` stays as it is;
    - `https://GitHub.com/o/u.git` → `https://github.com/o/u`;
    - `https://github.com/o/json` with `file://../utf8` → Decision 3's refusal;
    - `file:///m/json` with `file://../../../u` → the refusal past the root (Review Focus 3).
  - `lock_resolve_merges`:
    - direct `json`, whose lock has `utf8` (v1.2.0) and `bytes … via utf8` → `bytes via json`, `json`, `utf8 via json`;
    - add direct `chess` whose lock has `utf8` v1.2.0 → `utf8 via chess,json`;
    - `chess` v1.1.0, whose lock names only `utf8`, while utf8's own lock names `bytes` → `bytes via chess,json` (the depth rule).
  - `lock_resolve_refusals`, each message exact (Decision 2): tags, checksums, two URLs, a direct line of another URL, two names for one library, the own module's name, and the reader's failure passed through.
  - `lock_resolve_settles`:
    - direct `utf8` v2.0.0 with `json` wanting v1.2.0 → no clash, `utf8` stays direct with no `via`;
    - with `last = "json"`, the note is `kept utf8 v2.0.0, which json wants at v1.2.0`;
    - with `last` empty, there's no note.
  - `lock_resolve_cycles_and_diamonds`: a cycle json↔utf8; the nearer wins (json's lock says bytes v2, utf8's says v1 → v2); a `via` of two, sorted.
  - `lock_resolve_repairs_via`: direct lines given with stale `via` (ignored) come out with the `via` computed.
  - `lock_write_dependencies_places`:
    - three lines become two: the third place goes and a comment between them stays;
    - two become four: the new ones go after the last;
    - the result read back with `project_read_lock` gives the lines;
    - `lock_set_dependency`'s four existing tests still pass unchanged.
  - `lock_changes_lines`: each Decision 6 text, in name order, `skip` left out.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe lock_resolve`, `bin\unit-tests.exe library_lock_url`, `bin\unit-tests.exe lock_write` and `bin\unit-tests.exe lock_changes`. Expected: compile errors, since `lock_resolve` is undeclared.
- [ ] **Step 3: Implement** Decisions 1 to 3 and 6. `lock_set_dependency` becomes a wrapper of `lock_write_dependencies`, its documented behaviour unchanged. `library_lock_url`'s folding is text-only: no `os_` call.
- [ ] **Step 4: Run the tests** with both hosts' full commands. Expected: all pass, #253's and #254's lock tests unchanged.
- [ ] **Step 5: Commit.** `git commit -m "Resolve a lock's via lines from its libraries' own locks"`, then push and open the draft PR.

### Task 2: `rig get` follows a library's lock

**Spec sections:**
- 10.9:
  - the `via` bullet (`:6096`) says what `via` means now;
  - a new paragraph, **Dependencies of dependencies**, before **Editing the lock**, covers Decisions 1 to 5, the relative `file://` rule (Decision 3) and the design's example lock;
  - **Getting a library** says the library's own lock is followed and fetched in turn, all or nothing;
  - **Editing the lock** says the `via` lines are rebuilt each time.
- 10.1:
  - `rig get` (`:5779-5781`) gains an example after `added json v0.1.0`: `added utf8 v1.2.0 via json`, a clash, and a direct get that settles it;
  - the exit statuses gain a clash.
- 9.3: the clash messages.

**Files:**
- Modify: `src/package.h`, `src/package.cpp` (`get_library`, `library_name`'s comment), `tests/runner.cpp` (the archive constants, the new cases, the header, and #253's `get_updates` and `get_keeps_a_hand_written_lock`, Step 4), `CONTRIBUTING.md` (the lock cases), `docs/rig-spec.md`.
- Create:
  - `tests/archives/bytes/v1.0.0/`, `utf8/v1.2.0/`, `utf8/v2.0.0/`, `json/v0.1.0/`, `chess/v1.0.0/`, `chess/v1.1.0/`, `sneaky/v1.0.0/`, below;
  - the runner-made archive `json-badsum/v0.1.0.tar.gz`: json v0.1.0 with its lock's utf8 checksum changed to `NO_TREE`, through `pack_library`'s `changed_file`.
- Test: `tests/unit/test_package.cpp` (`command_get_in` with a fake transport, for an `https://` library whose lock has a relative `file://` line).

**The test libraries,** byte for byte, LF. The checksums (Fact 6) are pinned as runner constants beside `GREETINGS_V010`:
- `bytes/v1.0.0/module.rig`:
  ```
  // bytes: the test library utf8 v1.2.0 needs, two levels below a program
  // that gets json (tests/archives).
  byte_count :: (text: string) -> int {
      return text.count;
  }
  ```
  and `rig.lock`: `rig.lock 1\nmodule bytes\n`.
- `utf8/v1.2.0/module.rig`:
  ```
  #import "bytes";

  // The characters of `text`: each byte but a continuation byte, 10xxxxxx,
  // starts one.
  utf8_length :: (text: string) -> int {
      n := 0;
      for i: 0..byte_count(text) - 1 {
          if (text[i] & 0xC0) != 0x80 { n += 1; }
      }
      return n;
  }

  utf8_version :: () -> string { return "1.2.0"; }
  ```
  and `rig.lock`: `rig.lock 1\nmodule utf8\nbytes  file://../bytes  v1.0.0  sha256-49af…af45\n` (the full checksum).
- `utf8/v2.0.0/module.rig`:
  ```
  // utf8 v2.0.0 counts on its own, and needs no other library.
  utf8_length :: (text: string) -> int {
      n := 0;
      for i: 0..text.count - 1 {
          if (text[i] & 0xC0) != 0x80 { n += 1; }
      }
      return n;
  }

  utf8_version :: () -> string { return "2.0.0"; }
  ```
  and `rig.lock`: `rig.lock 1\nmodule utf8\n`.
- `json/v0.1.0/module.rig`:
  ```
  #import "Basic";
  #import "utf8";

  // Says how many characters `text` has, and which utf8 counted them.
  json_describe :: (text: string) {
      print_int(utf8_length(text));
      print_string(" characters, by utf8 ");
      print_line(utf8_version());
  }
  ```
  and `rig.lock`, as `rig get` writes one:
  ```
  rig.lock 1
  module json
  bytes  file://../bytes  v1.0.0  sha256-49af697d7ddd45a16edfb8fdbf03239deb4f76de9f05be1c96712439f02aaf45  via utf8
  utf8   file://../utf8   v1.2.0  sha256-3b4d4cf081d87ec14e98d864208ea3916e51c6ef875e432f8252ab5892718222
  ```
- `chess/v1.0.0/` and `chess/v1.1.0/`: the same `module.rig`:
  ```
  #import "Basic";
  #import "utf8";

  chess_describe :: () {
      print_string("chess counts with utf8 ");
      print_line(utf8_version());
  }
  ```
  Their `rig.lock`s:
  - v1.0.0: `rig.lock 1\nmodule chess\nutf8  file://../utf8  v2.0.0  sha256-abad…007f\n`;
  - v1.1.0: `… v1.2.0  sha256-3b4d…8222\n`. It has no `bytes` line on purpose: the depth rule (Decision 1) must find bytes through utf8's lock.
- `sneaky/v1.0.0/module.rig`:
  ```
  // sneaky imports utf8, which its own rig.lock doesn't name.
  #import "utf8";

  sneaky_length :: (text: string) -> int { return utf8_length(text); }
  ```
  and `rig.lock`: `rig.lock 1\nmodule sneaky\n`.

**Interfaces:**
- Consumes: Task 1's `lock_resolve`, `Lock_Reader`, `library_lock_url`, `lock_write_dependencies`, `lock_changes` and `lock_lines_equal`; #253's `fetch_files`, `cache_install` and `tree_hash`.
- Produces:
```cpp
// package.cpp (static): rig get's and rig remove's Lock_Reader context: the cache, whether fetching is allowed
// (rig get), the project's directory, and the trees fetched so far, by checksum, which get_library installs
// once the lock resolves.
struct Lock_Trees;
static bool read_library_lock(void *context, Arena *a, const Lock_Dependency *library, Array<Lock_Dependency> *lines,
                              String *why);
```
  `command_get_in`'s `*said` may now hold several lines, joined by `\n`.

- [ ] **Step 1: Write the failing lock cases** in `runner.cpp`. Each starts with a fresh `.build/tests/lock/CASE` and its own cache. `ARCH` is the archives' directory: `archives_get_url`'s in a word given to `rig get`, and `archives_url`'s (escaped, Fact 5) in a lock line and in a message that names a lock line's URL.
  - `get_follows_dependencies`: `rig get file://ARCH/json@v0.1.0` in an empty `app` prints `added json v0.1.0\nadded bytes v1.0.0 via json\nadded utf8 v1.2.0 via json\n`.
    - The lock is exactly the header and `bytes  file://ARCH/bytes  v1.0.0  sha256-49af…  via json`, `json   file://ARCH/json   v0.1.0  sha256-11aa…`, `utf8   file://ARCH/utf8   v1.2.0  sha256-3b4d…  via json`, aligned.
    - The cache holds those three trees.
    - `rig build main.rig` (`#import "json"; main :: () { json_describe("ação"); }`) runs and prints `4 characters, by utf8 1.2.0`.
  - `get_adds_to_via`: then `rig get file://ARCH/chess@v1.1.0` prints `added chess v1.1.0\nbytes v1.0.0 is via chess,json now\nutf8 v1.2.0 is via chess,json now\n`.
  - `get_conflict`: in a project with json, `rig get file://ARCH/chess@v1.0.0` gives exactly `rig: error: json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get file://ARCH/utf8@TAG to choose one` and exits 1. The lock is byte-identical, and the cache has no new `sha256-*` (utf8 v2.0.0's isn't there).
  - `get_settles_by_direct`:
    1. `rig get file://ARCH/utf8@v2.0.0` prints `updated utf8 v2.0.0 (was v1.2.0); it's a direct dependency now\nkept utf8 v2.0.0, which json wants at v1.2.0\n`;
    2. `rig get file://ARCH/chess@v1.0.0` then prints `added chess v1.0.0`;
    3. the build prints `4 characters, by utf8 2.0.0`.
  - `get_direct_of_a_via`: `rig get file://ARCH/utf8@v1.2.0` after json prints `utf8 v1.2.0 is a direct dependency now\nbytes v1.0.0 is via json,utf8 now\n`. utf8's line has no `via`, and bytes' is `via json,utf8`: utf8, direct now, needs it through its own lock (Decision 1), which is what lets utf8 import it (Decision 7). A second time prints `utf8 v1.2.0 is in rig.lock already`, and the lock is byte-identical.
  - `get_fetches_what_the_cache_lacks`: a committed lock with json's three lines and an empty cache. `rig get …/chess@v1.1.0` fetches all four trees, installs them, and prints `get_adds_to_via`'s lines: `added chess v1.1.0\nbytes v1.0.0 is via chess,json now\nutf8 v1.2.0 is via chess,json now\n`.
  - `get_dependency_checksum`: `rig get file://ARCH/json-badsum@v0.1.0 as json` gives `rig: error: 'utf8' (v1.2.0) from file://ARCH/utf8 has the checksum sha256-3b4d…, but json's rig.lock says sha256-0f0f…; nothing was stored`, exit 1, nothing written.
  - `fetch_with_via_lines`: a lock with the three json lines and an empty cache. `rig fetch` prints `fetched bytes v1.0.0\nfetched json v0.1.0\nfetched utf8 v1.2.0\n`.
  - **Unit:** `command_get_https_with_a_relative_dependency` (fake transport serving an archive whose lock has `utf8 file://../utf8 …`) gives Decision 3's refusal, with no lock written.
- [ ] **Step 2: Run them to see them fail.** Run `bin\run-tests.exe`. Expected: the new cases fail, since `get_follows_dependencies` prints only `added json v0.1.0`.
- [ ] **Step 3: Implement** Decisions 4 and 5 in `get_library`:
  1. Read the lock as today.
  2. The direct lines are the lock's lines without `via`, with the target's set.
  3. Resolve with `read_library_lock`.
  4. Install every fetched tree, then write once.
  5. Say the target's `Get_Change` text, then `lock_changes`, then the notes.

  `get_lock_line` keeps its job of naming the target's change.
- [ ] **Step 4: Write the spec, then run the tests** with both hosts' full commands. Expected: all pass, #253's `get_*` cases unchanged but two.
  - `rig get` now reads every direct line's own lock (Settled 1), fetching what the cache lacks. `get_updates` and `get_keeps_a_hand_written_lock` (Fact 5) have a direct line at `NO_TREE` that no archive holds, so `rig get` would refuse: each case first makes an empty `CACHE/NO_TREE` directory in its own cache, a tree with no `rig.lock`, trusted by its name (Decision 4), and its `expect_cache` lists it.
  - `get_keeps_a_hand_written_lock`'s `shout` line is then fetched from its archive and installed (Decision 5); the case doesn't check its cache, and its output and lock are unchanged.
  - Any other case whose output changes says why in its comment.
- [ ] **Step 5: Commit.** `git commit -m "Follow a library's own rig.lock in rig get, marking lines via"`, then push.

### Task 3: Who may import a `via` library, and what a library's imports see

**Spec sections:**
- 2.14 "Finding a module" (`:340-349`):
  - the places are the program's side's;
  - a library's `#import`s look at lock names (`PROJECT/modules/NAME`, then the cache) and rig's places alone (Decision 9);
  - a name in the lock is that library throughout the project (Decision 8);
  - Decision 7's rule and messages;
  - a `rig error` example with a `file=rig.lock` block, `json … sha256-0f…` direct and `utf8 … sha256-0e… via json`, and `#import "utf8";`, whose output is the via message (Decision 7: it needs no cache).
- 10.9: the `via` bullet points to 2.14.
- 9.3: the two messages.

**Files:**
- Modify:
  - `src/load.h`, `src/load.cpp` (`module_find`, `module_loaded`, `load_target`, `add_preload`, `new_scope`, `Loading`);
  - `tests/unit/test_load.cpp` (16 calls gain `IMPORTER_PROGRAM`);
  - `tests/runner.cpp` (project debugger scripts, `@CACHE@` in debugger expectations, the header);
  - `CONTRIBUTING.md`, `docs/rig-spec.md`.
- Create:
  - `tests/projects/via_dependencies/`:
    - `rig.lock`: json direct, `sneaky` direct, and `bytes` and `utf8` via json, at `file://../../../.build/tests/archives/LIB`, aligned as `rig get` writes them;
    - `fetch.out`: `fetched bytes v1.0.0\nfetched json v0.1.0\nfetched sneaky v1.0.0\nfetched utf8 v1.2.0\n`;
    - `tests/uses_json.rig`, with its `.out`, `.build.out`, `.gdb` and `.gdb.expect`, `.cdb` and `.cdb.expect`;
    - `errors/imports_utf8.rig`, `errors/imports_bytes.rig` and `errors/library_imports_a_via.rig`, each with its `.err`.
  - `tests/projects/own_basic_and_library/`:
    - `rig.lock`: greet, greetings v0.1.0;
    - an empty `fetch.out` (`locked`, earlier in name order, fetched it);
    - `modules/Basic/module.rig`: `puts` and `hello :: () { puts("the project's own Basic"); }`;
    - `tests/both.rig` with its `.out`.

**Interfaces:**
- Consumes: #253's `Project`, `locked_module` and `module_in_place`.
- Produces:
```cpp
// load.h
const s64 IMPORTER_PROGRAM = -1;  // module_find's importer on the program's side (Decision 7)
// module_find gains `s64 importer` after `name`: IMPORTER_PROGRAM, or the index in project->dependencies of the
// library whose file holds the #import (Decisions 8, 9).
String module_find(Arena *a, const Project *project, const Module_Places *places, String name, s64 importer,
                   Array<String> *looked, String *why);
// Whether `importer` may import `dependency`, a line of project's lock (Decision 7); false with *why, the message.
bool lock_import_allowed(Arena *a, const Project *project, s64 importer, const Lock_Dependency *dependency,
                         String *why);
// load.cpp: Loading gains `Array<s64> scope_library;` by scope index; new_scope(l, name) sets it (Decision 8).
```

- [ ] **Step 1: Write the failing unit tests** (`test_load.cpp`):
  - `module_find_for_a_library`: a project with `modules/util`, `modules/Basic`, `modules/json` (vendored), own module `app`, and lock lines `json` and `util2`, cached; the places (`test_places`) with a `Basic`. From importer `json`'s index:
    - `util` → `{}`, its `looked` being `PROJECT/rig.lock`, place 1 and place 2;
    - `app` → `{}`;
    - `Basic` → the places' (rig's), not the project's `modules/Basic`;
    - `json` → `PROJECT/modules/json/module.rig`;
    - `util2` → the cache's.
  - `module_find_via_rules`: lines `json`, `chess`, `utf8 via json`, `bytes via json`, `odd via gone`:
    - from the program, `utf8` → `'utf8' is json's dependency, not this program's; rig get URL@v1.2.0 to use it directly`;
    - from json: `utf8` found;
    - from utf8: `bytes` found;
    - from chess: `utf8` → `'utf8' is json's dependency, not chess's`;
    - a `via json,chess` line, as a hand edit leaves it unsorted, names both in `via`'s order (`json's and chess's`);
    - a `gitea` line's message has `rig get --gitea`;
    - `odd`, whose `via` names no lock line (a stale hand edit), is refused from the program and from every library, `'odd' is gone's dependency, not this program's; …`, and the lock still reads (Review Focus 1).
  - The existing `module_find_*` tests pass unchanged with `IMPORTER_PROGRAM`.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe module_find`. Expected: compile errors, since `IMPORTER_PROGRAM` is undeclared.
- [ ] **Step 3: Implement** Decisions 7 to 9:
  - `load_target` (which `follow_load` and `note_not_taken` both call) passes `l->scope_library[tree->file_scope[holder]]`.
  - `module_loaded` gains the holder for the same.
  - `add_preload` passes `IMPORTER_PROGRAM`.
  - `follow_load` gives a new scope its lock index by name.
- [ ] **Step 4: The project tests.**
  - **`via_dependencies`:**
    - `uses_json.rig` is `#import "json";\n\n#run { json_describe("while compiling"); }\n\nmain :: () {\n    json_describe("ação");\n}\n`. Its `.build.out` is `15 characters, by utf8 1.2.0` and its `.out` `4 characters, by utf8 1.2.0`. It's interpreted and checked too.
    - **The debugger scripts:**
      - gdb: `break utf8_length`, `run`, `bt`. The expectation holds `utf8_length`, `@CACHE@/sha256-3b4d…8222/module.rig:6` (its body's first line, `n := 0;`, where a breakpoint on a procedure stops, as in `tests/debug/aggregates.gdb.expect`), `json_describe` and `@CACHE@/sha256-11aa…dcbd/module.rig:6`.
      - cdb: `bp uses_json!utf8::utf8_length`, `g`, `k`. The expectation holds `utf8::utf8_length` and the same file and line.
    - **The errors:**
      - `imports_utf8.err`: `tests/projects/via_dependencies/errors/imports_utf8.rig:1:9: error: 'utf8' is json's dependency, not this program's; rig get file://../../../.build/tests/archives/utf8@v1.2.0 to use it directly`, then the line and the caret. `imports_bytes.err` is the same for bytes.
      - `library_imports_a_via.rig` imports sneaky and calls `sneaky_length`. Its `.err` is `@CACHE@/sha256-3f46…c950/module.rig:2:9: error: 'utf8' is json's dependency, not sneaky's`, then the line and the caret, and whatever follows from the lost file, as generated.
  - **`own_basic_and_library`:** `both.rig` is `#import "Basic";\n#import "greet";\n\nmain :: () {\n    hello();\n    greet("library");\n}\n`. Its `.out` is `the project's own Basic\nHello, library`, built, interpreted and checked.
  - **The runner:** `project_tests` runs `NAME/tests/P.{gdb,cdb}` with `run_under_debugger` after the build, skipped as `tests/debug`'s are without a debugger. `@CACHE@` is replaced in `read_debugger_expectations`.
- [ ] **Step 5: Write the spec, then run the tests** with both hosts' full commands. Expected: all pass, `shadow_basic`, `locked` and `modules_before_lock` unchanged, and the spec example passes.
- [ ] **Step 6: Commit.** `git commit -m "Keep via libraries to the modules that need them"`, then push.

### Task 4: `rig remove NAME`

**Spec sections:**
- 10.1:
  - the usage gains `rig remove NAME` after `rig fetch`;
  - a paragraph and an example: removing json prints `removed json v0.1.0` and `removed utf8 v1.2.0, which nothing needs now`;
  - the exit statuses: 1 per Decision 10, and 2 for any words but one name.
- 10.9: a **Removing** paragraph (Decision 10).
- 9.3: the messages.

**Files:**
- Modify: `src/package.h`, `src/package.cpp`, `src/main.cpp` (usage and dispatch), `tests/runner.cpp` (cases, `COMMAND_CASES`), `CONTRIBUTING.md` (usage, "Using rig"), `docs/rig-spec.md`.
- Test: `tests/unit/test_package.cpp`.

**Interfaces:**
- Consumes: Task 1's `lock_resolve`, `lock_write_dependencies`, `lock_changes`; Task 2's `read_library_lock` (fetching off).
- Produces:
```cpp
// package.h
int command_remove(Arena *a, Array<String> words, void (*print_usage)());
// command_remove's work in `directory`, for its unit test: *said its stdout lines, *error its message.
int command_remove_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, String *said,
                      String *error);
```
  The usage becomes:
  ```
  usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--quiet] [--link FILE]... [--dynamic NAME]...
         rig check FILE.rig [--stdin | --stdin-for FILE.rig]
         rig get [--gitea] URL@TAG [as NAME]
         rig fetch [--verify]
         rig remove NAME
         rig version [--verbose]
  ```

- [ ] **Step 1: Write the failing tests.**
  - **Unit:** `command_remove_rules` builds a scratch project and a cache under `.build/tests/command_remove_rules` (made trees with locks, no archives), `RIG_CACHE` naming that cache while it runs and put back after, as `command_get_https` (`test_package.cpp:736`) does. It checks each refusal message exactly: no lock, unknown name, a `via` line, a missing tree, a clash, and words that give 2.
  - **Lock cases:**
    - `remove_direct_and_its_dependencies`: after `get json`, `rig remove json` prints `removed json v0.1.0\nremoved bytes v1.0.0, which nothing needs now\nremoved utf8 v1.2.0, which nothing needs now\n`. The lock is its header lines alone, byte for byte, and the cache still holds all three trees.
    - `remove_keeps_what_another_needs`: json and chess v1.1.0, then `rig remove json` → `removed json v0.1.0\nbytes v1.0.0 is via chess now\nutf8 v1.2.0 is via chess now\n`.
    - `remove_a_direct_one_another_needs`: `get utf8@v1.2.0`, `get json`, then `rig remove utf8` → `utf8 v1.2.0 is no longer a direct dependency; it stays via json\nbytes v1.0.0 is via json now\n`, utf8's line now `via json`, and bytes' `via json` (it was `via json,utf8`, `get_direct_of_a_via`).
    - `remove_writes_nothing_on_refusal`: `rig remove utf8` (a `via` line); `rig remove nope`; an empty cache with chess direct; and utf8 v2.0.0 direct, settling json against chess v1.0.0, then `rig remove utf8` → `rig: error: utf8 can't go: chess wants utf8 v2.0.0 but json wants utf8 v1.2.0; run rig get file://ARCH/utf8@TAG to choose one` (chess, first in name order, is walked first: Decision 2). Each exits 1, the lock byte-identical, no `rig.lock.partial-*`.
  - **`COMMAND_CASES`:** `rig remove` and `rig remove a b` exit 2 with the usage.
- [ ] **Step 2: Run them to see them fail.** Expected: `remove` isn't a command, so the usage and exit 2.
- [ ] **Step 3: Implement** Decision 10. `command_remove` doesn't call `net_permit`.
- [ ] **Step 4: Write the spec and `CONTRIBUTING.md`, then run the tests** with both hosts' full commands. Expected: all pass.
- [ ] **Step 5: Commit.** `git commit -m "Add rig remove, dropping lines nothing needs any more"`, then push.

### Task 5: `rig vendor`, and the docs

**Spec sections:**
- 10.1: the usage gains `rig vendor` after `rig remove`; a paragraph and an example (`vendored json v0.1.0`); the exit statuses.
- 10.9: a **Vendoring** paragraph (Decision 11): the marker, replacing, refusals, and offline.
- 2.14: the vendored copy found first, for the program and for libraries.
- 9.3: the messages.

**Files:**
- Modify: `src/package.h`, `src/package.cpp`, `src/main.cpp`, `src/cache.h` and `src/cache.cpp` (`tree_hash_directory`'s `skip`, and its call in `cache_install`, `cache.cpp:275`, which passes `{}`), `tests/runner.cpp`, `CONTRIBUTING.md`, `docs/rig-spec.md`, `site/features.md:16`, `README.md:94`.
- Test: `tests/unit/test_package.cpp`; `tests/unit/test_cache.cpp` (its `tree_hash_directory` calls pass `{}`, and one test of `skip`). `fetch_dependency`'s `--verify` call (`package.cpp:366`) passes `{}` too.

**Interfaces:**
- Consumes: #253's `cache_tree_path`, `tree_hash_directory`, `os_make_directories`, `os_rename_directory` and `os_remove_tree`.
- Produces:
```cpp
// package.h
int command_vendor(Arena *a, Array<String> words, void (*print_usage)());
int command_vendor_in(Arena *a, Array<String> words, void (*print_usage)(), String directory, String *said,
                      String *error);
// The marker rig vendor writes in modules/NAME (Decision 11), and its reading: false for a file that isn't one.
String vendor_marker(Arena *a, const Lock_Dependency *line);
bool vendor_marker_read(Arena *a, String text, Lock_Dependency *line);
// cache.h: tree_hash_directory gains `String skip` (a top-level file name left out; empty: none), for the marker.
// Its refusals say "'PATH' in the cache is a link" (cache.cpp's cache_collect_files): hashing a copy in modules/,
// they must not say "in the cache" there (a `where` word, or the caller's rewording).
```

- [ ] **Step 1: Write the failing tests.**
  - **Unit:** `vendor_marker_round_trip`, and one that isn't a marker.
  - **Lock cases:**
    - `vendor_copies_every_line`: after `get json`, `rig vendor` prints `vendored bytes v1.0.0\nvendored json v0.1.0\nvendored utf8 v1.2.0\n`.
      - `app/modules/{bytes,json,utf8}` hold the trees byte for byte, plus `.rig-vendor`.
      - `rig.lock` is byte-identical.
      - With `RIG_CACHE` set to a new empty directory, `rig build` runs and prints `4 characters, by utf8 1.2.0`. That proves json's `#import "utf8"` found `modules/utf8`.
      - A program importing `utf8` still gives Decision 7's message.
    - `vendor_again`:
      1. `rig vendor` a second time prints `… is vendored already` for each line;
      2. after `get utf8@v2.0.0`, it prints `vendored utf8 v2.0.0 (was v1.2.0)`, and the other two are `already`;
      3. no `.partial-*` or `.old-*` is left.
    - `vendor_refusals`, each exit 1 with nothing written in `modules/`:
      - the user's own `modules/json`, without a marker;
      - an edited vendored copy;
      - a tree missing from the cache: `run rig fetch, then rig vendor`;
      - a tree edited in the cache: the `--verify` message;
      - no lock.
    - `vendor_cannot_write` (Review Focus 5), with the old copy intact.
    - `remove_leaves_a_vendored_copy`: `rig remove json` after `rig vendor` prints Decision 10's note for each line that went, `modules/bytes`, `modules/json` and `modules/utf8`, and all three are still there.
  - **`COMMAND_CASES`:** `rig vendor x` exits 2.
- [ ] **Step 2: Run them to see them fail.** Expected: the usage and exit 2.
- [ ] **Step 3: Implement** Decision 11. The usage gains `rig vendor` after `rig remove NAME`.
- [ ] **Step 4: The docs.**
  - `site/features.md:16`: the Libraries bullet gains dependencies of dependencies (marked `via`, one version each, a clash stopping `rig get`, a direct get settling it), who may import them, `rig remove` and `rig vendor`.
  - `README.md:94` (the one line) becomes: `- **Libraries:** `rig get https://github.com/OWNER/REPO@TAG` locks a library and its own dependencies in `rig.lock` by their files' checksums, `rig fetch` fills the cache over HTTPS, `rig vendor` copies them into the project, and builds stay offline.`
  - `CONTRIBUTING.md`:
    - the usage;
    - "Using rig" bullets for `rig remove` and `rig vendor`;
    - the test libraries' list (`bytes`, `utf8`, `json`, `chess`, `sneaky`, `json-badsum`);
    - the lock cases;
    - project debugger scripts.
  - Finish the `## Changed` list.
- [ ] **Step 5: Run the tests.** Run both hosts' full commands, then both release builds with both test programs, then `cd site && npm ci && npm run docs:build`. Expected: everything passes.
- [ ] **Step 6: Commit.** `git commit -m "Add rig vendor, copying locked libraries into modules/"`, then push. The independent review of the whole branch follows; the PR stays a draft for the maintainer to mark ready.

## Not in this plan

- Pruning the cache, and `rig vendor` removing copies of lines the lock no longer has. `rig remove` names them (Decision 10).
- Version ranges or choosing between versions automatically (a non-goal). A clash is the user's to settle with a direct `rig get`.
- The `rig-json` repository (#256). Its lock will be the first real one with `via` lines.
- Self-hosted GitLab, and private repositories.

## Limitations found

1. **`rig get` reads every direct library's own lock** (Decision 1). In a fresh clone with an empty cache, it fetches what `rig fetch` would before it can write. `rig remove` reads them from the cache alone, and says `run rig fetch first`.
2. **A relative `file://` URL in a library's lock** means "beside this library" only for a library fetched from a `file://` directory (Q 2). An `https://` library's lock must use `https://` or absolute `file://` URLs.
3. **Two modules of one name** (Decision 9) are allowed between the program's side and a library. Diagnostics qualify them alike (`Basic.X` and `Basic.X`), and `--dynamic MODULE.NAME` can't tell them apart. Only a project that shadows one of rig's modules meets this.
4. **The import check grants by name.** A library whose lock was hand-edited to drop a `via` it needs is refused at its `#import` until the next `rig get` or `rig remove` rebuilds the lines.

## Questions for the maintainer

1. **How are the `via` lines kept current?** The issue says `rig remove` "removes a direct dependency, plus any via lines that no longer serve anything". The design adds "removes json from every via; lines left with an empty via are deleted".
   - **(a) Rebuild them from the direct lines and every library's own lock, on each `rig get` and `rig remove`** (Decision 1).
     - It's always right, in the one case (b) gets wrong too: a direct `utf8` that json also needs stays, `via json`, when the user removes `utf8`.
     - It repairs hand-merged locks.
     - It costs reading each direct library's tree: from the cache, or fetched by `rig get`. `rig remove` needs them cached, or says `run rig fetch first`.
   - **(b) Patch the lines as the design words it.** Add a name to `via` on `rig get`, and on `rig remove` take it out and delete the emptied lines.
     - It needs no tree.
     - But a direct line records nobody else's need, so removing it can delete a line a library imports, and the build then says "there's no module".
     - An update that drops a dependency also needs (a)'s reading of the old library's lock to know what to drop.
   - **Recommendation: (a).**
2. **What does a relative `file://` URL in a library's own `rig.lock` mean when the program gets that library?** (Tests need one: an absolute path would change each test library's checksum on every machine.)
   - **(a) Relative to the library's own `file://` directory** (Decision 3). `file://../utf8` in `file://mirror/json`'s lock is `file://mirror/utf8`: a mirror keeps libraries side by side, as checkouts would be. It's refused for an `https://` library.
   - **(b) Refused in a library's lock altogether.** It's simple, but the tests then need machine-specific archives, with checksums computed at run time and placeholders in every expectation.
   - **(c) Relative to the program's project.** It needs no rule, but it means nothing to the library's author.
   - **Recommendation: (a).**
3. **What does `rig vendor` do when `PROJECT/modules/NAME` exists?**
   - **(a) A marker file, `.rig-vendor`, holding the line** (Decision 11). A copy rig vendor made and nobody edited is replaced, so re-vendoring after an update just works. A copy someone edited, or a directory rig didn't make, is refused, naming it. It costs one hidden file per vendored library.
   - **(b) Always replace it,** as `go mod vendor` replaces `vendor/`. It's simple, but `modules/` also holds the project's own modules, and an edit or a same-named module of the user's is deleted silently.
   - **(c) Always refuse.** It's safe, but every update means deleting the copies by hand first.
   - **Recommendation: (a).**
4. **Does `rig vendor` fetch what the cache lacks?**
   - **(a) No:** `'json' (v0.1.0) isn't in the cache; run rig fetch, then rig vendor` (Decision 11). The design keeps the network to `rig get` and `rig fetch` ("the network module ... only `rig get` and `rig fetch` call"), and #254's gate enforces it.
   - **(b) Yes,** as `rig fetch` would. It's one command fewer, but the network gate and the design's sentence change.
   - **Recommendation: (a).**

## Settled by the maintainer

Answered on 2026-12-03, all as recommended:

1. **`via` lines:** (a) rebuilt from the direct lines and every library's own lock on each `rig get` and `rig remove` (Decision 1).
2. **Relative `file://` URLs in a library's lock:** (a) relative to the library's own `file://` directory, refused for an `https://` library (Decision 3).
3. **`rig vendor` over an existing `modules/NAME`:** (a) the `.rig-vendor` marker file; rig replaces its own unedited copies and refuses anything else (Decision 11).
4. **`rig vendor` and the network:** (a) it doesn't fetch; it says to run `rig fetch` first (Decision 11).
