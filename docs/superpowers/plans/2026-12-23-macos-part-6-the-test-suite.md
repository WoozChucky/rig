# macOS, the test suite: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Threads and Dynamic work on Apple Silicon macOS, and `tests/macos-pending` holds only bindings cases, with Windows and Linux unchanged.

**Architecture:** The two modules follow the pattern Basic and Network use: the `else` of `#if OS == .WINDOWS` is POSIX and shared, with a nested `#if OS == .MACOS` where a number, a type or a call differs. The runner and the unit tests get one way each to build a C dylib with `ld64.lld`. Each remaining test then gets its macOS branch, its `expected.macos.*` file or, when it tests only ELF, a Linux guard.

**Tech Stack:** Rig modules (`modules/Threads`, `modules/Dynamic`), the end-to-end runner (`tests/runner.cpp`), the unit tests (`tests/unit/`), `tests/macos-pending`.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, part 6 ("The test suite"). Threads and Dynamic arrived on `main` after it was written; they get what its part 5 gave the other modules.

## Global Constraints

- The repository is public: no machine names, user names, LAN addresses or local paths in files, commits or PR text. No references to plans, parts, milestones or designs in code, comments or commit messages.
- Commit messages: a plain sentence saying what changed. No trailers.
- Line endings LF in every committed blob.
- Windows and Linux behaviour does not change: their suites stay green (Windows locally, Linux in CI).
- From the spec: "The pending list holds only debugging, bindings and raylib cases, which come next." Debugging and raylib cases are skipped on macOS today (no gdb, no `libraylib`), so what stays listed is `unit clang_api_missing`, `unit read_function_symbols`, `tests/bindings/*` and `tests/libraries/bindings_*`.
- A test comes off `tests/macos-pending` in the commit that makes it pass; the run fails otherwise.
- A test is never weakened to pass on macOS: where macOS's output differs, the difference is written down exactly, and is a fact of the system.
- `cast(int) Operating_System.MACOS` is 3. The lowest macOS supported is 14.
- Windows runs need `RIG_LLVM_DIR` set to the Windows LLVM (`deps/llvm-windows`).

## Review Focus

1. A thread whose body needs more than 512 KB of stack, macOS's default for a thread that isn't the main one: it runs, as on Windows (1 MB) and Linux (8 MB). Task 1 adds `test_thread_has_room_for_large_locals`.
2. `condition_wait_for` with the longest time, `S64_MAX` milliseconds: it waits until signaled, never timing out at once. Task 1 adds `test_condition_wait_for_the_longest_time_waits`.
3. `library_load` of a file that is there but is no library: false, and `library_error` says why (macOS's text has several lines). Task 2 adds `test_load_of_a_file_that_is_no_library`.
4. A case whose `builds` lines are all for other systems: a failure that says so, never a pass that built nothing. Task 3 checks it.
5. A C function given a struct of three or four floats, on arm64, in a debugger: the instructions that store its registers belong to the prologue. Task 4 makes the line test count them.

---

### Task 1: Threads on macOS

**Files:**
- Modify: `modules/Threads/threads.rig` (the POSIX branches, from lines 104 and 381), `modules/Threads/module.rig`, `modules/Threads/README.md`
- Modify: `tests/threads/threads.rig`, `tests/macos-pending` (`tests/threads/threads`, `tests/network/threads`)
- Modify: the Threads section of `docs/rig-spec.md`

**Interfaces:**
- Produces: no change to the module's public names. Inside it, `C_TLS_Key` (`u64` on macOS, `u32` on Linux), used by `tls_key_create`, `tls_set`, `tls_get` and `tls_free`.

- [ ] **Step 1: Add two tests to `tests/threads/threads.rig`**

`test_thread_has_room_for_large_locals`: a thread's body fills a local `[716800]u8` (700 KB), sums its first and last bytes into shared memory, and the test expects the sum after the join.
`test_condition_wait_for_the_longest_time_waits`: as `test_condition_wait_for_a_time_past_32_bits_waits`, with `0x7fff_ffff_ffff_ffff` milliseconds.

- [ ] **Step 2: See them pass on Windows and the file fail on the Mac**

Run on both: `bin/run-tests --only tests/threads/threads --only tests/network/threads`
Expected: Windows passes. macOS says `PENDING` twice, for `pthread_condattr_setclock`, which macOS hasn't.

- [ ] **Step 3: The timed wait**

On macOS, `condition_init` calls `c_pthread_cond_init(*c.value, null)`, and nothing declares `pthread_condattr_setclock`. `condition_wait_for` calls
`c_pthread_cond_timedwait_relative_np :: (cond: *void, mutex: *void, reltime: *System_Time) -> s32 #foreign libc "pthread_cond_timedwait_relative_np";`
with `milliseconds` (0 when negative) as seconds and nanoseconds, no clock read. It gives 0, or `ETIMEDOUT`, 60. Its time is the steady clock's; `LONG_MAX / 1000` seconds is accepted.

- [ ] **Step 4: The key and the sizes**

`pthread_key_t` is an unsigned long on macOS: `C_TLS_Key` replaces `u32` in the four declarations, the local and the casts. `Mutex` and `Condition` stay `[8]u64`: macOS's are 64 and 48 bytes. Its `pthread_t` is a pointer, which the `u64` holds.

- [ ] **Step 5: The stack**

On macOS `thread_spawn` passes an attribute with an 8 MB stack, Linux's default: `pthread_attr_init`, `pthread_attr_setstacksize(*attr, 8388608)`, create, `pthread_attr_destroy`. `pthread_attr_t` is 64 bytes (`[8]u64`).

- [ ] **Step 6: Run on the Mac; take the two lines off the list**

Run: `bin/run-tests --only tests/threads/threads --only tests/network/threads`, five times.
Expected: PASS each time.

- [ ] **Step 7: Words**

Comments and README lines that say Linux or glibc for what both do say "Linux and macOS"; the stack size, the relative wait and the key's type are named for macOS. The specification's Threads section names macOS.

- [ ] **Step 8: Commit**: `Threads works on macOS`

### Task 2: Dynamic on macOS

**Files:**
- Modify: `modules/Dynamic/dynamic.rig`, `module.rig`, `README.md` (words only, unless a test shows otherwise); the Dynamic section of `docs/rig-spec.md`
- Modify: `tests/dynamic/dynamic.rig` (lines 14–19, 39, 73), `tests/libraries/dynamic_plugin/main.rig` (`FILE`), `tests/macos-pending` (2 lines)

- [ ] **Step 1: Add `test_load_of_a_file_that_is_no_library` to `tests/dynamic/dynamic.rig`**

It writes a file of the text `not a library` with Basic, expects `library_load` of its path to give false and `library_error()` to have a count above 0, then deletes the file. Expected on Windows: PASS.

- [ ] **Step 2: Name macOS's libraries in the tests**

`PRESENT_LIBRARY` and the two other uses of `libm.so.6` become one constant, `libm.dylib` on macOS (dyld has it in its cache; there is no such file). `FILE` is `libplugin.dylib` on macOS.

- [ ] **Step 3: Run on the Mac; take the two lines off the list**

Run: `bin/run-tests --only tests/dynamic/dynamic --only tests/libraries/dynamic_plugin`
Expected: PASS. `RTLD_LAZY` is 1 on macOS too, and `dlopen` is libSystem's.

- [ ] **Step 4: Words**, as in Task 1: dyld finds a system library by name though no file has it; its error text lists the paths it tried.

- [ ] **Step 5: Commit**: `Dynamic works on macOS`

### Task 3: The runner builds dylibs, and knows `macos:`

**Files:**
- Modify: `tests/runner.cpp`: `c_library` (1743), `build_test_c` (1791), `c_stack_cookie_test` (3738), the tests that name a `.so` of their own (search `.so"`), the dylib branch of the case libraries (10430), `case_bindings_test` (10485), the reader of `builds` (10922)
- Modify: `tests/libraries/copy_over_program/builds`; create its `expected.macos.err`
- Modify: `CONTRIBUTING.md` (lines 115 and 117), `tests/macos-pending`

**Interfaces:**
- Produces:
  - `static String link_dylib(Arena *a, String rig, String object, String install_name, String library)`: `{}`, or why the link failed. The body is the `ld64.lld` command at 10438–10451; both callers use it.
  - `static bool line_is_for_host(Array<String> words, s64 *first)`: true for no prefix or this host's; `*first` is the index past a `windows:`, `linux:` or `macos:` prefix.
  - `DYNAMIC_EXTENSION`: `".dll"`, `".so"` or `".dylib"`.

- [ ] **Step 1: See the C-library tests fail on the Mac**

Run: `bin/run-tests --only "interpreted tests/run/c_by_value" --only "interpret mode finds the C library's functions first"`
Expected: PENDING, `couldn't run bin/ld.lld`.

- [ ] **Step 2: `link_dylib`, used by `c_library` on macOS** with the install name `@rpath/` and the library's last name; the tests' library names end in `DYNAMIC_EXTENSION`.

- [ ] **Step 3: Run the ten tests**

`interpreted tests/run/c_by_value`, `interpreted tests/run/c_callbacks`, and the eight `tests/macos-pending` lists by a sentence (`a #run whose library's stack cookie check fails...`, `interpret mode ...`, `rig check prints ...`).
Expected: PASS, or a difference that is macOS's own. Two may be: the stack cookie test (libSystem's `__stack_chk_fail` aborts; assert SIGABRT's status, `kept` on stdout, and the stderr macOS gives) and the C stack overflow test (the signal may be SIGBUS). Write such a difference in the test as macOS's case, with a comment.

- [ ] **Step 4: `line_is_for_host` in both readers**

A `linux:` line no longer counts as macOS's. When a case has `builds` lines and none is for this host, the case fails with `none of its builds lines is for this system`. Check it: with every line of a case prefixed for the other two systems, the case fails with that text; then put the file back.

- [ ] **Step 5: `copy_over_program`**

`builds`:
```
windows: -o out/0/shared.dll --dynamic shared :
linux: -o out/0/shared.dll --dynamic shared :
macos: -o out/0/libshared.dylib --dynamic shared :
```
`expected.macos.err`: `rig: error: the library copy 'out/0/libshared.dylib' would replace the program`

- [ ] **Step 6: Run both suites' library cases on the Mac and on Windows; take the 11 lines off the list**

Run: `bin/run-tests tests/libraries` and the tests of Step 3. Expected: PASS.

- [ ] **Step 7: `CONTRIBUTING.md`** says a line of `builds` or `bindings` may start with `windows:`, `linux:` or `macos:`, and that `expected.macos.*` is read before Linux's.

- [ ] **Step 8: Commit**: `The end-to-end tests build C libraries on macOS`

### Task 4: The unit tests

**Files:**
- Modify: `tests/unit/test_interp.cpp` (4454–4529, 4727, 5031, 5361), `tests/unit/test_ir.cpp` (4860–4875), `tests/unit/test_library.cpp` (533, 681), `tests/unit/test_link.cpp` (2177, 2191), `tests/macos-pending` (12 lines)

- [ ] **Step 1: Count every register piece in `every_instruction_of_every_run_test_has_a_line`**

The test takes a `C_PASS_PIECES` parameter to have one piece or two at offset 8. On arm64 it has up to four (a struct of floats), so a third store looks misplaced. Each piece after the first adds `IR_CONST`, `IR_PTRADD`, `IR_STORE` to `ops`; when `part.block` changes what lowering emits, follow `receive_c_parameter` in `src/lower.cpp`. The loop's bound leaves room for them (64 in all).
Run: `bin/unit-tests every_instruction`. Expected: PASS on macOS and Windows. If an instruction past the prologue still has no line, that is a fault in `src/lower.cpp`: fix it there, not in the test.

- [ ] **Step 2: The tests' library helper**

On macOS `INTERP_TEST_LLVM_DEPS` is `deps/llvm-macos`, clang gets the SDK's `-isysroot` as the runner's does, and the link is `ld64.lld` with the flags of Task 3's `link_dylib` (install name `@rpath/libgreet.dylib`); the SDK is `macos_sdk`'s (`src/link.h`).
Run the four: `interp_library_calls_its_dynamic_file`, `interp_library_looks_in_its_own_file`, `interp_library_missing_function`, `interpret_mode_library_declared_elsewhere`. Expected: PASS.

- [ ] **Step 3: System libraries by name**

`interpret_mode_leaves_c_output_buffered` and `interpret_mode_loads_c_libraries` load `libm.dylib` on macOS; the first expects `ba`, as on Linux. `interp_system_library_failures` builds its macOS text as rig says it: the SDK's `usr/lib/librig_no_such_library.tbd` looked for, and the `run_file` that `system_library_find` gives for `m`.
Expected: PASS.

- [ ] **Step 4: The ELF tests**

`library_files_linux_not_elf` and `system_library_linux` test Linux's rules, which every host can run; only their `/proc/self/mem` halves need Linux, so those are under `#if !defined(_WIN32) && !defined(__APPLE__)`. `linux_programs_need_only_libc_and_libm` and `linux_names_only_the_dynamic_loader_exports_link` read a built ELF program, so they, and the helpers only they use, are compiled on Linux alone; macOS has `macos_programs_need_only_libsystem`.

- [ ] **Step 5: Whole unit suite on both; take the 12 lines off the list**

Run: `bin/unit-tests`. Expected on macOS: 0 failed, 2 pending (`clang_api_missing`, `read_function_symbols`). Windows: 0 failed.

- [ ] **Step 6: Commit**: `The unit tests cover macOS's libraries`

### Task 5: The programs that ask which system they are on

**Files:**
- Modify: `tests/run/os_constants.rig` and `.out`, `if_body.rig`, `context_callback.rig`, `locale_while_compiling.rig`; `tests/build/locale_build_program/{build,half}.rig`; `tests/build/stack_frames/frames.rig`; `docs/rig-spec.md` (the example at 2313)
- Modify: `tests/libraries/foreign_output_order/lib/talk.c`, `tests/libraries/stack_protector_thread_locals/lib/guarded.c`
- Create: `tests/build/workspace_libraries/expected.macos.err`, `tests/build/workspace_same_output/expected.macos.err`, `tests/libraries/run_constant/expected.macos.err` and `.check.err`, `tests/libraries/static_needs_system/expected.macos.interp.err`
- Modify: `tests/macos-pending` (the rest but the bindings lines)

- [ ] **Step 1: `OS` has three values**

`os_constants`: `KNOWN` includes `.MACOS`; the first two lines become `OS is Windows, Linux or macOS` and `WINDOWS is 1, LINUX is 2, MACOS is 3`; the cast's check takes 1, 2 or 3. `if_body` and the specification's example: `system_number` gets `else #if OS == .MACOS { return 3; }` before its `else`, and the name in the shared branch is `"unix"`. The specification's sentence after it says "the same on each".

- [ ] **Step 2: macOS's C library**

- `context_callback`: macOS's `qsort_r` is `(base, count, size, data, compare)`, and `compare` gets the data first, as Windows' `qsort_s` gives it.
- The two locale tests: `LC_ALL` 0, `LC_CTYPE` 2, `LC_NUMERIC` 4; `MB_CUR_MAX` is `___mb_cur_max :: () -> s32`. `de_DE.UTF-8` and `C.UTF-8` exist.
- `talk.c`: `stdout` is the variable `__stdoutp`.
- `guarded.c`: the canary is libSystem's `extern unsigned long long __stack_chk_guard`, no assembly on macOS.

- [ ] **Step 3: `stack_frames`**

A macOS branch, measured and 32 bytes of room each: `FORWARD_BOUND` 96 (64), `SINGLE_BOUND` 96 (64), `LITERALS_BOUND` 240 (208), `CHATTY_BOUND` 128 (96), `PARSE_VALUE_BOUND` 512 (480). The interpreter's bound is unchanged (256 measured).

- [ ] **Step 4: The five expected files**

`run_constant` and `static_needs_system`: Linux's text with `.dylib` for `.so`. `workspace_libraries`: `(looked for lib/libnowhere.a and lib/libnowhere.dylib)`. `workspace_same_output`: Linux's two clash lines, Windows' third (`'SAME'` and `same` are one file on macOS's usual volume), no PDB line, and `ld64.lld`'s undefined-symbol text for `_rig_test_nowhere`. Each file is checked line by line against Linux's before it is committed, not copied from the output unread.

- [ ] **Step 5: Run them on the Mac, compiled and interpreted, then on Windows**

Run: `bin/run-tests --only` for each name still on the list outside bindings.
Expected: PASS, and `tests/macos-pending` holds 2 `unit` lines and 32 `test` lines, all bindings.
If the 64-byte-aligned thread-local isn't aligned on macOS, find out whether the dylib or the program is at fault before changing the test.

- [ ] **Step 6: Commit**: `The tests that name a system know macOS`

### Task 6: The whole suite

- [ ] **Step 1: The list's own comment and `CONTRIBUTING.md` line 146** say what the list holds now: tests of `rig bindings`.
- [ ] **Step 2: Search for a test that passes on macOS by taking Linux's branch wrongly**

Run: `git grep -n "OS == .LINUX\|libm.so\|\.so\"" tests modules`
Expected: every line is Linux's alone, or has a macOS branch beside it.
- [ ] **Step 3: Both suites, whole, on the Mac and on Windows**

Run: `bin/unit-tests` and `bin/run-tests`.
Expected: macOS 0 failed, 34 pending in all; Windows 0 failed. The timing tests of Threads and Network five more times on the Mac: 0 failed.
- [ ] **Step 4: Commit, and open the pull request** into `milestone/macos`.
