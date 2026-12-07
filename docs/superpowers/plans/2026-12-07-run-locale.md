# One C locale for a #run, apart from the compiler's own, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `#run` sees one C locale, as the built program does. On Windows, after `setlocale(LC_NUMERIC, "de-DE")`, `localeconv`, `strtod`, `snprintf`, `mblen` and `ucrtbase.dll`'s `mbrtowc` all use `,` and UTF-8, at compile time as in the built program. On both systems, the locale a `#run` sets never reaches the compiler's own work: float literals, messages, instance names and the files it writes stay the same. A new compilation (a build program's workspace) and an interpreted `main` start in `"C"`, as a program does.

**Architecture:**
- **What goes wrong.** On Windows a `#run`'s `setlocale` and `localeconv` are `ucrtbase.dll`'s, but `strtod`, the printf family, `<ctype.h>` and `mblen` are the compiler's own static copies, which keep a locale of their own (Facts 1-3). On Linux there is one glibc, so a `#run` is consistent, but its `setlocale` changes the compiler's own locale for the rest of the process (Facts 4, 6).
- **The fix has three parts:**
  1. **One locale for the #run (Windows).** The table gets `<locale.h>`: `localeconv` is the compiler's copy. `setlocale` becomes a small wrapper, `interp_setlocale`, which sets the compiler's locale and then `ucrtbase.dll`'s, so the compiler's copies, `ucrtbase.dll`'s own functions and a library's C all follow it.
  2. **The compiler's own work runs in `"C"`.** `interp_run` switches the compiler's thread to the program's (global) locale for the run and back to a `"C"` locale of the thread's own after it: `_configthreadlocale` on Windows, `uselocale` on Linux (`os_c_locale_for_run`, `os_c_locale_for_compiler`). The program's locale lives on in the global locale from one run to the next.
  3. **Each interpreter starts in `"C"`.** `interp_free` puts the global locale back to `"C"`, both runtimes' on Windows (`os_c_locale_reset`).

**Tech Stack:** C++ (unity build), unit tests (`tests/unit/test_interp.cpp`), run-test cases (`tests/run`, `tests/build`, `tests/errors`; no runner changes), Markdown spec.

**Spec:** GitHub issue #273 (`gh issue view 273 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These change:
- 7.8's **One world** paragraph (`:3901`);
- 10.8's **Windows** bullet (`:6274`);
- a new **The C locale** paragraph in 10.8, after "What C writes at compile time" (`:6282`).

## Global Constraints

- **Base:** `main` at `e22bb2ec`. Every line number below was checked there.
  - Branch `issue/273-run-locale`, worktree `C:\dev\rig-wt\273` (WSL: `~/rig-wt/273`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-07-run-locale.md`.
- **Unchanged:**
  - The compiler's link (`build.bat:111-113`, `-fms-runtime-lib=static`).
  - Messages, and every existing `.err`/`.out`/`expected.*` under `tests/`.
  - Built programs: Rig's runtime and link line don't change.
  - README, `site/` and `modules/*/README.md`: none mentions the C locale. `modules/Basic/README.md:95` says the char classes are ASCII's "as C's `<ctype.h>` has them in the "C" locale". That is Basic's own code, and stays true.
- **Locales the tests may use:**
  - **Windows:** all are built in: `"de-DE"` (decimal point `,`) and `".UTF-8"`.
  - **Linux:** only `C`, `C.utf8` and `POSIX` are installed in WSL (`locale -a`), and GitHub's Ubuntu runners are the same. glibc has had `C.UTF-8` built in since 2.35. So:
    - the Linux checks use `LC_CTYPE` = `"C.UTF-8"`, whose `MB_CUR_MAX` is 6, not 1, as the locale that shows a leak;
    - a check that needs a comma locale tries `"de_DE.UTF-8"`. Where that fails it prints the same lines with the point `.`. The test passes either way, and only Windows pins the comma.
  - Install no locale anywhere.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - Comments follow the files' style: what the code does and why, edge cases included.
  - Every name in `src/interp_c_functions.cpp` starts with `Interp_`, `interp_` or `INTERP_` (`:5-7`).
- **Release notes:** a list in the PR body under `## Fixed`:
  - On Windows, a `#run`'s `setlocale` now sets the locale the rest of the C library uses at compile time, as in the built program. That covers `strtod`, `atof`, the printf and scanf families, `<ctype.h>`, `mblen`, `mbrtowc` and a library's C. Before, it changed only `ucrtbase.dll`'s locale: after `setlocale(LC_NUMERIC, "de-DE")`, `localeconv` gave `,` while `strtod("1,5")` read 1 and `snprintf("%g", 1.5)` wrote `1.5` (#273).
  - On both systems, the C locale a `#run` sets no longer changes the compiler's own work, and lasts only for that compilation's runs. Before, on Linux, a build program's `setlocale` reached its workspaces: `MB_CUR_MAX` was 6 in a workspace's `#run`, and under a locale whose decimal point is `,`, the workspaces' float literals were read by that locale.
  - A workspace's `#run`s and an interpreted program's `main` (`bin/unit-tests --interpret`) start in the `"C"` locale, as a program does. Before, they started in whatever locale the build program's, or the `#run`s', code had set.
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-273` on Windows, `~/rig-scratch/cache-273` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\273`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\273\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-273"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/273`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/273 issue/273-run-locale`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/273 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-273
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run the worktree's `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\273\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #273` and the `## Fixed` list.
  - Labels `compiler` (the issue's) and `bug`; both go under "Compiler" in `.github/release.yml`. Milestone `6: Libraries` (the issue's).
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no session links, in commits or the PR.
  - A reviewer checks the task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `e22bb2ec`, 2026-12-07)

The probes used `C:\dev\rig\bin\rig.exe` and `unit-tests.exe` (main's build) and `~/rig/bin/rig` and `unit-tests` on Linux (also `e22bb2ec`). They also used two release builds of a scratch clone of `e22bb2ec`:
- **"option (a) alone"** adds only `INTERP_C(setlocale), INTERP_C(localeconv)` to the Windows table;
- **"the prototype"** is this plan's design, roughly written.

Small C++ probes were built with the pinned `clang++ -O2 -fms-runtime-lib=static` (as `build.bat` builds rig) and, on Linux, the pinned `clang`. None of the probe files is in the repository: Task 1 writes out in full what it needs.

1. **What a `#run` reaches on Windows** (`src/interp.cpp:500-522` `interp_c_function`; `src/interp_c_functions.cpp:9-55`, table `:102-168`; `src/os_windows.cpp:1252-1260` `os_find_c_function`):
   - **The compiler's own copies:** C17's `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`, `<ctype.h>` and `<time.h>`, plus `__acrt_iob_func`, `_errno` and `___mb_cur_max_func`. All of them share the static runtime's one locale. The locale-dependent ones among them:
     - `strtod`, `strtof`, `strtold` and `atof` (`LC_NUMERIC`);
     - `strtol` and the rest (`isspace`, `LC_CTYPE`);
     - the printf and scanf families, `snprintf` and `sscanf` included (`LC_NUMERIC`, and `LC_CTYPE` for `%ls`/`%lc`);
     - every `is*`, `tolower` and `toupper` (`LC_CTYPE`);
     - `mblen`, `mbtowc`, `wctomb`, `mbstowcs`, `wcstombs` and `___mb_cur_max_func` (`LC_CTYPE`);
     - `strcoll` and `strxfrm` (`LC_COLLATE`);
     - `strftime` (`LC_TIME`);
     - `strerror` and `perror` (fixed English text in UCRT).
   - **Anything else** is `kernel32.dll`'s, then `ucrtbase.dll`'s. That includes:
     - `<locale.h>`'s `setlocale` and `localeconv`;
     - `_wsetlocale`, `_configthreadlocale`, `_create_locale`, `_free_locale`, `_get_current_locale` and every `*_l` function;
     - all of `<wchar.h>`, `<wctype.h>` and `<uchar.h>` (`mbrtowc`, `wcstod`, `iswalpha`, `towlower`, `c16rtomb`, ...);
     - `__pctype_func`, `___lc_codepage_func` and `___lc_locale_name_func`.

     So `setlocale` changes the locale that `ucrtbase.dll`'s functions and a library's C use, and not the one the compiler's copies use.
   - A library's procedure is found only in its DLL (`interp_library_function`, `src/interp.cpp:455-479`), and a DLL built for Rig imports `ucrtbase.dll`.
2. **The built program on Windows has one C runtime** (spec 10.6, `:6146-6223`). The printf family comes from `rig_runtime.lib`'s inline wrappers over `ucrtbase.dll`'s `__stdio_common_*`. `strtod`, `setlocale`, `localeconv`, `<ctype.h>` and the rest come from `ucrtbase.dll` itself. So one `setlocale` covers them all, and a library's C too.
3. **Probe: the issue's repro, extended** (`probe273plan\repro\repro.rig`: `setlocale(LC_NUMERIC, "de-DE")`, then `setlocale(LC_CTYPE, ".UTF-8")`, then the checks below, in a top-level `#run` and in `main`):
   - **Built program:** `decimal_point ','`; `strtod("1,5")` 1,50; `strtod("1.5")` 1,00; `snprintf %g` gives `1,5`; `mblen(é)` 2.
   - **`#run`, in both `rig build` and `unit-tests --interpret`:** `decimal_point ','`, but `strtod("1,5")` 1.00, `strtod("1.5")` 1.50, `atof("1,5")` 1.00, `snprintf %g` gives `1.5` and `mblen(é)` 1.
   - **A later `#run`'s** `setlocale(LC_ALL, NULL)` is `LC_COLLATE=C;LC_CTYPE=English_United States.utf8;LC_MONETARY=C;LC_NUMERIC=de-DE;LC_TIME=C`. Only `ucrtbase.dll`'s locale lives on, and it does live on.
   - **An interpreted `main`** starts in that locale (`main: before: LC_COLLATE=...`). The built `main` starts in `C`.
   - **`mbrtowc`** (`probe273plan\ucrt\ucrt.rig`): `mbrtowc(é)` is 2 in the `#run`, since it is `ucrtbase.dll`'s like `setlocale`. `mblen(é)` is 1 there. The built program gives 2 for both.
4. **Probe: Linux** (`~/rig-scratch/p273`, the same program, with `"de_DE.UTF-8"`, which isn't installed, and `"C.UTF-8"`):
   - The `#run` is consistent: `setlocale(LC_NUMERIC)` gives null, `mblen(é)` is 2, and the later `#run` sees `LC_CTYPE=C.UTF-8;...`. That is glibc's global locale: the compiler's own.
   - **An interpreted `main`** starts in `LC_CTYPE=C.UTF-8` (the built one in `C`).
   - **A build program** (`ws/`) that sets `LC_ALL` to `"C.UTF-8"` and makes a workspace: the workspace's `#run` starts in `C.UTF-8`, and its program in `C`. Windows' main gives the same leak, through `ucrtbase.dll`: the workspace's `#run` starts in `de-DE`.
5. **What the compiler itself does with the C locale:**
   - **`src/lexer.cpp:294-321`** reads every float literal with `strtod` and `strtof`. Its comment (`:297-298`) says: "strtod takes '.' as the decimal point because Rig never changes the C locale (in a Portuguese one it would be ',')".
   - **`src/check_generic.cpp:1581-1599`** (`float_text`, for instance names, spec 7.11, debug names included, `constant_text` `:1611-1635`) uses `snprintf("%.*g")`, `strtod` and `"%.0f"`.
   - **`src/check_expr.cpp:933`:** `"%g doesn't fit in '...'"`, through `string_printf`, which is `vsnprintf`.
   - **`src/ir.cpp:335`, `:565`** (the IR's text, `%g`) and **`src/ast.cpp:456`** (`(float %g)`): dumps for tests and debugging.
   - **`src/bindings.cpp:2472-2490`** (`rig bindings`, which runs no `#run`).
   - **`src/os_linux.cpp:853`:** `strerror`, which `LC_MESSAGES` translates.
   - **LLVM**, linked into the compiler with the same static runtime: its `raw_ostream << double` formats with `snprintf`. Object files carry no float text.
   - The compiler never calls `setlocale` (`grep`). It compiles on one thread of its own (`src/main.cpp:124`); the other threads only read and write pipes (`src/os_windows.cpp:873-875`).
   - Build programs' workspaces are loaded, lexed and checked in the same process after the build program's `#run`s (`build_workspaces`, `src/driver.cpp:1197-1225`, after `compilation_end_runs` `:350-356`, which frees the world's interpreter).
6. **Probe: the risk of option (a) alone** (`probe273plan\risk\`, built with "option (a) alone"). A `#run` *expression* (`L :: #run german();`, which runs during checking) sets `LC_ALL` to `"de-DE"`. Then:
   - **`after_expr.rig`:** the message is `3,5e+38 doesn't fit in 'float32'`; main's build gives `3.5e+38`.
   - **`after_expr_ok.rig`:** the program prints its struct instance's name, `Scaled(2,5)`; main's build gives `Scaled(2.5)`.
   - **`bp/` (a build program whose `#run` sets `LC_ALL` to `"de-DE"` and makes a workspace):** the workspace's `HALF :: 1.5;` and `cast(float32) 0.25` print `HALF 1 QUARTER 0`, so the compiler wrote wrong code. Main's build prints `HALF 1.5 QUARTER 0.25`.
   - A top-level `#run` runs after checking (`compile_time_run_top_level`, `src/driver.cpp:341-344`), so only a `#run` expression, a `#modify` block, or a build program's runs come before more of the compiler's work.
   - **On Linux this risk is there today:** glibc's `setlocale` is the compiler's own (Fact 4). It can't be shown in WSL without a comma locale. The code paths are the same ones.
7. **Probe: UCRT's per-thread locale** (`probe273plan\bench\thread_probe.cpp`, static runtime):
   - `_configthreadlocale(_ENABLE_PER_THREAD_LOCALE)` followed by `setlocale(LC_ALL, "C")` gives the thread a `"C"` locale of its own.
   - `_configthreadlocale(_DISABLE_PER_THREAD_LOCALE)` makes the thread use the global locale again, which `setlocale` then changes, and which keeps a `#run`'s `de-DE` from one switch to the next.
   - Measured: run 1 sets `de-DE` and `.UTF-8` (`,`, `1,5`, `MB_CUR_MAX` 4); the compiler after it gets `.`, `1.5`, 1; run 2 starts in `de-DE` again.
   - Other threads see the global locale.
   - **Cost:**
     - disable, then enable plus `setlocale(LC_ALL, "C")`: 533 ns per run with the program in `de-DE`, 506 ns with it in `"C"`;
     - `setlocale(LC_ALL, NULL)`: about 400 ns, in either runtime.
   - **The alternative, saving `setlocale(LC_ALL, NULL)`'s string and restoring it** (`locale_probe.cpp`): `setlocale(LC_ALL, "C")` plus the restore of `de-DE`/`.UTF-8` cost 140 µs per pair.
   - **Both runtimes take the same names:**
     - the static one and `ucrtbase.dll`'s each accept the other's composite string;
     - `""` gives `English_United States.1252` in both;
     - `ucrtbase.dll` exports `setlocale` and `localeconv` (`GetProcAddress`).
8. **Probe: glibc's `uselocale`** (`~/rig-scratch/p273/uselocale.c`):
   - With `uselocale(newlocale(LC_ALL_MASK, "C", 0))` on the thread, a `setlocale(LC_ALL, "C.UTF-8")` made under `uselocale(LC_GLOBAL_LOCALE)` lasts in the global locale: `MB_CUR_MAX` is 6 in the run, 1 for the compiler, and 6 again in the next run.
   - `setlocale(LC_ALL, NULL)` always gives the global locale's name, whatever the thread uses.
   - The switch pair costs 2.4 ns.
9. **Probe: the prototype** (the scratch clone, release, Windows only):
   - **Fact 3's repro:** the `#run` and the interpreted `main` print exactly what the built program prints (`1,50`, `1,5`, `mblen` 2), and the interpreted `main` starts in `C`.
   - **Fact 6's three probes:** `3.5e+38`, `Scaled(2.5)` and `HALF 1.5 QUARTER 0.25`.
   - **Fact 4's workspace:** its `#run` starts in `C`.
   - **`mbrtowc`** stays 2, so the wrapper reaches `ucrtbase.dll`.
   - **`unit-tests`:** 1635 passed, 0 failed.
   - **Task 1's three cases, as written below,** pass. (The probe ran their builds and interpreted runs. `rig check`'s rule, Fact 10, was not probed: the `tests/run` program below was corrected for it after the probe, and with main's builds it still prints the same failing lines.) With main's builds:
     - `tests/run/locale_while_compiling` fails on Windows (`#run: ... no`, `mblen ... 1 bytes`, and the interpreted `main` too) and on Linux (the interpreted `main: starts with MB_CUR_MAX 6`);
     - `tests/build/locale_build_program` fails on Windows (`decimal point ','`) and on Linux (`MB_CUR_MAX 6`);
     - `tests/errors/locale_run_float_message` passes before the change (it guards against option (a) alone, Fact 6).
10. **Tests and docs today:**
    - **`tests/run/NAME.rig`** is built and interpreted. The top-level `#run`s' output must equal `NAME.build.out`, and `main`'s must equal `NAME.out`, the same on both hosts (`tests/runner.cpp:1-90`). `#if OS == .WINDOWS { } else { }` picks per-host declarations (`tests/run/basic_directory.rig:82`).
    - **`rig check` of every `tests/run` program must print nothing on stdout** (`check_tests`, `tests/runner.cpp:655-666`; `check_result`, `:5474`). `rig check` runs expression `#run`s but never top-level ones, so a `tests/run` program prints at compile time only from a top-level `#run`.
    - **`tests/build/NAME/`:** `build.rig`, `expected.build.out`, `expected.programs`, then `PROGRAM.out` for each program (`tests/runner.cpp:166-186`; `tests/build/two_workspaces`).
    - **`tests/errors/NAME.rig`** must fail with stderr `NAME.err` and print nothing on stdout (`tests/runner.cpp:127-136`).
    - **Unit tests:**
      - `lower_source` is at `tests/unit/helpers.cpp:195` (bounds-checked, no Preload); `interp_test_proc`, `interp_test_global`, `interp_test_run` and `interp_test_free` are at `tests/unit/test_interp.cpp:36-66`, `interp_test_value` at `:70`; `interp_new` and `interp_free` are `src/interp.h:135-136`;
      - `interp_test_run` prints the message of a run that fails, as unexpected: the file's tests that expect a failure call `interp_run` with `interp_test_proc` directly (`interp_panic_gives_message_and_frames`, `:1040`);
      - Windows' own interpreter tests are in the `#ifdef _WIN32` block at `:3720-3795`, among them `interp_windows_shares_the_compilers_streams_and_errno` (`:3728`);
      - `test_skip(const char *why)` is at `tests/unit/test.h:23-25`.
    - **The spec never says "locale".**

## Decisions

1. **Option (a), made safe: `<locale.h>` is the compiler's own, and the compiler keeps its own work in `"C"`.**
   - `localeconv` is `INTERP_C(localeconv)`.
   - `setlocale` is `interp_setlocale`. It calls the compiler's `setlocale(category, locale)`. When that succeeds and `locale` isn't null (a change, not a query), it calls `ucrtbase.dll`'s `setlocale` with the same arguments. It returns the compiler's result.
   - So the compiler's copies, `ucrtbase.dll`'s functions (`<wchar.h>`, `<wctype.h>`, `<uchar.h>`, everything outside the table) and a library's C follow one locale, as in the built program (Facts 2, 3).
   - Without the second call, `mbrtowc` and a library would stay in `"C"`. That would be a new disagreement where today they agree (Fact 3).
   - A failure of `ucrtbase.dll`'s call alone is ignored: both runtimes take the same names (Fact 7).
2. **The compiler's own code runs in `"C"`, on both hosts.**
   - `interp_run` calls `os_c_locale_for_run()` first and `os_c_locale_for_compiler()` last.
     - **Windows:** disable per-thread locale, then enable it and `setlocale(LC_ALL, "C")` on the thread.
     - **Linux:** `uselocale(LC_GLOBAL_LOCALE)`, then `uselocale` of a `"C"` `locale_t` made once.
   - The program's locale is the global one, so it lasts from run to run at the cost of a switch (Facts 7, 8): about 0.5 µs per run on Windows, 2.4 ns on Linux. Each `#run` and each `#modify` block is a run.
   - This guards every path of Fact 5 at once, LLVM's and future code's included. Fact 6 shows what a missing guard does.
   - On Linux it fixes a hazard that is there today (Fact 6, last bullet).
   - Wrapping `interp_run` covers `#run` expressions, top-level `#run`s, `#modify` blocks, `--interpret`'s `main`, and a C function run by itself (`:1232-1249`).
3. **Each interpreter starts in `"C"`.**
   - `interp_free` calls `os_c_locale_reset()`. It sets the global locale to `"C"` (on Windows the static runtime's and `ucrtbase.dll`'s), and leaves the compiler's thread in its own `"C"`.
   - Interpreters never overlap today:
     - the world's interpreter is freed in `compilation_end_runs` (`src/driver.cpp:350-356`), before workspaces build and before `--interpret` makes `main`'s (`tests/unit/interpret_mode.cpp:200-230`);
     - unit tests free each one.
   - So a workspace's `#run`s and an interpreted `main` start in `"C"`, as their programs do (Facts 3, 4). This is 7.9's workspace built "as a separate compilation", with "its own `#run`s ... and none of the build program's", and "the same results interpreted as compiled" (10.8).
4. **What stays out, and the spec says so:**
   - **`_wsetlocale`, `_configthreadlocale`, `_create_locale` and the `*_l` functions** stay `ucrtbase.dll`'s. The table is C17's list (`interp_c_functions.cpp:24-35`), and `<locale.h>` is C17's (7.11). A locale set through `_wsetlocale` reaches only `ucrtbase.dll`'s functions. A `*_l` function takes its locale explicitly, so it agrees anyway.
   - **A thread's own locale** that a `#run` sets (Linux `uselocale`) lasts until the run ends.
   - **The compiler's own C++ code that a run calls** runs in the program's locale: a `#compiler` procedure (`compiler_module_call`), and the diagnostics printed at `exit`, which were formatted when they were found. None of it formats a float. That is Review Focus 3.
5. **Rejected:**
   - **(b) Route the locale-dependent number and stdio functions to `ucrtbase.dll`.**
     - `ucrtbase.dll` doesn't export the printf family (it is inline, over `__stdio_common_*`).
     - `printf` to stdout must stay the compiler's, so that it stays in order with the compiler's output (PR #294). It would still format in the compiler's locale.
     - `strtod` would set `ucrtbase.dll`'s `errno`, not the `_errno` a `#run` reads (`interp_windows_shares_the_compilers_streams_and_errno`).
     - About 100 functions move and the result is still split.
   - **(c) Refuse `setlocale` in a `#run`.** That breaks "a program gives the same results interpreted as compiled" (10.8), and every interpreted program that calls it (rig-json's tests).
   - **(d) Document only.** That leaves the issue's disagreement, and Linux's hazard to the compiler (Fact 6).
   - **(a) alone:** Fact 6, wrong code.
   - **Saving and restoring the locale string around each run, per interpreter:** 140 µs a run whenever the program's locale isn't `"C"` (Fact 7), against 0.5 µs.
   - **Locale-proof calls in the compiler (`_strtod_l`, `strtod_l`, `std::from_chars`)** in place of the switch: every `%g` in the compiler, now and later, would need it, and LLVM's `snprintf` can't get it.

## Review Focus

1. **A run that fails or ends early must still hand the compiler `"C"`.** That covers a runtime error, a stack overflow, a Rig procedure given to C, and a C function run by itself. `interp_run`'s body has several returns, so the switch back must sit outside them. Pinned in Step 1's unit test by `set_and_fail`.
2. **The program's locale lives on across runs, and only within one interpreter.** A `#run` that sets it and a later `#run` that reads it must agree, and the next interpreter must start in `"C"`. Pinned by the unit test's second run and its new interpreter, and by both `.rig` cases.
3. **The compiler's own work during a run.** A `#compiler` procedure, a runtime error's message and the `exit` path run in the program's locale. The reviewer checks that none of them formats or parses a float (`compiler_module.cpp`, `interp.cpp`'s `string_printf`s, `diag_print_at_exit`). Not pinned: there is nothing to pin today.
4. **Both runtimes, one locale.** `localeconv` from the table and `ucrtbase.dll`'s `localeconv`, `mbrtowc` and a library's C must agree after a `setlocale`. A query (`locale` null) must not reach `ucrtbase.dll`, and neither must a name the compiler refused. Pinned by the unit test's `ucrtbase.dll` check and `tests/run`'s `mbrtowc` line.
5. **Linux without a comma locale.** The tests must pass where `de_DE.UTF-8` isn't installed, and still pin the Linux change, through `C.UTF-8`'s `MB_CUR_MAX`. Pinned by the unit test's `test_skip` path (only when even `C.UTF-8` is missing) and both `.rig` cases' `MB_CUR_MAX` lines.

---

### Task 1: One C locale for a #run, the compiler's own in "C"

**Files:**
- Modify:
  - `src/os.h`: three declarations after `os_after_c_call` (`:430-440`);
  - `src/os_windows.cpp`: the three functions after `os_after_c_call` (`:1365-1378`), `#include <locale.h>` with the includes (`:8-12`);
  - `src/os_linux.cpp`: the three functions after `os_after_c_call` (`:998-999`), `#include <locale.h>`;
  - `src/interp_c_functions.cpp`:
    - the header (`:24-45`): `<locale.h>` (7.11) joins the list, and a sentence says why `setlocale` is a wrapper;
    - `#include <locale.h>` (`:70-72`);
    - `interp_setlocale` before the table;
    - the two entries in a `// <locale.h> (7.11)` group after `<ctype.h>`'s (`:156-159`);
  - `src/interp.cpp`: `interp_run` (`:1216-1260`) wrapped; `interp_free` (`:1200-1214`) calls the reset;
  - `src/interp.h`:
    - `interp_new`/`interp_free`'s comment (`:128-135`): one sentence on the reset;
    - `interp_run`'s comment (`:137-149`): one sentence on the locale switch;
    - the "C is called for real" paragraph (`:26-80`), its Windows bullet (`:44-49`): one sentence on `setlocale`;
    - `interp_c_library_function`'s comment (`:205-211`), which lists the table's headers: `<locale.h>` joins them, `setlocale` as a wrapper;
  - `src/lexer.cpp:294-298`: the comment's reason becomes "the compiler's own code always runs in the "C" locale, whatever a #run sets (os_c_locale_for_compiler, spec 10.8)";
  - `docs/rig-spec.md`: `:3901`, `:6274`, the new paragraph after `:6282`.
- Create:
  - `tests/run/locale_while_compiling.rig`, `.build.out` and `.out`;
  - `tests/build/locale_build_program/`: `build.rig`, `half.rig`, `expected.build.out`, `expected.programs`, `half.out`;
  - `tests/errors/locale_run_float_message.rig` and `.err`.
- Test: `tests/unit/test_interp.cpp`, a new `TEST` after the Windows block's `#endif` (`:3795`).

**Interfaces:**
- Consumes:
  - `os_find_c_function(String)` (`src/os.h:395`): on Windows it finds `ucrtbase.dll`'s `setlocale` and `localeconv`, as `kernel32.dll` has neither;
  - `interp_c_library_function(String)` (`src/interp.h:212`).
- Produces:
  - `void os_c_locale_for_run();`: from here on, the calling thread's C functions use the global locale: the one `setlocale` sets, and the program's.
    - Windows: `_configthreadlocale(_DISABLE_PER_THREAD_LOCALE)`.
    - Linux: `uselocale(LC_GLOBAL_LOCALE)`.
  - `void os_c_locale_for_compiler();`: from here on, the calling thread's C functions use `"C"`, and the global locale is left as the run set it.
    - Windows: `_configthreadlocale(_ENABLE_PER_THREAD_LOCALE)`, then `setlocale(LC_ALL, "C")`.
    - Linux: `uselocale` of a `static locale_t` made once by `newlocale(LC_ALL_MASK, "C", (locale_t)0)`, skipped if that gave null.
  - `void os_c_locale_reset();`: the global locale back to `"C"`, the calling thread left in `"C"`.
    - Windows: disable per-thread locale; `setlocale(LC_ALL, "C")`; `ucrtbase.dll`'s `setlocale(LC_ALL, "C")` when found; enable per-thread locale again.
    - Linux: `setlocale(LC_ALL, "C")`.
    - Each does its `setlocale` only when `setlocale(LC_ALL, NULL)` isn't `"C"` already.
  - `static char *interp_setlocale(int category, const char *locale)` (Windows, `interp_c_functions.cpp`): Decision 1. `ucrtbase.dll`'s `setlocale` is looked up once, in a function-local `static`. The table entry is `{"setlocale", (void *)&interp_setlocale}`.

- [ ] **Step 1: Write the failing tests**
  - **`tests/unit/test_interp.cpp`, `TEST(interp_keeps_a_runs_c_locale_apart_from_the_compilers)`,** both hosts, after `:3795`. Its comment says what each check pins (Decisions 1-3, issue #273). It needs `#include <locale.h>`, with the file's includes both hosts share (`:17-18`), giving the test's name.
    - **Source** (`lower_source`), the names per host through C++ `#ifdef`. Windows: `LC_ALL` 0, `LC_CTYPE` 2, `LC_NUMERIC` 4, `"de-DE"`, `".UTF-8"`. Linux: 6, 0, 1, `"de_DE.UTF-8"`, `"C.UTF-8"`. It declares `setlocale`, `localeconv` (through `Lconv :: struct { decimal_point: *u8; }`), `strtod` and `mblen` as `#foreign libc`, and these procedures:
      - `set_locale :: () -> s32`: `setlocale(LC_CTYPE, UTF8)`, then `setlocale(LC_NUMERIC, COMMA)`. It gives 0 when the first fails, 2 when both succeed, and 1 when only `LC_CTYPE` did.
      - `point :: () -> u8`: `localeconv().decimal_point[0]`.
      - `tenths :: () -> s64`: `cast(s64) (strtod("1,5", null) * 10.0)`.
      - `utf8_bytes :: () -> s32`: `mblen` of `é`'s two bytes, written into the C++ string as `"\xC3\xA9"` (Rig has no `\x` escape; the bytes are the source's own).
      - `is_c :: () -> s32`: 1 when `setlocale(LC_ALL, null)` is exactly `"C"`.
      - `set_and_fail :: () -> s32`: `setlocale(LC_NUMERIC, COMMA)`, then an out-of-bounds index into a local `[2]s32`.
      - `main :: () {}`.
    - **One interpreter `in`,** with the results read from `interp_test_run`'s `r.results[0]`:
      1. `set_locale`. A 0 is `test_skip("no UTF-8 locale (C.UTF-8 or .UTF-8)")`, after freeing what was made. On Windows `CHECK_EQ(..., 2)`. On Linux a 1 means no comma locale is installed, and the comma checks below are skipped.
      2. **The compiler, after the run:** `strtod("1.5", nullptr) == 1.5`; `snprintf("%g", 1.5)` is `"1.5"`; `MB_CUR_MAX == 1`; `localeconv()->decimal_point` is `"."`.
      3. **The next run sees the program's locale:** `utf8_bytes` gives 2; with the comma, `point` gives `','` and `tenths` gives 15.
      4. **Windows:**
         - `interp_c_library_function(str("localeconv")) == (void *)&localeconv`;
         - `interp_c_library_function(str("setlocale"))` is neither `(void *)&setlocale` nor `os_find_c_function(str("setlocale"))`: it is the wrapper;
         - `ucrtbase.dll`'s `localeconv` (`os_find_c_function(str("localeconv"))`, called through a `lconv *(*)()`) has `decimal_point` `","`: the wrapper set `ucrtbase.dll` too.
      5. **A failed run hands back `"C"`:** `set_and_fail`, run with `interp_run` directly (Fact 10: `interp_test_run` would print the expected failure), gives `!r.ok`. Then the compiler's `strtod("1.5", nullptr)` is still 1.5.
      6. **`interp_free(in)`.** Then:
         - the global locale is `"C"`: on Linux `setlocale(LC_ALL, nullptr)`; on Windows `ucrtbase.dll`'s `setlocale(LC_ALL, nullptr)`;
         - a new interpreter's `is_c` gives 1: the next interpreter starts in `"C"`.
  - **`tests/run/locale_while_compiling.rig`.** Its header comment says what it pins:
    - one locale for C's functions at compile time, as in the built program (spec 10.8, issue #273);
    - the compiler's own work unchanged by it: an instance's name made after the `#run` expression;
    - an interpreted `main` starts in `"C"`.

    The lines are the same on both hosts; on Linux without `de_DE.UTF-8` the point is `.`. The program, as probed (Fact 9):
    ```rig
    #import "Basic";

    setlocale :: (category: s32, locale: *u8) -> *u8 #foreign libc;
    Lconv :: struct { decimal_point: *u8; }
    localeconv :: () -> *Lconv #foreign libc;
    strtod :: (s: *u8, end: **u8) -> float64 #foreign libc;
    snprintf :: (buffer: *u8, size: u64, format: *u8, ..) -> s32 #foreign libc;
    strcmp :: (a: *u8, b: *u8) -> s32 #foreign libc;
    mblen :: (s: *u8, n: u64) -> s32 #foreign libc;
    mbrtowc :: (wide: *void, s: *u8, n: u64, state: *void) -> s64 #foreign libc;
    printf :: (format: *u8, ..) -> s32 #foreign libc;

    #if OS == .WINDOWS {
        LC_CTYPE :: 2;
        LC_NUMERIC :: 4;
        COMMA :: "de-DE";
        UTF8 :: ".UTF-8";
        mb_cur_max :: () -> s32 #foreign libc "___mb_cur_max_func";
    } else {
        LC_CTYPE :: 0;
        LC_NUMERIC :: 1;
        COMMA :: "de_DE.UTF-8";
        UTF8 :: "C.UTF-8";
        mb_cur_max :: () -> u64 #foreign libc "__ctype_get_mb_cur_max";
    }

    yes :: (b: bool) -> *u8 { if b { return "yes"; } return "no"; }

    agree :: (when: *u8) {
        printf("%s: starts with MB_CUR_MAX %d\n", when, cast(s32) mb_cur_max());
        setlocale(LC_NUMERIC, COMMA);
        setlocale(LC_CTYPE, UTF8);
        number : [16]u8;
        snprintf(number.data, 16, "1%s5", localeconv().decimal_point);
        printf("%s: strtod reads localeconv's decimal point: %s\n", when, yes(strtod(number.data, null) == 1.5));
        written : [16]u8;
        snprintf(written.data, 16, "%g", 1.5);
        printf("%s: snprintf writes it: %s\n", when, yes(strcmp(written.data, number.data) == 0));
        printf("%s: mblen reads é as %d bytes\n", when, mblen("é", 2));
        wide : [2]u32;
        state : [2]u64;
        printf("%s: mbrtowc reads é as %d bytes\n", when, cast(s32) mbrtowc(wide.data, "é", 2, state.data));
    }

    comma :: () -> int { setlocale(LC_NUMERIC, COMMA); return 1; }

    COMMA_SET :: #run comma();

    #run agree("#run");

    Scaled :: struct (S: float64) { n: int; }

    main :: () {
        print("{}\n", (cast(*Type_Info_Struct) type_info(Scaled(2.5))).name);
        agree("main");
    }
    ```
    Add a comment at each part saying why it is there:
    - `COMMA_SET` is a `#run` expression, so it runs while the program is checked, before `Scaled(2.5)` is named; it prints nothing, since `rig check` runs it and must print nothing (Fact 10), and it sets only `LC_NUMERIC`, so the top-level `#run` still starts with `MB_CUR_MAX` 1;
    - the top-level `#run agree("#run")` prints the `.build.out` lines, after the whole program has checked; `rig check` never runs it;
    - `mbrtowc` is `ucrtbase.dll`'s on Windows;
    - the `wide` and `state` buffers are as large as either system's `wchar_t` and `mbstate_t`.

    - `.build.out`: the five lines `#run: starts with MB_CUR_MAX 1`, `#run: strtod reads localeconv's decimal point: yes`, `#run: snprintf writes it: yes`, `#run: mblen reads é as 2 bytes`, `#run: mbrtowc reads é as 2 bytes`.
    - `.out`: `Scaled(2.5)`, then the same five lines with `main` in place of `#run`.
  - **`tests/build/locale_build_program/`.** The header comment of `build.rig` says: a build program's locale stays its own. Its workspace is read in `"C"` (its float literals), and its `#run`s start in `"C"` (spec 7.9, 10.8).
    - `build.rig`:
      - `#import "Compiler";`, then `setlocale`, and per host `LC_ALL`/`LC_CTYPE`/`COMMA`/`UTF8` as above (Windows 0/2, Linux 6/0);
      - a `#run` that calls `setlocale(LC_ALL, COMMA)` and `setlocale(LC_CTYPE, UTF8)`, then `w := create_workspace("half"); add_build_file(w, "half.rig");`.
    - `half.rig`:
      - `printf`, `localeconv` (as above) and `mb_cur_max` (as above);
      - `HALF :: 1.5;` and `QUARTER :: cast(float32) 0.25;`;
      - `#run printf("half's #run: decimal point '%s', MB_CUR_MAX %d\n", localeconv().decimal_point, cast(s32) mb_cur_max());`;
      - `main :: () { printf("%g %g\n", HALF, cast(float64) QUARTER); }`.
    - `expected.build.out`: `half's #run: decimal point '.', MB_CUR_MAX 1`.
    - `expected.programs`: `half`.
    - `half.out`: `1.5 0.25`.
  - **`tests/errors/locale_run_float_message.rig`.** Its comment: a message made after a `#run` expression set a comma locale writes its float as the compiler always does (issue #273). It passes before the change, and pins Decision 2 against option (a) alone (Fact 6).
    - The source: `setlocale` and the per-host `LC_ALL`/`COMMA`; `comma :: () -> int { setlocale(LC_ALL, COMMA); return 1; }`; `COMMA_SET :: #run comma();`; `late :: () -> float32 { x : float32 = 3.5e38; return x; }`; `main :: () {}`. It prints nothing.
    - `.err`: `tests/errors/locale_run_float_message.rig:L:C: error: 3.5e+38 doesn't fit in 'float32'`, with its source line and caret as the runner's other `.err`s have them. L:C is where `3.5e38` stands.

- [ ] **Step 2: Run them to see them fail**
  - **Windows,** after `build.bat`:
    - `.\bin\unit-tests.exe interp_keeps_a_runs_c_locale_apart` fails: the table has no `localeconv`, and the next interpreter isn't in `"C"`.
    - `run-tests` fails `tests/run/locale_while_compiling`: `#run: strtod ...: no`, `mblen ... 1 bytes`, and the same lines in `interpreted tests/run/...`.
    - `run-tests` fails `tests/build/locale_build_program`: `decimal point ','`.
    - `tests/errors/locale_run_float_message` passes.
  - **Linux:**
    - the unit test fails at the first compiler check (`MB_CUR_MAX` 6);
    - `interpreted tests/run/locale_while_compiling` fails (`main: starts with MB_CUR_MAX 6`);
    - `tests/build/locale_build_program` fails (`MB_CUR_MAX 6`);
    - the compiled run of `tests/run/locale_while_compiling` passes (Fact 4).

- [ ] **Step 3: The OS functions** (Interfaces), in `src/os.h`, `src/os_windows.cpp` and `src/os_linux.cpp`.
  - `os.h`'s comment on the three says:
    - **why:** a `#run`'s C locale is the program's, and the compiler's own C (`strtod` for float literals, `snprintf` for messages and instance names, LLVM) needs `"C"` (spec 10.8, issue #273);
    - **how:** the program's locale is the global one, and the compiler's thread keeps a `"C"` of its own between runs;
    - **what it costs:** about 0.5 µs per run on Windows, a few ns on Linux;
    - **Windows:** `ucrtbase.dll`'s locale is reset too.

- [ ] **Step 4: The table and the interpreter**
  - `interp_setlocale` and the two table entries (Decision 1). Its comment says:
    - why both runtimes, and why the compiler's result is returned;
    - that a query isn't passed on;
    - that a name only `ucrtbase.dll` refuses leaves `ucrtbase.dll` as it was.
  - **`interp_run`:** the current body becomes `static void interp_run_steps(...)` with the same parameters. `interp_run` is then `os_c_locale_for_run(); interp_run_steps(...); os_c_locale_for_compiler();`.
  - **`interp_free`:** `os_c_locale_reset()` first.
  - **The comments:** `interp.h` (four places), `interp_c_functions.cpp`'s header and `lexer.cpp:294-298`, as in **Files**.

- [ ] **Step 5: The spec**
  - **10.8's Windows bullet (`:6274`):**
    - "`<ctype.h>` and `<time.h>`" becomes "`<ctype.h>`, `<time.h>` and `<locale.h>`";
    - after "is the compiler's own copy." add: "`setlocale` is a copy that also sets `ucrtbase.dll`'s locale (**The C locale**, below)."
  - **New paragraph after "What C writes at compile time ..." (`:6282`):**

    > **The C locale.** Interpreted code starts in the `"C"` locale, as a program does, and a locale it sets with `setlocale` lasts from one run to the next, as the globals do (section 7.8), until the interpreter's runs are over: a workspace's `#run`s start in `"C"` again, whatever the build program set (section 7.9), and so does `main` interpreted by `bin/unit-tests --interpret`. Every C function a run calls follows it, as in the built program: on Windows `setlocale` and `localeconv` are the compiler's own copies (above), and `setlocale` sets `ucrtbase.dll`'s locale as well, so the compiler's copies (`strtod`, `printf`, `isalpha`, `mblen`), `ucrtbase.dll`'s functions (`mbrtowc`, `wcstod`) and a library's C agree; `_wsetlocale`, `_configthreadlocale`, `_create_locale` and the functions that take a `_locale_t` are `ucrtbase.dll`'s alone, so a locale `_wsetlocale` sets reaches only `ucrtbase.dll`'s functions. On Linux they are all glibc's, which the compiler and every library share. The compiler's own work never sees that locale: outside a run, its thread's C functions use a `"C"` locale of their own (`_configthreadlocale` on Windows, `uselocale` on Linux), so float literals, the floats in messages and in instances' names (section 7.11), and the files the compiler writes are the same whatever a `#run` set. A thread's own locale a run sets itself, with `uselocale`, lasts until the run ends.

  - **7.8's One world (`:3901`):** after "So one `#run` can set up what a later one reads." add: "The C locale a `#run` sets with `setlocale` lasts the same way (section 10.8)." At the end of the paragraph, "whatever the `#run`s did to theirs" becomes "whatever the `#run`s did to theirs, and in the `"C"` locale".

- [ ] **Step 6: Run everything on Windows**
  - Expected:
    - `--self-test`: OK;
    - `unit-tests`: all pass, the new test among them;
    - `run-tests`: `0 failed`, with the three new cases passing, built and interpreted.
  - `git status` shows only the files above.
  - **The issue's repro** (Fact 3's program, in a scratch directory): `rig build` prints the `#run`'s `strtod("1,5") 1,50` and `snprintf %g 1.5 = 1,5`, the same as the built program.
  - **Mutation checks,** each made, built and run, then undone:
    - **`os_c_locale_for_compiler()` taken out of `interp_run`:** the unit test's step 2 fails. `tests/errors/locale_run_float_message` gives `3,5e+38`, and `tests/run/locale_while_compiling` prints `Scaled(2,5)`. `tests/build/locale_build_program` still passes: the build program's world is freed (`compilation_end_runs`, `src/driver.cpp:1304`) before its workspace is loaded, so `interp_free`'s reset has put the global locale back to `"C"` by then; Fact 6's `1 0` needs the reset taken out too.
    - **`os_c_locale_reset()` taken out of `interp_free`:** the unit test's step 6 fails, as do `tests/build`'s `decimal point ','` and the interpreted `main`'s `MB_CUR_MAX 4`.
    - **`interp_setlocale` without its `ucrtbase.dll` call:** the unit test's step 4 fails, as does `tests/run`'s `mbrtowc reads é as 1 bytes`.

- [ ] **Step 7: Commit, push, Linux**
  ```bash
  git add src/os.h src/os_windows.cpp src/os_linux.cpp src/interp_c_functions.cpp src/interp.cpp src/interp.h src/lexer.cpp tests/unit/test_interp.cpp tests/run/locale_while_compiling.rig tests/run/locale_while_compiling.build.out tests/run/locale_while_compiling.out tests/build/locale_build_program tests/errors/locale_run_float_message.rig tests/errors/locale_run_float_message.err docs/rig-spec.md
  git commit -m "Give a #run one C locale, and keep the compiler's own in C"
  git push
  ```
  Then run the Linux block: all pass, with `0 failed` and the three cases passing. Repeat the `os_c_locale_reset` mutation there: `MB_CUR_MAX 6` comes back.

- [ ] **Step 8: Release builds on both hosts** (`build.bat release`, `./build.sh release`), with the three test commands each: all pass.

## After review

The independent review of PR #299 found one regression and three nits, all fixed on the branch:

1. **A run's `exit` printed the diagnostics in the run's locale.** `exit` inside a run ends the process before `interp_run` switches back, so `print_at_exit` (and `os_exit_through_ucrtbase`, which reaches it through `_cexit`) ran in the program's locale. On a Windows console UCRT converts what it writes from the locale's code page to the console's whenever `LC_CTYPE` isn't `"C"` (`write_requires_double_translation_nolock`, `ucrt/lowio/write.cpp`, which reads the thread's locale, not the global one), so `// café` in a diagnostic came out `// cafÃ©` after `setlocale(0, "de-DE")`; pipes and files were unaffected. `print_at_exit` now calls `os_c_locale_for_compiler()` first. Test: `interpret_mode_prints_exit_diagnostics_outside_the_runs_locale` (Windows) runs `--interpret` in a console of its own, without a window, under the new helper `unit-tests --console-capture`, which reads back what the console shows; it fails without the fix with `cafÃ©`. Decision 4's last bullet no longer holds for the exit path.
2. **Every run cost about 0.6 µs on Windows, with or without `setlocale`.** The compiler's global locale changes only through `interp_setlocale`: a run's `_wsetlocale` and a library's own `setlocale` are `ucrtbase.dll`'s, which the thread switches don't touch. So a flag, set by the wrapper's first change (`os_c_locale_will_change`, which also turns the thread's own locale off right then, as `os_c_locale_for_run` skipped it) and cleared by `os_c_locale_reset`, gates both switches. `os_c_locale_reset` still resets `ucrtbase.dll`'s locale every time. Linux keeps switching always: its `setlocale` is glibc's, unwrapped, which a library's C shares, and the switch costs a few ns. The unit test now also sets the locale in a fresh interpreter, whose runs start unswitched; without the wrapper's switch, it, `tests/run/locale_while_compiling` and the console test fail. Measured, release builds, `rig build` of 20,000 `C_i :: #run f(i);` (the report's `#run` line, four builds each): 37.3-38.5 ms before, 24.3-27.1 ms after; `rig check` 112-114 ms before, 101-106 ms after. With a first `#run` that sets `LC_NUMERIC` to `"de-DE"`, 45.1-47.0 ms, of which about 10.5 ms is that `setlocale` itself (as on `main`): the switches cost about 0.5 µs a run, under either locale.
3. Two comment lines rewrapped (`modules/Basic/wide.rig`, `interp_setlocale`'s comment).
4. The missing-copy note in the unit test says the checks fail, or the process fails fast, at either optimisation level.

From the polish list:

5. **On Linux, the C library's reasons during a run were translated by the run's `LC_MESSAGES`** (`strerror`, `dlerror`), contradicting spec 10.8's "never sees that locale". `os_error_message` now uses `strerror_l` with the compiler's `"C"` `locale_t`, and `os_load_library` reads `dlerror` under `uselocale` of it (`dlopen` itself stays in the thread's locale: it runs the library's constructors). Not testable here: no host has glibc's translations installed. Spec 10.8 says so, and that the exit diagnostics are written in `"C"`.
6. `interp_test_value` is `interp_test_value_in` in an interpreter of its own; the two sit together at the top of `test_interp.cpp`.
7. Comments: `interp_run`'s sentence, `interp_setlocale`'s ("made before the compiler's setlocale is called", "each accepts the composite string the other returns"), and `interp.h`'s short line.

## Settled by the maintainer

1. **Option (a) made safe:** `setlocale` and `localeconv` go to the compiler's own copies (with `setlocale` also setting ucrtbase.dll's on Windows), and the compiler's thread is switched to the program's locale only while its compile-time code runs, and back to its own "C" locale after, on both hosts.
2. **Each program's compile-time code starts in "C":** a build program's workspaces and an interpreted program start in the "C" locale, as their built programs do, whatever an earlier `#run` set.
3. **`_wsetlocale` stays ucrtbase.dll's alone**, documented in spec 10.8 (the plan's recommendation; not asked).

## Questions for the maintainer

None.
