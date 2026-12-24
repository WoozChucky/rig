# A linked C object's initialisers run on Windows (issue #303) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On Windows, the C objects a Rig program links have their initialisers run before `main` and their destructors run at exit, as on Linux. C compiled with `_CRT_STDIO_ISO_WIDE_SPECIFIERS` or `_CRT_STDIO_LEGACY_WIDE_SPECIFIERS` links and prints as Visual Studio's does.

**Architecture:** `mainCRTStartup` (`runtime/windows.c`) bounds the `.CRT$XI*`, `.CRT$XC*` and `.CRT$XT*` arrays with six null pointers of its own. It calls `ucrtbase.dll`'s `_initterm_e` and `_initterm` right before `main`, inside the exception filter. The destructors are one exit handler, registered first so that it runs last. A new file, `runtime/windows_wide.c`, gives `rig_runtime.lib` two objects, one for each of the two `__PLEASE_LINK_WITH_*` symbols. A program takes one only when its C asks for it.

**Tech Stack:** C17, freestanding (`runtime/`), `build.bat`, `tests/runner.cpp`.

**Spec:** `docs/rig-spec.md` 10.6.

**Prototype:** the whole change, tests and documents included, was built against main at 1dde4547. It isn't in the repository.

## Global Constraints

- A program with no C keeps its behaviour, its two DLLs, and its size but for 1 KB at most, measured on Fact 16's programs.
- No new test needs Visual Studio or a Windows SDK header. (`sdk_stdio_test`, which is there today, includes `stdio.h`.)
- Linux's and macOS's runtime and link line don't change, nor does Windows' link line.
- `build.bat` and `scripts/get_llvm.bat` keep their CRLF line ends.
- Comments are full sentences, wrapped like their neighbours.

## Facts (main at 1dde4547)

"VS" is a program linked by Visual Studio 14.52's own libraries, `/MD` (the C runtime's DLL) unless it says `/MT`. Each case was compiled, linked both ways, and run.

1. **Today nothing runs.** A constructor, a `.CRT$XIU` initialiser and a destructor are all skipped, with no message. Both wide specifier macros stop the link with `undefined symbol: __PLEASE_LINK_WITH_...`.
2. **Where compilers put them** (`llvm-readobj --sections`, at `-O0` and `-O2`). All are read-only and 8 bytes a pointer.

   | Written | Section |
   |---|---|
   | `constructor` | `.CRT$XCU` |
   | `constructor(101)`, `(300)`, `(65534)` | `.CRT$XCA00101`, `.CRT$XCC00300`, `.CRT$XCT65534` |
   | `destructor`, `destructor(101)` | `.CRT$XTX`, `.CRT$XTA00101` |
   | a C++ file's static constructors, clang and `cl.exe` | `.CRT$XCU` (`.CRT$XCL` with `init_seg(lib)`) |

3. **What Microsoft documents.** *CRT initialization*: the start-up initialises the C runtime, then calls the global initialisers, then `main`. The linker sorts `.CRT`'s parts by name, between `__xc_a` in `.CRT$XCA` and `__xc_z` in `.CRT$XCZ`. *_initterm, _initterm_e*: both skip null entries, and `_initterm_e` gives a failing function's non-zero result.
4. **What VS's start-up does**, seen from an initialiser:
   - `__argc`, `__argv` and `getenv` work in a `.CRT$XI*` initialiser, so the arguments and the environment come first.
   - One that returns 7: status 255. What it printed is kept. Its `atexit` handler doesn't run, nor does any constructor.
   - One that calls `exit(3)`: its handler runs, status 3.
   - One that faults: status `0xC0000005`, or the handler C's `signal` installed is called, so the filter is around it.
5. **VS doesn't run a destructor** with `/MD`. With `/MT` it does, but too late for C's streams: one that calls `WriteFile` worked, one that calls `puts` crashed the program.
6. **Linux** (glibc, gcc and the pinned clang): `ctor101`, `ctor65534`, `ctor`, `main`, then the exit handlers, then the destructors, the last first and `destructor(101)` last.
7. **The prototype and Linux agree** line for line and in status on one C file linked into a Rig program on both: the plain run; `exit(3)` in a constructor (the handler and the destructors run, status 3); a fault in a constructor and in a destructor, with a `SIGSEGV` handler that calls `exit(4)`; `exit(6)` in a destructor (the destructors left don't run, status 6). With no handler both die of the fault.
8. **The printf and scanf options** are 36 and 2 after the start-up sets them. VS's ISO library clears bits 4 and 2 from `.CRT$XIC` (32 and 0 after). Its legacy library sets the same bits the start-up has set. Both carry `/FAILIFMISMATCH:"_CRT_STDIO_ISO_WIDE_SPECIFIERS=1"` or `=0`, so a program with both doesn't link (`LNK2038`).
9. **The real header against the prototype.** C including the SDK's `stdio.h` and `wchar.h`, with neither macro, with each, at `-O0` and `-O2`: `swprintf`, `swscanf`, `printf` and the options' values are VS's, line for line, from a constructor and from `main`. With ISO, Rig's own `wprintf` reads `%s` as narrow text too.
10. **C++**, compiled by clang with `-fno-threadsafe-statics` and by `cl.exe` with `/Zc:threadSafeInit-`: static constructors run in the file's order before `main`, and the destructors, registered with `atexit`, in the opposite order at exit, as in VS. A function's `static` object with a constructor doesn't link by default, as before (`undefined symbol: _Init_thread_header`).
11. **The linker.** `lld-link` puts every `.CRT` part in one `.CRT` section, sorted, a writable one's too. `link.exe` keeps a writable part apart (`LNK4078`) and VS then never runs it; Rig does. With `/OPT:REF`, `/OPT:REF,ICF` and `/OPT:NOREF`, and C compiled with `-ffunction-sections -fdata-sections`, every initialiser runs. `windows_tls.c`'s `.CRT$XL*` sorts apart from the new parts, and the existing TLS tests pass.
12. **Ways to link**, each with and without `--optimize`: `rig build --link` of `.obj` and `.lib` files, a `#library`'s static file, and `rig test`, which runs a constructor once for the run. The order is the link line's. A static library's member that nothing uses isn't linked, so its constructor doesn't run, as on Linux.
13. **DLLs.** One that clang links with VS's libraries, `/MD` or `/MT`, has VS's start-up: its constructor runs when a `#run` loads it and again in the program, on main and with the prototype. One linked `/dll /noentry` with `rig_runtime.lib` has no start-up and runs none, on both. On Linux a `.so`'s constructor runs in both places.
14. **Rig's globals are data.** Their values are in the object's `.data`. Their symbols and the procedures' are local, `main` aside, so C can't name them, and no Rig code runs before `main`.
15. **A Rig program does nothing at exit itself:** nothing in `modules` or in the code Rig generates calls `atexit`. (The compiler itself registers one, in `src/diag.cpp`; it isn't linked with Rig's runtime.) `main` returns to the start-up, which calls `exit`, as a failed runtime check does.
16. **Cost**, both compilers installed at paths of the same length:

    | Program | main | prototype |
    |---|---|---|
    | `print("Hello, world!\n")` | 248,320 | 248,832 |
    | the same, `--optimize` | 33,280 | 33,792 |
    | empty `main` | 34,304 | 34,816 |
    | the same, `--optimize` | 6,144 | 7,168 |

    The content grows by about 320 bytes: 176 of code, 76 of imports, 24 of unwind tables, 48 of markers. The file grows by the sections' padding to 512: the new `.CRT` section always takes 512, and `.text`, `.rdata` or `.pdata` 512 more when what is added crosses a boundary. So the figures shift with the program's path, which the file holds: at a longer one the four grew by 512, 1,024, 1,024 and 1,024. A program where two sections cross a boundary at once would grow by 1,536.

    The DLLs are the same two. Two names more are imported, `_initterm` and `_initterm_e`. A run takes about 7 ms before and after; the difference is noise.

## Decisions

1. **The initialisers come last before `main`**, after the cookie, the options, the app type, the arguments and the environment, as in VS (Fact 4). So the start-up can't undo what the ISO initialiser clears, and a constructor may use all of C's library.
2. **They run inside the exception filter**, as `main` does (Fact 4).
3. **A failing `.CRT$XI*` initialiser ends the program with `_exit(255)`**, as VS. Not `exit`, which would run the handlers. Not returning from the entry point, as VS does, which ends only the thread: when the initialiser had started another, VS's program ran on for 30 seconds and ended with status 0. The prototype's ended at once with 255.
4. **Destructors run, as on Linux** (Settled 1). `run_destructors` walks `.CRT$XT*` backwards, since that is glibc's order (Fact 6). It is registered with `_crt_atexit` before any initialiser runs, so it runs after every other handler and before the streams are flushed.
5. **The markers are static**, in the start-up's own object, which every program links. With `__xc_a` as an outside name, C that brings its own `__xc_a`, to work around this gap, would stop with `duplicate symbol`. It links on main, and still does.
6. **`windows.c` gets unwind tables** (`-fasynchronous-unwind-tables`). `run_destructors` calls C, and Windows' x64 ABI wants unwind information for such a function, since an exception in a destructor passes its frame. The prototype caught a fault without it as well, by luck of what the stack held.
7. **The two wide specifier objects carry the mismatch check**, as VS's do (Fact 8). Without it, a program with both would silently print the ISO way.
8. **A DLL needs no code** (Settled 2).

## Limits

- **C that worked around the gap runs its initialisers twice** when it defines its own markers and walks them: once by the start-up, once by itself (seen). With VS such C doesn't link (`duplicate symbol: __xc_a`).
- A DLL linked `/noentry` with `rig_runtime.lib` still runs none. When its C asks for the legacy symbol it now links, where it stopped before. The ISO object also names `__local_stdio_printf_options` and `__local_stdio_scanf_options`, so such a DLL links only when its own C defines both; otherwise the link takes the start-up's object and stops, as for any C that needs that object (spec 10.6, the DLL paragraph). Its options start at 0, so it reads `%s` the ISO way whichever it asked for.
- `.CRT$XP*`, VS's "pre-terminators", isn't walked. No compiler puts anything there.
- C++ that needs its runtime (exceptions, `_Init_thread_*`, constructors of thread-locals) doesn't link, as before.

## Review Focus

1. Nothing sets the options after `_initterm_e` (`wide_specifiers_test`, from `main`).
2. `_exit`, not `exit`, when an initialiser fails (`initialiser_ends_test`, "fail").
3. `run_destructors`' empty `__asm__`: the compiler sees two separate null constants and could drop the loads. The tests pass without it on clang 23.1.5, so only review guards it.
4. `windows_wide.c` declares its symbols with `__asm__("...lib")` names. They must be exactly the header's.
5. `build_c_link_program` and `c_link_program_prints` only moved, out of `#ifdef _WIN32`, and `.exe` became `EXE`.

---

### Task 1: The start-up runs initialisers and destructors

**Files:**
- Modify: `runtime/windows.c`, `build.bat`, `src/link.cpp` (a comment), `docs/rig-spec.md`, `site/features.md`
- Test: `tests/runner.cpp`

- [ ] **Step 1: Write the tests** in `tests/runner.cpp`. First move `build_c_link_program` and `c_link_program_prints` before the first `#ifdef _WIN32` that follows `link_for_rig_test_test`, with `EXE` for `.exe`. Add each test to `main`'s list, the file's header comment, and the list of users above `c_link_file`.
  - `initialisers_test`, on every system, "a C object's constructors run before main, and its destructors after the exit handlers": an object with a constructor that fills a table and a destructor, and a static library with both. Expected output:

```text
constructor one
constructor two
main: 42 7
exit handler
destructor two
destructor one
```

  - `initialiser_ends_test`, Windows, "a C object's initialiser that fails, exits or faults ends the program as C's start-up does", one program run five times. Its `.CRT$XIU` initialiser reads the case from `__argv`:

| Argument | Output, a line each | Status |
|---|---|---|
| `ok` | `first: ok`, `constructor 101`, `constructor`, `main`, `exit handler`, `destructor`, `destructor 101` | 0 |
| `fail` | `first: fail` | 255 |
| `exit` | `first: exit`, `exit handler`, `destructor`, `destructor 101` | 3 |
| `fault` | `first: fault`, `constructor 101`, `constructor`, `caught 11`, `exit handler`, `destructor`, `destructor 101` | 4 |
| `fault_at_exit` | `first: fault_at_exit`, `constructor 101`, `constructor`, `main`, `exit handler`, `destructor`, `caught 11` | 4 |

- [ ] **Step 2: Run them:** `bin/run-tests --only "constructors run"`, `bin/run-tests --only "initialiser that"`. On Windows both fail with main's runtime: `stdout line 1: expected "constructor one", got "main: 0 0"` and `ok line 1: expected "first: ok", got "main"`. On Linux the first passes.
- [ ] **Step 3: Change `runtime/windows.c`.** Declare the two functions with the Universal C Runtime's others:

```c
typedef int (*Fallible_Initialiser)(void);
typedef void (*Initialiser)(void);
int _initterm_e(const Fallible_Initialiser *first, const Fallible_Initialiser *last);
void _initterm(const Initialiser *first, const Initialiser *last);
```

  The markers and `run_destructors` go before the entry point. Their comments say what the sections are and who fills them, why the markers bound the arrays and are static, the destructors' order, and what the empty `__asm__` is for (Review Focus 3):

```c
#pragma section(".CRT$XIA", read)
#pragma section(".CRT$XIZ", read)
#pragma section(".CRT$XCA", read)
#pragma section(".CRT$XCZ", read)
#pragma section(".CRT$XTA", read)
#pragma section(".CRT$XTZ", read)
__declspec(allocate(".CRT$XIA")) static const Fallible_Initialiser fallible_initialisers_start = 0;
__declspec(allocate(".CRT$XIZ")) static const Fallible_Initialiser fallible_initialisers_end = 0;
__declspec(allocate(".CRT$XCA")) static const Initialiser initialisers_start = 0;
__declspec(allocate(".CRT$XCZ")) static const Initialiser initialisers_end = 0;
__declspec(allocate(".CRT$XTA")) static const Initialiser destructors_start = 0;
__declspec(allocate(".CRT$XTZ")) static const Initialiser destructors_end = 0;

#define INITIALISER_FAILED 255

static void run_destructors(void) {
    const Initialiser *first = &destructors_start;
    const Initialiser *next = &destructors_end;
    __asm__("" : "+r"(first), "+r"(next));
    while (next != first) {
        next--;
        if (*next) (*next)();
    }
}
```

  The start-up's end becomes:

```c
    if (_crt_atexit(run_destructors) != 0) __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    __try {
        if (_initterm_e(&fallible_initialisers_start, &fallible_initialisers_end) != 0) _exit(INITIALISER_FAILED);
        _initterm(&initialisers_start, &initialisers_end);
        exit(main(argc, argv));
    } __except (_seh_filter_exe(_exception_code(), _exception_info())) {
```

- [ ] **Step 4: Add `-fasynchronous-unwind-tables`** to `windows.c`'s line in `build.bat`, and say why in the comment above. The comments that say what the start-up does gain the initialisers: `windows.c`'s header and the one above `mainCRTStartup`, `build.bat`'s above the runtime, and `src/link.cpp`'s above the runtime's libraries.
- [ ] **Step 5: Build and run the two tests.** Expected: `PASS`, `1 passed, 0 failed` each.
- [ ] **Step 6: Edit the spec** (below, the parts marked Task 1) and `site/features.md`'s C interop entry: the C's constructors run before `main`, and its destructors as the program exits, on every system.
- [ ] **Step 7: Commit:** "Run a linked C object's initialisers on Windows (#303)" (54 characters).

### Task 2: The two wide specifier symbols

**Files:**
- Create: `runtime/windows_wide.c`
- Modify: `build.bat`, `scripts/get_llvm.bat` and `CONTRIBUTING.md` (each lists the runtime's files), `runtime/windows.c` (its header comment), `docs/rig-spec.md`
- Test: `tests/runner.cpp`

- [ ] **Step 1: Write `wide_specifiers_test`**, Windows, "C may choose what a wide format's %s is, for the whole program", with no header. Two C files hold only the header's directive, `#pragma comment(linker, "/include:__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib")` and the legacy one. A third gives `swprintf`'s `%s` bytes that are `a` as narrow text and `ab` as wide, and has `swscanf` read `ab`, from a constructor and from `main`.
  - ISO: `constructor: printf a, scanf narrow`, `main: printf a, scanf narrow`.
  - Legacy: `constructor: printf ab, scanf wide`, `main: printf ab, scanf wide`.
  - Both: the build fails, its stderr holding `/failifmismatch: mismatch detected for '_CRT_STDIO_ISO_WIDE_SPECIFIERS'`.
- [ ] **Step 2: Run it:** `bin/run-tests --only "wide format"`. Expected: fails with `iso: rig build exited with 1`, `undefined symbol: __PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib`.
- [ ] **Step 3: Write `runtime/windows_wide.c`**, compiled twice, with `RIG_WIDE_ISO` and `RIG_WIDE_LEGACY`, an `#error` with neither. The first is below, after its declarations of the two options functions and `windows.c`'s two `LEGACY_WIDE_SPECIFIERS` constants:

```c
#pragma comment(linker, "/failifmismatch:_CRT_STDIO_ISO_WIDE_SPECIFIERS=1")
const char iso_wide_specifiers __asm__("__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib") = 0;
static int use_iso_wide_specifiers(void) {
    *__local_stdio_printf_options() &= ~LEGACY_WIDE_SPECIFIERS;
    *__local_stdio_scanf_options() &= ~SCANF_LEGACY_WIDE_SPECIFIERS;
    return 0;
}
#pragma section(".CRT$XIC", read)
__declspec(allocate(".CRT$XIC")) __attribute__((used)) static int (*const initialiser)(void) = use_iso_wide_specifiers;
```

  The second is the directive with `=0` and the symbol alone.
- [ ] **Step 4: Compile both in `build.bat`** and add them to `rig_runtime.lib`. Name the file in the lists of the runtime's files (`build.bat`'s comment, `scripts/get_llvm.bat`, `CONTRIBUTING.md`, `windows.c`'s header), and edit the spec (below, the parts marked Task 2).
- [ ] **Step 5: Build and run the test.** Expected: `PASS`.
- [ ] **Step 6: Run both suites**, debug and release on Windows, debug on Linux.
- [ ] **Step 7: Commit:** "Link C that chooses a wide format's %s (#303)" (45 characters).

## The spec's text (10.6)

- **`mainCRTStartup`'s bullet** (Task 1): it runs the C objects' initialisers before `main`, inside the filter, and the destructors within `exit`.
- **A new bullet, the initialisers and destructors** (Task 1): the sections, the order, status 255, `exit` in one, when the destructors run, and that a static library's object must be used to be linked.
- **A new bullet, the two symbols** (Task 2): what each does, that the choice is the whole program's, and the mismatch error.
- **The DLL paragraph** (Task 1): nothing runs the initialisers of a DLL linked `/noentry`, and one built with Visual Studio's libraries has their start-up.
- **C built against the Windows SDK's headers:** the sentences saying an initialiser is never run go (Task 1). "Two things such C may ask for" becomes one, the POSIX names (Task 2).
- **The list of the runtime's files** (Task 2) gains `runtime/windows_wide.c`.

## Release note

Under **Fixed**, label `compiler`:

- On Windows, a linked C object's initialisers now run before `main`, as on Linux: functions marked `__attribute__((constructor))`, C++ static constructors, and pointers in `.CRT$XI*` and `.CRT$XC*`. Its `__attribute__((destructor))` functions run when the program exits. Before, they were silently skipped (#303). C that ran its own `.CRT` initialisers by hand should stop, or they run twice.
- C compiled with `_CRT_STDIO_ISO_WIDE_SPECIFIERS` or `_CRT_STDIO_LEGACY_WIDE_SPECIFIERS` links on Windows.

## Checked with the prototype

- **Suites:** Windows, debug and release each: 2223 unit tests, 1 skipped, and 3868 of `run-tests`, 5 skipped. Linux, debug: 2207 and 3839, 6 skipped. None failed. The skipped tests need raylib's libraries or the network, but for the unit test, which Windows never runs.
- **Mutations.** With the options set again after the initialisers, `wide_specifiers_test` fails. With `exit` for `_exit`, `initialiser_ends_test` fails ("fail"). Without `_crt_atexit(run_destructors)`, both initialiser tests fail.
- **Not tested:** macOS, whose start-up is the system's. `initialisers_test` runs there too, and its order is from knowledge of the system.

## Settled

1. **Destructors run too**, as on Linux, though the issue asks only for initialisers. Skipping them would leave a silent difference between the systems, the kind this issue is about. The cost is a third pair of markers and one exit handler in every program. Visual Studio's `/MD` start-up doesn't run them, so C that relied on that sees them run.
2. **`rig_runtime.lib` offers no start-up for DLLs.** A DLL built by a user's own tools has its start-up already, and works in a program and in a `#run` (Fact 13). Rig builds no DLLs, so only one linked by hand with `rig_runtime.lib` lacks it.
