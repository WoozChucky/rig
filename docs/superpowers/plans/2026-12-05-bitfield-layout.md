# rig bindings: unnamed bit-fields laid out and passed as C does, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig bindings` binds structs and unions with C's layout in two more cases: runs that hold unnamed bit-fields, `long long : 64` on Linux among them, runs whose later bit-field is wider than the first (`{ short on : 16; long long : 64; }` on Windows), and runs that no single field can lay out, which are split into one field per C storage unit (`{ short s; char a : 2; int b : 20; }` on both systems). Functions that System V's C passes such a struct to differently from Rig are skipped with a reason, never bound wrong. Both rules follow the target clang reads the header for, not the host.

**Architecture:**
- **Layout** (Task 2), all in `bindings_bitfield_run`, from clang's facts only, so it needs no target:
  - A run's element is never wider than its record's alignment in C. Unnamed bit-fields don't align a record under System V, nor a union under Microsoft's rules, so a run of them becomes `[N]u8`.
  - A run starts at the end of the field before it when Rig would otherwise put the next thing before C does. Unnamed and zero-width bit-fields leave that padding.
- **Widest type** (Task 3), also in `bindings_bitfield_run`: the element's bound is the widest bit-field type in the run, not the first's, still capped by the record's alignment. This is the one change to bindings that are written today (Fact 10).
- **Splitting** (Task 4), also in `bindings_bitfield_run`: only in a struct whose single-field runs would leave Rig less aligned than C, and only when the layout check would otherwise refuse the struct it compares that one in (Settled 5): the struct itself, or, for an anonymous member, the struct holding it. There a run is cut where a bit-field's C storage unit starts past the units before it, and each piece is a run of its own, with its own comment and `_bitfields_N`. A struct that one field per run already lays out isn't touched, nor is an anonymous member inside one.
- **Passing** (Task 1): with a System V target, a struct of up to 16 bytes is skipped when C classes one of its eightbytes otherwise than Rig. That's an eightbyte whose run bytes Rig counts as INTEGER, but which C, ignoring unnamed bit-fields, leaves NO_CLASS or SSE. This already miscompiles on `main` (Fact 5).
- **System V or not** comes from clang's target triple, `Bindings.system_v`. Today it's `HOST_IS_WINDOWS` (Fact 6).

**Tech Stack:** C++ (unity build), libclang 23 C API, Rig golden tests, `tests/libraries` C cases, Markdown spec.

**Spec:** GitHub issue #283 (`gh issue view 283 --json title,body,comments </dev/null`) and `docs/rig-spec.md` 10.10. Its bit-field paragraph, `:6503-6514`, the skip list, `:6526`, **One file for each system**, `:6533-6562`, and the layout check, `:6643-6651`, change.

## Global Constraints

- **Base:** `main` at `62c7699c`. Every line number below was checked there.
  - Branch `issue/283-bitfield-layout`, worktree `C:\dev\rig-wt\283` (WSL: `~/rig-wt/283`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-05-bitfield-layout.md`.
- **What changes in bindings written today.**
  - **Tasks 1 and 2:** nothing. Their rules only touch runs that `main`'s layout check refuses, or that it binds wrong on Linux (Fact 7). There's one exception, which Review Focus 5 covers: a run inside an anonymous member that is less aligned in C than the struct holding it.
  - **Task 3:** a run whose later bit-field's type is wider than its first's gets wider elements where the start, length and record alignment allow. Example: `{ int x; char a : 1; int b : 3; }`, `[4]u8` → `[1]u32` on Linux and `[8]u8` → `[2]u32` on Windows. Layout and calling are the same; only the element type a program indexes changes (Fact 10).
    Another example is `{ int x; short s; char a : 2; int b : 20; }` on both systems, `[6]u8` → `[3]u16` (Fact 11).
  - **Task 4:** nothing. It only splits runs where the layout check would otherwise refuse the struct (Settled 5, Decision 11, Fact 11). An anonymous member less aligned in Rig than in C, which the struct holding it aligns so the check passes, isn't split: `struct O { int x; struct { short s; char a : 2; int b : 20; }; };` binds on `main` as `_bitfields_0: [6]u8;` (probed on both targets), Task 3 widens it to `[3]u16`, and Task 4 leaves it so.
  - **Committed files:** no committed binding has such a run (Fact 10), and none needs a split (Fact 11). Every golden file under `tests/bindings` except `unnamed_bitfields_big` stays byte for byte. So do `modules/raylib/raylib_*.rig` and the bindings under `tests/libraries/*/`. Checked on both hosts with a prototype of Tasks 2 to 4's layout rules. Task 1 can't change them either: the committed structs with an unnamed bit-field passed by value are `unnamed_bitfields`' `BN`, whose eightbyte holds a named one, its `B3` and `BH` and `unnamed_bitfields_big`'s `B16`, already skipped as empty on Linux, and `B17`, over 16 bytes.
- **Messages** are copied verbatim from here:
  - The new skip reason: `it passes 'NAME', which System V's C passes without its unnamed bit-fields, by value`, with `NAME` the struct's or union's shown name. It's the same for a struct that holds one.
  - Existing messages don't change.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec. README stays as it is: no feature is added.
  - `site/features.md` doesn't mention the limit and needs no change.
  - Comments follow the files' style: what the code does and why, including edge cases.
- **Release notes:** a list in the PR body under `## Fixed`, kept current by every task. It starts with:
  - `rig bindings` binds structs whose bit-fields include unnamed ones, such as `long long : 64` on Linux. The layout check used to refuse them. Their bytes are now kept as C aligns them, `[8]u8` where C aligns the struct to 1.
  - On Linux, a function passing by value a struct of up to 16 bytes is now skipped, with a reason, when System V's C passes it without its unnamed bit-fields. An example is `struct { float f; int : 32; }`, which C passes in a float register and Rig passed in an integer one.
  - Bindings written with `--target` follow that system's calling convention, not the host's. Linux bindings written on Windows now skip what Linux's own do.
  - `rig bindings` binds structs whose bit-field runs hold a later bit-field wider than the first, such as `{ short on : 16; long long : 64; }` on Windows or `{ char a : 1; int b : 3; }` on both systems. The layout check used to refuse them.

  - `rig bindings` binds structs whose run of bit-fields no single field can lay out, such as `{ short s; char a : 2; int b : 20; }`, where C keeps `a` in a `char` at byte 2 and `b` in an `int` at byte 4. The run is split into one field per C storage unit, `_bitfields_0: [2]u8;` and `_bitfields_1: [1]u32;`, each after a comment naming its bit-fields.

  and, under `## Changed` (Task 3):
  - A run of bit-fields' `_bitfields_N` uses the widest element its bit-fields' types allow, not only the first's. So `struct { int x; char a : 1; int b : 3; }` is `_bitfields_0: [1]u32` on Linux, where it was `[4]u8`, and `[2]u32` on Windows, where it was `[8]u8`. The layout is the same. A program indexing those bytes masks them anew after writing its bindings again. raylib's bindings don't change.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-283`, or `~/rig-scratch/cache-283`.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\283`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\283\build.bat
    $env:RIG_CACHE = "$env:TEMP\rig-cache-283"
    .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/283`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/283 issue/283-bitfield-layout`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/283 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-283
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required bin/run-tests
    EOF
    ```
  - Where raylib's libraries are present (the worktree's `scripts/get_raylib.*`, and on Windows `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\283\deps\mesa-windows`), run `run-tests` with `RIG_RAYLIB_TESTS=required` too.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - The draft PR is #291, opened with the plan's commit. Its body gets `Fixes #283` plus the `## Fixed` list.
  - Labels `bug` and `tooling` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks each task before the next starts. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.
  - **Order:** Task 1, then 2, then 3, then 4.
    - Task 1 must come first: Task 2 makes structs bindable whose by-value calls only Task 1 skips (Fact 5).
    - Task 3 follows Task 2 because it changes the same function, and its output change gets a review gate of its own.
    - Task 4 follows Task 3: its split test ("would one field per run leave Rig less aligned than C?") uses Task 3's element rule.

## Facts (read and probed at `62c7699c`, 2026-12-05)

The probes used the pinned clang (`-Xclang -fdump-record-layouts`, and `-emit-llvm -O1` for calls). `bin\rig.exe` is built from `62c7699c`. A scratch prototype of Decision 1 was built on both hosts from `git archive` of `62c7699c`.

1. **The run rule today:** `src/bindings.cpp:1056-1108`.
   - A run covers `[start, end)`. `start` is the byte of its first bit-field's first bit. `end` is the next field's offset, or the record's size after the last run.
   - A union's bit-field is a run of its own, from 0 to its type's size.
   - The element `U` is the widest of 8, 4, 2 and 1 that is no wider than the *first* bit-field's type (`bindings_bitfield_size`, `:1068-1074`) and divides both `start` and the length.
   - The run is used:
     - by `bindings_name_fields`, `:1117-1157`: a run of 0 bytes gets no `_bitfields_N`;
     - by `bindings_write_fields`, `:2170-2202`;
     - by the layout check, `bindings_check.cpp:43-77`, where a run's C offset is `start_byte`;
     - by the type-line check's parts, `bindings_c_parts`, `bindings_check.cpp:304-318`.
   - Nothing in it depends on the target.
2. **C's layouts.** Linux is `x86_64-unknown-linux-gnu`; Windows is `x86_64-pc-windows-msvc`. Sizes and alignments are in bytes.

   | struct | Linux size/align | Windows size/align | `main` on Linux | `main` on Windows |
   |---|---|---|---|---|
   | `{ long long : 64; }` | 8/1 | 8/8 | refused, align 1 vs 8 | `[1]u64` |
   | `{ int : 32; }`, `{ short : 16; }` | 4/1, 2/1 | 4/4, 2/2 | refused | ok |
   | `{ long long : 48; }` | 6/1 | 8/8 | refused, `[3]u16` | ok |
   | `{ long long : 64; long long : 64; }` | 16/1 | 16/8 | refused | ok |
   | `{ long long : 64; char c; }` | 9/1 | 16/8 | refused, size 9 vs 16 | ok |
   | `{ long long : 64; int x; }` | 12/4 | 16/8 | refused | ok |
   | `{ int x; long long : 64; }` | 16/4, bit-field at byte 8 | 16/8 | refused | ok |
   | `{ char c; int : 32; }` | 8/1, bit-field at byte 4 | 8/4 | refused | ok |
   | `{ long long : 64; short on : 16; short : 16; int : 32; }` | 16/2 | 16/8 | refused | ok |
   | `{ char c; int : 0; char d; }` | 5/1, `d` at 4 | 2/1 | refused, size 5 vs 2 | ok |
   | `{ char c; int : 0; }` | 4/1 | 1/1 | refused | ok |
   | `{ char c; int : 0; int x; }` | 8/4 | 8/4 | ok | ok |
   | `{ int : 32; int : 0; }` | 4/1 | 4/4 | refused | ok |
   | `union { long long : 64; char c; }` | 8/1 | 8/**1** | refused | **refused** |
   | `{ struct { long long : 64; }; char c; }` | 9/1 | 16/8 | refused | ok |
   | `{ short on : 16; long long : 64; }` | 16/2 | 16/8 | ok, `[8]u16` | refused, align 8 vs 2 |
   | `__attribute__((packed)) { long long a : 64; }` | 8/1 | 8/1 | refused | refused |

   - System V's C ignores unnamed bit-fields, zero-width ones included, when it aligns a record. Microsoft's ignores them only in a union.
   - Microsoft's C puts a `: 0` that follows a field that isn't a bit-field right after that field, not at its type's boundary: in `{ char c; int : 0; int x; }` it is at byte 1, with `x` at 4, so `main` writes `c`, the comment, `_bitfields_0: [3]u8;` and `x` on Windows, and no run field on Linux, where the `: 0` is at byte 4. In `{ char c; int : 0; char d; }` and `{ char c; int : 0; }` on Windows it is at byte 1 too, and keeps no byte.
   - Under System V, an unnamed bit-field that would straddle its type's unit moves to the next unit boundary. That leaves padding the record's alignment doesn't explain: `{ int x; long long : 64; }` and `{ char c; int : 32; }` above.
   - `bitfield_shared_unit` (`{ char c; unsigned a : 3; }`, Linux 4/4) is the named case, and stays refused (spec `:6514`).
3. **The prototype of Decision 1** (element cap plus gap start), built on both hosts and run on a 23-struct probe with `--target` for each system:
   - Every struct above binds, with C's size, alignment and offsets, but three:
     - `{ short on : 16; long long : 64; }` on Windows, which Task 3 fixes (Fact 10);
     - the packed one, which now binds, correctly, as `[8]u8`;
     - the zero-width cases that the prototype extended unconditionally, where Decision 1 refines the rule.
   - Linux's native output equals the Windows host's `--target=x86_64-pc-linux-gnu` output, but for the `clang arguments` line.
   - Every `tests/bindings` golden case still passes on both hosts. Windows gave 18 `.rig` cases equal and 15 `.err` cases equal but for CRLF. Linux gave 19 and 14. (At `62c7699c` there are 34 cases: 19 `.rig` and 15 `.err` on Windows, 20 and 14 on Linux; the prototype's comparison covered 33 of them. The real `run-tests` runs all 34.)
   - Unit tests: once the model's fields have sizes (Decision 7), only `check_offset` changes. Its `Late` and `Blank` models now bind (Decision 7).
4. **A C call through the prototype's bindings works on both hosts.** It covered compiled, `#run` and `unit-tests --interpret`, and is the `tests/libraries` case Task 2 adds:
   - `struct Big { long long : 64; long long : 64; int x; }`: Linux 20/4 as `[4]u32` + `x`; Windows 24/8 as `[2]u64` + `x`. Taken and returned by value, and by pointer.
   - `struct Small { char c; short : 16; char d; }`: Linux 5/1 as `c`, `[3]u8`, `d` (gap start); Windows 6/2 as `c`, `[1]u16`, `d`. Taken by value.
   - Both printed `while compiling: 3004`, `sizes 20 20 / 4 4, small 5 5` (Windows `24 24 / 8 8, small 6 6`), `make 7 take 7005 read 7` and `small 123`.
5. **System V passes some of these structs otherwise than Rig.** From clang's IR at `-O1` for Linux:
   - It passes:
     - `{ float f; int : 32; }` as `float`;
     - `{ double d; long long : 64; }` and `{ long long : 64; double d; }` as `double`;
     - `union { float f; int : 32; }` as `float`;
     - `{ long long : 64; int x; }`, `{ int x; long long : 64; }`, and a struct holding the first, as one `i32`;
     - and returns `{ long long : 64; int x; }` as `i32`.
   - Rig passes each as its full eightbytes, a run counting as INTEGER (`c_abi.cpp:33-72`).
   - Bound anyway, the calls are wrong. With the prototype on Linux: `f_u64int 7 (want 7005)`, `f_floatu 1077939128 (want 3005)`, `f_intu64 9000 (want 9005)`, `r_u64int 0 (want 42)`.
   - **`main` already binds three of them on Linux:** `{ float f; int : 32; }`, `{ double d; long long : 64; }` and `{ long long : 64; double d; }`, with `--target=x86_64-pc-linux-gnu`. Their calls are silently wrong.
   - Passed alike, since some INTEGER member shares each eightbyte:
     - `{ char c; int : 32; }` as `i64`;
     - `{ float f; int : 16; int on : 16; }` as `i64`;
     - `{ int x; int : 32; double d; }` as `i64, double`;
     - `{ char c; short : 16; char d; }` as `i40`;
     - `struct Big` (20 bytes) as `byval`, in memory as Rig does.
6. **System V is the host today.**
   - `bindings_by_value_reason` (`bindings.cpp:637-673`) calls `bindings_record_empty(…, !HOST_IS_WINDOWS && d->size <= 16)` (`:657`).
   - So on Windows, `rig bindings tests/bindings/unnamed_bitfields/header.h … -- -nostdlibinc --target=x86_64-pc-linux-gnu` binds `p_b3` and `p_bh`, which `expected.linux.rig` skips. Spec `:6533-6562` says the output is the target's, the same bytes on either host.
   - libclang has `clang_getTranslationUnitTargetInfo`, `clang_TargetInfo_getTriple` and `clang_TargetInfo_dispose` (`deps/llvm-windows/include/clang-c/Index.h:1150-1175`). `CLANG_FUNCTIONS` (`bindings.h:110-134`) lacks them.
7. **Why nothing that binds today changes** (Constraint 2):
   - A passing record has Rig's alignment equal to C's, so every run element is already no wider than the record's C alignment.
   - Its run offsets match, so Rig already puts each run, or the field after an empty one, where C does.
   - So neither new condition fires. Fact 3's goldens confirm it.
   - The exception is an anonymous member. Its own C alignment can be lower than the struct holding it, `{ double d; struct { long long : 64; }; }` on Linux. There `[1]u64` becomes `[8]u8`, and both lay out alike. The gap rule changes such a member's run too, by where it starts: `{ long long y; struct { int x; long long : 64; }; }`'s `[1]u64` becomes `[3]u32` from `x`'s end, and `{ int y; struct { char c; int : 0; }; }`'s member, which had no run field, gains `[3]u8`.
8. **Tests:**
   - `tests/bindings` cases: runner.cpp:276-301. Each runs twice and must match byte for byte. `NAME/args`' first line goes after `--`. `expected.windows.rig`/`expected.linux.rig` hold per-host output, and `.err` files work likewise.
   - `tests/libraries` cases: runner.cpp:211-275.
     - The `bindings` file holds `windows:`/`linux:` lines, which must rewrite the committed files exactly.
     - The `libraries` file lists `PATH both SRC.c`, built freestanding with `RIG_TEST_EXPORT`.
     - The `builds` file runs `:` and `--dynamic NAME : NAME`.
     - Then `expected.build.out` (`#run`), `expected.out` (one file for both hosts), and an interpreted run.
     - Model: `tests/libraries/bindings_per_platform`.
   - Unit models: `tests/unit/test_bindings.cpp`.
     - `bindings_model_field`, `:358-366`, sets no `C_Field.size`.
     - `bitfield_runs` is at `:926-991`, `skips_empty_by_value` at `:1185-1226`, and `check_accepts`, `check_offset` and `check_align` at `:2329`, `:2448` and `:2520`.
   - `tests/unit/test_bindings_clang.cpp:16-31` reads a header with up to two clang args.
9. **Where #283's limit is written:** only in PR #282's body, under Release notes, Limits: "So are unnamed `long long : 64` bit-fields on Linux (#283)." It's not in the spec, `site/`, README or CONTRIBUTING.
   - The `tests/bindings/unnamed_bitfields_big/header.h` comment and its `unsigned char : 8` fields work around it.
   - The maintainer strikes the #282 sentence after #283 merges, so no task does.
10. **A later, wider bit-field** (Task 3). Probed with pinned clang layouts for both targets, then with a prototype of all three tasks' layout rules, the bound being the widest type of the run's bit-fields. Sizes and alignments are in bytes; "refused" means `main` refuses it.

    | struct | Linux C | `main` | widest rule | Windows C | `main` | widest rule |
    |---|---|---|---|---|---|---|
    | `{ short on : 16; long long : 64; }` | 16/2 | `[8]u16` | `[8]u16` | 16/8 | refused | `[2]u64` |
    | `{ char a : 1; int b : 3; }` | 4/4 | refused | `[1]u32` | 8/4, `b` at 4 | refused | `[2]u32` |
    | `{ unsigned char lo : 4; unsigned hi : 28; }` | 4/4 | refused | `[1]u32` | 8/4 | refused | `[2]u32` |
    | `{ _Bool f : 1; long long big : 40; }` | 8/8 | refused | `[1]u64` | 16/8 | refused | `[2]u64` |
    | `{ char a : 1; long long : 40; }` | 6/1 | `[6]u8` | `[6]u8` | 16/8 | refused | `[2]u64` |
    | `{ int x; char a : 1; int b : 3; }` | 8/4 | **`[4]u8`** | `[1]u32` | 12/4 | **`[8]u8`** | `[2]u32` |
    | `{ long long x; _Bool f : 1; long long big : 40; }` | 16/8 | **`[8]u8`** | `[1]u64` | 24/8 | **`[16]u8`** | `[2]u64` |
    | `{ unsigned a : 3; unsigned b : 5; }` | 4/4 | `[1]u32` | `[1]u32` | 4/4 | `[1]u32` | `[1]u32` |
    | `union { char a : 1; int b : 3; }` | 4/4 | ok | `[1]u8`, `[1]u32` | 4/**1** | refused | `[1]u8`, `[4]u8` (Task 2's cap) |
    | `{ short s; char a : 2; int b : 20; }` | 8/4, `a` at 2, `b` at 4 | refused | **still refused**, `[3]u16` | 8/4, same | refused | **still refused** |

    - The bold `main` entries are bindings written today that Task 3 changes. Size, alignment and offsets are equal before and after, and both classify as INTEGER (System V) or pass by size (Windows), so only the Rig element type changes.
    - The last row stays refused by Task 3: its run starts at byte 2, so no single array element can be 4-aligned, while C aligns it to 4 through `b`. On both hosts the message is `is aligned to 4 bytes in C but 2 in Rig`. Task 4 binds it by splitting (Fact 11).
    - **Nothing committed changes.** Every committed run was checked: `bitfields`, `anonymous_named`, `anonymous_named_clash`, `bitfield_shared_unit`, `unnamed_bitfields`, `unnamed_bitfields_big` and `bindings_program`'s `thing.rig`. Each has a single bit-field or bit-fields of one type, or a first bit-field that is the widest. raylib.h has no bit-fields. With the prototype on both hosts, every golden passed (Windows 18 + 15, Linux 19 + 14). Both raylib files, `thing.rig` and `sizes_*.rig` came out byte for byte, but for the version line. Unit tests changed nowhere but Task 2's `check_offset`. (Four `interp_*` tests and `clang_api_missing` fail in the scratch tree for lack of `deps/`, as they do without the change.)
    - **A C call works on both hosts,** compiled, `--dynamic`, `#run` and interpreted. It covered `CharThenInt`, `NibbleWord` and `FlagBig`, each made by C by value, read back by value and by pointer, and `ShortThenLong` by pointer. The sizes and alignments equal C's. (Windows: 8/4, 8/4, 16/8, 16/8; Linux: 4/4, 4/4, 8/8, 16/2.)
    - **The freestanding C must not use `= {0}` or `memset`:** clang can lower either to a call to `memset`, which the freestanding DLL can't link (the runner compiles a case's C `-O2 -ffreestanding -g`, `c_compile_command` and `compile_case_c`, and links no C library). Zero the bytes in a loop.

11. **Splitting a run** (Task 4). Probed with pinned clang layouts for both targets. A prototype of Decision 11 on top of Tasks 2 and 3 was built on both hosts.

    | struct | Linux C | Windows C | `main` | Tasks 2–3 | Task 4 (both systems unless said) |
    |---|---|---|---|---|---|
    | `{ short s; char a : 2; int b : 20; }` | 8/4, `a` at 2, `b` at 4 | same | refused | refused | `s`, `[2]u8`, `[1]u32` |
    | `{ char c; char a : 2; short b : 9; }` | 4/2, `b` at 2 | same | refused | refused | `c`, `[1]u8`, `[1]u16` |
    | `{ short s; char a : 2; long long b : 63; }` | 16/8, `b` at 8 | same | refused | refused | `s`, `[6]u8`, `[1]u64` |
    | `{ float f; char : 2; long long b : 60; }` | 16/8, `b` at 8 | same | refused | refused | `f`, `[4]u8`, `[1]u64` |
    | `{ char c; char a : 3; short b : 12; int d : 20; }` | 8/4, units at 1, 2, 4 | same | refused | refused | `c`, `[1]u8`, `[1]u16`, `[1]u32` |
    | `{ int x; short s; char a : 2; int b : 20; }` | 12/4 | same | **`[6]u8`** | `[3]u16` | `[3]u16`: no split, `x` aligns it |
    | `{ int a : 20; char c : 8; }` | 4/4, `c` at byte 3, inside `a`'s unit | 8/4, `c` at 4 | `[1]u32` / `[2]u32` | same | same: no split |
    | `{ short s; char a : 2; int b : 12; }` | 4/4, `b` in the `int` at byte 0, over `s` | 8/4, `b` at 4 | refused | refused | Linux **still refused**; Windows `s`, `[2]u8`, `[1]u32` |
    | `bitfield_shared_unit`'s `{ char c; unsigned a : 3; }` | 4/4, `a` in the `unsigned` at 0, over `c` | 8/4 | Linux refused | same | Linux **still refused**; Windows unchanged `[1]u32` |
    | `O { int x; struct { short s; char a : 2; int b : 20; }; }` | 12/4, member 8/4 at 4 | same | member **`[6]u8`** | member `[3]u16` | member `[3]u16`: no split, O passes the check (Settled 5) |
    | `P { short t; struct { short s; char a : 2; int b : 20; }; }` | 12/4, member 8/4 at 4 | same | refused, `is 12 bytes in C but 10` | refused | member `s`, `[2]u8`, `[1]u32` |
    | `Q { int x; short t; struct { short s; char a : 2; int b : 20; }; }` | 16/4, member 8/4 at 8 | same | refused, `puts 's' at byte 8 in C but 6` | refused | member `s`, `[2]u8`, `[1]u32` |
    | `{ short s; char a : 2; int : 0; int b : 20; }` | 8/4, `: 0` and `b` at 4 | same | refused | refused | `s`, `[1]u16` (`a` and the `: 0`, the `: 0`'s `int` bounding it), `[1]u32` |

    The last four rows were added when Settled 5 narrowed Decision 11: their C layouts and `main`'s output were probed with the pinned clang and `main`'s `rig bindings` for both targets, not with the prototype. `Q` is refused only by an offset, its alignment being C's: the member, aligned to 2 in Rig, starts at byte 6.

    - **What stays refused, and why:** a bit-field whose storage unit begins before the run, inside the field before it, is irreducible. Under System V, `a` in `bitfield_shared_unit` lives in the `unsigned` at byte 0, which `c` begins. No Rig field can start inside `c`, so no field holds the unit at its alignment, and Rig's struct stays less aligned than C's. The check still says `is aligned to 4 bytes in C but 1 in Rig` (and `… but 2` for the `int : 12` row), as today.
    - **Every probe struct but those two binds** with C's size, alignment and offsets on both hosts, and both hosts' outputs are identical but for the `clang arguments` line.
    - **A C call through the split structs works on both hosts,** compiled, `--dynamic`, `#run` and interpreted:
      - `ShortThenInt` made by C by value and read by value and by pointer: `sti 32012345 32012345`;
      - `ThreeUnits` made and read by value: `tu 154000777`;
      - `FloatThenLong` set and read by pointer: `ftl 2000123456789`;
      - sizes and alignments equal C's on both: 8/4, 8/4, 16/8.
      - The prototype had no Task 1. With it, Linux skips `FloatThenLong` by value: clang passes it as `(float, i64)`, and Rig would pass `(i64, i64)`, since `f`'s eightbyte also holds the unnamed bit-field's piece. `ShortThenInt`, `ThreeUnits` and `CharThenShort` pass in one integer register both ways (clang: `i64`, `i64` and, for the 4-byte `CharThenShort`, `i32`; Rig: one `i64` piece) and are bound.
    - **Nothing committed changes, and nothing that binds today changes.** The prototype split an anonymous member that the struct holding it aligns (`O` above): its own record can be less aligned in Rig than in C while the outer struct passes the check. Settled 5 rules that out: Decision 11 splits a member only when the struct holding it would be refused (`P`, `Q`), so `O` keeps Task 3's output. With the prototype of Tasks 2–4, every golden passed on both hosts (Windows 18 + 15, Linux 19 + 14). Both raylib files, `thing.rig` and `sizes_*.rig` came out byte for byte. Fact 2's and Fact 10's probe outputs were identical with and without the split. The unit tests changed nowhere beyond Task 2's `check_offset`.
    - **Freestanding test C with floats** needs `_fltused` on Windows; the runner already links its `c_fltused.obj` (`fltused_object`, runner.cpp:1300-1322) into every case's DLL (`build_case_library`), so the case's C needn't define it.

## Decisions this plan makes

1. **The run rule** (Task 2, `bindings_bitfield_run`). Two changes, nothing else:
   - **Cap:** `U` is also no wider than the record's C alignment, `d->align` (8 when it's not positive). That alone fixes every alignment refusal in Fact 2, for both rules and both targets. It needs no target: clang's alignment already says whether the unnamed fields counted.
   - **Gap start, structs only.** Let `prev_end` be where the field before the run ends in C, `offset_bits / 8 + max(size, 0)` of `fields[first - 1]`, or 0 for the record's first field.
     - The run starts at `prev_end` instead, with `U` and the count chosen again (`U` then divides `prev_end`), when Rig would put the next thing before C does:
       - a run that keeps bytes, when `align_up(prev_end, U) < start`;
       - a run that keeps none (only zero-width bit-fields), when it ends before C's next offset. For the field after it, that means `align_up(prev_end, A) < end`, `A` that field's alignment in Rig (`bindings_field_align`, Decision 12). For the record's end, it means `align_up(prev_end, d->align) < end`.
     - That fixes the straddling and zero-width cases of Fact 2.
     - `{ char c; int : 0; int x; }` keeps its output: no field for the run on Linux, `_bitfields_0: [3]u8;` on Windows (Fact 2).
     - A run that keeps no byte still has no `_bitfields_N`. One that the gap gives bytes gets one.
   - **Not changed by Task 2:** the "first bit-field's type" bound, which Task 3 replaces (Decision 10), and unions (no gap; their runs start at 0).
2. **A gap run's bytes are C's padding plus the bit-fields' storage.** The comment above it still names the bit-fields. A program masking `_bitfields_N` counts from the run's start, as today.
3. **System V comes from the target.**
   - `struct Bindings` gains `bool system_v;`: the target's calling convention is System V.
   - `bindings_read_header` sets it right after the parse succeeds. It's true unless the triple (`clang_TargetInfo_getTriple`) contains `-windows`, which clang's normalised triples have for every Windows target (`x86_64-pc-windows-msvc`, MinGW's `x86_64-w64-windows-gnu`, Cygwin's `x86_64-pc-windows-cygnus`), or `-uefi` (`x86_64-unknown-uefi`), whose C passes records as Windows' does.
   - `read_target_system_v` reads the host default, Linux's and Windows' targets, and MinGW's (`--target=x86_64-w64-mingw32`), Cygwin's (`x86_64-pc-cygwin`) and UEFI's (`x86_64-unknown-uefi`), each of the last three not System V.
   - The three functions join `CLANG_FUNCTIONS`.
   - `bindings.cpp:657` uses `n->b->system_v` in place of `!HOST_IS_WINDOWS`.
   - Unit-test models default to `false`, today's Windows behaviour.
4. **The by-value skip** (Task 1).
   - `bindings_by_value_reason` gains a last check, after `empty_inside`: `system_v`, the record at most 16 bytes and above 0, and `bindings_system_v_differs` true give the Global Constraints' reason.
   - `bindings_system_v_differs` walks the record. Fields of anonymous members and records held by value count at their offsets; arrays count each element. It builds two masks of the record's two eightbytes:
     - `c`: eightbytes holding an INTEGER-class C member. That's an integer, `_Bool`, enum or pointer field, by its bytes, or a named bit-field of nonzero width, by the bytes its bits are in.
     - `rig`: `c` plus each run's bytes, `[start, start + count × U)`, from `bindings_bitfield_run`.
     - Floats add to neither. It differs when `rig & ~c` is nonzero.
   - The existing empty rule stays first, with its message, so `B3`/`BH` keep `an empty struct`.
   - Over 16 bytes, both pass in memory, so nothing differs.
   - Windows' C passes by size alone, so `system_v` false skips nothing new.
   - A parameter or result the options file gives a type skips none of its C type's reasons, this one included. The type line's check refuses it instead (Decision 13).
5. **Order in the file:** `Bindings_Bitfield_Run`, `bindings_bitfield_size` and `bindings_bitfield_run` move up, before `bindings_record_empty` (`:573`), unchanged in Task 1, so the by-value code can call them. `bindings_c_size` and `bindings_c_align` (C size and alignment of a `C_Type`) go there too.
6. **Goldens:**
   - `unnamed_bitfields_big` gets `long long : 64` back, as the issue asks: `B16` is two of them, `B17` two and an `unsigned char : 8`.
   - New per-host `unnamed_bitfields_align` (Task 2).
   - New cross-target `unnamed_bitfields_by_value` (`args`: `-nostdlibinc --target=x86_64-pc-linux-gnu`, one `expected.rig` for both hosts). Task 1 creates it, and Task 2 adds the structs only it makes bindable.
   - Windows-target behaviour is covered by the host-native cases on Windows, by the model test with `system_v` false, and by the triple test.
7. **Unit-test models get sizes.**
   - `bindings_model_field` gains `s64 size = -1`. -1 means the model type's C size, from a new `bindings_model_size(const Bindings *, const C_Type *)`: an int, `_Bool` or float by its size, a pointer 8, an array count × element, and a named type by its typedef, enum integer or record size.
   - `check_offset`'s `Late` and `Blank` then bind under the gap rule, correctly. They move to `check_accepts`.
   - `check_offset` keeps both messages through copies whose `c` has an explicit C size of 3, a C field Rig writes smaller, so the run's C start is past where Rig puts it. The expected strings don't change.
8. **The C call** (Task 2): a new `tests/libraries/bindings_unnamed_bitfields`, per-platform bindings like `bindings_per_platform`. It has no debugger script: the debug info of a `[N]u8` field isn't new.
9. **#282's note:** this PR's `## Fixed` list says it. The maintainer strikes the sentence in #282's body after the merge, and no task touches #282.
10. **The widest bound** (Task 3).
    - In a struct, `U` is no wider than the widest `bindings_bitfield_size` of the run's bit-fields, `first` to `run.end`, zero-width ones included. They have a type too, and under Microsoft's rules they end a unit of it. A union's run is a single bit-field, so nothing changes there.
    - The cap (Decision 1) still applies, so the run is never more aligned than the record in C.
    - A run whose start can't hold the wide element is left to Task 4's split (Decision 11).

11. **Splitting** (Task 4).
    - **When:** `bindings_split_runs(b, d)` is true for a struct (never a union) when both hold (Settled 5):
      1. The alignment Rig would give it with one field per run is below `d->align`. That alignment is the largest of each run's element (Tasks 2–3's rule) and each other field's alignment in Rig (`bindings_field_align`, Decision 12), an anonymous member's by this same rule over its record (`bindings_unsplit_align`), so the whole is `bindings_unsplit_align(d)`. Packed records (`align` 1) never split: nothing is aligned less than 1, so they need no early return. Over-aligned ones may, but stay refused.
      2. The layout check would refuse, with one field per run, the struct it compares `d` in. For a record that isn't an anonymous member (`!d->anonymous_member`: a top-level struct, one named after its field, a shared member's own record), that's `d` itself, and 1 already makes the check refuse it, by its alignment. For an anonymous member it's the nearest record holding it, through anonymous members, that isn't one. `Bind_Decl.outer` isn't that: it is the topmost record, past a record named after its field. Nothing in `Bindings` links an anonymous member's record to its holder, so it's found by walking each record that isn't an anonymous member down through its anonymous members (only when 1 holds, which is rare). The check would refuse that struct when Rig's layout of it with one field per run differs from C's in size, alignment or any offset, an anonymous member's fields' among them. That layout places each field at the first multiple of its alignment from the end of the one before it. A plain field has its size and alignment in Rig (`bindings_field_size`, `bindings_field_align`, Decision 12), a run its element and count, and an anonymous member this same layout of its record, its alignment found first (`bindings_unsplit_align`) so that the member is laid out once, at its place. A union's fields are all at 0, and the size is rounded up to the alignment, so a holder with tail padding (`OZ { int x; struct { short s; char a : 2; int b : 20; }; char z; }`, 16 bytes) matches C's size and its member isn't split.
      - So `O` (Fact 11) isn't split: its member starts at byte 4 in Rig too. `P` (refused by its size) and `Q` (refused by an offset) are: their member, aligned to 2, would start at byte 2 or 6, not 4 or 8.
    - **Where:** in such a struct, a run is cut before a nonzero-width bit-field whose storage unit starts at or past the end of every unit before it in the run, and of every earlier bit-field's bits. Packing (`#pragma pack`, `packed`) lets a bit-field's bits run past its unit: under `#pragma pack(2)` Linux's C puts `{ char c; char a : 6; char b : 6; short d : 4; }`'s `b` across bytes 1 and 2, so `d`'s unit at byte 2 starts before `b`'s bits end and cuts nothing; the run stays one `[3]u8` and the struct stays refused, aligned to 2 in C (`check_align`'s `PackTwo`, `PackFour`, `PackOne` and `Trailing`). Only nonzero-width bit-fields have units here. The unit is `[u, u + T)`, `T` its type's size and `u = offset_bits / (8T) × T`. Zero-width bit-fields never cut, have no unit that a later bit-field must start past, and stay in the piece before them: in `{ short s; char a : 2; int : 0; int b : 20; }` the cut is before `b`, though the `: 0`'s `int` would be `b`'s own. A unit that starts inside an earlier one (`{ int a : 20; char c : 8; }` on Linux) never cuts.
    - **Pieces:** each is a run of its own for every user (naming, writing, the layout check, the type line's check, whose `bindings_c_parts` compares a type line's struct with each piece, and the by-value walk), since they all step `k = run.end`.
      - A piece after a cut starts at its first bit-field's unit start. The piece before it ends there, so the pieces are contiguous and cover what the single run covered.
      - The gap rule (Decision 1) applies to the first piece only. A later piece's field before it is a bit-field, so its start is already its own.
      - Each piece's element follows Decisions 1 and 10 over its own bit-fields.
    - **Names and comments:** each piece gets its own `_bitfields_N` (counting continues through the record) and its own comment naming its bit-fields, so a split run reads as consecutive runs.
    - **By value:** Task 1's walk needs no change. The pieces cover the same bytes as the single run, so Rig's INTEGER mask is the same. A split struct is skipped on Linux exactly when its eightbytes' classes differ (Fact 11's `FloatThenLong`).
12. **A plain field's size and alignment are those of the type Rig writes for it; a type-lined field's are clang's** (after the first review, corrected after the second). `C_Field` gains `align`, clang's `clang_Type_getAlignOf` of its type. The run rule's gap start (Decision 1) and both of Decision 11's conditions take a plain field's size and alignment from `bindings_field_size` and `bindings_field_align`, which model what the layout check compares, Rig's struct: for a field with a type line (`type_option`), whose Rig type this file doesn't lay out, `C_Field.size` and `C_Field.align` when clang gives them; for every other field, and where clang gives none (a flexible array member's size, a unit model), `bindings_c_size` and `bindings_c_align` of its C type, which are the size and alignment of the Rig type written for it. A field of a type Rig has none for is written only with a type line, so it is always among the first.
    - Why: `bindings_c_size` and `bindings_c_align` know nothing of a type Rig has none for, which only a type line binds. They give 0 and 1 for `_Complex float`, so `struct S { _Complex float z; short s; char a : 2; int b : 20; }` with `type S.z [2]float32`, which binds on `main` as one run, was split, and `struct G { char c; int : 0; _Complex float z; }` gained a `_bitfields_0: [3]u8;` on Linux that `main` doesn't write. Both now come out as on `main`, but for Task 3's widening (`S`'s run is `[3]u16`).
    - Pinned by the `options_type_layout` golden (Linux's target, on both hosts) and the `split_runs_clang_facts` unit test.
    - Why not clang's for every field (the second review): for a typedef with an `aligned` attribute, Rig writes the typedef's type (`typedef long long ll4 __attribute__((aligned(4)));` is `ll4 :: s64;`, aligned to 8), so clang's 4 made condition 1 say "Rig would align it less than C" where Rig doesn't. `struct Y3 { ll4 y; int i; char a : 2; long long b : 60; }` was split on both targets (`main`: one `[12]u8`), `struct Y4 { ll4 y; short s; char a : 2; int b : 20; }` on Windows (`main`: `[6]u8`), and `struct X { a8 x; char a : 2; long long b : 40; }` (`a8` an `int` aligned to 8) was refused, though Rig's `s32` leaves it splittable. Condition 1 also took an anonymous member at its C record's alignment, where Rig's unsplit layout of it is what the check sees: `struct AY3 { struct { ll4 y; }; int i; char a : 2; long long b : 60; }` was split on Linux, whose C aligns the member to 4 and Rig to 8; condition 1 is now `bindings_unsplit_align(d) < d->align`. Now `Y3`, `Y4` and `AY3` keep one run, `main`'s widened by Task 3 (`[3]u32`, `[3]u16`), and `X` is split, `[4]u8` and `[1]u64`.
    - Pinned by the `bitfield_split_aligned` golden (each host's own target; `Y4` under `_WIN32`, since Linux's C aligns it to 4 and the check refuses it there, as on `main`) and the `split_runs_rig_alignment` unit test. `options_type_layout`'s `HZ` (`struct HZ { _Complex float z; struct { short s; char a : 2; int b : 20; }; }`, `type HZ.z [2]float32`) pins the type-lined field's size: counted at 0 bytes, its member would be split.
13. **A type line can't bind what System V passes without its unnamed bit-fields** (after review). For a System V target, a parameter or result given a type whose C type is a struct or union of 1 to 16 bytes that System V's C passes as nothing (`bindings_record_empty` with System V's rule) or otherwise than Rig (`bindings_system_v_differs`) is refused by the type line's check (`bindings_system_v_otherwise`): `options:4: 'take_f.v' is 'struct F' in C, which System V's C passes without its unnamed bit-fields; skip it with the options file, as in skip take_f`, said with the size and kind lines, in the header's order, status 1.
    - Why: spec 10.10 says a type-lined parameter has none of its C type's skip reasons, so `type take_int.v FInt` (`FInt { float f; unsigned pad; }`, of `F`'s size and kinds) bound `int take_int(struct F v)`, and the call was silently wrong on Linux. No Rig type the type line's check takes passes as System V passes `F`: one with the bit-field's bytes as an integer is INTEGER there; one with them as a float (`{ f: float32; pad: float32; }`) would be passed as C passes `F`, but the kind check refuses a float where C has a run of bit-fields; and one without them is too small. So the line is refused, as one for a struct with no size is, rather than the function skipped behind the line's back. Windows' C passes by size, so for a Windows target the type is compared as any other.
    - Pinned by the `options_type_bitfields` golden (`take_f`, `make_f`, and, after the second review, `take_ft`, whose `FT` is a typedef of `F`, also refused, and `take_big`, a 24-byte `BigF` that System V passes in memory, as Rig does, which binds) and the `check_type_option_system_v` unit test, for both targets.

## Review Focus

1. **A struct of up to 16 bytes passed by value on Linux whose eightbyte holds only floats, or nothing, beside unnamed bit-fields.** A wrong call is silent (Fact 5). Expected: skipped with the new reason, as a parameter, a result, inside a function pointer, nested in a struct or an array, and in a union. Task 1's model test and by-value golden cover each.
2. **Bindings written for the other system.** On Windows with `--target=x86_64-pc-linux-gnu`, or on Linux with the Windows target, the output must equal that system's own. Expected: the System V rules follow the triple. Task 1's golden runs on both hosts with one `expected.rig`, and its triple test reads both targets plus the host default.
3. **Runs after padding C inserts:** straddling unnamed bit-fields, `: 0` between plain fields, and `: 0` at the end. Expected: offsets and size equal C's, and a run that needs no gap keeps its output (`{ char c; int : 0; int x; }`). Task 2's `bitfield_runs` models and the `unnamed_bitfields_align` golden cover them.
4. **The cap and the split must not hide a real mismatch.** An over-aligned record of unnamed bit-fields stays refused, `aligned(16)` giving C 16 and Rig 8. So do packed records with plain fields (`layout_packed`), `layout_aligned`, and the shared storage on Linux (`bitfield_shared_unit`). Task 2 adds `Over` to `check_align`, and those goldens must stay byte for byte. A struct whose bit-field's unit begins inside the field before it stays refused on Linux after splitting (Fact 11): Task 4's `bitfield_split_shared` golden and `check_align` model pin it.
5. **Output stability:** a binding written today stays the same except for Task 3's widening. Expected: every untouched golden, raylib's two files, and every `tests/libraries` binding are unchanged.
   - The anonymous-member exception (Fact 7) gets a model in `bitfield_runs` that pins its new `[8]u8`, with a comment saying why it changed.
   - Task 3's change is pinned by `bitfield_widest`'s `IntCharInt` (Linux `[1]u32`, Windows `[2]u32`), with a header comment naming the old output.
   - The widened structs' by-value passing is unchanged: Task 3's library case returns and passes `IntCharInt` (`{ int x; unsigned char a : 1; unsigned int b : 3; }`, `[4]u8` and `[8]u8` before) by value on both hosts, and checks its layout against C's.
   - Splitting never touches a struct that binds with one field per run: `bitfield_split`'s `IntShortThenInt` and `InsideUnit` (`{ int a : 20; char c : 8; }`) pin that, unchanged from Task 3. Nor an anonymous member inside one (Settled 5): `bitfield_split`'s and `bitfield_runs`' `O` keeps `[3]u16`, beside `P` and `Q`, whose members are split.

---

### Task 1: The System V rules follow the target, and unnamed bit-fields' by-value skip

**Files:**
- Modify:
  - `src/bindings.h`: `CLANG_FUNCTIONS` `:110-134` (three functions); `struct Bindings` `:402-408` (`system_v`, commented); the `bindings_read_header` comment.
  - `src/bindings_clang.cpp`: `bindings_read_header` `:1464-1552`, setting `system_v` after the diagnostics check.
  - `src/bindings.cpp`:
    - move the run code (Decision 5);
    - add `bindings_c_size`;
    - add `bindings_system_v_differs`;
    - `bindings_by_value_reason` `:637-673`, with its comment, and `:657`;
    - `bindings_record_empty`'s comment `:587-595` ("with `system_v`" now means the target's).
  - `docs/rig-spec.md`:
    - `:6526`: "on Linux" becomes "for a System V target (Linux's, or one `--target` names)". Add the new skip after the empty-struct sentence, its example `struct F { float f; int : 32; };` (C passes `f` in a float register and not the bit-field's bytes, where Rig would pass all 8 in an integer one), and the message.
    - `:6533` (**One file for each system**): one sentence saying the calling-convention rules (the skips) follow the target too.
- Create: `tests/bindings/unnamed_bitfields_by_value/{header.h,args,expected.rig}`.
- Test: `tests/unit/test_bindings.cpp`, `tests/unit/test_bindings_clang.cpp`.

**Interfaces:**
- Produces:
  - `bool Bindings::system_v`.
  - `static s64 bindings_c_size(const Bindings *b, const C_Type *t)`.
  - `static bool bindings_system_v_differs(const Bindings *b, const Bind_Decl *d)`. It is true when C classes an eightbyte of record `d` (≤ 16 bytes) without INTEGER where Rig's bindings do.
  - `bindings_bitfield_run` moved above `bindings_record_empty`, signature unchanged.

- [ ] **Step 1: Write the failing unit tests.**
  - `test_bindings_clang.cpp`: `TEST(read_target_system_v)` reads `struct S { int x; };` three times. With no args, `CHECK(b.system_v == !HOST_IS_WINDOWS)`. With `"-nostdlibinc", "--target=x86_64-pc-linux-gnu"`, `CHECK(b.system_v)`. With `"-nostdlibinc", "--target=x86_64-pc-windows-msvc"`, `CHECK(!b.system_v)`.
  - `test_bindings.cpp`: `TEST(skips_unnamed_bitfields_by_value)`. A helper builds the model with Linux's layouts (Fact 5):
    - `FloatU` 8/4: `f` float at 0, unnamed `int : 32` at bit 32.
    - `LeadU` 16/8: unnamed 8-byte `: 64` at 0, `d` double at 64.
    - union `FloatOr` 4/4: `f`, unnamed `int : 32` at 0.
    - `FloatHolder` 8/4 holding a `FloatU` at 0.
    - `FloatArr` 8/4 holding `FloatU[1]`.
    - `Named` 8/4: `f`, unnamed `int : 16` at 32, `on` `int : 16` at 48.
    - `Split` 16/8: `x` int at 0, unnamed `int : 32` at 32, `d` double at 64.
    - `Wide` 24/8: doubles at 0 and 64, unnamed `int : 32` at 128.
    - `B3` 1/1: unnamed `int : 3`.
    - Functions:
      - `take_float_u(FloatU, int)`, `take_lead_u`, `take_float_or`, `take_holder`, `take_arr`;
      - `make_float_u() -> FloatU`;
      - `call_float(cb: (FloatU) #c_call)`;
      - `take_named`, `take_split`, `take_wide`, `take_b3`;
      - `by_pointer(*FloatU)`.
    - With `b.system_v = true`, `bindings_model_skipped` is exactly:
      ```
      take_float_u: it passes 'FloatU', which System V's C passes without its unnamed bit-fields, by value
      take_lead_u: it passes 'LeadU', which System V's C passes without its unnamed bit-fields, by value
      take_float_or: it passes 'FloatOr', which System V's C passes without its unnamed bit-fields, by value
      take_holder: it passes 'FloatHolder', which System V's C passes without its unnamed bit-fields, by value
      take_arr: it passes 'FloatArr', which System V's C passes without its unnamed bit-fields, by value
      make_float_u: it passes 'FloatU', which System V's C passes without its unnamed bit-fields, by value
      call_float: it passes 'FloatU', which System V's C passes without its unnamed bit-fields, by value
      take_b3: it passes 'B3', an empty struct, by value
      ```
      Declare the functions in this order, so the skipped list comes out in it.
    - With `system_v = false`, a fresh model gives an empty skipped list.
- [ ] **Step 2: Write the failing golden.** `tests/bindings/unnamed_bitfields_by_value/`:
  - `args` holds `-nostdlibinc --target=x86_64-pc-linux-gnu`.
  - `header.h` declares the structs of Step 1 as C (`long long : 64` for `LeadU`, plus `struct DoubleU { double d; long long : 64; };` and `B3`), the same functions with `int` results, and a comment in `unnamed_bitfields`' style saying what each shows and that the args make the output Linux's on either host.
  - Write `expected.rig` by hand from the rules (header comment as `unnamed_bitfields`', `clang arguments: -nostdlibinc --target=x86_64-pc-linux-gnu`): the eight skips of Step 1 plus `take_double_u`, every struct written, and the bound functions.
- [ ] **Step 3: Build and run the tests to see them fail.** Run `bin/unit-tests` and `bin/run-tests`.
  - Expected: `read_target_system_v` doesn't compile until `system_v` exists. Add the field alone first; it then fails on the target cases.
  - `skips_unnamed_bitfields_by_value` lists nothing.
  - `tests/bindings/unnamed_bitfields_by_value` differs on both hosts: every function bound, and on Linux `take_b3` stays skipped.
- [ ] **Step 4: Implement** Decisions 3 to 5: the three libclang functions, `system_v` from the triple (disposing the string and the info), the move, `bindings_c_size`, `bindings_system_v_differs`, and the new last check in `bindings_by_value_reason` with its comment.
- [ ] **Step 5: Run both hosts' full commands** (Global Constraints).
  - Expected: all pass.
  - The cross-target golden is the same bytes on both.
  - `unnamed_bitfields` and raylib are unchanged.
  - On Windows, `rig bindings tests/bindings/unnamed_bitfields/header.h -o x.rig --library unnamed_bitfields -- -nostdlibinc --target=x86_64-pc-linux-gnu` now skips `p_b3` and `p_bh` (Fact 6). Check by hand.
- [ ] **Step 6: The spec** (Files). Commit `rig bindings: System V rules follow the target, unnamed bit-fields' skip`. Push, and update draft PR #291's body with `## Fixed`.

### Task 2: Runs of unnamed bit-fields laid out as C aligns them

**Files:**
- Modify:
  - `src/bindings.cpp`:
    - `bindings_bitfield_run` (moved by Task 1), its struct's comment and its comment: Decision 1;
    - add `bindings_c_align` beside `bindings_c_size`;
    - `bindings_name_fields`' comment, `:1110-1116`, on a run that keeps no byte.
  - `src/bindings_check.cpp:34-42`: the comment, since a run's C offset may be its gap's start.
  - `tests/bindings/unnamed_bitfields_big/{header.h,expected.linux.rig,expected.windows.rig}`: Decision 6. The header comment drops the workaround and says the bytes are `[16]u8`/`[17]u8` on Linux, where C aligns them to 1, and `[2]u64`/`[3]u64` on Windows.
  - `tests/bindings/unnamed_bitfields_by_value/{header.h,expected.rig}`: add `TailInt { long long : 64; int x; }`, `GapInt { int x; long long : 64; }`, `TailHolder { struct TailInt inner; }`, `CharGap { char c; int : 32; }`, `Small`, `Big` (Fact 4), with:
    - `take_*` for each: `take_tail_int`, `take_gap_int`, `take_tail_holder` (Task 1 already declares `take_holder`, for `FloatHolder`), `take_char_gap`, `take_small`, `take_big`;
    - `make_tail_int`;
    - `call_tail(int (*cb)(struct TailInt t))`;
    - `use_pointers(struct TailInt *, struct GapInt *)`.
    - Skipped on Linux: `take_tail_int`, `take_gap_int`, `take_tail_holder` (its reason names `TailHolder`, its own struct), `make_tail_int` and `call_tail`. Bound: `take_char_gap`, `take_small`, `take_big` and `use_pointers` (Fact 5).
  - `docs/rig-spec.md`:
    - `:6514`: the run covers from the byte of its first bit, or, when Rig would put what comes next before C does, from the end of the field before it. That's the padding an unnamed bit-field moved past its unit's boundary, or a `: 0`, leaves.
    - `U` is also no wider than the struct's or union's alignment in C. Add one example: under System V an unnamed bit-field doesn't align its struct, nor a union's on Windows, so `struct { long long : 64; }` is `_bitfields_0: [8]u8;` on Linux and `[1]u64` on Windows, and `struct { int x; long long : 64; }` is `x: s32; _bitfields_0: [3]u32;` on Linux.
    - The `_bitfields_N` sentence gains: a run of only `: 0` bit-fields keeps bytes when it covers padding.
    - `:6643`: unchanged in substance. Check it still reads true: the check still compares each run at its start.
- Create:
  - `tests/bindings/unnamed_bitfields_align/{header.h,expected.linux.rig,expected.windows.rig}`;
  - `tests/libraries/bindings_unnamed_bitfields/{bindings,builds,libraries,main.rig,bits_linux.rig,bits_windows.rig,expected.build.out,expected.out,lib/bits.h,lib/bits.c}`.
- Test: `tests/unit/test_bindings.cpp`.

**Interfaces:**
- Consumes: Task 1's `bindings_c_size`, the moved `bindings_bitfield_run`, `Bindings::system_v`, `bindings_system_v_differs` (which sees the new run bytes without change).
- Produces:
  - `static s64 bindings_c_align(const Bindings *b, const C_Type *t)`: an int, `_Bool` or float by its size, a pointer 8, an array by its element, a typedef by its type, an enum by its integer, a record by its `align` (1 when not positive), anything else 1.
  - The test helper `bindings_model_size` and `bindings_model_field`'s `size` parameter (Decision 7).

- [ ] **Step 1: Give the unit models sizes** (Decision 7) and run `bin/unit-tests`. Expected: all pass, since `main`'s rule ignores field sizes. Commit nothing yet.
- [ ] **Step 2: Write the failing unit tests.**
  - **`bitfield_runs`**, new models in C's layouts (Fact 2):
    - `Only64` 8/1 → `[8]u8`;
    - `Only64Ms` 8/8 → `[1]u64`;
    - `ThenShort` 16/2 → `[8]u16`;
    - `AfterInt` 16/4, `x` then unnamed `: 64` at bit 64 → `x: s32;` and `_bitfields_0: [3]u32;`;
    - `ZeroWidth` 5/1, `c`, `int : 0` at 32, `d` at 32 → `c`, `// an unnamed bit-field (0 bits), …`, `_bitfields_0: [3]u8;`, `d`;
    - `ZeroEnd` 4/1 → `c`, `_bitfields_0: [3]u8;`;
    - `ZeroThenInt` 8/4 → `c`, the comment alone, `x` (unchanged);
    - union `EitherByte` 8/1 → `_bitfields_0: [8]u8;` and `c: s8;`;
    - `HeldLow` 16/8: `d` double, then an anonymous member 8/1 at byte 8 holding unnamed `: 64`. Its member's run is `[8]u8`, with a comment that this is Fact 7's one changed output.
  - **`check_accepts`:** add those models, and `Late` and `Blank` as they were (now with sizes). Expected: the check says nothing.
  - **`check_offset`:** `Late` and `Blank` become copies whose `c` field has `size` 3 (Decision 7). Expected strings unchanged.
  - **`check_align`:** add `Over` 16/16, unnamed 8-byte `: 64` at 0, declared after `U`. Expected a fourth line, after `U`'s (the check says each record in the order the test declares them): `h.h's 'Over' is aligned to 16 bytes in C but 8 in Rig; skip it with the options file, as in skip Over`.
- [ ] **Step 3: Write the failing goldens.**
  - `unnamed_bitfields_align/header.h`: Fact 2's structs (the Linux-refused ones, `{ char c; int : 0; int x; }`, `{ char c; int : 0; }`, the union and the anonymous member), each taken by pointer by one `void use(...)`, with a comment per group.
  - Its expected files come from Fact 3's prototype output (re-derive by hand from Decision 1, not by running the new code).
  - On `main` it fails on Linux, each of Fact 2's Linux-refused structs in it refused on a line of its own, and on Windows, where the union and the packed struct are refused (both `is aligned to 1 byte in C but 8 in Rig`, probed with `main`'s `rig bindings`).
  - Also make the `unnamed_bitfields_big` and `unnamed_bitfields_by_value` changes (Files).
- [ ] **Step 4: Write the failing library case** `tests/libraries/bindings_unnamed_bitfields` (Fact 4, model `bindings_per_platform`):
  - `lib/bits.h` has `BITS_API` empty unless defined, and declares, each function starting with `BITS_API` as `sizes.h`'s do with `SIZES_API` (so the Windows DLL exports it):
    - `Big`, `Small`, `GapInt`;
    - `BITS_API struct Big big_make(int x);`
    - `int big_take(struct Big b, int y);`
    - `int big_read(const struct Big *b);`
    - `int small_take(struct Small s, int y);`
    - `int gap_read(const struct GapInt *g);`
    - `int gap_take(struct GapInt g);`, skipped on Linux, never called;
    - `int bits_size(int which);` and `int bits_align(int which);`, `which` 0 Big, 1 Small, 2 GapInt.
  - `lib/bits.c` defines `BITS_API` as `RIG_TEST_EXPORT`. `big_make` fills the struct's bytes with 0xAB in a loop over `unsigned char *`: no `memset`, as the runner compiles freestanding. Then it sets `x`.
  - `bindings`: `windows: lib/bits.h -o bits_windows.rig --library bits` and `linux: lib/bits.h -o bits_linux.rig --library bits`. `libraries`: `lib/bits both lib/bits.c`. `builds`: `:` and `--dynamic bits : bits`.
  - `main.rig` loads the system's file:
    - a top-level `#run` printing `while compiling: %d` of `big_take(big_make(3), 4)`;
    - `main` printing, for each struct, `NAME is as C lays it out` when `size_of` and `type_info(T).alignment` equal `bits_size`/`bits_align`, else both values;
    - then `make 7, take 7005, read 7` from `big_make(7)`, `big_take(b, 5)` and `big_read(*b)`;
    - `small 123` from `small_take` of `c` 1, `d` 2 with `y` 3;
    - `gap 9` from `gap_read` after setting `x` to 9.
    - Its top comment says why `gap_take` isn't called.
  - `expected.build.out` is `while compiling: 3004`. `expected.out` is the six lines.
  - The committed `.rig` files are written by hand from the rules, `gap_take` listed as skipped in `bits_linux.rig` with the new reason.
  - Expected on `main`: on Linux, `rig bindings` refuses `Big`, `Small` and `GapInt` (alignment and offsets), so the case fails at its bindings step. On Windows, `main` already lays all three out as C does: the case passes there before and after. Windows is the regression guard, and Linux is the red-to-green proof.
- [ ] **Step 5: Run the unit tests and run-tests on one host to see the new tests fail.** Expected: Step 2's tests, Step 3's goldens and Step 4's case fail as described.
- [ ] **Step 6: Implement Decision 1** in `bindings_bitfield_run`, with `bindings_c_align`, and update the comments (Files).
- [ ] **Step 7: Run both hosts' full commands.**
  - Expected: all pass.
  - The case prints Fact 4's lines, compiled, `--dynamic` and interpreted.
  - Every golden other than the three in Files is unchanged (`git status` shows no other `expected*` change).
  - raylib's files are unchanged.
- [ ] **Step 8: The spec** (Files). Commit `rig bindings: lay out runs of unnamed bit-fields as C aligns them`. Push, and update `## Fixed`.

### Task 3: The widest bit-field's type bounds a run's elements

**Files:**
- Modify:
  - `src/bindings.cpp`: `bindings_bitfield_run` and its comment, and `Bindings_Bitfield_Run`'s comment: Decision 10.
  - `docs/rig-spec.md:6514`: "no wider than the first bit-field's type" becomes "no wider than the widest of the run's bit-fields' types, nor than the struct's or union's alignment in C". Add one example sentence: `struct { char a : 1; int b : 3; }` is `_bitfields_0: [1]u32;` on Linux and `[2]u32` on Windows, where C puts `b` in an `int` of its own at byte 4. 
- Create:
  - `tests/bindings/bitfield_widest/{header.h,expected.linux.rig,expected.windows.rig}`;
  - `tests/libraries/bindings_wide_bitfields/{bindings,builds,libraries,main.rig,wide_linux.rig,wide_windows.rig,expected.build.out,expected.out,lib/wide.h,lib/wide.c}`.
- Test: `tests/unit/test_bindings.cpp`.

**Interfaces:**
- Consumes: Task 2's `bindings_bitfield_run` (with its cap and gap), `bindings_model_field`'s sizes.
- Produces: no new name. `bindings_bitfield_run`'s element bound changes as Decision 10 says, and every user (naming, writing, the check, the by-value walk) follows.

- [ ] **Step 1: Write the failing unit tests.**
  - **`bitfield_runs`**, new models with Fact 10's layouts and expected text:
    - `CharInt` 4/4: unsigned char `a : 1` at 0, `int b : 3` at bit 1 → `_bitfields_0: [1]u32;`;
    - `CharIntMs` 8/4: `a` at 0, `b` at bit 32 → `[2]u32`;
    - `ShortLongMs` 16/8: `short on : 16` at 0, unnamed 8-byte `: 64` at 64 → `[2]u64`;
    - `IntCharInt` 8/4: `x`, `a : 1` at 32, `b : 3` at 33 → `x: s32;` and `_bitfields_0: [1]u32;`. Its comment says this was `[4]u8` before #283.
  - **`check_accepts`:** add those four. Expected: the check says nothing.
- [ ] **Step 2: Write the failing goldens.**
  - `bitfield_widest/header.h` holds Fact 10's rows but the last, each taken by pointer by one `void use(...)`. Its comment says what each shows; it names `IntCharInt` (`{ int x; char a : 1; int b : 3; }`), `FlagThenLongLater` (`{ long long x; _Bool f : 1; long long big : 40; }`) and `{ int x; short s; char a : 2; int b : 20; }` (`IntShortThenInt`, add it) as bindings this change widened, and says why the layout is the same.
  - The two expected files come from Fact 10's widest-rule column, re-derived by hand from Decisions 1 and 10.
  - On `main` this case fails on both hosts: refusals on each, and Linux's `IntCharInt` differs.
- [ ] **Step 3: Write the C call** `tests/libraries/bindings_wide_bitfields` (Fact 10's probe; model `bindings_per_platform` and Task 2's case):
  - `lib/wide.h` has `WIDE_API` empty unless defined, and declares, each function starting with `WIDE_API`:
    - `struct CharThenInt { unsigned char a : 1; unsigned int b : 3; }`;
    - `struct NibbleWord { unsigned char lo : 4; unsigned int hi : 28; }`;
    - `struct FlagBig { _Bool f : 1; long long big : 40; }`;
    - `struct ShortThenLong { short on : 16; long long : 64; }`;
    - `cti_make(int a, int b)` → `struct CharThenInt`;
    - `int cti_read(struct CharThenInt s)` and `int cti_read_ptr(const struct CharThenInt *s)`, each `a * 10 + b`;
    - `nw_make(int lo, int hi)` and `int nw_read(struct NibbleWord s)`, `lo * 1000 + hi`;
    - `fb_make(int f, long long big)` and `long long fb_read(struct FlagBig s)`, `f * 1000000000000 + big`;
    - `void stl_set(struct ShortThenLong *s, short on)` and `int stl_read(const struct ShortThenLong *s)`, by pointer only: Task 1 skips `ShortThenLong` by value on Linux, whose second eightbyte holds only the unnamed bit-field;
    - `int wide_size(int which)` and `int wide_align(int which)`, `which` 0 to 3 in that order.
  - `lib/wide.c` defines `WIDE_API` as `RIG_TEST_EXPORT` and zeroes each made struct with a byte loop, never `= {0}` or `memset` (Fact 10).
  - `bindings`: `windows: lib/wide.h -o wide_windows.rig --library wide` and `linux: lib/wide.h -o wide_linux.rig --library wide`. `libraries`: `lib/wide both lib/wide.c`. `builds`: `:` and `--dynamic wide : wide`.
  - `main.rig` loads the system's file:
    - a top-level `#run` printing `while compiling: %d` of `cti_read(cti_make(1, 5))`;
    - `main` printing `NAME is as C lays it out` for each struct when `size_of` and `type_info(T).alignment` equal C's, else both pairs;
    - then `cti 15 15` (by value and by pointer of one `cti_make(1, 5)`), `nw 21345` (`nw_read(nw_make(9, 12345))`), `fb 1000123456789` (`fb_read(fb_make(1, 123456789))`) and `stl 77`.
  - `expected.build.out`: `while compiling: 15`. `expected.out`: the four layout lines, then those four.
  - The committed `.rig` files are written by hand from the rules.
  - On `main` the case fails at its bindings step on both hosts: `CharThenInt`, `NibbleWord` and `FlagBig` are refused on both, and `ShortThenLong` on Windows.
- [ ] **Step 4: Run the unit tests and run-tests on one host to see them fail.** Expected: Step 1's two tests, `bitfield_widest` and `bindings_wide_bitfields` fail.
- [ ] **Step 5: Implement Decision 10** in `bindings_bitfield_run`, with its comments.
- [ ] **Step 6: Run both hosts' full commands.**
  - Expected: all pass. The library case prints its lines compiled, `--dynamic` and interpreted.
  - `git status` shows no `expected*` change outside this task's new cases, and raylib's two files are unchanged. That's Fact 10's claim, now on the real build.
  - Write `rig bindings` on Fact 10's `IntCharInt` header with `main`'s `C:\dev\rig\bin\rig.exe` and with the branch's, and put the two lines in the PR's `## Changed` entry as evidence.
- [ ] **Step 7: The spec** (Files). Commit `rig bindings: bound a run's elements by its widest bit-field`. Push, and update `## Fixed` and `## Changed`.

### Task 4: Split a run into one field per C storage unit when one field can't match

**Files:**
- Modify:
  - `src/bindings.cpp`:
    - `bindings_bitfield_run` (cuts, a piece's start, the gap for the first piece only);
    - new `static s64 bindings_unit_start(const Bindings *b, const C_Field *f)`;
    - new `static bool bindings_split_runs(const Bindings *b, const Bind_Decl *d)`, Decision 11's two conditions, which calls the run rule without splitting (an internal `bool split` parameter, or a separate function the public one wraps). For condition 2 it uses a helper that lays a record out as Rig would with one field per run and compares it with C's (Decision 11), and finds an anonymous member's holder from `const Bindings` alone, since `bindings_check.cpp` and the writer have no namer;
    - the comments of `Bindings_Bitfield_Run`, `bindings_name_fields` and `bindings_write_fields`: a run may end at a bit-field.
  - `src/bindings_check.cpp:34-42`, `:292-303`: the comments, now "each run, a split run's pieces each one".
  - `docs/rig-spec.md:6503-6514`: after the run rule, a paragraph on Decision 11.
    - When one field per run can't give the struct C's alignment, and the layout check would therefore refuse it (for an anonymous member, the struct holding it; one that struct still lays out as C does is left as it is), each run is cut where a bit-field's storage unit (the `T`-byte, `T`-aligned unit of its type that holds it) starts past the units before it. Each piece is a run of its own, with its own comment and `_bitfields_N`.
    - Example: `struct { short s; char a : 2; int b : 20; }`, written `s: s16;`, `// bit-field a (2 bits), …`, `_bitfields_0: [2]u8;`, `// bit-field b (20 bits), …`, `_bitfields_1: [1]u32;`.
    - The shared-storage sentence then says such a struct still can't be bound on Linux, as `a`'s unit begins inside `c`.
    - `:6643`: "or a bit-field that shares its storage with the field before it" stays, as the one bit-field layout still refused.
- Create:
  - `tests/bindings/bitfield_split/{header.h,expected.linux.rig,expected.windows.rig}`;
  - `tests/bindings/bitfield_split_shared/{header.h,expected.linux.err,expected.windows.rig}`;
  - `tests/bindings/options_type_bitfields/{header.h,args,options,expected.err}` (cross-target, Linux's): a type line's struct compared with a split run's pieces (`Pieces`) and a gap run (`Gap`), and refused where it covers both pieces (`OneRun`);
  - `tests/libraries/bindings_split_bitfields/{bindings,builds,libraries,main.rig,split_linux.rig,split_windows.rig,expected.build.out,expected.out,lib/split.h,lib/split.c}`.
- Test: `tests/unit/test_bindings.cpp`. Also extend `tests/bindings/unnamed_bitfields_by_value/{header.h,expected.rig}` with `FloatThenLong` and `ShortThenInt` by value.

**Interfaces:**
- Consumes: Tasks 2–3's run rule, `bindings_c_align`, Task 1's `bindings_system_v_differs` (unchanged).
- Produces:
  - `static s64 bindings_unit_start(const Bindings *b, const C_Field *f)`: `offset_bits / (8T) × T`, `T = bindings_bitfield_size`.
  - `static bool bindings_split_runs(const Bindings *b, const Bind_Decl *d)`: Decision 11's **When**, both conditions.
  - `bindings_bitfield_run(b, d, first)` keeps its signature. It now may return a run that ends at a bit-field, and accepts `first` at a piece's start.

- [ ] **Step 1: Write the failing unit tests.**
  - **`bitfield_runs`**, models with Fact 11's layouts (identical on both systems) and expected text:
    - `ShortThenInt` 8/4: `s` at 0, `char a : 2` at 16, `int b : 20` at 32. Expected `s: s16;`, `// bit-field a (2 bits), which Rig doesn't have`, `_bitfields_0: [2]u8;`, `// bit-field b (20 bits), which Rig doesn't have`, `_bitfields_1: [1]u32;`.
    - `ThreeUnits` 8/4: `c`, `char a : 3` at 8, `short b : 12` at 16, `int d : 20` at 32. Expected three pieces, `[1]u8`, `[1]u16`, `[1]u32`, `_bitfields_0` to `_2`.
    - `ZeroInSplit`: `ShortThenInt` with an `int : 0` between `a` and `b` (at 32, zero width). The zero-width stays in `a`'s piece, and the comment lists it there.
    - `NoSplit` (`IntShortThenInt` 12/4) → `[3]u16`, one run.
    - `InsideUnit` (`{ int a : 20; char c : 8; }` Linux, 4/4, `c` at 24) → one run `[1]u32`.
    - `HeldNoSplit` (Fact 11's `O`, 12/4): `x`, then an anonymous member 8/4 at byte 4 holding `s` at 0, `char a : 2` at 16, `int b : 20` at 32 → the member's one run `[3]u16`, not split, as Settled 5 says. Its comment says why.
    - `HeldSplit` (Fact 11's `P`, 12/4): `short t`, then the same member at byte 4 → the member's `_bitfields_0: [2]u8;` and `_bitfields_1: [1]u32;`.
  - **`check_accepts`:** the three split models, `HeldNoSplit` and `HeldSplit` pass the check.
  - **`check_align`:** add `SharedLater` 4/4: `s` at 0, `char a : 2` at 16, `int b : 12` at 18 (Linux). Expected `h.h's 'SharedLater' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as in skip SharedLater`. `Shared` keeps its line.
  - **`skips_unnamed_bitfields_by_value`** (Task 1's), with `system_v`: add `FloatThenLong` 16/8 (`f` at 0, unnamed `char : 2` at 32, `long long b : 60` at 64) and `take_ftl(FloatThenLong)`, expected `take_ftl: it passes 'FloatThenLong', which System V's C passes without its unnamed bit-fields, by value`. Add `ShortThenInt` and `take_sti(ShortThenInt)`, bound.
- [ ] **Step 2: Write the failing goldens.**
  - `bitfield_split/header.h`: Fact 11's first seven rows and its `O`, `P`, `Q` and `: 0` rows, each taken by pointer by one `void use(...)`, with a comment per group: split, not split since another field aligns the struct (`IntShortThenInt`), not split since the unit is inside another (`InsideUnit`, `{ int a : 20; char c : 8; }`), an anonymous member not split since the struct holding it passes the check (`O`), and members split since the struct would be refused, by its size (`P`) or by an offset alone (`Q`). Its expected files come from Fact 11's Task 4 column, by hand. They're identical but for `InsideUnit`'s run, `[1]u32` on Linux and `[2]u32` on Windows, which is why the case is per-host.
  - `bitfield_split_shared/header.h`: `struct SharedLater { short s; char a : 2; int b : 12; };` and `void use(struct SharedLater *p);`, with a comment on why Linux can't bind it and Windows splits it.
    - `expected.linux.err`: `rig: error: header.h's 'SharedLater' is aligned to 4 bytes in C but 2 in Rig; skip it with the options file, as in skip SharedLater`.
    - `expected.windows.rig`: `s`, `_bitfields_0: [2]u8;`, `_bitfields_1: [1]u32;`.
    - `bitfield_shared_unit` stays as it is: its Linux `.err` and Windows `.rig` don't change.
  - `unnamed_bitfields_by_value`: add `FloatThenLong` with `take_ftl` (skipped) and `ShortThenInt` with `take_sti` (bound).
- [ ] **Step 3: Write the C call** `tests/libraries/bindings_split_bitfields` (Fact 11's probe; model Task 3's case).
  - `lib/split.h` has `SPLIT_API` empty unless defined, and declares, each function starting with `SPLIT_API`:
    - `struct ShortThenInt { short s; unsigned char a : 2; unsigned int b : 20; }`;
    - `struct ThreeUnits { char c; unsigned char a : 3; unsigned short b : 12; unsigned int d : 20; }`;
    - `struct FloatThenLong { float f; char : 2; long long b : 60; }`;
    - `sti_make(int s, int a, int b)`, `int sti_read(struct ShortThenInt v)` and `int sti_read_ptr(const struct ShortThenInt *v)`, each `s * 10000000 + a * 1000000 + b`;
    - `tu_make(int c, int a, int b, int d)` and `int tu_read(struct ThreeUnits v)`, `c * 100000000 + a * 10000000 + b * 1000 + d % 1000`;
    - `void ftl_set(struct FloatThenLong *v, float f, long long b)`, `long long ftl_read(const struct FloatThenLong *v)` and `long long ftl_take(struct FloatThenLong v)`, each `(long long) f * 1000000000000 + b`. `ftl_take` is skipped on Linux (the committed `split_linux.rig` lists it) and never called.
    - `int split_size(int which)` and `int split_align(int which)`.
  - `lib/split.c` zeroes made structs with a byte loop (Fact 10).
  - `bindings`, `libraries` and `builds` follow Task 3's case with `split`.
  - `main.rig`:
    - `#run` printing `while compiling: %d` of `sti_read(sti_make(3, 2, 12345))`;
    - `main` printing the three `NAME is as C lays it out` lines;
    - then `sti 32012345 32012345`, `tu 154000777` (`tu_make(1, 5, 4000, 777)`) and `ftl 2000123456789` (`ftl_set(*f, 2.0, 123456789)`, read by pointer).
  - `expected.build.out`: `while compiling: 32012345`. `expected.out`: the six lines.
  - On `main`, and after Task 3, the case fails at its bindings step on both hosts: all three structs are refused.
- [ ] **Step 4: Run the unit tests and run-tests on one host to see them fail.** Expected: Step 1's split tests, `bitfield_split`, `bindings_split_bitfields`, Windows' `bitfield_split_shared` and the by-value golden fail. `SharedLater`'s `check_align` line and Linux's `bitfield_split_shared` pass already.
- [ ] **Step 5: Implement Decision 11,** with the comments (Files).
- [ ] **Step 6: Run both hosts' full commands.**
  - Expected: all pass, with the library case's lines compiled, `--dynamic` and interpreted.
  - `git status` shows no `expected*` change but this task's.
  - `bitfield_widest`, `unnamed_bitfields_align` and raylib are unchanged: the split touched none of them.
- [ ] **Step 7: The spec** (Files). Commit `rig bindings: split a run per storage unit when one field can't`. Push, and update `## Fixed`.

### After the branch's independent review

Two reviews of the whole branch found two code bugs (Decisions 12 and 13) and test gaps, fixed here.

**Files:**
- Modify:
  - `src/bindings.h`: `C_Field.align`. `src/bindings_clang.cpp`: reads it.
  - `src/bindings.cpp`: `bindings_field_size` and `bindings_field_align` (Decision 12, named `bindings_field_c_size` and `bindings_field_c_align` until the second review), used by the gap start and `bindings_split_runs`; `bindings_unsplit_align`, which `bindings_unsplit_layout` uses to place an anonymous member before laying it out once; `bindings_system_v_otherwise` (Decision 13).
  - `src/bindings_check.cpp`: `bindings_system_v_line`, said for a type-lined parameter or result (Decision 13).
  - `docs/rig-spec.md` 10.10: the type line's refusal, with its message; a type-lined field counts at its C alignment in the split.
  - `tests/bindings/options_type_bitfields`: `F` as a parameter (`take_f`) and a result (`make_f`), each refused.
  - `tests/bindings/bitfield_split` and `bitfield_runs`' split models: `OZ` / `HeldTail`, a holder with tail padding whose member keeps its one `[3]u16`.
  - `tests/libraries/bindings_{unnamed,wide,split}_bitfields/main.rig`: each reads the bit-fields C wrote by masking `_bitfields_N` in Rig and writes bits that C reads back. `bindings_unnamed_bitfields` gains `small_pad`, which reads the bytes of `Small`'s unnamed bit-field, so its two committed bindings gain that function.
- Create: `tests/bindings/options_type_layout/{header.h,args,options,expected.rig}` (Linux's target, on both hosts): `S`, `T` and `G`, each with a `_Complex float` given `[2]float32`.
- Test: `tests/unit/test_bindings.cpp`, `split_runs_clang_facts` and `check_type_option_system_v`.

### After the second review

The second review found one regression from the first round's fix (Decision 12: clang's alignment of an aligned typedef split `Y3` and `Y4`, which `main` binds as one run), three test gaps and two wording faults, fixed here.

**Files:**
- Modify:
  - `src/bindings.cpp`: `bindings_field_size` and `bindings_field_align` take clang's size and alignment only for a type-lined field, the Rig type's (`bindings_c_size`, `bindings_c_align`) for the rest; `bindings_split_runs`' condition 1 is `bindings_unsplit_align(d) < d->align`, an anonymous member at Rig's alignment of it (Decision 12); the comments on `bindings_c_align` and `bindings_system_v_otherwise` say what they do. `src/bindings.h`: `C_Field.align`'s comment. `src/bindings_check.cpp`: `bindings_system_v_line`'s comment.
  - `docs/rig-spec.md` 10.10: each field counts in the split at the size and alignment of the type Rig writes for it, a type-lined one at C's, an anonymous member at Rig's; the type line's refusal says why no Rig type the kind check takes passes as System V passes `F` (Decision 13).
  - `tests/bindings/options_type_layout`: `HZ`, whose type-lined `z` puts its anonymous member at byte 8, unsplit.
  - `tests/bindings/options_type_bitfields`: `take_ft` (a typedef of `F`, refused) and `take_big` (a 24-byte `BigF`, bound).
- Create: `tests/bindings/bitfield_split_aligned/{header.h,expected.linux.rig,expected.windows.rig}`: `Y3`, `X`, `AY3`, and `Y4` on Windows.
- Test: `tests/unit/test_bindings.cpp`, `split_runs_rig_alignment` (`Y3`, `Y4`, `X`, `AY3`).

## Settled by the maintainer

1. **The by-value skip and the target-from-clang fix ride in this PR** (Task 1), not a separate issue.
2. **The wider-later-bit-field fix is part of #283** (Task 3), even though it changes bindings written today. The plan says exactly which: no committed file changes; real headers with such runs get wider elements, with the same layout (Fact 10, Global Constraints).
3. **PR #282's Limits sentence:** the maintainer strikes it after #283 merges. No task here touches #282.
4. **Run-splitting is part of #283** (Task 4): a run that no single field can lay out is split into one field per C storage unit. The rule is kept narrow: only a struct that one field per run leaves less aligned than C is split, so nothing that binds today changes by it (Fact 11). What stays refused is Linux's shared storage, a bit-field whose unit begins inside the field before it (`bitfield_shared_unit`, `SharedLater`).

5. **Split only what would be refused.** Task 4 splits a run only when the layout check would otherwise refuse the struct that holds it. An anonymous member whose own record Rig aligns less than C, inside a struct that passes the check, is not split: `struct O { int x; struct { short s; char a : 2; int b : 20; }; };` keeps Task 3's `_bitfields_0: [3]u16;`. So Settled 4's promise holds: nothing that binds today changes by the split. Decision 11 is narrowed to this; Task 4's tests include `O` (not split) beside a struct whose anonymous member must be split for the whole to pass.

## Questions for the maintainer

None.
