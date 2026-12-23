# raylib on macOS Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `#import "raylib";` opens a window on Apple Silicon, linked statically or with `--dynamic raylib`, as on Windows and Linux.

**Architecture:** A new directive, `#system_framework "NAME"`, declares one of macOS's frameworks. It is an `Ast_Library` like `#system_library`, found as the SDK's stub `SDK/System/Library/Frameworks/NAME.framework/NAME.tbd`, so the link command, `#run`'s loading by install name and the rest of the library code serve it unchanged. `scripts/get_raylib.sh` builds raylib 6.2 for macOS, and the raylib module declares the five frameworks raylib calls and loads its own bindings file.

**Tech Stack:** C++ (unity build), LLVM 23.1.5's clang and `ld64.lld`, raylib 6.2 (GLFW on Cocoa, OpenGL), Apple's Command Line Tools.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, "raylib" in the list of parts; the language's spec, `docs/rig-spec.md` 7.6 and 10.11.

## Global Constraints

- macOS on arm64 only; the oldest macOS is `MACOS_OLDEST`, 14.0. Nothing changes for a Windows or Linux program.
- raylib 6.2, SHA-256 `df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee`, built by the pinned clang.
- Every test runs on every host it can: the library rules are tested with a made-up SDK directory on Windows and Linux too.
- No comment, message or commit names this plan, its tasks or the design. The specification, CONTRIBUTING and the module's README change with the code they describe. `site/` and the root README name macOS only once there is a macOS release.
- LF line endings. Pull request into `milestone/macos`.

## Measured before this plan

A throwaway build on an M1 Pro, macOS 26.6, with the pinned clang and `ld64.lld`:

- raylib's static library links only with `Cocoa`, `IOKit` **and `QuartzCore`** (GLFW's `CAMetalLayer`), which the design's list lacks. raylib's Makefile also names `CoreVideo` and `OpenGL`. All five are declared.
- Linking a framework by its stub's path gives the same program as `-framework NAME`: the same load commands, byte for byte in `otool -L`.
- `dlopen` of a framework stub's install name works, though no such file is on disk, so a `#run` can call a framework.
- A dynamic library's install name must be `@rpath/FILE`, FILE its own file name (`choose_linking` refuses another): `@rpath/libraylib.dylib`, not upstream's `@rpath/libraylib.620.dylib`.
- A hidden 64 by 64 window opens and all of `window.rig`'s pixels are right, also over SSH, provided the same user is logged in at the screen **and the display is awake**. GLFW skips a sleeping display: `Failed to get primary monitor`. `caffeinate -u -t SECONDS` wakes it; a locked screen is no obstacle.
- The renderer is the Mac's own (`Apple M1 Pro`, OpenGL 4.1). There is no llvmpipe on macOS.

## Review Focus

1. **`#system_framework` outside an `#if OS == .MACOS`**, built on Windows or Linux: one clear error at the declaration, not a missing file or a linker error. (Task 1)
2. **A misspelt framework, or a Mac without the Command Line Tools:** the message names the stub looked for, or how to install the tools, as `#system_library`'s does. (Task 2)
3. **A `#run` that calls a framework's function**, and `rig check` of such a program. (Task 2)
4. **A `--dynamic raylib` program moved, with its `libraylib.dylib`, and started from another directory** still finds it. (Task 4)
5. **A Mac whose display sleeps, or with nobody logged in:** the window test is a SKIP that says why and what to do, never a hang or a puzzling failure; with `RIG_RAYLIB_TESTS=required` it fails with the same reason. (Task 4)

---

### Task 1: The `#system_framework` directive

**Files:**
- Modify: `src/parser.cpp` (`is_library_directive`, `library_example`, `error_misplaced_library`, `parse_library`, the grammar comments), `src/parser.h`, `src/ast.h` (`Ast_Library`), `src/ast.cpp` (the dump), `src/checker.cpp` (`check_library`), `src/lsp_completion.h`, `src/lsp_completion.cpp` (`LSP_DIRECTIVES`)
- Modify: `editors/vscode/syntaxes/rig.tmLanguage.template.json`, `rig.tmLanguage.json` (made from it as the extension's README says), `editors/vscode/test/check.js`
- Modify: `docs/rig-spec.md` 2.7 (twenty-two directives), 2.13's and 4's tables naming `#system_library`, 7.6, Appendix A's `LibraryDecl`, the directives' table
- Test: `tests/unit/test_parser.cpp`, `tests/unit/test_checker.cpp`, `tests/errors/library_modifier`, `library_misplaced` (`.rig` and `.err`)

**Interfaces:**
- Produces: `Ast_Library.is_framework` (`bool`): `#system_framework`; **`is_system` is true with it**, so every place that treats a system library (never copied, always dynamic) serves a framework. `static const char *library_example(Token *directive)` in place of the `bool` one.

- [ ] **Step 1: Write the failing parser tests**

In `library_declarations`: `cocoa :: #system_framework "Cocoa";` dumps as `(system_framework cocoa "Cocoa")`. In `library_mistakes`, each at the token the matching `#system_library` case reports:

```
expected a string after #system_framework, as in cocoa :: #system_framework "Cocoa";
#system_framework takes no modifier: a framework is always linked dynamically
#system_framework can only be at the top level, as in cocoa :: #system_framework "Cocoa";
#system_framework needs a name, as in cocoa :: #system_framework "Cocoa";
```

- [ ] **Step 2: Write the failing checker tests**

`TEST(framework_string_checks)`, with `SYSTEM_MACOS`, positions as `library_string_checks`':

```
a framework's name can't be empty
a framework's name can't contain a zero byte
'Core/Video' can't be a framework's name: it has a slash
```

`TEST(framework_is_macoss)`: `check_loaded` of `cocoa :: #system_framework "Cocoa";\nmain :: () {}\n` is `""` with `SYSTEM_MACOS`, and with `SYSTEM_WINDOWS` and `SYSTEM_LINUX` each:

```
1:1: #system_framework declares a framework of macOS; put it in an #if OS == .MACOS
```

In an `#if OS == .MACOS { ... }` it is `""` with all three. A `#run` calling a procedure of a refused framework doesn't run (`had_errors`), as `a_run_reaching_a_failed_library_doesnt_run` checks for a library.

- [ ] **Step 3: Run them to see them fail**

Run: `bin/unit-tests library_` and `bin/unit-tests framework_`
Expected: FAIL, the directive unknown to the parser.

- [ ] **Step 4: Implement**

`check_library` decides the system as `OS` does: `file->system ? file->system : host_system()`. The system's mistake is said at the declaration's name and alone: the string isn't checked too, and a declaration the parser already refused gets no second mistake. So `tests/errors/library_misplaced` and `library_modifier` each gain a `#system_framework` line whose `.err` is the same on every host; `library_bad_name` gains none, since a framework's name is checked only when building for macOS, which the unit tests set.

- [ ] **Step 5: The editor's list and grammar**

`LSP_DIRECTIVES[22]`, `"#system_framework"` after `"#system_library"` (its test reads the list in spec 2.7). The grammar's `#(?:library|system_library)` becomes `#(?:library|system_library|system_framework)`, and `check.js` asserts `cocoa :: #system_framework "Cocoa";` as it asserts `gl`'s line.

- [ ] **Step 6: The specification**

2.7's bullet: `#system_framework`, after a name at the top level, which declares a framework of macOS by its name, `cocoa :: #system_framework "Cocoa";`, always linked dynamically (section 7.6). 7.6: the fourth form, its grammar `( "#library" [ "," identifier ] | "#system_library" | "#system_framework" ) string_lit`, that it is an error when building for another system, and each message above.

- [ ] **Step 7: Run the tests**

Run: `bin/unit-tests library_`, `framework_`, `lsp_`, `bin/run-tests --only tests/errors/library`, and the extension's `check.js`
Expected: PASS on Windows and on the Mac.

- [ ] **Step 8: Commit** — `#system_framework declares a framework of macOS`

### Task 2: Finding, linking and calling a framework

**Files:**
- Modify: `src/library.h`, `src/library.cpp`, `src/driver.cpp` (`choose_linking`), `src/interp.cpp` (`interp_load_library`, `interp_no_run_file`), `src/ir.h` (`Ir_Library`), `src/lower.cpp` (`lower_library_index`), `docs/rig-spec.md` 7.6, 10.6, 10.8
- Create: `tests/run/system_framework.rig`, `.out`, `.build.out`
- Test: `tests/unit/test_library.cpp`, `test_driver.cpp`, `test_interp.cpp`, `test_link.cpp`

**Interfaces:**
- Consumes: `Ast_Library.is_framework`.
- Produces: `void system_framework_find(Arena *a, const Library_Host *host, String name, Library_Files *files);` and `Ir_Library.is_framework`. `files->dynamic_file` is the stub, `run_file` its `tbd_install_name`, and `looked` holds one entry, the stub's whole path, so messages use it without a directory after it.

- [ ] **Step 1: Write the failing tests**

- `TEST(system_framework_find_takes_the_sdks_tbd)`, as the `#system_library` one: nothing there gives an empty `dynamic_file` and `looked[0]` = `SDK/System/Library/Frameworks/Cocoa.framework/Cocoa.tbd`; with the stub written there, `dynamic_file` is it, and `run_file` is `/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa` from its `install-name`.
- `TEST(choose_linking_macos_framework)`: a program's framework is one `Link_Library`, `dynamic` and `system` true, `copy_as` empty. One not there, and one without an SDK:

```
there's no system framework 'Coco' (looked for SDK/System/Library/Frameworks/Coco.framework/Coco.tbd)
there's no system framework 'Cocoa': rig needs Apple's Command Line Tools to link on macOS; ...
```

- `macos_link_command_libraries` gains a framework's stub between the others, by its path, with no `-framework`.
- `test_interp.cpp`, on macOS: a framework that isn't there, `#run can't call 'f': coco has no dynamic library here (looked for SDK/System/Library/Frameworks/Coco.framework/Coco.tbd)`.
- `tests/run/system_framework.rig`: on macOS, `CoreGraphics`' `CGColorSpaceCreateDeviceRGB :: () -> *void` and `CGColorSpaceGetNumberOfComponents :: (space: *void) -> u64`, called in `main`, in a constant's `#run` and in a top-level `#run`; elsewhere a Rig procedure giving 3. Prints `components of RGB: 3` and `while compiling: 3`; `.build.out` holds the top-level `#run`'s line.

- [ ] **Step 2: Run them to see them fail**

Run: `bin/unit-tests framework`, `bin/run-tests --only tests/run/system_framework`
Expected: FAIL: no such function, and on the Mac no such library.

- [ ] **Step 3: Implement**

`lower_library_index` compares `is_framework` too: `#system_library "z"` and `#system_framework "z"` are two libraries. `system_framework_find` is only ever asked under macOS's rules; under others it finds nothing.

- [ ] **Step 4: The specification**

7.6 and 10.6: where the stub is, that a framework is linked by it, the two messages; 10.8: a `#run` loads the file the stub's install name names.

- [ ] **Step 5: Run the tests**

Run: `bin/unit-tests` whole on both; `bin/run-tests --only library`, `--only framework`
Expected: PASS on Windows and on the Mac.

- [ ] **Step 6: Commit** — `Link macOS's frameworks, and call them in a #run`

### Task 3: raylib's libraries and bindings for macOS

**Files:**
- Modify: `scripts/get_raylib.sh`, `modules/raylib/module.rig`, `modules/raylib/README.md`, `modules/raylib/raylib.options` (its comment), `.gitignore` (`/libraylib.dylib`), `third_party/README.md`, `CONTRIBUTING.md` (raylib's paragraph)
- Create: `modules/raylib/raylib_macos.rig`
- Modify: `tests/runner.cpp` (`add_raylib_tests`, `raylib_scope_test`)

**Interfaces:**
- Consumes: `#system_framework`.
- Produces: `modules/raylib/lib/libraylib.a` and `libraylib.dylib` (install name `@rpath/libraylib.dylib`, oldest macOS 14.0) on macOS.

- [ ] **Step 1: Write the failing tests**

`modules/raylib/raylib_macos.rig is what rig bindings writes`, on every host, target `arm64-apple-macos14.0`. `raylib_scope_test` names `Cocoa` on macOS.

- [ ] **Step 2: Run them to see them fail**

Run: `bin/run-tests --only raylib`
Expected: FAIL, `modules/raylib/raylib_macos.rig` missing.

- [ ] **Step 3: The bindings and the module**

Write the file with the README's command, `rig bindings raylib.h -o raylib_macos.rig --library raylib --options raylib.options -- -nostdlibinc --target=arm64-apple-macos14.0`. In `module.rig`, `else #if OS == .MACOS` loads it, and after `#scope_module` declares:

```rig
Cocoa      :: #system_framework "Cocoa";
IOKit      :: #system_framework "IOKit";
QuartzCore :: #system_framework "QuartzCore";
CoreVideo  :: #system_framework "CoreVideo";
OpenGL     :: #system_framework "OpenGL";
```

- [ ] **Step 4: The script on macOS**

By `uname -s`, as `get_llvm.sh`; the Linux path's commands don't change. On macOS:

- `LLVM` is `RIG_LLVM_DIR` or `deps/llvm-macos`; the linker is `ld64.lld`; the SDK is `xcrun --show-sdk-path`, and without it the script stops before the download, saying to run `xcode-select --install`. `shasum -a 256` checks the archive.
- Flags: the Linux ones without `-D_GLFW_X11`, with `-isysroot SDK --target=arm64-apple-macos14.0`. `rglfw.c` is compiled as `-x objective-c -std=gnu99`.
- The static library: `ZERO_AR_DATE=1 xcrun ar rcs`, whose members then carry no dates.
- The dynamic one: `ld64.lld -dylib -arch arm64 -platform_version macos 14.0 SDK_VERSION -syslibroot SDK -install_name @rpath/libraylib.dylib`, the seven objects, the five frameworks, `-lSystem`.

- [ ] **Step 5: Run the script and the tests**

Run on the Mac: `scripts/get_raylib.sh` twice, then `git status --short modules` and `bin/run-tests --only raylib`
Expected: both libraries, the `.a` the same bytes both times, nothing in `git status` (raylib.h and LICENSE as committed), the bindings and scope tests PASS. On Linux the script's output is unchanged (CI builds it when its key changes). On Windows the bindings test passes.

- [ ] **Step 6: The words**

The module's README, `third_party/README.md` and CONTRIBUTING say what is built on macOS and what it needs (the Command Line Tools), the third bindings file and its command, and the frameworks.

- [ ] **Step 7: Commit** — `raylib for macOS: its libraries, bindings and frameworks`

### Task 4: raylib's programs on macOS

**Files:**
- Modify: `tests/runner.cpp` (`RAYLIB_FILES`, `RAYLIB_COPIED`, `raylib_unavailable`, `display_unavailable`, `raylib_library_test`, `raylib_program_links_test`, `raylib_variables_set`, the header comment), `tests/raylib/window.rig`, `.github/workflows/ci.yml` (the `macos` job), `docs/rig-spec.md` 10.11, `modules/raylib/README.md`, `CONTRIBUTING.md` (tests/raylib, the software OpenGL)
- Create: `tests/raylib/colors.lldb`, `tests/raylib/colors.lldb.expect`

**Interfaces:**
- Consumes: the libraries and module of Task 3.
- Produces: `static bool macho_libraries(Arena *a, String path, String *install_name, Array<String> *names, String *why)` in the runner, from `/usr/bin/otool -D` and `-L`.

- [ ] **Step 1: Make the runner expect macOS's libraries**

- `RAYLIB_FILES` = `libraylib.dylib`, `libraylib.a`; `RAYLIB_COPIED` = `libraylib.dylib`.
- `raylib_library_test`: the install name is `@rpath/libraylib.dylib`, and every library it needs is under `/System/Library/Frameworks/` or `/usr/lib/`, the five among them. The rest aren't listed: an SDK decides which frameworks Cocoa brings.
- `raylib_program_links_test`: the dynamic program needs `@rpath/libraylib.dylib`, the static one no `libraylib`, and both need the Cocoa and OpenGL frameworks.
- For the dynamic build on macOS, the program and its `libraylib.dylib` are also copied to another directory and run from `/`: the same output.

- [ ] **Step 2: Say why a window can't open**

`display_unavailable` on macOS loads CoreGraphics by its install name with `dlopen` (the runner links only libSystem), and asks `CGGetOnlineDisplayList` and `CGDisplayIsAsleep`:

```
there's no display here: a window needs a user logged in at the Mac's screen
every display is asleep; wake one, as with caffeinate -u -t 600, and run the tests again
```

Its own check, as `mesa_unavailable`'s: the function that turns a list of displays' states into the reason takes the list, so no display, one asleep, one awake, and one of each are tested on every Mac.

- [ ] **Step 3: Run the raylib programs to see them fail**

Run on the Mac, `caffeinate -u -t 120 &` first: `RIG_RAYLIB_TESTS=required RIG_DEBUGGER_TESTS=required bin/run-tests --only tests/raylib`
Expected: `colors` fails for want of `colors.lldb`; `window` fails with `OpenGL's renderer is Apple ..., not Mesa's llvmpipe`.

- [ ] **Step 4: The programs**

`window.rig` requires llvmpipe only when `OS != .MACOS`; its comment says macOS has no software OpenGL to choose, so there the pixels alone are the test. `colors.lldb` does what `colors.gdb` does: stop at the same line, show `blue` and `green`, and the backtrace.

- [ ] **Step 5: Run them again, and with the display asleep**

Expected: PASS with it awake; with it asleep (`pmset displaysleepnow` isn't used: wait for it, or run before waking), `window` is a SKIP with the second message, and fails with it under `RIG_RAYLIB_TESTS=required`.

- [ ] **Step 6: CI**

The `macos` job caches `modules/raylib/lib` under a key of `scripts/get_raylib.sh` and `scripts/get_llvm.sh`, runs the script on a miss, and sets `RIG_RAYLIB_TESTS: required`. The job's comment no longer says raylib isn't required. If the hosted runner has no display or no OpenGL 3.3, `window` alone is left as a SKIP there, `colors` required, and the pull request says so.

- [ ] **Step 7: The specification and guides**

10.11: the libraries, the frameworks, `raylib_macos.rig` and `GetFileModTime` (`s64`), **Running a window** on macOS (OpenGL is the system's, deprecated by Apple but there; sound is Core Audio's; nothing to install). CONTRIBUTING: the tests on macOS, waking the display over SSH.

- [ ] **Step 8: Run everything**

Run: both whole suites on Windows and on the Mac, raylib and the debugger required on the Mac with the display awake.
Expected: PASS, no `tests/macos-pending` line added.

- [ ] **Step 9: Commit** — `raylib's programs run on macOS`

## Not in this part

- Packing raylib's macOS libraries into a release archive: the release part.
- Third-party frameworks, a framework inside another, and weak linking.
- Metal: raylib 6.2 draws with OpenGL on macOS.
