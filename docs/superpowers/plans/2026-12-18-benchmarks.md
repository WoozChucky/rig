# Benchmarks Implementation Plan

**Goal:** `rig build --optimize`, and a `bench/` suite that builds, runs, checks and times five Rig/C pairs on Windows and Linux, printing a table (issue #174).

**Architecture:** `--optimize` is threaded through `src/driver.cpp` to the `emit_and_link` path a workspace's `optimize` already uses. The suite is a Rig program, `bench/bench.rig`, that drives `rig` and the pinned clang through Basic's `run_command_with_output`, times them with `Timer`, and prints the table. The C side links exactly as a Rig program does, with rig's own linker and runtime files, so both link against the same C runtime.

**Tech Stack:** C++ (the compiler and `tests/runner.cpp`), Rig (the driver and the Rig halves), C (the C halves), the pinned LLVM 23 clang in `deps/`.

**Spec:** `docs/superpowers/specs/2026-12-18-benchmarks-design.md`

## Global Constraints

- No AI attribution anywhere: no `Co-Authored-By` trailer, no "Generated with", no mention of Claude or AI in commits, files or comments.
- Build on Windows with `cmd /c build.bat` from the repo root; tests are `bin\unit-tests.exe` and `bin\run-tests.exe` (`--only NAME` runs only the tests whose name contains NAME).
- Linux runs happen in WSL Ubuntu's `~/rig`, never under `/mnt/c`: commit on Windows first, then in `~/rig`: `git fetch /mnt/c/dev/personal/rig bench && git checkout -B bench FETCH_HEAD && ./build.sh`. Never commit or push from `~/rig`. Run WSL commands through PowerShell (`wsl -d Ubuntu -- bash -lc '...'`); Git Bash mangles `/mnt` paths.
- Known Windows failures, not caused by this work (this machine has no system C headers): unit `read_system_types`, `read_system_function_redeclared`; run-tests "a C object built with the Windows SDK's headers shares printf and its options with the program", "a static library holding that object shares them too", `tests/bindings/system_types`. Linux has no known failures.
- `--optimize` combines with every `rig build` option; `rig test` takes it; a build program refuses it with exactly `rig: error: --optimize can't be used with a build program; its build options set optimize`, status 2, before any top-level `#run` runs. Refusal order: `-o`, `--no-bounds-checks`, `--optimize`, `--link`, `--dynamic`.
- The C half of a pair does the same work the same way as the Rig half, mirroring Basic's algorithm, not libc's. The one stated exception is `strings`.
- Every pair's three executables print the same standard output, ignoring `\r` and any line starting with `time `.
- Each pair's parameters are fixed in its source, sized so the C version runs for roughly one second on a desktop machine.
- The C sources include no headers: each declares the few C library and system functions it calls. (This machine has no system C headers, and declaring them keeps both hosts the same.)
- Build outputs go to `bench/.out/` (git-ignored).

## Review Focus

- **Running the driver from somewhere other than the repo root:** a clear error naming what it looked for, not a crash or a confusing build failure. Test in Task 2.
- **A pair whose Rig and C outputs differ:** `MISMATCH` with the first differing line, no ratios, exit 1, and the driver carries on with the next pair. Test in Task 2.
- **Bounds-check failures in the `-nbc`-less Rig build:** a Rig half that indexes past the end must fail its run, not be timed. A non-zero exit is reported for that pair. Test in Task 2.
- **A missing compiler** (no `deps/`, or `--rig` naming no file): an error naming the path looked for, before anything is built. Test in Task 2.
- **`--optimize` given twice, or to `rig check`:** usage error, status 2, as `--no-bounds-checks` is. Test in Task 1.

---

### Task 1: `rig build --optimize`

**Files:**
- Modify: `src/driver.cpp` (`command_build`, `command_test`, `build_steps`, `build_executable`, the test program's build in `test_steps`, the usage text and the header comments that list the options)
- Modify: `tests/runner.cpp` (usage constants near lines 5744 and 9522, the command-line cases near 5766, `build_program_options_test` near 4249, new fixed tests)
- Create: `tests/test/optimize/` (`args`, `main.rig`, `expected.out`, `expected.built` as in `tests/test/no_bounds_checks/`)
- Modify: `docs/rig-spec.md` (10.1 synopsis and a bullet after `--no-bounds-checks`; 7.9's refusal list; every place in 7.9, 10.2 and 10.7 that says a file's build is never optimised; the table of messages), `CONTRIBUTING.md`, `site/features.md`, and `modules/Basic/README.md`/`modules/Preload/README.md` only where they list `rig build`'s options

**Interfaces:**
- Produces: `rig build FILE.rig --optimize` and `rig test TARGET --optimize`. Usage lines become:
  - `usage: rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--optimize] [--quiet] [--link FILE]... [--dynamic NAME]...`
  - `       rig test FILE.rig|DIR [FILTER] [--no-bounds-checks] [--optimize] [--link FILE]... [--dynamic NAME]...`

- [ ] **Step 1: Write the failing tests** in `tests/runner.cpp`:
  - The usage constants and every expected usage text get `[--optimize]` as above.
  - Command-line cases: `{"--optimize twice", {"build", "tests/run/hello.rig", "--optimize", "--optimize"}, 2, usage}`, `{"rig check with --optimize", {"check", "--optimize", "tests/run/hello.rig"}, 2, "usage: "}`, and `rig test` with `--optimize` twice, status 2 with the usage.
  - `build_program_options_test` gains an `optimize` parameter; new fixed tests: "rig build refuses --optimize with a build program" (stderr exactly the message in Global Constraints, status 2, no `#run` output), and "rig build refuses --optimize and --link with a build program, saying --optimize's alone".
  - "rig build --optimize optimises a file's program": build `tests/run/hello.rig --optimize` into `.build/tests/optimize-flag/`; the report has an `optimising` line; the program's output equals `tests/run/hello.out`. A second build without the flag has no `optimising` line.
  - "--optimize with --no-bounds-checks": `tests/build/options/past_the_end.rig` built with both runs past its index without a bounds-check failure, as the workspace optimised with `bounds_checks = false` does in `checked_workspace_test`.
  - `tests/test/optimize/`: `args` is `main.rig --optimize`; one passing `#test`; expected output as `tests/test/pass`'s.

- [ ] **Step 2: Run them to see them fail**

  Run: `cmd /c build.bat && bin\run-tests.exe --only optimi`
  Expected: the new cases FAIL (unknown option, usage text differs).

- [ ] **Step 3: Implement.** Parse `--optimize` in `command_build` and `command_test` the way `--no-bounds-checks` is parsed (twice is a usage error). Pass an `optimize` flag through `build_steps` to `build_executable` and the test program's build, replacing the hard-coded `false` (`src/driver.cpp:1039`). In `build_steps`, refuse it for a build program in the order given in Global Constraints. Update the comments that describe the command lines and the refusal order, and the usage text.

- [ ] **Step 4: Run the tests**

  Run: `bin\unit-tests.exe` and `bin\run-tests.exe`
  Expected: only the known Windows failures from Global Constraints.

- [ ] **Step 5: Update the documentation** listed under Files. The spec's 10.1 bullet: `--optimize` builds the program through LLVM's `default<O2>` pipeline, as a workspace with `optimize` is (section 7.9), and the report gets its `optimising` line; `#run` code is unaffected.

- [ ] **Step 6: Linux.** Commit, then in WSL `~/rig` build and run both suites. Expected: no failures.

- [ ] **Step 7: Commit** — `git commit -m "rig build --optimize"` (fix-ups as separate commits if Linux needed changes).

---

### Task 2: The driver and the nbody pair

**Files:**
- Create: `bench/bench.rig`, `bench/nbody.rig`, `bench/nbody.c`
- Modify: `.gitignore` (add `/bench/.out/`)
- Modify: `tests/runner.cpp` (a `bench_test` beside `examples_test`)

**Interfaces:**
- Consumes: `rig build --optimize` (Task 1).
- Produces: the pair convention later tasks follow — `bench/NAME.rig` and `bench/NAME.c`, each printing the same result lines and optionally one `time <milliseconds>` line; C sources declare their own prototypes and include no headers.

Driver behaviour (all in `bench/bench.rig`):
- Command line: `bench [FILTER] [--runs N] [--rig PATH]`. Anything else, `--runs` below 1, or a second filter: usage on stderr, exit 2.
- Must run from the repo root: if `bench/bench.rig` isn't there, `bench: error: run me from the repository's root; there's no bench/bench.rig here`, exit 2.
- Tools: rig is `--rig PATH` or `bin/rig.exe`/`bin/rig`; clang is `deps/llvm-windows/bin/clang++.exe` (with `-x c`) or `deps/llvm-linux/bin/clang`. The linker and runtime files are the ones rig uses beside itself: on Windows `lld-link.exe`, `rig_runtime.lib`, `ucrtbase.lib`, `kernel32.lib`, with `/ENTRY:mainCRTStartup`; on Linux `ld.lld` and `rig_runtime.o` against glibc. Copy rig's link lines from `src/link.cpp` (Windows and Linux command builders) exactly, with the C object in place of rig's. A missing file: `bench: error: can't find PATH`, exit 1, before anything is built.
- Pairs: every `bench/NAME.rig` except `bench.rig` that has a `bench/NAME.c`, in name order, filtered by substring.
- Per pair: build `NAME-rig` (`--optimize --quiet -o bench/.out/NAME-rig`), `NAME-rig-nbc` (plus `--no-bounds-checks`), and `NAME-c` (`clang -c -O2` to `bench/.out/NAME-c.obj`/`.o`, then link). Each build is run 3 times and its mean recorded; the C build time is compile plus link. Then each executable runs once untimed and `--runs` times timed, from outside, whole process.
- Agreement: compare the three outputs with `\r` removed and lines starting with `time ` dropped. First difference → the pair's row says `MISMATCH: <line from rig> / <line from c>`.
- A failed build or a non-zero exit → the pair's row says what failed (`rig build failed`, `NAME-c exited 3`, …), with the command's output printed above the table.
- Table: as in the spec's sketch. Build ms as integers; run ms as `mean ± sd%` with the sd to one decimal; ratios to two decimals; an extra `hot (ms)` column for rig, rig -nbc and c when any pair printed a `time` line.
- Exit status 1 if any pair failed or mismatched, else 0.

- [ ] **Step 1: Write the failing tests.** In `bench/bench.rig`, `#test` procedures (`#import "Testing";`) for its pure parts:
  - `test_normalize_output`: `"a\r\ntime 12.5\nb\n"` normalizes to `"a\nb\n"`.
  - `test_first_difference`: `"a\nb\n"` vs `"a\nc\n"` gives `"b"`, `"c"`; equal texts give no difference.
  - `test_mean_and_spread`: `[100, 110, 90]` → mean 100, sd% 8.2 (sample sd, rounded to one decimal).
  - `test_ratio_text`: 1020 over 985 → `"1.04"`.
  - `test_parse_arguments`: `["nb", "--runs", "3"]` → filter `nb`, runs 3; `["--runs", "0"]` and `["a", "b"]` → usage error.
  
  In `tests/runner.cpp`, `bench_test`: `RIG check bench/NAME.rig` for every `.rig` in `bench/`, as `examples_test` does for `examples/`, then `RIG test bench/bench.rig` must exit 0. Register it as "bench/'s programs check" next to "examples/'s programs check".

- [ ] **Step 2: Run them to see them fail**

  Run: `bin\rig.exe test bench\bench.rig`
  Expected: errors (procedures not defined).

- [ ] **Step 3: Implement the driver**, then `nbody.rig` and `nbody.c`: the classic five-body simulation (Sun, Jupiter, Saturn, Uranus, Neptune; offset momentum; fixed `dt = 0.01`), printing the energy before and after, each on its own line to 9 decimals. If Rig's printing can't match `printf("%.9f")` exactly, both print `round(energy * 1e9)` as an integer instead. Tune the step count to about a second of C run time on this machine.

- [ ] **Step 4: Run it**

  Run: `bin\rig.exe test bench\bench.rig`, then `bin\rig.exe build bench\bench.rig -o bench\.out\bench && bench\.out\bench.exe`
  Expected: tests pass; a table with one `nbody` row, no `MISMATCH`, exit 0.

- [ ] **Step 5: Check the failure paths by hand** (Review Focus): run the driver from `bench\` (error, exit 2); `--rig nowhere` (error naming `nowhere`, exit 1); temporarily change one printed digit in `nbody.c` (row says `MISMATCH`, exit 1); temporarily index past an array's end in `nbody.rig` (the `rig` build's run is reported as failing, `rig -nbc` isn't timed as a success either if it crashes). Revert the temporary changes.

- [ ] **Step 6: Run the runner's new test** — `cmd /c build.bat && bin\run-tests.exe --only bench` — PASS.

- [ ] **Step 7: Linux.** Commit, then in WSL `~/rig`: build, `rig test bench/bench.rig`, build and run the driver. Expected: tests pass, `nbody` row with no `MISMATCH`.

- [ ] **Step 8: Commit** — `git commit -m "Benchmarks: the driver and nbody"`.

---

### Task 3: The sort and table pairs

**Files:**
- Create: `bench/sort.rig`, `bench/sort.c`, `bench/table.rig`, `bench/table.c`

**Interfaces:**
- Consumes: the pair convention (Task 2).

Shared input: a 64-bit LCG, `x = x * 6364136223846793005 + 1442695040888963407` with wrapping arithmetic, seed `42`, each value `(x >> 33)` as a non-negative int. Both halves generate identical sequences (check Rig's unsigned arithmetic wraps; if it is checked, use the spec's wrapping form).

- **sort:** fill a million ints from the LCG; Rig calls Basic's `sort(items, less_int)`; C is a hand copy of `modules/Basic/sort.rig`'s `sort`, `sort_by_merging` and `sort_by_insertion` (same insertion cutoff, same scratch allocation, compare through a function pointer). Print the count, the first and last values, and a checksum `sum of items[i] * (i + 1)` with wrapping u64 arithmetic.
- **table:** insert N keys from the LCG with value `i`, then look up N keys from a second LCG run seeded `7`. Rig uses `Table(int, int)` with `table_set`/`table_find`; C is a hand copy of `modules/Basic/table.rig`: the same `hash` for an `int` key (whatever `hash`'s `#modify` picks for `int`, `hash_bytes` over its 8 bytes or otherwise), the same probing, load factor and growth. Print the table's count, the hits, and the sum of values found (wrapping u64).

- [ ] **Step 1:** Write both pairs; tune N to about a second of C run time each.
- [ ] **Step 2:** Run `bin\rig.exe build bench\bench.rig -o bench\.out\bench && bench\.out\bench.exe sort` and `... table`. Expected: rows with no `MISMATCH`, exit 0.
- [ ] **Step 3:** Run `bin\run-tests.exe --only bench`. Expected: PASS.
- [ ] **Step 4:** Linux, as in Task 2 Step 7, for `sort` and `table`.
- [ ] **Step 5: Commit** — `git commit -m "Benchmarks: sort and table"`.

---

### Task 4: The strings and files pairs

**Files:**
- Create: `bench/strings.rig`, `bench/strings.c`, `bench/files.rig`, `bench/files.c`

**Interfaces:**
- Consumes: the pair convention (Task 2).

- **strings:** for `i` from 0 to N, append `"item "`, `i` in decimal, and `"\n"`. Rig uses `String_Builder` (`builder_init`, Basic's print-to-builder or append procedures, `builder_to_string`); C uses a buffer that doubles with `realloc`, appending text with `memcpy` and numbers with `snprintf` into a small stack buffer. Print the length and an FNV-1a 64-bit hash of the result. This pair is the stated exception to "same algorithm".
- **files:** write `bench/.out/files.data` of 256 MiB in 64 KiB chunks (chunk `k` filled with byte `k & 255`), close it, read it back in 64 KiB chunks, checksum (sum of bytes, wrapping u64), delete it. Rig uses `file_open`, `file_write`, `file_read`, `file_close`, `delete_file`. C makes the same system calls Basic makes on each host: read `modules/Basic/file.rig` and mirror its Windows (`CreateFileW`, `WriteFile`, `ReadFile`, `CloseHandle`, `DeleteFileW`) and Linux (`fopen`, `fwrite`, `fread`, `fclose`, `remove`) paths, with the same open flags and modes, using `#ifdef _WIN32`. Print the bytes read and the checksum.

- [ ] **Step 1:** Write both pairs; tune `strings`' N to about a second of C run time. Keep `files` at 256 MiB.
- [ ] **Step 2:** Run the driver for `strings` and `files`. Expected: rows with no `MISMATCH`, exit 0, and no `files.data` left behind.
- [ ] **Step 3:** Run `bin\run-tests.exe --only bench`. Expected: PASS.
- [ ] **Step 4:** Linux, as in Task 2 Step 7, for `strings` and `files`.
- [ ] **Step 5: Commit** — `git commit -m "Benchmarks: strings and files"`.

---

### Task 5: README and one run from each host

**Files:**
- Create: `bench/README.md`
- Modify: `README.md` and `CONTRIBUTING.md` (one line each pointing at `bench/`)

- [ ] **Step 1:** Run the whole suite on Windows (`bench\.out\bench.exe`) and in WSL `~/rig` (`bench/.out/bench`), each after a fresh build of rig. Expected: five rows each, no `MISMATCH`, exit 0.
- [ ] **Step 2:** Write `bench/README.md`: what the suite is for (issue #174); how to build and run it, with the options; what each pair does and what its row measures (`files` measures Rig's file layer over the system's, from cache; `strings` compares Basic's builder with C's usual way); what each column means and that ratios are Rig over C (below 1 means Rig is faster); how far to trust it (whole-process timing includes start-up and the shell; laptops throttle; WSL is a VM); that `bench_test` keeps the programs compiling but nothing is timed in CI. End with both runs' tables, each headed with the host, CPU and the rig commit (`rig version`).
- [ ] **Step 3: Commit** — `git commit -m "Benchmarks: README and a run from each host"`.
