# C libraries in modules: `#library` and `#system_library` Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A module, or a program, declares the C libraries it calls, `raylib :: #library "lib/raylib";` and `opengl :: #system_library "opengl32";`, and names them after `#foreign`. `rig build` finds each library's files for the host, links it statically when it can and dynamically when asked to (`--dynamic NAME|all|MODULE.NAME`) or when only a dynamic file exists, copies a dynamic library next to the executable, and on Windows makes the import libraries itself from the DLLs' export tables. A `#run` calls a library's functions by loading its dynamic file. `rig check` needs no library files.

**Architecture:**
- **A new declaration kind**, `Ast_Library` (`AST_LIBRARY`), parsed after `NAME ::` at the top level, declared in its scope like any name. The checker resolves `#foreign NAME` to it, or keeps `libc` as today (Task 1, Task 2).
- **One pure module, `src/library.cpp`**, compiled on both hosts: where a library's files are, the Linux system lookup, a DLL's export table, the `.def` text, an import library's detection and an ELF SONAME. Everything is unit-tested on either host (Task 3).
- **The driver** finds every declared library's files after checking (a build-only step), chooses static or dynamic, makes Windows import libraries in the build directory with `lld-link /lib /def:` (LLVM's COFF import-library writer, which is how `build.bat` makes `ucrtbase.lib` already), puts the libraries on the link line in declaration order, and copies the dynamic ones next to the executable. On Linux it links them by `-L DIR -l:FILE` and adds `-rpath $ORIGIN` (Task 4).
- **The interpreter** looks a library procedure up in its library's dynamic file, loaded once per process with `os_load_library` (`LoadLibraryExW` / `dlopen`), and fails at the call when there's none (Task 5).
- **Tests** get a new runner section, `tests/libraries/NAME/`. Each case is copied to `.build/tests/libraries/NAME/`, its C is built there by the pinned clang into static and dynamic libraries, then it's checked, built in several ways, run, interpreted and debugged (Tasks 4 to 6).

**Tech Stack:** C-style C++23 (`src/`, `tests/`), lld-link and ld.lld beside rig, the pinned clang for the tests' C, TextMate JSON for the VS Code grammar.

**Spec:** GitHub issue #257 (`gh issue view 257 </dev/null`). Its Decisions and "Done when" are binding. Also binding: section 8 of `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`, with its Scope, Non-goals, Anti-goals and "Settled after a builder's read". Section 10 says how raylib will use this: a static library and a dynamic one built by the pinned clang in `modules/raylib/lib/`, the system libraries declared under `#if OS == ...`, `rig build --dynamic raylib`, and a `#run` calling `ColorToHSV`. Read `docs/rig-spec.md` 2.7, 7.6, 10.1, 10.6, 10.7, 10.8 and Appendix A.

## Global Constraints

- **Base and order.** #253 (`rig.lock`, the cache, archives) has merged: `main` is at 1a81ad55. Branch `issue/257-library`, worktree `C:\dev\rig-wt\257` (Linux: `~/rig-wt/257`), from that `main`. This plan is the first commit, as `docs/superpowers/plans/2026-12-02-library-and-system-library.md`. The `file:line`s below were re-checked against 1a81ad55.
- **Shared with #253.** These files were touched by #253 too, and its additions are in place at 1a81ad55. Add to them:
  - `src/driver.cpp`: this plan changes `command_build`, `build_steps`, `emit_and_link` and `workspace_steps`. (#253's `command_get` and `command_fetch` are in `src/package.cpp`, dispatched from `main.cpp:67-72`; `driver.cpp` gained only a few lines.)
  - `src/main.cpp`'s usage (`main.cpp:7-11`): #253 added `rig get` and `rig fetch` after `rig check`. This plan lengthens the `rig build` line.
  - `src/all.cpp` and `tests/unit/unit.cpp`: both append files.
  - `src/os.h`, `os_windows.cpp` and `os_linux.cpp`: #253 added environment and file functions, and Windows' long paths (`to_wide_path`, `os_windows.cpp:49`). This plan adds `os_system_directory` only.
  - `tests/runner.cpp`: #253 added `RIG_CACHE`, `@CACHE@`, archives and its command cases. This plan adds the `tests/libraries` section and changes four usage expectations (`runner.cpp:3098, 3102`, the whole usage at `:3163`, and `:4426`).
  - `docs/rig-spec.md` 10.1: #253 added `rig get` and `rig fetch` to the usage and exit statuses, and a new 10.9 (`rig.lock`'s libraries, which are packages, not C libraries). This plan adds `--dynamic`.
  - `CONTRIBUTING.md`'s test list.
- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task changes it in the commit that changes the behaviour. That covers 2.7 (eighteen directives become twenty), 7.6, 9.3, 10.1, 10.6, 10.7, 10.8, Appendix A and Appendix B, which indexes the directives (`rig-spec.md:6248-6263`). The old design doc isn't touched.
  - Every user-visible change also goes in `site/features.md` (line 19, C interop) and at most one `README.md` line (line 87, Task 6).
  - The VS Code grammar learns `NAME :: #library`, `#library,dynamic` and `#system_library` (Task 1). `editors/vscode/package.json` and `vsix/extension.vsixmanifest` go from `0.14.0` to `0.15.0`. The generated grammar is rewritten with `RIG_BLESS=1 bin/unit-tests vscode_grammar`.
  - `CONTRIBUTING.md` describes `tests/libraries` (Task 4).
  - The code is study material. Every new function, struct field and rule gets a comment in its file's style: what it does, its edge cases and why. Comments this change makes wrong are fixed: `checker.h:1971-1973` ("#foreign's only library is libc"), `link.h:1-21`, `link.cpp`'s command-line comments, `interp.h:27-46` and `:174-181`, `os.h:371-386` ("For bin/unit-tests --interpret's --c-library"), and `driver.cpp:14-33`.
  - Messages are in the spec's style: one plain sentence, names quoted.
- **LLVM stays at 23.1.5.** No new LLVM library, header or tool. Import libraries are written by the `lld-link.exe` beside rig (Decision 6).
- **Tests:**
  - Programs that use `#library` are cases of `tests/libraries` (Task 4). A `#library` path is relative to its file, and tests never write into `tests/`.
  - `#system_library` programs that need no C of their own go in `tests/run`, so they're also interpreted and checked.
  - Parse and check errors go in `tests/errors`. Unit tests go in `test_parser.cpp`, `test_checker.cpp`, `test_link.cpp`, `test_ir.cpp`, `test_interp.cpp` and a new `test_library.cpp`.
  - Expected files use LF. Generate each one only once the behaviour is right, then read it line by line against this plan.
- **Both hosts, debug and release, for every commit.** Run Windows before the push and Linux right after. Debugger tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\257`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; .\bin\run-tests.exe
    node editors/vscode/test/check.js
    ```
  - **Linux** (WSL, worktree `~/rig-wt/257` tracking the branch; never `/mnt/c`). If the worktree doesn't exist, run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/257 issue/257-library` first. From Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    cd ~/rig-wt/257 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    $(ls -d ~/.vscode-server/bin/*/node | head -1) editors/vscode/test/check.js
    EOF
    ```
    `~/rig/bin` is stale: it has no `rig_runtime.o`. Always build in the worktree.
  - Before the final review, run `build.bat release` and `./build.sh release`, each followed by both test programs. Then run `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR at once. The body is `Fixes #257`, then `## Changed behaviour` (the release notes below, kept current by every task), then `## Limitations`. Labels: `enhancement`, `compiler`, `language` and `editor`. Milestone `6: Libraries`.
  - Push after each commit. When `main` moves, run `git merge origin/main`: a merge commit, never a rebase.
  - **Commits:** a summary line of at most 72 characters, in the imperative, then a blank line, an optional body, and nothing else. Commit as `Nuno Silva` with the personal address. Check `git config user.name` and `git config user.email` first, never the work address. Mention no assistant, no tool that wrote the code and no session anywhere: code, comments, tests, docs, commits or the PR. No `Co-Authored-By`, no trailers, no session links.
  - Each task gets an independent review before the next starts, and the whole branch gets one before the PR is marked ready. Every code and test finding is fixed, minor ones included. Doc polish never holds the PR: it becomes issues labelled `documentation`.
- **Release notes** (`## Changed behaviour`), extended by each task:
  - New: `NAME :: #library "PATH";`, `#library,dynamic` and `NAME :: #system_library "NAME";` declare C libraries, and `#foreign NAME` calls into them.
  - Changed: `#foreign` with a name that isn't a library is now `'kernel' isn't a library; declare one with #library or #system_library`. It used to be `unknown library 'kernel'; the only one so far is 'libc'`.
  - New: `rig build --dynamic NAME`, which may repeat and takes `all` or `MODULE.NAME`.
  - New: a dynamically linked library is copied next to the executable. On Linux such a program gets a `RUNPATH` of `$ORIGIN`.
  - New: on Windows, Rig makes the import libraries of the DLLs a program links, in `.build/`. Nothing of the Windows SDK is needed.
  - New: on Windows, a `PATH.lib` that is a DLL's import library (as Visual Studio writes beside a DLL) isn't taken for a static library: the library links dynamically, through the DLL, which is copied next to the executable.
  - New: `--dynamic NAME` naming a library declared only in an `#if` branch for another system is accepted, so one command line serves Windows and Linux.
  - New: a `#run` calls a library's functions through its dynamic library.
  - Changed: the `rig build` usage line gains `[--dynamic NAME]...`.

## Facts (verified at cd277c6c, line numbers re-checked at 1a81ad55)

Probe files are in the scratchpad's `probe257plan/` (Windows) and `~/rig-scratch/p257` (WSL). `C:\dev\rig` was only read, and its `bin\rig.exe` was run in the scratch directory.

1. **`#foreign` today.**
   - The parser reads `#foreign IDENT [STRING];` at `parser.cpp:2610-2626`, into `Ast_Proc.foreign_library` and `.library_pos` (`ast.h:277-278`).
   - The checker refuses anything but `libc` in `check_signature` (`checker.cpp:4180-4183`; `resolve_signature`, at `:4227`, calls it), with `unknown library 'NAME'; the only one so far is 'libc'`. That message is in `tests/errors/unknown_library.err`, `tests/errors/signature_after_body.err:4`, `test_checker.cpp:133` and `:1665`, and spec 7.6 (`rig-spec.md:3503`).
   - `checker.h:1971-1973` states the one-library rule.
2. **Declarations after `NAME ::`.** `parse_declaration` (`parser.cpp:3211-3247`) dispatches on what follows `::`. A named import, `J :: #import "x";`, is the precedent for a directive there (`:3245`, `parse_load(p, name)`, `:3040`). `ast_add_declaration` (`ast.cpp:1422-1429`) puts any other kind in `Ast_File.globals` (the loader adds a taken `#if` branch's declarations the same way, `load.cpp:996`), and `ast_declarations` (`ast.cpp:1277-1286`) merges procs and globals in source order, file by file in load order.
3. **A named import is the closest kind of declaration.**
   - `declared_name` is at `checker.cpp:5203-5213`, `put_top_level` at `:5220-5225`, `declare_top_level` at `:5358`, and `branch_declares` (a top-level `#if`'s names) at `:5645-5667`. `check_in_a_branch` (`:5706`) walks every branch of `Ast_File.ifs`, taken or not, with it.
   - `ast_visibility` is at `ast.cpp:214-224`, and `exported_name` (public names) at `ast.cpp:1372-1386`. A named import isn't in `exported_name`; a library must be added there.
   - A named import used as a value is reported at `check_expr.cpp:1282` and `:3851`, and as a type at `checker.cpp:439`.
   - `-Wall` warns about each `switch` on `Ast_Kind` that lacks the new kind, for example `check_generic.cpp:229`.
4. **Lowering ignores every global but `AST_VAR` and `AST_CONST`** (`lower.cpp:5978-5984`). So a library is never lowered and never shows in the debug information's constants. `declare_proc` (`lower.cpp:5593-5625`) makes a foreign `Ir_Proc`: `is_foreign` and `c_name` are at `ir.h:591-597`, and `Ir_Module` is at `ir.h:643-670`. `ir.cpp:588-610` prints a foreign proc. `ir_new_proc` (`ir.cpp:6-11`) takes the `Ir_Proc` from `arena_new`, zeroed memory with no constructor run, so a default member initializer (`= -1`) is never applied.
5. **The backend maps a few C names on Windows** (`ir_windows_c_name`, `ir.cpp:153`) for every foreign procedure (`llvm_backend.cpp:2248-2253`), so `time` becomes `_time64`. That mapping is about the C runtime, not a library's own `time`.
6. **The interpreter's C lookup** is `interp_c_function` (`interp.cpp:349-370`): the compiler's own table, then `os_find_c_function`, then each `--c-library` (`interp_add_c_library`, `:329-336`). A miss is `interp_not_in_c` (`:372-374`), used at `:540`, `:592` and `:1071`. `os_load_library` (`os.h:371-386`, `os_windows.cpp:1143-1176`, `os_linux.cpp:893-906`) already loads a library by path: `LoadLibraryExW(full, LOAD_WITH_ALTERED_SEARCH_PATH)` on Windows, and `dlopen(RTLD_NOW | RTLD_LOCAL)` on Linux.
7. **Linking.**
   - `link_command_windows` is at `link.cpp:94-142` and `link_command_linux` at `:145-184`. `OBJECTS...` holds the program's object and then the `--link` files.
   - `link_executable` is at `link_windows.cpp:8-20` and `link_linux.cpp:6-28`, and `run_linker` at `link.cpp:188`. Besides `emit_and_link`, the unit tests call `link_executable`: `tests/unit/helpers.cpp:515` and `test_link.cpp:786, 1942`. The command-line tests are `test_link.cpp:27` (`windows_link_command`) and `:66` (`linux_link_command`).
   - `emit_and_link` is at `driver.cpp:378-429`. The link is at `:418`, and the `--link` files are made absolute at `:416`. It gets the objects' directory, `.build` (`objects`), which it makes.
   - `build_steps` is at `:577-616`. Its build-program refusals are at `:585-601`, with `--link` at `:598`.
   - `command_build` is at `:672-745`, and its readable-file checks at `:736-743`. `command_check`'s refused options are at `:803-805`.
   - `program_name` (`driver.cpp:96`) is declared in no header: it isn't `static`, and the unit tests reach it because `tests/unit/unit.cpp` includes `src/all.cpp` (the unity build).
   - The usage is at `main.cpp:7-11`, and the runner checks it at `runner.cpp:3098, 3102` (the first line), `:3163` (the whole usage) and `:4426` (the first two lines).
8. **LLVM's COFF import-library writer** is `llvm::object::writeImportLibrary` in `llvm/Object/COFFImportFile.h` (23.1.5: `Error writeImportLibrary(StringRef ImportName, StringRef Path, ArrayRef<COFFShortExport> Exports, COFF::MachineTypes Machine, bool MinGW, ArrayRef<COFFShortExport> NativeExports = {})`).
   - Its code is in the pinned `LLVMObject.lib`, which rig's link line names through `llvm-config` (`build.bat:85`). `LLVMLibDriver.lib` and `LLVMDlltoolDriver.lib` call it.
   - But `scripts/get_llvm.bat:63` (and `get_llvm.sh`) keep only `include/llvm-c` and `include/llvm/Config`. Rig is written against LLVM's C API alone (`llvm_backend.cpp:8-15`). The C API exposes neither the writer nor a DLL's export table (`llvm-c/Object.h` has sections and symbols only).
   - `lld-link /lib /def:FILE.def`, the `lld-link.exe` already beside rig, runs the same writer. `build.bat:132-133` makes `ucrtbase.lib` and `kernel32.lib` that way.
9. **Import libraries from a DLL's exports work end to end** (Windows probe):
   - `greet.dll` was built from C by the pinned clang (`/dll /noentry /nodefaultlib`). `scripts/def_from_dll.ps1` gave `LIBRARY greet.dll`, `greet_counter DATA`, `greet_scale` and `greet_twice`. `lld-link /lib /nologo /machine:x64 /def:greet.def /out:greet_imp.lib` made the import library.
   - `bin\rig.exe build p.rig --link greet_imp.lib` linked, and with `greet.dll` beside it the program printed `42 3 6` (including a struct by value).
   - System DLLs: `.def`s of shlwapi (383 lines), user32 (1053, 2 DATA), opengl32 (371), gdi32 (998, 12 DATA), winmm (183) and shell32 (482). `lld-link /lib` takes about 37 ms for user32. A program calling `PathFindExtensionA` and `CharUpperA` through them printed `.txt HI`.
   - A `.def` with quoted names, `LIBRARY "my lib.dll"`, `"?f@@YAXXZ"` and `"DATA"` as an export name, is read correctly.
   - `lld-link /dll` also writes an import library `PATH.lib` beside the DLL unless given `/noimplib`, which it takes.
10. **cdb and gdb show a library's frames from its own symbols.**
    - **Windows:** `greet.dll` was built with `-g` and `/debug /pdb:lib/greet.pdb` and copied next to `p.exe`. `cdb -c "bp greet!greet_twice; g; k"` shows `greet!greet_twice [...\lib\greet.c @ 1]` over `p!main+0x87 [...\p.rig @ 7]`. The PDB is found by the path the DLL records.
    - **Linux:** `gdb -batch -ex 'break greet_twice' -ex run -ex bt` shows `#0 greet_twice (x=21) at greet.c:1` and `#1 ... in main () at main.c:3`.
11. **Linux shared libraries and ld.lld** (WSL Ubuntu 26.04, glibc 2.43, the pinned clang and ld.lld):
    - A `.so` without a SONAME, given by path, is recorded as `NEEDED [/home/.../lib/libgreet.so]`, the absolute path. Given as `-L DIR -l:libgreet.so`, it's recorded as `NEEDED [libgreet.so]`.
    - With a SONAME (`-soname libgreet.so.3`), it's recorded by that name either way.
    - `-rpath '$ORIGIN'` gives `RUNPATH [$ORIGIN]` (ld.lld's default is the new tags). A program with `libgreet.so` copied beside it, run from `/`, printed `42`.
    - `libm.so` is a GNU ld script (`GROUP ( /usr/lib/x86_64-linux-gnu/libm.so.6 AS_NEEDED (...libmvec.so.1) )`). ld.lld reads it, and the program needs `libm.so.6`. But `dlopen` of it fails with `invalid ELF header`, while `libm.so.6` and `libcrypt.so.1` load.
    - In `/usr/lib/x86_64-linux-gnu` (and `/lib/...`): `libGL.so.1`, `libGL.so.1.7.0`, `libX11.so.6`, `libX11.so.6.4.0`, `libcrypt.so`, `libcrypt.so.1`, `libdl.so.2`, `libm.so`, `libm.so.6`, `libpthread.so.0`, `librt.so.1`, `libz.so`, `libz.so.1` and `libz.so.1.3.1`. So `GL`, `X11`, `dl`, `pthread` and `rt` have no `libNAME.so` here and need `libNAME.so.N`.
12. **The runner already builds a test's C** (`runner.cpp:900-1105`): `find_clang` (`:904`), `c_compile_command` (`:936`, `-O2 -ffreestanding`, no `-g`), `c_library` (a DLL or `.so`, `:992`; its DLL is linked with `fltused_object`, `ucrtbase.lib` and `kernel32.lib`, and without `/noimplib`), `c_archive` (a static library: `lld-link /lib` on Windows, an ar written by hand on Linux, `:1064`), and `copy_tree` (`:1761`). `build_directory_test` (`:2143`) is the precedent for a case copied into `.build/tests/`. `debug_test` (`:6974`) runs cdb or gdb on a program. The unit tests' harness (`tests/unit/test.h`) has no skip: a test passes or fails.
13. **The VS Code grammar** colours `#foreign NAME`'s NAME as `entity.name.namespace.rig` (`rig.tmLanguage.template.json:135-146`), and a named import's name the same way (`:210-220`). `editors/vscode/test/check.js:801-1070` asserts scopes this way.

## Decisions this plan makes

Where the issue or design left a choice, this plan makes it. The Questions at the end are the ones that need the maintainer.

1. **A library is a declaration of its own kind,** `Ast_Library`, not a constant with a value. It's declared, scoped and made public as any top-level name: `#scope_file` and `#scope_module` apply, and a module's library is public by default, so a program that imports raylib may write `#foreign raylib` too. It isn't lowered, has no type, and isn't in the debug information.
2. **Where a library can be declared.** Only `NAME :: #library ...;` at a file's top level, or in a top-level `#if`'s branch, which raylib's `#if OS == ...` needs. Messages:
   - `#library` (or `#system_library`) where a value goes is `#library can only be at the top level, as in raylib :: #library "lib/raylib";`, at the `#`;
   - one starting a top-level declaration without a name is `#library needs a name, as in raylib :: #library "lib/raylib";`;
   - a missing string is `expected a string after #library, as in raylib :: #library "lib/raylib";` (`#system_library`'s example is `opengl :: #system_library "opengl32";`);
   - `#library,` followed by any word but `dynamic` is `unknown #library modifier 'static'; the one there is is 'dynamic'`, as `cast,` says;
   - `#system_library,dynamic` is `#system_library takes no modifier: a system library is always linked dynamically`.
3. **`#foreign NAME`.** `libc` is never looked up: it's always the C runtime, as today. Any other name is looked up from the procedure's place as a value's name is (so `#scope_file`, module scopes and `#if` branches apply). Anything but a library, or nothing, is the issue's `'NAME' isn't a library; declare one with #library or #system_library`, at the name. A library named `libc` is refused at its name: `'libc' is the C library's name; a library needs another`. A library's name used anywhere else, as a value or a type, is `'raylib' is a library; it's named only after #foreign, as in InitWindow :: () #foreign raylib;`.
4. **The string's checks**, in the checker, so `rig check` says them:
   - an empty one is `a library's path can't be empty` (`a system library's name can't be empty`);
   - a `#system_library` name holding `/` or `\` is `'GL/x' can't be a system library's name: it has a slash`.

   Otherwise any path is taken, absolute ones included. `PATH` is joined to the declaring file's path as a `#load`'s is (`load_path`), and messages show that path.
5. **Finding the files, only in `rig build`**, once the program has checked with no errors and before its top-level `#run`s run. Every library declared in a taken branch is looked for, used or not, since its static file may serve `#foreign libc` procedures and its system needs. `rig check` and interpret mode never look. A library that isn't found is a diagnostic at its string, and stops the build (status 1):
   - Windows: `there's no library 'lib/raylib' (looked for lib/raylib.lib and lib/raylib.dll)`;
   - Linux: `... (looked for lib/libraylib.a and lib/libraylib.so)`;
   - `#library,dynamic` with only a static file: `there's no dynamic library 'lib/raylib' (looked for lib/raylib.dll); #library,dynamic links only a dynamic one`;
   - Windows, a `PATH.lib` that is an import library (`is_import_library`, Settled 1) with no `PATH.dll`: `there's no library 'lib/raylib': lib/raylib.lib is an import library, and lib/raylib.dll isn't there`. With the DLL beside it, the library is a DLL alone: dynamic, through the import library Rig makes from the DLL (Decision 6, so the program imports the very `STEM.dll` that is copied), never through the user's;
   - Windows system: `there's no system library 'opengl33' (looked for C:\WINDOWS\system32\opengl33.dll)`;
   - Linux system: `there's no system library 'GLX' (looked for libGLX.so and libGLX.so.N in /usr/lib/x86_64-linux-gnu, /usr/lib64, /usr/lib, /lib/x86_64-linux-gnu and /lib64)`.

   The paths are as messages name the declaring file: relative for the main file's directory, absolute for a module's.
6. **Windows import libraries: Rig reads the export table itself and runs `lld-link /lib /def:`.** That uses LLVM's COFF import-library writer and nothing of the SDK (Fact 8), with no new LLVM headers or libraries.
   - The reader is `def_from_dll.ps1`'s rules in C++ (`dll_exports`). Data exports (in a section that isn't executable) are `DATA`, forwarded ones are code, and ordinal-only exports are left out. A file that isn't a 64-bit x64 PE DLL is an error naming it.
   - Every name is quoted in the `.def`.
   - Each import library is `OBJECTS/imports/K-STEM.lib`, beside its `.def`. `OBJECTS` is the build's `.build` directory, `K` the library's place on the link line and `STEM` the DLL's name without `.dll`.
   - A `.def` whose text is what's on disk already, with its `.lib` present, isn't written again, so a rebuild doesn't rerun `lld-link /lib` for each system DLL.
   - The in-process call would mean keeping LLVM's C++ headers (`get_llvm.*` would extract `include/llvm/`), a C++ TU against them inside the unity build, and every developer and CI cache downloading LLVM again, for about 37 ms saved per DLL.
7. **Static or dynamic, as the issue says,** with `--dynamic`:
   - `NAME` matches each library of that name in any scope. Two or more scopes declaring one is `rig: error: --dynamic shared names libraries of two modules, a and b; write --dynamic a.shared or --dynamic b.shared`. `program` names the program's own scope.
   - A word that names no library of the program is `rig: error: --dynamic rayblib names no library of the program` (a typo). Unless a `#library` or `#system_library` of that name (or `MODULE.NAME`) is declared in some top-level `#if` branch of the files read, taken or not, for any OS (Settled 3): then the word is accepted and changes nothing here, so a library declared for one system can be named on a command line shared by Windows and Linux. The branches are walked as `check_in_a_branch` walks them (`Ast_File.ifs`, `branch_declares`'s nesting). A file only a branch not taken would load isn't read, so its libraries are unknown.
   - A library asked for dynamically with no dynamic file is `rig: error: --dynamic greet: greet has no dynamic library (looked for lib/greet.dll)`.
   - The same word twice, or `all` beside other words, is no mistake (the option repeats, as `--link` does): each library asked for is dynamic, once.
   - These three have status 1, said alone after the program has checked.
   - `--dynamic` with no name, or an empty one, or given to `rig check`, is the usage, status 2. Given to a build program it's `rig: error: --dynamic can't be used with a build program, for now`, status 2, in the order after `--link`.
   - A system library is always dynamic, so `--dynamic` on one changes nothing.
8. **The link line.** The libraries go right after `OBJECTS...` (the program's object and the `--link` files), in declaration order, file by file in load order (`ast_declarations`' order), each file once (by absolute path).
   - **Windows:** a static `.lib`, or the import library Rig made.
   - **Linux:** a static `.a` by path; a dynamic one as `-L DIR -l:FILE`, so `NEEDED` is its SONAME or its file name and never its path (Fact 11); a system one by path, as `libc.so.6` is.
   - **Linux:** `-rpath $ORIGIN` only when a library is copied. A program with none keeps today's link line, since a `RUNPATH` of `$ORIGIN` would let a `libc.so.6` beside any Rig program be loaded first.
9. **Copying.** After a successful link, each dynamic, non-system library's file is copied next to the executable. On Windows it's copied as `STEM.dll`. On Linux it's copied as its SONAME when it has one, else its file name. The copy is skipped when source and target are the same file (`os_file_id`). Two libraries that would be copied to one name with different files are an error before linking: `rig: error: two libraries would be copied beside the program as 'libgreet.so': A and B`. A copy that fails is `rig: error: cannot copy 'A' to 'B': MESSAGE`, status 1. The copies use `os_read_file` and `os_write_file`.
10. **Linux system libraries:** each of spec 10.6's directories in order. The first holding `libNAME.so`, or else any `libNAME.so.N` (N one or more digits, the highest number), is the one. That's the soname form `ldconfig` makes, so `libGL.so.1` is taken and `libGL.so.1.7.0` isn't. **For a `#run`,** a `libNAME.so` that isn't an ELF file (a linker script, as `libm.so` is) gives way to the highest `libNAME.so.N` in its directory.
11. **`#run`.** A library procedure is looked up only in its library's dynamic file: `#system_library`'s file, or `#library`'s `PATH.dll` / `libBASE.so` (`--dynamic` makes no difference at compile time). The library is loaded once per process, by absolute path, and never unloaded. Messages, at the call as `'NAME' isn't in the C library at compile time` is:
    - `#run can't call 'InitWindow': raylib has no dynamic library here (looked for lib/raylib.dll)` (the issue's), also when neither file exists;
    - `#run can't call 'InitWindow': raylib's dynamic library lib/raylib.dll can't be loaded: REASON`;
    - `'InitWindow' isn't in raylib's dynamic library lib/raylib.dll`.

    They hold for expression `#run`s in `rig check`, for `#modify` blocks, and in interpret mode. `libc` procedures are found as today. `--c-library` stays for tests.
12. **The Windows C-name mapping** (`ir_windows_c_name`) applies only to `libc` procedures. A library's own `time` is its `time`.
13. **Tests of libraries live in `tests/libraries/NAME/`** (Task 4 defines the case format). Their C is built by the pinned clang with `-g`, so the debugger cases need nothing more.

## Review Focus

1. **The library file next to the program is the one linked, and it's found from anywhere.** A dynamic library with a SONAME (Linux), one without, a path with spaces, `-o` into another directory, `-o` into the library's own directory (no copy onto itself), and the program run from another working directory with nothing on `PATH` or `LD_LIBRARY_PATH`. Expected: it runs. Tests: Task 4's `soname` and `module_library` cases (run from the repository root), and `copied_name_clash`.
2. **A malformed or unexpected DLL never crashes rig.** A truncated file, a 32-bit DLL, an export table pointing past the file's end, an ordinal-only export, a forwarded export, a data export, and a name with `?` and `@`. Expected: the right `.def`, or `rig: error: 'PATH' isn't a 64-bit Windows DLL` (or `... its export table is damaged`). Test: Task 3's `dll_exports_*` unit tests on hand-made PE bytes, on both hosts.
3. **`#foreign NAME` follows the scope rules.** A module's procedure naming its own `#scope_module` library, the program naming a module's public library, a `#scope_file` library used from another file, a library in an `#if` branch not taken, and a constant or named import called `raylib`. Expected: each scope's own is found, the others are `'NAME' isn't a library ...`. Tests: Task 2's `library_scopes` unit tests and `tests/errors/foreign_not_a_library.rig`.
4. **`rig check` never touches library files, but a `#run` that calls one does.** `rig check` of every `tests/libraries` case runs before its C is built and must pass, except the case whose constant's `#run` calls the library, which gets the `#run` message. Tests: Task 4's runner step and Task 5's `run_constant`.
5. **`--dynamic` mistakes.** An unknown name, a name declared only in a branch not taken (accepted), `all` beside a name and the same name twice (both accepted), `MODULE.NAME` with a wrong module, a static-only library, and a build program. Expected: Decision 7's messages and statuses. Tests: Task 4's `choose_linking_*` unit tests, the `ambiguous_dynamic` case, and runner command cases.

---

### Task 1: The syntax: `#library`, `#library,dynamic`, `#system_library`

**Spec sections:**
- 2.7: twenty directives. `#library` and `#system_library` declare a C library after a name, with `,dynamic` on `#library` only. Add the placement messages of Decision 2 to the paragraph after the list.
- Appendix A.2:
  - `TopLevel` gains `LibraryDecl`;
  - `LibraryDecl = identifier "::" ( "#library" [ "," identifier ] | "#system_library" ) string_lit ";" .`;
  - a sentence after the grammar: the identifier after `,` is `dynamic`, and a `LibraryDecl` is top-level only, a top-level `#if`'s branch included.
- Appendix B, which indexes the directives (`rig-spec.md:6248-6263`): a row for `#library` (`,dynamic`) and one for `#system_library`, section 7.6.
- 9.3: `'NAME' isn't a library; declare one with #library or #system_library` goes in now with a forward reference to 7.6. Task 2 writes 7.6.

**Files:**
- Modify: `src/ast.h` (`AST_LIBRARY`, `Ast_Library`, `Ast_Proc.library`), `src/ast.cpp` (dump, `ast_visibility`, `exported_name`, and `ast_clone`'s switch, which has no `default`; `Ast_Proc.library` isn't cloned, since `ast_clone` leaves what the checker writes zero, `ast.cpp:806-809`, and a generic can't be `#foreign`, `check_generic.cpp:909-910`), `src/parser.cpp` (`parse_library`, `parse_declaration`, the value-position error, `take_visibility`'s switch at `:3733-3746`), `src/check_generic.cpp:229` and each other `switch` that `-Wall` names (add the case, with no behaviour yet), `editors/vscode/syntaxes/rig.tmLanguage.template.json` and the generated `rig.tmLanguage.json`, `editors/vscode/test/check.js`, `editors/vscode/package.json` and `vsix/extension.vsixmanifest` (0.15.0), `docs/rig-spec.md`.
- Create: `tests/errors/library_misplaced.rig` with its `.err`, and `tests/errors/library_modifier.rig` with its `.err`.
- Test: `tests/unit/test_parser.cpp`.

**Interfaces:**
- Produces:
```cpp
// ast.h
// AST_LIBRARY: raylib :: #library "lib/raylib";  #library,dynamic "PATH";  opengl :: #system_library "opengl32";
// (spec 7.6). A top-level declaration only, in Ast_File.globals. pos is the name.
struct Ast_Library : Ast {
    String name;
    String path;             // the string's bytes, escapes decoded: PATH, or a system library's NAME
    Position path_pos;       // the string, where messages about its files point
    Position directive_pos;  // the '#'
    bool is_system;          // #system_library
    bool is_dynamic;         // #library,dynamic
    Visibility visibility;   // the #scope_* before it (spec 2.14)
    String written_base;     // the checker's (Task 2): load_path(declaring file, path), as messages show it;
                             // the NAME itself for a system library
};
// Ast_Proc gains: Ast_Library *library;  // #foreign NAME's library (Task 2); null for libc
// Dump: (library raylib "lib/raylib"), (library raylib "lib/raylib" dynamic), (system_library opengl "opengl32")
```

- [ ] **Step 1: Write the failing parser tests** in `test_parser.cpp`, each comparing the tree's dump or the diagnostics exactly:
  - `library_declarations`: `raylib :: #library "lib/raylib";\nfast :: #library,dynamic "lib/fast";\nopengl :: #system_library "opengl32";\n` dumps the three forms above, in order, in `globals`.
  - `library_in_if_branch`: `#if OS == .WINDOWS { gl :: #system_library "opengl32"; } else { gl :: #system_library "GL"; }` parses with no error, each branch holding an `AST_LIBRARY`.
  - `library_visibility`: after `#scope_file`, the library's `visibility` is `VISIBILITY_FILE`.
  - `library_mistakes`, one message each, with line and column:
    - `x :: #library;` → `1:14: expected a string after #library, as in raylib :: #library "lib/raylib";`;
    - `x :: #library,static "a";` → `1:15: unknown #library modifier 'static'; the one there is is 'dynamic'`;
    - `x :: #system_library,dynamic "a";` → `1:22: #system_library takes no modifier: a system library is always linked dynamically`, at the word after the comma;
    - `#library "a";` → `1:1: #library needs a name, as in raylib :: #library "lib/raylib";`;
    - `main :: () { x :: #library "a"; }` → `1:19: #library can only be at the top level, as in raylib :: #library "lib/raylib";`;
    - `y := #system_library "m";` → the same message for `#system_library`, at its `#`.
  - Each mistake leaves a broken entry carrying the name when there is one, so `#foreign x` later says nothing more (the recovery `broken_entry` already gives, `parser.cpp:3633-3646`, whose `looks_declared` takes `x ::` for a declaration of `x`).
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe library_`. Expected: compile errors, since `AST_LIBRARY` is undeclared.
- [ ] **Step 3: Implement `static Ast *parse_library(Parser *p, Token *name)`** in `parser.cpp`, called from `parse_declaration` right after the named import's line (`:3245`), and the two misplaced forms. Then add the new kind to every `switch` `-Wall` names. Some switches have a `default` that asserts, which `-Wall` doesn't flag, and a program with a library reaches them as soon as it's checked. Add the kind to each of these by hand:
  - `declared_name` (`checker.cpp:5203-5213`, its name);
  - `branch_declares` (`:5650-5662`, a declaring kind);
  - `check()`'s declaration loop (`:5903-5917`, which would call `resolve_global` on it: skip it until Task 2);
  - `ast_visibility` and `exported_name` (`ast.cpp:214-224`, `:1372-1386`).

  Until Task 2 a library declares its name and means nothing else, and `#foreign greet` still gets the old message.
- [ ] **Step 4: The VS Code grammar.** Add a `declarations` rule colouring `NAME` in `NAME :: #library` and `NAME :: #system_library` as `entity.name.namespace.rig`, as a named import's is. Add a `directives` rule for `(#library)\s*(,)\s*(dynamic)\b`, with `dynamic` as `keyword.other.directive.rig`. In `check.js`, assert the scopes of `raylib :: #library,dynamic "lib/raylib";` and `gl :: #system_library "GL";`. Regenerate with `RIG_BLESS=1 bin/unit-tests vscode_grammar`.
- [ ] **Step 5: The error tests.** `tests/errors/library_misplaced.rig` holds the body and value forms and a name-less one. `library_modifier.rig` holds both modifier mistakes. Each `.err` is the parser's messages with their source lines.
- [ ] **Step 6: Run everything on both hosts** (Global Constraints). Expected: all pass, `check.js` included.
- [ ] **Step 7: Commit:** `Parse #library and #system_library declarations`.

### Task 2: The checker: libraries as names, and `#foreign NAME`

**Spec sections:**
- 7.6: the paragraph at `rig-spec.md:3503` is rewritten. `libc` stays. "The only library is `libc`" and its message go. A new part, **Libraries**, gives Decisions 1, 3 and 4: the three forms, the path relative to the declaring file with no extension and no `lib` prefix, the files per OS (Task 3 adds the system details and 10.6's link lines), the scope rules, and the messages. Add an example: a module's `module.rig` declaring `raylib :: #library "lib/raylib";` and a foreign procedure. Its block is not a runnable example. Write it as 2.14's raylib example is written (`rig-spec.md:444-462`): a `rig file=modules/raylib/module.rig` block, here declaring the library and the procedure, followed by the example that imports it, here a `rig fragment` (spec 1.4), which `rig check` accepts with no library file.
- 7.6's sentence about `--link` and the linker resolving any name stays true, and is extended: a library's static file and the `--link` files are on the link line alike.
- 10.6: the first clause of the paragraph at `rig-spec.md:5849`, "The library named by `#foreign` is checked to be `libc`", goes (Task 4 rewrites the rest of that paragraph).
- 9.3: the new messages.

**Files:**
- Modify: `src/checker.cpp` (`declared_name`, `branch_declares`, checking a library declaration, `#foreign` resolution in `check_signature` at `:4180-4183`), `src/check_expr.cpp:1282` and `:3851` (a library as a value), `src/checker.cpp:439` (as a type), `src/checker.h:1971-1973`, `docs/rig-spec.md`.
- Modify: `tests/errors/unknown_library.rig`, renamed `foreign_not_a_library.rig`, with its `.err`; `tests/errors/signature_after_body.err:4`; `test_checker.cpp:133` and `:1665`.
- Create: `tests/errors/library_as_value.rig` and `library_bad_name.rig`, with their `.err`s.
- Test: `tests/unit/test_checker.cpp`.

**Interfaces:**
- Consumes: Task 1's `Ast_Library` and `Ast_Proc.library`.
- Produces: after `check`, every foreign `Ast_Proc` has `library` set (null for `libc`), and every `Ast_Library` has `written_base`. This uses `load_path(a, c->diag->files[decl->pos.file].path, decl->path, HOST_IS_WINDOWS)` for `#library`, and `path` itself for `#system_library`. No file is opened.

- [ ] **Step 1: Write the failing checker tests**, each with its diagnostics exactly:
  - `foreign_names_a_library`: `greet :: #library "lib/greet";\nf :: () #foreign greet;\nmain :: () { f(); }` checks with no error. `f`'s `library` is the declaration, and `written_base` is `lib/greet` for a main file named `main.rig`, or `src/lib/greet` for `src/main.rig`.
  - `foreign_libc_is_not_looked_up`: `libc :: 5; puts :: (s: *u8) -> s32 #foreign libc;` gives no error, and `puts`'s `library` is null.
  - `foreign_not_a_library`: `#foreign kernel` with nothing declared, `#foreign N` with `N :: 3;`, and `#foreign J` with `J :: #import "Basic";` each give `'kernel' isn't a library; declare one with #library or #system_library` at the name.
  - `library_scopes` (a project in `.build/tests/checker/library_scopes/` with a module `m`): `m`'s `module.rig` has `#scope_module` and `own :: #library "lib/own";`, a procedure `#foreign own`, and a public `pub :: #library "lib/pub";`. The program's `#foreign pub` checks. Its `#foreign own` is `'own' isn't a library; ...`.
  - `library_as_value_or_type`: `x := greet;` and `y: greet;` each give `'greet' is a library; it's named only after #foreign, as in InitWindow :: () #foreign greet;`.
  - `library_string_checks`: `a :: #library "";` gives `a library's path can't be empty`, `b :: #system_library "";` gives `a system library's name can't be empty`, and `c :: #system_library "GL/x";` gives `'GL/x' can't be a system library's name: it has a slash`, each at the string.
  - `library_named_libc`: `libc :: #library "x";` gives `'libc' is the C library's name; a library needs another` at the name.
  - `library_declared_twice`: two `greet :: #library ...` in one scope give the usual `'greet' is already declared at ...`.
  - `foreign_names_a_broken_library`: `x :: #library;\nf :: () #foreign x;\nmain :: () {}` gives only the parse error, `1:14: expected a string after #library, ...` (`errors_after_parse`): the broken entry declares `x`, so `#foreign x` says nothing more.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe library_` and `bin\unit-tests.exe foreign_`. Expected: failures on the old message, and on missing `library`.
- [ ] **Step 3: Implement.** In `check_signature`'s foreign check (`checker.cpp:4180`, reached through `resolve_signature`), when the library's name isn't `libc`, call `find_name(c, proc->foreign_library, proc->library_pos)` and take an `AST_LIBRARY`. Check a library declaration in `check()`'s declaration loop (`:5903-5917`): its strings and `written_base`. Report it as a value or type beside the named import's cases.
- [ ] **Step 4: The error tests.** Update `tests/errors` as listed: the message changes in `foreign_not_a_library.err` and `signature_after_body.err`, and the new files hold Steps 1's mistakes in program form. `rig check` gives the same (no `.check.err`).
- [ ] **Step 5: Run everything on both hosts.** Expected: all pass. Until Task 4, `rig build` of a program with a library links without it, so add no `tests/run` program with one yet.
- [ ] **Step 6: Commit:** `Check #foreign NAME against declared libraries`.

### Task 3: Finding a library's files, and reading DLLs and shared objects

**Spec sections:**
- 7.6 Libraries: the files per OS, and the system lookup on each (Decision 10).
- 10.6: a new paragraph, **Libraries**:
  - Windows import libraries are made from the DLL's export table (data exports as data, forwarded ones as code, ordinal-only ones left out) with `lld-link /lib`, in `.build/imports/`;
  - `PATH.lib` is a static library, unless it is an import library (Settled 1): then the library is its `PATH.dll`'s, linked dynamically, and an import library with no DLL beside it is Decision 5's error;
  - the system directory is Windows' own (`GetSystemDirectoryW`);
  - on Linux, spec 10.6's directory list, now used for system libraries too.
- No message changes beyond Decision 5's, which this task's functions make. Task 4 says them.

**Files:**
- Create: `src/library.h`, `src/library.cpp` (added to `src/all.cpp` after `link.cpp`), `tests/unit/test_library.cpp` (added to `tests/unit/unit.cpp`).
- Modify: `src/os.h`, `src/os_windows.cpp` and `src/os_linux.cpp` (`os_system_directory`), `docs/rig-spec.md`.

**Interfaces:**
- Produces:
```cpp
// library.h
// Where a library's files are on the host (spec 7.6, 10.6). Pure, but for the files it looks at, so
// both hosts' rules are tested on either: the caller says which rules (windows) and where.
struct Library_Host {
    bool windows;
    String system_directory;            // Windows: os_system_directory(); unused on Linux
    Array<String> linux_directories;    // Linux: linux_libc_candidates() (link.h); unused on Windows
};
struct Library_Files {
    String static_file;     // absolute; empty when none (PATH.lib, DIR/libBASE.a); never an import library
    String import_library;  // Windows: PATH.lib when it is an import library (is_import_library, Settled 1),
                            // which then isn't static_file; empty otherwise. Only for Decision 5's message:
                            // the DLL is linked through the import library Rig makes (Decision 6)
    String dynamic_file;    // absolute; empty when none (PATH.dll, DIR/libBASE.so, a system library's file)
    String run_file;        // what a #run loads: dynamic_file, or a Linux system library's highest .so.N
                            // when dynamic_file is a linker script; empty when none
    Array<String> looked;   // what was looked for, as messages name it, in order
};
// #library: written_base is Ast_Library.written_base, made absolute from current_directory for opening.
void library_find(Arena *a, const Library_Host *host, String written_base, String current_directory,
                  Library_Files *files);
// #system_library NAME.
void system_library_find(Arena *a, const Library_Host *host, String name, Library_Files *files);
// "lib/raylib.lib and lib/raylib.dll", "libGLX.so and libGLX.so.N in D1, D2, ... and D5": Decision 5's lists.
String library_looked_text(Arena *a, const Library_Host *host, const Library_Files *files, bool system);

struct Dll_Export { String name; bool is_data; };
// A 64-bit x64 PE DLL's named exports, in its table's order (by name). False with *why for anything
// else, or a table that points outside the file; never reads past `bytes`.
bool dll_exports(Arena *a, String bytes, Array<Dll_Export> *exports, String *why);
// The .def text lld-link /lib reads: LIBRARY "dll_name", EXPORTS, each name quoted, DATA after data ones;
// \n line ends. A name holding '"' is left out (no C name has one).
String import_definition(Arena *a, String dll_name, Array<Dll_Export> exports);
// Whether `bytes` is an archive ("!<arch>\n") holding a short import object (sig1 0, sig2 0xFFFF): an import
// library, not a static one (Settled 1). library_find reads PATH.lib whole to ask (Windows rules only).
bool is_import_library(String bytes);
// An ELF64 file's DT_SONAME, or empty when it has none. False when `bytes` isn't ELF64 (a linker script).
bool elf_soname(Arena *a, String bytes, String *soname);

// os.h
// Windows' system directory, GetSystemDirectoryW's (C:\WINDOWS\system32); empty on Linux.
String os_system_directory(Arena *a);
```

- [ ] **Step 1: Write the failing unit tests** in `test_library.cpp`. Each makes its files under `.build/tests/library/NAME/` and checks the exact result. Each rule's test runs on both hosts by setting `Library_Host.windows`:
  - `library_files_windows`: with `d/lib/greet.lib` only, then `greet.dll` only, then both, then neither, `library_find(windows)` for base `d/lib/greet` sets the right absolute files. `looked` is `d/lib/greet.lib` and `d/lib/greet.dll`, and `library_looked_text` is `d/lib/greet.lib and d/lib/greet.dll`.
  - `library_files_windows_import_library`: `d/lib/greet.lib` holding an import library's bytes (an archive with a short import object, made by hand, so the test runs on both hosts) beside `greet.dll` gives no `static_file`, `import_library` set and `dynamic_file` the DLL; without the DLL, `import_library` set and nothing else.
  - `library_files_linux`: the same with `d/lib/libgreet.a` and `d/lib/libgreet.so`. Base `greet`, with no directory, looks for `libgreet.a` and `libgreet.so` in the current directory.
  - `system_library_windows`: a fake system directory holding `opengl32.dll` finds it. `opengl33` finds nothing, and its text is `D\opengl33.dll`.
  - `system_library_linux`, over fake directories `a` and `b`:
    - `b` has `libz.so.1` and `libz.so.12`, and `a` has nothing: `libz.so.12` (numbers compared as numbers);
    - `a` has `libGL.so.1.7.0` only: not found, since `1.7.0` isn't one number;
    - `a` has `libm.so` holding `/* GNU ld script */` and `libm.so.6` (a copy of any ELF the test writes): `dynamic_file` is `a/libm.so` and `run_file` is `a/libm.so.6`;
    - `a` has `libz.so.1` and `b` has `libz.so`: `a`'s, since the first directory with either wins.

    The not-found text is `libGLX.so and libGLX.so.N in a and b`.
  - `dll_exports_reads_names`: a PE32+ x64 DLL made by a test helper `make_test_dll(names, kinds)` with one executable section and one data section, and an export table holding a code export, a data export, a forwarder (an RVA inside the export directory) and an ordinal-only export. The result is the three named ones, in name order, with `is_data` only on the data one.
  - `dll_exports_refuses`: an empty file, `MZ` with no `PE`, a 32-bit (`0x10B`) optional header, a machine that isn't `0x8664`, and a name RVA past the end each return false. `*why` is `it isn't a 64-bit Windows DLL`, or `its export table is damaged` for the last.
  - `dll_exports_real` (Windows only): `C:\Windows\System32\kernel32.dll`'s exports equal the names in `runtime/kernel32.def` that the running Windows still exports (compare the first 50, and the count within 5%).
  - `import_definition_text`: `greet.dll` with `greet_counter` (data) and `?f@@YAXXZ` gives exactly `LIBRARY "greet.dll"\nEXPORTS\n    "greet_counter" DATA\n    "?f@@YAXXZ"\n`.
  - `import_library_detection`: an archive the test builds with `lld-link /lib /def:` from that `.def` (Windows only: through rig's `lld-link.exe`) is an import library. One from `lld-link /lib` of an object is not, and neither is a non-archive.
  - `elf_soname_reads`: a minimal ELF64 made by a helper (a `PT_LOAD`, a `PT_DYNAMIC` with `DT_STRTAB` and `DT_SONAME`) gives `libgreet.so.3`. Without `DT_SONAME` it gives empty, and a linker script's text returns false.
- [ ] **Step 2: Run them to see them fail.** Run `bin\unit-tests.exe library_`, `dll_exports_`, `elf_soname` and `import_`. Expected: compile errors.
- [ ] **Step 3: Implement** `library.cpp` and `os_system_directory`. The PE reader follows `scripts/def_from_dll.ps1`'s comment step by step, with every read bounds-checked. `make_test_dll` and the ELF helper live in `test_library.cpp`.
- [ ] **Step 4: Spec 7.6 and 10.6** as listed.
- [ ] **Step 5: Run everything on both hosts.** Expected: all pass.
- [ ] **Step 6: Commit:** `Find libraries' files and read DLL exports`.

### Task 4: Linking libraries: `--dynamic`, import libraries, copies, `RUNPATH`

**Spec sections:**
- 10.1:
  - usage: `rig build [FILE.rig] [-o OUTPUT] [--no-bounds-checks] [--quiet] [--link FILE]... [--dynamic NAME]...`;
  - a `--dynamic` bullet (Decision 7);
  - the build program refusal list gains `--dynamic`;
  - the exit statuses gain a library not found, a `--dynamic` mistake and a copy that fails (1), and `--dynamic` malformed or given to `rig check` (2);
  - the list of where files go gains `.build/imports/` (Windows) and the copies next to the executable.
- 10.6:
  - both command lines gain `LIBRARIES...` after `OBJECTS...`, and Linux's `-rpath $ORIGIN`;
  - the Libraries paragraph says how each kind is given, the copy, and why `RUNPATH` appears only with a copy;
  - the sentence "Functions of any other library are not available, but those of a static library given with `--link`" (`rig-spec.md:5849`, in 10.6) changes.
- 7.6: "Static or dynamic" and "Order and system needs" from the issue.

**Files:**
- Modify: `src/link.h`, `src/link.cpp`, `src/link_windows.cpp`, `src/link_linux.cpp`, `src/driver.cpp`, `src/main.cpp:7`, `docs/rig-spec.md`, `CONTRIBUTING.md` (the test list, and the `rig build` usage line at `CONTRIBUTING.md:40`).
- Modify: `link_executable`'s other callers, `tests/unit/helpers.cpp:515` and `test_link.cpp:786, 1942` (no libraries), and the existing `link_command_*` tests (`test_link.cpp:27`, `:66`, `:1746`).
- Modify: `tests/runner.cpp`: the `tests/libraries` section, the four usage expectations (`:3098, 3102, 3163, 4426`), new command cases, and the build-program refusal case. Update its header comment.
- Create: `tests/libraries/` cases (below).
- Test: `tests/unit/test_link.cpp`, `tests/unit/test_driver.cpp`.

**Interfaces:**
- Consumes: Task 2's checked tree, and Task 3's `library_find`, `system_library_find`, `dll_exports`, `import_definition`, `is_import_library`, `elf_soname` and `os_system_directory`.
- Produces:
```cpp
// link.h
struct Link_Library {
    String file;      // absolute: the static library; a dynamic one's DLL (Windows: link_executable makes its
                      // import library, Decision 6, and links that) or .so; a system one's file. A copied
                      // library is copied from it
    bool dynamic;     // linked dynamically
    bool system;      // a #system_library: never copied
    String copy_as;   // the name it's copied next to the program as (choose_linking sets it: STEM.dll, or the
                      // SONAME or file name); empty when it isn't copied
};
Array<String> link_command_windows(Arena *a, Array<String> rig_files, Array<String> objects,
                                   Array<Link_Library> libraries, String output);
Array<String> link_command_linux(Arena *a, Array<String> rig_files, String libc_dir, Array<String> objects,
                                 Array<Link_Library> libraries, String output);
// link_command_windows takes the libraries as they go on the command line: a dynamic one's file is its
// import library by then. objects_dir is the build's .build directory (emit_and_link's `objects`), where
// the Windows import libraries are made, in imports/; Linux doesn't use it.
bool link_executable(Arena *a, Target t, Array<String> objects, Array<Link_Library> libraries,
                     String objects_dir, String output, String *error);

// driver.cpp: not static, and in no header, as program_name (driver.cpp:96) isn't: the unit tests reach it
// through the unity build (tests/unit/unit.cpp includes src/all.cpp)
// The program's libraries in link order (Decision 8), each found (Task 3) and chosen static or dynamic by
// `dynamic`, the --dynamic words. Diagnostics at the declarations for those not found (Decision 5), in
// d; a --dynamic mistake, or two copies to one name (Decision 9), in *error, alone. False on either.
// Windows' import libraries aren't made here (link_executable makes them, in objects_dir/imports).
bool choose_linking(Arena *a, Ast_File *tree, Diagnostics *d, const Library_Host *host,
                    Array<String> dynamic, Array<Link_Library> *libraries, String *error);
```

- [ ] **Step 1: Write the failing unit tests.**
  - In `test_link.cpp`, exact argv for each:
    - `link_command_windows_libraries`: objects `[o.obj, x.lib]`, libraries `[C:\l\greet.lib static, C:\b\imports\1-user32.lib dynamic system]` → `... /ENTRY:mainCRTStartup o.obj x.lib C:\l\greet.lib C:\b\imports\1-user32.lib DIR\rig_runtime.lib ...`;
    - `link_command_linux_libraries`: `[/l/libgreet.a static, /l/libfast.so dynamic copy_as libfast.so, /usr/lib/x86_64-linux-gnu/libz.so.1 system]` → `... OBJECTS... /l/libgreet.a -L /l -l:libfast.so /usr/lib/x86_64-linux-gnu/libz.so.1 LIBC/libc.so.6 ... LIBC/libm.so.6 -rpath $ORIGIN`;
    - `link_command_linux_no_copy_no_rpath`: with only a static and a system one, no `-rpath`. Today's tests with no libraries keep today's lines.
  - In `test_driver.cpp`, over trees checked from text with files under `.build/tests/driver/NAME/`:
    - `choose_linking_static_first`: both files → static, and `--dynamic greet` → dynamic with `copy_as`;
    - `choose_linking_dynamic_only`: only the `.dll`/`.so` → dynamic;
    - `choose_linking_directive_dynamic`: `#library,dynamic` with both → dynamic, and with only static → Decision 5's diagnostic;
    - `choose_linking_all`: `--dynamic all` makes every library with a dynamic file dynamic, and a static-only one keeps static;
    - `choose_linking_mistakes`: an unknown name, an ambiguous name (modules `a` and `b` each declaring `shared`), `a.shared` resolving it, `program.greet`, `nosuch.greet`, and a static-only library asked for by name, each with Decision 7's `*error`;
    - `choose_linking_other_system`: `#if OS == .WINDOWS { w :: #system_library "user32"; } else { l :: #system_library "z"; }`: `--dynamic w` and `--dynamic l` are each accepted on either host (Settled 3), changing nothing, while `--dynamic x` is still the error;
    - `choose_linking_import_library` (Windows rules): `lib/greet.lib` an import library beside `greet.dll` → dynamic, `file` the DLL, `copy_as` `greet.dll`; without the DLL, Decision 5's import-library diagnostic;
    - `choose_linking_order`: the main file's library, then module `m`'s two in declaration order, then a library in a taken `#if` branch, in source order. A library declared twice by path (two modules, one file) is linked once;
    - `choose_linking_not_found`: neither file gives the diagnostic at the string, with Decision 5's text;
    - `choose_linking_copy_clash`: two different `libgreet.so` (Linux rules) → the `two libraries would be copied ...` error.
- [ ] **Step 2: Run them to see them fail.** Expected: compile errors.
- [ ] **Step 3: Implement.**
  - **`command_build`:** reads `--dynamic NAME` (repeatable, as `--link`). The usage text changes. `command_check` takes `--dynamic` as a malformed command line.
  - **`build_steps`:** refuses `--dynamic` for a build program (`:585-601`). After `compilation_check`, and before `compilation_run`, an ordinary program's libraries are chosen (`choose_linking`). Diagnostics are printed with `compilation_print`, status 1, and a `*error` is printed as `rig: error: ...`, status 1.
  - **Workspaces:** `workspace_steps` chooses with no `--dynamic` words.
  - **`emit_and_link`:** passes the libraries and its `objects` directory to `link_executable`, and after a successful link copies each library with a `copy_as` next to the executable (Decision 9), the same code on both hosts.
  - **`link_windows.cpp`:** makes each dynamic library's import library from its DLL (Decision 6) and gives `link_command_windows` the libraries with those in the DLLs' place. A system one is never copied.
  - **The time** of all this is in the report's `linking` line.
- [ ] **Step 4: The runner's `tests/libraries` section** (`library_case_test`, after `tests/projects`). A case `tests/libraries/NAME/` holds:
  - `main.rig`, and any `modules/`;
  - `libraries`, one a line: `PATH KIND SOURCE.c [soname=NAME]`, KIND `static`, `dynamic`, `both` or `implib`, PATH relative to the case. `implib` is `dynamic` whose Windows DLL is linked without `/noimplib`, so `lld-link` leaves the DLL's own import library, `PATH.lib`, beside it (Fact 9); on Linux it's `dynamic`. The runner builds SOURCE with `c_compile_command` plus `-g`:
    - static into `PATH.lib` (`lld-link /lib`) or `DIR/libBASE.a` (`c_archive`);
    - dynamic into `PATH.dll` (`/dll /noentry /nodefaultlib /noimplib /debug /pdb:PATH.pdb`, with `RIG_TEST_EXPORT` as `__declspec(dllexport)`, as `c_library` does) or `DIR/libBASE.so` (`-shared`, plus `-soname NAME` when given; Windows ignores `soname=`);
  - `builds`, one build a line: `FLAGS... : COPIED...`. FLAGS are `rig build`'s words after `main.rig`, and COPIED are library base names the build must leave next to the program, and no other `.dll` or `.so`. Windows maps `greet` to `greet.dll`, and Linux to the case's `soname=` or else `libgreet.so`;
  - `expected.out`, `expected.build.out`, `expected.exit`, and `expected.err` or `expected.windows.err` / `expected.linux.err` (with `@PROJECT@` as the copy's absolute path). A case with an error file has exactly one build, which must fail with it and make no program;
  - `expected.check.err`: what `rig check main.rig` prints when it isn't nothing.

  The steps: copy to `.build/tests/libraries/NAME/` (emptied). Run `rig check main.rig` there **before** building the C, which must print `expected.check.err` (exit 1) or nothing (exit 0). Build the C. Then for build `i`, run `rig build main.rig -o out/i/main FLAGS --quiet` in the copy, check the copies, and run `out/i/main` by its absolute path **from the repository root**.
- [ ] **Step 5: The cases.**
  - `module_library`: module `greet` (`modules/greet/module.rig` declares `greet :: #library "lib/greet";`, with `greet_twice` and `greet_scale` taking and returning a `V2` by value), `both`. Builds: `:` (static, nothing copied), `--dynamic greet : greet`, `--dynamic all : greet` and `--dynamic greet.greet : greet`. It prints `42 3 6`.
  - `dynamic_only`: the main file's own `#library "lib/solo"`, `dynamic`. Build `: solo`.
  - `library_dynamic_directive`: `#library,dynamic` with `both`. Builds `: fast`.
  - `static_needs_system`: a static library whose C calls a system function, `PathFindExtensionA` on Windows and zlib's `crc32` on Linux. Its module declares the system library under `#if OS == ...`, and the program prints the C's result, the same text on both.
  - `soname`: a dynamic library built with `soname=libgreet.so.3`. Build `: greet`, which is copied as `libgreet.so.3` on Linux.
  - `missing_library`: `#library "lib/nowhere"` with no `libraries` file. `expected.windows.err` and `expected.linux.err` give Decision 5's message, and `rig check` is clean.
  - `import_library`: the main file's own `#library "lib/greet"`, `implib`. Build `: greet`: on Windows `lib/greet.lib` is the import library, so the library links dynamically and `greet.dll` is copied (Settled 1).
  - `ambiguous_dynamic`: modules `a` and `b` each declare `shared`. The build `--dynamic shared` fails with Decision 7's message.
  - `copied_name_clash`: modules `a` and `b`, each with a dynamic `lib/greet` from different C, both used. It fails with the copy clash message (`expected.*.err`).
- [ ] **Step 6: Command cases** in the runner: `rig build x.rig --dynamic` (usage, 2), `--dynamic ""` (2), `rig check x.rig --dynamic a` (2), and a build program with `--dynamic a` (the refusal, 2). The usage expectations change at `:3098, 3102, 3163, 4426`.
- [ ] **Step 7: `CONTRIBUTING.md`:** a `tests/libraries/NAME/` bullet beside `tests/build`'s, describing the case files.
- [ ] **Step 8: Run everything on both hosts.** Expected: all pass, the new cases included. Interpretation of `tests/libraries` comes in Task 5.
- [ ] **Step 9: Commit:** `Link libraries statically or dynamically, with --dynamic`. If the diff is large, split it into two commits: link lines and the driver, then the runner and cases.

### Task 5: `#run` calls a library's functions

**Spec sections:**
- 7.6 "#run and the interpreter" from the issue, with Decision 11's messages. 7.8 refers to it where it lists what a `#run` can't do.
- 10.8 "Calling C": a new bullet, **A library's procedure**, describing its lookup only in its library's dynamic file, the load (absolute path; `LoadLibraryExW` with the altered search path, or `dlopen(RTLD_NOW | RTLD_LOCAL)`), once per process, and Decision 10's Linux fallback. The sentence "No other library the compiler has loaded is searched" stays true for `libc` procedures.
- 10.6: the Windows C-name mapping table applies to the C runtime's functions (Decision 12).
- 9.3: the three messages.

**Files:**
- Modify: `src/ir.h` (`Ir_Library`, `Ir_Module.libraries`, `Ir_Proc.library`), `src/ir.cpp` (`ir_new_proc` sets `library` to -1; print), `src/lower.cpp` (`declare_proc`), `src/interp.cpp` and `src/interp.h` (lookup and messages), `src/llvm_backend.cpp:2252` (Decision 12), `src/os.h:371-386`'s comment, `docs/rig-spec.md`.
- Modify: `tests/runner.cpp`: `tests/libraries` cases are also interpreted.
- Create:
  - `tests/run/system_library.rig`, `.out` and `.build.out`;
  - `tests/libraries/run_constant/` (a static-only library whose constant's `#run` calls it);
  - `.build.out` files for `module_library` (a top-level `#run` calling `greet_twice` and `greet_scale`);
  - `expected.windows.interp.err` and `expected.linux.interp.err` for `static_needs_system`, whose library is static only: Decision 11's first message, at `main`'s call.
- Test: `tests/unit/test_ir.cpp`, `tests/unit/test_interp.cpp`.

**Interfaces:**
- Consumes: Task 2's `Ast_Proc.library` and `written_base`, and Task 3's `library_find`, `system_library_find` and `Library_Files.run_file`.
- Produces:
```cpp
// ir.h
struct Ir_Library {
    String name;          // as declared: raylib
    String written_base;  // Ast_Library.written_base
    bool is_system;
};
// Ir_Module gains: Array<Ir_Library> libraries;  // those its foreign procedures name, in first use order
// Ir_Proc gains:   s32 library;  // a foreign one's: its index in libraries; -1 for libc and every other
//                                // procedure. ir_new_proc sets it: arena_new zeroes and runs no initializer (Fact 4)
// Printed: foreign proc NAME ... from raylib   (only when library >= 0: existing IR expectations stay)
```

- [ ] **Step 1: Write the failing tests.**
  - `test_ir.cpp` `ir_foreign_library`: a lowered `#foreign greet` proc prints `from greet`, and a `libc` one prints as before.
  - `test_interp.cpp`:
    - `interp_library_static_only`: a module with `greet :: #library "D/lib/greet"` and only `D/lib/greet.lib` (or `.a`) written, whose `#run` calls `greet_twice`. The run fails with `#run can't call 'greet_twice': greet has no dynamic library here (looked for D/lib/greet.dll)` (`.so` on Linux), at the call's statement.
    - `interp_library_missing_function`: a dynamic library built by the test from C through rig's linker (as `c_library` does in the runner, with the pinned clang found as `find_clang` finds it; the unit tests have no skip, so a missing clang fails the test, as the runner's C tests fail) lacking `nope` gives `'nope' isn't in greet's dynamic library D/lib/greet.dll`.
    - `interp_library_unloadable`: a `greet.dll` / `libgreet.so` holding text gives `#run can't call 'greet_twice': greet's dynamic library D/lib/greet.dll can't be loaded: REASON`. The test compares up to `loaded: `.
  - `tests/run/system_library.rig`. It declares `crc :: #system_library "ntdll";` with `crc32 :: (crc: u32, data: *u8, n: u32) -> u32 #foreign crc "RtlComputeCrc32";` on Windows, and `crc :: #system_library "z";` with `crc32 :: (crc: u64, data: *u8, n: u32) -> u64 #foreign crc;` on Linux. On Linux it also declares `math :: #system_library "m";` with `cbrt` `#foreign math`, and on Windows `cbrt` is `#foreign libc`. It prints `crc32 of hello: 3610a686` and `cbrt of 27: 3`, from `main` and from a constant `CRC :: #run ...;`. The `.build.out` comes from a top-level `#run`. So it's checked, built, run and interpreted, and the `#run`s load `ntdll.dll`, `libz.so.1`, and `libm.so.6` behind `libm.so`.
  - `tests/libraries/run_constant`: `libraries` is `lib/greet static greet.c`, and `main.rig` has `TWICE :: #run greet_twice(21);`. `expected.check.err` and `expected.*.err` give the first message, at the call.
  - The runner interprets each `tests/libraries` case that has no build error file once, after its C is built: `bin/unit-tests --interpret main.rig` in the copy. It must print `expected.build.out` then `expected.out`, or match `expected.interp.err` (exit 101). Like the build's error file, the interpreted one may be split by host, `expected.windows.interp.err` / `expected.linux.interp.err`, since its "looked for" path names a `.dll` or a `.so`.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Implement.**
  - `declare_proc` adds the library to `Ir_Module.libraries` on first use and sets `p->library`.
  - `interp_c_function` returns a reason: for `p->library >= 0` it finds the files (Task 3, with the host's `Library_Host`), loads `run_file` through a process-wide table keyed by absolute path (never freed, as `interp_c_libraries` isn't), and looks the C name up with `os_library_function`.
  - The three places that report `interp_not_in_c` (`interp.cpp:540, 592, 1071`) report that reason.
  - The backend skips `ir_windows_c_name` for `library >= 0`, and so does the interpreter: its library lookup uses `ir_c_name` unmapped (today's mapping is at `interp.cpp:357`, for `libc`'s).
- [ ] **Step 4: Run everything on both hosts.** Expected: all pass. That covers `system_library` compiled, interpreted and checked, every `tests/libraries` case interpreted, and `rig check` of `run_constant` before its C exists.
- [ ] **Step 5: Commit:** `Call a library's functions from #run through its dynamic file`.

### Task 6: The debugger, the site and the README

**Spec sections:**
- 10.7:
  - under **Constants**, a library isn't one: it has no value, and nothing of it is in the debug information;
  - a sentence that a library's frames show in a debugger through its own symbols when it ships them (the design's promise): a static library's debug information is gathered into the program's (the PDB, or the executable's DWARF), and a dynamic one's stays its own (its PDB, found by the path the DLL records, or its DWARF).

**Files:**
- Modify: `tests/runner.cpp` (`tests/libraries` cases may hold `debug.gdb` / `debug.cdb` with `.expect`s; each build of the case runs under the host's debugger, as `debug_test` does).
- Create: `tests/libraries/debug_frames/`: `main.rig` calling `greet_twice` from a procedure `twice_it`, `libraries` (`lib/greet both greet.c`), `builds` (`:` and `--dynamic greet : greet`), `expected.out`, `debug.gdb`, `debug.gdb.expect`, `debug.cdb` and `debug.cdb.expect`.
- Modify: `site/features.md:19`, `README.md:87`, `docs/rig-spec.md`.

- [ ] **Step 1: Write the debugger case.**
  - `debug.gdb`: `break greet_twice`, `run`, `bt`, `info args`. `.expect`: `greet_twice (x=21) at`, `greet.c:`, `twice_it`, `main.rig:`, `main`. A `!` line forbids `No symbol table`.
  - `debug.cdb`: `bp greet!greet_twice` for the dynamic build and `bp main!greet_twice` for the static one, so the script uses `bm *!greet_twice`, then `g`, `k`, `dv`. `.expect`: `greet_twice [`, `greet.c @`, `twice_it`, `main.rig @`.
- [ ] **Step 2: Run it to see it fail.** The runner doesn't run debuggers on `tests/libraries` yet.
- [ ] **Step 3: Implement** the runner's debugger step for cases with debugger scripts (reusing `debug_test`'s command line and expectation matching, given the program's path).
- [ ] **Step 4: Docs.**
  - `site/features.md:19` (C interop; not line 16's **Libraries**, which are `rig.lock`'s packages) gains the libraries: `#library` and `#system_library` in modules, static or dynamic linking with `--dynamic`, the DLL or `.so` copied beside the program, Windows import libraries made by Rig, `#run` calling a dynamic library.
  - `README.md:87` gains "... with C functions called directly with `#foreign`, from the C runtime or a module's own C libraries (`#library`)", still one line.
- [ ] **Step 5: Run everything on both hosts, then the release builds and the site build** (Global Constraints). Expected: all pass, with debuggers PASS.
- [ ] **Step 6: Commit:** `Show library frames in the debuggers, document libraries`.

## Not in this plan

- `rig bindings` (#258) and the raylib module (#259). This plan gives #259 everything it names: `#library` with both files, `#system_library` under `#if`, `--dynamic raylib`, and `#run` through the thunks with structs by value.
- A build program's workspaces asking for dynamic linking (Question 2). They link with the default rule.
- Copying a DLL's PDB, or a `.so`'s separate debug file, next to the program. The design promises nothing more than the library's own symbols.
- macOS and cross-compiling (non-goals).

## Limitations found

1. **The design's "LLVM's COFF import-library writer, already linked into `rig`"** is true of the library (`LLVMObject.lib`) but not reachable. Rig keeps none of LLVM's C++ headers, and the C API doesn't expose it (Fact 8). The writer runs in the `lld-link.exe` beside rig (Decision 6), which is still LLVM's writer and nothing of the SDK's.
2. **On Linux, the dynamic copy may not be named `libBASE.so`.** A library with a SONAME is copied as its SONAME (`libraylib.so.550`), because that's the name the program asks the loader for (Fact 11).
3. **`#run` on Linux can't load a linker script** (`libm.so`, `libc.so`, `libpthread.so` on some systems). It falls back to `libNAME.so.N` (Decision 10). A library that is only a script with no `.so.N` beside it can be linked but not called at compile time.
4. **A system library of the Linux build machine is linked by SONAME.** The program needs the same SONAME on the machine that runs it, as any Linux program does. Nothing is copied for system libraries.
5. **An expression `#run` that calls a library makes `rig check` need that library's dynamic file.** "`rig check` needs no library files" holds for everything else.

## Questions for the maintainer

All three are answered: see **Settled by the maintainer** below, which the Decisions and Tasks now follow.

1. **On Windows, is a `PATH.lib` that is an import library a static library?** Visual Studio and lld-link write `raylib.lib` beside `raylib.dll` as the DLL's import library. A user who drops both into `lib/` gets a `.lib` that is no static library.
   - **(a) Take any `PATH.lib` as static, as the issue words it.** It links, since an import library resolves the names, but the program then imports `raylib.dll` and Rig doesn't copy it (it thinks it linked statically), so the program fails to start with "raylib.dll was not found". `--dynamic raylib` works.
   - **(b) Read the `.lib` and treat an import library as no static file** (`is_import_library`: an archive holding short import objects). The library is then dynamic: Rig makes its own import library from the DLL and copies the DLL. If there's no DLL, it's an error naming the import library.
   - **(c) Refuse it:** `'lib/raylib.lib' is an import library; Rig makes its own from lib/raylib.dll, so remove it, or keep only the DLL`.
   - **Recommendation: (b).** It does what the user meant, at the cost of reading the archive's member headers. The plan implements (b) in Task 3, and dropping it leaves (a).
2. **Should a build program's workspaces be able to ask for dynamic linking now?** `--dynamic` is refused for a build program ("for now"), as `--link` is. raylib's example may well be built by a `build.rig`.
   - **(a) Not in this issue.** Workspaces link by the default rule (static when there's a static file), and a later issue adds a `Build_Options` field, `dynamic_libraries: [..]string`, to the Compiler module.
   - **(b) Add the field now**, with the same matching as `--dynamic`. This touches `modules/Compiler`, `compiler_module.cpp`, spec 7.9 and the `tests/build` cases.
   - **Recommendation: (a).** It keeps this issue to section 8. #259's tests build with `rig build --dynamic raylib`, not a build program.
3. **Is `--dynamic NAME` naming no library an error?** Decision 7 makes it one (`--dynamic rayblib names no library of the program`, status 1), which catches typos. The cost: a library declared only under `#if OS == .WINDOWS` can't be named on a shared Linux command line. raylib's own library is declared on both, and system libraries are always dynamic anyway.
   - **(a) An error** (the plan).
   - **(b) Ignored**, so one command line serves both systems.
   - **(c) An error unless the name is declared in some branch not taken.** Exact, but `--dynamic`'s check then has to read the branches not taken, which no other check does.
   - **Recommendation: (a).**

## Settled by the maintainer

1. **A `PATH.lib` that is really an import library** is detected and the library is treated as dynamic: Rig links through it and copies the DLL next to the program.
2. **Workspaces' dynamic linking:** a later issue. Workspaces link statically where a static file exists.
3. **`--dynamic NAME` naming no library:** an error, unless a `#library` or `#system_library` of that name is declared in some `#if` branch, for any OS. A typo is caught, while a library declared for one OS can still be named on a command line shared between Windows and Linux.

Also, from the plan's probes, replacing the design's wording: Windows import libraries are made by Rig reading the DLL's export table itself, writing a `.def`, and running `lld-link /lib /def:`. That is LLVM's own writer, as `build.bat` already uses for `ucrtbase.lib`, since the C API headers the pinned LLVM keeps can't reach `writeImportLibrary`. Nothing of the Windows SDK is needed.

4. **Which import library a program links through** (asked after the plan check): when an import `.lib` sits beside a DLL, the program links through the import library Rig makes from the DLL's own exports (Decision 6), not through the user's `.lib`. So the program always imports exactly the DLL that's copied next to it. The user's `.lib` is used only to tell that the library is dynamic.
