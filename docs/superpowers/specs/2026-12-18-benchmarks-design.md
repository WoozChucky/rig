# Benchmarks: Rig and C side by side (issue #174)

## Why

There is no way yet to say how fast a Rig program runs next to the same
program in C, or how long Rig takes to build it next to clang. A benchmark
suite answers both. It is run by hand, when someone wants to look, on
Windows and Linux. It is not part of CI.

Generics are in (milestone 5), so Basic's `sort`, `Table`, `hash` and
`String_Builder` are typed. The comparison now measures the code Rig hands
LLVM, not `*void` and procedure-value overhead. That was the issue's
condition for starting.

## Goals

- A `bench/` directory of pairs: the same program in Rig and in C, doing
  the same work the same way, printing the same output.
- One driver that builds every pair, times every build, runs every
  executable several times, checks the Rig and C outputs agree, and prints
  a table.
- An optimized Rig build from the command line: `rig build --optimize`.
- A README that says how to run the suite and read the table, with one
  run's numbers from each host.

## Non-goals

- CI, stored history, regression thresholds or pass/fail on numbers.
- Unoptimized Rig builds, other languages, macOS.
- Statistics beyond mean and spread; profiling.

## Anti-goals

- C versions that do different work, or use a different algorithm, from
  the Rig version. That would measure the algorithm, not the compiler.
- Benchmarks so short that process start-up and the shell dominate.
- Numbers presented as a verdict. The table is for looking.

## Approaches

**How to get an optimized Rig build.** Today `optimize` exists only in a
build program's `Build_Options` (spec 7.9).

1. **Add `rig build --optimize`.** Chosen. One command per Rig build, timed
   the same way as `clang -O2`, and useful outside the benchmarks.
2. Build each benchmark through a build program with two workspaces.
   Rejected: Rig's build time would include compiling and running the build
   program, which muddies the comparison with clang.

A workspace can already turn bounds checks off (`bounds_checks = false` in
`Build_Options`). Nothing to add there.

**What drives the suite.**

1. **A Rig program, `bench/bench.rig`.** Chosen. It uses Basic's
   `run_command_with_output` and `Timer`. One source serves both hosts, and
   the suite exercises Rig as well as measuring it.
2. A `bench.sh` and `bench.bat` pair. Rejected: two copies of the timing
   and table code, and batch has no floating-point arithmetic.
3. A Python script. Rejected: Python would become a dependency for running
   the suite. Today it's used only by `scripts/case_folding.py`, which
   regenerates a committed header and isn't part of any build.

## Part 1: `rig build --optimize`

- `--optimize` builds the program as a workspace with `optimize = true`
  does: the module goes through LLVM's `default<O2>` pipeline, and the
  report gets its `optimising` line (spec 10.1, the report).
- It combines with every other `rig build` option, `--no-bounds-checks`
  included.
- `rig test` takes it too, as it takes `--no-bounds-checks`. The test
  program is then built optimized.
- A build program refuses it, as it refuses `--no-bounds-checks`, because
  its build options decide: status 2, before any top-level `#run` runs,
  with `rig: error: --optimize can't be used with a build program; its
  build options set optimize`. The order of the refusals becomes `-o`,
  `--no-bounds-checks`, `--optimize`, `--link`, `--dynamic`.
- Documentation: the usage lines (help text, `src/driver.cpp`'s header,
  spec 10.1's synopsis), a spec 10.1 bullet, the build-program refusal
  list in 7.9, the spec's table of messages, the places that say a plain
  `rig build` is never optimised (spec 7.9, 10.2 and 10.7), and `CONTRIBUTING.md` and
  module READMEs wherever they list `rig build`'s options.
- Tests: a build with `--optimize` runs and gives the same output as one
  without; its report has the `optimising` line; `--optimize` with
  `--no-bounds-checks` works; a build program refuses `--optimize` with the
  message above and status 2; `rig test --optimize` runs the tests.

## Part 2: the suite

### Layout

```text
bench/
  README.md
  bench.rig          the driver
  nbody.rig          nbody.c
  sort.rig           sort.c
  strings.rig        strings.c
  table.rig          table.c
  files.rig          files.c
```

Builds and the files benchmark's data go in `bench/.out/`, which is
git-ignored. *(My call: flat files, one name per pair, so the driver finds
pairs by listing `*.rig` beside a `.c` of the same name.)*

### Running it

From the repo root, after building rig:

```text
bin/rig build bench/bench.rig -o bench/.out/bench
bench/.out/bench [FILTER] [--runs N] [--rig PATH]
```

- `FILTER` runs only the pairs whose name contains it.
- `--runs N` is how many timed runs each executable gets, default 5, after
  one untimed warm-up run.
- `--rig PATH` benchmarks another rig, an installed release say. By
  default it's the repo's `bin/rig`.
- C is compiled with the pinned clang in `deps/llvm-windows/bin` or
  `deps/llvm-linux/bin`. A missing compiler is an error naming the path it
  looked for.

*(My calls: the driver runs from the repo root and finds `deps/` and
`bin/` relative to it; 5 runs and one warm-up.)*

### What it does for each pair

1. **Builds three executables:**
   - Rig: `rig build NAME.rig --optimize --quiet -o bench/.out/NAME-rig`.
   - Rig without bounds checks: the same plus `--no-bounds-checks`, to
     `bench/.out/NAME-rig-nbc`.
   - C: `clang -O2` (on Windows the pinned `clang++.exe` with `-x c`),
     linked against the same C runtime a Rig program uses, to
     `bench/.out/NAME-c`.

   Each build is timed from outside, as a whole process.
2. **Runs each executable** once untimed, then `--runs` times, timed from
   outside as a whole process.
3. **Checks agreement:** the three executables' standard output must be
   the same, ignoring `\r` and any line starting with `time `. If they
   differ, the pair is reported as `MISMATCH` with the first differing
   line, and no ratios are shown for it.
4. **Hot-loop time (optional):** a benchmark may print one line
   `time <milliseconds>` for its own hot loop, measured with Basic's
   `Timer` in Rig and `timespec_get` in C. The table shows its mean when
   present.

A failed build or a non-zero exit is reported for that pair, and the
driver moves on to the next one. The driver's own exit status is 1 if any
pair failed or mismatched, otherwise 0.

### The table

```text
             build (ms)        run (ms, mean ± sd)                   Rig / C
pair       rig     c        rig           rig -nbc      c            run   -nbc  build
nbody      412     180      1020 ± 1.2%    990 ± 0.8%    985 ± 0.5%   1.04  1.01  2.29
sort       ...
```

- Build time is the mean of the timed builds. *(My call: each build is
  timed 3 times, since builds are short and the first one warms the disk
  cache.)*
- Spread is the standard deviation as a percentage of the mean.
- Ratios are Rig over C, so below 1 means Rig is faster.

### The pairs

Each pair has its parameters fixed in the source, sized so that the C
version runs for roughly a second on a desktop machine. Each prints a short
result that proves the work was done (a checksum, a count, an energy), and
nothing else besides the optional `time` line.

- **nbody:** the classic five-body simulation with fixed steps, printing
  the energy before and after to 9 decimals. If Rig's float formatting
  can't match `printf("%.9f")` exactly, both print the energy as a rounded
  integer of nanounits instead.
- **sort:** a million ints from the same 64-bit LCG with the same seed,
  sorted. Rig uses Basic's `sort` with `less_int`; C uses a hand-written
  copy of the same merge sort, with the same insertion-sort cutoff, taking
  a compare function pointer. Prints a checksum of the sorted array.
- **strings:** builds a large string from many small pieces, text and
  numbers. Rig uses Basic's `String_Builder`; C uses a growable buffer with
  `realloc` doubling and `snprintf` for numbers, the way a C programmer
  writes it. This pair is the one exception to "same algorithm": it
  compares Basic's builder with C's own way, as the issue says. Prints the
  length and a hash.
- **table:** inserts and looks up a few million int keys. Rig uses Basic's
  `Table(int, int)`; C uses a hand-written copy of the same open
  addressing: the same hash function, probing, load factor and growth.
  Prints the count of hits and a checksum.
- **files:** writes a large file (about 256 MiB) in fixed-size chunks to
  `bench/.out/`, reads it back in the same chunk size, and deletes it. Rig
  uses Basic's `file_open`, `file_write` and `file_read`. C makes the same
  calls Basic makes on each host: `CreateFileW`, `WriteFile` and
  `ReadFile` on Windows, `fopen`, `fwrite` and `fread` on Linux. Prints a
  checksum of what was read. The file is read back from the system's
  cache, so this row measures the cost of Rig's file layer over the
  system's, not the disk. *(My call: Basic doesn't use C's stdio on
  Windows, so a stdio C side there would compare different work.)*

*(My call: the C side mirrors Basic's algorithm, not libc's `qsort` or a
library hash table, so the ratio measures the code Rig hands LLVM.)*

### Kept compiling

The test runner checks every `bench/*.rig` with `rig check`, next to its
check of `examples/`, so the suite doesn't go stale as the language and
Basic change. Nothing is run or timed there. *(My call: "not in CI" in the
issue is about the numbers; a compile check is cheap and stops the suite
rotting between hand runs.)*

### README

`bench/README.md` says how to build and run the driver, what each column
means, and how far to trust it: timings include process start-up and the
shell, and laptops throttle. It ends with one run's table from each host:
Windows, and Linux under WSL, saying so.

## Left to the builder

- The exact sizes of each workload, tuned to about a second of C run time.
- The C runtime and link flags on each host, so C and Rig link against
  the same C library.
- How `--optimize` is threaded through `src/driver.cpp` to the code that
  already handles a workspace's `optimize`.
- The driver's internal structure.
