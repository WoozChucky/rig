# Basic: reading standard input — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Basic reads its program's standard input: all of it, a line at a time, or raw bytes, and says whether it is a terminal.

**Architecture:** A new `modules/Basic/input.rig` holds four public procedures over one module-scope buffer. Before each read from the system it flushes C's output streams. Linux reads descriptor 0 with `read`; Windows reads a pipe or file with `ReadFile` and a console with `ReadConsoleW`, converted to UTF-8 (Task 2).

**Tech Stack:** Rig (Basic module), Basic's C layer (`libc.rig`), the C++ test runner (`tests/runner.cpp`).

**Spec:** `docs/superpowers/specs/2026-12-19-basic-standard-input-design.md`

## Global Constraints

- Same results on Windows and Linux, compiled and interpreted: every `tests/run` program runs both ways automatically.
- Strings Basic gives are UTF-8; console input on Windows is converted from UTF-16. Piped bytes are never changed.
- Procedures that allocate take `allocator: Allocator = context.allocator, loc: Source_Code_Location = #caller_location` last and pass `loc` on (spec 7.10's rule for Basic).
- Basic's comment style: full sentences saying why, as in `file.rig` and `environment.rig`. New C bindings go in `libc.rig`'s per-system part, `c_` names, each with its comment.
- No AI attribution in commits, PRs or files.
- Linux runs: WSL Ubuntu `~/rig` (fetch the branch from the Windows repo), never `/mnt/c`.

## Review Focus

1. **A line longer than the buffer** (4096 bytes) must come back whole from `read_line`, not cut. Test: `basic_input_long_line` (Task 1).
2. **`\r\n` input** (a file saved on Windows, piped on Linux) must give lines without the `\r`; a `\r` not followed by `\n` is the line's own byte. Test: `basic_input_lines` (Task 1). Needs `.gitattributes` `-text` for `.in` files, or git turns the `\r\n` into `\n`.
3. **A prompt without a line feed** must be out before the program waits. Test: `basic_input_prompt` (Task 1), which writes past C's buffer after the read so a missing flush shows as wrong order.
4. **No standard input at all** (the runner's null device; a program run from a service): every reader gives the end, nothing blocks or fails. Test: `basic_input_none` (Task 1).
5. **A `#run` that reads standard input** reads rig's own. Under the runner that is the null device, so `read_all_input` gives `""` and `true`. Test: `basic_input_compile_time` (Task 1); the README says it.

---

### Task 1: `input.rig`, the pipe and file path, and the runner's `NAME.in`

**Files:**
- Create: `modules/Basic/input.rig`
- Modify: `modules/Basic/module.rig` (load `input.rig` after `print.rig`'s neighbours; it needs `libc.rig`, `allocators.rig`, `builder.rig`)
- Modify: `modules/Basic/libc.rig`: Linux part: `c_isatty :: (descriptor: s32) -> s32 #foreign libc "isatty";`. Windows part: `C_ERROR_BROKEN_PIPE :: 109;` (if not already a constant; `environment.rig` names 109 in a comment) and `c_get_console_mode :: (handle: *void, mode: *u32) -> s32 #foreign libc "GetConsoleMode";`
- Modify: `tests/runner.cpp`: `NAME.in` for tests/run (header comment lines 10–25 and 75–94, `run_test`, `interpreted_test`)
- Modify: `.gitattributes`: `tests/run/*.in -text`
- Modify: `modules/Basic/README.md`: new section `## Standard input (\`input.rig\`)` after Print
- Test: `tests/run/basic_input_all.rig/.in/.out`, `basic_input_lines.rig/.in/.out`, `basic_input_long_line.rig/.in/.out`, `basic_input_mixed.rig/.in/.out`, `basic_input_prompt.rig/.in/.out`, `basic_input_none.rig/.out`, `basic_input_compile_time.rig/.build.out/.out`

**Interfaces:**
- Produces (public, `input.rig`):
  - `read_all_input(allocator: Allocator = context.allocator, loc: Source_Code_Location = #caller_location) -> string, bool`
  - `read_line(allocator: Allocator = context.allocator, loc: Source_Code_Location = #caller_location) -> string, bool`
  - `read_input(buffer: []u8) -> int`
  - `input_is_terminal() -> bool`
- Produces (`#scope_module`, for Task 2): `read_from_system(into: *u8, count: int) -> int`: one system read of up to `count` bytes after `c_fflush(null)`: bytes read, 0 at the end, -1 on failure. Every reader fills the buffer through it alone.
- Runner: when `tests/run/NAME.in` exists, its bytes, as they are, are the program's stdin in both runs (`os_run_with_input`, compiled with `TIMEOUT`, interpreted with `INTERPRETED_TIMEOUT`, newlines of stdout/stderr normalised as `run_within` does). Without it, stdin stays the null device.

- [ ] **Step 1: Teach the runner `NAME.in`**

Read the file beside `.args` (`program_file(a, place, name, ".in")`). Run with `os_run_with_input` when it exists, else as now. Keep `run_with_input`'s normalising. Add the header comment lines saying so, beside `.args`'s. Add `tests/run/*.in -text` to `.gitattributes`.

- [ ] **Step 2: Write the failing tests**

Each program does `#import "Basic";`. Expected output exact:

`basic_input_all`: `.in` is the bytes `one\ntwo\r\ncafé 日本` (no final line feed). Program: `text, ok := read_all_input(); print("{} {} {}\n", text.count, ok, text == "one\ntwo\r\ncafé 日本"); free(text.data);` → `.out`: `21 true true`.

`basic_input_lines`: `.in` is `alpha\n\nbeta\r\ngam\rma\nlast`. Program loops `line, ok := read_line(); if !ok break; print("[{}]\n", line); free(line.data);` then prints `end`. → `[alpha]`, `[]`, `[beta]`, `[gam\rma]` (the `\r` byte inside), `[last]`, `end`. Then a second `read_line()` after the end prints `false`.

`basic_input_long_line`: `.in` is one line of 10000 `x` then `\n` then `y` (generate once, commit). Program prints each line's count: `10000`, `1`.

`basic_input_mixed`: `.in` is `first\nabcdefgh rest\n`. Program: `read_line()` → prints `[first]`; `buffer: [3]u8; n := read_input(buffer);` → prints `3 abc`; `rest, ok := read_all_input(); print("{} [{}]\n", rest.count, rest);` → `11 [defgh rest`, then `]` on the next line. Also `read_input` of an empty view → `0`.

`basic_input_prompt`: `.in` is `Ann\n`. Program: `print("Name: "); name, ok := read_line();` then a raw write past C's buffer: Linux `c_write(1, "[raw]\n".data, 6)`, Windows `c_write_file(c_get_std_handle(C_STD_OUTPUT_HANDLE), ...)` under `#if OS`; then `print("hello {}\n", name);`. → `.out`: `Name: [raw]\nhello Ann\n`. Without the flush the raw write would come first.

`basic_input_none` (no `.in`): prints `read_all_input`'s count and ok (`0 true`), `read_line`'s ok (`false`), `read_input` of a 4-byte buffer (`0`), `input_is_terminal()` (`false`).

`basic_input_compile_time`: a top-level `#run { s, ok := read_all_input(); print("compile time: {} {}\n", s.count, ok); }` and a `main` printing `run time`. → `.build.out`: `compile time: 0 true`; `.out`: `run time`.

- [ ] **Step 3: Run them to see them fail**

Run: `bin\run-tests.exe basic_input` (Windows; `bin/run-tests basic_input` in WSL)
Expected: each fails with `unknown identifier 'read_all_input'` (or the other names).

- [ ] **Step 4: Implement `input.rig`**

- Module-scope state: `input_buffer: [4096]u8; input_start := 0; input_end := 0;` (Network's `socket.rig` keeps module state the same way). The end is not sticky: each reader asks the system again, so a terminal user may type on after an end.
- `read_from_system`: `c_fflush(null)` first. Linux: `c_read(0, ...)`, again on `-1` with `C_EINTR`. Windows: `ReadFile` on `c_get_std_handle(C_STD_INPUT_HANDLE)`; failure with `C_ERROR_BROKEN_PIPE` is the end (0); a null or invalid handle is the end. At most `count` bytes, and at most 2^30 per `ReadFile`, as `file_read` splits.
- `read_input`: empty view → 0 without a system call; buffered bytes first, else one system read straight into the caller's buffer.
- `read_line`: gather into a heap `String_Builder` (as `run_command_with_output` does) up to `\n`, refilling across buffer ends; drop the `\n` and one `\r` just before it; copy into `allocator` with `loc`. End with nothing gathered → zeroed string, `false`; end with bytes → that line, `true`. Allocation failure or a system failure → zeroed, `false`.
- `read_all_input`: buffered bytes then reads to the end; `""` and `true` for none.
- `input_is_terminal`: Linux `c_isatty(0) != 0`; Windows `c_get_console_mode(handle, *mode) != 0`.

- [ ] **Step 5: Run the tests**

Run: `bin\run-tests.exe basic_input`, then the same in WSL.
Expected: every `tests/run/basic_input_*` and `interpreted tests/run/basic_input_*` passes on both.

- [ ] **Step 6: README**

Section `## Standard input (\`input.rig\`)`: what each procedure does, in the style of Files' entries; the flush; the shared buffer; that Basic doesn't read through C's `stdin`, so mixing with C's `scanf` may lose input to the other; that in a `#run` standard input is rig's own; that console input on Windows is UTF-8 (lands in Task 2: say so there).

- [ ] **Step 7: Full suite and commit**

Run: `build.bat && bin\unit-tests.exe && bin\run-tests.exe`, and in WSL `./build.sh && bin/unit-tests && bin/run-tests`.
Expected: all pass.

```bash
git add modules/Basic tests/run/basic_input_* tests/runner.cpp .gitattributes
git commit -m "Basic reads standard input: read_all_input, read_line, read_input"
```

### Task 2: The Windows console: UTF-8 and Ctrl+Z

**Files:**
- Modify: `modules/Basic/input.rig` (`read_from_system`'s Windows branch)
- Modify: `modules/Basic/libc.rig` Windows part: `c_read_console_w :: (handle: *void, buffer: *u16, count: u32, read: *u32, control: *void) -> s32 #foreign libc "ReadConsoleW";`
- Modify: `modules/Basic/README.md` (the console sentence)

**Interfaces:**
- Consumes: Task 1's `read_from_system(into: *u8, count: int) -> int`, the only place that changes.

- [ ] **Step 1: Implement the console branch**

When `c_get_console_mode` succeeds on the input handle, read UTF-16 with `c_read_console_w` (`control` null) into a module-scope `[1024]u16`, then convert with `c_wide_char_to_multi_byte(C_CP_UTF8, ...)` into the caller's bytes. A high surrogate ending a read is kept for the next one, not converted alone. A read whose first unit is 0x1A (Ctrl+Z typed at a line's start) is the end: give 0 and drop the rest of that read. `count` from the caller may be smaller than one read's UTF-8: read at most `count / 3` units so it always fits (count ≥ 3; a smaller request reads into `input_buffer` first). The console's `\r\n` stays as it is; `read_line` already drops the `\r`.

- [ ] **Step 2: Run the suite**

Run: `build.bat && bin\run-tests.exe basic_input`
Expected: all pass (the runner's pipes never reach this branch: it must not change them).

- [ ] **Step 3: Check the console by hand**

A program: `while true { line, ok := read_line(); if !ok break; print("{} bytes: {}\n", line.count, line); }`, built with `bin\rig.exe build`, run in Windows Terminal and in a classic `conhost` window. Type `café 日本` → `12 bytes: café 日本`; type an emoji (a surrogate pair) → its 4 bytes; Ctrl+Z then Enter → loop ends. Then `echo hi | prog` → `2 bytes: hi`. Note the results for the PR.

- [ ] **Step 4: Commit**

```bash
git add modules/Basic
git commit -m "Basic reads a Windows console's input as UTF-8"
```

### Task 3: PR

- [ ] **Step 1:** Full suites on Windows and WSL (Task 1 Step 7's commands). Expected: all pass.
- [ ] **Step 2:** Push the branch, open a PR in the repo's style (summary, What changes, Tests, the hand check's results), linking the design and noting the stream API as later work.
