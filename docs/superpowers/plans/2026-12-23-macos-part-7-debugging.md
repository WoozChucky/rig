# macOS Part 7: Debug Information and Debugging Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A program `rig build` makes on macOS can be debugged with `lldb` and VS Code as one is with gdb on Linux, its debug information in a `.dSYM` beside it, and the debugger tests run on macOS.

**Architecture:** The LLVM backend writes DWARF 4 on macOS, and gives an aggregate constant's data a symbol there. After linking, rig runs Apple's `dsymutil` through `xcrun`, which writes `PROGRAM.dSYM` beside the program. The test runner's debugger on macOS is `lldb`, with a `NAME.lldb` script and `NAME.lldb.expect` beside each `.gdb` and `.cdb` pair.

**Tech Stack:** C++ (Rig's compiler), LLVM 23.1.5, Apple's Command Line Tools (`dsymutil`, `lldb`), Node (the VS Code extension's checks).

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, part 7; `docs/rig-spec.md` sections 10.1, 10.6 and 10.7.

## Global Constraints

- Windows and Linux are unchanged: CodeView and a PDB on Windows, DWARF 5 inside the program on Linux.
- macOS writes **DWARF 4**: Xcode 15.3's `lldb` (lldb-1500) refuses DWARF 5; that one and lldb-2100 both read version 4.
- `dsymutil` is Apple's, run as `xcrun dsymutil`. The Command Line Tools are required on macOS already, and LLVM's is 101 MB.
- Every `.lldb.expect` holds under both lldb-1500 and lldb-2100 (choose with `DEVELOPER_DIR`).
- An expectation never pins an address, a process id, a breakpoint's `N.M` number, or text of `dyld`'s.
- No task or part numbers, and no design or milestone references, in code, comments or commit messages.
- LF line endings. Suites run on Windows and an Apple Silicon Mac.

## What was measured

With Rig programs under `lldb --batch` on an Apple Silicon Mac:

- Breakpoints by line and by name, `bt`, `next`, `finish`, `frame variable`, and `expression` on locals, parameters, structs, views, unions, generics (`pick(T = int)`) and module types (`shapes::Color`) work.
- `NAME`, `ORIGIN` and `PRIMES` in `constants.rig` (a string, struct or array constant) are missing: their data is `private`, so it has no symbol, and the linker's debug map places variables by symbol.
- `lldb` stops a script at the first command that fails, unless `interpreter.stop-command-source-on-error` is false.
- `breakpoint set --name make` also finds system libraries' `make`; `--shlib PROGRAM` keeps it to the program.
- A struct named `Rect` prints as `summary string parsing error`: `lldb` has its own summary for the old system type of that name.
- With macOS's developer mode off, `lldb` can't start a program without someone at the screen, and may wait for them.
- `dsymutil` takes about 20 ms on a small program. The `.dSYM` has the program's UUID.

## Review Focus

- **A second build to the same name:** the old `.dSYM` is replaced, and its UUID is the new program's. (Task 2)
- **A program whose path has a space, or starts with `-`:** `dsymutil` gets it as one path, not options. (Task 2)
- **`.build` deleted after the build:** breakpoints and variables still work, from the `.dSYM` alone. (Task 2)
- **Developer mode off:** `bin/run-tests` skips the debugger tests at once and says why; it never waits. (Task 3)
- **Two workspaces, one named `game` and one `game.dSYM`:** refused before either is written, as a PDB clash is on Windows. (Task 2)

---

### Task 1: Debug information `lldb` reads

**Files:**
- Modify: `src/llvm_backend.cpp` (the module flags, ~850; the constants' globals, ~2469-2483)
- Test: `tests/unit/test_llvm.cpp` (~1336, and the tests of constants' globals)

**Interfaces:**
- Produces: on `TARGET_MACOS_ARM64`, the flag `"Dwarf Version"` 4, and internal linkage for the global of a constant the debug information describes.

- [ ] **Step 1: Write the failing tests.** In the compile unit test, split the `else`: macOS expects `!"Dwarf Version", i32 4}`, Linux `i32 5}`. Add `TEST(a_constant_the_debugger_shows_has_a_symbol_on_macos)`: for `ORIGIN :: Point.{1, 2};` used by `main`, macOS's text has the constant's global as `internal`, Linux's and Windows' as `private`.
- [ ] **Step 2: Run them.** `bin/unit-tests llvm`. Expected: both fail on every host that has the macOS target built.
- [ ] **Step 3: Implement.** Choose the version by `b->target`. Give internal linkage only to a constant's global that has a debug variable; string literals and other data stay private.
- [ ] **Step 4: Run them.** Expected: PASS. Then on the Mac, `target variable ORIGIN` on a build of `tests/debug/constants.rig` prints `(Point) ORIGIN = (x = `, under both versions of lldb.
- [ ] **Step 5: Commit.** `Debug information on macOS is DWARF 4, with constants a debugger finds`

### Task 2: `PROGRAM.dSYM` beside the program

**Files:**
- Modify: `src/link.h`, `src/link.cpp` (beside `link_pdb_path`), `src/link_macos.cpp`, `src/driver.cpp` (`Written_Kind` ~1072, `written_kind_name`, `program_writes`, the clash message ~1306)
- Test: `tests/unit/test_link.cpp`, `tests/unit/test_driver.cpp`, `tests/build/workspace_dsym_clash/`, `tests/libraries/debug_symbols_macos/`

**Interfaces:**
- Produces: `String link_dsym_path(Arena *a, String output)`, the program's whole name with `.dSYM` added (`hello.dSYM`, `a.b.dSYM`); `WRITTEN_DSYM`, called `"dSYM"` in messages; in `src/link_macos.cpp`, `static bool write_dsym(Arena *a, String program, String *error)`.

- [ ] **Step 1: Write the failing unit tests.** `link_dsym_path` for `hello`, `out/a.b` and `-x`. `program_writes` for macOS lists the program, then `{WRITTEN_DSYM, "out/game.dSYM"}`, then copies and the object; Linux's list has none.
- [ ] **Step 2: Write the failing end-to-end tests.** A build on macOS leaves `NAME.dSYM/Contents/Resources/DWARF/NAME`; building again after a change leaves one whose UUID is the program's (`xcrun dwarfdump --uuid`); one build is to `out dir/-x`. The clash case expects `rig: error:` naming both workspaces, with neither file written.
- [ ] **Step 3: Run them.** Expected: FAIL, no `.dSYM`.
- [ ] **Step 4: Implement `write_dsym`.** Run `xcrun dsymutil PROGRAM -o PROGRAM.dSYM` through the same call as `xcrun` is made with now, the program's path made absolute, so that it never starts with `-`. Call it at the end of `link_executable`. When it can't run or fails, the build fails with `rig: error: couldn't write 'PROGRAM.dSYM': ` and what it said.
- [ ] **Step 5: Run them.** Expected: PASS. By hand on the Mac: delete `.build`, then stop at a line and print a local.
- [ ] **Step 6: Run both suites on both systems.** A test that lists a directory's files may need the `.dSYM` on macOS; nothing else may change.
- [ ] **Step 7: Commit.** `rig build writes a .dSYM beside the program on macOS`

### Task 3: The runner's debugger on macOS

**Files:**
- Modify: `tests/runner.cpp` (header ~841-908; `DEBUGGER` ~1004; `debugger_command` ~16896; `run_under_debugger` ~16955), `CONTRIBUTING.md`
- Create: `tests/debug/lines.lldb`, `tests/debug/lines.lldb.expect`

**Interfaces:**
- Consumes: Tasks 1 and 2's programs.
- Produces: `DEBUGGER` is `"lldb"` on macOS; `static String debugger_unavailable(Arena *a)`, `{}` when the host's debugger can start programs, otherwise the reason, asked once for the whole run.

- [ ] **Step 1: Write `lines.lldb` and its expectations** for what `lines.gdb` checks: the stops at lines 19, 10 and 14 with their source lines, `a = 2`, `b = 3`, the two frames of the backtrace, and the step to `return s;`.
- [ ] **Step 2: Run it.** `bin/run-tests --only tests/debug/lines` on the Mac. Expected: SKIP `no gdb`, which shows the runner doesn't use `lldb` yet.
- [ ] **Step 3: Implement.** The command: `xcrun lldb --batch --no-lldbinit -O "settings set interpreter.stop-command-source-on-error false" -s SCRIPT PROGRAM`. `debugger_unavailable` runs `DevToolsSecurity -status`; when it says disabled, the reason is `macOS's developer mode is off (sudo DevToolsSecurity -enable)`. As with a missing debugger, that is a SKIP, or a failure when `RIG_DEBUGGER_TESTS` is `required`.
- [ ] **Step 4: Run it** with each `DEVELOPER_DIR`. Expected: PASS twice. Change one expectation and see it fail, then restore it.
- [ ] **Step 5: Document** in the runner's header and `CONTRIBUTING.md`: the command, developer mode, `--shlib`, and that a script goes on past a failed command.
- [ ] **Step 6: Commit.** `The debugger tests run under lldb on macOS`

### Task 4: The other debugger tests under `lldb`

**Files:**
- Create: `NAME.lldb` and `NAME.lldb.expect` for the other 30 programs of `tests/debug`; `tests/libraries/debug_frames/debug.lldb` and `.expect`; `tests/projects/via_dependencies/tests/uses_json.lldb` and `.expect`
- Modify: `tests/macos-pending`, only if a test needs something of `rig bindings` or raylib

**Interfaces:**
- Consumes: Task 3's command.

- [ ] **Step 1: Write the scripts.** Each checks what its `.gdb` does, in lldb's words: `break X` is `breakpoint set --shlib PROGRAM --name "X"`, or `--file F --line N`; `info args` is `frame variable --no-locals`; `info locals` is `frame variable --no-args`; `print` is `expression --`; `whatis` and `ptype` of a variable are `frame variable -T`; `ptype TYPE` is `type lookup TYPE`; a list of functions is `image lookup --regex --name`.
- [ ] **Step 2: Write each expectation from the program's source**, then compare it with what `lldb` prints. A difference is either lldb's own way, which the script says in a comment, or a defect in Rig's debug information, which gets a failing unit test and a fix in `src/llvm_backend.cpp`. A wrong value is never written down as expected.
- [ ] **Step 3: Look closely at `switch`**, where `frame variable` shows `m` as `0xfffffffffffffff0` at line 23: find out whether `m` was set by then.
- [ ] **Step 4: Run all of them** under both versions of lldb. Expected: PASS, none skipped. `bindings_program` and raylib's `colors` stay as they are.
- [ ] **Step 5: Commit.** `Every debugger test has an lldb script`

### Task 5: VS Code

**Files:**
- Modify: `editors/vscode/debug.js` (`debugConfiguration` ~131), `editors/vscode/README.md` (~124-136)
- Test: `editors/vscode/test/check.js` (~2966)

- [ ] **Step 1: Write the failing check**, `programPath and debugConfiguration for darwin`: `type: 'cppdbg'`, `MIMode: 'lldb'`, `externalConsole: false`, and no `setupCommands`, since `-enable-pretty-printing` is gdb's.
- [ ] **Step 2: Run it** as CI's `vscode` job does. Expected: FAIL, `gdb`.
- [ ] **Step 3: Implement**, and say in the README where macOS keeps the debug information.
- [ ] **Step 4: Run it.** Expected: PASS. A real session in VS Code on a Mac is checked by hand; until someone has, the pull request says so.
- [ ] **Step 5: Commit.** `The VS Code extension debugs with lldb on macOS`

### Task 6: The specification, the site and CI

**Files:**
- Modify: `docs/rig-spec.md` (line 34; 10.1, what a build and a workspace write; 10.6, macOS's commands; 10.7), `README.md`, `CONTRIBUTING.md`, `site/features.md`, `site/index.md`, `.github/workflows/ci.yml` (the `macos` job)

- [ ] **Step 1: Specify.** DWARF 4 on macOS and why; the `.dSYM`, its name and what fails when it can't be written; the `dsymutil` command; what `lldb` does with namespaces, generics and constants, from Task 4's scripts; no MD5 checksums, which DWARF 4's line table can't hold; `Rect`.
- [ ] **Step 2: Correct** every "a PDB on Windows, DWARF on Linux" to name macOS too.
- [ ] **Step 3: CI.** Before the end-to-end tests, the `macos` job runs `sudo DevToolsSecurity -enable`, and sets `RIG_DEBUGGER_TESTS: required`.
- [ ] **Step 4: Run both suites** on Windows and the Mac, and the debugger tests under both versions of lldb.
- [ ] **Step 5: Commit.** `The specification and CI cover debugging on macOS`

Then one review of the whole branch, one pass of fixes, and a pull request into `milestone/macos`.
