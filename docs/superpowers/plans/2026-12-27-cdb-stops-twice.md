# cdb Stops Twice at a Breakpoint

**Goal:** the debugger tests on Windows no longer fail now and then because cdb repeats a stop (issue #421).

Only the tests change: the programs and their debug information are right.

## Why

To go on from a breakpoint, cdb puts the program's instruction back, steps over it with the program's other threads suspended, and sets the breakpoint again. When a thread starts in the program during that step, cdb stops at the breakpoint again, the program not having moved, and every command after it is one stop behind. No thread of the program's own can do that, being suspended, but Windows can: a thread of its thread pool, started from the kernel, comes late on a busy machine.

The issue put it down to a `g` after a `.call`. It isn't tied to one: `implicit_context` failed so in a whole run, one `g` later, and with threads made in each program from outside, 24 of the 31 scripts do.

## Decision

- **Breakpoints that go once hit**, `bp /1` and `bm /1`, in every `.cdb` script. When cdb goes on there's none at the place, so nothing to step over and nothing to stop at again.
- **A place stopped at twice** is left with `p`, and its breakpoint set again: `procedure_values` and `break_at_allocation`.
- **The runner refuses a breakpoint that stays**, with the script's line (`lasting_breakpoint`), so a new script doesn't bring the failure back. It knows `bp`, `bu` and `bm`; no script uses `ba`.

Not taken: running a failed test again, which would hide other failures; counting stops, which cdb repeats too; a change to the scripts with `.call` alone, as the others fail the same way.

## Measured

Each of the 31 scripts of tests/debug run over and over under cdb as the runner starts it, old and new side by side, a thread that ends at once made in each program from another process every so often:

| Threads | Old scripts | New scripts |
|---|---|---|
| every 200 µs | 236 of 535 runs stopped twice | 0 of 192 |
| every 3 ms | 8 of 640 | 0 of 644 |

At 200 µs, 9 runs of the new scripts, all in the last `g`, as the program ends, and 4 of the old also took over 30 seconds; none did at 3 ms.

With no thread made from outside, six of the scripts, 6 at once: the old stopped twice in 5 of 1074 runs, the new in none of 1084. At each repeated stop the program had one thread more than at the stop before, of Windows' thread pool (it starts in ntdll).

## The task

- [x] The scripts: tests/debug, tests/libraries, tests/projects, tests/raylib.
- [x] `lasting_breakpoint` and its use in `run_under_debugger` (tests/runner.cpp), tried with a `bp` in `enums.cdb`.
- [x] The rule in the runner's header and in CONTRIBUTING.md.
- [x] Both suites, on Windows and Linux.
