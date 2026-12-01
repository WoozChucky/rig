# The printf family beside the Windows SDK's C objects Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Windows, a C object or static library compiled against the Windows SDK's and the Universal C Runtime's headers, which defines each printf-family function it calls, and `__local_stdio_printf_options` / `__local_stdio_scanf_options`, as COMDATs, links into a Rig program that uses the family too (`rig build prog.rig --link obj.obj`). C's printf and Rig's then use one set of options, and that set starts with the defaults spec 10.6 promises (`%.0f` of `2.5` is `2`).

**Architecture:**
- **The options move to the start-up's object.** `runtime/windows.c` gets the two options functions, each a `__declspec(noinline) __inline` COMDAT whose storage starts at 0, as the SDK's are. `mainCRTStartup` ORs the defaults in through them before `main`, as Visual Studio's start-up does. Whichever copy the linker keeps, the object's or the runtime's, starts the program with the defaults.
- **The family reads the options through the functions.** Each of `runtime/windows_stdio.c`'s 219 functions reads `*__local_stdio_printf_options()` (or the scanf one) at each call, and no longer reads a file-level static.
- **The family becomes COMDATs of selection "any".** Each of the 219 definitions is marked `__inline __attribute__((used))`, as `legacy_stdio_definitions.lib`'s are. The linker keeps the first copy of each name and drops the rest.
- **One Windows-only runner case** builds C against the SDK's headers with the pinned clang and links it with `--link`, as an object and inside a static library, beside a Rig program using `#foreign printf`.
- Linux is untouched.

**Tech Stack:** freestanding C17 compiled by the pinned clang (`runtime/*.c`, `build.bat`), C-style C++23 (`tests/runner.cpp`, `tests/unit/test_link.cpp`), lld-link.

**Spec:** GitHub issue #217 (`gh issue view 217 --comments </dev/null`). Its "What would fix it" and "Done when" are binding. Also binding: section 7 of `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`, and section 10, which says raylib's objects are built with the pinned clang against the UCRT and "need only what Rig's runtime gives, with #217". Read `docs/rig-spec.md` 10.5 and 10.6 too.

## Global Constraints

- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Task 1 updates the start-up and options text in 10.6. Task 2 adds the COMDATs and what an SDK-built object can rely on.
  - Every user-visible change goes in the spec and `site/features.md` (line 18, Task 2). README stays as it is: this adds no feature line.
  - No new directive, keyword or message. Appendix A, the VS Code grammar and `tests/errors` are unchanged.
  - The code is study material. Each new or changed function has a comment in the file's style, saying what it does and why. Comments this change makes wrong get fixed:
    - `windows_stdio.c:44-86`, the options block and the "Not yet for a program that also links..." paragraph;
    - `windows_stdio.c:14-17`;
    - `windows.c:1-4` and `:123-147`, the start-up's comment;
    - `build.bat:108-119`, if anything there names where the options live.
- **LLVM stays at 23.1.5.** Every probe below used the pinned clang and lld-link.
- **Tests:**
  - The new end-to-end case is a fixed case of `tests/runner.cpp`, Windows-only and compiled-only (Decision 5).
  - Unit tests go in `tests/unit/test_link.cpp`.
  - Expected output uses LF; the runner normalises `\r\n`.
- **Both hosts, debug and release, for every commit.** Windows before the push, Linux right after. Linux is unaffected, but `tests/runner.cpp` must still build there with no unused-function warning, so the whole new case sits inside `#ifdef _WIN32`. Debugger tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\217`): `$env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat`, then `.\bin\unit-tests.exe` and `.\bin\run-tests.exe`, all in one PowerShell call (the runner finds the pinned clang through `RIG_LLVM_DIR`). The unit tests whose name contains a word (a substring, not a prefix): `.\bin\unit-tests.exe windows_`.
  - **Linux** (WSL, worktree `~/rig-wt/217`, already made on branch `issue/217-printf-beside-sdk-c`; never through `/mnt/c`), from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    cd ~/rig-wt/217 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    EOF
    ```
  - Before the final review, run `build.bat release` and `./build.sh release`, each followed by both test programs. Then run `cd site && npm ci && npm run docs:build`, since `site/features.md` changes.
- **Work flow:**
  - Branch `issue/217-printf-beside-sdk-c`, worktree `C:\dev\rig-wt\217`, from `main` at 6cd8ef19. This plan is the first commit, as `docs/superpowers/plans/2026-11-30-printf-beside-sdk-c.md`. The draft PR is #268.
  - Push and open a draft PR at once:
    - The body: `Fixes #217`, then `## Changed behaviour` (the release notes, below), then `## Limitations` (Facts 7 and 8).
    - Labels `enhancement`, `compiler` and `tooling`, as #216's (the runtime) had. Milestone `6: Libraries`.
  - **Release notes** (`## Changed behaviour`):
    - On Windows, a C object or static library compiled against the Windows SDK's headers, which calls `printf`, `snprintf` or another function of the family, now links beside a Rig program that uses the family too. Before, lld-link stopped with a duplicate symbol.
    - Such C and the program share one set of printf and scanf options, set by Rig's start-up as Visual Studio's start-up sets them. Before, when the linker took the object's `printf` for the program's too, both rounded `%.0f` of `2.5` to `3`, not `2`.
    - A program that uses the family is about 3.5 KB larger (Fact 6).
  - Push after each commit. When `main` moves, run `git merge origin/main`: a merge commit, never a rebase.
  - **Commits:**
    - A summary line of at most 72 characters, in the imperative, then a blank line, an optional body, and nothing else.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.name` and `git config user.email` first: never the work address.
    - No mention of an assistant, of the tool that wrote the code, or of a session, anywhere: code, comments, tests, docs, commits, the PR. No `Co-Authored-By`, no `Claude-Session` or other trailers.
  - Each task gets an independent review before the next starts, and the whole branch gets one before the PR is marked ready. Every code and test finding is fixed, minor ones included. Doc polish never holds the PR: it becomes issues labelled `documentation`.
- **No parallel work.** #252 (module scopes) has landed: it is in `main` at 6cd8ef19, this branch's base, with the #264/#265 polish. No other issue is implemented beside this one. This plan touches only these parts of the shared files:
  - in `runner.cpp`, one new function after `link_not_at_compile_time_test` (`:1221-1265`), two `report` lines after its report (`:5022`), and the header paragraph at `:60-69`;
  - in the spec, 10.6's bullets at `rig-spec.md:5735-5739`, and one new paragraph after them.

## Facts (verified at 310325a5; file:line references re-checked at 6cd8ef19)

Probe files are in the scratchpad's `probe217plan/`.

**Tools used:**
- the pinned `deps\llvm-windows\bin\clang++.exe -x c --target=x86_64-pc-windows-msvc`, with `-S` for assembly. It found the SDK 10.0.26100.0 headers and VS 18's `vcruntime.h` by itself, with no developer prompt.
- `llvm-readobj --symbols`, `--coff-directives` and `--coff-imports`, and `llvm-nm`, from an installed LLVM 23.1.4 at `C:\Program Files\LLVM\bin`. The pinned bin ships neither.
- `dumpbin` exists under VS 18 but wasn't needed.
- A scratch copy of `bin\` with a rebuilt `rig_runtime.lib`, made with `build.bat:121-124`'s exact flags. `C:\dev\rig` was not modified.

1. **What an SDK-built object defines** (`sdk.c`: `printf`, `snprintf`, `fprintf`, `sscanf`, and `*__local_stdio_printf_options() |= ...`; `-std=c17 -O2 -Wall -Werror`):
   - `printf`, `snprintf`, `fprintf`, `sscanf`, `__local_stdio_printf_options` and `__local_stdio_scanf_options` are each in a `.text` section `discard`, a COMDAT of selection **Any (0x2)**, with Associative `.xdata`.
   - Each options function's `_OptionsStorage` is a local `.lcomm`, 8 bytes, **zero**, outside any COMDAT. So every object has its own storage, and the linker's choice of the function decides which storage the whole program uses.
   - The SDK declares them `__declspec(noinline) __inline` (`corecrt_stdio_config.h:89-103`), so callers always call them.
   - Undefined: `__acrt_iob_func`, `__stdio_common_vfprintf`, `__stdio_common_vsprintf`, `__stdio_common_vsscanf` and `_fltused`. There's no `/DEFAULTLIB` directive with clang's defaults.
   - `-Werror` fails on `sscanf`: `'sscanf' is deprecated ... use _CRT_SECURE_NO_WARNINGS`. The test's C defines it first.
2. **The duplicate symbol, today** (`bin\rig.exe build prog2.rig --link sdk.obj`, where the Rig program calls `#foreign printf` and `sprintf`):
   ```
   lld-link: error: duplicate symbol: __local_stdio_printf_options
   >>> defined at ...\sdk.obj
   >>> defined at rig_runtime.lib(windows_stdio.obj)
   ```
   The same follows for `__local_stdio_scanf_options`, `fprintf`, `printf`, `snprintf` and `sscanf`, then `rig: error: linking failed`. `--link sdk.lib` (a static library holding it) fails the same way.
3. **A silent wrong result, today.** When the Rig program calls only `printf`, a name the object defines (`prog.rig`), the link **succeeds**. The program's `printf` resolves to the object's COMDAT, so `windows_stdio.obj` is never loaded. The options are then the object's zeroed storage:
   ```
   options 0
   Rig printf: 3 2.500000e+00      <- spec 10.6 promises 2
   C printf: 3 2.500000e+00
   ```
   Re-run at 6cd8ef19 with Task 1's own `sdk_stdio.c` and `sdk_stdio.rig`: all nine lines print `3`, and Task 2's program (with `sprintf`) fails with Fact 2's duplicate symbols.
   Only the issue's two changes would leave this as it is: the object's copy still wins, and its storage is 0. Hence Decision 2.
4. **The fix, in a scratch runtime:**
   - All 219 definitions marked `__inline __attribute__((used))`. `llvm-readobj` then shows 219 `Selection: Any` in `windows_stdio.obj`, and clang gives no warning under `-Wall -Wextra`.
   - On COFF, `used` also puts `/INCLUDE:NAME` for each such function in the object's directives (`llvm-readobj --coff-directives`). It only forces the copy in once the object is loaded, which `/OPT:NOREF` does anyway, and doesn't load a member by itself.
   - The options functions in `windows.c` as `__declspec(noinline) __inline __attribute__((used))`, with zeroed static storage.
   - `mainCRTStartup` starting with `*__local_stdio_printf_options() |= 4|32; *__local_stdio_scanf_options() |= 2;`.
   - The family reading `(*__local_stdio_printf_options())`.

   With these, `prog` and `prog2`, linked with `sdk.obj` and with `sdk.lib`, all print:
   ```
   options 36
   Rig printf: 2 2.500000e+00
   C printf: 2 2.500000e+00
   C snprintf: 2 2.500000e+00 (14)
   ... C sets _CRT_INTERNAL_PRINTF_LEGACY_THREE_DIGIT_EXPONENTS (16) ...
   options 52
   Rig sprintf: 2 2.500000e+000
   Rig printf: 2 2.500000e+000
   C printf: 2 2.500000e+000
   ```
   `bin\unit-tests.exe windows_`, run beside the scratch runtime, gives 22 passed, 0 failed. That includes `windows_the_printf_family_links` (options 36 and 2, `test_link.cpp:720`) and `windows_the_printf_family_passes_what_its_inline_definitions_pass` (`:1190`).
5. **The options functions must not be inlined.** With `__inline __attribute__((used))` alone in `windows.c`, clang at -O2 inlined them into `mainCRTStartup`. The start-up then set the runtime's own storage, which the linker had discarded in favour of the object's copy, and the program printed `options 0` and `3`. `__declspec(noinline)` fixed it.
6. **Why the alternatives fail, and what the fix costs:**
   - `-ffunction-sections` gives `NoDuplicates (0x1)` COMDATs, 221 of them, which still collide. So it's no substitute for `__inline`.
   - Program size: a C `main` calling `printf`, linked by hand with `rig.exe`'s link line (`link.cpp:94-142`), is 19,968 bytes with today's runtime and 23,552 with the fix. Each function now has its own sections, and `/DEBUG:FULL` implies `/OPT:NOREF`, which keeps them all.
   - A `main` calling only `puts` is 4,096 bytes either way: `windows.obj`'s options functions don't load `windows_stdio.obj`.
7. **What else an SDK-built object needs** (`extras.c` and `tls.c`; `llvm-nm` for undefined names, then `rig build --link` with the fixed runtime):

   | Compiled with | Needs beyond ucrtbase/kernel32 | Links? |
   |---|---|---|
   | clang's defaults (`-O2`, a 16 KB array, `sqrt`, `atexit`) | `__chkstk`, `_fltused`, `atexit` | yes; runs, `atexit` handler runs |
   | `-fms-runtime-lib=dll` | the same, with `__imp_` names (in `ucrtbase.lib`); `/DEFAULTLIB:msvcrt.lib oldnames.lib`, ignored by `/NODEFAULTLIB` | yes |
   | `-g -O0` | the same | yes |
   | `-fstack-protector-strong` (clang-cl's `/GS`) | `__security_cookie`, `__security_check_cookie` | **no**: undefined symbol |
   | `_Thread_local` | `_tls_index` (and the TLS directory, `_tls_used`) | **no**: undefined `_tls_index` |
   | `-D_CRT_STDIO_ISO_WIDE_SPECIFIERS` | `/include:__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib` | **no**: undefined symbol |

   - The `clang++` driver's default for `x86_64-pc-windows-msvc` has no stack protector, so `__security_cookie`, `__security_check_cookie` and `__GSHandlerCheck` never appear unless asked for.
   - `__chkstk`, `_fltused`, `atexit`, `at_quick_exit` and `_onexit` are already in `rig_runtime.lib` (`windows.c:165-233`).
8. **Unchanged collisions.** A freestanding object that defines `printf` as an ordinary function (not a COMDAT) still collides with the runtime's when the program also calls `sprintf`. That's true both before and after the fix, as it is with Visual Studio's `legacy_stdio_definitions.lib`.
9. **Where things are:**
   - `windows_stdio.c:62-63` holds the statics `printf_options` and `scanf_options`; `:80-86` the two options functions; `:65-79` their comment, whose "Not yet ..." paragraph (`:68-79`) predicts this issue. `printf_options` (146) and `scanf_options` (77) occur 223 times: their two definitions, the two options functions' returns, and one use per function of the family, some as `printf_options | BIT`.
   - The 219 definitions each start at column 0 and end in `) {`, two of them on a continuation line: `_vsnprintf_s_l` (`:674-675`) and `_vsnwprintf_s_l` (`:919-920`). (A grep for column-0 lines ending in `) {` also finds 219, but that count is the 217 one-line heads plus the two options functions at `:80` and `:84`.)
   - `windows.c:148` is `mainCRTStartup` and `:170` is `_fltused`.
   - `build.bat:121-124` compiles both files. Its flags need no change.
   - The spec's 10.6 runtime bullets are at `rig-spec.md:5735-5739`; the `mainCRTStartup` bullet is `:5735` and the printf bullet `:5737`.
   - `site/features.md:18` is C interop.
   - `CONTRIBUTING.md:11` covers the Windows build prerequisites and `:86` the test's own C ("with no `#include`").
   - The runner: `c_link_file` `runner.cpp:1098` (its comment names the cases that use it), `c_archive` `:950`, `clang_for` `:867`, `c_build_step` `:803`, `build_program` `:672`, `normalise_newlines` `:389`, `first_difference` `:535`, `link_order_test` `:1125` (the model to follow), `link_not_at_compile_time_test` `:1221-1265`, the c-link reports `:5018-5028` (`c_stack_overflow_test`'s, from #264/#265, now follows `c_libraries_test`'s), and the header paragraph `:60-69`.
   - `c_compile_command` (`:822`), the test C's command line, is freestanding and on Windows now also passes `-fasynchronous-unwind-tables` (#264/#265). `sdk_compile_command` is its own function, not a variant of it: hosted, no `RIG_TEST_EXPORT`; a hosted compile has unwind tables by default.
   - CI runs Windows tests only in `release.yml:236`, on a runner image with Visual Studio, so the SDK headers are there.

## Decisions

1. **COMDATs, as the issue says:**
   - `#define LEGACY_STDIO __inline __attribute__((used))` in `windows_stdio.c`, put before each of the 219 definitions. `used` makes clang emit an inline function nothing in the file calls.
   - No `noinline` here: no family function calls another.
2. **The options live in `windows.c` and the start-up sets them** (beyond the issue's text, needed by Fact 3):
   - Both options functions are `__declspec(noinline) __inline __attribute__((used))`, with zeroed static storage, as the SDK's (Facts 1 and 5).
   - The first two statements of `mainCRTStartup` OR in `LEGACY_WIDE_SPECIFIERS | STANDARD_ROUNDING` (36) and `SCANF_LEGACY_WIDE_SPECIFIERS` (2). This is what Visual Studio's start-up does, and it holds whichever copy the linker keeps.
   - In `windows.c` rather than `windows_stdio.c`: `windows.obj` is always linked, and putting them in `windows_stdio.obj` would load the 219 functions into every program (Fact 6).
   - The default bits' names move with them: `LEGACY_WIDE_SPECIFIERS`, `STANDARD_ROUNDING` and `SCANF_LEGACY_WIDE_SPECIFIERS` are defined in `windows.c`. The bits a function ORs in (`LEGACY_TERMINATION`, `STANDARD_SNPRINTF`, `SCANF_SECURE`) stay in `windows_stdio.c`. Each file says where the other's are.
3. **The family reads the options through the functions:**
   - `windows_stdio.c` declares `unsigned long long *__local_stdio_printf_options(void);` and `..._scanf_options(void);`.
   - It also defines `#define PRINTF_OPTIONS (*__local_stdio_printf_options())` and `#define SCANF_OPTIONS (*__local_stdio_scanf_options())`.
   - Every use of `printf_options` becomes `PRINTF_OPTIONS`, and every use of `scanf_options` becomes `SCANF_OPTIONS`. Each is read at each call, as the SDK's inline functions read `_CRT_INTERNAL_LOCAL_PRINTF_OPTIONS`.
4. **Not provided** (Question 1): `/GS`'s `__security_cookie`, `__security_check_cookie` and `__GSHandlerCheck`; thread-local storage's `_tls_index` and `_tls_used`; and `_CRT_STDIO_ISO_WIDE_SPECIFIERS`'s symbol.
   - The spec says so, and says to compile with clang's defaults: no `-fstack-protector*`, or `/GS-` with clang-cl.
   - #259's raylib build uses the pinned `clang++` with its defaults, and may pass `-fno-stack-protector` to say so.
5. **The test is a fixed runner case,** `sdk_stdio_test`, Windows-only and compiled-only:
   - `tests/run/NAME.c` is compiled freestanding with no header, on both hosts, and also into a DLL for an interpreted twin.
   - In that twin, the DLL's options storage is its own and starts at 0. So C would print `3` where the interpreter's printf prints `2`: there's no shared options across modules, in Visual Studio's C either.
   - So the case follows `link_order_test`'s pattern: sources written by `c_link_file` into `.build/tests/c-link`, built by the pinned clang, and run through `build_program` and `run`.
   - The SDK compile is `clang++ -x c --target=x86_64-pc-windows-msvc -std=c17 -O2 -Wall -Werror -c SRC -o OBJ`: hosted, no `-ffreestanding`, no `RIG_TEST_EXPORT`, as raylib's will be.
   - It runs twice: with the object, and with the object inside a static library made by `c_archive`. That's raylib's form under #257.
6. **The shared option the test observes** is `_CRT_INTERNAL_PRINTF_LEGACY_THREE_DIGIT_EXPONENTS` (16). C turns it on, then Rig turns it off, and `%e` of `2.5` shows it each time on both sides (`e+000` / `e+00`). `%.0f` of `2.5` shows the start-up's `STANDARD_ROUNDING` (`2`, not `3`).

## Review Focus

1. **The linker keeps the object's `printf`, and the program still starts with the defaults.** A Rig program calling only names the object defines must print `%.0f` of `2.5` as `2` on both sides; today it prints `3` (Fact 3). Test: Task 1, `sdk_stdio_test`'s first lines.
2. **The options function inlined into the start-up.** Without `noinline`, the start-up sets a copy the linker threw away (Fact 5). Test: the same first lines in Task 1, which fail exactly so. The Task 1 review also checks the attribute.
3. **The object inside a static library** (`--link sdk_stdio.lib`). Members load in another order, but one copy must still win. Test: `sdk_stdio_test(..., archived=true)` in Tasks 1 and 2.
4. **A program with no C and no printf-family call** must not load the 219 functions, and one that calls them must still start with options 36 and 2. Tests:
   - Task 1's `windows_a_program_without_printf_links_none_of_its_family`;
   - the existing `windows_the_printf_family_links` and `..._passes_what_its_inline_definitions_pass`, which must still pass.
5. **The program calls a family function the object doesn't define** (`sprintf`, which loads `windows_stdio.obj` and its 219 copies), and **both sides use scanf**. Test: Task 2's extension of `sdk_stdio_test` (`Rig sprintf:` and the `sscanf` lines).

---

### Task 1: The options, shared and set by the start-up

**Spec sections:** 10.6's `mainCRTStartup` bullet (`rig-spec.md:5735`) and the printf bullet (`:5737`), for the options only.

**Files:**
- Modify:
  - `runtime/windows.c`: the options functions and their bits before `mainCRTStartup`; its first two statements; the file comment `:1-4` and the start-up comment `:123-147`.
  - `runtime/windows_stdio.c`: remove `:62-63` and `:80-86`; add the declarations and the `PRINTF_OPTIONS` / `SCANF_OPTIONS` macros; replace every use; rewrite the comments `:14-17` and `:44-79`. Task 2 rewrites the "Not yet ..." paragraph again.
  - `tests/runner.cpp`: `sdk_stdio_test` and `sdk_compile_command` after `link_not_at_compile_time_test` (`:1265`); two reports after its report (`:5022`); the header paragraph `:60-69`; `c_link_file`'s comment (`:1096-1097`), which names its users.
  - `tests/unit/test_link.cpp`: one new test after `windows_the_printf_family_links` (`:720`).
  - `docs/rig-spec.md`: 10.6 as above.

**Interfaces:**
- Produces (C, `runtime/windows.c`):
```c
#define LEGACY_WIDE_SPECIFIERS 4ull          // printf's: a wide format's %s is a wide string
#define STANDARD_ROUNDING 32ull              // printf's: %f and %e round to even
#define SCANF_LEGACY_WIDE_SPECIFIERS 2ull    // scanf's: a wide format's %s is a wide string
__declspec(noinline) __inline __attribute__((used)) unsigned long long *__local_stdio_printf_options(void);
__declspec(noinline) __inline __attribute__((used)) unsigned long long *__local_stdio_scanf_options(void);
// each: { static unsigned long long storage; return &storage; }
```
- Produces (`runtime/windows_stdio.c`): `PRINTF_OPTIONS` and `SCANF_OPTIONS` (Decision 3).
- Produces (`tests/runner.cpp`, inside `#ifdef _WIN32`):
```cpp
// clang's command line for C built against the Windows SDK's headers, as raylib's is: hosted.
static Array<String> sdk_compile_command(Arena *a, String clang, String source, String object);
static String sdk_stdio_test(Arena *a, String rig, bool archived);
```

- [ ] **Step 1: Write the failing runner case.** `sdk_stdio_test` writes two files with `c_link_file`, compiles the C with `sdk_compile_command` into `.build/tests/c-link/sdk_stdio.obj`, and, when `archived`, puts it into `sdk_stdio.lib` with `c_archive`. It then runs `rig build sdk_stdio.rig -o sdk_stdio.exe` (or `sdk_stdio_lib.exe`) `--quiet --link sdk_stdio.obj` (or `.lib`) in `.build/tests/c-link`, runs the program, and checks that `normalise_newlines(stdout)` equals the expected text, with exit 0 and an empty stderr. That's `link_order_test`'s tail.

  `sdk_stdio.c`:
  ```c
  #define _CRT_SECURE_NO_WARNINGS
  #include <stdio.h>
  void rig_test_sdk_print(double x) {
      char text[32];
      int n = snprintf(text, sizeof text, "%.0f %e", x, x);
      printf("C printf: %.0f %e\n", x, x);
      printf("C snprintf: %s %d\n", text, n);
  }
  void rig_test_sdk_three_digit_exponents(void) {
      *__local_stdio_printf_options() |= _CRT_INTERNAL_PRINTF_LEGACY_THREE_DIGIT_EXPONENTS;
  }
  ```
  `sdk_stdio.rig`:
  ```rig
  printf :: (format: *u8, ..) -> s32 #foreign libc;
  __local_stdio_printf_options :: () -> *u64 #foreign libc;
  rig_test_sdk_print :: (x: float64) #foreign libc;
  rig_test_sdk_three_digit_exponents :: () #foreign libc;
  show :: () {
      printf("Rig printf: %.0f %e\n", 2.5, 2.5);
      rig_test_sdk_print(2.5);
  }
  main :: () {
      show();
      rig_test_sdk_three_digit_exponents();
      show();
      options := __local_stdio_printf_options();
      options.* &= ~cast(u64) 16;
      show();
  }
  ```
  Expected stdout:
  ```
  Rig printf: 2 2.500000e+00
  C printf: 2 2.500000e+00
  C snprintf: 2 2.500000e+00 14
  Rig printf: 2 2.500000e+000
  C printf: 2 2.500000e+000
  C snprintf: 2 2.500000e+000 15
  Rig printf: 2 2.500000e+00
  C printf: 2 2.500000e+00
  C snprintf: 2 2.500000e+00 14
  ```
  Reports, after `link_not_at_compile_time_test`'s (`:5022`), the last of the `rig build --link` cases, so that they and the function sit together, before the interpret-mode cases (`c_libraries_test`, `c_stack_overflow_test`); under `#ifdef _WIN32`:
  - `"a C object built with the Windows SDK's headers shares printf and its options with the program"` for `sdk_stdio_test(&a, rig, false)`;
  - `"... and so does one in a static library"`, worded in the file's style, for `true`.

  In the C, each function gets a comment saying what it shows. Spell the Rig program as `link_order_test` does: one string, `\n`-joined.

- [ ] **Step 2: Write the guard unit test** `windows_a_program_without_printf_links_none_of_its_family` in `test_link.cpp`.
  - It links a program calling only `puts` with `link_module`, reads the executable's bytes, and `CHECK`s that `__stdio_common_vfprintf` doesn't occur in them: the import name table would hold it.
  - It passes before and after. It pins Decision 2 against moving the options back into `windows_stdio.c`.
  - Comment it as such.

- [ ] **Step 3: Run them and see the case fail.** `cmd /c build.bat`, then `.\bin\run-tests.exe`. Expected: both new reports FAIL on the first line, `Rig printf: 3 2.500000e+00` where `Rig printf: 2 2.500000e+00` was expected (Fact 3). `.\bin\unit-tests.exe windows_a_program_without` passes.

- [ ] **Step 4: Implement Decisions 2 and 3** in `windows.c` and `windows_stdio.c`. The start-up's first statements are:
  - `*__local_stdio_printf_options() |= LEGACY_WIDE_SPECIFIERS | STANDARD_ROUNDING;`
  - `*__local_stdio_scanf_options() |= SCANF_LEGACY_WIDE_SPECIFIERS;`

  Each comes with a comment: Visual Studio's start-up does the same, and whichever copy the linker kept, the object's or this one, starts at 0.

- [ ] **Step 5: Update spec 10.6.**
  - **The `mainCRTStartup` bullet:** it first sets the printf and scanf families' options to a C program's defaults through `__local_stdio_printf_options` and `__local_stdio_scanf_options`, as Visual Studio's start-up does.
  - **The printf bullet:** each function reads the options through those two functions at each call, so C code that changes them changes them for all. The two functions are the runtime's, in the start-up's object, each with storage of its own that starts at 0.
  - Task 2 adds the COMDAT sentence.

- [ ] **Step 6: Run everything.** Windows: `cmd /c build.bat`, `.\bin\unit-tests.exe` (all pass, `windows_the_printf_family_*` included), `.\bin\run-tests.exe` (all pass, both new reports PASS). Linux: the WSL command in Global Constraints; all pass.

- [ ] **Step 7: Commit**, e.g. `Share printf's options with C objects and set them at start-up`.

---

### Task 2: The printf family as COMDATs, and what an SDK-built object gets

**Spec sections:** 10.6's printf bullet (the COMDATs), a new paragraph after the runtime's bullets (`rig-spec.md:5739`): what a C object compiled against the Windows SDK's headers can rely on. Also `site/features.md:18` and `CONTRIBUTING.md:11`.

**Files:**
- Modify:
  - `runtime/windows_stdio.c`: `LEGACY_STDIO` before each of the 219 definitions. Rewrite the "Not yet ..." paragraph (`:68-79` before Task 1) to say what is now true.
  - `tests/runner.cpp`: extend `sdk_stdio_test` and its comment; the header paragraph.
  - `docs/rig-spec.md`, `site/features.md:18`, `CONTRIBUTING.md:11`.

**Interfaces:**
- Consumes: Task 1's `sdk_stdio_test`, `sdk_compile_command` and the options functions.
- Produces: `LEGACY_STDIO` (Decision 1).

- [ ] **Step 1: Extend the case so that it fails.**
  - In the C, add:
    ```c
    int rig_test_sdk_scan(const char *text) { int a = 0, b = 0; sscanf(text, "%d %d", &a, &b); return a * 100 + b; }
    ```
  - In the Rig program:
    - declare `sprintf :: (buffer: *u8, format: *u8, ..) -> s32 #foreign libc;`, `sscanf :: (text: *u8, format: *u8, ..) -> s32 #foreign libc;` and `rig_test_sdk_scan :: (text: *u8) -> s32 #foreign libc;`;
    - make `show` print, after `Rig printf:`, `Rig sprintf: %s %d` of a 32-byte buffer filled by `sprintf(buffer, "%.0f %e", 2.5, 2.5)` and its result;
    - end `main` with `printf("Rig sscanf: %d %d\n", a, b)` after `sscanf("12 34", "%d %d", *a, *b)`, then `printf("C sscanf: %d\n", rig_test_sdk_scan("12 34"))`.
  - Expected stdout: each `show` block gains a line after its `Rig printf:` line:
    - `Rig sprintf: 2 2.500000e+00 14`;
    - `Rig sprintf: 2 2.500000e+000 15`;
    - `Rig sprintf: 2 2.500000e+00 14`;

    and the output ends with:
    ```
    Rig sscanf: 12 34
    C sscanf: 1234
    ```

- [ ] **Step 2: Run it and see it fail.** `.\bin\run-tests.exe`. Expected: both reports FAIL, with lld-link's `duplicate symbol: printf` (and `snprintf`, `sscanf`) `defined at ...sdk_stdio.obj` / `rig_runtime.lib(windows_stdio.obj)`, then `rig: error: linking failed`. The options functions no longer collide, after Task 1.

- [ ] **Step 3: Implement Decision 1.**
  - Mark all 219 definitions, the two continuation-line ones included (Facts 9).
  - Check: `build.bat`, then run `C:\Program Files\LLVM\bin\llvm-readobj.exe --symbols .build\runtime\windows_stdio.obj` (if installed) and count `Selection: Any`: 219.

- [ ] **Step 4: Run it and see it pass.** `.\bin\run-tests.exe`: both reports PASS. `.\bin\unit-tests.exe windows_`: all pass.

- [ ] **Step 5: Write the docs.**
  - **The 10.6 printf bullet:** each of the 219, and the two options functions, is a COMDAT of selection "any", as `legacy_stdio_definitions.lib`'s are. An object compiled against the Windows SDK's headers defines the functions it calls the same way, so it links beside them: the linker keeps one copy of each name, and every copy reads the one set of options. A function of their names that an object defines as an ordinary function, not a COMDAT, still collides (Fact 8).
  - **The new paragraph after the bullets** says what C given with `--link` and compiled against the Windows SDK's and the Universal C Runtime's headers gets from the runtime:
    - the printf family, sharing the program's options;
    - `__chkstk`, `_fltused`, `atexit`, `at_quick_exit` and `_onexit`;
    - `msvcrt.lib`'s alternate names;
    - the rest from `ucrtbase.dll` and `kernel32.dll`.

    And what it doesn't get, each failing to link with the linker's undefined-symbol error:
    - the stack protector's `__security_cookie` and `__security_check_cookie` (clang's `-fstack-protector`, clang-cl's and Visual Studio's `/GS`), so compile with clang's defaults, or `/GS-`;
    - thread-local storage's `_tls_index`;
    - `_CRT_STDIO_ISO_WIDE_SPECIFIERS`'s `__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib`.

    It also says that the libraries such an object names as its defaults (`/DEFAULTLIB`) aren't read (`/NODEFAULTLIB`, above). Keep it to one paragraph; follow Question 1's answer.
  - **`site/features.md:18`:** after "given to `rig build --link`", add a clause: on Windows that includes C compiled against the Windows SDK's headers, whose printf shares the program's options.
  - **`CONTRIBUTING.md:11`:** one sentence. The end-to-end tests compile one C file against the Windows SDK's headers, which the Visual Studio workload installs.
  - **`runner.cpp`'s header paragraph** names `sdk_stdio_test` and what it shows.

- [ ] **Step 6: Run everything, debug and release, on both hosts** (Global Constraints), and `cd site && npm ci && npm run docs:build`. All pass. Linux is unaffected, but the runner must build without warnings.

- [ ] **Step 7: Commit**, e.g. `Make the printf family COMDATs so SDK-built C links beside it`. Update the PR body's `## Changed behaviour` and `## Limitations` (Facts 6-8).

---

## Questions for the maintainer

1. **What a C object built against the Windows SDK's headers may need that the runtime doesn't give.** The issue settles the printf family. The probes found three more things a Windows C compile can ask for, each a link error today (Fact 7):
   - `/GS` / `-fstack-protector`'s `__security_cookie` and `__security_check_cookie` (and `__GSHandlerCheck`);
   - `_Thread_local`'s `_tls_index`;
   - `_CRT_STDIO_ISO_WIDE_SPECIFIERS`'s marker symbol.

   With the pinned `clang++`'s defaults none of them appears; only clang-cl and Visual Studio turn `/GS` on by default.
   - **(a) Document them as unsupported** in spec 10.6 and build raylib with clang's defaults (#259 may pass `-fno-stack-protector` to make that explicit).
     - Nothing new to maintain, and it matches the design's section 10: "built with our clang against the Universal C Runtime, it needs only what Rig's runtime gives".
     - A user's own C built with clang-cl's or MSVC's defaults fails to link, with an error that names the symbol.
   - **(b) Also give the `/GS` functions now:**
     - a cookie seeded at start-up;
     - `__security_check_cookie` ending the program with `__fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE)`;
     - `__GSHandlerCheck`.

     This is about 50 lines of runtime, a spec bullet and tests. It helps clang-cl-built C, but MSVC-built static libraries still need MSVC's own libraries, which Rig never links. So it opens little of that door.
   - **(c) (b) plus thread-local storage** (`_tls_index`, `_tls_used` and the `.tls` directory, as `vcruntime`'s `tlssup.obj` gives). That's more surface, for C that milestone 6 doesn't need.
   - **Recommendation: (a).** #259 can confirm with `llvm-nm` on raylib's objects that none of these names appears. If one does, the link fails loudly and it becomes an issue of its own then.

## Settled by the maintainer

1. **`/GS` and thread-locals:** (a) document only. Spec 10.6 says what an SDK-built object can and can't rely on: with clang's defaults it needs only `__chkstk`, `_fltused` and `atexit`, which the runtime has. `/GS` (`__security_cookie`, `__security_check_cookie`), `_Thread_local` (`_tls_index`) and `_CRT_STDIO_ISO_WIDE_SPECIFIERS` give an undefined symbol. Supporting them later is #266. raylib is built with clang's defaults (#259).
