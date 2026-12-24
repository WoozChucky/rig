# Nothing runs after a kill in an interpreted program (issue #402) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When compile-time code sends its own process a crash signal with `kill`, nothing of it runs afterwards, whatever the scheduler does. `interpret_mode_keeps_output_when_c_crashes` stops being flaky.

**Architecture:** `os_run_on_stack` (`src/os_linux.cpp`, used on Linux and macOS) runs the compiler's work on a new thread while the calling thread waits. The waiting thread must block the crash signals, so that one sent to the process goes to the working thread. It blocks them only after `pthread_create`. The fix blocks them before, and has the new thread put back the caller's mask first thing.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), unit tests (`tests/unit/test_os.cpp`).

**Spec:** none changes. `docs/rig-spec.md` 10.8 says a crash's output is kept, which this makes true every time.

## Global Constraints

- Linux and macOS only: `src/os_windows.cpp` doesn't change.
- `os_run_on_stack`'s behaviour is otherwise the same: false with `os_last_error` set when the thread can't be made, and the caller's signal mask is put back either way.
- No sleep, hook or environment variable goes into the compiler for a test's sake.

## Facts (checked at e694ebf3)

1. **The failure is this race.** With a 300 ms sleep between `pthread_create` and `pthread_sigmask` in a scratch copy, all five `kill` cases of the test fail on Linux, with exactly CI's output (`kept` then `lost`, the exit code right). The waiting thread takes the signal and flushes while the working thread prints on.
2. **The fix closes it.** With the same sleep and the fix, the test passes.
3. **It is rare.** 1500 runs on one CPU and 1500 on all, of an interpreted program that kills itself with SIGABRT, never showed it on Linux without the sleep, before or after the fix.
4. **macOS isn't checked here.** The cause fits what CI saw, but macOS could also deliver such a signal late. POSIX says `kill` doesn't return before one is delivered when the calling thread is the only one that doesn't block it, which the fix makes so.
5. **`Thread_Start` is shared.** `lsp_thread_start` (`src/lsp_os_linux.cpp`) makes one too, with `{fn, data}`, for threads of its own that don't use `thread_start`. A new field without a default value gives `-Wmissing-field-initializers` there and in `os_run_on_stack`; with `= {}` neither warns, and `lsp_os_linux.cpp` doesn't change.

## Review Focus

1. The new thread blocks the crash signals for good, because the caller's mask isn't put back: a `kill` or a `raise` would then wait for ever and the program go on. (Existing: `interpret_mode_keeps_output_when_c_crashes`. New: the test below.)
2. The caller had signals blocked itself: the new thread must have the same ones, and the caller must have them afterwards. (New test.)
3. The thread can't be made: the caller's mask must still be put back, and `os_last_error` be `pthread_create`'s error.
4. The other threads of the process: a thread made elsewhere that doesn't block these signals could take one. On macOS, `os_wait_for_parent_end`'s is one, in processes that ask to end with their parent (`rig lsp-check`, which runs a program's `#run`s, and `unit-tests --in-file`). Say in the PR if any can matter; don't widen the fix.

---

### Task 1: Block the crash signals before the working thread starts

**Files:**
- Modify: `src/os_linux.cpp` (`Thread_Start`, `thread_start`, `os_run_on_stack`)
- Modify: `src/os.h` (`os_run_on_stack`'s comment)
- Test: `tests/unit/test_os.cpp`, after `os_run_on_stack_gives_the_stack_asked_for`

**Interfaces:**
- Produces: nothing new; `bool os_run_on_stack(u64 stack_size, void (*fn)(void *data), void *data)` is unchanged.

- [ ] **Step 1: Write the test** `os_run_on_stack_gives_the_callers_signal_mask`, inside `#ifndef _WIN32`. The caller blocks SIGUSR1 and SIGFPE. The function run reads its own mask with `pthread_sigmask(SIG_BLOCK, nullptr, &mask)`. Check:
  - in the function, SIGUSR1 and SIGFPE are blocked, and SIGSEGV, SIGBUS, SIGILL and SIGABRT are not;
  - after the call, the caller's mask is the same: those two blocked, those four not.

  Then the test puts back the mask it found. It passes on main too: it guards the new code. The race itself can't be shown without a delay in the compiler (Fact 1). The `signal.h` include's comment, which lists its uses, names this one.

- [ ] **Step 2: Run it** with `bin/unit-tests os_run_on_stack` on Linux. Expected: passes.

- [ ] **Step 3: Change the code.** `Thread_Start` gets the mask, and `thread_start` sets it before it calls `fn`:

```cpp
struct Thread_Start {
    void (*fn)(void *data);
    void *data;
    sigset_t mask = {};  // the signals to block while fn runs: os_run_on_stack's caller's (thread_start)
};
```

  The default value is for `lsp_thread_start`, which leaves the field out (Fact 5).

  `os_run_on_stack` blocks the crash signals, saving the mask before in `start.mask`, then makes the thread, joins it if it was made, and puts its own mask back. It returns false after that when the thread wasn't made. Its comment says why the signals are blocked before the thread is made: the new thread may send one before this one runs again.

- [ ] **Step 4: Update `os.h`:** the waiting thread blocks the crash hook's signals from before the new thread starts, and `fn` runs with the caller's mask.

- [ ] **Step 5: Show that the race is gone,** in a scratch copy only: with `usleep(300000)` right after `pthread_create`, `bin/unit-tests interpret_mode_keeps_output_when_c_crashes` fails on main and passes with the change.

- [ ] **Step 6: Mutate, in a scratch copy:** without `thread_start`'s `pthread_sigmask`, the new test and the `kill` cases must fail (the `strlen`, `abort` and `raise` cases do too); without the caller's mask put back, the new test must fail.

- [ ] **Step 7: Run both suites** on Linux and Windows, then commit: "Block crash signals before the working thread starts (#402)".

## Settled

- The test's expectation stays: nothing after `kill` runs, on macOS too. If a Mac still prints past it with this fix, that is a second cause, and gets its own change.
- No release note: a program only met this by killing itself in its first moments.

## Limits

- Only a Mac can show that macOS has no second cause. CI no longer runs there on a pull request, so the branch is run on one by hand before it is merged.
