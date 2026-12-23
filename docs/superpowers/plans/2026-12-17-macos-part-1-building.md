# macOS part 1: building Rig on macOS — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `./build.sh` builds `rig`, the unit tests and the test runner on an Apple Silicon Mac, and a `macos` CI job runs both suites there, with the cases that can't pass yet named in `tests/macos-pending`.

**Architecture:** `scripts/get_llvm.sh` and `build.sh` learn Darwin. The host gets a third value (`HOST_IS_MACOS`, `HOST_IS_LINUX`). The POSIX files (`os_linux.cpp`, `net_linux.cpp`, `lsp_os_linux.cpp`, `tests/runner.cpp`) compile and work on macOS, with the few Linux-only calls replaced where macOS lacks them. A pending list lets the macOS job be green and required from now on, while later parts make the listed cases pass. Programs are still built for Linux's target on macOS in this part (part 2 adds macOS's), so nearly every end-to-end case is pending.

**Tech Stack:** C++23 (clang 23.1.5, the pinned LLVM release), POSIX sh, GitHub Actions (`macos-15`).

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md` (part 1, and "Testing").

## Global Constraints

- LLVM 23.1.5 from `https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.5/LLVM-23.1.5-macOS-ARM64.tar.xz`, SHA-256 `aba592b4a15e8f90c634c5367b51ec8418b8bcd2829865db331a17dc9418dcff`, extracted into `deps/llvm-macos` (or `RIG_LLVM_DIR`). The archive's top directory is `LLVM-23.1.5-macOS-ARM64/`; it has `bin/clang-23`, `bin/clang -> clang-23`, `bin/clang++ -> clang`, `bin/lld`, `bin/ld64.lld -> lld`, `bin/llvm-config`, `bin/dsymutil`, `lib/libclang.dylib`, `lib/libLLVM*.a`, `include/llvm-c`, `include/clang-c`, `lib/clang/23/include`.
- Rig's binaries on macOS are built for macOS 14 or later (`-mmacosx-version-min=14.0`), against the SDK `xcrun --show-sdk-path` names. Without Apple's Command Line Tools, `build.sh` stops with `build.sh: Apple's Command Line Tools are needed: xcode-select --install`.
- Linux's and Windows' builds and test results don't change. Every task runs Linux's whole suite (CI, or a Linux machine) and, when it touches code Windows compiles, Windows' (`build.bat`, `bin\unit-tests`, `bin\run-tests`) before it is pushed.
- `tests/macos-pending` is read only on macOS. Its lines: `unit NAME` (a unit test) or `test NAME` (a runner case, as its PASS/FAIL line names it); `#` starts a comment line; blank lines are ignored.
- Repository text is about Rig: no machine names, addresses or people.

## Review Focus

1. A pending case that passes on macOS: reported as `FAIL NAME` with `is in tests/macos-pending but passes: take it off the list`, so the list can't go stale (Task 3).
2. A pending line naming no test (a renamed or deleted case): `FAIL tests/macos-pending:LINE names 'NAME', which isn't a test`, when the run wasn't narrowed by `--only` or a filter (Task 3).
3. A malformed line (`foo bar`, `unit` alone): the run stops before any test with `tests/macos-pending:LINE: expected 'unit NAME' or 'test NAME'`, exit 2 (Task 3).
4. `get_llvm.sh` on macOS with a corrupt or partial archive: the checksum check fails with the existing message, exit 1, nothing extracted (Task 1).
5. The renamed-host checks: a `HOST_IS_WINDOWS ? A : B` whose `B` means Linux specifically (`.so`, `gdb`, `"linux"`) behaves as Linux's on Linux and is either right on macOS or makes its case pending, never silently wrong (Task 2; the pending list in Task 4 records what is left).

---

### Task 1: LLVM on macOS

**Files:**
- Modify: `scripts/get_llvm.sh`
- Modify: `CONTRIBUTING.md` (the building section: macOS needs the Command Line Tools, then `scripts/get_llvm.sh`, as on Linux)

**Interfaces:**
- Produces: `deps/llvm-macos` (or `RIG_LLVM_DIR`) with `bin/llvm-config`, `bin/clang`, `bin/clang++`, `bin/clang-23`, `bin/lld`, `bin/ld64.lld`, `lib/libLLVM*.a`, `include/llvm-c/`, `include/llvm/Config/`, `include/clang-c/`, `lib/clang/23/include/`, `lib/libclang.dylib`.

- [ ] **Step 1: See it fail on macOS.** On the Mac, in a checkout: `scripts/get_llvm.sh`. Expected: it downloads the Linux archive into `deps/llvm-linux`, or stops on `sha256sum: command not found`; either way no usable `deps/llvm-macos`.

- [ ] **Step 2: Make `get_llvm.sh` choose by `uname -s`.** Darwin: the macOS archive and SHA-256 above, `DEST` default `deps/llvm-macos`, the checksum with `shasum -a 256 -c`, bsdtar's patterns without `--wildcards`, and `*/bin/ld64.lld` and `*/lib/libclang.dylib` in place of `*/lib/libclang.so*`. Linux: unchanged. Any other system: `get_llvm.sh: no LLVM for SYSTEM; Rig builds on Linux, macOS (Apple Silicon) and Windows (scripts\get_llvm.bat)`, exit 1. On Darwin with `uname -m` other than `arm64`: `get_llvm.sh: Rig on macOS needs an Apple Silicon Mac`, exit 1. Update the header comment.

- [ ] **Step 3: Run it on the Mac.**
Run: `scripts/get_llvm.sh && ls deps/llvm-macos/bin deps/llvm-macos/lib/libclang.dylib && deps/llvm-macos/bin/llvm-config --version`
Expected: `23.1.5`; the files of Interfaces present; `deps/llvm-macos/bin/ld64.lld` a link to `lld`.

- [ ] **Step 4: The corrupt archive.** `printf x > deps/LLVM-23.1.5-macOS-ARM64.tar.xz && scripts/get_llvm.sh`. Expected: `get_llvm.sh: deps/LLVM-23.1.5-macOS-ARM64.tar.xz doesn't match the pinned checksum; delete it and run again`, exit 1, `deps/llvm-macos` untouched. Delete the file afterwards.

- [ ] **Step 5: Linux unchanged.** On Linux: `rm -rf deps/llvm-linux && scripts/get_llvm.sh && ./build.sh && bin/rig version`. Expected: as before this change.

- [ ] **Step 6: Commit**
```bash
git add scripts/get_llvm.sh CONTRIBUTING.md
git commit -m "LLVM's macOS release for building Rig on Apple Silicon"
```

### Task 2: Rig builds and runs on macOS

**Files:**
- Modify: `build.sh`
- Modify: `src/base.h` (host constants), `src/llvm_backend.cpp:17` (`target_host`, unchanged behaviour, comment)
- Modify: `src/os_linux.cpp`, `src/os.h`, `src/net_linux.cpp`, `src/lsp_os_linux.cpp`, `src/lsp_os.h`, `src/library.cpp`, `tests/runner.cpp`, `tests/jobs.cpp` as the replacements below need
- Modify: `CONTRIBUTING.md` (building on macOS)

**Interfaces:**
- Produces: in `src/base.h`, beside `HOST_IS_WINDOWS`: `static const bool HOST_IS_LINUX` (true under `__linux__`) and `static const bool HOST_IS_MACOS` (true under `__APPLE__`). `bin/rig`, `bin/unit-tests`, `bin/run-tests` on macOS.

- [ ] **Step 1: See it fail.** On the Mac: `./build.sh`. Expected: it stops (no `deps/llvm-linux`, or once pointed at `deps/llvm-macos`, compile errors in the `_linux` files: `pipe2`, `renameat2`, `<sys/prctl.h>`, `getrandom`, `SOCK_CLOEXEC`, `MSG_NOSIGNAL`, `dlinfo`, `dladdr1`, `<elf.h>`; and the link flags `-lrt`, `-Wl,--build-id`).

- [ ] **Step 2: `build.sh` on Darwin** (`uname -s`):
  - `LLVM` defaults to `deps/llvm-macos`;
  - the Command Line Tools check above, then `export SDKROOT="$(xcrun --show-sdk-path)"` and `-mmacosx-version-min=14.0` in `FLAGS` and `MBEDTLS_FLAGS`;
  - `SYSTEM_LIBS` empty (libSystem has them), no `-Wl,--build-id`;
  - the LLVM libraries as now (x86's: the backend initialises X86 until part 2);
  - not yet: `bin/ld.lld`, libclang and `bin/clang`, `bin/rig_runtime.o` (parts 2 and 8): skipped on Darwin with a comment naming the part.
  - Linux's commands unchanged.

- [ ] **Step 3: The replacements**, each under `#ifdef __APPLE__` (or a POSIX form both systems share, when it is as good on Linux):

| Linux | macOS |
|---|---|
| `pipe2(fds, O_CLOEXEC)` | one helper, `bool os_pipe_cloexec(int fds[2])` in `src/os.h` (pipe, then `FD_CLOEXEC` on both), used by every site, runner included |
| `renameat2(..., RENAME_NOREPLACE)` | `renameatx_np(..., RENAME_EXCL)` |
| `readlink("/proc/self/exe")` | `_NSGetExecutablePath`, then `realpath` |
| `prctl(PR_SET_PDEATHSIG, SIGTERM)` (lsp_check's child) | none: the child isn't signalled when its parent dies; say so in the comment |
| `getrandom` | `getentropy`, at most 256 bytes a call |
| `socket(..., SOCK_CLOEXEC \| SOCK_NONBLOCK)` | `socket`, then `FD_CLOEXEC` and `O_NONBLOCK` with `fcntl` |
| `send(..., MSG_NOSIGNAL)` | `SO_NOSIGPIPE` on the socket once, and flags 0 |
| `dlinfo` + `dladdr1` (os_library_function: the symbol is in that file itself) | `dladdr` on the symbol, its `dli_fname` compared with the library's path as `dladdr` gives it for a symbol the handle resolves, both through `realpath` |
| `<elf.h>` (library.cpp, runner.cpp: an ELF file's SONAME) | the ELF reading compiled on Linux only; on macOS the functions that use it say `reading ELF libraries is Linux's` as their error (part 2 reads Mach-O) |
| `posix_spawn_file_actions_addchdir_np` | the same name (the SDK has it) |

- [ ] **Step 4: Build and run on the Mac.**
Run: `./build.sh && bin/rig version && bin/unit-tests --self-test`
Expected: the three binaries built, no warnings; `rig 0.6.x (...) LLVM 23.1.5`; the self-test's summary as on Linux.

- [ ] **Step 5: Linux and Windows unchanged.**
Run on Linux: `./build.sh && bin/unit-tests && xvfb-run -a bin/run-tests`; on Windows: `build.bat && bin\unit-tests && bin\run-tests`.
Expected: the same counts as `main`'s, 0 failed.

- [ ] **Step 6: Commit**
```bash
git add build.sh src tests/runner.cpp tests/jobs.cpp CONTRIBUTING.md
git commit -m "Build Rig on macOS: the host's third system and POSIX calls macOS has"
```

### Task 3: The pending list

**Files:**
- Create: `tests/pending.h` (the list's reading and the outcome rule, shared by both test programs)
- Create: `tests/unit/test_pending.cpp`
- Modify: `tests/unit/unit.cpp` (read the list on macOS; apply it to each test's result; the summary)
- Modify: `tests/runner.cpp` (`job_report`, the summary at `printf("%lld passed, %lld failed", ...)`)
- Modify: `CONTRIBUTING.md` (the tests section: what the list is, that it shrinks, that a passing listed case fails)

**Interfaces:**
- Produces, in `tests/pending.h`:
  - `struct Pending_Entry { String kind; String name; int line; bool seen; };` (`kind` is `unit` or `test`)
  - `bool pending_parse(Arena *a, String text, Array<Pending_Entry> *entries, String *error)` — false with `tests/macos-pending:LINE: expected 'unit NAME' or 'test NAME'` for a bad line.
  - `enum Pending_Outcome { PENDING_NOT_LISTED, PENDING_STILL_FAILING, PENDING_NOW_PASSES };`
  - `Pending_Outcome pending_outcome(Array<Pending_Entry> *entries, String kind, String name, bool failed)` — marks the entry seen.
  - `Array<String> pending_unseen(Arena *a, Array<Pending_Entry> entries, String kind)` — `tests/macos-pending:LINE names 'NAME', which isn't a test` for each unseen entry of that kind.

- [ ] **Step 1: Write the failing unit tests** in `tests/unit/test_pending.cpp`:
  - `pending_parse_reads_both_kinds`: `"# c\n\nunit lexer_numbers\ntest run/hello\n"` → 2 entries, kinds `unit`/`test`, names, lines 3 and 4.
  - `pending_parse_refuses_a_bad_line`: `"unit a\nfoo bar\n"` → false, error `tests/macos-pending:2: expected 'unit NAME' or 'test NAME'`; also `"unit\n"` at line 1.
  - `pending_outcome_listed_and_failing_is_pending`: listed `test run/hello`, failed → `PENDING_STILL_FAILING`, entry seen.
  - `pending_outcome_listed_and_passing_is_an_error`: → `PENDING_NOW_PASSES`.
  - `pending_outcome_not_listed`: → `PENDING_NOT_LISTED` whatever `failed` is.
  - `pending_unseen_names_the_stale_lines`: two `test` entries, one seen → one message, `tests/macos-pending:LINE names 'NAME', which isn't a test`; `unit` entries not reported for kind `test`.

- [ ] **Step 2: Run them to see them fail.**
Run: `./build.sh && bin/unit-tests pending`
Expected: build error, `tests/pending.h` not found (or the functions undefined).

- [ ] **Step 3: Write `tests/pending.h`** with the Interfaces' declarations; names compared exactly.

- [ ] **Step 4: Run them to see them pass.** `bin/unit-tests pending` → `6 passed, 0 failed`.

- [ ] **Step 5: Use it.** On macOS only (`HOST_IS_MACOS`), both programs read `tests/macos-pending` at start (a missing file is an empty list; a bad line stops the run with its error, exit 2):
  - **runner:** `job_report` asks `pending_outcome(entries, "test", job->name, failed)`: still failing → `PENDING NAME` (the reason's first line indented below, as a FAIL's), counted in a new `pending`; now passes → `FAIL NAME` with `is in tests/macos-pending but passes: take it off the list`. After all jobs, when there was no `--only`, each `pending_unseen(..., "test")` message is a FAIL. The summary adds `, N pending` on macOS.
  - **unit-tests:** the same with kind `unit` and the test's registered name, and no unseen check when a filter was given. Summary adds `, N pending` on macOS.
  - Linux and Windows: no reading, no change in any output.

- [ ] **Step 6: Check it on the Mac** with a temporary list: `printf 'test %s\n' "$(bin/run-tests --only run/hello 2>&1 | awk '/^(PASS|FAIL) /{print $2; exit}')" > tests/macos-pending && bin/run-tests --only run/hello` → `PENDING run/hello` while it fails (it does in this part); then `printf 'unit pending_parse_reads_both_kinds\n' > tests/macos-pending && bin/unit-tests pending` → `FAIL pending_parse_reads_both_kinds` with the "passes" message; then `printf 'test no/such\n' > tests/macos-pending && bin/run-tests --only run/hello` → no stale FAIL (narrowed), and without `--only` the stale FAIL appears. Restore the file (`git checkout tests/macos-pending` or delete it).

- [ ] **Step 7: Linux and Windows unchanged** (Task 2 step 5's commands, outputs identical to before).

- [ ] **Step 8: Commit**
```bash
git add tests/pending.h tests/unit/test_pending.cpp tests/unit/unit.cpp tests/runner.cpp CONTRIBUTING.md
git commit -m "tests/macos-pending: the cases macOS can't pass yet, which a later part removes"
```

### Task 4: The list, and the macOS CI job

**Files:**
- Create: `tests/macos-pending`
- Modify: `.github/workflows/ci.yml` (a `macos` job)

**Interfaces:**
- Consumes: Task 3's list format and outputs; Task 1's `deps/llvm-macos`; Task 2's build.

- [ ] **Step 1: Write the list from a real run** on the Mac: `bin/unit-tests` and `bin/run-tests`, then every `FAIL NAME` line becomes `unit NAME` or `test NAME`, sorted, under a header comment: what the file is, that only macOS reads it, that each part of the port removes the lines it makes pass (the spec's parts), and that a listed case that passes fails the run.

- [ ] **Step 2: Run twice more.** `bin/unit-tests && bin/run-tests`, twice. Expected both times: `0 failed`, the same `N pending`. A case that flips between runs is not listed: it is fixed (if this part's code) or made deterministic first; record any such case in the commit message.

- [ ] **Step 3: The job.** In `ci.yml`, beside `linux`, a `macos` job: `runs-on: macos-15`, `timeout-minutes: 30`; steps: checkout; cache `deps/llvm-macos` keyed `llvm-23.1.5-macos-${{ hashFiles('scripts/get_llvm.sh') }}`; `scripts/get_llvm.sh` on a miss; cache `.build/mbedtls` keyed `mbedtls-macos-${{ hashFiles('third_party/mbedtls/**', 'build.sh', 'scripts/get_llvm.sh') }}` with the stamp touched on a hit, as `prepare` does; `./build.sh`; `bin/rig version`; `bin/unit-tests --self-test && bin/unit-tests`; `bin/run-tests`. No `RIG_*_TESTS: required` yet (debugger, network and raylib come in later parts). A comment says why the pending list exists.

- [ ] **Step 4: Push and watch.** Push the branch, open the PR; the `macos` job is green with `0 failed` and the pending count; `linux` is green as before.

- [ ] **Step 5: Commit** (before step 4's push)
```bash
git add tests/macos-pending .github/workflows/ci.yml
git commit -m "CI on macOS: build, unit tests and the suite, with its pending list"
```

### After merge into `milestone/macos` (a maintainer, once)

- `macos` becomes a required status check of `main` when the milestone's branch is merged into `main`, not before.
- Roadmap: create milestone "8: macOS"; rename "8: Rig's own x86-64 backend" to "9: Rig's own x86-64 backend"; update issue #85's table and add "Milestone 8, in parts" pointing to the design.
