# macOS: The Operating System Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** rig's OS layer (`os_`, `net_`, `lsp_os_`) behaves on macOS as the specification says: file names compared as the volume compares them, paths as long as Linux allows, memory faults and crashes as on Linux, the system's CA certificates, and the unit tests of that layer passing on macOS.

**Architecture:** macOS shares `src/os_linux.cpp`, `src/net_linux.cpp` and `src/lsp_os_linux.cpp` with Linux, `__APPLE__` choosing where they differ; this plan adds the differences that are still missing. One new function, `os_folds_case`, answers whether a path's volume ignores case; `os_fold_case` and the tests use it. Paths past macOS's 1024-byte `PATH_MAX` are reached through directory descriptors (`openat` and the other `*at` calls). Tests that assumed "not Windows" means Linux get a macOS branch. Already in place from building Rig on macOS: the executable's path (`_NSGetExecutablePath`), mbedTLS, the pipes and processes. The spec's kqueue file watching isn't needed: `rig lsp` watches no files itself; the editor reports changes (`workspace/didChangeWatchedFiles`).

**Tech Stack:** C++23 (unity build), POSIX and Darwin calls (`pathconf`, `*at`, `mach_vm_region`), LLVM 23.1.5.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md` (part 4, "The operating system"; "Decided while designing", "File names").

## Global Constraints

- macOS on arm64 only; minimum macOS 14.
- The specification is the authority: every macOS behaviour is written into `docs/rig-spec.md` in the part that adds it.
- What Linux and macOS share (POSIX) is shared, not copied.
- No regression on Windows or Linux: the whole suite runs on Windows before pushing; Linux and macOS run in CI.
- File names: where the specification says a name is the same file on Windows whatever its case, on macOS rig asks the volume (`pathconf(_PC_CASE_SENSITIVE)`): folded on a case-insensitive volume, exact on a case-sensitive one. "The same file" is decided by identity (device and inode) where a file exists.
- CA certificates on macOS: `/etc/ssl/cert.pem`, with `SSL_CERT_FILE` as on Linux.
- Public repository: no machine names, user names, local paths or plan references ("part N", the design, milestones) in code, comments or commit messages.
- PRs target `milestone/macos`.
- Full suites on macOS run on the Mac (about 4 minutes) or in CI; Windows runs the whole suite locally.

## Review Focus

1. **A path on a case-sensitive volume on macOS:** `os_folds_case` says no, and `os_fold_case` returns the path unchanged. `/dev` (devfs) is case-sensitive on every Mac. Test: Task 1's `os_folds_case_asks_the_volume`.
2. **Non-ASCII names on a case-insensitive volume:** `Ä.rig` and `ä.rig` are one file, by identity and by `os_fold_case`. Test: Task 1's `os_fold_case_folds_as_the_system_does` (macOS branch).
3. **A path not yet on disk:** its volume is that of its nearest existing ancestor, so a program's output path is folded before it is written. Test: Task 1's `os_folds_case_asks_the_volume`.
4. **A path past 1024 bytes on macOS:** written, read, listed, renamed, kind asked, removed, each as on Linux. Test: Task 5's `os_reaches_paths_past_path_max`.
5. **Each crash signal sent with `kill` to the whole process:** the process dies of it, its output kept, never spinning. Test: Task 3's `interpret_mode_keeps_output_when_c_crashes`, run on the Mac.

---

### Task 1: File names compared as the volume compares them

**Files:**
- Modify: `src/os.h` (declare `os_folds_case`; `os_fold_case`'s comment), `src/os_linux.cpp` (`os_fold_case`, `os_folds_case`), `src/os_windows.cpp` (`os_folds_case`)
- Test: `tests/unit/test_os.cpp`, `tests/unit/test_load.cpp` (`load_same_file_by_identity`, `load_stdin_for_another_spelling`), `tests/unit/test_driver.cpp` (`written_clash_compares_files`), `tests/unit/test_package.cpp` (`command_vendor_rules`)
- Modify: `docs/rig-spec.md` (each statement that a name's case doesn't matter on Windows, or does on Linux)

**Interfaces:**
- Produces: `bool os_folds_case(String path);` true when the volume holding `path`, or its nearest existing ancestor (the current directory's for a relative path with none), compares names without case. Windows: always true. Linux: always false. macOS: `pathconf(P, _PC_CASE_SENSITIVE) == 0`, P the nearest existing of `path`, its parent, and so on.
- Produces: `os_fold_case(Arena *a, String path)` on macOS: `path` with each code point upper-cased by `towupper_l` in a `"UTF-8"` `LC_CTYPE` locale (made once, `newlocale(LC_CTYPE_MASK, "UTF-8", nullptr)`), when `os_folds_case(path)`; else `path`. Bytes that aren't UTF-8 are kept as they are.

- [ ] **Step 1: Write the failing tests**
  - New `os_folds_case_asks_the_volume`: Windows: `os_folds_case(".build")` true. Linux: false. macOS: `os_folds_case(str("/dev"))` false; `os_folds_case(dir)` equals `pathconf(dir, _PC_CASE_SENSITIVE) == 0` for a fresh `.build/tests/os/...` directory; and `os_folds_case(dir/"not/there/yet.rig")` equals `os_folds_case(dir)`.
  - `os_fold_case_folds_as_the_system_does`: a macOS branch. On a folding volume, `Ä.RIG` and `ä.rig` under the test's directory fold to one string, and a file written as `ä.rig` has the same `os_file_id` as `Ä.RIG`. `/dev/Ab` folds to itself.
  - `load_same_file_by_identity`, `load_stdin_for_another_spelling`, `written_clash_compares_files`, `command_vendor_rules`: replace each `#ifdef _WIN32` that means "a name's case doesn't matter" with `if (os_folds_case(dir))`, keeping the Windows-only parts (`\` as a separator) under `_WIN32`.
- [ ] **Step 2: Run them to see them fail.** On the Mac: `bin/unit-tests os_folds_case` (build error: `os_folds_case` undeclared).
- [ ] **Step 3: Implement** `os_folds_case` (all three hosts) and macOS's `os_fold_case`. Production code that compares names for "the same file" already goes through `os_file_id` or `os_fold_case`; if a test still fails, fix the caller, not the test.
- [ ] **Step 4: Run them to see them pass.** On the Mac: `bin/unit-tests os_fold`, then the four other tests by name. Windows: build, `bin\unit-tests.exe` (0 failed).
- [ ] **Step 5: The specification.** Where `docs/rig-spec.md` says a name's case doesn't matter on Windows, or matters on Linux, say macOS's rule: as its volume compares names, case-insensitive by default. Windows: `.\bin\run-tests.exe --only docs` passes.
- [ ] **Step 6: Commit** — `git commit -m "On macOS file names are compared as their volume compares them"`

### Task 2: Memory faults and reserved addresses on macOS

**Files:**
- Test: `tests/unit/test_os.cpp` (`os_reserve_inaccessible_gives_untouchable_addresses`, `touching_reserved_addresses_faults`, `crash_hook_installed_twice_flushes_and_dies_of_the_fault`), `tests/unit/test_interp.cpp` (`interp_procedure_values`)

**Interfaces:**
- Produces (tests only): `static bool test_range_is_free(const void *address)` in the unit tests: Linux `mincore(address, 1, &v) == -1 && errno == ENOMEM`; macOS no region at `address` (`mach_vm_region` from `address` returns a region starting above it, or fails). And `TEST_FAULT_SIGNAL`: `SIGSEGV` on Linux, `SIGBUS` on macOS (a protection fault on mapped pages).

- [ ] **Step 1: Change the tests:** each `mincore(...) == -1 && errno == ENOMEM` becomes `test_range_is_free(...)`, each `128 + SIGSEGV` and `WTERMSIG(status) == SIGSEGV` for a touched reservation becomes `TEST_FAULT_SIGNAL`. Comments say "SIGSEGV on Linux, SIGBUS on macOS".
- [ ] **Step 2: Run them.** On the Mac: `bin/unit-tests reserve`, `bin/unit-tests touching_reserved`, `bin/unit-tests crash_hook_installed_twice`, `bin/unit-tests interp_procedure_values`. Expected: pass. A failure that isn't the signal's number or the free-range check is a bug in `os_reserve_inaccessible`/`os_release_inaccessible`: fix it (superpowers:systematic-debugging).
- [ ] **Step 3: Windows and Linux unchanged:** Windows `bin\unit-tests.exe` 0 failed.
- [ ] **Step 4: Commit** — `git commit -m "The fault and reservation tests know macOS"`

### Task 3: A crash signal sent to the whole process ends it on macOS

**Files:**
- Modify: `src/os_linux.cpp` (the crash hook, `os_crash_signals` and its handler; `os_run_on_stack`)
- Test: `tests/unit/test_interp.cpp` (`interpret_mode_keeps_output_when_c_crashes`, unchanged)

**Interfaces:** none new.

- [ ] **Step 1: See it fail.** On the Mac: `bin/unit-tests interpret_mode_keeps_output_when_c_crashes`. Expected now: `CHECK(!r.timed_out)` fails; the child of `kill(getpid(), SIGILL)` spins at full CPU.
- [ ] **Step 2: Find the cause** (superpowers:systematic-debugging): which thread takes the `kill`ed signal on macOS, and what the hook does after re-raising it. Write the cause in the ledger.
- [ ] **Step 3: Fix the hook** so each of `SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT`, raised or killed, ends the process with that signal after the flush, on macOS as on Linux. Linux's behaviour must not change.
- [ ] **Step 4: Run it.** On the Mac: the test passes, in seconds. Windows: `bin\unit-tests.exe` 0 failed.
- [ ] **Step 5: Commit** — `git commit -m "On macOS a crash signal sent to the process ends it, its output kept"`

### Task 4: The C library's tests on macOS

**Files:**
- Test: `tests/unit/test_interp.cpp` (`interp_keeps_a_runs_c_locale_apart_from_the_compilers`, `interp_finds_c_functions_by_name`), `tests/unit/test_os.cpp` (`os_loads_a_library`)

**Interfaces:** none new.

- [ ] **Step 1: Give each a macOS branch:**
  - The locale test: macOS's `<locale.h>` values, `LC_ALL :: 0; LC_CTYPE :: 2; LC_NUMERIC :: 4;`, and `COMMA :: "de_DE.UTF-8"` (skipped without it, as on Linux).
  - `interp_finds_c_functions_by_name`: on macOS `__tls_get_addr` doesn't exist; `sqrt` and `copysign` are both `dlsym` on `dlopen("/usr/lib/libSystem.B.dylib", RTLD_NOLOAD)`. Keep Linux's checks under `#ifndef __APPLE__`.
  - `os_loads_a_library`: on macOS a missing file's reason is dlopen's own text: check that it names the path and says `no such file`; the library loaded by name is `libz.1.dylib` (in the shared cache), not `libm.so.6`.
- [ ] **Step 2: Run them.** On the Mac: each by name passes. A failure the macOS branch can't explain is a production bug: fix it.
- [ ] **Step 3: Commit** — `git commit -m "The C library's tests know macOS"`

### Task 5: Paths past macOS's PATH_MAX

**Files:**
- Modify: `src/os_linux.cpp`
- Test: `tests/unit/test_os.cpp` (new `os_reaches_paths_past_path_max`), `tests/unit/test_cache.cpp` (`cache_install_writes_the_longest_path_on_either_host`, unchanged)

**Interfaces:**
- Produces (static in `os_linux.cpp`, macOS only): `static int os_at(const char *path, const char **rest)`: `AT_FDCWD` and `path` itself when `strlen(path) < PATH_MAX`; else a directory descriptor (`O_RDONLY | O_DIRECTORY | O_CLOEXEC`) reached by opening `path`'s leading components in pieces shorter than `PATH_MAX`, each with `openat` from the last, and `*rest` the remainder, which is shorter than `PATH_MAX`. -1 with `errno` when a piece can't be opened. The caller closes it when it isn't `AT_FDCWD`.

- [ ] **Step 1: Write the failing test** `os_reaches_paths_past_path_max`: on every host, a path 3300 bytes long under `.build/tests/os/long` (segments of 99 bytes): `os_make_directories` of its directory, `os_write_file`, `os_file_kind` (a file), `os_read_file` (the bytes back), `os_list_directory` of its directory (its name), `os_rename_directory` of its last directory to a sibling, `os_read_file` there, then `os_remove_tree` of the top: all true, and the top gone.
- [ ] **Step 2: Run it to see it fail.** On the Mac: `bin/unit-tests os_reaches_paths_past_path_max` (a write fails: `File name too long`). Windows and Linux: it passes already.
- [ ] **Step 3: Implement** `os_at`, and use it in every `os_` function of `os_linux.cpp` that takes a path, on macOS: `openat`, `fstatat`, `mkdirat`, `renameatx_np`/`renameat`, `unlinkat`, `fdopendir(openat(...))`, `readlinkat`. Linux keeps its calls as they are.
- [ ] **Step 4: Run them.** On the Mac: `bin/unit-tests os_reaches_paths_past_path_max` and `bin/unit-tests cache_install_writes_the_longest_path_on_either_host` pass; the whole unit binary 0 failed. Windows: 0 failed.
- [ ] **Step 5: Commit** — `git commit -m "On macOS rig reaches paths longer than PATH_MAX"`

### Task 6: An output directory through a link to nothing on macOS

**Files:**
- Modify: `src/os_linux.cpp` (`os_make_directory`, `os_make_directories`, whichever the cause is in)
- Test: `tests/unit/test_os.cpp` (new `os_make_directories_through_a_link_to_nothing`); the end-to-end case `rig build -o through a link to nothing: cannot create, not a directory` (unchanged)

**Interfaces:** none new.

- [ ] **Step 1: Write the failing test** `os_make_directories_through_a_link_to_nothing` (not on Windows): `dang` a symbolic link to a path that doesn't exist; `os_make_directories("dang/prog")` is false, `os_last_error`'s reason is `ENOTDIR`'s, and the link's target still doesn't exist.
- [ ] **Step 2: Run it to see it fail** on the Mac (today the build succeeds: something is made through the link).
- [ ] **Step 3: Find the cause and fix it** (superpowers:systematic-debugging): what macOS's `mkdir` does with a dangling link compared with Linux's `EEXIST`.
- [ ] **Step 4: Run them.** On the Mac: the new test, and `bin/run-tests --only "link to nothing"` with its line taken off `tests/macos-pending`. Windows: 0 failed.
- [ ] **Step 5: Commit** — `git commit -m "On macOS rig makes no directory through a link to nothing"`

### Task 7: The CA certificates on macOS

**Files:**
- Modify: `src/net.cpp` (`ca_bundle_candidates`, `ca_bundle_failure`)
- Test: `tests/unit/test_net.cpp` (`ca_bundle_candidates_order`)
- Modify: `docs/rig-spec.md` (the TLS bullet)

**Interfaces:** unchanged signatures.

- [ ] **Step 1: Write the failing test:** on macOS `ca_bundle_candidates("")` is `/etc/ssl/cert.pem` alone, and the failure reads `... rig looked in /etc/ssl/cert.pem (set SSL_CERT_FILE)`. Linux's expectations under `#ifndef __APPLE__`.
- [ ] **Step 2: Run it to see it fail** on the Mac.
- [ ] **Step 3: Implement** the macOS list and message.
- [ ] **Step 4: Run it to see it pass** on the Mac; Windows 0 failed.
- [ ] **Step 5: The specification:** a macOS sentence in the TLS bullet: mbedTLS as on Linux, its authorities those of `SSL_CERT_FILE` when set, else `/etc/ssl/cert.pem`. `.\bin\run-tests.exe --only docs` passes.
- [ ] **Step 6: Commit** — `git commit -m "On macOS rig trusts the system's CA certificates"`

### Task 8: The pending list and the pull request

**Files:**
- Modify: `tests/macos-pending`

- [ ] **Step 1:** On the Mac, run both whole suites; take off `tests/macos-pending` every line the runner says now passes. A new failure is fixed or, if a later part's (the modules, the test suite, debugging, bindings, raylib), left listed with a ledger ruling.
- [ ] **Step 2:** Windows: whole suite, 0 failed.
- [ ] **Step 3: Commit** — `git commit -m "Take the tests the OS layer now passes on macOS off the pending list"`
- [ ] **Step 4:** Push `macos/part-4-the-operating-system` and open a draft PR to `milestone/macos` (plain title, no attribution). Read the macOS CI job; it must be green.
