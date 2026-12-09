# The stack protector and thread-locals for linked C on Windows, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Windows, a Rig program links and runs C compiled with Visual Studio's or clang-cl's defaults. Such C may be compiled with `/GS` (the stack protector), or use `_Thread_local` / `__declspec(thread)`, and may be given with `--link`, as a static `#library`, or as a DLL (at run time and in a `#run`). A smashed stack cookie ends the program at once with status `0xC0000409` and never lets it go on.

**Architecture:**
- **Two new files in Rig's runtime, `rig_runtime.lib`:** `runtime/windows_gs.c` and `runtime/windows_tls.c`. Each becomes an object of its own in the library.
  - **`windows_gs.c`:**
    - the cookie;
    - `__security_init_cookie`, which the start-up calls first;
    - `__security_check_cookie`, in assembly. On a mismatch it calls `__fastfail(2)`;
    - `__report_rangecheckfailure`;
    - Visual Studio's frame handlers, `__GSHandlerCheck` and `__GSHandlerCheck_SEH`;
    - a load configuration, `_load_config_used`, so that Windows' loader randomises the cookie of the program, or of a DLL, before any code runs.
  - **`windows_tls.c`:** `_tls_index` and the TLS directory, `_tls_used`, with its `.tls` bounds and its `.CRT$XL*` callback array. `lld-link` turns them into the image's TLS directory, and Windows' loader does the rest.
- **Linux needs nothing:** glibc already provides both (Fact 11).
- **Tests:**
  - Windows-only runner tests: C compiled by clang-cl with its defaults, and hand-written assembly shaped exactly as `cl.exe /GS` compiles. This avoids depending on Visual Studio.
  - A `tests/libraries` case that runs on both hosts: static and dynamic, built and interpreted.

**Tech Stack:** C (freestanding runtime, the pinned clang 23.1.5), x86-64 assembly (GNU syntax, clang's integrated assembler), C++ (`tests/runner.cpp`), Rig test programs, Markdown spec.

**Spec:** GitHub issue #266 (`gh issue view 266 --json title,body,comments </dev/null`) and `docs/rig-spec.md`. These change:
- 10.6's description of `rig_runtime.lib` (`:6167-6173`);
- 10.6's **C built against the Windows SDK's headers** paragraph (`:6175`);
- one sentence in 10.8's **Calling C** (`:6289`).

## Global Constraints

- **Base:** `main` at `ca71a698`. Every line number below was checked there.
  - Branch `issue/266-windows-gs-tls`, worktree `C:\dev\rig-wt\266` (WSL: `~/rig-wt/266`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-09-windows-gs-tls.md`.
- **No Visual Studio and no Windows SDK in any new test.**
  - The runner uses only the pinned `clang++.exe`, `--driver-mode=cl` included, and the `lld-link.exe` beside rig.
  - `cl.exe`'s output is reproduced in hand-written assembly. Its shapes were read off real `cl.exe` objects while planning (Fact 5).
  - The new C includes no header.
  - Building rig itself still needs Visual Studio, as it does today (`build.bat:14-17`). That doesn't change.
- **The runtime keeps its build flags** (`build.bat:160`):
  - `-fno-stack-protector`: the cookie's own code must never carry a cookie, since `__security_init_cookie` changes it under a live frame.
  - No `-ffunction-sections` or `-fdata-sections`: the `.CRT$XL*` and `.tls` contributions must stay out of COMDATs, so that no linker garbage collection drops the callback array's terminator (Fact 9).
- **Unchanged:**
  - `src/link.cpp`'s link line (the new objects are members of `rig_runtime.lib`, which is already on it);
  - Linux's runtime and link;
  - every existing `.out`/`.err` except `tests/run/own_start_names.out`.
- **Repository rules:**
  - `docs/rig-spec.md` is the spec.
  - The runtime's C has no header. Each function it calls is declared by hand with a comment, as in `runtime/windows.c:20-21`.
  - Comments explain what the code does and why, edge cases included.
  - README stays as it is; `site/features.md` carries the detail.
- **Release notes:** a list in the PR body under `## Added`:
  - On Windows, C compiled with Visual Studio's or clang-cl's defaults now links into a Rig program, given with `--link`, as a static library, or as a DLL.
    - The runtime now has the stack protector that `/GS` needs (`__security_cookie`, `__security_check_cookie`, `__GSHandlerCheck`, `__GSHandlerCheck_SEH`, `__report_rangecheckfailure`).
    - It also has the thread-local storage that `_Thread_local` and `__declspec(thread)` need (`_tls_index` and the TLS directory, whose callbacks Windows runs).
    - Before, the link stopped with `undefined symbol: __security_cookie` or `_tls_index` (#266).
  - A stack cookie check that fails ends the program at once, with status `0xC0000409`, and nothing else of it runs. Each run has its own random cookie.
  - A DLL linked without Visual Studio can take the same parts from `rig_runtime.lib` (spec 10.6).
- **Both hosts for every commit.** Run Windows before the push and Linux right after. Point `RIG_CACHE` at a scratch directory every time: `$env:TEMP\rig-cache-266` on Windows, `~/rig-scratch/cache-266` on Linux.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\266`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\266\build.bat
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; $env:RIG_CACHE = "$env:TEMP\rig-cache-266"; .\bin\unit-tests.exe --self-test; .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
  - **Linux** (WSL, `~/rig-wt/266`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/266 issue/266-windows-gs-tls`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/266 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache-266
    ./build.sh && bin/unit-tests --self-test && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - `RIG_RAYLIB_TESTS=required` needs raylib's libraries in the worktree: run its `scripts/get_raylib.*`. On Windows also run `scripts/get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\266\deps\mesa-windows`.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by the three test commands.
- **Work flow:**
  - Open a draft PR with the plan's commit. Its body gets `Fixes #266` and the `## Added` list.
  - Label `compiler` (the issue's; "Compiler" in `.github/release.yml`). Milestone `6: Libraries` (the issue's).
  - Push after each commit. If `main` moves, `git merge origin/main` (never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first.
    - Nothing anywhere mentions an assistant, tool or session: no `Co-Authored-By`, no trailers, no links.
  - A reviewer checks each task. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones and wrong comments included. Doc polish never holds the PR: it becomes `documentation` issues.

## Facts (read and probed at `ca71a698`, 2026-12-09)

The probes used:
- `C:\dev\rig\bin\rig.exe`, `unit-tests.exe` and `lld-link.exe` (main's build), and the pinned `deps\llvm-windows\bin\clang++.exe`;
- copies of `rig.exe` beside a **prototype `rig_runtime.lib`**: this plan's two files, roughly written, plus the start-up's call;
- for reading objects only, `C:\Program Files\LLVM\bin\llvm-nm`, `llvm-objdump` and `llvm-readobj`;
- for Fact 4-5 only, Visual Studio 18's `cl.exe` 14.51.36231, to see what it emits. No test uses it.

On Linux they used `~/rig/bin` (an older build from 2026-12-03; Linux's runtime and link haven't changed since) in `~/rig-scratch/p266`. The probe files are in the scratchpad, not in the repository: the tasks below give what is needed.

1. **The Windows runtime today** (`runtime/windows.c`, `runtime/windows_stdio.c`):
   - `build.bat:159-163` compiles both with `RUNTIME_FLAGS` (`:160`: `-x c --target=x86_64-pc-windows-msvc -std=c17 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector -O2 -Wall -Wextra`). It then runs `lld-link /lib /out:bin\rig_runtime.lib windows.obj windows_stdio.obj`.
   - **`mainCRTStartup`** (`windows.c:170-216`) does, in order:
     1. sets the printf and scanf options;
     2. `_set_app_type`;
     3. the narrow argv and the narrow environment (`__fastfail(FAST_FAIL_FATAL_APP_EXIT)` on failure, `:203-204`);
     4. the UTF-8 arguments;
     5. `exit(main(...))` inside `__try`/`__except(_seh_filter_exe(...))`.

     There is no cookie and no TLS directory. It runs no `.CRT$XI*` or `.CRT$XC*` initialisers (Fact 14).
   - `_fltused` (`:223`) and `__chkstk` (`:236-264`, assembly with `.seh_*` directives, the model for the check's assembly) live in the start-up's object, `windows.obj`.
2. **The link line** (`src/link.cpp:82-138`):
   - `/DEBUG:FULL /NODEFAULTLIB /lldignoreenv /ENTRY:mainCRTStartup`, then the objects, the libraries, `rig_runtime.lib`, `ucrtbase.lib` and `kernel32.lib`.
   - `/DEBUG` turns off `/OPT:REF`.
   - `windows.obj` is linked into every program, since it holds the entry point.
3. **Spec 10.6** (`:6175`) lists four things SDK-built C may ask for that aren't there:
   - `__security_cookie`/`__security_check_cookie`;
   - `_tls_index`;
   - `__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib`;
   - the POSIX names.
4. **What compilers ask for** (`probe266plan\p1`, a function with `char b[64]` and a `_Thread_local int`):
   - **clang `-fstack-protector-strong`** (`--target=x86_64-pc-windows-msvc -ffreestanding`): `U __security_check_cookie`, `U __security_cookie`.
   - **clang-cl's defaults** (`clang++.exe --driver-mode=cl -nologo -c -O2 -TC`): the same two. `/GS` is on by default (`-stack-protector 2`, which is strong). It also adds `/DEFAULTLIB:libcmt.lib` and `oldnames.lib` directives, which `/NODEFAULTLIB` ignores. Clang never emits `__GSHandlerCheck`.
   - **`cl.exe /O2`** (`/GS` is the default) adds:
     - `U __GSHandlerCheck`, as the language handler of every frame with a cookie (unwind flags `EHANDLER|UHANDLER`);
     - `U __GSHandlerCheck_SEH` for a function with `__try`;
     - `U __report_rangecheckfailure` for `char b[16]; ... b[len] = 0;`, without `/sdl` too.
   - **`_Thread_local` and `__declspec(thread)`:** `U _tls_index` and `.tls$` data, with clang and `cl.exe` alike.
5. **`cl.exe`'s frame shapes and handler data** (`probe266plan\p1\fr.c`, `seh.c`; `llvm-objdump -d`, `.xdata` bytes). The handler data is the `ULONG`s right after the handler's RVA.
   - **Plain:** `sub $0x58,%rsp; mov __security_cookie,%rax; xor %rsp,%rax; mov %rax,0x48(%rsp)`. Handler data `0x48`.
   - **Frame register** (`_alloca`): `push %rbp; sub $0x50,%rsp; lea 0x20(%rsp),%rbp` (unwind `FrameRegister RBP`, `FrameOffset 2`, that is 0x20). The cookie is `cookie ^ rbp` at `0x28(%rbp)`. Handler data `0x48`, which is EstablisherFrame (`rbp - 0x20`) + 0x48.
   - **Over-aligned local** (`__declspec(align(64))`): `push %rbp; sub $0xb0,%rsp`, then after the prologue `lea 0x60(%rsp),%rbp; and $-0x40,%rbp`. The cookie is `cookie ^ rsp` at `0x40(%rbp)`. Handler data `0x44, 0x60, 0x40`: offset 0x40 with flag 4, `AlignedBaseOffset` 0x60, `Alignment` 0x40.
   - **`__try`:** handler `__GSHandlerCheck_SEH`. Its data is the scope table (`Count` 1; `Begin`, `End`, `Handler` = 1, the constant filter; `Target`), then `0x71`: offset 0x70, flag 1 (`EHANDLER`).
   - **The algorithm, which these numbers confirm** (low 3 bits of the first `ULONG`: 1 `EHANDLER`, 2 `UHANDLER`, 4 has-alignment):
     - The cookie's address is `base + (data[0] & ~7)`. `base` is EstablisherFrame, or `(EstablisherFrame + (LONG)data[1]) & -(LONG)data[2]` with flag 4.
     - The XOR key is EstablisherFrame, plus `FrameOffset * 16` when the function's unwind info has a frame register (`UNWIND_INFO` byte 3: low nibble the register, high nibble the offset).
   - **The result stays in `rax` across the check:** `cl.exe` sets `eax` before it calls `__security_check_cookie` and returns right after (`with_try`: `mov $-1,%eax` at `0x2d`, the check at `0x3e`, `ret`). So the check must change no register but the flags.
6. **The DLLs' exports** (`runtime/ucrtbase.def`, `kernel32.def`):
   - `ucrtbase.dll` exports `__C_specific_handler` (`:34`) and `__report_gsfailure` (`:102`). It exports nothing of `__security_*`, `__GSHandlerCheck*`, `__report_rangecheckfailure` or `_tls_*`.
   - `kernel32.dll` exports `GetSystemTimeAsFileTime` (`:804`), `GetCurrentThreadId` (`:591`), `GetCurrentProcessId` (`:587`), `GetTickCount64` (`:839`), `QueryPerformanceCounter` (`:1163`), `RaiseException` (`:1186`), `CreateThread` (`:280`), `ResumeThread` (`:1297`), `WaitForSingleObject` (`:1583`), `CloseHandle` (`:166`) and `GetExitCodeThread` (`:625`).
7. **Visual Studio's own cookie** (`vcruntime\gs_support.c`, `gs_cookie.c`, read for semantics only):
   - **The default** is `0x00002B992DDFA232`.
   - **`__security_init_cookie`** returns at once when the cookie isn't the default; a comment there says modern loaders set it. Otherwise it XORs together:
     - the system time, as a 64-bit `FILETIME`;
     - the thread id and the process id;
     - `GetTickCount64() << 56` and `GetTickCount64()`;
     - `(perf.LowPart << 32) ^ perf.QuadPart`;
     - the address of a local.

     It then masks the result to the low 48 bits, and moves it off the default by +1.
   - **The failure** is `__fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE)` (2); the range check uses `FAST_FAIL_RANGE_CHECK_FAILURE` (8). Every fast fail ends the process with `STATUS_STACK_BUFFER_OVERRUN`, `0xC0000409`. No exception filter, vectored handler or `__except` sees it.
8. **Windows' loader sets the cookie through the load configuration** (prototype, `probe266plan\proto\t`):
   - **Without `_load_config_used`** and with no start-up call, the program saw `0x2B992DDFA232` (`cookie 47936899621426 default true`).
   - **With a 112-byte (`0x70`) `IMAGE_LOAD_CONFIG_DIRECTORY64`**, whose only non-zero fields are `Size` and `SecurityCookie = &__security_cookie`, each run saw a different value (`223772253289867`, `119605370247221`). `llvm-readobj --coff-load-config` shows `Size: 0x70`, `SecurityCookie: 0x14003F040`.
   - **The same object in a `/dll /noentry` DLL:** the DLL's cookie wasn't the default, both when the program imported it and when `unit-tests --interpret` loaded it with `LoadLibraryExW` in a `#run`.
9. **TLS with `lld-link` 23.1.5** (prototype `windows_tls.c`):
   - **The directory:**
     - `_tls_start` is in `.tls` and `_tls_end` in `.tls$ZZZ`; `__xl_a` is in `.CRT$XLA` and `__xl_z` in `.CRT$XLZ`.
     - `_tls_used = {&_tls_start, &_tls_end, &_tls_index, &__xl_a + 1, 0, 0}` is in `.rdata$T`.
     - `lld-link` writes the TLS directory when `_tls_used` is defined.
     - It fills `Characteristics` with the `.tls` alignment itself (`IMAGE_SCN_ALIGN_64BYTES` with a `_Alignas(64)` thread-local).
     - The program has a `.CRT` section of its own (not merged into `.rdata`).
   - **Results:**
     - A new thread (`CreateThread` in the C) started with the initial values (`5`, and `0` for a zero-initialised one), and the main thread's copy stayed its own (`thread 803`, `main bump 8`).
     - A `_Alignas(64) _Thread_local` was 64-byte aligned on the main thread and on a new one: in the program, and in a DLL loaded by the program and by a `#run` (18 of 18 runs).
     - A `.CRT$XLB` callback with `/include:_tls_used` ran for process attach, thread attach and thread detach (`callbacks 111`).
     - **A DLL linked with `/opt:ref`**, from an object compiled with `-ffunction-sections -fdata-sections`, kept the array `[0, callback, 0]`. The runtime's sections aren't COMDATs, so they aren't collected.
     - A program with no thread-locals doesn't pull `windows_tls.obj`, so it has no TLS directory.
10. **The prototype end to end** (Windows; `probe266plan\proto\{t,a,d,d2}`):
    - **Static** (`--link`, C compiled with `-fstack-protector-strong -fasynchronous-unwind-tables`): `cookie ... default false`, `main bump 6 7`, `thread 803`, `smash 8 65`. Then a 64-byte write into `char b[16]` ended the program with `C0000409` (PowerShell's `ExitCode`), with the earlier lines kept by an `fflush(NULL)`.
    - **Hand-written `cl.exe` shapes:**
      - Correct cookies: an exception passed a plain, a frame-register and an aligned frame and was caught outside (`2`). An exception inside the `__try` shape was handled there (`-1`). The range check passed for 3.
      - A smashed cookie in each, while an exception passes (or `cl_range(16)`): status `C0000409`, `survived` never printed.
      - Mutation: `__GSHandlerCheck` without its check printed `2` and `survived`.
    - **DLL** (`/dll /noentry /nodefaultlib` with `c_fltused.obj`, the prototype `rig_runtime.lib`, `ucrtbase.lib` and `kernel32.lib`):
      - It imports only `kernel32.dll` and `ucrtbase.dll` (`__C_specific_handler`).
      - The `#run`, the built `main` and the interpreted `main` all worked.
      - The smash ended both the program and `unit-tests --interpret` with `C0000409`.
      - **Note:** the interpreted `main` shares the DLL with the `#run`, so a thread-local the `#run` changed keeps its value (`bump 9 10`). The case below therefore never depends on a value left by an earlier run.
11. **Linux needs nothing** (`~/rig-scratch/p266`):
    - A `--link` object built with `-ffreestanding -fstack-protector-strong` references `__stack_chk_fail` (glibc's; the canary is `%fs:0x28`). With a `_Thread_local` it printed `bump 6 7 smash8 65`, then `*** stack smashing detected ***: terminated`, status 134.
    - A `-fPIC` `.so` of it (`U __stack_chk_fail`, `U __tls_get_addr`), as `#library`: worked built, in a `#run` and in `unit-tests --interpret`.
    - `pthread_create` is `libc.so.6`'s since glibc 2.34 (spec 10.8 `:6283`).
12. **The interpreter:**
    - It never loads a `--link` object: a `#run` can't call one (`link_not_at_compile_time_test`, `tests/runner.cpp:1738`).
    - A library's DLL is loaded with `LoadLibraryExW` (spec 10.8 `:6283`). The loader gives it its thread-local storage and, through its load configuration, its cookie (Facts 8, 10).
    - Before any call of a library's C, the compiler flushes its own output (spec 10.8 `:6289`; `c_stack_overflow_test`, `:2094`, pins the order).
    - Spec 10.8 `:6289` already lists "a fail-fast other than `abort`'s" among the crashes.
13. **Test machinery** (`tests/runner.cpp`):
    - `c_compile_command` (`:1332-1350`): `-x c -std=c17 -O2 -ffreestanding -Wall -Werror`, plus on Windows `--target=x86_64-pc-windows-msvc -fasynchronous-unwind-tables`, then `[-fPIC] -DRIG_TEST_EXPORT=...`. There is no `-fms-runtime-lib` and no stack protector.
    - `fltused_object` (`:1355`).
    - `c_library` (`:1388-1416`, callers `:1446`, `:2050`, `:2052`, `:2123`, `:2237`): links `/dll /noentry /nodefaultlib`, the object, `c_fltused.obj`, `ucrtbase.lib` and `kernel32.lib`. Its comment is `:1263-1281`.
    - **`tests/libraries`:**
      - `Case_Library` (`:6206-6211`);
      - `compile_case_c` (`:6241-6247`, adds `-g`);
      - `build_case_library` (`:6258-6320`; Windows DLL link `:6293-6309`);
      - `read_case_libraries` (`:6417-6440`);
      - the header's `libraries` text (`:254-262`); `CONTRIBUTING.md:108`.
    - **The fixed C tests:**
      - `c_link_file` (`:1610`), `sdk_compile_command`/`sdk_stdio_test` (`:1829`, `:1865`);
      - their header text (`:89-110`) and reports (`:12742-12746`, the `#ifdef _WIN32` pair);
      - `run` (`:1073`), `build_program` (`:1182`), `exit_code_text` (`:1039`);
      - `c_stack_overflow_test`'s status check pattern (`:2148-2160`).
    - `tests/run/own_start_names.rig` pins that a Rig procedure named after a start-up name stays the program's own.
14. **What stays out, probed:**
    - **The ISO and legacy wide specifiers.**
      - `corecrt_stdio_config.h:52-66` (SDK 10.0.26100) makes `_CRT_STDIO_ISO_WIDE_SPECIFIERS` emit `/include:__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib`, and `_CRT_STDIO_LEGACY_WIDE_SPECIFIERS` the `legacy_` one.
      - Visual Studio's `iso_stdio_wide_specifiers.lib` holds that symbol and an initialiser in `.CRT$XIC` that clears the printf options' bit 4 and the scanf options' bit 2. The legacy library holds only its symbol, since legacy is the default.
      - A flag the start-up reads through `/alternatename` can't work: the start-up's own reference pulls the archive member that defines the flag (probed: ISO came out on with or without the `/include`).
    - **C initialisers:**
      - Rig's start-up runs none. A clang `__attribute__((constructor))` (`.CRT$XCU`), compiled at `-O0`, is silently not run on Windows (`ctor 0`). At `-O2` LLVM folded it into a constant (`ctor 1`).
      - On Linux glibc runs it (`ctor 1`).
      - Filed since, with the wide specifiers, as #303 (**Settled by the maintainer**).
    - **C++'s handlers**, `__GSHandlerCheck_EH`/`_EH4`, and `__dyn_tls_init`: only C++ objects name them, and Rig links C.
15. **Docs that name what changes:**
    - `build.bat:145-158` (the runtime's comment) and `:160-163`;
    - `scripts/get_llvm.bat:14-16` (lists the runtime's sources);
    - `scripts/get_raylib.bat:35-37` ("-fno-stack-protector, whose checks would need Visual Studio's own runtime library");
    - `site/features.md:62` (C interop);
    - spec `:6167`, `:6169`, `:6175`, `:6289`;
    - `CONTRIBUTING.md:108`;
    - `src/link.cpp:126-128`, the comment over the runtime on the link line, which lists the runtime's parts (the line itself stays as it is).

## Decisions

1. **Two objects of their own in `rig_runtime.lib`:** `runtime/windows_gs.c` and `runtime/windows_tls.c`, compiled with the same `RUNTIME_FLAGS`.
   - **Separate from the start-up:**
     - A program gets a TLS directory only when something references `_tls_index` or `_tls_used`.
     - A DLL can take these objects without `windows.obj`, which refers to `main`.
   - **`windows_gs.obj` is in every program:** the start-up calls `__security_init_cookie`. It is a few hundred bytes plus a load configuration.
2. **The cookie: the loader's and the start-up's**, as Visual Studio does.
   - The load configuration lets the loader set the cookie before any code runs, including a TLS callback and a DLL's code, since a `/noentry` DLL has no start-up (Fact 8).
   - `mainCRTStartup` calls `__security_init_cookie()` as its first statement (Fact 7's semantics), in case the loader didn't set it.
   - The start-up is compiled without the protector, so the cookie may change under its frame.
3. **The check, in assembly** (like `__chkstk`):
   - `cmpq __security_cookie(%rip), %rcx; jne 1f; retq; 1: movl $2, %ecx; int $0x29`. `int 0x29` with `ecx` = 2 is `__fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE)`.
   - It changes no register but the flags (Fact 5), and the failure never returns.
   - There is no `__report_gsfailure` of Rig's own: nothing in `/GS` code calls it, and `ucrtbase.dll`'s export stays what a C call of that name reaches.
   - `__report_rangecheckfailure` is C: `__fastfail(8)`.
4. **The frame handlers:** `__GSHandlerCheck` and `__GSHandlerCheck_SEH`, in C, with Fact 5's algorithm.
   - **`_SEH`:**
     - finds the GS data after the scope table;
     - checks the cookie;
     - calls `ucrtbase.dll`'s `__C_specific_handler` when the data's `EHANDLER` bit (while dispatching) or `UHANDLER` bit (while unwinding) is set.

     "Unwinding" means `ExceptionFlags & 0x66` (`EXCEPTION_UNWIND`). Otherwise it returns `ExceptionContinueSearch` (1).
   - **`__GSHandlerCheck`:** checks the cookie and returns 1.
   - **Left out:** `_EH`/`_EH4` (C++; Fact 14).
5. **Thread-local storage:** Fact 9's layout.
   - **Callbacks:** the loader runs those that objects place between `__xl_a` and `__xl_z`; the runtime adds none.
   - **Left out:** `__dyn_tls_init` (C++).
6. **These two objects serve a DLL too, and the spec says so:**
   - A DLL linked `lld-link /dll /noentry` with `rig_runtime.lib`, `ucrtbase.lib` and `kernel32.lib` takes them. Its cookie is set by the loader.
   - The runner's test DLLs (`c_library`, `build_case_library`) always put `rig_runtime.lib` on their line, before `ucrtbase.lib`. Members are taken only for names left undefined, and `c_fltused.obj` already defines `_fltused`, so `windows.obj` is never pulled (no test DLL's C calls printf or `atexit`, checked).
   - `scripts/get_raylib.bat` keeps `-fno-stack-protector`; only its comment's reason changes. Turning on `/GS` for raylib is out of scope.
7. **Tests without Visual Studio:**
   - **The C:** compiled by clang-cl with its defaults (`/GS` on), which is "C built with clang-cl's defaults" exactly.
   - **`cl.exe`'s extras:** the handlers and the range check get hand-written assembly with `cl.exe`'s exact frame shapes and handler data (Fact 5).
   - **Failure cases:** a separate run each, checking status `0xC0000409` and that nothing prints after.
   - **The happy paths** in static and dynamic linking, built and interpreted, on both hosts: a `tests/libraries` case, its C compiled with `-fstack-protector-strong`.
8. **The ISO/legacy wide specifiers and C initialisers stay out of #266** (Question 1). The spec states both: the two `__PLEASE_LINK_WITH_*` symbols are still missing, and `.CRT$XI*`/`.CRT$XC*` initialisers aren't run.
9. **Rejected:**
   - **The loader alone:** it is undocumented as a guarantee, and Visual Studio keeps the start-up's call.
   - **The start-up alone:** a `/noentry` DLL's cookie would stay the default.
   - **The check in C:** clang may use other registers; `cl.exe` code needs `rax` and `xmm0` kept.
   - **`ucrtbase.dll`'s `__report_gsfailure` as the failure path:** it is another DLL's, entered through an import, while the failure must happen in place.
   - **A start-up flag through `/alternatename` for ISO:** it can't work (Fact 14).

## Review Focus

1. **The check keeps every register on success:** `cl.exe` keeps the function's result in `rax` (or `xmm0`) across it. Pinned by the `ok` run's `42 and 2.5` line.
2. **A failure always ends the process, also inside exception dispatch, inside the program's own `__try`/`__except(1)`, and at compile time.** Pinned by:
   - the six failure runs, each inside the driver's `__except(1)` where an exception is involved;
   - `c_stack_cookie_test` (a `#run`).
3. **Each run has its own cookie, never the default, in the program and in a DLL. `__security_init_cookie` keeps a set cookie and sets a default one.** Pinned by:
   - `gs_cookie_test` (two runs differ);
   - the `ok` run's `__security_init_cookie` line;
   - the case's `the stack cookie is set: yes` (static, DLL, `#run`).
4. **Thread-locals per thread:** initial values, zero-fill, 64-byte alignment and the calling thread's copy untouched, in the program and in a DLL loaded at run time or by a `#run`. Also the callback array's terminator. Pinned by:
   - the case;
   - `tls_callbacks_test`, whose callback counts only its own thread: Windows' loader may start worker threads.

   Review only: a program without thread-locals has no TLS directory (Fact 9).
5. **The new names don't take a Rig program's own procedures.** Pinned by `own_start_names` (`__security_init_cookie`, `__security_check_cookie`).

---

### Task 1: The stack protector

**Files:**
- Create: `runtime/windows_gs.c`.
- Modify:
  - `runtime/windows.c`:
    - the header comment (`:1-21`) names `windows_gs.c` and `windows_tls.c`;
    - `mainCRTStartup`'s comment (`:170-195`) and body (`:196`): `__security_init_cookie();` first, declared with the others (`:26-45`).
  - `build.bat`:
    - the comment (`:145-158`): the two objects of their own, and why the runtime has no protector itself (Global Constraints);
    - `:161-163`: compile `windows_gs.c` (Task 2 adds `windows_tls.c`) and add it to `/lib`.
  - `scripts/get_llvm.bat:14-16`: the runtime's sources.
  - `scripts/get_raylib.bat:35-37`. The new reason: "and -fno-stack-protector: the DLL is linked without rig_runtime.lib, whose stack protector a protected object would need (spec 10.6), and the static library is compiled as the DLL is."
  - `tests/runner.cpp`:
    - the new tests after `sdk_stdio_test`, below its `#endif` (`:1991`);
    - the header text after the SDK sentence (`:96-103`);
    - the reports after `:12745`, inside the `#ifdef _WIN32`.
  - `tests/run/own_start_names.rig` and `.out`.
  - `docs/rig-spec.md` `:6167`, `:6169`, a new bullet after `:6170`, and `:6175`.
  - `site/features.md:62`.

**Interfaces:**
- Produces (in `runtime/windows_gs.c`; Task 2 and the spec rely on these names):
  - `unsigned long long __security_cookie = 0x00002B992DDFA232ull;`
  - `void __security_init_cookie(void);`: Fact 7's semantics.
  - `__security_check_cookie`: assembly, rcx = the frame's cookie XORed back (Decision 3).
  - `_Noreturn void __report_rangecheckfailure(void);`
  - `int __GSHandlerCheck(void *record, void *frame, void *context, Dispatcher_Context *dc);` and `int __GSHandlerCheck_SEH(...)` with the same parameters.
    - Return 1 (`ExceptionContinueSearch`), or `__C_specific_handler`'s result.
    - `Dispatcher_Context` is declared here: `ControlPc`, `ImageBase`, `FunctionEntry` (`{u32 begin, end, unwind}`), `EstablisherFrame`, `TargetIp`, `ContextRecord`, `LanguageHandler`, `HandlerData`, in that order.
  - `const Load_Config _load_config_used`: `IMAGE_LOAD_CONFIG_DIRECTORY64` through `SEHandlerCount`, 112 bytes, `Size` = its `sizeof`, `SecurityCookie` = `&__security_cookie`, the rest 0.
- Produces (in `tests/runner.cpp`):
  - `static String gs_program(Arena *a, String rig, String *program)`: builds `.build/tests/c-link/gs.exe` once per runner run. It caches the result in statics, as `fltused_object` does.
  - `static String gs_run_test(Arena *a, String rig, const char *scenario, const char *expected, s32 status)`
  - `static String gs_cookie_test(Arena *a, String rig)`

The algorithm both handlers share (Fact 5), as a `static void gs_check(void *frame, Dispatcher_Context *dc, const unsigned *data)`:
```c
const unsigned char *base = frame;
if (data[0] & 4) base = (const unsigned char *)(((u64)frame + (int)data[1]) & -(u64)(int)data[2]);
const unsigned char *unwind = (const unsigned char *)(dc->ImageBase + dc->FunctionEntry->unwind);
u64 key = (u64)frame;
if (unwind[3] & 0x0F) key += (u64)(unwind[3] >> 4) * 16;
__security_check_cookie(*(const u64 *)(base + (data[0] & ~7u)) ^ key);
```

- [ ] **Step 1: Write the failing tests**
  - **`tests/run/own_start_names.rig`:**
    - add `__security_init_cookie :: () -> int { return 4; }` and `__security_check_cookie :: () -> int { return 5; }`;
    - print them after the three;
    - extend the comment: they are the runtime's too (spec 10.6).

    `.out`: `own start names: 1 2 3 4 5`.
  - **`tests/runner.cpp`, Windows only:** `gs_program` writes three files with `c_link_file` and builds them.
    - **`gs_clang_cl.c`**, compiled `CLANG --driver-mode=cl -nologo -c -O2 -TC gs_clang_cl.c -Fo.build/tests/c-link/gs_clang_cl.obj`: clang-cl's defaults, `/GS` on, no header. Comment: "clang-cl's defaults: /GS is on, so each function with an array gets a cookie." It defines:
      - `rig_test_gs_sum(int n)`: a `char b[64]` filled by a `__declspec(noinline)` `fill(volatile char *, int)` with `0..n-1`, returning their sum. `n` = 80 overruns it.
      - `unsigned long long rig_test_gs_cookie(void)`: reads `extern unsigned long long __security_cookie`.
      - `int rig_test_gs_init_cookie(void)` (no array, so no cookie of its own):
        1. calls `__security_init_cookie()` and checks the cookie is unchanged;
        2. sets the cookie to `0x2B992DDFA232` and calls it again;
        3. checks the new value is neither the default nor 0, and has its top 16 bits clear;
        4. puts the first value back before returning 1 or 0.
    - **`gs_cl_shaped.s`**, compiled `CLANG --target=x86_64-pc-windows-msvc -x assembler -c`. Its header comment: shaped as `cl.exe /O2` compiles C under its default `/GS` (Fact 5), so the runtime's handlers are tested without Visual Studio. Six functions, `rig_test_cl_` prefixed:
      - `frame(int (*f)(void), int smash) -> int`: the plain shape. `smash` flips the stored cookie's low bit before `f` is called. It returns `f()`'s `eax` across the check:
        ```asm
            subq $0x58, %rsp
            .seh_stackalloc 0x58
            .seh_endprologue
            movq __security_cookie(%rip), %rax
            xorq %rsp, %rax
            movq %rax, 0x48(%rsp)
            testl %edx, %edx
            je 1f
            xorq $1, 0x48(%rsp)
        1:  callq *%rcx
            movq 0x48(%rsp), %rcx
            xorq %rsp, %rcx
            callq __security_check_cookie
            addq $0x58, %rsp
            retq
            .seh_handler __GSHandlerCheck, @unwind, @except
            .seh_handlerdata
            .long 0x48
            .text
            .seh_endproc
        ```
      - `frame_double(double (*f)(void)) -> double`: the same shape, no `smash`, returning `f()`'s `xmm0` across the check.
      - `framed(int (*f)(void), int smash) -> int`: Fact 5's frame-register shape, with `.seh_pushreg %rbp`, `.seh_stackalloc 0x50` and `.seh_setframe %rbp, 0x20`. The cookie is `^ rbp` at `0x28(%rbp)`; data `.long 0x48`. The epilogue is `leaq 0x30(%rbp), %rsp; popq %rbp`.
      - `aligned(int (*f)(void), int smash) -> int`: Fact 5's aligned shape, with `.seh_pushreg %rbp` and `.seh_stackalloc 0xb0`. After the prologue: `leaq 0x60(%rsp), %rbp; andq $-0x40, %rbp`. The cookie is `^ rsp` at `0x40(%rbp)`; data `.long 0x44, 0x60, 0x40`.
      - `try(int (*f)(void), int smash, int inside) -> int`: the `__try` shape, with `subq $0x88`, the cookie at `0x70(%rsp)`, and `__GSHandlerCheck_SEH`.
        - With `inside`, `f` is called between `.Ltry_begin` and `.Ltry_end` and the function returns `f()`. Its `__except` target returns -1.
        - An instruction (a `nop`, as `cl.exe` and LLVM put there) follows that call before `.Ltry_end`: the frame's `ControlPc`, which `__C_specific_handler` looks up in the scope table with `Begin <= pc < End`, is the call's return address, which must fall inside the scope.
        - Without `inside`, `f` is called at a second call site outside the scope.
        - Data: `.long 1; .long .Ltry_begin@IMGREL; .long .Ltry_end@IMGREL; .long 1; .long .Lexcept@IMGREL; .long 0x71`.
      - `range(int i) -> int`: `cmpl $16, %ecx; jae → jmp __report_rangecheckfailure; movl %ecx, %eax; retq`.
    - **`gs_driver.c`**, compiled with `c_compile_command` (freestanding, unwind tables, no protector):
      - `RaiseException` declared by hand;
      - `raise_it` (raises `0xE0000001`), `forty_two` and `two_and_a_half`;
      - `rig_test_cl_value()` returns `rig_test_cl_frame(forty_two, 0)`;
      - `rig_test_cl_value_double()`;
      - `rig_test_through(int shape, int smash)`: in a `__try { ...; return 0; } __except (1) { return 1; }`, calls `rig_test_cl_frame`, `_framed`, `_aligned` (`shape` 0-2) or `rig_test_cl_try(raise_it, smash, 0)` (`shape` 3) with `raise_it`;
      - `rig_test_cl_handled()`: `rig_test_cl_try(raise_it, 0, 1)`.
    - **`gs.rig`:** `printf`, `fflush` and each C function `#foreign libc`. `main` switches on `__command_line_arguments[1]`:
      - **`ok`** prints, in order:
        ```text
        clang-cl /GS: sum 45
        the stack cookie is set: yes
        __security_init_cookie keeps a set cookie and sets a default one: yes
        cl.exe frame: 42 and 2.5 come back through the check
        cl.exe frame: an exception passes it: caught
        cl.exe frame with a frame pointer: an exception passes it: caught
        cl.exe frame aligned to 64 bytes: an exception passes it: caught
        cl.exe __try: an exception inside it: handled
        cl.exe __try: an exception passing it: caught
        cl.exe range check: 3
        ```
        "Set" means not `0x2B992DDFA232` and not 0. `caught` is `rig_test_through(...) == 1`; `handled` is `rig_test_cl_handled() == -1`.
      - **`cookie`** prints `rig_test_gs_cookie()` as `%llx`.
      - **`smash_c`, `smash_frame`, `smash_framed`, `smash_aligned`, `smash_try`, `range`** each print `before`, call `fflush(null)`, then:
        - `rig_test_gs_sum(80)`;
        - `rig_test_through(0..3, 1)`;
        - or `rig_test_cl_range(16)`.

        Then they print `after`.
    - **The build:** `rig build gs.rig -o gs.exe --quiet --link gs_clang_cl.obj --link gs_cl_shaped.obj --link gs_driver.obj` in `.build/tests/c-link` (`build_program`).
    - **`gs_run_test`** runs `gs.exe SCENARIO` (`run`). It compares the normalised stdout with `expected`, the status with `status`, and requires empty stderr. Failures are reported as in `c_stack_overflow_test`.
    - **`gs_cookie_test`** runs `gs.exe cookie` twice. Each output must be one line of hex that isn't `2b992ddfa232`, and the two must differ.
    - **Reports** after `:12745`:
      - "a C object built with clang-cl's defaults (/GS) links, and cl.exe's /GS frames pass their checks" (`ok`, the ten lines, 0);
      - "each run of a program has its own stack cookie" (`gs_cookie_test`);
      - one per failure scenario, "a smashed stack cookie ends the program at once: SCENARIO". Each expects `before\n` and `(s32)0xC0000409`.
    - **Header text** (`:96-103`): a sentence for these tests, in the style of the `sdk_stdio_test` one.

- [ ] **Step 2: Run them to see them fail**
  - `build.bat`, then `run-tests`. Every new report fails at the build with `lld-link: error: undefined symbol: __security_cookie` (also `__security_check_cookie`, `__GSHandlerCheck`, `__GSHandlerCheck_SEH`, `__report_rangecheckfailure`). `tests/run/own_start_names` already passes, built and interpreted: the runtime has no such names yet, and the test pins that they stay the program's own once Step 3 adds them.

- [ ] **Step 3: Implement `runtime/windows_gs.c`** (Interfaces; Decisions 2-4).
  - **Its header comment says:**
    - what Visual Studio's start-up and `vcruntime.lib` give `/GS` code, and that clang-cl turns `/GS` on by default;
    - that this object is in every program (the start-up's call) and can be linked into a DLL;
    - why the load configuration is there (Fact 8);
    - that it is compiled without the protector.
  - **`__security_init_cookie`** declares its five kernel32 functions by hand. `QueryPerformanceCounter` takes a `long long *`, and the `FILETIME` is read as one `unsigned long long`.
  - **`__security_check_cookie`'s assembly** carries `.seh_proc`/`.seh_endprologue` as `__chkstk`'s does, and a comment on why nothing but the flags may change.
  - **`gs_check`'s comment** walks through Fact 5's three shapes.
  - **`windows.c` and `build.bat`,** as in **Files**.

- [ ] **Step 4: The docs**
  - **Spec `:6167`:** "the C of the repository's `runtime/windows.c` and `runtime/windows_stdio.c`" becomes "... `runtime/windows.c`, `runtime/windows_stdio.c`, `runtime/windows_gs.c` and `runtime/windows_tls.c`". `vcruntime.lib` is already named.
  - **Spec `:6169`:** "It first sets the printf..." becomes "It first calls `__security_init_cookie` (below), then sets the printf...".
  - **Spec, a new bullet after `:6170`:**
    > - The stack protector's parts, which C compiled with clang's `-fstack-protector`, or with clang-cl's or Visual Studio's `/GS`, on by default there, calls:
    >   - `__security_cookie`, the cookie;
    >   - `__security_check_cookie`, which a function calls before it returns, with its frame's copy of the cookie: when the two differ, it ends the program at once with `__fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE)`. The program's status is then `0xC0000409`, and nothing else of it runs: no exception filter or handler, no exit handler, no flush of C's streams;
    >   - `__GSHandlerCheck` and, for a function with a `__try`, `__GSHandlerCheck_SEH`: the handlers Visual Studio gives such a function, which check its cookie the same way when an exception passes its frame, before its `__except` runs;
    >   - `__report_rangecheckfailure`, which Visual Studio's `/GS` code calls when an index it checks is outside its array, and which ends the program the same way (`FAST_FAIL_RANGE_CHECK_FAILURE`).
    >
    >   The cookie starts as Visual Studio's default, `0x2B992DDFA232`. The runtime's load configuration, `_load_config_used`, names it, so the system gives it a value of its own when it loads the program, before any of the program's code runs. `__security_init_cookie`, which the start-up calls first, sets it from the time, the thread's and process's ids, the tick count, the performance counter and an address on the stack when it is still the default, as Visual Studio's does, and leaves it alone otherwise. So each run has a cookie of its own. `__GSHandlerCheck_EH` and `__GSHandlerCheck_EH4`, which only C++ code's frames name, aren't there, as nothing of C++'s runtime is.
  - **Spec `:6175`:**
    - after "`__chkstk`, `_fltused`, `atexit`, `at_quick_exit` and `_onexit`;" add "the stack protector's parts, so C compiled with `/GS` links;";
    - "Four things such C may ask for" becomes "Three things";
    - the stack protector's clause ("the stack protector's `__security_cookie` ... or with `/GS-`;") goes.
  - **`site/features.md:62`:** "which on Windows may be C compiled against the Windows SDK's headers, whose printf shares the program's options" becomes "..., whose printf shares the program's options, and with Visual Studio's and clang-cl's defaults: the stack protector, `/GS`, whose failed check ends the program at once".
  - **`get_raylib.bat`, `get_llvm.bat`,** as in **Files**.

- [ ] **Step 5: Run everything on Windows**
  - Expected:
    - `--self-test`: OK;
    - `unit-tests`: all pass;
    - `run-tests`: `0 failed`, the new reports and `own_start_names` passing.
  - **Mutation checks,** each made, built and run, then undone:
    - **`__GSHandlerCheck` returning 1 without `gs_check`:** `smash_frame`, `smash_framed` and `smash_aligned` print `after`, status 0.
    - **The `FrameOffset` term dropped:** the `ok` run dies (`0xC0000409`) at the frame-pointer line.
    - **The alignment branch dropped:** the `ok` run dies at the aligned line.
    - **`__GSHandlerCheck_SEH` never calling `__C_specific_handler`:** `handled` becomes `caught`.
    - **`xorl %eax, %eax` before `__security_check_cookie`'s `retq`:** `42` becomes `0`.
    - **`_load_config_used` removed:** everything still passes. The start-up's call sets the cookie: `gs_cookie_test`'s two values differ. Task 2's case pins the DLL's.
    - **The start-up's call removed:** everything still passes, as the loader sets the cookie (Decision 2). `__security_init_cookie` itself stays pinned by the `ok` run's third line.
  - `git status` shows only **Files**.

- [ ] **Step 6: Commit, push, Linux**
  ```bash
  git add runtime/windows_gs.c runtime/windows.c build.bat scripts/get_llvm.bat scripts/get_raylib.bat tests/runner.cpp tests/run/own_start_names.rig tests/run/own_start_names.out docs/rig-spec.md site/features.md
  git commit -m "Give linked C the stack protector /GS needs on Windows"
  git push
  ```
  Then run the Linux block: all pass, with `own_start_names` printing `1 2 3 4 5`.

### Task 2: Thread-local storage, and both in a DLL

**Files:**
- Create:
  - `runtime/windows_tls.c`;
  - `tests/libraries/stack_protector_thread_locals/`: `main.rig`, `lib/guarded.c`, `libraries`, `builds`, `expected.build.out`, `expected.out`.
- Modify:
  - `build.bat` (`:160-163` and its comment);
  - `scripts/get_llvm.bat:14-16` if Task 1 didn't already name `windows_tls.c`;
  - `tests/runner.cpp`:
    - `Case_Library` (`:6206`): `bool stack_protector;`
    - `read_case_libraries` (`:6417`): after the three words, any of `soname=NAME` and `stack-protector`, each at most once, in either order;
    - `compile_case_c` (`:6241`): `-fstack-protector-strong` when `l->stack_protector`;
    - `build_case_library`'s DLL link (`:6306`): `rig_runtime.lib` after `fltused`;
    - `c_library` (`:1388`): gains `bool stack_protector` (`-fstack-protector-strong` appended to the compile) and `rig_runtime.lib` after `fltused`. The five callers pass `false`;
    - comments at `:254-262` and `:1263-1281`;
    - two new tests after Task 1's, with reports.
  - `CONTRIBUTING.md:108`: the `stack-protector` word and the DLL's `rig_runtime.lib`.
  - `docs/rig-spec.md`: a bullet after Task 1's, a paragraph after the list, `:6175`, and `:6289`.
  - `site/features.md:62`.

**Interfaces:**
- Consumes: Task 1's `__security_cookie` and `_load_config_used` (a DLL's cookie); `c_link_file`, `run`, `run_within`, `INTERPRETED_TIMEOUT`, `exit_code_text`.
- Produces (in `runtime/windows_tls.c`):
  - `unsigned long _tls_index = 0;`
  - `char _tls_start` in `.tls` and `char _tls_end` in `.tls$ZZZ` (`#pragma section` + `__declspec(allocate)`);
  - `__xl_a` in `.CRT$XLA` and `__xl_z` in `.CRT$XLZ`: null callback pointers;
  - `const Tls_Directory _tls_used` in `.rdata$T`: `{&_tls_start, &_tls_end, &_tls_index, &__xl_a + 1, 0, 0}`, with `SizeOfZeroFill` and `Characteristics` 0 (lld fills in the alignment; Fact 9).
- Produces (in `tests/runner.cpp`):
  - `static String tls_callbacks_test(Arena *a, String rig)` (Windows);
  - `static String c_stack_cookie_test(Arena *a, String unit_tests)` (Windows).

- [ ] **Step 1: Write the failing tests**
  - **`tests/libraries/stack_protector_thread_locals/`.** The header comment of `main.rig`:
    - C compiled with the stack protector and with thread-locals is linked statically and as a DLL, and called built, in a `#run` and interpreted (spec 10.6, 10.8, issue #266);
    - on Linux glibc does both.
    - **`libraries`:** `lib/guarded both lib/guarded.c stack-protector`.
    - **`builds`:** `:` and `--dynamic guarded : guarded`.
    - **`lib/guarded.c`.** No headers. Its comment covers the case's machinery: the per-host thread functions, and `RIG_TEST_EXPORT`.
      - `RIG_TEST_EXPORT int guarded_sum(int n)`: as `rig_test_gs_sum` (Task 1), protected. Its `fill` is `static` and `__attribute__((noinline))`: Linux's clang refuses `__declspec` without `-fdeclspec`.
      - `RIG_TEST_EXPORT int guarded_cookie_set(void)`:
        - Windows: `extern unsigned long long __security_cookie`, neither `0x2B992DDFA232` nor 0. That is the program's cookie statically, and the DLL's own dynamically.
        - Linux: `%fs:0x28` (`__asm__ volatile ("movq %%fs:0x28, %0" : "=r"(v))`) isn't 0.
      - **Thread-locals:** `_Thread_local int counter = 5;`, `_Thread_local int zeroed;`, `_Alignas(64) _Thread_local char line[64] = {7};`.
      - `RIG_TEST_EXPORT void guarded_thread_locals(int *start, int *zero, int *aligned, int *ours)`:
        1. sets this thread's `counter` to 42;
        2. starts a thread, which records its own `counter` and `zeroed`, and whether `line` is 64-byte aligned with `line[0] == 7`, then increments its `counter`;
        3. joins it;
        4. stores this thread's `counter`.

        The threads come from `CreateThread`/`WaitForSingleObject`/`CloseHandle` (Windows) or `pthread_create`/`pthread_join` (Linux, `pthread_t` as `unsigned long`), declared by hand under `#ifdef _WIN32`. The result never depends on an earlier call (Fact 10's note).
    - **`main.rig`:**
      - `guarded :: #library "lib/guarded";`, the three procedures `#foreign guarded`, and `printf #foreign libc`;
      - `yes :: (b: bool) -> *u8`;
      - `show :: (when: *u8)` prints the two lines below;
      - `#run show("#run");`, then `main :: () { show("main"); }`.
    - **`expected.build.out`:**
      ```text
      #run: a protected function's sum: 45; the stack cookie is set: yes
      #run: a new thread's thread-locals start at 5 and 0, the aligned one on 64 bytes: yes; this thread's stays 42
      ```
    - **`expected.out`:** the same, with `main` in place of `#run`.
  - **`tls_callbacks_test`** (`.build/tests/c-link`, `--link`).
    - **`tls_callbacks.c`** (`c_compile_command`):
      - declares `.CRT$XLB` with `#pragma section(".CRT$XLB", read)` and puts a `__declspec(allocate(".CRT$XLB"))` pointer to `on_tls(void *, unsigned long reason, void *)` there;
      - adds `#pragma comment(linker, "/include:_tls_used")` and `/include:` of that pointer, as Visual Studio's users do;
      - has no `_Thread_local`.
    - **`on_tls`:**
      - counts `reason` 1 (process attach);
      - counts 2 and 3 (thread attach and detach) only when `GetCurrentThreadId()` is the id stored in a `volatile` global. Windows' loader may start worker threads of its own.
    - **`rig_test_tls_callbacks()`:**
      1. starts a thread with `CREATE_SUSPENDED` (4), stores its id, and `ResumeThread`s it;
      2. waits for it and closes it;
      3. returns `process * 100 + attach * 10 + detach`.
    - **The program** prints `TLS callbacks: %d`. Expected `TLS callbacks: 111`, status 0.
    - **Report:** "a C object's TLS callbacks run for the process and for each thread".
  - **`c_stack_cookie_test`**, shaped as `c_stack_overflow_test` (`:2094`):
    - `smash.c` (`RIG_TEST_EXPORT` `rig_test_smash(int n)`, as `guarded_sum`) goes through `c_library(..., true)` into `smash.dll`;
    - `smash.rig`: `#run { printf("kept\n"); rig_test_smash(80); printf("lost\n"); } main :: () {}`;
    - the run is `unit-tests --interpret smash.rig --c-library smash.dll`;
    - expected stdout `kept\n` (the compiler flushed it before the library's call), status `(s32)0xC0000409`, empty stderr;
    - **Report:** "a #run whose library's stack cookie check fails ends the compiler at once".
  - **The runner's machinery these tests need,** written with them: `Case_Library.stack_protector`, `read_case_libraries`' words, `compile_case_c`'s flag and `c_library`'s `stack_protector` parameter (its five callers passing `false`). `rig_runtime.lib` on the two DLL links waits for Step 3.

- [ ] **Step 2: Run them to see them fail**
  - **Windows:**
    - the case fails building `lib/guarded`'s DLL (`undefined symbol: _tls_index`, and Task 1's `__security_cookie` and `__security_check_cookie`, as its link has no `rig_runtime.lib` yet);
    - `tls_callbacks_test` fails linking (`undefined symbol: _tls_used`);
    - `c_stack_cookie_test` fails linking the DLL (`undefined symbol: __security_cookie`) until `c_library` adds `rig_runtime.lib`.
  - **Linux:** the case passes already (Fact 11). That is the point: it pins that Linux needs nothing.

- [ ] **Step 3: Implement**
  - **`runtime/windows_tls.c`** (Interfaces; Decision 5). Its header comment says:
    - what a `_Thread_local` access reads (`_tls_index`, `gs:[0x58]`, the `.tls` offset);
    - how the section names sort (`.tls` < `.tls$` < `.tls$ZZZ`, `.CRT$XLA` < `XLB..XLY` < `XLZ`);
    - that `lld-link` writes the directory once `_tls_used` is defined;
    - that the loader copies the data for each thread and calls the callbacks;
    - why none of it may be a COMDAT (Global Constraints);
    - that C++'s `__dyn_tls_init` isn't here.
  - **`build.bat`:** compile it and add it to `/lib`.
  - **The rest of the runner changes** in **Files** (`rig_runtime.lib` after `fltused` in `c_library` and `build_case_library`), with comments, Step 1's included:
    - the `libraries` word: compiled with the stack protector (`-fstack-protector-strong`, what clang-cl's and Visual Studio's `/GS` turn on);
    - every test DLL links `rig_runtime.lib`, whose stack protector and thread-local storage objects a DLL's C may need (spec 10.6). Only the names left undefined take its members, and `c_fltused.obj` keeps the start-up's out.

- [ ] **Step 4: The docs**
  - **Spec, a bullet after Task 1's:**
    > - Thread-local storage's parts, which a C `_Thread_local` or `__declspec(thread)` variable is reached through: `_tls_index`, and `_tls_used`, the thread-local storage directory, which the linker makes the program's. Its data runs from `_tls_start` (section `.tls`) to `_tls_end` (`.tls$ZZZ`), around the objects' own `.tls$` data. Its callbacks are those an object puts between `__xl_a` (`.CRT$XLA`) and `__xl_z` (`.CRT$XLZ`), which the system calls as the process and each thread start and end. The system gives each thread, the first and every one made later, its own copy of the variables, as they were when the program was linked, aligned as they ask. Only a program whose C uses thread-local storage, or names `_tls_used`, has the directory.
  - **Spec, a paragraph after the list:**
    > The stack protector's and thread-local storage's parts are objects of their own in `rig_runtime.lib`, which need nothing of the start-up. So a DLL linked by `lld-link /dll /noentry` with `rig_runtime.lib`, `ucrtbase.lib` and `kernel32.lib` takes them too, as the repository's tests link their C. Such a DLL defines `_fltused` itself (`int _fltused = 0x9875;`) when its C uses floating point, as those tests do: the runtime's is in the start-up's object, which names `main`, so taking it would stop the link with `undefined symbol: main`. Having no start-up to call `__security_init_cookie`, it has its cookie set by the system when it is loaded, through the load configuration. A library's DLL that a `#run` loads gets its thread-local storage and its cookie the same way (section 10.8).
  - **Spec `:6175`:**
    - after Task 1's "so C compiled with `/GS` links" add "and thread-local storage's, so C with `_Thread_local` variables does";
    - "Three things" becomes "Two things";
    - the `_tls_index` clause goes;
    - the wide specifiers' clause becomes "`__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib` and `__PLEASE_LINK_WITH_legacy_stdio_wide_specifiers.lib`, which C compiled with `_CRT_STDIO_ISO_WIDE_SPECIFIERS` or `_CRT_STDIO_LEGACY_WIDE_SPECIFIERS` asks for";
    - at the paragraph's end add:
      > One thing such C may have is never run: an initialiser it puts in a `.CRT$XI*` or `.CRT$XC*` section, as clang does for a function marked `__attribute__((constructor))`, which Visual Studio's start-up calls before `main`. Rig's start-up calls none (on Linux, glibc runs a program's initialisers).
  - **Spec `:6289`:** after "...and the compiler still dies of the crash." add:
    > A library's C whose stack cookie check fails ends the compiler at once, as it ends a program (section 10.6): status `0xC0000409`, and nothing more written. What the code printed before the call is kept, as the compiler's output is flushed before any call of a library's C, but the diagnostics found so far aren't printed. A library's thread-local storage works at compile time too: the system gives a DLL it loads its own, on each thread, as glibc does a `.so`'s.
  - **`site/features.md:62`:** Task 1's addition becomes "the stack protector, `/GS`, whose failed check ends the program at once, and thread-locals (`_Thread_local`)".
  - **`CONTRIBUTING.md:108`:**
    - `PATH KIND SOURCE.c [soname=NAME]` becomes `PATH KIND SOURCE.c [soname=NAME] [stack-protector]`, with one sentence for the word;
    - "dynamic into `PATH.dll`" gains "(linked with `rig_runtime.lib` too, for a DLL's stack protector and thread-local storage)".

- [ ] **Step 5: Run everything on Windows**
  - Expected:
    - `run-tests`: `0 failed`;
    - the case passes in both builds and interpreted, and `tls_callbacks_test` and `c_stack_cookie_test` pass.
  - **Mutation checks,** each made, built and run, then undone:
    - **`_tls_used`'s callbacks pointing at `__xl_a` itself, not `&__xl_a + 1`:** the null first entry ends the array, so `tls_callbacks_test` fails with `TLS callbacks: 0`.
    - **`_tls_end` moved into `.tls`, beside `_tls_start`:** the directory's data no longer covers the variables, so a new thread doesn't start at `5` and `7`, and the case fails. If it still passes, the reviewer finds out why before going on.
    - **`_load_config_used` removed** (Task 1's object): the case's `--dynamic` build and its interpreted run print `the stack cookie is set: no`.
  - `git status` shows only **Files**.

- [ ] **Step 6: Commit, push, Linux**
  ```bash
  git add runtime/windows_tls.c build.bat scripts/get_llvm.bat tests/runner.cpp tests/libraries/stack_protector_thread_locals CONTRIBUTING.md docs/rig-spec.md site/features.md
  git commit -m "Give linked C thread-local storage on Windows, and both to DLLs"
  git push
  ```
  Then run the Linux block. `tests/libraries/stack_protector_thread_locals` passes in both builds and interpreted.

- [ ] **Step 7: Release builds on both hosts** (`build.bat release`, `./build.sh release`), each with the three test commands: all pass.

## Settled by the maintainer

1. **The ISO/legacy wide specifiers and C initialisers stay out of #266** (option a). They are filed as #303, "Windows start-up doesn't run a linked C object's initialisers". This PR documents both gaps in spec 10.6, and the spec may name #303.

## Questions for the maintainer

None.
