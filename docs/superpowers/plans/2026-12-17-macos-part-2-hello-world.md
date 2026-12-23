# Rig on macOS: Hello World Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig build` on an Apple Silicon Mac makes a native arm64 Mach-O program that runs, with C's calling convention for `#foreign` calls and `#c_call` procedures, a program's own and system libraries linked, and the cases that now pass taken off `tests/macos-pending`.

**Architecture:** A third target, `TARGET_MACOS_ARM64` (triple `arm64-apple-macosx14.0`), built by LLVM's AArch64 back end, which rig links only on macOS. The predeclared `Operating_System` gains `MACOS :: 3`, and a Mac's `OS` is `.MACOS`. `link_macos.cpp` runs `ld64.lld` (lld, copied beside rig under that name) against the SDK that `xcrun` names, with `-lSystem`. `c_abi.cpp` gains AAPCS64 as Apple has it: an aggregate's pieces become one LLVM array parameter (`Ir_Param.block`), so that they take consecutive registers or go to the stack whole.

**Decided here, against the design's letter:** no runtime object on macOS. The design names `rig_runtime.o` from `runtime/macos.c`, but Linux's runtime holds `_start` (dyld calls `main` on macOS) and `atexit`/`at_quick_exit`/`pthread_atfork` wrappers for glibc's `libc_nonshared.a` (libSystem exports `atexit` and `pthread_atfork`, and has no `at_quick_exit` for C code to call), so a macOS one would be empty; `macos_rig_files` lists `ld64.lld` alone. AArch64 is linked into rig only on macOS, so rig on Linux and Windows keeps its size; the macOS target's unit tests run where it is built (`target_is_built`).

**Tech Stack:** C++23 (rig), LLVM 23.1.5 C API, ld64.lld, Rig modules, the macOS SDK through `xcrun`.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, part 2, "Hello world"; the decisions on a `#library` dylib's install name under "Decided while designing".

## Global Constraints

- Triple `arm64-apple-macosx14.0`; CPU `apple-m1`; minimum macOS 14.0, as `-platform_version macos 14.0 SDK_VERSION`.
- `Operating_System :: enum { WINDOWS :: 1; LINUX :: 2; MACOS :: 3; }`.
- Apple's Command Line Tools are required on macOS: the SDK comes from `xcrun --show-sdk-path` and `xcrun --show-sdk-version`, and the message when they fail names `xcode-select --install`.
- Linking: `ld64.lld` beside rig, `-syslibroot SDK`, `-lSystem`. Ad-hoc signing by the linker, which ld64.lld does by default for arm64.
- C ABI on macOS: AAPCS64 as Apple has it. Aggregates of up to 16 bytes go in registers, homogeneous float aggregates in `v0`–`v3`, larger ones by address, the indirect result in `x8`, and every variadic argument on the stack.
- A `#library` dylib must have the install name `@rpath/FILE`. Otherwise rig refuses with: `lib/libfoo.dylib has the install name '/usr/local/lib/libfoo.dylib', not @rpath/libfoo.dylib; set it with install_name_tool -id` (paths are the case's). Programs get `-rpath @executable_path` when a library is copied beside them. A `#system_library` is linked as it is and never copied.
- Linux and Windows behave exactly as before: the same output and the same tests passing. Windows is checked locally before each push, and Linux in CI.
- Public repository: no names, machines, addresses or personal setup anywhere. No references to this plan, its parts or milestones in code, comments or commit messages. LF line endings.
- `tests/macos-pending` only shrinks. A listed case that passes fails the run: take it off.

## Review Focus

1. **An aggregate argument when registers are nearly used up.** A 16-byte struct after seven integer arguments, or a 3-float HFA after six float arguments, must go on the stack whole, as clang's C expects. Task 3, Step 1 adds C-side checks to `tests/run/c_by_value`.
2. **Variadic calls on macOS** (`printf` with a `float64`, an `int` and a pointer): every variadic argument goes on the stack, and the output must match. Task 3, Step 1.
3. **Narrow integers to and from C** (`s8` and `s16` negative values, `u8` 255) on macOS, where Apple has the caller extend. Task 3, Step 1.
4. **Command Line Tools missing, or `xcrun` failing.** rig says how to install them instead of showing a linker error. Task 4, Step 1.
5. **Output paths with spaces** (`rig build x.rig -o "out dir/hello"`). The link must work, since argv carries the path with no shell in between. Task 4, Step 1.

---

### Task 1: The macOS target

**Files:**
- Modify: `src/ir.h` (enum `Target`, near line 265; declarations near 271)
- Modify: `src/llvm_backend.cpp` (`target_host` 17-23, `target_triple` 25-32, `initialise_llvm` 54-64, `extension_attribute` 232-236, `mark_definition` 362, `backend_build` 2377-2379)
- Modify: `build.sh` (LLVM components, line 159)
- Modify: `tests/unit/test_llvm.cpp` (the 59 loops `for (int t = 0; t < 2; t++)`, the helper at 3299-3302, `objects_for_both_targets`), `tests/unit/test_version.cpp` (88-102)

**Interfaces:**
- Produces:
  - `enum Target : u8 { TARGET_WINDOWS_X64, TARGET_LINUX_X64, TARGET_MACOS_ARM64 };` and `const int TARGET_COUNT = 3;`.
  - `bool target_is_built(Target t);` returns true for the two x86-64 targets on every host, and for `TARGET_MACOS_ARM64` only on macOS, where rig links AArch64.
  - `const char *target_cpu(Target t);` returns `"x86-64"` or `"apple-m1"`.
  - `target_host()` returns `TARGET_MACOS_ARM64` on macOS.

- [ ] **Step 1: Write the failing tests** in `tests/unit/test_llvm.cpp`:
  - `objects_for_each_target`, renamed from `objects_for_both_targets`: loops over the built targets, and for `TARGET_MACOS_ARM64` checks the object starts with `\xcf\xfa\xed\xfe` (MH_MAGIC_64).
  - `llvm_macos_triple_and_cpu`: skips when `!target_is_built(TARGET_MACOS_ARM64)`. A module for macOS prints `target triple = "arm64-apple-macosx14.0"`, and `target_cpu(TARGET_MACOS_ARM64)` is `"apple-m1"`.
  - `llvm_extends_narrow_integers_on_macos`: the same checks as `llvm_extends_narrow_integers_on_linux`, for macOS.
  - `llvm_macos_functions_probe_the_stack`: the same checks as `llvm_linux_functions_probe_the_stack`.
  - Every target loop becomes `for (int t = 0; t < TARGET_COUNT; t++) { if (!target_is_built((Target)t)) continue; ... }`.
  - In `tests/unit/test_version.cpp`, the version line's triple is `arm64-apple-macosx14.0` on macOS (`#if HOST_IS_MACOS` beside the Linux and Windows cases).
- [ ] **Step 2: Run them to see them fail.** On the Mac: `./build.sh && bin/unit-tests objects_for_each_target llvm_macos_triple_and_cpu llvm_extends_narrow_integers_on_macos llvm_macos_functions_probe_the_stack version`. Expected: build errors (`TARGET_MACOS_ARM64` and `target_is_built` undeclared).
- [ ] **Step 3: Implement.**
  - `target_triple` gains `"arm64-apple-macosx14.0"`. `target_cpu` replaces the hard-coded `"x86-64"` in `backend_build` and in the test helper.
  - The relocation model is PIC on Linux and macOS.
  - `initialise_llvm` initialises AArch64 (TargetInfo, Target, TargetMC, AsmPrinter) when `HOST_IS_MACOS`.
  - `build.sh` adds `aarch64codegen aarch64asmparser aarch64desc aarch64info` to the components on Darwin only.
  - `extension_attribute` extends on every target but Windows. `"probe-stack"="inline-asm"` applies on Linux and macOS.
  - Look at every other switch or `==` on a target that the map lists (driver.cpp 143, 850 and 1097; c_abi.cpp 75 and 133; llvm_backend.cpp 427, 465, 742, 825, 1577, 1976, 2005, 2025 and 2291). Each must give macOS what it gives Linux, except where a Windows check already does. Task 3 owns c_abi.cpp.
- [ ] **Step 4: Run them to see them pass,** and run the whole unit suite. On the Mac: `bin/unit-tests`. Expected: the four new tests pass, with no new FAIL lines; the pending count may drop. On Windows: `build.bat && bin\unit-tests.exe`. Expected: `N passed, 0 failed`, and `llvm_macos_triple_and_cpu` skipped.
- [ ] **Step 5: Commit:** `git commit -m "A third target, macOS on Apple Silicon: arm64-apple-macosx14.0 through LLVM's AArch64"`

### Task 2: `OS` on macOS

**Files:**
- Modify: `src/ast.h:1263` (`enum System`), `src/ast.cpp:1583-1589` (`host_system`), `src/checker.cpp:5621-5631` (`operating_system`)
- Modify: `docs/rig-spec.md`: section 2.5 (line 141, the members named), and section 4.9 (line 2265, the enum, "`.MACOS` on macOS", and "`cast(int) OS` is its number, 1, 2 or 3")
- Test: the unit tests that build with `Load_Options.system` (find them with `grep -n SYSTEM_LINUX tests/unit`)

**Interfaces:**
- Consumes: nothing from Task 1.
- Produces: `SYSTEM_MACOS = 3`; `host_system()` returns `SYSTEM_MACOS` on macOS.

- [ ] **Step 1: Write the failing test** `os_is_macos_when_built_for_macos`, beside the existing tests that build with `Load_Options.system`. With `system = SYSTEM_MACOS`:
  - `#if OS == .MACOS { x :: 1; } else { x :: 2; }` gives `x == 1`;
  - `cast(int) OS` is 3;
  - `Operating_System.MACOS` exists.
- [ ] **Step 2: Run it to see it fail.** `bin/unit-tests os_is_macos_when_built_for_macos`. Expected: a build error (`SYSTEM_MACOS` undeclared).
- [ ] **Step 3: Implement** `SYSTEM_MACOS = 3`, the member `MACOS :: 3` in `operating_system()`, and `host_system()` on `HOST_IS_MACOS`. Update the spec text.
- [ ] **Step 4: Run it to see it pass, and run the suites.** On the Mac: `bin/unit-tests` and `bin/run-tests`. Expected: 0 failed. A case that newly fails because `OS` is now `.MACOS` gets a ruling: an `expected.*` file is part 6's work, so such a case goes on `tests/macos-pending` with the ruling. Windows: 0 failed.
- [ ] **Step 5: Commit:** `git commit -m "OS is .MACOS on macOS: Operating_System's third member"`

### Task 3: C's calling convention on macOS

**Files:**
- Modify: `src/c_abi.h`, `src/c_abi.cpp`
- Modify: `src/ir.h` (`struct Ir_Param`, line 500), the IR printer (where `byval(N)` is printed)
- Modify: `src/lower.cpp` (1360-1395 and 2843-2952: piece offsets)
- Modify: `src/llvm_backend.cpp` (`function_type` near 187, and every place an IR parameter becomes an LLVM one: definitions' `LLVMGetParam`, calls' argument lists)
- Modify: `tests/run/c_by_value.rig`, `tests/run/c_by_value.c`, and their `.out` files
- Modify: `docs/rig-spec.md`, the section that states C's rules for aggregates (`grep -n "System V" docs/rig-spec.md`)
- Test: `tests/unit/test_c_abi.cpp`, `tests/unit/test_llvm.cpp`

**Interfaces:**
- Consumes: `TARGET_MACOS_ARM64` and `target_is_built` (Task 1).
- Produces:
  - `struct C_Part { C_Pass pass; s32 piece_count; Ir_Type pieces[4]; s32 piece_stride; bool block; }`:
    - `piece_count` is 1 to 4;
    - `piece_stride` is the bytes between pieces: 8 on SysV, and on AAPCS64 4 for a `float32` HFA and 8 for everything else;
    - `block` is set on AAPCS64: the pieces are one argument.
  - `Ir_Param.block`, an `s32`: on the first of N parameters that are one aggregate's pieces, N. LLVM gets them as one `[N x T]` parameter. 0 otherwise. It is printed ` block(N)`.
  - `c_piece_bytes` rounds up to 8 on Linux and macOS.

- [ ] **Step 1: Write the failing tests.**
  - `c_abi_classifies_like_clang_on_macos` in `test_c_abi.cpp`. Parameters (and results where noted):

    | C type | Expected |
    |---|---|
    | `struct {s32; s32}` | PIECES, 1 × i64, block |
    | `struct {u8; u8; u8}` | PIECES, 1 × i64 |
    | `struct {s64; s64}` | PIECES, 2 × i64, block |
    | `struct {s64; s64; s64}` | REFERENCE; as a result, sret |
    | `struct {f32; f32; f32}` | PIECES, 3 × f32, stride 4, block |
    | `struct {f64; f64; f64; f64}` | PIECES, 4 × f64, stride 8, block (an HFA may pass 16 bytes) |
    | `struct {f32; f64}` | PIECES, 2 × i64 (mixed, so no HFA) |
    | `struct {f32; f32; f32; f32; f32}` | REFERENCE (5 members, so no HFA) |
    | `struct {[2]f64}` | PIECES, 2 × f64, stride 8 |
    | `union {f32; f32}` | PIECES, 1 × f32 |
    | `struct {s16; f32}` | PIECES, 1 × i64 |

    Scalars are unchanged. A `struct {s64;s64}` result is PIECES 2 × i64 (in x0 and x1).
  - `llvm_passes_structs_to_c_on_macos` in `test_llvm.cpp`, skipped unless built. The IR text has:
    - `[2 x i64]` for `{s64;s64}`;
    - `[3 x float]` for `{f32;f32;f32}`;
    - `ptr` for a 24-byte struct parameter;
    - `ptr sret([24 x i8])` for a 24-byte result.
  - `tests/run/c_by_value` gains C functions, called from Rig, that check what C received and return a sum, covering Review Focus 1 to 3:
    - `c_seven_then_pair(s64 a..g, struct {s64;s64} p)`;
    - `c_six_doubles_then_hfa3(double a..f, struct {float x,y,z} h)`;
    - `c_narrow(signed char a, short b, unsigned char c)` returning `short`, called with -5, -300, 255;
    - a `printf("%.2f %d %s\n", 1.5, -7, "ok")` through `#foreign`.

    These run on every host's C compiler, so Linux and Windows check them too. The expected output goes in `c_by_value.out`.
- [ ] **Step 2: Run them to see them fail.** On the Mac: `bin/unit-tests c_abi_classifies_like_clang_on_macos llvm_passes_structs_to_c_on_macos`. Expected: a build error (`piece_stride` undeclared). On Windows: `bin\run-tests.exe --only c_by_value`. Expected: FAIL (the `.out` lines are missing until the Rig side calls them).
- [ ] **Step 3: Implement.**
  - **`c_signature`'s AAPCS64 branch** (`c_aapcs64_part`), clang's `AArch64ABIInfo` for Rig's types:
    - An HFA is every scalar leaf the same float type, 1 to 4 leaves, and the size exactly leaves × leaf size. Unions count when every member fits that.
    - An HFA becomes one piece per leaf.
    - Any other aggregate of 16 bytes or fewer becomes ⌈size/8⌉ × i64.
    - Larger becomes REFERENCE, and a result sret.
  - **Lowering** uses `piece_stride` where it now writes `8 * i`, and sets `block` from `C_Part.block` on the first piece's `Ir_Param`.
  - **The back end** merges a block into one `[N x T]` LLVM parameter in `function_type`. Definitions take its elements with `extractvalue`, and calls build it with `insertvalue`.
  - Results need no block: a struct return of the pieces goes in x0/x1 or v0–v3 as clang's does.
  - The spec section gains the AAPCS64 rules (the Global Constraints' wording).
- [ ] **Step 4: Run them to see them pass,** and run the whole suites. On the Mac:
  - `bin/unit-tests` → 0 failed;
  - `bin/run-tests --only c_by_value` → PENDING until Task 4 links (it fails at the link) or PASS.

  On Windows: `bin\unit-tests.exe` and `bin\run-tests.exe` → 0 failed (c_by_value passes with the new cases). The IR printer change must leave the Linux and Windows IR output unchanged where there are no blocks.
- [ ] **Step 5: Commit:** `git commit -m "C's calling convention on macOS: AAPCS64 as Apple has it"`

### Task 4: Linking a program on macOS

**Files:**
- Create: `src/link_macos.cpp`
- Modify:
  - `src/all.cpp:45-49`: `link_macos.cpp` on macOS, `link_linux.cpp` on Linux;
  - `src/link.h`, `src/link.cpp`: `macos_rig_files`, `link_command_macos`, `macos_sdk_message`;
  - `build.sh` (from line 258): on Darwin, copy `$LLVM/bin/lld` to `bin/ld64.lld` (lld picks its flavour from its name), compile no runtime, and drop the early `exit 0`;
  - `modules/Basic/libc.rig:606`: errno through `__error` on macOS, which `print` and every program need;
  - `docs/rig-spec.md`, section 10.6: the macOS command line, the Command Line Tools, ad-hoc signing.
- Test: `tests/unit/test_link.cpp`

**Interfaces:**
- Consumes: `target_host()` returning `TARGET_MACOS_ARM64` (Task 1), and `C_Part` (Task 3; nothing to call).
- Produces:
  - `Array<String> macos_rig_files(Arena *a, String runtime_dir);` returns `[DIR/ld64.lld]`.
  - `Array<String> link_command_macos(Arena *a, Array<String> rig_files, String sdk, String sdk_version, Array<String> objects, Array<Link_Library> libraries, String output);` returns exactly:
    ```
    LD64_LLD -arch arm64 -platform_version macos 14.0 SDK_VERSION -syslibroot SDK -o OUTPUT
             OBJECTS... LIBRARIES... -lSystem [-rpath @executable_path]
    ```
    The rpath comes only when a library has `copy_as` (Task 5 fills LIBRARIES).
  - `String macos_sdk_message(Arena *a, String said);` returns `rig needs Apple's Command Line Tools to link on macOS; install them with xcode-select --install (xcrun said: SAID)`, where SAID is `said` trimmed.
  - `bool macos_sdk(Arena *a, String *path, String *version, String *error);` (`link_macos.cpp`) runs `xcrun --show-sdk-path` and `xcrun --show-sdk-version` once per rig process and caches the result. When either fails, `*error` is `macos_sdk_message` of its output.

- [ ] **Step 1: Write the failing tests** in `test_link.cpp`:
  - `macos_link_command`: runs on every host and compares the exact argv for 2 objects, no libraries, and output `out dir/hello`, the space kept in its one argument (Review Focus 5).
  - `macos_looks_for_its_files_where_they_are`: `macos_rig_files("/opt/rig/bin")` is `["/opt/rig/bin/ld64.lld"]`.
  - `macos_sdk_says_how_to_get_the_tools`: `macos_sdk_message` of `"xcrun: error: invalid active developer path\n"` is the exact sentence above (Review Focus 4).
  - `finds_this_machines_runtime` gains its macOS branch: `check_rig_files` of `macos_rig_files` is true.
  - `macos_programs_need_only_libsystem`, macOS only: `otool -L` of a built hello world lists only `/usr/lib/libSystem.B.dylib` after the program's own line.

  `links_and_runs_hello_world` and `panic_program_exits_101_with_its_message` must pass on macOS as they stand.
- [ ] **Step 2: Run them to see them fail.** `bin/unit-tests macos_link_command macos_looks_for_its_files_where_they_are macos_sdk_says_how_to_get_the_tools`. Expected: a build error (undeclared).
- [ ] **Step 3: Implement.**
  - `link_executable` in `link_macos.cpp` asserts `t == TARGET_MACOS_ARM64`, then:
    - `check_rig_files(macos_rig_files(...), "build.sh")`;
    - `macos_sdk`;
    - runs `link_command_macos` through the existing `run_linker`.

    The libraries are passed as they are; Task 5 makes them right.
  - In `libc.rig`, inside the existing non-Windows branch: `#if OS == .MACOS { c_errno_location :: () -> *s32 #foreign libc "__error"; } else { ...glibc's... }`. Its comment says that both glibc and macOS make errno a macro over a call.
  - The spec text for 10.6.
- [ ] **Step 4: Run them to see them pass,** and run the whole suites.
  - On the Mac: `./build.sh && bin/unit-tests && bin/run-tests`. Expected: the new tests, `links_and_runs_hello_world` and `panic_program_exits_101_with_its_message` pass; The pending list's cases that now pass fail the run as "passes": take each such line off `tests/macos-pending`, and nothing else, until the run says 0 failed.
  - Also by hand: `printf 'main :: () { print("hello\\n"); }\n' > /tmp/h.rig && bin/rig build /tmp/h.rig -o /tmp/h && /tmp/h`. Expected: `hello`; and `codesign -dv /tmp/h` shows `Signature=adhoc`.
  - Windows: 0 failed.
- [ ] **Step 5: Commit:** `git commit -m "Link programs on macOS with ld64.lld against the SDK and libSystem"`

### Task 5: A program's libraries on macOS

**Files:**
- Modify:
  - `src/library.h`, `src/library.cpp`: `Library_Host.macos` and `macos_sdk`, macOS's names in `library_find` and `system_library_find`, `macho_install_name`;
  - `src/driver.cpp` (`copied_name` 517, and `choose_linking`'s refusals of a copied name);
  - `src/link.cpp`: `link_command_macos`'s LIBRARIES;
  - `docs/rig-spec.md`, 7.6 and 10.6: the dylib's install name rule and the rpath.
- Test: `tests/unit/test_library.cpp`, `tests/unit/test_link.cpp`

**Interfaces:**
- Consumes: `link_command_macos` and `macos_sdk` (Task 4).
- Produces:
  - `Library_Host` gains `bool macos` (macOS's rules, never with `windows`) and `String sdk` (the SDK `macos_sdk` named, empty when it failed).
  - Under macOS's rules:
    - `library_find` takes `DIR/libBASE.a` and `DIR/libBASE.dylib`;
    - `system_library_find` takes `SDK/usr/lib/libNAME.tbd` as `dynamic_file`;
    - `run_file` is left empty, since a `#run` is a later part's.
  - `bool macho_install_name(Arena *a, String bytes, String *name, bool *named);` reads `LC_ID_DYLIB` from a 64-bit Mach-O or from the arm64 slice of a fat file. False for a damaged or non-Mach-O file, never reading past the end.
  - On the link line:
    - static libraries and system ones' `.tbd` go by path;
    - a dynamic one goes by its path. Its `copy_as` is its file name when its install name is `@rpath/FILE`, and it is refused otherwise with the Global Constraints' message.

- [ ] **Step 1: Write the failing tests:**
  - `macho_install_name_reads_lc_id_dylib`: bytes built in the test, an `mh_header_64` with one `LC_ID_DYLIB` (`@rpath/libfoo.dylib`), give that name. The same in a fat wrapper with an x86-64 slice and an arm64 slice gives the arm64 one's. Truncated bytes (cut anywhere) and an ELF header are false.
  - `library_find_takes_macos_names`: in a temporary directory with `libfoo.a` and `libfoo.dylib`, under `macos` rules, `static_file` and `dynamic_file` are those paths.
  - `system_library_find_takes_the_sdks_tbd`: with `sdk` set to a temporary directory holding `usr/lib/libz.tbd`, `dynamic_file` is that path.
  - `macos_link_command_libraries`: a static library, a system `.tbd` and a dynamic dylib with `copy_as`, in order, then `-lSystem -rpath @executable_path`.
  - `dylib_with_another_install_name_is_refused`, macOS only: a dylib built in the test with `clang -dynamiclib -install_name /usr/local/lib/libfoo.dylib` makes `rig build` fail with the exact sentence. One built with `@rpath/libfoo.dylib` is copied beside the program, and the program runs.
- [ ] **Step 2: Run them to see them fail.** `bin/unit-tests macho_install_name_reads_lc_id_dylib library_find_takes_macos_names system_library_find_takes_the_sdks_tbd macos_link_command_libraries dylib_with_another_install_name_is_refused`. Expected: a build error (undeclared).
- [ ] **Step 3: Implement** to the interfaces above. `library_host_rules` sets `macos` and `sdk` on `HOST_IS_MACOS`. Spec text for 7.6 and 10.6.
- [ ] **Step 4: Run them to see them pass,** and run the whole suites on the Mac and on Windows. Expected: 0 failed, after taking off `tests/macos-pending` the lines whose cases now pass, and nothing else.
- [ ] **Step 5: Commit:** `git commit -m "A program's own and system libraries on macOS: .a, .dylib by @rpath, the SDK's .tbd"`

### Task 6: The pending list, and the suites everywhere

**Files:**
- Modify: `tests/macos-pending`

**Interfaces:**
- Consumes: everything above.

- [ ] **Step 1: Run the whole suites on the Mac,** each to a log: `bin/unit-tests > unit.log; bin/run-tests > run.log`.
- [ ] **Step 2: Take off any line whose case now passes** that Tasks 4 and 5 left. These are the FAIL lines that say "is in tests/macos-pending but passes". Add no line, except under a Task 2 ruling.
- [ ] **Step 3: Run both suites twice more.** Expected each time: `0 failed`, with the pending counts lower than the 64 unit and 993 run cases before this part. A case that passes in one run and fails in another gets a ruling: it is fixed or made deterministic first.
- [ ] **Step 4: Run the suites on Windows.** Expected: 0 failed.
- [ ] **Step 5: Commit, push, and open a PR to `milestone/macos`.**
  - `git commit -m "tests/macos-pending: what macOS passes now that it builds its own programs"`;
  - then `gh pr create --base milestone/macos`.

  Expected: CI's linux and macos jobs pass.
