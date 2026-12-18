# `#run` on Apple Silicon Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Interpreted code (`#run`, `rig test`'s interpreted mode, `--interpret`) calls C on macOS arm64 as it does on Linux: libSystem's functions, a `#library`'s dylib and a `#system_library`, through an arm64 call thunk that follows Apple's AAPCS64.

**Architecture:** `thunk.cpp` gains a third convention: an arm64 `rig_thunk_call` (Mach-O assembly with `.cfi_*` directives) and Apple's placement rules in `thunk_place`/`thunk_results`. The argument arrays the interpreter hands the thunk become one array of `Thunk_Argument`, which also carries what AAPCS64 needs and x86-64 ignores (a block's size, variadic, sret). `os_find_c_function` finds libSystem's functions on macOS, and a `#system_library`'s file to load is the install name its SDK `.tbd` names.

**Tech Stack:** C++23 unity build (`src/all.cpp`), clang's integrated assembler, LLVM 23.1.5, Apple's SDK (Command Line Tools).

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md` (part 3, "`#run` on arm64"; and Constraints, Testing).

## Global Constraints

- Branch `macos/part-3-run-on-arm64` from `origin/milestone/macos`; the PR targets `milestone/macos`.
- Target `arm64-apple-macosx14.0`; Apple's AAPCS64 (DarwinPCS), as clang lowers it for that target.
- "The specification is the authority: every macOS behaviour is written into `docs/rig-spec.md` in the part that adds it, as Windows' and Linux's are."
- "any regression on Windows or Linux" is an anti-goal: every task that touches shared code (`thunk.cpp`, `interp.cpp`, `library.cpp`, the tests) runs Windows' whole suite before it's pushed; Linux and macOS run in CI.
- Full macOS suites run in CI; the Mac (`ssh mac-arm`, `~/rig-port`) runs builds and targeted tests only.
- `tests/macos-pending` shrinks as tests pass: a listed test that passes is a failure.
- Public repository: no personal or local-setup details, and no references to this plan's parts, the design or milestones in code, comments or commit messages.
- LF line endings in every committed file.

## Review Focus

1. **Narrow integers past the eight registers on macOS:** an `s8`, `s16` or `s32` argument on the stack takes 1, 2 or 4 bytes at its natural alignment, not an 8-byte slot; C reads each where Apple's clang put it. Test: Task 3's `thunk_packs_narrow_stack_arguments`.
2. **A variadic call with registers to spare:** on macOS every variadic argument goes on the stack in an 8-byte slot, even when x0–x7 or v0–v7 have room (`snprintf` with three fixed arguments). Test: Task 3's `thunk_passes_a_variadic_double_in_a_register` (macOS expectation: the stack).
3. **A block that doesn't fit the registers left:** an HFA or a `[2 x i64]` that needs more registers than remain goes on the stack whole, and no later argument of that kind takes a register. Test: Task 4's `thunk_passes_a_block_that_does_not_fit`.
4. **The stack's alignment at the call** with an odd number of 8-byte words of stack arguments: the thunk reserves a multiple of 16 bytes. Test: Task 3's `thunk_passes_fixed_parameters_past_the_registers` with 9 `s64`s (one word) on macOS.
5. **A `#system_library` whose `.tbd` names no install name:** a `#run` fails naming the `.tbd`, not "isn't an ELF file". Test: Task 6's `interp_no_run_file_on_macos`.

---

### Task 1: One array of thunk arguments

A refactor with no change of behaviour: the four parallel arrays become one array of `Thunk_Argument`.

**Files:**
- Modify: `src/thunk.h` (Thunk_Argument, thunk_place's signature, THUNK_MAX_RESULTS)
- Modify: `src/thunk.cpp` (thunk_place reads Thunk_Argument)
- Modify: `src/interp.cpp` (Interp's `c_types`, `c_exts`, `c_byvals`, `c_values` → `Array<Thunk_Argument> c_arguments`; `interp_c_start`, `interp_c_argument`, `interp_call_c`, the free in interp's teardown; `u64 r[2]` → `u64 r[THUNK_MAX_RESULTS]` at both callers)
- Modify: `tests/unit/test_interp.cpp` (Thunk_Test_Args holds `Thunk_Argument args[THUNK_TEST_MAX_ARGS]`)

**Interfaces:**
- Produces:
  ```cpp
  struct Thunk_Argument {
      u64 value;      // canonical bits; a byval's: the address of its bytes
      Ir_Type type;
      Ir_Ext ext;     // IR_EXT_SIGN: an i8 or i16 widened before it's placed (SysV, AAPCS64)
      s32 block;      // Ir_Param.block: on the first of a block's pieces, their count N; 0 otherwise
      s64 byval;      // Ir_Param.byval: SysV's MEMORY bytes; 0 otherwise
      bool variadic;  // past a variadic callee's fixed parameters
      bool sret;      // the hidden pointer C returns an aggregate through, always argument 0
  };
  constexpr s64 THUNK_MAX_RESULTS = 4;  // AAPCS64's HFA of four; x86-64 uses 2
  void thunk_place(Thunk_Call *call, const Thunk_Argument *args, s64 count, Array<u64> *stack);
  ```
  `interp_c_argument` sets `block = param->block`, `variadic = k >= callee->params.count`, `sret = k == 0 && callee->c_abi && callee->sret`. x86-64's placement ignores `block`, `variadic` and `sret` (SysV and Windows treat them as before).
  Test helpers: `thunk_test_add(args, type, value, ext = IR_EXT_NONE, byval = 0)` keeps its signature; `Thunk_Test_Args` gains `s64 fixed = -1`, and `thunk_test_call_results` marks `args[k].variadic` for `k >= fixed` when `fixed >= 0`; `thunk_test_snprintf_start` sets `fixed = 3`. `thunk_test_add_aggregate` sets the first piece's `block = piece_count` when `part.block`, and takes piece i's bytes at `i * part.piece_stride`, `ir_type_size(piece)` of them (so a float32 HFA's pieces are 4 bytes apart).

- [ ] **Step 1: Make the change in the four files**
- [ ] **Step 2: Build and run the thunk and interp tests on Windows**

Run (PowerShell, one call): `$env:RIG_LLVM_DIR='C:\dev\rig\deps\llvm-windows'; Push-Location C:\dev\rig-wt-macos; .\build.bat; .\bin\unit-tests.exe thunk; .\bin\unit-tests.exe interp`
Expected: 0 warnings; every test passes, as before the change.

- [ ] **Step 3: Build on the Mac**

Run: `sh scratchpad/tools/mac-build.sh`
Expected: `build exit=0`, `errors=0 warnings=0`.

- [ ] **Step 4: Commit** — `git commit -m "The thunk takes one array of arguments"`

---

### Task 2: libSystem's functions at compile time

**Files:**
- Modify: `src/os_linux.cpp` (`os_find_c_function`, its comment)
- Test: `tests/unit/test_interp.cpp` (next to `interp_finds_c_functions_by_name`)

**Interfaces:**
- Produces: on macOS, `void *os_find_c_function(String name)` searches `libSystem.B.dylib` through a handle `dlopen("/usr/lib/libSystem.B.dylib", RTLD_LAZY | RTLD_NOLOAD)` keeps for the process's life; dlsym on it searches what libSystem re-exports (its C library and maths alike). Linux unchanged.

- [ ] **Step 1: Write the failing test** (POSIX hosts; skips on Windows with `test_skip("Windows' are the compiler's own copies")`)

```cpp
TEST(os_finds_the_c_librarys_functions) {
    // The C library the compiler is linked with: its functions and its
    // maths', and nothing of the C++ library's, which no program links.
    CHECK(os_find_c_function(str("strlen")) != nullptr);
    CHECK(os_find_c_function(str("sqrt")) != nullptr);
    CHECK(os_find_c_function(str("malloc")) != nullptr);
    CHECK(os_find_c_function(str("rig_no_such_function")) == nullptr);
    CHECK(os_find_c_function(str("_Znwm")) == nullptr);  // operator new
}
```

- [ ] **Step 2: Run it on the Mac to see it fail**

Run: `ssh mac-arm 'cd ~/rig-port/rig && bin/unit-tests os_finds_the_c_librarys_functions'` (after syncing and building)
Expected: FAIL at the `strlen` CHECK.

- [ ] **Step 3: Implement the macOS branch of `os_find_c_function`**
- [ ] **Step 4: Run it on the Mac and on Windows**

Expected: PASS on the Mac; SKIP on Windows.

- [ ] **Step 5: Commit** — `git commit -m "On macOS a #run finds libSystem's functions"`

---

### Task 3: The arm64 thunk: scalars, the stack, variadic calls

**Files:**
- Modify: `src/thunk.h` (the arm64 `Thunk_Call`; the header comment gains AAPCS64's convention)
- Modify: `src/thunk.cpp` (an `#elif defined(__aarch64__) && defined(__APPLE__)` thunk; Apple's placement in `thunk_place`; `thunk_results` reading x0, x1 and v0–v3; the top comment)
- Modify: `src/interp.cpp` (`interp_call_c` calls the thunk on arm64 macOS; `INTERP_NO_THUNK` only where neither thunk is: "C can't be called at compile time on this processor, for now"; `interp_c_results` asserts at most `THUNK_MAX_RESULTS`)
- Modify: `tests/unit/test_interp.cpp` (`THUNK_TEST_NEEDS_THE_THUNK` lets arm64 macOS through; `thunk_test_host(windows, linux, macos)`, a third value; macOS expectations in the existing thunk tests)

**Interfaces:**
- Consumes: Task 1's `Thunk_Argument`, `THUNK_MAX_RESULTS`.
- Produces: the arm64 `Thunk_Call`, at fixed offsets each checked by a `static_assert`:
  ```cpp
  struct Thunk_Call {  // AAPCS64, macOS
      void *target;     // 0
      u64 ints[8];      // 8    x0..x7
      u64 floats[8];    // 72   v0..v7's low 64 bits (an f32 in the low 32)
      u64 *stack;       // 136  the stack arguments' bytes, 8 to a word, the first at the lowest address
      u64 stack_count;  // 144  words
      u64 x8;           // 152  the address an aggregate result is written to (sret)
      u64 x0;           // 160  out
      u64 x1;           // 168  out
      u64 v[4];         // 176  out: v0..v3's low 64 bits
  };
  ```

Apple's placement, as clang's DarwinPCS lowers `arm64-apple-macosx14.0`:
- An integer or pointer takes the next of x0–x7, a float the next of v0–v7, each counted apart; a signed i8 or i16 is widened first (`thunk_widen`; Apple has the caller extend to 32 bits).
- Once a kind's registers run out, its arguments go on the stack in order, each at the next offset aligned to its size, written in its size: i1 and i8 1 byte, i16 2, i32 and f32 4, i64, ptr and f64 8.
- A variadic argument always goes on the stack, at the next 8-aligned offset, in 8 bytes, whatever registers are free.
- The stack's bytes are `stack_count` words (the bytes rounded up to 8), the padding 0.

The assembly, `_rig_thunk_call` (Mach-O names carry `_`; `.p2align 2`; no `.type`, `.size` or `.note.GNU-stack`):
1. Save x29 and x30 as a frame record and set x29 to it (macOS requires the frame-pointer chain), and save x19, which holds the `Thunk_Call` across the call; `.cfi_def_cfa w29, 32` and `.cfi_offset` for x29, x30 and x19.
2. Lower sp by `stack_count` words rounded up to an even number, so sp is 16-aligned at the call.
3. Copy the words, the last first, so the pages below are touched in order.
4. Load x0–x7, d0–d7 and x8; `blr` to `target`.
5. Store x0, x1 and d0–d3 into the out fields; restore sp from x29, x19 and the frame record; `ret`.

- [ ] **Step 1: Write the failing tests**

Add the macOS value to `thunk_test_host`'s existing callers (stack words and the classifier's text, from the rules above), let `THUNK_TEST_NEEDS_THE_THUNK` through on arm64 macOS, and add:

```cpp
// s64 a..h, then s8, s16, s32 and s8: the four past x7.
static s64 thunk_test_narrow_stack(s64 a, s64 b, s64 c, s64 d, s64 e, s64 f, s64 g, s64 h, s8 i, s16 j, s32 k,
                                   s8 l) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l;
}

TEST(thunk_packs_narrow_stack_arguments) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Past the integer registers, macOS packs an s8, an s16 and an s32 at
    // their natural alignment (1 at 0, 2 at 2, 4 at 4, 1 at 8: 2 words);
    // SysV and Windows give each a slot (4 and 8 words).
    Thunk_Test_Args args = {};
    for (s64 n = 1; n <= 8; n++) thunk_test_add(&args, IR_I64, (u64)n);
    thunk_test_add(&args, IR_I8, (u64)(u8)-3, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I16, (u64)(u16)-300, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I32, (u64)(u32)-70000, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I8, 5);
    s64 stack_count = 0;
    CHECK_EQ((s64)thunk_test_call((void *)thunk_test_narrow_stack, &args, IR_I64, &stack_count),
             204 - 27 - 3000 - 770000 + 60);
    CHECK_EQ(stack_count, thunk_test_host(8, 4, 2));
}
```

`thunk_passes_a_variadic_double_in_a_register` gains the macOS expectation that the double is on the stack (1 word); `thunk_passes_fixed_parameters_past_the_registers` gains a case of 9 `s64` arguments whose ninth takes one stack word on macOS, the sum checked.

- [ ] **Step 2: Run them on the Mac to see them fail**

Run: `ssh mac-arm 'cd ~/rig-port/rig && bin/unit-tests thunk'`
Expected: the link fails, or the tests fail: arm64 macOS has no `rig_thunk_call` yet (the stand-in asserts).

- [ ] **Step 3: Implement the thunk, the placement, the results and `interp_call_c`'s arm64 path**
- [ ] **Step 4: Run the thunk tests on the Mac, then Windows' whole suite**

Run: `ssh mac-arm 'cd ~/rig-port/rig && bin/unit-tests thunk && bin/unit-tests interp_calls_c'`; Windows: build, `.\bin\unit-tests.exe`, `.\bin\run-tests.exe`.
Expected: the Mac's pass, but for the aggregate cases Task 4 owns (a struct by value, two results), which may still fail; Windows 0 failed, 0 warnings.

- [ ] **Step 5: Commit** — `git commit -m "An arm64 call thunk for #run on macOS"`

---

### Task 4: The arm64 thunk: aggregates

**Files:**
- Modify: `src/thunk.cpp` (blocks, sret in x8, up to four results)
- Modify: `tests/unit/test_interp.cpp`

**Interfaces:**
- Consumes: Task 3's thunk and `Thunk_Call`; `C_Part.block`, `piece_stride` (c_abi.h).
- Produces, on arm64 macOS:
  - A block (`args[i].block = N`, the N pieces `args[i..i+N-1]`, all of one kind) takes N consecutive registers of its kind when N are left; otherwise that kind's registers are all used up (no later argument takes one), and the block goes on the stack at the next offset aligned to its piece's size, the pieces packed that far apart.
  - `byval` never occurs (asserted): a larger aggregate is a ptr to a copy (C_PASS_REFERENCE).
  - The `sret` argument goes in x8 and takes none of x0–x7.
  - `thunk_results` reads up to 4 results: integers and pointers from x0 then x1, floats from v0 to v3, each from the next of its kind.

- [ ] **Step 1: Write the failing tests**

With C structs in the test file (`struct Thunk_Test_Vec4 { float x, y, z, w; }`, `struct Thunk_Test_D3 { double a, b, c; }`, `struct Thunk_Test_Big { s64 a, b, c, d; }`) and their Rig twins in `check_c_abi_types`'s source where missing:

```cpp
TEST(thunk_passes_a_block_that_does_not_fit) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Six doubles, then a Vec4 (an HFA of four floats on macOS, four v
    // registers, two left): the Vec4 goes on the stack whole (16 bytes),
    // and the last double after it too (8 bytes at 16), not in v6.
    // 1+2+3+4+5+6 + 10*(1+2+3+4) + 100*0.5 = 171.
    ...
    CHECK_EQ(result, f64_bits(171.0));
    // Windows: the fifth argument on goes on the stack, the Vec4 as a ptr
    // (4 words); SysV: the Vec4 in xmm6 and xmm7, the last double on the
    // stack (1 word).
    CHECK_EQ(stack_count, thunk_test_host(4, 1, 3));
}

TEST(thunk_returns_an_hfa_of_four) {
    // A Vec4 comes back in v0..v3 on macOS: four f32 results, 1, 2, 3, 4.
    ...
}

TEST(thunk_returns_through_the_sret_pointer) {
    // A Big (32 bytes) comes back through the pointer the call passes,
    // x8 on macOS, rdi on SysV, rcx on Windows, filled with 1, 2, 3, 4,
    // and a later argument still takes the first integer register.
    ...
}

TEST(thunk_passes_an_integer_block_that_does_not_fit) {
    // Seven s64s 1..7, then an S16 {8, 9} ([2 x i64] on macOS, one x
    // register left): on the stack whole (16 bytes), and the s64 10 after
    // it too (at 16): 3 words on macOS, x7 unused. The callee returns
    // a + 2b + ... + 7g + 8*s.a + 9*s.b + 10*h = 140 + 64 + 81 + 100 = 385.
    // SysV: g is the seventh integer, on the stack already, then the S16
    // (2 words) and h (4 words in all); Windows: the fifth argument on goes
    // on the stack, the S16 as a ptr (5 words).
    ...
    CHECK_EQ(stack_count, thunk_test_host(5, 4, 3));
}
```

The `...` bodies build the arguments and call as `thunk_passes_structs_by_value`'s shape (`thunk_test_signature`, `thunk_test_add_aggregate`, `thunk_test_call_results`); the windows and linux values follow those conventions' rules in `thunk.h`.

- [ ] **Step 2: Run them on the Mac to see them fail**

Run: `ssh mac-arm 'cd ~/rig-port/rig && bin/unit-tests thunk'`
Expected: the four new tests and `thunk_passes_structs_by_value`, `thunk_returns_two_registers` fail on the Mac.

- [ ] **Step 3: Implement blocks, sret and four results**
- [ ] **Step 4: Run the thunk tests on the Mac, then Windows' whole suite**

Expected: every `thunk` test passes on the Mac; Windows 0 failed, 0 warnings.

- [ ] **Step 5: Commit** — `git commit -m "The arm64 thunk passes and returns structs as Apple's C does"`

---

### Task 5: Unwinding through the arm64 thunk

**Files:**
- Modify: `tests/unit/test_interp.cpp` (arm64 versions of `thunk_unwinds_the_callers_registers` and `thunk_keeps_the_callers_registers`)
- Modify: `src/thunk.cpp` only if a test finds the unwind information wrong

**Interfaces:**
- Consumes: Task 3's `_rig_thunk_call`.

- [ ] **Step 1: Write the arm64 tests**

As the x86-64 ones do, from inline assembly: `thunk_unwinds_the_callers_registers` sets x19 to a known value, calls `rig_thunk_call` with a target that runs `_Unwind_Backtrace`, and checks the thunk's caller's frame as the unwinder recovers it: x19 (`_Unwind_GetGR(context, 19)`), its stack pointer (`_Unwind_GetCFA`) and its return address (`_Unwind_GetIP`) equal what the assembly noted at the call. `thunk_keeps_the_callers_registers` sets x19–x28 and d8–d15 to known values, calls a target that clobbers them all, and checks each is back after the call. `thunk_unwinds_through_the_thunk` already runs on the Mac once the thunk exists (Task 3).

- [ ] **Step 2: Run them on the Mac**

Run: `ssh mac-arm 'cd ~/rig-port/rig && bin/unit-tests thunk_unwinds && bin/unit-tests thunk_keeps'`
Expected: PASS. A failure means the `.cfi_` directives or the saves are wrong: fix the thunk (superpowers:systematic-debugging), not the test.

- [ ] **Step 3: Windows' whole suite** — Expected: 0 failed, 0 warnings.
- [ ] **Step 4: Commit** — `git commit -m "Tests of unwinding through the arm64 thunk"`

---

### Task 6: A system library at `#run` on macOS

**Files:**
- Modify: `src/library.h`, `src/library.cpp` (`tbd_install_name`; `system_library_find`'s macOS branch sets `run_file`)
- Modify: `src/interp.cpp` (`interp_no_run_file`'s macOS message)
- Test: `tests/unit/test_library.cpp`, `tests/unit/test_interp.cpp`

**Interfaces:**
- Produces:
  ```cpp
  // The install name a text-based stub (.tbd) gives its library: the value
  // of the first `install-name:` key, quotes removed; empty without one.
  String tbd_install_name(String text);
  ```
  `system_library_find` on macOS reads the `.tbd` it found (`os_read_file`) and sets `run_file` to its install name (`/usr/lib/libz.1.dylib`; `libm.tbd`'s is `/usr/lib/libSystem.B.dylib`), which dlopen finds in the system's shared cache. A `.tbd` that can't be read or has no install name leaves `run_file` empty, and a `#run` calling into it fails with:
  `#run can't call 'NAME': LIB's library PATH.tbd names no file to load (it has no install-name)`

- [ ] **Step 1: Write the failing tests**

```cpp
TEST(tbd_install_name_takes_the_first) {
    CHECK_STR(tbd_install_name(str("--- !tapi-tbd\ntbd-version:     4\ninstall-name:    '/usr/lib/libz.1.dylib'\n")),
              "/usr/lib/libz.1.dylib");
    CHECK_STR(tbd_install_name(str("install-name: \"/usr/lib/a.dylib\"\n")), "/usr/lib/a.dylib");
    CHECK_STR(tbd_install_name(str("install-name: /usr/lib/b.dylib\r\n")), "/usr/lib/b.dylib");
    CHECK_STR(tbd_install_name(str("install-name: '/a.dylib'\n--- !tapi-tbd\ninstall-name: '/b.dylib'\n")),
              "/a.dylib");
    CHECK_STR(tbd_install_name(str("--- !tapi-tbd\n")), "");
}
```

`system_library_find_takes_the_sdks_tbd` keeps its `run_file ""` for the stub with no install name and adds a `.tbd` with `install-name: '/usr/lib/libz.1.dylib'`, whose `run_file` is that. `interp_no_run_file_on_macos` calls `interp_no_run_file` with a macOS host and files whose `dynamic_file` is the `.tbd` and `run_file` empty, and checks the message above.

- [ ] **Step 2: Run them on Windows to see them fail** — Expected: `tbd_install_name` doesn't exist (a build error), then the CHECKs fail.
- [ ] **Step 3: Implement**
- [ ] **Step 4: Run on Windows (whole suite) and on the Mac** (`bin/unit-tests tbd_install_name`, `system_library`, `interp_system_library`, `interp_no_run_file`)

Expected: Windows 0 failed; the Mac's pass, `interp_system_library_*` among them unless they need glibc, which stays pending with its reason.

- [ ] **Step 5: Commit** — `git commit -m "A #run loads a macOS system library by its install name"`

---

### Task 7: The specification

**Files:**
- Modify: `docs/rig-spec.md` (10.8, "Calling C" and the paragraphs after it)

- [ ] **Step 1: Write macOS into 10.8**
  - The thunk's conventions: on macOS, Apple's arm64 convention; a struct's pieces in x0–x7 or v0–v7, one passed as a block in registers whole or on the stack whole; a result in x0 and x1, or v0 to v3 for an HFA's floats, or through the pointer passed in x8.
  - A **macOS** bullet: `libSystem.B.dylib`, which the compiler is linked with, as every program is (10.6): the C library and its maths alike; `atexit` and `pthread_atfork` are the compiler's own copies; no other library the compiler has loaded is searched (libc++'s functions aren't found).
  - The library bullet: a `#library`'s `DIR/libBASE.dylib`; a `#system_library`'s file is the install name its SDK `.tbd` names, loaded with `dlopen`, `RTLD_NOW | RTLD_LOCAL`; a function its file doesn't export is looked for in libSystem, as on Linux in libc; the new failure message.
  - Output and locale: "On Linux and macOS the compiler and every library share the C library's streams"; `uselocale` on Linux and macOS.
- [ ] **Step 2: Check the spec's own tests**

Run (Windows): `.\bin\run-tests.exe --only docs` (the spec's examples), and `.\bin\unit-tests.exe spec`
Expected: pass.

- [ ] **Step 3: Commit** — `git commit -m "The specification: #run calls C on macOS"`

---

### Task 8: What passes on macOS now

**Files:**
- Modify: `tests/macos-pending`

- [ ] **Step 1: Push the branch and open the PR as a draft** (`--base milestone/macos`)
- [ ] **Step 2: Read the macOS job**

Expected: failures are listed tests that now pass. Take each off `tests/macos-pending`.

- [ ] **Step 3: Look at what stays pending whose reason is a C call at compile time**

Run each on the Mac (`bin/run-tests --only NAME`, `bin/unit-tests NAME`). One whose cause is this part's (the thunk, finding a C function, loading a library) is fixed with a failing test first (superpowers:systematic-debugging); one whose cause is a later part's (Basic's macOS bindings, the operating system layer, glibc-only names) stays listed.

- [ ] **Step 4: Windows' whole suite, then push**

Expected: Windows 0 failed, 0 warnings; CI green on Linux and macOS.

- [ ] **Step 5: Commit** — `git commit -m "tests/macos-pending: what macOS passes now that #run calls C"`
