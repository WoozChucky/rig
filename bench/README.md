# Benchmarks

Five pairs of programs, each a Rig one and a C one doing the same work, and a driver that builds them, runs them, and prints a table of how long each took to build and to run. It answers [issue #174](https://github.com/WoozChucky/rig/issues/174): how fast is the code Rig makes, and how fast does it make it, next to C's, on the same machine, with the same compiler behind both.

## Running it

From the repository's root, after building rig itself (`build.bat` or `./build.sh`):

```
bin/rig build bench/bench.rig -o bench/.out/bench
bench/.out/bench [FILTER] [--runs N] [--rig PATH]
```

(`bin\rig.exe` and `bench\.out\bench.exe` on Windows.) `FILTER` keeps the pairs whose names contain it; `--runs N` sets the number of timed runs (5 without it); `--rig PATH` is the rig to build with (`bin/rig` without it), whose linker and runtime the C side links with too, from beside it, as rig looks for them: through a link to rig, beside the file the link leads to on Linux, and beside the link itself on Windows. C is compiled with the pinned clang, from `$RIG_LLVM_DIR/bin` when `RIG_LLVM_DIR` is set, as the build scripts and the tests take it (CONTRIBUTING), and otherwise from `deps/llvm-windows/bin` or `deps/llvm-linux/bin`: in a worktree without its own `deps/`, set `RIG_LLVM_DIR`. The programs are built in `bench/.out/`, which git ignores. The driver exits with 1 if a build or a run failed, a pair's programs printed different things, a tool it needs is missing, `bench/.out` can't be made, or `FILTER` matches no pair, 2 for a command line it doesn't take or when it isn't run from the repository's root, and 0 otherwise. A full run takes a few minutes.

For each pair, the driver builds three programs:

- `NAME-rig`: `NAME.rig`, built by `rig build --optimize`.
- `NAME-rig-nbc`: the same with `--no-bounds-checks` added.
- `NAME-c`: `NAME.c`, compiled by the pinned clang at `-O2` and linked exactly as a Rig program is, with rig's own linker and the runtime files and C library rig links with (the command line is rig's, from `src/link.cpp`). So both sides use the same C runtime.

Each build is timed three times and its mean taken; C's build time is the compile and the link. Each program is then run once, untimed, and `--runs` times timed, in rounds: each program runs once a round, and each round starts at the next program (`rig`, `rig-nbc`, `c`; then `rig-nbc`, `c`, `rig`; and so on), so that a machine that slows as it warms, or a program helped or hindered by the one run before it, weighs on each alike. The three programs' output must be the same, but for line endings and a `time` line; if it isn't, the pair's row says `MISMATCH` and shows the first lines that differ.

## The pairs

Each pair's size is fixed in its source, so that C runs for about a second on the Windows run below (`files`, less; the C runs under WSL take 570 to 705 ms).

| pair | what it does |
|---|---|
| `nbody` | The n-body simulation of five bodies, 20,000,000 steps, in floating point: structs, arrays, arithmetic, `sqrt`. |
| `sort` | A merge sort with an insertion-sort cutoff, of 12,000,000 ints. The source passes it a compare procedure; at `-O2` the optimiser inlines that compare on both sides, so neither makes an indirect call. |
| `table` | 4,800,000 inserts into a hash table, then 4,800,000 lookups, about half of which find their key: open addressing, FNV-1a hashing. |
| `strings` | 12,000,000 appends of `item N\n` to a string builder. |
| `files` | Writes 256 MiB to a file in 64 KiB chunks, reads it back in 64 KiB chunks adding up its bytes, and deletes it. |

The C half of `nbody`, `sort` and `table` copies what Basic does: the algorithm, the data layout (`table`'s header is the same 48 bytes as Basic's `Table`'s), and the information the compiler is given (counts known when compiling, on both sides). They measure the code Rig generates for the same program.

`strings` is not like that. Its Rig side uses Basic's `String_Builder`; its C side is the usual C way, a buffer that doubles with `realloc` and `snprintf` to format. The bytes they produce are the same, but the programs are not copies: the row compares a library with an idiom.

`files` makes on each host the system calls Basic makes there: `CreateFileW`, `WriteFile` and `ReadFile` on Windows, `fopen`, `fwrite` and `fread` on Linux. What it reads back comes from the system's cache, not the disk, so it measures Rig's file layer over the system's, and not the disk.

## The table

```
             build (ms)        run (ms, mean ± sd)                   Rig / C
pair       rig     c        rig           rig -nbc      c            run   -nbc  build
```

- **build, rig and c**: the mean time to build the Rig program and the C one. The two are not like for like: rig always writes debug information (spec 10.7), where the C side is compiled without `-g`, and the C side starts four processes, a shell and clang for the compile and a shell and the linker for the link, where the Rig side starts three: a shell, rig, and the linker rig starts.
- **run**: the mean time, in milliseconds, of a run of the Rig program, of the one built with `--no-bounds-checks`, and of the C one, each with its spread: the population standard deviation as a percentage of the mean.
- **Rig / C**: the ratios, Rig's over C's: of the runs, of the `-nbc` runs, and of the builds. Below 1 means Rig is faster, above 1 slower.

When a program prints a line `time MILLISECONDS` of its own, the time of its hot loop, the table gets a column for the mean of those too. None of the five does yet.

## How far to trust it

- A run is timed from outside, as a whole process started through the system's shell (`cmd.exe` or `sh`), by the system's monotonic clock (`QueryPerformanceCounter` on Windows, `clock_gettime`'s `CLOCK_MONOTONIC` on Linux), which setting the time of day doesn't move. A time holds the shell's start-up and the program's, the same on both sides. At about a second that pulls a ratio toward 1 by roughly 1 to 3%, and more for a shorter program.
- A laptop throttles as it heats, and shares its power; the rounds, and their changing order, are there to spread that evenly, not to remove it.
- WSL is a virtual machine; its timings are not those of Linux on the machine itself.
- The spreads in the two runs below differ. Under Windows they range from 1.7% to 16.6%; the highest of each pair are `files` 16.6% (C), `strings` 12.1% (Rig with `-nbc`), `nbody` 9.4% (Rig) and `table` 7.6% (C), while `sort`'s are 1.7 to 2.7%. Under WSL they range from 0.4% to 10.4%: `files`' Rig run is 10.4% and `strings`' Rig run 6.4%, and every other is 3.7% or less. Earlier runs, not kept, showed `sort` under WSL much noisier, with spreads of 37 to 48%, plausibly from first-touch page faults on its 144 MB.
- Part of a ratio may not come from code generation. Rig's optimised code is marked as knowing none of the C library's functions, as clang's `-fno-builtin` does (spec 10.2), and Basic's `sqrt` is a call into C; clang keeps its library builtins, so `sqrt` in `nbody` can be one instruction, and a loop that zeroes bytes can become a `memset`.
- Treat a difference of a few percent, and a ratio next to a spread of the same size, as nothing. Run it again, with more `--runs`.

`bench_test`, in the test runner, runs `rig check` on every `bench/*.rig`, which type-checks it and builds and runs nothing, and then `rig test bench/bench.rig`, which builds the driver's own `#test`s and runs them. The C halves are not checked. Nothing is run or timed in CI.

## One run from each host

Both on the same laptop, each after a fresh build of rig, with `--runs` unset (5). They were made by an earlier driver, which timed by the wall clock (Basic's `Timer`) and ran each round in the same order, `rig`, `rig-nbc`, `c`. In both, `nbody` ran slower without bounds checks than with them, and `sort` was about twice C's time; `strings` ran faster than C's.

Windows 11, Intel Core i7-13850HX, `rig 0.6.0 (03a060948e58 2026-12-18) LLVM 23.1.5`:

```
             build (ms)        run (ms, mean ± sd)                   Rig / C
pair       rig     c        rig           rig -nbc      c            run   -nbc  build
files      383     169       263 ± 9.9%    266 ± 6.6%    260 ± 16.6%  1.01  1.02  2.27
nbody      337     162      1189 ± 9.4%   1460 ± 6.5%   1131 ± 8.9%   1.05  1.29  2.08
sort       339     146      1947 ± 2.7%   1726 ± 2.2%   1024 ± 1.7%   1.90  1.69  2.33
strings    332     137       704 ± 4.6%    662 ± 12.1%  1002 ± 7.5%   0.70  0.66  2.42
table      366     159       944 ± 3.9%    915 ± 5.9%    797 ± 7.6%   1.19  1.15  2.30
```

Linux under WSL2, Ubuntu 25.04, Intel Core i7-13850HX, `rig 0.6.0 (03a060948e58 2026-12-18) LLVM 23.1.5`:

```
             build (ms)        run (ms, mean ± sd)                   Rig / C
pair       rig     c        rig           rig -nbc      c            run   -nbc  build
files      188     27        144 ± 10.4%   137 ± 0.5%    136 ± 0.4%   1.06  1.01  6.88
nbody      179     33        668 ± 1.6%    798 ± 1.0%    637 ± 1.1%   1.05  1.25  5.36
sort       189     31       1295 ± 0.7%   1101 ± 0.7%    637 ± 1.5%   2.03  1.73  6.18
strings    176     21        439 ± 6.4%    419 ± 3.7%    572 ± 2.3%   0.77  0.73  8.48
table      201     31        688 ± 3.3%    684 ± 3.6%    705 ± 3.3%   0.98  0.97  6.45
```
