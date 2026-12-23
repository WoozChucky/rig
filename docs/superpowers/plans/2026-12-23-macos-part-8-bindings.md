# `rig bindings` on macOS Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig bindings` on an Apple Silicon Mac writes bindings that name the right symbols, reads headers that include the C library's, and skips exactly the functions Rig can't call there.

**Architecture:** libclang and clang's headers are already beside `rig` on macOS and load. What's missing is in the reader (`src/bindings_clang.cpp`): Mach-O's leading `_` on symbols, the macOS SDK, and arm64's rule for passing structs. The first and last follow the target clang reads the header for, so `--target` gives the same bytes on every host; the SDK follows the host.

**Tech Stack:** C++ (Rig's compiler, unity build), libclang 23.1.5, Rig, lldb scripts.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, "`rig bindings`" in the list of parts; the language's spec, `docs/rig-spec.md` 10.10.

## Global Constraints

- macOS on arm64 only; the oldest macOS a program runs on is 14.0.
- What Windows and Linux write today doesn't change, byte for byte.
- `tests/macos-pending` only shrinks; after this it lists no test. No test is skipped on macOS for a Linux reason.
- Code, comments, commits and the PR name no plan, part, person or machine. LF line endings.
- The PR targets `milestone/macos`.

## Measured before writing this

- For every header in `tests/bindings`, clang lays out types for `arm64-apple-macos14` as for `x86_64-pc-linux-gnu`. So the cases keep Linux's expectations, which the runner falls back to on macOS; only symbols and passing by value differ.
- clang names `int plain(int)` `_plain`, an asm label `"nounder"` `nounder`, `"_under"` `_under`, and `#pragma redefine_extname f g` `g`: a label is the whole symbol. Rig's `#foreign lib "g"` calls `_g`, so a label without a leading `_` names a function Rig can't call.
- With no SDK named, `<stdio.h>` isn't found. `SDKROOT` in the environment makes clang find it, only for Apple's targets, and `-isysroot` after `--` still wins. Without `MACOSX_DEPLOYMENT_TARGET` clang takes the SDK's own version (140500 here), so bindings would differ between Macs; with `14.0` it is 140000, and `--target` still wins.
- arm64's C passes a struct of unnamed bit-fields alone, of any size, as nothing. Every other struct System V passes otherwise than Rig (`struct F { float f; int : 32; }`), arm64's C passes as Rig does.
- `tests/bindings/system_types` and the unit tests `read_system_types` and `read_system_function_redeclared` are skipped on macOS, looking for `/usr/include/stdio.h`.

## Review Focus

1. A header including `<stdio.h>` read on a Mac with `-- --target=x86_64-pc-linux-gnu` must not find the SDK's headers. (Task 2)
2. `-- -isysroot PATH` must win over the SDK rig finds. (Task 2)
3. A Mac without the Command Line Tools must still bind a header that includes nothing of the system's, and must say what to install when one does. (Task 2)
4. A C function whose own name starts with `_`, and an overloadable one, whose mangled name also gains a `_`. (Task 1)
5. A type line in the options file for a parameter of a struct arm64 passes as nothing must be refused, as System V's is, never written. (Task 3)

---

### Task 1: Symbols on macOS

**Files:**
- Modify: `src/bindings.h` (`Bind_Decl`, `Bindings`), `src/bindings_clang.cpp` (the function reader near line 1016; the target near 1517), `src/bindings.cpp` (function reasons near 1302)
- Modify: `tests/bindings/functions/header.h`, `expected.rig` (the two labelled functions move out)
- Create: `tests/bindings/function_symbols/header.h`, `expected.windows.rig`, `expected.linux.rig`, `expected.macos.rig`
- Test: `tests/unit/test_bindings_clang.cpp`, `tests/unit/test_bindings.cpp`

**Interfaces:**
- Produces: `bool Bindings::symbol_prefix` (the target's C symbols start with `_`: Apple's), set beside `system_v` before any declaration is read; `bool Bind_Decl::label_unprefixed` (DECL_FUNCTION: an asm label without the `_`). `Bind_Decl::symbol` stays what `#foreign`'s string is, so without the `_`.

- [ ] **Step 1: Write the failing tests.** `read_function_symbols` reads its header once with `--target=x86_64-pc-linux-gnu` and once with `--target=arm64-apple-macos14.0` (both with `-nostdlibinc`), on every host, with two more declarations: `int _lead(int x);` and `int under(void) __asm__("_under_v2");`.

| declaration | Linux: symbol, mangled, label_unprefixed | macOS |
|---|---|---|
| `foo` labelled `foo_v2` | `foo_v2`, no, no | `""`, no, **yes** |
| `plain` | `""`, no, no | `""`, no, no |
| `same` labelled `same` | `same`, no, no | `""`, no, **yes** |
| `_lead` | `""`, no, no | `""`, no, no |
| `under` labelled `_under_v2` | `_under_v2`, no, no | `under_v2`, no, no |
| `over` (both) | `""`, yes, no | `""`, yes, no |

In `test_bindings.cpp`, `skips_unprefixed_label`: a function with `label_unprefixed` is skipped with exactly `its asm label doesn't start with '_', as every C symbol Rig calls on macOS does`.

- [ ] **Step 2: Run them.** `bin/unit-tests read_function_symbols` and `bin/unit-tests skips_unprefixed_label`. Expected: no such fields; with the fields added and unset, FAIL on macOS's column (`plain` mangled).
- [ ] **Step 3: Implement.** `symbol_prefix` is true when the triple holds `-apple-`. With it, one leading `_` comes off clang's name before it is compared with the C name; a label with no `_`, or that is `_` alone, sets `label_unprefixed` and no symbol.
- [ ] **Step 4: Run them again.** Expected: PASS on Windows and on the Mac.
- [ ] **Step 5: The end-to-end case.** `function_symbols` holds `versioned`, `redefined` (from `functions`), `_lead` and `under`. Windows' and Linux's files are the same bindings; macOS's lists `versioned` and `redefined` as skipped and binds `under` as `"under_v2"`.
- [ ] **Step 6: Take off `tests/macos-pending` every line that now passes** (`bin/run-tests --only tests/bindings/` on the Mac fails naming each), run it again. Expected: 0 failed. Commit.

### Task 2: The macOS SDK

**Files:**
- Modify: `src/bindings_clang.cpp`, `src/bindings.h`, `src/bindings.cpp` (the command, near line 200), `src/link.h`/`src/link.cpp` (one constant for `14.0`, used by both)
- Modify: `tests/runner.cpp` (`c_headers_present`, its SKIP's text), `tests/unit/test_bindings_clang.cpp` (`bindings_test_c_headers`, `bindings_test_read`)

**Interfaces:**
- Consumes: `bool macos_sdk(Arena *a, String *path, String *version, String *error)` (`src/link.h`).
- Produces: `bool clang_use_host_sdk(Arena *a, String *said)`: on macOS sets `SDKROOT` to `macos_sdk`'s path and `MACOSX_DEPLOYMENT_TARGET` to `14.0` in rig's own environment, over what is there; false, with xcrun's words in `said`, when there is no SDK, the environment untouched. True, doing nothing, on Windows and Linux. Called once, after libclang loads and before a header is read.

The environment, not a `-isysroot` word, because clang then applies the SDK to Apple's targets alone and any `-isysroot` or `--target` of the user's wins, with no parsing of the words after `--`. Overwriting is deliberate: a leftover `MACOSX_DEPLOYMENT_TARGET` would change the bindings, while `--target` and `-mmacos-version-min` after `--` say it on purpose.

- [ ] **Step 1: Stop skipping.** Both header checks ask, on macOS, whether the SDK has `usr/include/stdio.h`. Run `bin/unit-tests read_system` and `bin/run-tests --only tests/bindings/system_types` on the Mac. Expected: FAIL, `'stdio.h' file not found`.
- [ ] **Step 2: Write the failing runner tests**, macOS only, in one test, `rig bindings reads the macOS SDK's headers`, a header including `<stdio.h>` with `#define MINIMUM __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__`:
  - alone: exit 0, `MINIMUM :: 140000;`, also with `MACOSX_DEPLOYMENT_TARGET=13.0` in the environment;
  - `-- --target=arm64-apple-macos15.0`: `MINIMUM :: 150000;`;
  - `-- -isysroot /nonexistent`: exit 1, `'stdio.h' file not found`;
  - `-- --target=x86_64-pc-linux-gnu`: exit 1, `'stdio.h' file not found`;
  - `DEVELOPER_DIR=/nonexistent`: exit 1, clang's error, then `rig: error: clang couldn't read h.h (above); no bindings were written`, then `rig: error: the C library's headers are in the macOS SDK, which rig didn't find; install Apple's Command Line Tools with xcode-select --install (xcrun said: ...)`;
  - `DEVELOPER_DIR=/nonexistent` with a header including only `<stddef.h>`: exit 0, nothing printed.
- [ ] **Step 3: Implement `clang_use_host_sdk`** and the last error line, printed only when clang reported errors and there was no SDK.
- [ ] **Step 4: Run Steps 1 and 2's tests.** Expected: PASS, none skipped. `bin/unit-tests bindings` on Windows: unchanged. Commit.

### Task 3: Passing structs by value on arm64

**Files:**
- Modify: `src/bindings.h` (`Bindings`), `src/bindings_clang.cpp` (target), `src/bindings.cpp` (`bindings_system_v_otherwise`, `bindings_by_value_reason`), `src/bindings_check.cpp` (`bindings_system_v_line`)
- Create: `tests/bindings/unnamed_bitfields_by_value_arm64/{header.h,args,expected.rig}`
- Modify: `tests/libraries/bindings_unnamed_bitfields/` (`lib/bits.h`, `lib/bits.c`, `main.rig`, `expected.out`, its bindings)
- Test: `tests/unit/test_bindings_clang.cpp`, `tests/unit/test_bindings.cpp`

**Interfaces:**
- Produces: `bool Bindings::aapcs64`, true for a triple whose architecture is `arm64` or `aarch64`; `system_v` is then false. Both false is Windows' x64.

- [ ] **Step 1: Write the failing tests.**
  - `read_target_system_v` also checks `aapcs64`: true and `system_v` false for `--target=arm64-apple-macos14.0`; false for every other target there; the host's is `HOST_IS_MACOS`, and `system_v` is Linux's alone.
  - `skips_unnamed_bitfields_by_value` with an arm64 model: `B3` and a 20-byte struct of five `int : 32;` are `it passes 'B3', an empty struct, by value`; `FloatU`, `LeadU`, `FloatOr` and `TailInt` are bound.
  - `check_type_option_system_v` with an arm64 model: a type line for a parameter of `B3` is refused, `...in C, which arm64's C passes without its unnamed bit-fields; skip it with the options file, as in skip take_b3`; one for `FloatU` is taken.
- [ ] **Step 2: Run them.** Expected: FAIL; the model without the rule binds `B3`.
- [ ] **Step 3: Implement.** On `aapcs64` a record empty but for unnamed bit-fields is empty at any size, and nothing else is passed otherwise than Rig passes it.
- [ ] **Step 4: Run them.** Expected: PASS.
- [ ] **Step 5: The end-to-end case**, `args` being `-nostdlibinc --target=arm64-apple-macos14.0`, on every host: the header of `unnamed_bitfields_by_value` with the 20-byte struct added. Only the two empty ones' functions are skipped.
- [ ] **Step 6: Call one for real.** `bits.h` gains `struct FloatBits { float f; int : 32; };`, `struct FloatBits float_bits_make(float f);` and `float float_bits_read(struct FloatBits s, int after);`, which Linux's bindings list as skipped. `main.rig` calls both `#if OS != .LINUX`, interpreted and built, and prints the same line on Linux without the call. Expected on the Mac and Windows: the float and `after` come back right.
- [ ] **Step 7: Commit.**

### Task 4: Programs built with bindings, and the specification

**Files:**
- Modify: `tests/libraries/bindings_{per_platform,split_bitfields,unnamed_bitfields,wide_bitfields}/bindings`, `main.rig` and `_macos.rig` files where Step 1 says so
- Create: `tests/libraries/bindings_program/debug.lldb`, `debug.lldb.expect`
- Modify: `tests/unit/test_bindings.cpp` (`clang_api_missing`), `tests/macos-pending`, `docs/rig-spec.md` 10.10, `CONTRIBUTING.md`, `tests/bindings/*` header comments that say what "Linux" does where macOS now does the same

- [ ] **Step 1: A `macos:` line in each case's `bindings`.** It writes the case's `_linux.rig` where macOS's bindings are Linux's, which the runner then checks byte for byte, and a `_macos.rig` of its own, loaded under `#if OS == .MACOS`, where they aren't (`bindings_unnamed_bitfields`, after Task 3).
- [ ] **Step 2: `debug.lldb`** for `bindings_program`, checking what `debug.gdb` does: stopped in `show`, `key` `KEY_A`, `value`'s `kind` 1 and its `i` 42. Run under both lldb versions on the Mac.
- [ ] **Step 3: `clang_api_missing`** loads `/usr/lib/libSystem.B.dylib` on macOS as the library that isn't libclang.
- [ ] **Step 4: Empty `tests/macos-pending`** of test lines, its comment and `CONTRIBUTING.md`'s paragraph saying it is for what macOS can't pass yet, none now. Run both programs whole on the Mac. Expected: 0 failed, 0 pending.
- [ ] **Step 5: `docs/rig-spec.md` 10.10:** `libclang.dylib`; the SDK, the 14.0 minimum and the new error; asm labels on macOS and their skip reason; arm64's empty structs; "One file for each system" saying macOS's types are Linux's unless a system header's, a label or passing by value differs, with `--target=arm64-apple-macos14.0` beside the other two.
- [ ] **Step 6: Whole suites** on Windows and the Mac. Expected: 0 failed on both. Commit.
