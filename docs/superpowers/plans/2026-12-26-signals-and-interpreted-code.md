# A Signal Reaches the Interpreted Program Implementation Plan

> **For agentic workers:** steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** on Linux and macOS a signal sent to the whole process comes to the thread that interpreted code runs on, in `bin/unit-tests --interpret` and in a `#run`, as it comes to a built program's main thread: `pause`, `sleep` and `read` are cut short, and a blocked signal waits for `sigwait` (issue #418).

**Architecture:** the compiler works on a thread of its own while the main thread waits in `os_run_on_stack`. The waiting thread, which blocks the crash signals today (issue #402), blocks every signal instead. Two things then need care, since the working thread is the only one left to take a signal: a `#run` that leaves signals blocked, and `rig lsp-check`'s death signal.

**Tech Stack:** C++ (`src/os_linux.cpp` and `src/lsp_os_linux.cpp`, which macOS shares, `src/interp.cpp`), the unit tests, `bin/run-tests`.

**Spec:** docs/rig-spec.md 10.8 (a new paragraph, **Signals**, and one clause less).

**Prototype:** the whole change, tests and spec included, was built on main at 0b05de93. It isn't in the repository. 21 lines of C++ in, 6 out, without comments; the rest is comments and tests.

## Global Constraints

- Ctrl+C, SIGTERM, SIGHUP and SIGQUIT stop rig as before, with the same status, but for a `#run` that blocks them itself (Decisions).
- Windows behaves as before: it gets one empty function.
- No test waits for time to pass, or needs a terminal.
- Commit summaries are at most 72 characters; no AI attribution.

## Facts (Linux 6.18, glibc 2.43; main at 0b05de93)

1. **Which thread takes a signal.** Linux gives a signal sent to the process to the main thread when that doesn't block it, else to another thread that doesn't. SIGPIPE and `raise`'s go to the thread that caused them, and a child's SIGCHLD to the thread that started it.
2. **Sent from the program to itself with `sigqueue`,** each of 60 signals with a handler, one after another: built, all 60 handlers run on the program's thread. Interpreted and in a `#run` on main, 5 do, the crash signals #402 blocked; with the change, all 60.
3. **The issue is worse than its title.** `kill(getpid(), s)` returns before the handler has run, and a program that blocks a signal to take it with `sigwait` ends rig: the main thread takes the signal, by its default action.

   | A C function called by the program | Built | Interpreted, `#run`, `rig lsp-check` on main | The same with the change |
   |---|---|---|---|
   | alarm, in `pause` or `read` | cut short | never ends | cut short |
   | alarm, in `sleep` or `poll` | cut short | waits its whole time | cut short |
   | alarm, in `sleep`, with 4 more threads of C's | cut short | waits its whole time | cut short |
   | `kill` of itself, with a handler | runs before `kill` returns | runs later, on another thread | as built |
   | the signal blocked, `kill`, `sigwait` | taken | rig dies of the signal | taken |
   | `raise`; SIGPIPE; SIGCHLD, in `sleep` | on its thread | on its thread | on its thread |
   | `setuid`, which signals every thread | works | works | works |
   | signals blocked in a program it starts | none | none | none |

4. **What stops rig stays.** The same on main and with the change:
   - a `#run` that loops for ever, in `rig check` and `rig build`, and `--interpret`: SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGSEGV, SIGABRT and SIGUSR1 each end it at once, by that signal;
   - Ctrl+C and Ctrl+\ from a terminal (a pseudo-terminal), there and in `rig test` with a test that hangs;
   - `rig build --optimize`, sent SIGINT or SIGTERM at 24 moments from its start to its end: ended by it, in 16 ms at most;
   - `rig test` with a test that hangs, sent SIGINT, SIGTERM or SIGHUP: both end, by that signal;
   - Ctrl+Z's stop and `fg`; SIGHUP ignored, as under `nohup`; a C stack overflow (139) and Rig's own (the runtime error);
   - `rig lsp` killed, terminated or interrupted while a check loops, and an edit that cancels the check: no process is left.
5. **A signal the run's C blocks stays blocked on main,** for later `#run`s and in the program `rig test` starts (its mask was `fffffffe7ffbfeff`, all blocked). Ctrl+C still works there only because the main thread takes it. With the waiting thread's signals blocked, Ctrl+C would do nothing for the rest of the build.
6. **`rig lsp-check` is told of its server's end by SIGTERM.** With only the waiting thread changed, a check whose `#run` blocks SIGTERM and loops ran on after its server was killed.
7. **A handler now interrupts rig's own system calls.** With an alarm every 0.2 ms left behind by a `#run`, 8 of 8 optimised builds and 8 of 8 `rig test`s were right: the blocking calls in `os_linux.cpp`, `lsp_os_linux.cpp` and `net_linux.cpp` try again after EINTR. C's streams, which rig writes its diagnostics through, don't (Limits).

## Decisions

- **Every signal, not a list.** `sigfillset` leaves out the two signals glibc keeps for itself, so `setuid` works. A default action ends every thread, whichever one takes the signal, so stopping rig needs nothing more.
- **After a run, the signals blocked are the ones blocked before it** (`os_put_back_signals`, in `interp_run`), for Fact 5. The mask is noted already when a run starts, for `os_leave_c_call`. One noted mask is enough, as no run starts inside another: the Compiler module's procedures only record a workspace, whose runs come after the build program's. It also mends what `rig test`'s program inherits.
- **`rig lsp-check` has a thread that blocks everything but SIGTERM,** and takes it when the working thread doesn't (Fact 6). A `#run` that waits for SIGTERM in `sigwait`, or handles it, takes the death signal itself, and its check outlived the server, on main too; so the thread also looks every second whether its parent is still the server. Only `rig lsp-check` has it. The signals are blocked before it is made, as in `os_run_on_stack`: a thread that blocks them itself takes one that comes before it does. macOS's thread that waits for the server's end is made there too, so it blocks the same.
- **While a `#run` blocks SIGINT and goes on, Ctrl+C waits,** as in the built program. SIGQUIT (Ctrl+\) or SIGKILL still end it, unless it blocks SIGQUIT too. See Settled, at the end.
- **The interpreted half of `interrupted_read_test` changes.** It expected "the line" of spec 10.8, because the alarm came on the main thread. Now it comes in the program's `read`, and a handler that is a Rig procedure fails the run there. That would depend on the moment the alarm comes, so interpreted the handler is C's `abs`, and Basic must read again and give the whole output.
- **Not taken: forwarding signals from the main thread** (`sigwait` there, then `pthread_kill`): it loses the default actions and who sent the signal, and is more code.
- **Not taken: working on the main thread** with a stack of its own: a much larger change, for the same result.

## Limits

- On macOS a signal sent to the process while the program's thread, and so every thread of rig's, blocks it is taken by `sigwait` alone. A `sigsuspend` that unblocks it goes on waiting, and `sigpending` doesn't show it; built, with one thread, both work. Seen on macOS 26.6.2 (arm64), and in a C program with the same threads. Unblocking it with `pthread_sigmask`, as the end of a run does, does bring it: 4 of 4 runs ended of a SIGINT sent so. Sending signals on from the waiting thread doesn't mend it: `sigsuspend` came back before the handler had run in 63 of 100 runs of a C program that did.
- When C has threads of its own that don't block a signal, Linux may give it to one of them. A lone signal came to the program's thread every time; in bursts of 20,000 with 4 more threads, the others took 0 to 92% of them. Built, the main thread took all. On main, rig's waiting thread took all. POSIX allows any of them.
- A signal still waiting, blocked, when a run ends is delivered then, and may end rig. The built program would have ended without it.
- When a signal's handler is a Rig procedure and the signal comes in C's `malloc` or `free`, the call is left there with malloc's lock held, and the compiler, which needs it too, can wait for ever; Ctrl+C still ends it. A `#run` that does nothing but `malloc` and `free` until an alarm comes never ended 6 times of 30; on main, where the handler ran on the waiting thread, `rig check` always ended with its one line. Such a program fails interpreted either way, and telling this handler from a callback or a `raise`, to end the process there, would take more code (spec 10.8).
- `os_end_with` blocks every signal while it writes its one line. If nobody reads a full stderr pipe, Ctrl+C no longer ends that write (from reading the code).
- A `#run` that leaves a timer firing, whose handler `sigaction` installed without `SA_RESTART`, can cost rig output when the pipe that takes it is full: C's stream drops what a write cut short by the signal was given. With such a timer every 0.2 ms and a reader 0.7 s late, 64 KiB of 250,152 bytes of diagnostics came out; on main, where the timer interrupts the waiting thread, all of them. A built program's own `printf` loses output the same way, and `signal`'s handlers restart the write.
- In `rig lsp-check` SIGTERM is the server's end, whatever a `#run` blocks: one that blocks it, sends it to itself and takes it with `sigwait` may end the check. So it was on main: 28 of 1,000 runs there, 6 of 1,000 with the change. One that takes the server's own SIGTERM is ended a second later at most.

## Review Focus

- The mask is blocked before `pthread_create`, and put back in the new thread, after the join, and when the thread can't be made (as #402 left it).
- `os_put_back_signals` runs after every run that returns, failed ones too; `exit` in a run ends the process first.
- `rig lsp-check`'s thread starts after the check that the server is still the parent, so a server already gone is reported and not a race; nothing else uses SIGTERM there.
- No process started by rig begins with a signal blocked: `os_run_attached` passes on the working thread's mask, the others set an empty one.

### Task 1: Block every signal on the waiting thread

**Files:** src/os_linux.cpp (`os_run_on_stack`, `os_put_back_signals`, `os_leave_c_call`, comments), src/os.h, src/os_windows.cpp, src/interp.cpp (`interp_run`), src/interp.h (comment); tests/run/signals.rig and .out (new), tests/unit/test_interp.cpp, tests/unit/test_os.cpp, tests/runner.cpp.

- [x] **Step 1: the tests.**
  - `tests/run/signals.rig`: two procedures, each run by a `#run` and by `main`. Both block a signal and send it with `kill(getpid(), ...)` (on macOS `wait_cut_short` with `raise`, see Limits), so nothing depends on time, for SIGHUP, SIGINT and SIGALRM in turn: 1, 2 and 14 on both systems. `wait_cut_short` then calls `sigsuspend` with nothing blocked, which returns -1 once the handler (`abs`) has run. `signal_taken` has the default action, and takes the signal with `sigwait`. `SIG_BLOCK` is 0 on Linux and 1 on macOS; on Windows both procedures return true. Output: `at compile time: true true`, `at run time: true true`.
  - `interp_a_run_puts_back_the_signals_it_blocked` (test_interp.cpp, not on Windows): a run that blocks SIGINT and ends, then one that blocks it and fails with a division by zero. After each, this thread doesn't block SIGINT, and still blocks SIGWINCH, blocked before.
  - `os_run_on_stack_gives_the_callers_signal_mask`: SIGINT and SIGTERM aren't blocked either.
  - `interrupted_read_test` (runner.cpp): the program ends with `HANDLER :: on_alarm;` built and `HANDLER :: abs;` interpreted. Interpreted it prints `[done\n] 0 0`, status 0.
- [x] **Step 2: run them on main's code.** `bin/run-tests --only signals`: 5 of 6 fail, the build, `rig check` and the interpreter killed by the first signal; the untrusted `rig lsp-check`, which runs nothing, passes. The unit test of the mask fails.
- [x] **Step 3: the code.** In `os_run_on_stack`, `sigfillset` in place of the crash signals' loop. `os_put_back_signals` sets the mask `os_note_signals` noted; `interp_run` calls it after `interp_run_steps`, and `os_leave_c_call` in place of its own `pthread_sigmask`. On Windows it is empty.
- [x] **Step 4:** `bin/unit-tests signal`: 3 passed. `bin/run-tests --only signal`: 7 passed. **Commit.**

### Task 2: rig lsp-check still ends with its server

**Files:** src/lsp_os_linux.cpp (`lsp_check_watch_server`, new; `lsp_check_stdio`), src/lsp_os.h (comment); tests/unit/unit.cpp (`--lsp-child tell`), tests/unit/test_lsp_os.cpp (comment).

- [x] **Step 1: the test.** `--lsp-child tell` blocks every signal once its grandchild has started, and takes each with `sigwait`, as a `#run`'s C may (not on Windows). `lsp_child_dies_with_the_server` then fails: the child outlives its server. `lsp_child_takes_only_the_death_signal`: `--lsp-child signalled` blocks every signal as soon as `lsp_check_stdio` returns, exits with 1 if SIGUSR1 already was or, on Linux, if its death signal isn't SIGTERM, and sends itself SIGUSR1, then SIGTERM, which must be what ends it. With a thread that blocks the signals itself it failed 198 times of 200.
- [x] **Step 2: the code.** `lsp_check_stdio` sets the handler, blocks every signal but SIGTERM, asks for the death signal, checks that the server is still the parent, starts the thread with `lsp_thread_start`, then puts its own mask back.
- [x] **Step 3:** `bin/unit-tests lsp_child`: 26 passed. **Commit.**

### Task 3: The spec, and everything

- [x] **Step 1: spec 10.8.** A paragraph **Signals** before **The C locale**: a signal sent to the process comes to the thread the interpreted code runs on; a blocked one waits, and Ctrl+C with it while a run that blocks `SIGINT` goes on; a signal blocked in a run is blocked until the run ends; a handler stays until the compiler ends. In the paragraph on a Rig procedure that C calls outside every call, the clause "or that the system gives another of the compiler's threads (as it gives an alarm, or a signal sent to the whole process)" goes.
- [x] **Step 2: both suites,** debug and release on Linux, debug on Windows: 0 failed. The prototype: 2,288 unit tests and 3,924 of run-tests on Linux in each build (6 skipped, raylib's and the network's); 2,303 and 3,953 on Windows.
- [x] **Step 3: mutations,** in a scratch copy: without `interp_run`'s call the mask's unit test fails; with only the crash signals blocked, 5 of the `signals` tests fail; without `rig lsp-check`'s thread `lsp_child_dies_with_the_server` fails.
- [ ] **Step 4: commit.** The Mac's script (below) is run before the merge, by the maintainer: no task waits for it.

## What a Mac must run before merging

POSIX has a signal sent to the process go to one thread that doesn't block it, with no preference for the main one, and has `kill` of oneself deliver a signal before it returns when no other thread can take it. The change needs no more than that. macOS documents no thread it prefers, so main may already pass there by chance. A first run, at 1a2b6a6b on macOS 26.6.2 (arm64), found two faults, both mended since. `sigwait` takes a signal sent while every thread blocked it, but `sigsuspend` doesn't (Limits), and `tests/run/signals.rig` waited for ever: on macOS its `wait_cut_short` now sends the signal to the program's thread, with `raise`. And `kill` of its own group returns before the process has died, so `rig lsp-check`'s status was sometimes 1: it now waits after the `kill`. A second run, at 823f6f1d, passed but for `test_ir.cpp`, whose process died of a signal of `signals.rig`'s now and then: `bin/unit-tests --in-file` has a thread there that waits for its parent's end (`os_signal_when_parent_ends`), which blocked nothing and could take the signal before `sigwait` did. It now blocks every signal. The rest passed: the issue's program, stopping rig, Ctrl+C, and the check ending with its server.

After `./build.sh`, `bin/unit-tests` and `bin/run-tests` with 0 failed, and the two suites again after `./build.sh release`, save this as a script and run it with `bash` from the repository's root:

```sh
export RIG_CACHE=$PWD/.build/cache-418; mkdir -p .build/418; W=.build/418
bin/unit-tests signal | tail -1; bin/unit-tests lsp_child | tail -1; bin/run-tests --only signal | tail -1
n=0; for i in $(seq 200); do bin/unit-tests --interpret tests/run/signals.rig > $W/out && cmp -s $W/out tests/run/signals.out && n=$((n+1)); done; echo "$n of 200"
cat > $W/issue.rig <<'X'
signal :: (signal: s32, handler: (x: s32) -> s32 #c_call) -> *void #foreign libc;
abs :: (x: s32) -> s32 #foreign libc;
alarm :: (seconds: u32) -> u32 #foreign libc;
pause :: () -> s32 #foreign libc;
puts :: (s: *u8) -> s32 #foreign libc;
main :: () { signal(14, abs); alarm(1); pause(); puts("woke"); }
X
bin/unit-tests --interpret $W/issue.rig; echo "status $?"
cat > $W/loop.rig <<'X'
loop :: () -> int { x := 0; while true { x += 1; } return x; }
X :: #run loop();
main :: () { x := X; }
X
for s in TERM HUP SEGV; do bin/rig check $W/loop.rig & p=$!; sleep 1; kill -$s $p; wait $p; echo "$s $?"; done
printf '{"main": "%s", "mode": "program", "run_compile_time_code": true, "overlays": {}}' "$PWD/$W/loop.rig" > $W/check.json
sh -c "bin/rig lsp-check < $W/check.json & echo \$! > $W/pid; wait" & p=$!
sleep 1; c=$(cat $W/pid); kill -0 $c && echo "checking"; kill -KILL $p; sleep 1
kill -0 $c 2> /dev/null && echo "LEFT $c" || echo "the check ended"
```

Expected, beside bash's own lines on the processes killed: three lines with `0 failed`; `200 of 200`; `woke` and `status 0`; `TERM 143`, `HUP 129`, `SEGV 139`; `checking`, `the check ended`. All of it was seen on Linux. Then by hand, in a terminal: `bin/rig check .build/418/loop.rig`, Ctrl+C: back at the prompt at once, and `echo $?` is 130.

## Release note

- **Fixed:** on Linux and macOS, a signal sent to the process reaches code that runs while compiling as it reaches a built program: an alarm ends a `pause`, a `sleep` or a `read`, and `sigwait` takes a blocked signal.
- **Fixed:** signals that a `#run` leaves blocked are no longer blocked in the program that `rig test` starts.

## Settled

- **While a `#run` that blocks Ctrl+C or SIGTERM is running, they wait,** as in the built program. A program that takes one of them with `sigwait` works interpreted, but for SIGTERM in `rig lsp-check` (Limits). The cost: a `#run` that blocks both and never ends has to be ended with Ctrl+\ or SIGKILL. Leaving SIGINT, SIGTERM and SIGHUP to the waiting thread, as on main, would keep the issue for those three.
- **It isn't merged before the Mac script above has passed on a Mac.**
