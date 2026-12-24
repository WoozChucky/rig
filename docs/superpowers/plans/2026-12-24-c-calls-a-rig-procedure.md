# C that calls a Rig procedure at compile time fails the run (issue #212) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When C calls a Rig procedure at compile time, the run fails with the runtime error a refused argument already gives, at the call of C that is running. Rig's process no longer crashes.

**Architecture:** A Rig procedure's compile-time value is an address that C can't call. It becomes an address that C can: one of 65,536 jumps in the compiler's own code, all leading to one C++ function, `rig_c_called_rig`. That function runs as the callback would have, and leaves C with `longjmp`, back to where `interp_call_c` started the call. No signal handler and no exception handler is added.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), a few lines of assembly in `src/thunk.cpp`, unit tests (`tests/unit/test_interp.cpp`), `bin/run-tests`.

**Spec:** `docs/rig-spec.md` 10.8 (**Procedure values**, **Failures**) and 7.8 (**C.**).

**Out of scope:** making such a call work (#261).

## Global Constraints

- The text of the runtime error doesn't change: `a Rig procedure can't be passed to C at compile time, for now`.
- C that calls null or another bad address crashes the compiler as today, with the same status, its output flushed first.
- A call of C gets no measurable cost.
- `rig_thunk_entries` and its 16-byte spacing are the same on x86-64 and arm64.

## Facts (main at 32636bc1)

1. **Where values come from.** `interp_new` reserves 1 MB with no access (`src/interp.cpp:1224`), and procedure k is `proc_base + 16k` (1314). `interp_call_c` (667) refuses a pointer argument in that range, and a struct by value holding one. An integer, or memory a pointer leads to, isn't looked at.
2. **The crash hooks** (`src/os_linux.cpp:1377`, `src/os_windows.cpp:1346`) flush C's streams and let the process die.
3. **The compiler works on a thread of its own** (`os_run_on_stack`), while the main thread waits with the crash signals blocked. A signal sent to the whole process, an alarm's among them, goes to the main thread on Linux, not to the one in the C call.
4. **`exit` holds a lock while it runs handlers**, in glibc (seen with 2.43) and in the Universal C Runtime. A thread that leaves `exit` with `longjmp` keeps it, and the main thread's own `exit` then waits for ever. The first prototype hung there on both systems.
5. **Windows' `longjmp` unwinds** the frames it leaves when its buffer names a frame. Out of a window procedure, or out of a handler `exit` runs, that ends the process (`0xC000041D`, `0xC0000409`). With `Frame` set to 0 it only puts the registers back, and both work.
6. **A stream's lock belongs to the thread that took it.** C left in the middle of a stream's function (a `SIGSEGV` handler that is a Rig procedure, then `fwrite` from a bad address) leaves the stream locked by the compiler's working thread, which can still use it. Any other thread that flushes it, with `fflush(nullptr)` or in `exit`, waits for ever, after the working thread has ended too. Seen with glibc 2.43 and the Universal C Runtime.

## The designs

| | A fault handler that jumps (the issue's) | Print and end the process | Jumps in the compiler's code, then `longjmp` (chosen) |
|---|---|---|---|
| Finds the call by | a `SIGSEGV`/`SIGBUS` handler, a vectored exception handler | the same | an ordinary call |
| Breaks when | the run or a library installs its own handler, or the signal is blocked | the same | never, on any thread |
| Code for each system | the handlers, the alternate stack, the fault address | the same, and a way to report from the handler | leaving C, ending the process |
| Other errors, other `#run`s, other workspaces, `rig lsp-check`'s answer | kept | lost | kept |
| C's state | left as it was | doesn't matter | left as it was |

**Return 0 to C** and fail the run when C returns was looked at too. It leaves C's state whole, but C goes on with an answer nobody gave: an event loop whose callback should stop it never ends.

**Filling the reserved range with code at run time** would need write-then-execute memory on macOS. In the compiler's own code it needs nothing.

## Decisions

1. **The range is `rig_thunk_entries`, in the compiler's code.** It costs 1,049,600 bytes in `rig.exe` (52.8 MB, 2%) and 93 KB in a zip of it. It is one range for every interpreter, so an address C kept from an interpreter already freed still arrives safely. `os_reserve_inaccessible`, `os_release_inaccessible` and their tests go.
2. **During a call of C, the run fails at that call.** It may be a later call than the one that gave C the procedure. Everything after is as for any failed run.
3. **The jump unwinds nothing**, on every system (Fact 5).
4. **The signal mask is put back** to what it was when the run started, since a signal's handler runs with that signal blocked. It is read once a run, not once a call, as reading it is a system call.
5. **After a jump, rig ends without `exit`** (`os_end_if_c_was_left`): `_exit` or `TerminateProcess` (Fact 4; the Universal C Runtime's `_Exit` takes the same lock). C's streams are flushed before that by the working thread, as its last act in `os_run_on_stack`, and not by the main thread, which could wait for ever (Fact 6; the prototype flushed them in `main`, and hung).
6. **Outside a call of C, the process ends** with status 1 and one line: `rig: error: C called a Rig procedure on another thread, from a signal, or as the compiler ended; a Rig procedure can't be passed to C at compile time, for now`. This is a thread C made, a signal while Rig code runs or on another thread, and a handler that runs as the process ends. No call is to blame, and the interpreter can't be left at any instruction. Diagnostics not printed yet are lost, since another thread may be changing them.
7. **The message has no procedure name.** The address tells which it was, but the refusal doesn't name one either (see **Settled**).
8. **Reading through the pointer now works**, giving code bytes, as in a built program. Writing through it still crashes, as there.

## Main against the fix

Each case as a program under `unit-tests --interpret` and as a `#run` under `rig check`. "Fails" is status 101 interpreted, and in a `#run` an error with its frames, the rest of the program still checked, status 1. "The line" is decision 6's, status 1. On main a crash is `0xC0000005` on Windows and SIGSEGV (139 in a shell) on Linux, with no message.

| Case | main | fix |
|---|---|---|
| `sigaction` with a handler, then `raise` (Linux) | crash | fails at `raise` |
| `qsort` given the address as a `u64` (both) | crash | fails at `qsort` |
| A library's options struct, called at once or in a later call (both) | crash | fails at the call running |
| A window procedure in a `WNDCLASSEXA` (Windows) | `0xC000041D` | fails at `CreateWindowExA` |
| A thread C made, the run waiting or running Rig code (both) | crash | the line |
| An alarm, in a C call or in Rig code (Linux) | crash, output lost | the line, output kept |
| A signal sent to the interpreter's thread in Rig code (Linux) | crash | the line |
| `atexit`, at rig's end (both) | crash, after the diagnostics | the line, after the diagnostics |
| `atexit`, then `exit(3)` in the run (both) | crash | fails at `exit` |
| The same, the handler registered by a DLL (Windows) | crash | the line: DLLs are told once the other threads are gone |
| A `SIGSEGV` handler, then C faults (Linux) | crash | fails at the call |
| The same, C faulting in `fwrite`, the stream locked (both; a vectored exception handler on Windows) | crash | fails at the call (the prototype hung as rig ended) |
| C calls null or `0x1234560` (both) | crash | the same crash |
| C reads through the pointer (both) | crash | reads a byte |
| C writes through it (both) | crash | the same crash |
| `rig test`, a build program's two workspaces (Linux) | crash | the error; the second workspace is built |
| `rig lsp-check` (Linux) | no answer | the index with the error; none for "the line" |

## Checked with the prototype

The prototype flushes C's streams on the main thread (decision 5), and `os_end_with` always flushes stdout. With both changed as this plan says, the `fwrite` case, the new tests and the crash hook's passed on Linux (release). On Windows only a C program that leaves `fwrite` the same way was tried.

- **Suites**, debug and release: Windows 2223 unit tests and 3848 of `run-tests`, Linux 2207 and 3827, none failed.
- **200 runs of each case, interpreted and in a `#run`**, release builds: every run ended as the table says, with no hang and no crash. Windows: 9 cases. Linux: 17, among them a thread sending the interpreter's thread a signal every 0.3 ms while C calls `malloc` and `free`. 20 runs of most of them in debug builds, the same.
- **300 `#run`s that each leave `qsort`** in one `rig check`: 300 errors, status 1 (Windows).
- **A loop of 200,000 calls in a `#run`**, best of 9, nanoseconds an iteration, loop included, main / fix. Windows: `abs` 93.4 / 95.0, `GetCurrentThreadId` 112.3 / 124.7. Linux: `abs` 49.9 / 47.6, `getppid` 107.9 / 105.9. With 10,000,000 calls of `abs`: 91.1 / 88.8 and 46.8 / 46.9; with 3,000,000 of the others: 123.1 / 124.6 and 108.2 / 107.6. The differences are noise.
- **Mutations.** Without the mask put back, or with `exit` used after a jump, a new test fails on Linux. Without `Frame = 0`, the window case and the `exit` case crash on Windows.
- **arm64.** The table assembled for macOS and Linux on arm64 has 65,536 entries 16 bytes apart, each branching to the one after the last. It was not run.

## Limits

- A thread C made that waits for input holds stdin's lock, so the last flush waits for it, as `exit`'s does in glibc.
- **A lock the C left holds stays held.** If a later `#run` calls the same library and it waits for that lock, rig hangs, without having printed the first error (seen with a library that calls back with its mutex locked). A built program that leaves a callback with `longjmp` hangs the same way.
- A signal that comes inside C's `malloc` could leave `malloc`'s lock held in the same way. It didn't happen in the runs above.
- Each window procedure left stays on the system's stack for the thread. After 31 in one process, `CreateWindowExA` gave null.
- Memory and files the C had taken aren't given back, and a C++ library's destructors don't run.
- When a signal interrupts a flush, "the line" can come after some output written twice, as with the crash hook.

## Review Focus

1. `interp_c_call` is null whenever this thread isn't in the thunk: after a return, after a jump, and on other threads. `called_in_rig_code` covers a signal on the interpreter's thread while Rig code runs.
2. No local of `interp_call_c` that changes after `_setjmp` is read after the jump (`apart` is set before it).
3. `os_end_with` runs in a signal's handler: only `fflush(stdout)`, `pthread_sigmask`, `write`, `_exit`, `pause` when another thread is already writing the line, and `ftrylockfile(stdout)` once C was left, as the working thread may hold stdout's lock for good (Fact 6). `fflush(nullptr)` would wait for ever while another thread reads stdin.
4. Both `main`s call `os_end_if_c_was_left` last, and after a jump nothing but the working thread flushes a stream without asking first, the crash hooks included: on another thread they flush only stdout, if it is free, and on Windows nothing.
5. The 65,536 in the assembly and `THUNK_ENTRIES` agree (the test calls the last entry).

## What a Mac must run

From knowledge of the system, not tested: the design needs no fault address, no `SIGBUS` or `SIGSEGV`, no writable code and no pointer authentication (`arm64`, not `arm64e`). `_setjmp` and `_longjmp` don't touch the signal mask there, as the code assumes.

- [ ] Both suites, debug and release.
- [ ] `interp_a_signals_handler_that_is_a_rig_procedure`: the struct is macOS's, and the mask must be put back.
- [ ] `interpret_mode_c_calls_a_rig_procedure_outside_a_call`: `exit` after a jump must not hang.
- [ ] `run_command_with_output's whole output when a signal stops its read`: its interpreted run expects the alarm on the main thread. If macOS gives it to the interpreter's thread, the output is the runtime error with status 101. Then expect that there.
- [ ] A handler with `SA_ONSTACK` on an alternate stack, left twice in one process: `_longjmp` may leave the system believing the thread is still on that stack.
- [ ] 200 runs of the `sigaction` and `raise` program.

---

### Task 1: Rig procedures' values are places in the compiler's code

**Files:**
- Modify: `src/thunk.h`, `src/thunk.cpp`, `src/interp.cpp`, `src/interp.h`, `src/os.h`, `src/os_linux.cpp`, `src/os_windows.cpp`, `src/main.cpp`
- Modify: `docs/rig-spec.md`
- Test: `tests/unit/test_interp.cpp`, `tests/unit/test_os.cpp`, `tests/unit/unit.cpp`, `tests/unit/test.h`, `tests/runner.cpp`
- Create: `tests/run/qsort_address.rig`, `.out`, `.interp.err`; `tests/errors/run_c_calls_rig.rig`, `.err`

**Interfaces:**
- Produces, in `src/thunk.h`: `THUNK_ENTRY_SIZE` (16), `THUNK_ENTRIES` (65536), `extern "C" const u8 rig_thunk_entries[]`, `extern "C" [[noreturn]] void rig_c_called_rig()`.
- Produces, in `src/os.h` (which includes `<setjmp.h>`): `void os_note_signals()`, `void os_leave_c_call(jmp_buf at)`, `void os_end_if_c_was_left(int status)`, `[[noreturn]] void os_end_with(const char *message)`.
- Removes: `os_reserve_inaccessible`, `os_release_inaccessible`, `Interp.proc_base`; in the tests `--touch-reserved`, `TEST_FAULT_SIGNAL`, `Mincore_Vector`, `test_range_is_free`.
- `interp_proc_address` and `interp_proc_at` keep their signatures and meaning.

- [ ] **Step 1: Write the tests.**
  - `tests/run/qsort_address`: prints `sorting`, gives `qsort` a comparison read out of a struct as a `u64`, prints the numbers. `.out`: `sorting`, `1 2 3`. `.interp.err`: `tests/run/qsort_address.rig:22:5: runtime error: a Rig procedure can't be passed to C at compile time, for now`.
  - `tests/errors/run_c_calls_rig`: `FIRST :: #run sorted();` does the same, `FIVE :: #run abs(-5);` works after it, and `wrong: bool = FIVE;` is an error. `.err`: `16:10: error: #run failed: runtime error: ...` with the frames `in sorted (...:12:5)` and `in #run (...:16:10)`, then `18:15: error: a value of type 's32' doesn't convert to 'bool' implicitly`.
  - `interp_c_that_calls_a_rig_procedure_fails_the_call` (unit), 100 times in one interpreter: `qsort` with the address fails at the call; so does the range's last address, `interp_proc_address(in, 0) + 16 * 65535`; then a run that calls `abs` and `getpid` works.
  - `interp_a_signals_handler_that_is_a_rig_procedure` (unit, not Windows), twice: `sigaction` for SIGUSR1 with SIGUSR2 in its mask, then `raise`, fails at `raise`, and neither signal is blocked after. The test puts back SIGUSR1's action.
  - `interpret_mode_c_calls_a_rig_procedure_outside_a_call` (unit), with the address as a `u64`: a thread (`pthread_create`, `CreateThread`) and `atexit` each give `kept`, decision 6's line and status 1. `atexit` then `exit(3)` gives `kept`, the runtime error at `exit`, and status 101. So does a fault in C with a stream locked, at `fwrite`: the address is the handler of `SIGSEGV` (`sigaction`, the struct macOS's on macOS) or a vectored exception handler (`AddVectoredExceptionHandler(1, address())`), and the program calls `fwrite(cast(*void) 16, 1, 100, f)`, `f` being `/dev/null` or `NUL` opened to write. The prototype hangs there. `interpret_test_raw`'s limit of 60 seconds makes a hang a failure.
  - `interrupted_read_test` takes `unit_tests` too, and runs its program interpreted after the compiled run: decision 6's line alone, status 1.
- [ ] **Step 2: Run them on main's code.** The process crashes in each, with the table's status.
- [ ] **Step 3: Add the table** to `src/thunk.cpp`, outside its processor `#if`s:

```cpp
asm("    .text\n"
    "    .globl " THUNK_SYMBOL("rig_thunk_entries") "\n"
    "    .p2align 4\n"
    THUNK_SYMBOL("rig_thunk_entries") ":\n"
    "    .rept 65536\n"
    "    " THUNK_JUMP "1f\n"
    "    .p2align 4\n"
    "    .endr\n"
    "1:  " THUNK_JUMP THUNK_SYMBOL("rig_c_called_rig") "\n");
```

  `THUNK_SYMBOL` puts `_` before the name on macOS. `THUNK_JUMP` is `b ` on arm64 and `jmp ` on x86-64.

- [ ] **Step 4: Change `src/interp.cpp`.** The range is the table. `interp_call_c`, after `os_before_c_call`:

```cpp
    jmp_buf here;  // no local set after this is read once it comes back
    if (_setjmp(here) != 0) {
        interp_c_call = nullptr;
        if (apart) os_after_c_call();
        return INTERP_RIG_TO_C;
    }
    interp_c_call = &here;
    rig_thunk_call(&call);
    interp_c_call = nullptr;
```

  `interp_c_call` is a `static thread_local jmp_buf *`. `rig_c_called_rig` calls `os_leave_c_call(*interp_c_call)` when it isn't null, then `os_end_with` the line. `interp_run` calls `os_note_signals()` after `os_c_locale_for_run()`.

- [ ] **Step 5: Write the four `os_` functions.** On every system the thread `os_run_on_stack` starts flushes C's streams (both runtimes' on Windows) when `fn` has returned and C was left (Fact 6), so the note that C was left stands before `thread_start` in each file. `os.h` says so at `os_run_on_stack`.
  - Linux and macOS: `os_leave_c_call` notes that C was left, puts the mask back, and calls `_longjmp`. `os_end_with` is `fflush(stdout)`, `write`, `_exit(1)`; once C was left, it flushes only when `ftrylockfile(stdout)` gives 0. Of several threads that call it, the first past the flush writes and the others wait, with every signal blocked. `os_end_if_c_was_left` is `_exit(status)`.
  - Windows: `os_leave_c_call` returns when `ntdll.dll`'s `RtlDllShutdownInProgress` says the process is ending, as no thread can go on then. Otherwise it sets the buffer's `Frame` to 0 and calls `longjmp`. `os_end_with` skips the flushes when the process is ending, or once C was left (a stream's lock can't be tried here, and each call of C outside the image has flushed them), writes with `WriteFile`, and calls `TerminateProcess`; of several threads, the first past the flushes does, and the others wait. `os_end_if_c_was_left` calls `TerminateProcess`.
  - `main` in `src/main.cpp` calls `os_end_if_c_was_left(status)` last, and so does `tests/unit/unit.cpp`'s `--interpret`.
- [ ] **Step 6: Remove what nothing uses** (Interfaces). `--crash-after-two-hooks` reads address 16 instead, whose signal is SIGSEGV on macOS too. `interp_procedure_values` no longer asks whether the range was freed.
- [ ] **Step 7: Correct the comments** that say such a call faults: `interp.h`, `interp.cpp` (`interp_call_c`), `interp_refuses_a_rig_procedure_inside_a_struct_to_c`'s in `test_interp.cpp`, and `interrupted_read_test`'s. The prototype misses three that say the range is reserved: `interp_run_steps`' in `interp.cpp` (1254), and two in `test_interp.cpp` (1512, which says C would fault on every address of it, and 1581). Wrap the lines it leaves long: two in `interp.h`, and the `<signal.h>` include's comment in `test_interp.cpp`.
- [ ] **Step 8: Edit the spec.**
  - 10.8, **Procedure values**: the range is "of the compiler's own code". The paragraph that ends "a call of it by C faults and stops the compiler" says instead that the call of C that is running fails with the same runtime error, that C is left as `longjmp` leaves it, and what that leaves held. A new paragraph gives decision 6's line, when it comes, and that a program whose signal handler is a Rig procedure can't be tested interpreted for that reason.
  - 10.8, **Failures**: add "or calls C that calls one" after "hands C a Rig procedure".
  - 7.8, **C.**: C that calls one it got some other way fails the run.
- [ ] **Step 9: Run** `bin/unit-tests rig_procedure`, `bin/unit-tests crash`, `bin/run-tests --only qsort_ --only c_calls_rig --only "signal stops"`. Expected: all pass.
- [ ] **Step 10: Run both suites** on Windows and Linux, and the cost loop above against main.
- [ ] **Step 11: Commit:** "C that calls a Rig procedure at compile time fails the run (#212)" (65 characters). Release note: "A `#run` whose C calls a Rig procedure fails with an error instead of crashing rig."

## Related issues

- #261 makes these calls work. The table is where its entries would go: each jump would have to pass on which one it is.
- #402 made the waiting thread block the crash signals, which stays as it is.

## Found (on main, not fixed here)

1. (#418.) **An alarm doesn't wake C in an interpreted program (Linux).** It goes to the compiler's waiting main thread (Fact 3), so `pause`, `sleep` or `read` isn't interrupted.

```rig
signal :: (signal: s32, handler: (x: s32) -> s32 #c_call) -> *void #foreign libc;
abs :: (x: s32) -> s32 #foreign libc;
alarm :: (seconds: u32) -> u32 #foreign libc;
pause :: () -> s32 #foreign libc;
puts :: (s: *u8) -> s32 #foreign libc;
main :: () { signal(14, abs); alarm(1); pause(); puts("woke"); }
```

  Compiled, it prints `woke` after a second, status 0. `unit-tests --interpret` prints nothing and never ends (stopped after 5 seconds).

## Settled

1. **A rare hang is accepted.** A library that calls back with its own lock held is left holding it, and a later `#run` that calls it can wait for ever. Ending the process at the first failure would avoid that, but would lose the other errors, the other workspaces and `rig lsp-check`'s answer every time. The spec states the limit.
2. **The message stays the same text**, for a call C makes too, as the issue asks. One that names the procedure is left for when people are confused by this one.
