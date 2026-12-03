# rig-json, fetched with rig get: the Rig repository's side, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Rig's live network tests fetch `rig-json` v0.1.0, and through its lock `rig-utf8` v0.1.0, from github.com, in place of Rig's own `v0.2.0`. One test runs `rig get https://github.com/WoozChucky/rig-json@v0.1.0` in an empty project and checks:
- what it prints;
- the lock against both committed checksums, with the `via json` line;
- that a program builds against both trees from the cache, offline, and runs;
- that the program can't `#import "utf8"`.

`site/features.md` shows how to use a fetched library, and the README's **Libraries** line names both libraries.

**Architecture:**
- **No compiler or command changes.** `rig get`, `rig fetch`, `via` and the loader already do everything (Facts 4 and 6). This plan changes only tests and docs.
- **The tests:** the runner's network cases (`lock_tests`' `network_cases`, behind `RIG_NETWORK_TESTS=required`) are retargeted at rig-json, and a new case adds the get, build and run.
  - The programs and the committed lock live in `tests/projects/fetched_from_github/`, outside `tests/` and `errors/`, so the ungated project runner never builds them (Fact 5).
- **The docs:**
  - an example in `site/features.md`'s **Libraries** bullet: the `rig get`, the two lock lines, and a program;
  - one clause on README's existing line 94.

**Tech Stack:** C-style C++23 (`tests/runner.cpp`), Rig (the test programs), Markdown (VitePress site).

**Spec:** GitHub issue #256 (`gh issue view 256 </dev/null`). Its Decisions are binding, as amended by its comment https://github.com/WoozChucky/rig/issues/256#issuecomment-7388100791 (rig-utf8; the live tests). Also read:
- `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`: section 5, Scope, non-goals and anti-goals. One anti-goal binds this plan: "a `rig build` or `rig check` that opens a network connection";
- `docs/superpowers/plans/2026-12-02-https-fetch.md` (#254): Decisions 12 and 14, and "Settled by the maintainer" 2 to 4;
- `docs/superpowers/plans/2026-12-03-deps-remove-vendor.md` (#255): `via`, and who may import a library.

## Global Constraints

- **Base:** `main` at `f016943e` (#255 merged as PR #279). Every line number below was checked there.
  - Branch `issue/256-rig-json`, worktree `C:\dev\rig-wt\256` (WSL: `~/rig-wt/256`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-03-rig-json-fetch.md`.
- **The checksums are pinned** (Fact 2) in two places, which the tests hold to each other:
  - `RIG_JSON_V010 = "sha256-1d95a47f9e93c28a4432369cc827bc1c0414e8a82ab7422bfb074b7b625f527f"` and `RIG_UTF8_V010 = "sha256-e9e4045f326565eee86eda63bbf2ed477da865aa414ae6fb09f1a1bf0983758f"` in `tests/runner.cpp`;
  - the two lines of `tests/projects/fetched_from_github/rig.lock`.

  **A tag never moves.** If either `v0.1.0` were retagged, `rig fetch` would refuse it with both checksums, and the fix is a new tag, not a new checksum.
- **Repository rules:**
  - **`docs/rig-spec.md`: unchanged.** No language, command or message changes. Its rig-json lines (`:387`, `:6153`, `:5513-5552`) are illustrations, with checksums that are made up on purpose.
  - **README.md:** line 94 (**Libraries**) gets one clause. No new line.
  - **`site/features.md`:** the **Libraries** bullet (`:16`) gets the example.
  - **`CONTRIBUTING.md:106`:** describes the network cases, so it changes with them.
  - VS Code grammar and Appendix A: unchanged.
  - Every new or changed runner function gets a comment in the file's style: what it does, its edge cases, and why.
- **Network:**
  - Every case that reaches the internet stays in `network_cases`, behind `RIG_NETWORK_TESTS=required` (#254 Decision 12). Without that variable, each prints `SKIP network NAME: RIG_NETWORK_TESTS isn't required` and is counted.
  - Each case runs with its own `RIG_CACHE` (`lock_case_start`). The runner's cache and the user's are never touched.
  - The workflows already set the variable where it belongs (Fact 7), so they don't change.
- **Release notes:** a list in the PR body, under `## Changed`, kept current by every task. It starts with:
  - `rig-json` v0.1.0, a JSON library in a repository of its own (https://github.com/WoozChucky/rig-json, MIT): `rig get https://github.com/WoozChucky/rig-json@v0.1.0`, then `#import "json";`. It parses, queries, edits and writes JSON, keeping each object's member order.
  - `rig-utf8` v0.1.0 (https://github.com/WoozChucky/rig-utf8, MIT), which reads, checks and writes UTF-8. rig-json uses it, so `rig get` of rig-json adds it as `utf8 … via json`.
  - The features page shows how to use a fetched library, with rig-json as the example.
  - Rig's live network tests fetch rig-json v0.1.0 (and its utf8) in place of Rig's own v0.2.0. One of them builds and runs a program against it.
- **Both hosts for every commit.** Run Windows before the push and Linux right after.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\256`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\256\build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/256`; never `/mnt/c`). If it's missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/256 issue/256-rig-json`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/256 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required bin/run-tests
    EOF
    ```
  - **Before the final review:**
    - `build.bat release` and `./build.sh release`, each followed by both test programs;
    - once without `RIG_NETWORK_TESTS`, to see the `SKIP`s: 3 on Windows, 4 on Linux;
    - `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #256` and the `## Changed` list.
  - Label `library` (the issue's, and the release-notes category "Library"). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then a blank line and an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - No assistant, tool or session is mentioned anywhere: no `Co-Authored-By`, no trailers, no session links, in commits or in the PR.
  - A reviewer checks each task before the next starts. An independent review of the whole branch runs before the PR is marked ready.
    - Every code and test finding gets fixed, minor ones included, and so does any wrong comment.
    - Doc polish never holds the PR: it becomes `documentation` issues.
  - **Order:** Tasks 1 and 2 are independent.

## Facts (verified 2026-12-03 at `f016943e`, with the real tags)

1. **The issue against #254.** The issue says "This is the one test that uses the network", but #254 added four live cases against Rig's own `v0.2.0`, to be retargeted by #256. The maintainer settled it (Settled 1).
2. **The libraries** (read-only clones `C:\dev\rig-json`, `C:\dev\rig-utf8`; `gh`):
   - **rig-json `v0.1.0`** is at `c7dc526` ("Read and write UTF-8 with rig-utf8 (#4)").
     - Its `rig.lock` is `# rig.lock`, `rig.lock 1`, `module json`, then `utf8  https://github.com/WoozChucky/rig-utf8  v0.1.0  sha256-e9e4045f…758f`.
     - Its `module.rig` imports `Basic` and `utf8`. The comment replaces the issue's "imports only Basic".
   - **rig-utf8 `v0.1.0`** is at `f76ebb8`. Its `rig.lock` says `module utf8` with no dependencies, and its `module.rig` imports only Basic.
   - **A live `rig get`**, run in an empty scratch project with a scratch cache, on Windows (`C:\dev\rig\bin\rig.exe`) and on Linux (a scratch build of `f016943e`), with the same result on both:
     - It printed `added json v0.1.0\nadded utf8 v0.1.0 via json\n`, nothing on stderr, and exited 0.
     - It wrote this lock:
       ```
       # rig.lock: written by rig get; commit it
       rig.lock 1
       json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-1d95a47f9e93c28a4432369cc827bc1c0414e8a82ab7422bfb074b7b625f527f
       utf8  https://github.com/WoozChucky/rig-utf8  v0.1.0  sha256-e9e4045f326565eee86eda63bbf2ed477da865aa414ae6fb09f1a1bf0983758f  via json
       ```
     - The cache then held exactly those two trees.
3. **rig-json's API at `c7dc526`** (`src/`) is the same as before the move to utf8: `git diff 8ff94f8 c7dc526` touches only `parse.rig`'s and `write.rig`'s internals.
   - **Types:**
     - `Json_Value :: union #tagged { none: void; boolean: bool; number: float64; text: string; array: [..]Json_Value; object: Json_Object; }` (`value.rig:7`). The variant is `none`, not the issue's `null`, since `null` is Rig's keyword. "Names may be adjusted" allows it.
     - `Json_Member` (`:17`), `Json_Object` (`:25`), `Json_Error { message: string; line: int; column: int; }` (`:34`).
   - **Procedures:**
     - `json_parse :: (text: string) -> Json_Value, Json_Error` (`parse.rig:8`);
     - `json_write :: (value: Json_Value, pretty: bool = false) -> string` (`write.rig:17`);
     - `json_get` (`value.rig:96`) and `json_at` (`:109`), each giving `*Json_Value`, null when it's missing;
     - `json_count` (`:121`), `json_text` (`:48`), `json_set` (`:69`), `json_append` (`:83`), `json_free` (`:137`).
   - **Ownership:** the caller frees an error's message with `free(error.message.data)`, and `json_write`'s text with `free(text.data)`.
4. **The probe programs, built against the real tags from the cache the live get filled:**
   - **`main.rig`** (Task 1, below) prints `main.out` (below) on both hosts, byte for byte (md5 `e9406d62d37c08d4a25d2619955cf247`; the runner strips Windows' CRs from every program's output, `normalise_newlines` `runner.cpp:676`, called by `run_within` `:866-867`).
   - **`imports_utf8.rig`** (`#import "utf8";\n\nmain :: () {}\n`): `rig build imports_utf8.rig -o imports_utf8` exits 1, with nothing on stdout, and on both hosts this on stderr:
     ```
     imports_utf8.rig:1:9: error: 'utf8' is json's dependency, not this program's; rig get https://github.com/WoozChucky/rig-utf8@v0.1.0 to use it directly
         #import "utf8";
                 ^
     ```
   - **With utf8's tree removed from the cache,** building `main.rig` exits 1 with `CACHE/RIG_JSON_V010/module.rig:17:9: error: 'utf8' (v0.1.0) isn't in the cache; run rig fetch`, then `    #import "utf8";` and the caret line. CACHE is the cache's absolute path with the host's separators: on Windows `C:\…\cache\sha256-1d95…\module.rig`. So the build after get really reads utf8's tree from that cache.
   - **A live `rig fetch`** of the get's lock, in a fresh directory with an empty cache, prints `fetched json v0.1.0\nfetched utf8 v0.1.0\n` and exits 0. A second `rig fetch` prints nothing. `main.rig` then builds and prints the same `main.out`.
   - **Task 2's site example** printed `name: rig` and `{"name":"rig","tags":["compiler","json"]}`.
5. **The runner** (`tests/runner.cpp`):
   - **The header** describes the network cases at `:408-420`.
   - **The section** starts at `:8449`:
     - `network_required` `:8455`;
     - `RIG_V020` `:8463`;
     - `write_github_lock` `:8467`;
     - `network_fetch_github_test` `:8481`;
     - `network_missing_tag_test` `:8509`;
     - `network_get_needs_a_module_test` `:8528`;
     - `network_untrusted_ca_test` `:8551` (Linux only).
   - **The list:** `network_cases` at `:8644-8650`, run after `cases` in `lock_tests` (`:8575`).
   - **Helpers:**
     - `lock_case_start` (`:5878`) empties `.build/tests/lock/NAME` and sets its own `RIG_CACHE` (`c.cache`, absolute, with the host's separators);
     - `expect_no_lock_above` `:5897`;
     - `expect_cache` `:5917`, which takes the tree names sorted and separated by spaces;
     - `build_and_run_main(a, rig, dir, out)` `:5941`;
     - `expect_lock` `:6443`;
     - `GET_HEADER` `:6494`;
     - `run_rig_in` and `run_rig_online` (`:4822`, `:4828`; `NETWORK_TIMEOUT` = 120 s, `:661`);
     - `expect_result` `:4835`.
   - **Projects:** `project_tests` (`:4927`) looks only at a project's `fetch.out`, `tests/` and `errors/`. `tests/projects/fetched_from_github/` holds only `rig.lock` today, with Rig's `v0.2.0` line.
   - **Offline coverage:** `get_refusals`' `no-module` entry (`:6752-6755`) covers `rig get`'s "no module.rig" refusal with no network.
6. **Messages, probed live:**
   - **Missing tag** (a lock line `json https://github.com/WoozChucky/rig-json v9.9.9 …`, `rig fetch`, exit 1): `rig: error: 'json' (v9.9.9): https://github.com/WoozChucky/rig-json has no tag 'v9.9.9', or isn't a public repository (HTTP 404 from https://codeload.github.com/WoozChucky/rig-json/tar.gz/refs/tags/v9.9.9)`.
   - **Untrusted CA** (Linux, with `SSL_CERT_FILE=tests/net/untrusted-ca.pem`, `rig fetch` of the two-line lock): exit 1, no cache directory made, and two lines on stderr, one per line of the lock:
     ```
     rig: error: 'json' (v0.1.0): cannot fetch https://github.com/WoozChucky/rig-json/archive/refs/tags/v0.1.0.tar.gz: a TLS failure: github.com's certificate isn't signed by an authority this system trusts
     rig: error: 'utf8' (v0.1.0): cannot fetch https://github.com/WoozChucky/rig-utf8/archive/refs/tags/v0.1.0.tar.gz: a TLS failure: github.com's certificate isn't signed by an authority this system trusts
     ```
7. **The workflows:**
   - `ci.yml`'s two Linux end-to-end steps set `RIG_NETWORK_TESTS: required` (`:53-56`, `:82-85`). The `debian:stable-slim` step doesn't (`:58-71`).
   - `release.yml` sets it in Linux's end-to-end step (`:156-159`) and Windows' (`:236-240`).
   - So the cases run on Linux CI, debug and release, and in both release jobs, with no workflow change. Windows is otherwise run locally (CONTRIBUTING.md:150).
8. **The docs:**
   - `README.md:94` is **Libraries**: "… `rig vendor` copies them into the project, and builds stay offline."
   - `site/features.md:16` is the **Libraries** bullet, one paragraph, with no code block on the page yet. VitePress highlights ` ```rig ` (`site/.vitepress/config.mts:11-12`, `:58`).
   - `CONTRIBUTING.md:106` names the network cases, Rig's `v0.2.0` among them.

## Decisions this plan makes

1. **The network cases** (Settled 1):
   - `network_get_rig_json` is new: the issue's test;
   - `network_fetch_github` becomes `network_fetch_rig_json`;
   - `network_missing_tag` and `network_untrusted_ca` (Linux) are pointed at rig-json;
   - `network_get_needs_a_module` goes.

   Afterwards nothing in the tests names `https://github.com/WoozChucky/rig` or its `v0.2.0` (the local test archives' `greetings v0.2.0` and the unit tests' `json v0.2.0` stay), and `RIG_V020` goes.
2. **Where things live:** `tests/projects/fetched_from_github/` keeps its name. It holds:
   - **`rig.lock`:** a comment saying what fetches it and that `RIG_JSON_V010` and `RIG_UTF8_V010` in `tests/runner.cpp` are the same checksums, then `rig.lock 1` and Fact 2's two lines, `via json` included;
   - **`main.rig`** and **`main.out`:** below;
   - **`imports_utf8.rig`:** Fact 4's program, with a comment line above its `#import` saying that it's refused. The comment moves the error to line 2, so the expectation is built from the file as committed: `imports_utf8.rig:L:9: error: …`, with L the `#import`'s line.
3. **`network_get_rig_json`**, in `.build/tests/lock/network-get-rig-json/app`, with `main.rig` and `imports_utf8.rig` copied in and no lock above it:
   1. `rig get https://github.com/WoozChucky/rig-json@v0.1.0` (online) exits 0, prints `added json v0.1.0\nadded utf8 v0.1.0 via json\n` and writes nothing to stderr;
   2. `expect_lock` gives exactly Fact 2's lock, built from `GET_HEADER`, `RIG_JSON_V010` and `RIG_UTF8_V010`;
   3. the cache holds exactly `RIG_JSON_V010 RIG_UTF8_V010`;
   4. `build_and_run_main` prints `main.out`;
   5. `rig build imports_utf8.rig -o imports_utf8` exits 1 with Fact 4's refusal and nothing on stdout;
   6. utf8's tree is removed from the case's cache (`os_remove_tree`), and `rig build main.rig -o main` exits 1, with nothing on stdout, and Fact 4's three lines on stderr (`… isn't in the cache; run rig fetch`, the `#import` line and the caret), at `path_absolute(a, c.cache, string_printf(a, "%s/module.rig", RIG_JSON_V010), HOST_IS_WINDOWS)` (the constants are `const char *`, so `RIG_JSON_V010 "/module.rig"` wouldn't compile). That shows the build in step 4 read both trees from the cache the get filled.

   Steps 4 to 6 run offline, with `run_rig_in`. A build opening no connection is #254's gate (`net_permit`, `RIG_ASSERT`) and `build_and_check_stay_offline`.
4. **`network_fetch_rig_json`**, the committed-lock path, a fresh clone running `rig fetch` then `rig build`:
   1. with the copied `rig.lock` and `main.rig` (`copy_fetched_file`) and an empty cache, `rig fetch` prints `fetched json v0.1.0\nfetched utf8 v0.1.0\n` and exits 0;
   2. the cache holds exactly the two trees;
   3. `build_and_run_main` prints `main.out`;
   4. a second `rig fetch` prints nothing and exits 0.
5. **`network_missing_tag`:** lock `rig.lock 1\njson https://github.com/WoozChucky/rig-json v9.9.9 RIG_JSON_V010\n` → exit 1, Fact 6's message, and an empty cache.
6. **`network_untrusted_ca` (Linux):** the copied two-line lock → exit 1, Fact 6's two lines, and an empty cache.
7. **The docs:**
   - **features.md:** the Libraries bullet ends with one sentence, then, indented inside the list item:
     - a ` ```text ` block of the two lock lines, their checksums cut to `sha256-1d95…` and `sha256-e9e4…`;
     - a ` ```rig ` program (Task 2).
   - **README line 94:** append ` The first are [rig-json](https://github.com/WoozChucky/rig-json), for JSON, and [rig-utf8](https://github.com/WoozChucky/rig-utf8), which it uses.`

## Review Focus

1. **A rig.lock above the checkout** (a clone inside a Rig project, or `~/rig.lock`). `rig get` would write to it. `network_get_rig_json` checks `expect_no_lock_above` first.
2. **The checksums in two places drifting.**
   - `network_get_rig_json` holds the runner's constants to what `rig get` computes.
   - `network_fetch_rig_json` holds the committed lock to the trees, since `rig fetch` refuses a mismatch and names both checksums.
   - A drift in either place fails one of them.
3. **Who may import utf8.** The program must not reach utf8 even though its tree is in the cache and its line is in the program's own lock. Step 5's refusal pins it.
4. **A build that finds utf8 somewhere other than the cache** (a vendored copy, or rig's own modules) would still pass step 4. Step 6 pins that it's the cache's tree.
5. **A machine with no network, or a sandbox.** Without `RIG_NETWORK_TESTS=required`, the run passes, with 3 or 4 `SKIP network …` lines (Task 1 Step 4). The runner's `.build/tests/cache` gains neither tree.

---

### Task 1: The network cases fetch rig-json v0.1.0, and one builds a program against it

**Files:**
- Modify:
  - `tests/runner.cpp` (header `:408-420`, the network section `:8449-8570`, `network_cases` `:8644-8650`);
  - `tests/projects/fetched_from_github/rig.lock`;
  - `CONTRIBUTING.md:106`.
- Create: `tests/projects/fetched_from_github/main.rig`, `main.out` and `imports_utf8.rig`.

**Interfaces:**
- Consumes: `lock_case_start`, `expect_no_lock_above`, `expect_cache`, `expect_lock`, `expect_result`, `build_and_run_main`, `run_rig_in`, `run_rig_online`, `GET_HEADER`, `network_required` (Fact 5).
- Produces:
  - `static const char *RIG_JSON_V010` and `RIG_UTF8_V010`, replacing `RIG_V020`;
  - `static String copy_fetched_file(Arena *a, String dir, const char *name)`. It copies `tests/projects/fetched_from_github/NAME` into `dir`, giving `{}` or why not, and replaces `write_github_lock`;
  - `network_get_rig_json_test`, and `network_fetch_rig_json_test` (renamed from `network_fetch_github_test`).

- [ ] **Step 1: Write the files and the cases.**
  - `tests/projects/fetched_from_github/main.rig` (Fact 4, verified on both hosts):
    ```rig
    // A program built against rig-json v0.1.0, fetched by rig get from
    // github.com (network_get_rig_json, network_fetch_rig_json in
    // tests/runner.cpp): it parses a text, looks into it, changes it and
    // writes it back, then shows where a bad text's error is.
    #import "Basic";
    #import "json";

    main :: () {
        text := "{\"name\": \"rig-json\", \"version\": [0, 1, 0], \"word\": \"a\\u00e7\\u00e3o \\ud83d\\ude00\", \"sum\": 0.30000000000000004, \"none\": null}";
        value, error := json_parse(text);
        if error.message.count > 0 {
            print("{}:{}: {}\n", error.line, error.column, error.message);
            free(error.message.data);
            return;
        }
        defer json_free(*value);

        name := json_get(value, "name");
        if name.* == { case .text; print("name: {}\n", it); case; print("name isn't a text\n"); }
        minor := json_at(json_get(value, "version").*, 1);
        if minor.* == { case .number; print("minor: {}\n", it); case; print("minor isn't a number\n"); }
        word := json_get(value, "word");
        if word.* == { case .text; print("word: {} ({} bytes)\n", it, it.count); case; }
        print("missing: {}\n", json_get(value, "missing") == null);
        print("members: {}\n", json_count(value));

        compact := json_write(value);
        print("{}\n", compact);
        free(compact.data);

        json_set(*value, "stars", .{number = 6});
        json_append(json_get(value, "version"), .{boolean = true});
        pretty := json_write(value, true);
        print("{}\n", pretty);
        free(pretty.data);

        bad, bad_error := json_parse("{\n  \"list\": [1, 2,]\n}");
        print("{}:{}: {}\n", bad_error.line, bad_error.column, bad_error.message);
        free(bad_error.message.data);
        json_free(*bad);
    }
    ```
  - `tests/projects/fetched_from_github/main.out` (LF):
    ```
    name: rig-json
    minor: 1.0
    word: ação 😀 (11 bytes)
    missing: true
    members: 5
    {"name":"rig-json","version":[0,1,0],"word":"ação 😀","sum":0.30000000000000004,"none":null}
    {
      "name": "rig-json",
      "version": [
        0,
        1,
        0,
        true
      ],
      "word": "ação 😀",
      "sum": 0.30000000000000004,
      "none": null,
      "stars": 6
    }
    2:17: expected a value, found ']'
    ```
  - `imports_utf8.rig` and `rig.lock`, as in Decision 2.
  - **The cases:** Decisions 3 to 6.
    - Delete `network_get_needs_a_module_test`, `RIG_V020` and `write_github_lock`.
    - `network_cases` becomes `network_get_rig_json`, `network_fetch_rig_json`, `network_missing_tag`, then `network_untrusted_ca` under `#ifndef _WIN32`.
  - **Comments:**
    - rewrite the header's paragraph (`:408-420`) for the four cases, saying they reach only rig-json and rig-utf8 at v0.1.0;
    - each case's comment says what it checks;
    - the constants' comment says the tags never move, and that `fetched_from_github/rig.lock` has the same checksums.
- [ ] **Step 2: See it fail for the right reason.** Temporarily set `RIG_UTF8_V010` to `NO_TREE`'s value, build, and run `bin\run-tests.exe` with `RIG_NETWORK_TESTS=required`.
  - Expected: `network_get_rig_json` fails on the lock (only utf8's checksum differs), and `network_fetch_rig_json` fails on the cache's contents.
  - Put the real value back.
- [ ] **Step 3: Run both hosts' full commands** (Global Constraints). Expected:
  - every case passes, with 3 network cases on Windows and 4 on Linux;
  - `.build/tests/cache` holds neither checksum;
  - `git grep -nE "WoozChucky/rig[ @]|WoozChucky/rig/(archive|tar\.gz)|own repository[^.]*v0\.2\.0|rig_source|RIG_V020|network_fetch_github|network_get_needs_a_module" -- tests CONTRIBUTING.md .github` prints nothing. (A bare `v0.2.0` would match the local archives' `greetings v0.2.0` cases and the unit tests' `json v0.2.0`, which stay; at `f016943e` this pattern matches only what this task removes.)
- [ ] **Step 4: Run without the variable,** on both hosts: `Remove-Item Env:RIG_NETWORK_TESTS; .\bin\run-tests.exe`, and `bin/run-tests` in WSL. Expected: no failure, with `SKIP network …` lines for 3 cases on Windows and 4 on Linux.
- [ ] **Step 5: CONTRIBUTING.md:106.** Replace the network cases' sentence:
  - **The cases:**
    - `rig get https://github.com/WoozChucky/rig-json@v0.1.0` in an empty project, which adds rig-utf8 `via json`. Its lock must have the checksums committed in `tests/projects/fetched_from_github/rig.lock`. Then `main.rig` there is built from the cache and run, and `imports_utf8.rig` is refused;
    - `rig fetch` of that lock, and the same build;
    - a tag rig-json hasn't;
    - on Linux, the fetch with `SSL_CERT_FILE` naming `tests/net/untrusted-ca.pem`.
  - **Tags:** a new tag means new checksums in both places, and `v0.1.0` is never moved.

  Keep the rest of the paragraph.
- [ ] **Step 6: Commit and push.** `git commit -m "Fetch rig-json v0.1.0 in the network tests, and build against it"`, then the Linux run. Update the PR body's `## Changed`.

### Task 2: How to use a fetched library, on the features page and in the README

**Files:**
- Modify: `site/features.md:16`, `README.md:94`.

**Interfaces:**
- Consumes: Fact 3's API names. Nothing from Task 1.
- Produces: docs only.

- [ ] **Step 1: Check the example first.**
  - In a scratch project with a scratch `RIG_CACHE`, run `rig get https://github.com/WoozChucky/rig-json@v0.1.0`.
  - Build the program below as `main.rig` and run it. Expected output:
    ```
    name: rig
    {"name":"rig","tags":["compiler","json"]}
    ```
- [ ] **Step 2: features.md.** At the end of the **Libraries** bullet (`:16`), add the sentence and the two blocks, indented two spaces so they stay in the list item:

  > For example, `rig get https://github.com/WoozChucky/rig-json@v0.1.0` adds [rig-json](https://github.com/WoozChucky/rig-json), a JSON library, as `json`, and the library it uses, [rig-utf8](https://github.com/WoozChucky/rig-utf8), as `utf8`, marked `via json`, since only json may import it. Commit the lock, and another clone runs `rig fetch` once and builds offline:

  ```text
  json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-1d95…
  utf8  https://github.com/WoozChucky/rig-utf8  v0.1.0  sha256-e9e4…  via json
  ```

  ```rig
  #import "Basic";
  #import "json";

  main :: () {
      value, error := json_parse("{\"name\": \"rig\", \"tags\": [\"compiler\"]}");
      if error.message.count > 0 {
          print("{}:{}: {}\n", error.line, error.column, error.message);
          free(error.message.data);
          return;
      }
      defer json_free(*value);
      name := json_get(value, "name");
      if name.* == { case .text; print("name: {}\n", it); case; }
      json_append(json_get(value, "tags"), json_text("json"));
      text := json_write(value);
      defer free(text.data);
      print("{}\n", text);
  }
  ```
- [ ] **Step 3: README.md:94.** Append Decision 7's clause to the **Libraries** line. It stays one line.
- [ ] **Step 4: Build the site.** Run `cd site && npm ci && npm run docs:build`. Expected:
  - the build passes;
  - in `site/.vitepress/dist/features.html`, both blocks are inside the Libraries `<li>`, and the program is highlighted as Rig.
- [ ] **Step 5: Commit and push.** `git commit -m "Show how to use a fetched library: rig-json on the features page"`. Update `## Changed`.

## Not in this plan

- **The two libraries' repositories,** their tags and their READMEs. They belong to their maintainer.
- **A Windows CI job:** CI is Linux-only by policy. Windows runs these cases locally and in `release.yml`'s Windows job.
- **Spec changes:** none are needed (Global Constraints).

## Settled by the maintainer

Recorded in https://github.com/WoozChucky/rig/issues/256#issuecomment-7388100791 (2026-12-03).

1. **All live cases point at rig-json.**
   - The new get/build/run test also checks:
     - `added utf8 v0.1.0 via json`;
     - both committed checksums and the `via` line;
     - that the program's own `#import "utf8";` is refused with `'utf8' is json's dependency, not this program's; rig get https://github.com/WoozChucky/rig-utf8@v0.1.0 to use it directly`.
   - #254's fetch, missing-tag and untrusted-certificate (Linux) cases are pointed at rig-json.
   - The no-`module.rig` case is dropped, as it's covered offline.
   - No live test names Rig's own repository.
2. **A second library, rig-utf8** (`https://github.com/WoozChucky/rig-utf8`, public, MIT, `v0.1.0`):
   - rig-json's UTF-8 work moves into it;
   - rig-json imports Basic and utf8, and its `rig.lock` names `utf8` at `v0.1.0`;
   - this replaces the issue's "imports only Basic".
3. **Docs:** `site/features.md`'s example shows the `via` line too. README's Libraries line may name rig-json and utf8 in its one clause.

## Questions for the maintainer

None.
