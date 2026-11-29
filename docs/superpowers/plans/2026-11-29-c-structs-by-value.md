# Structs and unions to and from C by value Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A struct, a union or a tagged union is passed to and returned from `#foreign` and `#c_call` procedures by value, as clang passes C's on each platform: the SysV eightbyte classes on Linux, and sizes 1, 2, 4 and 8 in a register on Windows (others by reference), with `byval` and `sret` where C has them. This works in both directions (Rig calling C, and C calling Rig's `#c_call` callbacks), for arguments and results, compiled and in `#run` (but C calling Rig in `#run`, which stays refused: Settled 3), on Windows x64 and SysV x86-64. raylib's `Color`, `Vector2`, `Rectangle` and `Matrix` are checked against C compiled by the pinned clang.

**Architecture:**
- **One classifier, `src/c_abi.cpp`.** For a C signature and a target, it says how each parameter and the result cross. Each is one of:
  - a scalar, as today;
  - one or two *pieces*, IR scalars loaded from the aggregate's bytes;
  - `byval` memory on the stack (SysV);
  - a pointer to a caller's copy (Windows);
  - ignored (SysV, size 0);
  - or, for a result, `sret`.
- **Lowering is where it happens.** Lowering is now told the target. For every C signature (a foreign procedure, a `#c_call` procedure with a body, and a call through a `#c_call` type) it emits the pieces as ordinary IR parameters, arguments and results. It marks `byval` parameters on `Ir_Param` and `sret` on `Ir_Proc`.
- **The other stages follow.** The LLVM backend maps those marks to LLVM's attributes and returns two pieces as a literal struct, as clang does. The interpreter's thunks take `byval` bytes onto the stack and read results from `rax`, `rdx`, `xmm0` and `xmm1`.
- **Rig's own convention is unchanged** (spec 10.4: aggregates by address, results through hidden pointers).
- **A test-runner mechanism for a test's own C:**
  - `tests/run/NAME.c` is compiled by the pinned clang into an object, which `rig build --link` links in (Question 1), and into a DLL or `.so`, which `bin/unit-tests --interpret --c-library` loads.
  - #257 (`#library`) reuses the runner's build step and the OS loading functions.

**Tech Stack:** C-style C++23 in `src/`, the pinned LLVM 23.1.5 C API, x86-64 assembly in `src/thunk.cpp`, freestanding C17 for the tests' C files, compiled by the pinned clang (`deps/llvm-windows/bin/clang++.exe -x c`, `deps/llvm-linux/bin/clang`), gdb and cdb.

**Spec:** GitHub issue #236 (`gh issue view 236 --comments </dev/null`). What it says is binding. Section 6 of `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md` applies, and so do that design's scope, non-goals and anti-goals:
- **Non-goals:** macOS and cross-compiling. C++ headers.
- **Anti-goals:**
  - Layouts that differ from C's without an error.
  - "A feature that works compiled but not in `#run` where C allows it."
  - Making today's programs harder.

Read also `docs/rig-spec.md` 3.9, 3.15, 3.19, 3.20, 7.6, 10.4, 10.7 and 10.8.

## Global Constraints

- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task updates the sections its behaviour changes.
  - Every user-visible change goes in `docs/rig-spec.md`, `site/features.md` and at most one `README.md` line (README line 87, Task 6).
  - No new directive or keyword, so the VS Code grammar and Appendix A are unchanged.
  - Messages are one plain sentence in the spec's style, with names quoted.
  - Code is study material. Each new function has a comment saying what it does, its edge cases and why, in the style of the file around it.
  - Wrong comments that this change makes wrong get fixed. Examples: `interp_c_functions.cpp:26-27` ("div, ldiv and lldiv return a struct, which a foreign procedure can't"), `thunk.h:21-22`, `lower.cpp:5104-5108`, `llvm_backend.cpp:154` and `:246`, `checker.cpp:113-121`, and `ir.h`'s "Memory" and `Ir_Proc` comments.
- **LLVM stays at 23.1.5.** Every expected lowering below is the pinned clang's (Facts 1–3).
- **The messages that go away and the ones that change** are listed in the PR body under `## Removed messages` and `## Changed messages`, kept up to date by each task (Decision 9).
- **Tests:**
  - Programs in `tests/run` are run compiled, then interpreted, by `bin/run-tests`. A test with its own C has a `NAME.c` (Task 5).
  - Refusals go in `tests/errors`. Unit tests go in `tests/unit`. The debugger tests are in `tests/debug` (Task 6).
  - Generate each expected file once the behaviour is right, then read it line by line against this plan. Use LF line endings.
  - No test prints an address, `OS`, or anything else that differs between the hosts.
- **Both hosts, debug and release, for every commit.** Windows before the push, Linux right after. A Linux failure is fixed in a new commit. Debugger tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\236`): `$env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat`, then `.\bin\unit-tests.exe` and `.\bin\run-tests.exe`. A single unit test: `.\bin\unit-tests.exe NAME`.
  - **Linux** (WSL, worktree `~/rig-wt/236`, made with `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/236 issue/236-c-structs-by-value`; never through `/mnt/c`), from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl -e bash -s <<'EOF'
    cd ~/rig-wt/236 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    EOF
    ```
    `RIG_LLVM_DIR` is exported, not given to `build.sh` alone: neither worktree has a `deps/`, and from Task 5 on `bin/run-tests` finds the pinned clang through it (Decision 8). On Windows the `$env:` assignment already lasts for the session.
  - Before the final review, run `build.bat release` and `./build.sh release`, each followed by both test programs. Then run `cd site && npm ci && npm run docs:build`, since `site/features.md` changes.
- **Work flow:**
  - Branch `issue/236-c-structs-by-value`, worktree `C:\dev\rig-wt\236`, from `main` at 2facc45 or later. This plan is the first commit, as `docs/superpowers/plans/2026-11-29-c-structs-by-value.md`.
  - Push and open a draft PR at once:
    - Body: `Fixes #236`, then `## Removed messages`, `## Changed messages` and `## Limitations` (Facts 9).
    - Labels `language` and `compiler`, plus the release-notes category label. Milestone `6: Libraries`.
  - Push after each commit. When `main` moves (#252 lands), run `git merge origin/main`: a merge commit, never a rebase.
  - **Commits:**
    - A summary line of at most 72 characters, in the imperative, then a blank line, an optional body, and nothing else.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.name` and `git config user.email` first: never the work address.
    - No mention of an assistant, of the tool that wrote the code, or of a session, anywhere: code, comments, tests, docs, commits, the PR. No `Co-Authored-By`, no `Claude-Session` or other trailers.
  - Each task gets an independent review before the next starts, and the whole branch gets one before the PR is marked ready. Every code and test finding is fixed, minor ones included. Doc polish never holds the PR: it becomes issues labelled `documentation`.
- **Parallel work with #252 (module scopes).**
  - #252 changes:
    - the checker's name lookup (`checker.cpp`, `check_expr.cpp`, `checker.h`);
    - `load.cpp`;
    - symbol naming (`lower.cpp`'s `proc_symbol`);
    - debug naming (`llvm_backend.cpp`'s namespaces).
  - This plan stays out of those functions. It still touches these same files:
    - `checker.cpp`: only `check_c_part` and its comment, `checker.cpp:110-155`;
    - `lower.cpp`: `declare_proc`, `lower_body`, `signature_of`, `lower_call_results` and `AST_RETURN`;
    - `llvm_backend.cpp`: function types, attributes, `debug_signature` and `declare_variables`;
    - `docs/rig-spec.md`, `site/features.md` and `CONTRIBUTING.md`;
    - `tests/runner.cpp`, `tests/unit/test_checker.cpp`, `test_ir.cpp`, `test_llvm.cpp` and `helpers.cpp`.
  - Expect textual conflicts there, and merge them by hand.

## Facts (verified at 2facc45)

1. **clang's lowering, x86_64-unknown-linux-gnu** (`clang++ -x c -O1 -S -emit-llvm`, the probes in the scratchpad's `probe236plan/`). Each line is a C type, then its parameter, then its result.

   **Pieces in registers:**
   - `struct{uchar r,g,b,a}` (Color, 4 bytes): `i32` / `i32`.
   - `{float x,y}` (Vector2): `<2 x float>` / same.
   - `{float x,y,z}` (12 bytes): `<2 x float>, float` / `{ <2 x float>, float }`.
   - `{float x,y,w,h}` (Rectangle): `<2 x float>, <2 x float>`.
   - Sizes 1 to 8 of chars or shorts: `i8 i16 i24 i32 i40 i48 i56 i64`.
   - Integers:
     - `{i64; i32}`: `{ i64, i32 }`;
     - `{i64; i64}`: `{ i64, i64 }`.
   - Doubles and mixes:
     - `{double}`: `double`;
     - `{double, double}`: `double, double`;
     - `{i64; double}`: `i64, double`;
     - `{double; i64}`: `double, i64`.
   - Floats and ints sharing an eightbyte:
     - `{float; int}`: `i64`;
     - `{int; float; double}`: `i64, double`;
     - `{char; double}` (padding): `i8, double`.
   - Unions:
     - `union{int; float}`: `i32`;
     - `union{double; i64}`: `i64`;
     - `union{float[2]; double}`: `double`;
     - `{union{float;int}; float}`: `i64`.
   - `{Vector2 a, b}`: `<2 x float>, <2 x float>`.
   - Tags with unions:
     - `{uchar tag; union{float;int}}`: `i64`;
     - `{uchar tag; union{double;i64}}`: `{ i8, i64 }`.
   - Pointers:
     - `{void*}`: `ptr`;
     - `{void*; i64}`: `ptr, i64`.
   - `{float[3]; int}`: `<2 x float>, i64`.
   - `{_Bool; float}`: `i64`.

   **Memory (`byval` and `sret`):** `{float m[16]}` (Matrix), `{i64 a,b; int c}` (24 bytes) and `{i64 a,b,c,d}` take `ptr byval(%T) align 8` and return through `sret(%T)`.

   **Empty:** an empty struct is ignored, as a parameter and as a result (`void @id_Empty()`).

   **Running out of registers:** a struct is classified whole against the registers still free.
   - `late(5 x i64, S16, S8)`: `i64 x5, ptr byval(S16), i64`. S16 goes on the stack, and S8 still takes `r9`.
   - `mixed(7 x double, i64, DI, DI)`: `..., double, i64, ptr byval(DI)`. The first DI takes `xmm7` and `rsi`, and the second goes on the stack.
   - `sret_regs(5 x i64, S16) -> S24`: `ptr sret, i64 x5, ptr byval(S16)`. The sret pointer uses `rdi`.
   - `four_rects(5 x Rectangle)`: 8 `<2 x float>`, then `ptr byval(Rectangle)`.
   - `exhaust_sse1(7 x double, Vector2)`: `..., <2 x float>`.

   **Variadic:** `int vfix(Vector2, const char *, ...)` is `<2 x float>, ptr, ...`.

2. **clang's lowering, x86_64-pc-windows-msvc** (the same file):
   - Sizes 1, 2, 4 and 8 go in an integer register as `i8`, `i16`, `i32`, `i64`, whatever the fields: `{float x,y}` is `i64`, `{double}` is `i64`, `union{float[2]; double}` is `i64`, Color is `i32`, the 8-byte tagged struct is `i64` and `{void*}` is `i64`.
   - Every other size is passed as `ptr dead_on_return` to a copy the caller makes, and returned through `sret`. That covers 3, 5, 6, 7, 12, 16, 24, 32 and 64 bytes.
   - Parameters are placed by position (`late` is `i64 x5, ptr, i64`).
   - **Empty structs:** an empty C struct is **4 bytes** in MSVC's C (`sizeof` is 4), and is passed as `i32`. Rig's is 0 bytes (spec 3.9).
3. **Two-piece results in LLVM.** A literal struct return `{ i64, i64 }`, `{ double, double }`, `{ i64, double }` or `{ double, i64 }` comes back in `rax:rdx`, `xmm0:xmm1`, `rax:xmm0` and `xmm0:rax`, as clang's C code expects. So two pieces are one LLVM struct result, as Rig's several results already are (`llvm_backend.cpp:151-159`).
4. **The libc functions that take or return structs**, linked and run from C with Rig's runtime libraries:
   - On Windows: `lld-link /entry:mainCRTStartup ... bin/rig_runtime.lib bin/ucrtbase.lib bin/kernel32.lib`.
   - On Linux: with libm.
   - Both print `csqrtf(-4+0i) = 0 2`, `csqrt(-9) = 0 3`, `cabs(3+4i) = 5`, `cabsf(6+8i) = 10`, `lldiv(17,5) = 3 2`, `div(-17,5) = -3 -2`.

   Where each comes from:
   - `bin/ucrtbase.lib` names `csqrt`, `csqrtf`, `cabs`, `cabsf`, `lldiv`, `ldiv`, `imaxdiv` and `_Cbuild`.
   - UCRT's `_Dcomplex` is `{double _Val[2]}`, 16 bytes, passed by reference. `_Fcomplex` is `{float _Val[2]}`, 8 bytes, in `rax`. glibc's `double complex` is classified as `{double, double}`, and `float complex` as `{float, float}`.
   - `ldiv_t` is `{long, long}`: 8 bytes on Windows (a `long` is 32 bits there) and 16 on Linux.
   - At compile time, Windows takes `div`, `ldiv` and `lldiv` from the compiler's own C library (`interp_c_functions.cpp`), and the complex functions from `ucrtbase.dll` (`os_windows.cpp:664-672`). Linux takes them from libc and libm.
5. **rig 0.5.0 today** (`bin\rig.exe check`): `f1 :: (v: Vec2) -> float32 #foreign libc;` and its kin give:
   - `a foreign procedure can't take a 'Vec2' yet; pass a pointer to it`, and the same for a union `'Value'` and a tagged union `'Shape'`;
   - `a foreign procedure can't return a 'Vec2' yet`, and `... 'Shape' yet`;
   - `a #c_call procedure can't take a 'Vec2' yet; pass a pointer to it`, and `... can't return a 'Vec2' yet`, on a `#c_call` body and on a `#c_call` type;
   - for arrays and strings, `a foreign procedure can't take a '[3]int'; pass its .data`, `... can't return a 'string' yet` and `... can't return a '[2]int' yet`;
   - for a struct through `...`, `argument 2 of 'printf' has type 'Vec2', which C's '...' can't take; pass a pointer to it`.

   They come from `check_c_part`, `checker.cpp:135-155`, called at `:185` (procedure types), `:3718` (parameters) and `:3752` (results). Unit tests pin them at `test_checker.cpp:3117-3118`, `3938-3939`, `4199`, `4800-4808` and `10858-10861`. Spec 7.2 (`rig-spec.md:3215`) also cites one: a foreign or `#c_call` procedure "can't take a struct (`a #c_call procedure can't take a 'Source_Code_Location' yet; pass a pointer to it`)", which is today's only bar to a `#caller_location` default on one. `tests/errors` has them in `c_call_signature.err:1,4`, `resizable_array_refused.err:4`, `tagged_union_declarations.err:13` and `union_uses.err:1`.
6. **Where the convention lives today:**
   - **Lowering:**
     - `declare_proc` (`lower.cpp:5087-5160`) gives an aggregate parameter a `ptr` and an aggregate result a hidden `ptr` first.
     - `signature_of` (`:2342-2357`) does the same for a procedure type.
     - `lower_call_results` (`:2844-2976`) passes `pass_argument`'s copy (`:2359-2364`) and gathers hidden result temporaries.
     - `lower_body` (`:5199-5300`) numbers the visible parameters as `first + k`, an aggregate one as `IR_VAR_ADDRESS`.
     - `AST_RETURN` (`:3980-4004`) copies aggregates into `hidden++`.
     - `aggregate_results` is at `:1041`, `takes_context` at `:1064` and `type_takes_context` at `:1085`.
     - The compile-time world's lowering is `ir_lowering_new` (`lower.cpp:5444`), called by `run.cpp`'s `make_parts` (`:130`); `check_run.cpp` lowers nothing.
   - **The IR:** `Ir_Param {type, ext}` is at `ir.h:431`, `Ir_Proc` at `ir.h:486`, and `ir_lower(Ast_File*, Diagnostics*, Arena*, bool)` at `ir.h:633`. Lowering has no target; `enum Target` lives in `llvm_backend.h:41`. `Ir_Proc.source_results` is filled only for a procedure with a body (`declare_proc`) and for `signature_of`'s: a foreign procedure has none.
   - **The backend:**
     - `return_type` asserts that a foreign procedure has one result at most (`llvm_backend.cpp:156`);
     - `mark_result_pointer` derives `sret`, and its size, from `source_results` (`:250-262`);
     - `debug_signature` turns aggregates into pointers (`:1186-1213`);
     - `result_pointers` and `declare_variables` are at `:1337` and `:1739-1830`. `declare_variables` asserts that each of the first `result_pointers(p)` parameters is a `ptr`;
     - `declare_foreign_functions` is at `:2073-2095`;
     - calls are at `:1470` and returns at `:1595`.
   - **The interpreter:**
     - `Thunk_Call` (`thunk.h:31-40`) keeps only `rax` and `xmm0`, and `thunk_place` (`thunk.cpp:198-244`) takes scalars.
     - `interp_call_c` (`interp.cpp:384-402`) reads one result, and `IR_CALL` sets later results to 0 (`:641-643`).
     - `interp_run` of a foreign procedure reads one result too (`:961-975`).
     - `os_find_c_function` is at `os_windows.cpp:664` and `os_linux.cpp:530`.
7. **Tests today.**
   - `tests/runner.cpp`:
     - `run_test` (`:672`) builds with `.flags` (`add_flags`, `:545`);
     - `interpreted_test` (`:704`) runs `bin/unit-tests --interpret`, with `NAME.interp.err` for a program that hands C a Rig procedure;
     - `main` is at `:4083`.
     - rig's command line, right and wrong, is tested here, not in `tests/unit/test_driver.cpp` (which tests only `program_name` and `executable_path`): `COMMAND_CASES` (`:2107`), rig check's cases (`:3327`, whose first pins both usage lines) and `build_program_options_test` (`:1009`, a build program's `-o` and `--no-bounds-checks`). `command_build` (`driver.cpp:627`) parses its words inline; there are no parse helpers. The usage is `src/main.cpp:7`, pinned at `runner.cpp:2108`, `:2109` and `:3336`.
   - `link_executable` takes a list of objects (`link.h`, `driver.cpp:387-392`), so another object is one `array_add`. On Windows the objects come before `rig_runtime.lib`; on Linux after `rig_runtime.o` and before `libc.so.6` (`link.h:60-80`, spec 10.6).
   - `tests/unit/test_interp.cpp:1898-2690` is the thunk tests: `thunk_test_add`/`thunk_test_call` (`:1915`, `:1926`) call C through `thunk_place`/`rig_thunk_call`/`thunk_result`, clang-compiled C++ functions from `:2141`.
   - `tests/unit/test_llvm.cpp` lowers once and emits for both targets (`lower_tokens`, then `llvm_ir_text(..., TARGET_LINUX_X64, ...)`).
8. **Building the test's C with only what Rig ships** (verified):
   - **Windows:** `clang++.exe -x c -O2 -ffreestanding --target=x86_64-pc-windows-msvc -c`. Then `bin\lld-link.exe /nologo /dll /noentry /nodefaultlib /out:X.dll X.obj fltused.obj bin\ucrtbase.lib bin\kernel32.lib` makes a DLL.
     - Floating-point code needs `_fltused`. `rig_runtime.lib` defines it, but in the object that also holds `mainCRTStartup`, which then wants `main`. So the DLL needs a one-line stub, `int _fltused = 0x9875;`.
     - A `__declspec(dllexport)` in the object linked into an `.exe` would give the `.exe` an export table, so the export is a macro the runner sets for the DLL build only.
   - **Linux:** `clang -O2 -ffreestanding -fPIC -c`, then `bin/ld.lld -shared -o libX.so X.o` (no `-fuse-ld`: the pinned bin has no `ld.lld` beside clang).
     - `dlopen` and a call of `Vector2 add_v(Vector2, Vector2)` work.
     - The pinned clang needs libstdc++, libgcc_s, libm and libz (`ldd`). CI's `debian:stable-slim` step already runs `ld.lld`, which needs libz, and `rig`, which needs libstdc++.
9. **Limitations found** (for the PR body's `## Limitations`):
   - **C can't call Rig at compile time** (spec 10.8: `a Rig procedure can't be passed to C at compile time, for now`), so callbacks stay compiled-only. Interpreted, the callback test stops with that refusal (`.interp.err`). Lifting the refusal needs native trampolines into a re-entrant interpreter (Question 3).
   - **Empty structs:** on Windows, MSVC's C gives an empty struct 4 bytes and Rig 0. Rig passes a size-0 aggregate as the issue's rule says ("anything else is passed as a pointer to a copy"): by reference on Windows, and ignored on Linux, as clang does.
   - **Pieces are typed `i64` or `f64` per SysV eightbyte**, not clang's `i24`, `i40` or `<2 x float>`: the IR has no such types. The registers and stack slots are the same (an eightbyte's upper bits are undefined in both). On Windows a piece is exactly clang's `iN`.
   - **A Rig procedure inside a struct passed by value at compile time isn't refused.** Its address goes as an integer piece or in memory, so C faults if it calls it, as spec 10.8 says of one "stored in memory".
   - **Variadic arguments:** a struct through C's `...` stays refused (Question 2).
   - **Types Rig doesn't have:** `long double`, `__int128`, `__m128` and over-aligned or packed structs don't exist in Rig, so no class for them (`SSEUP`, `X87`) is implemented.
   - **The debugger:** cdb's `.call` can't pass a struct by value, so the debugger test calls by value only in gdb.

## Decisions this plan makes

1. **What passes by value:** a struct (a generic instance too), a union, and a tagged union (as spec 3.20's C struct of its tag and an anonymous union of its members). This covers parameters and results of foreign procedures, `#c_call` procedures and `#c_call` procedure types.
   - Spec 3.20 refuses a tagged union "for now, as a struct isn't", so it comes with structs.
   - Arrays, views, resizable arrays and strings stay refused at the top level, with today's messages.
   - A struct whose fields are any of those passes, as the C struct of its layout: a `string` field is `{int64_t count; uint8_t *data;}`. That is what a pointer to it already gives C (spec 7.6).
2. **The SysV classifier** is clang's for the types Rig has:
   - **Size over 16 bytes:** MEMORY.
   - **Otherwise each eightbyte merges its fields' classes:**
     - an integer, `bool`, enum, pointer or procedure is INTEGER;
     - `float32` and `float64` are SSE;
     - nothing is NO_CLASS;
     - INTEGER wins over SSE.
     - Arrays count by element, unions by member, nested structs by field. A tagged union's tag is an INTEGER field at 0 and its members are fields at their offset. A `void` member and a size-0 field add nothing.
   - **Size 0:** ignored.
   - **Running out of registers:** parameters are classified in order against 6 integer and 8 SSE registers.
     - A scalar takes one of its kind while one is left (a scalar out of registers goes on the stack and takes none).
     - An aggregate that doesn't fit whole goes to MEMORY (`byval`) and takes none.
     - An `sret` result takes one integer register first.
   - **Results:** a result's pieces always fit (`rax`/`rdx`, `xmm0`/`xmm1`).
3. **Piece types:**
   - SysV: `IR_I64` for an INTEGER eightbyte, `IR_F64` for an SSE one (Facts 9), loaded from and stored to offsets 0 and 8.
   - Windows: one piece, `IR_I8`, `IR_I16`, `IR_I32` or `IR_I64`, of the aggregate's size.
   - Pieces have `IR_EXT_NONE`.
   - **The temporary:** on SysV a piece is read from, or written to, a temporary of the aggregate's size rounded up to 8, aligned to 8, whenever the size isn't a multiple of 8. On either target an argument aligned below its piece's scalar (a Vector2, aligned to 4, read as an `f64` or `i64`; a Color, aligned to 1, read as an `i32`) is copied into such a temporary too, since an IR load assumes its scalar's alignment. Otherwise no temporary is needed: on Windows a piece is exactly the aggregate's size. So no piece reads or writes past the value's own bytes, or from bytes aligned less than it.
4. **IR additions** (`ir.h`):
   - `Ir_Param.byval` (`s64`, since a struct may be up to `TYPE_MAX_SIZE`) is the bytes of a SysV MEMORY aggregate, passed as a `ptr` to them and copied onto the stack by the call. It is 0 otherwise.
   - `Ir_Proc.c_abi` is true for a C signature (foreign, `#c_call` body, or a `#c_call` type's `signature_of`). `Ir_Proc.sret` means its first parameter is the hidden result pointer C passes (meaningful only with `c_abi`; a Rig procedure's stays derived from `source_results`, as today).
   - A C signature's `source_results` holds its result's Rig type, a foreign procedure's too (which has none today, Facts 6), so the backend sizes `sret([N x i8])` from `source_results[0]->size` as `mark_result_pointer` does.
   - `Ir_Module.target` is what lowering classified for. `Ir_Module.uses_c_abi` is set when any C signature has an aggregate. When `uses_c_abi` is set and `target` isn't theirs, `llvm_ir_text` and `llvm_emit_object` return false with `the module was lowered for TARGET` in `error`, and the interpreter asserts. Most tests lower once and emit for both targets, and they keep working, since they have no C aggregates.
   - `ir_print` writes a `byval` parameter as `ptr byval(N)` and an `sret` one as `ptr sret`. Every Rig procedure prints as today.
5. **Lowering of a C signature** (Interfaces in Task 2):
   - **At a call:**
     - a PIECES argument is its pieces, loaded after the value is worked out;
     - a MEMORY or REFERENCE argument is `pass_argument`'s copy;
     - an IGNORED one is worked out and then dropped;
     - a PIECES result is stored into a temporary (Decision 3), which is the call's value;
     - an `sret` result is today's hidden temporary.
   - **In a body (`#c_call`):** each aggregate parameter is a local of its own (Decision 3's size), filled in the prologue. Pieces are stored into it, and MEMORY and REFERENCE are copied from the pointer. It is an `IR_VAR_SLOT` of the struct's type, `arg` k, so a debugger shows it by value, as clang's `-O0` does with coerced arguments.
   - **`return`** of a PIECES result puts the value into a temporary, runs the defers, loads the pieces and returns them. An `sret` result is today's copy into parameter 0. No `#c_call` procedure takes the context, so its hidden parameters are only the `sret` pointer.
6. **The backend:**
   - `byval` gives `byval([N x i8]) align 8` on the function and on each call. `sret` gives `sret([N x i8])` on parameter 1, from `p->sret` for a C signature.
   - Two pieces are an LLVM literal struct result (Fact 3), and `return_type`'s assertion becomes `!p->is_foreign || p->c_abi`.
   - **Debug information** of a C signature (a `#c_call` or foreign procedure, or a `#c_call` procedure type) describes aggregates by value, as C's does. A parameter is of its struct type, the result is the struct, and there is no `result$`.
7. **The interpreter:**
   - `Thunk_Call` gains `rdx` (offset 160) and `xmm1` (168), stored after the call by both thunks.
   - `thunk_place` takes each argument's `byval` size. On SysV it copies those bytes onto the stack as `ceil(size/8)` slots, in argument order, using no register. Windows never has one.
   - `thunk_results(call, results, count, out)` gives each result from the next register of its kind: integers from `rax` then `rdx`, floats from `xmm0` then `xmm1`.
8. **Tests with their own C** (Task 5):
   - `tests/run/NAME.c`, which includes no header, is compiled by the pinned clang:
     - once with `-DRIG_TEST_EXPORT=` into `.build/tests/NAME_c.obj` (Windows) or `.o` (Linux), which `rig build` is given with `--link` (Question 1);
     - once with `-DRIG_TEST_EXPORT=__declspec(dllexport)` (Windows) or empty (Linux, with `-fPIC`) into `.build/tests/NAME_c.dll` (with the `_fltused` stub, `ucrtbase.lib` and `kernel32.lib`) or `.build/tests/libNAME_c.so`, which `bin/unit-tests --interpret` is given with `--c-library PATH`.
   - Every compile and link is checked. A failure fails that test, with clang's or the linker's stderr in the reason.
   - The flags are `-x c -std=c17 -O2 -ffreestanding -Wall -Werror -c`, and `--target=x86_64-pc-windows-msvc` on Windows.
   - The runner finds clang in `$RIG_LLVM_DIR/bin`, or else in `deps/llvm-windows/bin` or `deps/llvm-linux/bin`: `clang++.exe`, run with `-x c`, on Windows (the pinned bin has no `clang.exe`), and `clang` on Linux. It finds the linkers beside RIG (`lld-link.exe`, `ld.lld`), and the import libraries beside RIG too.
   - Functions of a test's C are named `rig_test_*`, so none shadows the C library.
9. **Messages.**
   - **Removed:**
     - `a foreign procedure can't take a 'T' yet; pass a pointer to it`;
     - `a foreign procedure can't return a 'T' yet`, for structs, unions and tagged unions;
     - `a #c_call procedure can't take a 'T' yet; pass a pointer to it`;
     - `a #c_call procedure can't return a 'T' yet`.
   - **Changed:** the result messages that stay lose `yet`, since nothing more is coming. These are `a foreign procedure can't return a '[2]int'`, `... '[]int'`, `... '[..]int'` and `... 'string'`, and the same for `#c_call`.
   - The parameter messages for arrays, views, resizable arrays and strings are unchanged. So is the `...` message (Question 2).
   - **Changed behaviour:** a foreign or `#c_call` procedure may now take a `#caller_location` default (spec 7.2), whose only bar was the struct refusal; it is passed by value as any struct.
10. **`bin/unit-tests --interpret FILE.rig [--no-bounds-checks] [--c-library PATH]... [-- ARGS...]`:**
    - Each `--c-library` is loaded before checking (`os_load_library`). A failure is `unit-tests: error: cannot load 'PATH': REASON`, status 1.
    - Its functions are found after the C library's (`interp_c_function`, through `interp_add_c_library`), so a test can't shadow libc. #257 builds `#library`'s dynamic loading on the same two OS functions.
    - `bin/unit-tests` doesn't ship (CONTRIBUTING.md:120), so this is a test-tool change, documented in spec 10.8's paragraph on the test mode and in CONTRIBUTING.md.

## Review Focus

1. **A struct that doesn't fit in the registers left** goes to the stack whole, while later arguments still take registers. Examples: the `late`, `mixed` and `sret_regs` shapes of Fact 1, and the fifth `Rectangle`. A reasonable person expects C to receive every field. Tests: Task 1 (`c_abi_runs_out_of_registers_like_clang`) and Task 5 (`rig_test_late`, `rig_test_mixed`, `rig_test_sret_regs`, `rig_test_five_rects`, called both ways).
2. **Unions mixing ints and floats, and tagged unions with float members**, classify INTEGER on SysV (`union{int; float}` is `i32`, `{u8 tag; union{f64; s64}}` is `i8, i64`). One taken as SSE would put the bits in `xmm0` where C reads `rax`. Tests: Task 1's table, and Task 5's `UIF`, `UDI`, `UFD`, `Tagged` and `Tagged16`.
3. **Sizes that aren't a multiple of 8** (3, 5, 6, 7 and 12 bytes) mustn't write past the destination. A result assigned into an element of `[3]S3` leaves the elements beside it alone, compiled and interpreted. Tests: Task 2 (`ir_reads_short_aggregates_through_a_temporary`) and Task 3 (`c_call_by_value.rig`'s `[3]S3` line).
4. **A struct named in a `#c_call` type before its layout is known** checks, lowers and runs. Two forms: `Node :: struct { value: int; visit: (n: Node) -> int #c_call; }`, and a generic instance named only there, `apply: (p: Pair(float32)) -> float32 #c_call`. Test: Task 3 (`c_call_by_value.rig`'s `Node` and `Pair` lines).
5. **On Windows an 8-byte all-float struct goes in an integer register** (`Vector2`, `{double}` and `union{[2]f32; f64}` are `i64` in `rcx` and `rax`, never `xmm0`). Tests: Task 1's Windows table, Task 4 (`thunk_passes_structs_by_value`, Windows rows) and Task 5 (`rig_test_check_vector2`, `rig_test_make_d1`).

---

### Task 1: The C classifier

**Spec sections:** none yet (internal); Task 2 writes what users see.

**Files:**
- Create: `src/c_abi.h`, `src/c_abi.cpp`, `tests/unit/test_c_abi.cpp`
- Modify:
  - `src/all.cpp`: `#include "c_abi.cpp"` after `ir.cpp`.
  - `tests/unit/unit.cpp`: include `test_c_abi.cpp` after `test_ir.cpp`.
  - `src/ir.h` and `src/llvm_backend.h`: move `enum Target` and the `target_host()` declaration from `llvm_backend.h:41-47` to `ir.h`. `target_triple` stays, and so does `target_host`'s definition (`llvm_backend.cpp:17`). `load.cpp:9-13`'s comment names `llvm_backend.h` as `target_host()`'s home: it becomes `ir.h` (a one-word change in a file #252 changes; merge by hand).

**Interfaces:**
- Produces:
```cpp
// c_abi.h
enum C_Pass : u8 {
    C_PASS_SCALAR,     // not an aggregate: as Rig passes it, ir_type_of / ir_ext_of
    C_PASS_PIECES,     // in registers: piece_count IR scalars at offsets 0 and 8 (Decision 3)
    C_PASS_MEMORY,     // SysV: a parameter as ptr byval(size); a result through sret
    C_PASS_REFERENCE,  // Windows: a parameter as a ptr to the caller's copy; a result through sret
    C_PASS_IGNORED,    // SysV, size 0: nothing passed or returned
};
struct C_Part {
    C_Pass pass;
    s32 piece_count;   // C_PASS_PIECES: 1 or 2
    Ir_Type pieces[2];
};
struct C_Signature {
    Array<C_Part> params;  // one per Rig parameter, in order
    C_Part result;         // C_PASS_SCALAR with no type when there's none
    bool has_result;
    bool sret;             // result is MEMORY or REFERENCE: a hidden first ptr parameter
};
// How C passes `params` and `result` (null: none) on target t. Every aggregate given is laid out.
C_Signature c_signature(Target t, Type **params, s64 param_count, Type *result);
void c_signature_free(C_Signature *s);
// SysV alone: the eightbytes' pieces of aggregate t, 1 or 2; 0 for MEMORY (over 16 bytes), and for size 0.
s32 c_sysv_pieces(Type *t, Ir_Type pieces[2]);
// The bytes a PIECES aggregate's temporary has: its size rounded up to 8 on SysV, its size on Windows.
s64 c_piece_bytes(Target t, Type *aggregate);
```

- [ ] **Step 1: Write the failing tests** in `test_c_abi.cpp`. Each declares its types in Rig with Preload, checks the source, takes the `Type *` by name, and calls `c_signature`.
  - `c_abi_classifies_like_clang_on_linux`. Each row is a type, then its parameter's `C_Part`, from Fact 1:
    - `Color :: struct { r: u8; g: u8; b: u8; a: u8; }`: PIECES `[i64]`
    - `Vector2 :: struct { x: float32; y: float32; }`: `[f64]`
    - `Vector3`, three `float32` fields: `[f64, f64]`
    - `Rectangle :: struct { x: float32; y: float32; width: float32; height: float32; }`: `[f64, f64]`
    - `Matrix :: struct { m0 ... m15: float32; }`: MEMORY
    - `S1`/`S2`/`S3`/`S5`/`S6`/`S7`, as `[N]u8` or `[3]s16` fields: `[i64]`
    - `S12 :: struct { a: s64; b: s32; }`: `[i64, i64]`
    - `S16` `{s64, s64}`: `[i64, i64]`
    - `S24`, `S32`: MEMORY
    - `D1 {f64}`: `[f64]`
    - `D2`: `[f64, f64]`
    - `ID`: `[i64, f64]`
    - `DI`: `[f64, i64]`
    - `FI {f32, s32}`: `[i64]`
    - `IFD {s32, f32, f64}`: `[i64, f64]`
    - `Pad {u8, f64}`: `[i64, f64]`
    - `UIF :: union { i: s32; f: float32; }`: `[i64]`
    - `UDI :: union { d: float64; i: s64; }`: `[i64]`
    - `UFD :: union { f: [2]float32; d: float64; }`: `[f64]`
    - `SU :: struct { union { f: float32; i: s32; }; g: float32; }`: `[i64]`
    - `NV {Vector2, Vector2}`: `[f64, f64]`
    - `Tagged :: union #tagged { f: float32; i: s32; }`: `[i64]`
    - `Tagged16 :: union #tagged { d: float64; i: s64; }`: `[i64, i64]`
    - `P1 {*void}`: `[i64]`
    - `PN {*void, s64}`: `[i64, i64]`
    - `F3I {[3]float32, s32}`: `[f64, i64]`
    - `BF {bool, float32}`: `[i64]`
    - `Empty :: struct {}`: IGNORED
    - `EF {e: Empty; f: float32;}`: `[f64]`
    - `Names {s: string}`: `[i64, i64]`
    - `Flagged {k: Kind; f: float32}`, with `Kind :: enum u8 { A; B; }` declared at the top level (an enum is declared only there): `[i64]`
    - `Shape :: union #tagged { on: void; off: void; }` (1 byte): `[i64]`
    - Results: the same types as results give the same parts, with MEMORY results setting `sret`. `Empty` as a result is IGNORED and `has_result` is false.
  - `c_abi_classifies_like_clang_on_windows`, from Fact 2:
    - sizes 1, 2, 4, 8 are PIECES of `[i8]`, `[i16]`, `[i32]`, `[i64]`: `Color` `[i32]`, `Vector2` `[i64]`, `D1` `[i64]`, `UFD` `[i64]`, `Tagged` `[i64]`, `P1` `[i64]`, `S1` `[i8]`, `S2` `[i16]`;
    - every other size, `Empty` (0) included, is REFERENCE, and `sret` as a result.
  - `c_abi_runs_out_of_registers_like_clang` (Review Focus 1). On Linux:
    - `(s64 x5, S16, S8)`: S16 MEMORY, S8 `[i64]`;
    - `(f64 x7, s64, DI, DI)`: the first DI `[f64, i64]`, the second MEMORY;
    - `(s64 x5, S16) -> S24`: `sret`, S16 MEMORY;
    - `(f64 x7, Vector2)`: `[f64]`;
    - 5 `Rectangle`s: the fifth MEMORY, the others PIECES.

    On Windows, every one by position: the S16s and DIs are REFERENCE, and S8 is `[i64]`.
  - `c_abi_scalars_are_unchanged`: `(s8, u16, f32, *void, bool) -> s16` gives every part SCALAR on both targets, and `sret` false.
- [ ] **Step 2: Run** `bin/unit-tests c_abi`. Expected: FAIL, since `c_signature` isn't defined (the build fails).
- [ ] **Step 3: Implement** `c_abi.h` and `c_abi.cpp`, with Decision 2's algorithm.
  - The eightbyte walk recurses over fields with their offsets. A tagged union adds its tag (`Type.tag_type`, at 0), since its `fields` are only its members.
  - Each function's comment cites clang's `X86_64ABIInfo::classify` and Microsoft's rule, and this plan's Facts 1–2.
  - Move `Target`.
- [ ] **Step 4: Run** the unit tests, all of them, on both hosts. Expected: PASS.
- [ ] **Step 5: Commit** `Classify C parameters and results as clang does`. Push.

### Task 2: Lowering C signatures, and the checker's refusals

**Spec sections:**
- 7.6:
  - the table gains a row: a struct, a union or a tagged union is C's struct or union of its layout, by value;
  - the paragraph at `rig-spec.md:3323` says what stays refused, with Decision 9's messages;
  - the `#c_call` paragraph at `:3419` changes its messages.
- 3.15 (a `#c_call` type's aggregates are C's), 3.19's and 3.20's **C.** paragraphs (by value now), 3.9 (a struct by value to C, section 7.6).
- 7.2's `#caller_location` sentence (`rig-spec.md:3215`), which cites a removed message: a foreign or `#c_call` procedure may take one now (Decision 9).
- No runnable example yet (the backend is Task 3).

**Files:**
- Modify:
  - `src/checker.cpp:110-155` (`check_c_part`: TYPE_STRUCT passes; results lose " yet");
  - `src/ir.h` (Decision 4; `ir_lower` gains `Target target = target_host()`);
  - `src/ir.cpp` (printing);
  - `src/lower.cpp` (`Lowering.target`; `declare_proc`, `signature_of`, `aggregate_results`, which becomes `result_pointers(Lowering*, Ast_Proc*)`, `lower_call_results`, `lower_body`, `AST_RETURN`, and the lowering header's C paragraphs);
  - `ir_lowering_new` in `src/lower.cpp` (the compile-time world's lowering, `run.cpp:130`, is lowered for `target_host()`: the interpreter calls the host's C);
  - `tests/unit/helpers.cpp` (`lower_tokens`, `lower_file` and `lower_source` gain an optional `Target`).
- Modify tests:
  - `tests/unit/test_checker.cpp:3117-3118, 3938-3939, 4199, 4800-4808, 10858-10861`;
  - `tests/errors/c_call_signature.{rig,err}`, `resizable_array_refused.err`, `tagged_union_declarations.{rig,err}`, `union_uses.{rig,err}`. Drop the lines that no longer err; a `.rig` keeps its other mistakes.
- Create: `tests/errors/c_refused_by_value.rig`, `.err`
- Test: `tests/unit/test_ir.cpp`, `tests/unit/test_run.cpp`

**Interfaces:**
- Consumes: Task 1's `c_signature`, `C_Part`, `c_piece_bytes`, `Target`.
- Produces (lower.cpp, static):
```cpp
// The C signature of `proc` (foreign or #c_call) or of #c_call type t, on l->target.
static C_Signature c_signature_of_proc(Lowering *l, Ast_Proc *proc);
static C_Signature c_signature_of_type(Lowering *l, Type *t);
// Adds the IR parameters and results of signature s for `params`/`result` to p: the sret ptr first, then each
// part's pieces, byval ptr or reference ptr; sets p->c_abi, p->sret, l->module->uses_c_abi. declare_proc and
// signature_of both call it, so a direct call and a call through a value agree.
static void add_c_signature(Lowering *l, Ir_Proc *p, C_Signature *s, Type **params, s64 count, Type *result);
// Appends to args what C takes for the value `value` (an aggregate's address, or a scalar) of type t, passed as
// `part`: nothing, one or two pieces, or a copy's address.
static void pass_c_argument(Lowering *l, s32 value, Type *t, C_Part part, Array<s32> *args);
```
- `ir.h`: `Ir_Param { Ir_Type type; Ir_Ext ext; u32 byval; }`, plus `Ir_Proc.c_abi`, `Ir_Proc.sret`, `Ir_Module.target` and `Ir_Module.uses_c_abi`.
- `bool ir_has_sret(Ir_Proc *p)`: `p->c_abi ? p->sret : (one aggregate source result)`. The backend uses it in Task 3.

- [ ] **Step 1: Write the failing tests.**
  - `test_checker.cpp`:
    - `c_takes_structs_by_value`: `Vec2`, `Value :: union {...}`, `Shape :: union #tagged {...}`, and `Pair :: struct (T: Type) { a: T; b: T; }`.
      - The declarations are `f :: (v: Vec2, u: Value, s: Shape, p: Pair(int)) -> Vec2 #foreign libc;`, `g :: (v: Vec2, s: Shape) -> Shape #c_call { return s; }` (not `return .{};`, which a tagged union refuses: spec 3.20), `T :: (v: Value) -> Pair(float32) #c_call;` and `Node :: struct { visit: (n: Node) -> int #c_call; }`.
      - Expected: no messages.
      - With Preload (`check_with_preload`), `h :: (loc: Source_Code_Location = #caller_location) #c_call { }` gives no messages either (Decision 9's changed behaviour).
    - The tests at the lines in **Files** are updated to Decision 9's text:
      - `"3:12: a foreign procedure can't return a '[2]int'\n"`, `"... '[]int'\n"`, `"2:12: ... 'string'\n"`, and the `#c_call` ones at `:4808`;
      - the struct lines are removed, or their sources changed to pointers where a test still needs a mistake there.
  - `tests/errors/c_refused_by_value.rig`: a foreign procedure and a `#c_call` procedure and type that take and return `[3]int`, `[]int`, `[..]int` and `string`, plus `printf("%d", v)` with `v: Vec2`. Its `.err` has today's parameter messages, Decision 9's result messages and the `...` message, one each.
  - `test_ir.cpp`. Each test prints a module lowered for one target and checks lines with `contains`:
    - `ir_passes_structs_to_c_on_linux`: from `add :: (a: Vector2, b: Vector2) -> Vector2 #foreign libc;`, `big :: (m: Matrix) -> Matrix #foreign libc;`, `mixed :: (i: ID) -> DI #foreign libc;` and a `main` that calls each:
      - `foreign proc @add(f64, f64) -> f64`
      - `foreign proc @big(ptr sret, ptr byval(64))`
      - `foreign proc @mixed(i64, f64) -> f64, i64`
      - `add`'s call copies each argument, aligned to 4, into a `local 8 align 8`, loads an `f64` from each, and stores its `f64` result into a `local 8 align 8`.
    - `ir_passes_structs_to_c_on_windows`: the same source:
      - `foreign proc @add(i64, i64) -> i64`
      - `foreign proc @big(ptr sret, ptr)`
      - `foreign proc @mixed(ptr sret, ptr)`
    - `ir_reads_short_aggregates_through_a_temporary` (Review Focus 3). On Linux, `S3 :: struct { a: [3]u8; }` with `f :: (s: S3) -> S3 #foreign libc;` and `xs: [3]S3; xs[1] = f(xs[0]);`:
      - the argument is copied into a `local 8 align 8` and loaded as `i64`;
      - the result is stored into another `local 8 align 8`, then `copy`'d 3 bytes into `xs[1]`.
    - `ir_lowers_c_call_bodies_by_value`: on Linux, `scale :: (v: Vector2, k: float32) -> Vector2 #c_call { return .{v.x * k, v.y * k}; }`:
      - is `proc @scale(f64, f32) -> f64`;
      - its prologue stores `%0` as `f64` into a `local 8 align 8`, which is `v`'s `IR_VAR_SLOT` with `arg` 1;
      - its `ret` returns one `f64` loaded from the return temporary.

      On Windows, `scale` is `proc @scale(i64, f32) -> i64`, and `grow :: (r: Rectangle) -> Rectangle #c_call` is `proc @grow(ptr sret, ptr)`.
    - `ir_rig_procedures_are_unchanged`: `ir_print` of `tests/unit/test_ir.cpp`'s existing aggregate test sources is byte for byte today's. Every existing `test_ir` test passing covers this.
  - `test_run.cpp`, `run_calls_c_call_procedures_by_value`: a `#run` of `scale(.{1, 2}, 3).y + grow(.{1, 2, 3, 4}).height` gives `11` (6 + 5: `grow` returns each field + 1). This is Rig to Rig on the interpreter, with no thunk.
- [ ] **Step 2: Run** `bin/unit-tests c_takes`, `bin/unit-tests ir_`, `bin/unit-tests run_calls_c` and `bin/run-tests`. Expected: the new tests FAIL (the refusals, and today's pointer lowering), and the updated `tests/errors` FAIL.
- [ ] **Step 3: Implement:**
  - Drop the struct case and the results' " yet" in `check_c_part` (Decision 9).
  - Add Decision 4's IR fields and printing.
  - In lowering, follow Decision 5 through the Interfaces above. In `lower_call_results` the C path is taken when `proc ? (proc->is_foreign || proc->is_c_call) : callee->is_c_call`. A variadic foreign procedure's extra arguments stay as they are.
  - The body's visible parameter k maps to IR values through its parts, not `first + k`.
  - Write the spec sections.
- [ ] **Step 4: Run** all unit tests and `bin/run-tests`. Expected: PASS. No `tests/run` program uses a struct by value yet, so nothing compiled can break.
- [ ] **Step 5: Commit** `Lower structs to and from C by value`. Push.

### Task 3: The LLVM backend, and Rig's own #c_call procedures by value

**Spec sections:**
- 10.4:
  - the **Aggregates** bullet: except across C's boundary, a foreign or `#c_call` procedure's and a `#c_call` type's, where they are passed as C passes them on the platform (Decision 2's rules, in prose);
  - **Calls through procedure values**: a `#c_call` type's calls are C's, aggregates included.
  - **Several results**: "Only Rig's own procedures have several results, so no C code sees it" no longer holds: a C result in two registers is one LLVM struct too (Fact 3).
- 7.6 gains a `rig` example: a `#c_call` `scale` called directly and through a value, printing with `puts`/`printf` so it needs no Basic.
- 3.19 or 7.6 gains one with `div`: `Div :: struct { quot: s32; rem: s32; }`, `div :: (n: s32, d: s32) -> Div #foreign libc;`, printing `-3 -2`.

**Files:**
- Modify: `src/llvm_backend.cpp`:
  - `return_type`, `function_type`;
  - `mark_result_pointer`, renamed `mark_c_parameters`, adds `byval`/`align 8` on each `byval` parameter and `sret` per `ir_has_sret`;
  - `declare_foreign_functions`, and the calls at `:1470` (the attributes on call sites too);
  - `result_pointers` is 0 for `c_abi`. This can't wait for Task 6: a `#c_call` body returning PIECES has its struct in `source_results` but no result pointer, and `declare_variables` would take its first piece for one and assert (Facts 6);
  - the header comments at `:146-159` and `:233-250`.
- Create: `tests/run/c_call_by_value.rig`, `.out`
- Test: `tests/unit/test_llvm.cpp`

**Interfaces:**
- Consumes: Task 2's `Ir_Param.byval`, `Ir_Proc.c_abi`, `ir_has_sret`, `Ir_Module.target`, `uses_c_abi`, and `lower_source(&a, text, target)` (the tests' sources are Rig text; `lower_tokens` takes token descriptions).
- Produces: nothing new for later tasks.

- [ ] **Step 1: Write the failing tests.**
  - `test_llvm.cpp`. Each lowers Task 2's `ir_passes_structs_to_c_*` source for its target:
    - `llvm_passes_structs_to_c_on_linux`:
      - `declare double @add(double, double)`
      - `declare void @big(ptr sret([64 x i8]), ptr byval([64 x i8]) align 8)`
      - `declare { double, i64 } @mixed(i64, double)`
      - the call sites carry the same attributes.
    - `llvm_passes_structs_to_c_on_windows`:
      - `declare i64 @add(i64, i64)`
      - `declare void @big(ptr sret([64 x i8]), ptr)`
      - `declare void @mixed(ptr sret([16 x i8]), ptr)`
      - no `byval` anywhere.
    - `llvm_c_call_bodies_by_value`: `scale` is `define internal double @scale(double %0, float %1)` on Linux and `define internal i64 @scale(i64 %0, float %1)` on Windows. A comment beside each expected line names clang's own type (`<2 x float>` here) and says why the registers are the same (Fact 1 and Decision 3).
    - `llvm_module_target_must_match`: a module with `uses_c_abi` lowered for Linux, given to `llvm_ir_text` for Windows, returns false with `lowered for` in `error` (Decision 4).
  - `tests/run/c_call_by_value.rig` (no C file: Rig calls its own `#c_call` procedures, so it runs compiled and interpreted):
    - for each of `Color`, `Vector2`, `Vector3`, `Rectangle`, `Matrix`, `S3`, `S12`, `ID`, `DI`, `Pad`, `UIF`, `Tagged16` and `Empty`, a `#c_call` `next_X(v: X) -> X` returns every field + 1;
    - `main` calls each directly, then through a `(X) -> X #c_call` variable, and prints the fields;
    - `xs: [3]S3` with `xs[1] = next_s3(xs[0]);` prints all nine bytes (Review Focus 3);
    - `Node :: struct { value: int; visit: (n: Node) -> int #c_call; }` with `visit_node :: (n: Node) -> int #c_call { return n.value * 2; }`, and `n.visit(n)` through the field, prints `42` (Review Focus 4);
    - `Pair :: struct (T: Type) { a: T; b: T; }` with `apply: (p: Pair(float32)) -> float32 #c_call = sum_pair;` prints `3` (Review Focus 4);
    - a `#c_call` with `using v: Vector2` reads `x`;
    - `scale(v: Vector2, k: float32 = 2)` called leaving `k` out;
    - the exhaustion shapes `late` and `five_rects` as `#c_call` procedures.

    `.out` has one line per call.
- [ ] **Step 2: Run** `bin/unit-tests llvm_` and `bin/run-tests`. Expected: the new tests FAIL. The backend still assumes Rig's convention, and `return_type`'s `RIG_ASSERT(!p->is_foreign)` stops on the two-result foreign `mixed`.
- [ ] **Step 3: Implement** Decision 6's attributes and return types, then the spec sections and examples.
- [ ] **Step 4: Run** all unit tests and `bin/run-tests` on both hosts. Expected: PASS, `interpreted tests/run/c_call_by_value` included.
- [ ] **Step 5: Commit** `Pass structs by value through LLVM as C does`. Push.

### Task 4: The interpreter's thunks

**Spec sections:**
- 10.8:
  - **Calling C**: the thunk passes and takes the pieces, `byval` bytes on the stack, results in `rax`, `rdx`, `xmm0`, `xmm1` (Decision 7);
  - the paragraph on a Rig procedure given to C: one inside a struct passed by value is "some other way" (Facts 9).
- 7.8: a `#run` may call a C function that takes or returns a struct.

**Files:**
- Modify:
  - `src/thunk.h`, `src/thunk.cpp`: `Thunk_Call.rdx`, `.xmm1` and their `static_assert`s; both `asm` blocks store `rdx` at `160(%rbx)` and `xmm1` at `168(%rbx)`; `thunk_place` takes `const u32 *byvals`; `thunk_results` replaces `thunk_result`;
  - `src/interp.cpp`: `Interp.c_byvals`, `interp_c_argument`, `interp_call_c` (all results), `IR_CALL`'s C branch at `:625-645`, `interp_run`'s foreign branch at `:961-975`;
  - `src/interp_c_functions.cpp:26-27`.
- Create:
  - `tests/run/foreign_by_value.rig`, `.out`;
  - `tests/run/foreign_by_value_run.rig`, `.out`, `.build.out`.
- Test: `tests/unit/test_interp.cpp` (its existing thunk tests, `:1898-2690`, move to the new `thunk_place` and to `thunk_results`)

**Interfaces:**
- Consumes: Task 2's IR, and Task 3's compiled behaviour as the reference.
- Produces:
```cpp
// thunk.h
void thunk_place(Thunk_Call *call, const Ir_Type *types, const Ir_Ext *exts, const u32 *byvals, const u64 *values,
                 s64 count, Array<u64> *stack);
// Each of the `count` results, canonical, into out: integers and pointers from rax then rdx, floats from xmm0
// then xmm1, in order; narrow integers masked as thunk_result did. count is at most 2.
void thunk_results(Thunk_Call *call, const Ir_Param *results, s64 count, u64 *out);
```

- [ ] **Step 1: Write the failing tests.**
  - `test_interp.cpp`. New `static` C++ functions over C-layout structs, compiled by the pinned clang++ as the rest of the file. `thunk_test_add` grows a `byval` argument.
    - `thunk_passes_structs_by_value`, one call each, checking the C side's sum:
      - `Vector2` as pieces: on SysV `IR_F64` in `xmm0`; on Windows `IR_I64` in `rcx` (Review Focus 5);
      - `ID` as `IR_I64, IR_F64`;
      - `Matrix`: on SysV `byval 64` from a local array; on Windows a `ptr` to it;
      - Fact 1's `late` and `mixed` shapes, with the classifier's parts.
    - `thunk_returns_two_registers`: results checked by `thunk_results`, both bit patterns:
      - `ID` (`rax`, `xmm0`), `DI` (`xmm0`, `rax`), `S16` (`rax`, `rdx`) and `D2` (`xmm0`, `xmm1`) on SysV;
      - on Windows, `S8` in `rax` and `D2` through `sret`.
    - `thunk_results_reads_each_register`: on a hand-set `Thunk_Call`, `{I64, F64}` gives `rax`, `xmm0`; `{F64, F64}` gives `xmm0`, `xmm1`; `{I64, I64}` gives `rax`, `rdx`; `{I8}` masks `rax`.
  - `tests/run/foreign_by_value.rig` (libc only, so it runs compiled and interpreted on both hosts; Fact 4):
    - `Div :: struct { quot: s32; rem: s32; }` with `div(-17, 5)`, which prints `-3 -2`;
    - `Lldiv { s64, s64 }` with `lldiv(17, 5)` → `3 2`, and `imaxdiv` the same;
    - `ldiv`, declared under `#if OS == .WINDOWS` with `s32` fields and otherwise `s64`, with `ldiv(-17, 5)` → `-3 -2`;
    - `Complex :: struct { re: float64; im: float64; }` with `csqrt(.{-9, 0})` → `0 3` and `cabs(.{3, 4})` → `5`;
    - `Complexf { float32, float32 }` with `csqrtf(.{-4, 0})` → `0 2` and `cabsf(.{6, 8})` → `10`;
    - a call of each through a `#c_call` value taken from the foreign procedure.
  - `tests/run/foreign_by_value_run.rig`: `Q :: #run div(17, 5);` and a top-level `#run` printing `csqrt(.{-16, 0}).im` and `lldiv(9, 4).rem`. `.build.out` is `4` and `1`, and `.out` prints `Q.quot Q.rem` → `3 2`.
- [ ] **Step 2: Run** `bin/unit-tests thunk_` and `bin/run-tests`. Expected: the thunk tests FAIL (no `byval`, one result), `interpreted tests/run/foreign_by_value*` FAILs, and the compiled runs PASS.
- [ ] **Step 3: Implement** Decision 7. Then update the comments of `thunk.h`, `thunk.cpp`'s header and `interp.h`'s "C is called for real", and the spec.
- [ ] **Step 4: Run** all unit tests and `bin/run-tests` on both hosts, debug and release. Expected: PASS.
- [ ] **Step 5: Commit** `Take structs by value through the interpreter's thunks`. Push.

### Task 5: Tests with their own C, every shape both ways

**Question 1 is settled** (Settled 1): `rig build FILE --link PATH`, documented and repeatable.

**Spec sections:**
- 10.1: `rig build ... [--link FILE]...` (the usage block at its top, and `src/main.cpp`'s usage, which the runner pins):
  - links an object file (`.obj`/`.o`) or static library (`.lib`/`.a`) into the executable, after the program's object, in the order given (Facts 7: before Rig's runtime on Windows, after `rig_runtime.o` and before `libc.so.6` on Linux);
  - a missing file is `rig: error: cannot read 'FILE': REASON`, status 1, before anything is loaded;
  - with a build program it is refused as `-o` is, `rig: error: --link can't be used with a build program, for now`, status 2;
  - a foreign procedure declared `#foreign libc` is linked to a function of a `--link`ed file when the file defines its C name, as with any symbol the linker resolves (spec 7.6 says so beside "the only library is libc");
  - a `#run` can't call what it links (spec 10.8's lookup doesn't see it).
- 10.6: the two link commands, with the `--link` files where they go (`OBJECTS...`).
- 10.8: the test mode's `--c-library PATH` (Decision 10).
- `CONTRIBUTING.md:86-87`: `tests/run/NAME.c`.

**Files:**
- Modify:
  - `src/driver.cpp` (parse `--link` in `command_build`, check the files, add them to `object_files` at `:387-392`, refuse it for a build program in `build_steps` beside `-o`, and refuse it among `command_check`'s words; the header comment's command line too);
  - `src/main.cpp` (the usage's first line);
  - `src/os.h`, `src/os_windows.cpp`, `src/os_linux.cpp`;
  - `src/interp.h`, `src/interp.cpp` (`interp_add_c_library`, used by `interp_c_function` after `os_find_c_function`);
  - `tests/unit/interpret_mode.cpp` (`--c-library`, the usage line at `:45`);
  - `tests/runner.cpp` (the header comment's `tests/run` paragraph, `run_test`, `interpreted_test`, a new `build_test_c`; the usage pinned at `:2108`, `:2109` and `:3336`).
- Create:
  - `tests/run/c_by_value.rig`, `.c`, `.out`;
  - `tests/run/c_callbacks.rig`, `.c`, `.out`, `.interp.err`.
- Test: `tests/runner.cpp`'s command-line cases (Facts 7), `tests/unit/test_os.cpp`

**Interfaces:**
- Consumes: Tasks 2–4.
- Produces (#257 builds on these):
```cpp
// os.h
// Loads the dynamic library at path (LoadLibraryW / dlopen RTLD_NOW | RTLD_LOCAL); false with the system's
// reason in *error.
bool os_load_library(Arena *a, String path, void **library, String *error);
// The function `name` exports, or null.
void *os_library_function(void *library, String name);
// interp.h
// A library whose functions every interpreter finds after the C library's, for bin/unit-tests --interpret's
// --c-library: process-wide, in the order added.
void interp_add_c_library(void *library);
// runner.cpp
// Builds tests/run/NAME.c, when there is one, with the pinned clang (Decision 8): *object for rig build's --link,
// *library for --c-library. False when there's no NAME.c ({} why) or a step failed (why says which, with its
// stderr).
static bool build_test_c(Arena *a, String rig, String name, String *object, String *library, String *why);
```

- [ ] **Step 1: Write the failing tests.**
  - `tests/runner.cpp`'s command-line tests (there are no parse helpers to unit-test: Facts 7):
    - `COMMAND_CASES`: `--link` without a file, and with an empty one, print the usage (exit 2); `--link` of a file that isn't there is `rig: error: cannot read 'FILE': REASON` (exit 1);
    - rig check's cases: `rig check x.rig --link a.o` is a usage error;
    - beside `build_program_options_test`: a build program given `--link` is refused with its message, exit 2, before its top-level `#run`s.
  - `test_os.cpp`, `os_loads_a_library`:
    - `os_load_library` of a missing path is false with a reason;
    - on Windows `kernel32.dll` gives `GetCurrentProcessId`, and on Linux `libm.so.6` gives `cos`, calling which gives `1` for `0`.
  - `tests/run/c_by_value.c` (no headers; `RIG_TEST_EXPORT` before every function):
    - For each shape of Task 1's table (Review Focus 2, 5):
      - `int rig_test_check_X(X v)` returns 1 when every field holds the fixed values the C file writes, else 0;
      - `X rig_test_make_X(void)` returns those values;
      - `X rig_test_next_X(X v)` returns each field + 1.
    - The shapes: `Color`, `Vector2`, `Vector3`, `Rectangle`, `Matrix`, `S1`…`S7`, `S8`, `S12`, `S16`, `S24`, `S32`, `D1`, `D2`, `ID`, `DI`, `FI`, `IFD`, `Pad`, `UIF`, `UDI`, `UFD`, `SU`, `NV`, `Tagged`, `Tagged16`, `PN`, `F3I`, `BF`.
    - Plus Fact 1's exhaustion functions, each returning a checksum of every field it gets (Review Focus 1): `rig_test_late`, `rig_test_mixed`, `rig_test_sret_regs` and `rig_test_five_rects`.
    - Plus `rig_test_vfix(Vector2 v, const char *s, ...)`, returning `(int) v.x` (a struct before C's `...`).
  - `tests/run/c_by_value.rig`:
    - declares each `rig_test_*` as `#foreign libc` (the only library name today; the linker finds the symbol in the `--link`ed object);
    - prints, for each shape, `X check make next` (`check` 1, then `make`'s fields, then `next(make())`'s), and the checksums;
    - its `.out` is written from the C file's values, not from a run.
  - `tests/run/c_callbacks.c` and `.rig`, C calling Rig:
    - For each class:
      - `Vector2` (SSE pieces);
      - `Color` (an integer piece);
      - `ID` returned (`rax`, `xmm0`);
      - `Rectangle` (Windows reference, SysV two SSE pieces);
      - `Matrix` (MEMORY/`sret` on both);
      - `Tagged16`;
      - the `late` shape.
    - Each has a C `int rig_test_call_X(X (*f)(X, s32), X v)` that calls `f` with known values and returns 1 when the result's fields are each + the `s32`.
    - The Rig side's `#c_call` callbacks also print what they received. The program prints one line before its first callback, so the `.interp.err` check has a line.
    - `.interp.err` is spec 10.8's refusal at the first `rig_test_call_*`'s statement: `tests/run/c_callbacks.rig:L:C: runtime error: a Rig procedure can't be passed to C at compile time, for now`.
- [ ] **Step 2: Run** `bin/unit-tests os_loads` and `bin/run-tests`. Expected: FAIL. `--link` and `--c-library` are unknown, and `c_by_value` doesn't link.
- [ ] **Step 3: Implement:**
  - the driver's `--link`;
  - the OS functions;
  - `interp_add_c_library`;
  - `--c-library` in interpret mode;
  - the runner's `build_test_c`:
    - Windows writes `.build/tests/c_fltused.c`, holding `int _fltused = 0x9875;`, and compiles it once per run;
    - `run_test` adds `--link OBJECT` after the flags;
    - `interpreted_test` adds `--c-library LIBRARY` before `--`;
    - a failed build fails both runs of the test with the reason.
  - Then the runner's header comment, CONTRIBUTING.md and the spec.
- [ ] **Step 4: Run** all unit tests and `bin/run-tests` on both hosts, debug and release. Expected: PASS, with both `c_by_value` runs and the compiled `c_callbacks`, and `interpreted tests/run/c_callbacks` holding its refusal. In CI's `debian:stable-slim` step (`ci.yml:62-65`) the pinned clang must run (Fact 8). Check that step's log on the draft PR before going on.
- [ ] **Step 5: Commit** `Test every C shape by value against clang-built C`. Push.

### Task 6: Debug information, the debugger, and the docs

**Spec sections:**
- 10.7's **Types** and **Variables**:
  - a C signature's procedure type, a `#c_call` or foreign procedure's and a `#c_call` type's, describes a struct, union or tagged union parameter and result by value, as C's does;
  - its by-value parameters are in slots of their own before the first line, shown by value;
  - no `result$` (Decision 6).
- `site/features.md:18`: "C interop: ... structs, unions and tagged unions passed to and from C by value, both ways, as the platform's C compiler passes them; callbacks too".
- `README.md:87`, one line: "... laid out as C lays them out and passed to and from C by value, with C functions called directly with `#foreign`".

**Files:**
- Modify: `src/llvm_backend.cpp`:
  - `debug_signature` gains `bool by_value`, true for `Ir_Proc.c_abi` and for a `TYPE_PROC` with `is_c_call`;
  - `begin_procedure_debug_info` and `declare_variables` (`result_pointers` is 0 for `c_abi` since Task 3);
  - the 10.7 comment at `:1360-1390`.
- Create: `tests/debug/c_by_value.rig`, `.gdb`, `.gdb.expect`, `.cdb`, `.cdb.expect`
- Test: `tests/unit/test_llvm.cpp`

**Interfaces:**
- Consumes: Task 2's `Ir_Proc.c_abi` and `IR_VAR_SLOT` parameters.

- [ ] **Step 1: Write the failing tests.**
  - `test_llvm.cpp`, `llvm_describes_c_signatures_by_value`, on both targets, for `scale :: (v: Vector2, k: float32) -> Vector2 #c_call`:
    - the subroutine type's first type is `Vector2`'s struct node, not null;
    - its first parameter's type is the struct, not a pointer;
    - `v`'s `DILocalVariable` has `arg: 1` and the struct type;
    - no `result$`;
    - a global of type `(Vector2) -> Vector2 #c_call` is a pointer to that subroutine type.
  - `tests/debug/c_by_value.rig`: `scale`, `grow :: (r: Rectangle) -> Rectangle #c_call` and `twice :: (m: Matrix) -> Matrix #c_call`, called from `main` with `v := Vector2.{1, 2}` and `r := Rectangle.{1, 2, 3, 4}`.
  - `c_by_value.gdb`: `break scale`, `run`, `info args`, `finish`, `break twice`, `continue`, `print m.m0`, `finish`, `delete` (so the calls below don't stop at `scale`'s breakpoint), `ptype scale`, `ptype grow`, `print scale(v, 3)`, `print grow(r)`. `.gdb.expect` holds, in order:
    - `v = {x = 1, y = 2}`
    - `k = 3`
    - `Value returned is`
    - `{x = 3, y = 6}`
    - `m.m0` → `= 1`
    - `Value returned is`
    - `type = struct Vector2 {`, then `} (struct Vector2, float)` (gdb's `ptype` of a function spells out the struct it returns over several lines)
    - `type = struct Rectangle {`, then `} (struct Rectangle)`
    - `{x = 3, y = 6}`
    - `{x = 2, y = 3, width = 4, height = 5}` (`grow` returns each field + 1, as Task 2's does)
    - `!result$`
    - `!The program being debugged`
  - `c_by_value.cdb`: the usual setup lines (`l+t`, `l+s`, `l+l`), then:
    - `bp c_by_value!scale`, `g`, `p`, `dv /t`, `?? v.y`;
    - `bp c_by_value!twice`, `g`, `p`, `?? m.m15`;
    - `dt c_by_value!scale`, `q`.

    Pin `.cdb.expect` from the real output, and check that it holds `struct Vector2 v` in `dv /t`, `float 2` for `v.y`, and `Vector2` by value in `dt`'s signature. If cdb shows a pointer, the debug information is wrong: fix the code, not the expectation.
- [ ] **Step 2: Run** `bin/unit-tests llvm_describes` and `bin/run-tests` (Linux with `RIG_DEBUGGER_TESTS=required`). Expected: FAIL, with today's pointer-shaped signature, or `v` a pointer.
- [ ] **Step 3: Implement** Decision 6's debug part, then the spec, `site/features.md` and the README line.
- [ ] **Step 4: Run** all unit tests and `bin/run-tests` on both hosts. Then `build.bat release` / `./build.sh release` and both test programs, then the site build (Global Constraints).
- [ ] **Step 5: Commit** `Describe C signatures by value to the debugger`. Push. Fill the PR body's lists, then the whole-branch review.

## Not in this plan

- Calling Rig from C at compile time (Facts 9, Question 3).
- Structs through C's `...` (Question 2).
- `#library` and `#system_library`, and `#run` loading a program's libraries (#257): this plan gives it `os_load_library`, `os_library_function` and the runner's C build.
- Clang's exact piece types (`i24`, `<2 x float>`) in Rig's IR (Facts 9).
- Rig's own convention for aggregates (spec 10.4), which stays as it is.

## Questions for the maintainer

1. **How does `rig build` link a test's own C object?**
   - Before #257 there is no way to give `rig build` another object, and the issue asks for "a way to link a test's own C file". The choice is user-visible.
   - **(a) A documented option, `rig build FILE.rig --link FILE.o`** (repeatable; an object or a static library), in spec 10.1.
     - Users can link their own C before `#library` exists, and alongside it after.
     - The runner passes it for `tests/run/NAME.c`, and #257's tests can too.
     - It costs one more option to keep forever, and a second way to link once `#library` lands.
   - **(b) A test-only environment variable** (`RIG_TEST_LINK`), described in CONTRIBUTING.md and not in the spec.
     - Nothing new is user-facing.
     - But rig gains behaviour the spec doesn't describe, which the repository otherwise never has.
   - **(c) Tests of their own C wait for #257**, and #236 tests only against libc's struct functions (`div`, `lldiv`, `csqrt`, `cabsf`; Fact 4) plus the unit tests' clang-built C++.
     - No new surface.
     - But Matrix, mixed unions, register exhaustion and callbacks are then never checked against C's own code end to end, which the issue asks for.
   - **Recommendation: (a).** It is small, documented and generally useful. #257's static libraries go through the same object list.
2. **Do structs go through C's `...` too?** Spec 7.6 refuses them: `argument 2 of 'printf' has type 'Vec2', which C's '...' can't take; pass a pointer to it`. C allows it, and `va_arg(ap, struct T)` follows the same classes as a fixed parameter.
   - **(a) Keep the refusal.**
     - Nothing in raylib passes a struct through `...`, and the printf family has no conversion for one.
     - The message stays.
   - **(b) Allow it.**
     - It is the same classifier per argument, and the thunk already handles it.
     - It needs more tests and spec text, and a struct in `printf` is almost always a mistake the message catches today.
   - **Recommendation: (a).**
3. **Does #236 lift spec 10.8's "a Rig procedure can't be passed to C at compile time, for now"?**
   - Without it, C calling a Rig callback works compiled only. Interpreted, the callback test stops with the refusal. This plan's coverage of the C-to-Rig direction at compile time is Rig calling its own `#c_call` procedures (Task 3).
   - **(a) No: a follow-up issue.** The issue asks only for the thunks to "take and return those pieces". Lifting the refusal is a feature of its own:
     - native trampolines, one per procedure, in executable memory;
     - an entry that decodes C's registers by the procedure's C signature;
     - a re-entrant interpreter run inside a C call;
     - a rule for a runtime error inside a callback, which can't unwind through C's frames.
   - **(b) Yes, as a seventh task.** raylib's `SetTraceLogCallback` would work in `#run`. It is about as big as Tasks 4 and 5 together, and carries the riskiest part of the milestone into an issue that #259 waits on.
   - **Recommendation: (a).**

## Settled by the maintainer

1. **Linking a test's own C object:** (a) `rig build FILE --link PATH`, documented and repeatable (objects and static libraries), in spec 10.1 and 10.6. Task 5 goes ahead with it.
2. **Structs through C's `...`:** keep today's refusal.
3. **C calling Rig during `#run`:** stays refused (spec 10.8) in #236, and gets a follow-up issue. The interpreted callback test checks the refusal.
