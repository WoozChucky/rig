# `rig bindings`: the C bindings generator Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]` reads a C header with libclang, loaded at run time from beside `rig`, and writes the header's declarations as Rig: structs and unions with C's layout (checked against clang's, field by field, through Rig's own checker), enums with their members also as untyped constants, `#c_call` procedure types, foreign procedures `#foreign NAME`, and constants from object-like macros, skipping what Rig can't bind with a comment saying why. The output is deterministic, and a program calls through it, compiled, in a `#run` and in a debugger. libclang ships in both release archives with clang's own headers and its licence; every other command works without it.

**Architecture:**
- **libclang is loaded, never linked** (Task 1). `rig` is compiled against `include/clang-c` (kept by `get_llvm`), and a table of function pointers typed `decltype(&clang_xxx)` is filled by `os_load_library` / `os_library_function` from `libclang.dll` or `libclang.so.23.1` beside the executable. Only `command_bindings` fills it.
- **A C model** (`src/bindings.h`): the header's declarations as plain structs (`C_Type`, `Bind_Decl`, `Bindings`), made by one module that walks libclang's cursors (`src/bindings_clang.cpp`, Task 2) and read by pure code that names, translates and writes Rig text (`src/bindings.cpp`, Tasks 3 and 4). The pure code is unit-tested on hand-made models, on both hosts, without libclang.
- **Macros are evaluated by clang itself**: a second, in-memory translation unit includes the header and declares `static const __typeof__(M) __rig_macro_M = M;` for each object-like macro; each that compiles is evaluated with `clang_Cursor_Evaluate`, compound literals element by element (Task 2).
- **The output is checked as Rig before it is written** (`src/bindings_check.cpp`, Task 4): a virtual program that declares the library and `#load`s the text is loaded and checked in-process (`load_program`, `check`), and every struct's and union's size, alignment and field offsets, read from `Ast_Struct.declared`, are compared with clang's. Any difference, or any diagnostic, is an error, and nothing is written.
- **Tests:** unit tests (`tests/unit/test_bindings.cpp`, `test_bindings_clang.cpp`); a new runner section `tests/bindings/NAME/` of golden outputs and generator errors (Task 3); `tests/libraries` cases gain a `bindings` file, so a case's committed bindings are regenerated, compared and then called by a program built, run, interpreted, `#run` and debugged (Task 6); a runner test of a `rig` with no libclang beside it (Task 1).

**Tech Stack:** C-style C++23 (`src/`, `tests/`), libclang 23.1.5's C API (`clang-c/Index.h`), cmd and POSIX sh build and packaging scripts, Markdown docs.

**Spec:** GitHub issue #258 (`gh issue view 258 </dev/null`): its Decisions and "Done when" are binding. Also binding: section 9 of `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md`, with its Scope, Non-goals ("C++ headers. The generator reads C."), Anti-goals ("Bindings whose layouts differ from C's without an error") and "Settled after a builder's read" (C headers). Section 10 says how #259 will use this: `modules/raylib/raylib.rig` generated and committed, the options file committed, and CI regenerating it on both hosts and failing on any difference. Read `docs/rig-spec.md` 2.6, 2.10, 3.9, 3.18, 3.19, 3.22, 4.2, 7.6, 10.1 and Appendix A.

## Global Constraints

- **Base and order.** #257 (`#library`) and #279/#280 have merged: `main` is at c133453e. Branch `issue/258-bindings`, worktree `C:\dev\rig-wt\258` (Linux: `~/rig-wt/258`), from that `main`. This plan is the first commit, as `docs/superpowers/plans/2026-12-03-bindings-generator.md`. The `file:line`s below were read at c133453e.
- **LLVM stays at 23.1.5.** No new download: libclang, `include/clang-c` and clang's resource headers come from the archive `get_llvm` already pins (Facts 1-2). No LLVM library is added to rig's link line.
- **libclang is loaded only by `rig bindings`.** No other command, the unit tests' and the runner's own code aside, may touch the table, and `rig.exe` / `rig` must not import it (Task 1's runner test proves both by running a copy of rig with no libclang beside it).
- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. Each task changes it in the commit that changes the behaviour: 10.1 (the usage and a paragraph), a new **10.10 The bindings generator**, 7.6 (a pointer from **Libraries** to 10.10), 9.3's table (the generator's messages), Appendix A (a new **A.5 The bindings options file**). The directive list (2.7) and Appendix B don't change: no syntax is added. The old design doc isn't touched.
  - `site/features.md` (line 43, C interop), `site/install.md` (lines 76-77, the archives' contents; Requirements, Linux's `zlib`), at most one `README.md` line (after line 87), `CONTRIBUTING.md` (Building, Tests, Releasing), `third_party/README.md`.
  - The VS Code grammar doesn't change (Decision 19); its test still runs.
  - The code is study material. Every new function, struct field and rule gets a comment in its file's style: what it does, its edge cases and why. Comments this change makes wrong are fixed: `scripts/get_llvm.sh:1-20`, `get_llvm.bat:1-31`, `build.bat:1-23` and `:108`, `build.sh`'s copy comments, `package_windows.bat:1-41`, `package_linux.sh`'s header, `main.cpp:6-15`, `os.h:379-398` (its list of callers).
  - Messages are in the spec's style: one plain sentence, names quoted.
- **Tests:**
  - Generator outputs are golden files compared byte for byte, with `@VERSION@` standing for the `VERSION` file's line (Decision 16). Generate each expected file only once the behaviour is right, then read it line by line against this plan.
  - Expected files use LF. Generated files are written with LF on both hosts.
  - A case whose output differs between the hosts has `expected.windows.rig` and `expected.linux.rig`; every other case has one `expected.rig`, which proves the output is the same on both.
- **Both hosts, debug and release, for every commit.** Run Windows before the push and Linux right after. Debugger and network tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\258`). The developer's `deps\llvm-windows` has no libclang yet: run the worktree's `scripts\get_llvm.bat` once after Task 1's change to it (it downloads the 900 MB archive again; Fact 1; Settled 6).
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; .\bin\run-tests.exe
    node editors/vscode/test/check.js
    ```
    `RIG_LLVM_DIR` points at the main checkout's `deps`: refreshing it there with `get_llvm.bat` (run from the worktree, with `RIG_LLVM_DIR` set) is the one write outside the worktree this plan needs. The maintainer allowed it (Settled 6): once per host, only after Task 1's change to the script exists, and only if libclang isn't there already; never again after that.
  - **Linux** (WSL, worktree `~/rig-wt/258` tracking the branch; never `/mnt/c`). If the worktree doesn't exist, run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/258 issue/258-bindings` first. `~/rig/deps/llvm-linux` also needs the worktree's `scripts/get_llvm.sh` run once, with `RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux` (2 GB; same conditions as Windows'). From Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    cd ~/rig-wt/258 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required bin/run-tests
    $(ls -d ~/.vscode-server/bin/*/node | head -1) editors/vscode/test/check.js
    EOF
    ```
  - Before the final review: `build.bat release` and `./build.sh release`, each followed by both test programs; `scripts\package_windows.bat` and `scripts/package_linux.sh` (they now check `rig bindings` in the unpacked archive, Task 1); `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR at once. The body is `Fixes #258`, then `## Changed behaviour` (the release notes below, kept current by every task), then `## Limitations`. Labels: `enhancement` and `tooling`. Milestone `6: Libraries`.
  - Push after each commit. When `main` moves, `git merge origin/main`: a merge commit, never a rebase.
  - **Commits:** a summary line of at most 72 characters, in the imperative, then a blank line, an optional body, and nothing else. Commit as `Nuno Silva` with the personal address; check `git config user.name` and `git config user.email` first, never the work address. Mention no assistant, no tool that wrote the code and no session anywhere: code, comments, tests, docs, commits or the PR. No `Co-Authored-By`, no trailers, no session links.
  - Each task gets an independent review before the next starts, and the whole branch one before the PR is marked ready. Every code and test finding is fixed, minor ones included. Doc polish never holds the PR: it becomes issues labelled `documentation`.
- **Release notes** (`## Changed behaviour`), extended by each task:
  - New: `rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]` writes a C header's declarations as Rig, with libclang.
  - New: the release archives carry libclang (`libclang.dll`, `libclang.so.23.1`), clang's own C headers (`clang/include/`) and clang's licence (`LICENSE-CLANG.txt`); Linux's libclang is stripped when packed (Settled 2). They are about 33 MB (Windows) and somewhat under 62 MB (Linux) bigger: the PR gives both archives' measured sizes.
  - New: on Linux, `rig bindings` needs zlib's `libz.so.1`, which libclang links; nothing else does.
  - New: structs and unions keep C's layout, anonymous members included; every size, alignment and field offset is checked against clang's, and a difference is an error naming the struct.
  - New: bit-fields become an opaque field that keeps their bytes, with a comment; opaque structs become `struct {}`.
  - New: a C enum becomes an `enum s32` (`enum u32` when a value doesn't fit in `int`, or its fixed or non-32-bit type's), the same on both hosts when every value fits in `int` (on Windows, whose C enums are `int`, a value from 0x80000000 up is wrapped and the enum is `enum s32`), and its members are also untyped constants.
  - New: function pointers become `#c_call` procedure types, variadic functions take `..`, and a declaration that takes or returns a `va_list` is skipped.
  - New: object-like macros become constants: integers, floats, strings and compound literals of constants, `CLITERAL(Color){...}` included.
  - New: a C name that Rig keeps for itself (a keyword, a built-in type, a predeclared name or one of Preload's) gets a trailing `_`, a procedure keeping its C name as its `#foreign` string.
  - New: the options file's `skip`, `type` and `rename` lines.
  - Changed: the usage gains `rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]`, after `rig vendor`.
  - Changed: `scripts/get_llvm.*` keep libclang, `include/clang-c` and clang's resource headers; a `deps/llvm-*` made before needs `get_llvm` run again, which `build.*` say.

## Facts (read at c133453e)

Probe files are in the scratchpad's `probe258plan/`, `C:\Users\nunol\AppData\Local\Temp\claude\34fdb784ddafe648\47ffb446-a6bd-4902-88ce-a3b9abe53888\scratchpad\probe258plan` (Windows: `probe/probe.cpp`, a libclang dumper loaded at run time, `hdr/rules.h`, `raylib/raylib.h` 5.5 and `raylib/raylib62.h` 6.2, `rigp/*.rig`) and `~/rig-scratch/p258` (WSL). `C:\dev\rig` and `~/rig` were only read; their `bin/rig` and `deps/llvm-*/bin/clang++` were run in the scratch directories.

1. **The pinned archives hold libclang.** Their SHA-256 match `get_llvm`'s pins.
   - **Windows** (`clang+llvm-23.1.5-x86_64-pc-windows-msvc.tar.xz`, 901 MB): `bin/libclang.dll` (89,375,232 bytes; imports only ADVAPI32, KERNEL32, OLEAUT32, SHELL32, VERSION, ntdll and ole32), `lib/libclang.lib` (not needed), `include/clang-c/` (14 headers, 312 KB). Deflated as the zip writes it: about 33 MB.
   - **Linux** (`LLVM-23.1.5-Linux-X64.tar.xz`, 2.0 GB): `lib/libclang.so.23.1.5` (221,250,416 bytes, not stripped; `strip --strip-unneeded` saves only 14 MB), `lib/libclang.so.23.1 -> libclang.so.23.1.5`, `lib/libclang.so -> libclang.so.23.1`, `include/clang-c/`. Its **SONAME is `libclang.so.23.1`**: there is no `libclang.so.23` (the issue's name). It needs `libm.so.6`, `libz.so.1`, `libstdc++.so.6`, `libgcc_s.so.1`, `libc.so.6`; `bin/rig` already needs all but `libz.so.1`. gzip -9: 61 MB; xz -6: 39 MB.
   - **Neither archive has a top-level licence** (only a 303-byte `include/llvm/Support/LICENSE.TXT`). `clang/LICENSE.TXT` at `llvmorg-23.1.5` is 15,140 bytes (git blob `24806ab4c9eb291db4d28e159901f7a0901b9fd1`). `third_party/README.md` already copies LLVM's and lld's by hand for the same reason.
   - Clang's resource headers, `lib/clang/23/include`, are already kept (`get_llvm.sh:46-49`, `get_llvm.bat:63`): 260 entries, 16 MB, 1.2 MB gzipped.
   - Current release sizes (v0.5.0): `rig-linux-x64.tar.gz` 85,060,643 bytes, `rig-windows-x64.zip` 51,569,946.
2. **`get_llvm` and the builds.** `get_llvm.sh:46-49` and `get_llvm.bat:63` extract a fixed list and delete the archive, so a `deps/llvm-*` made before has no libclang, and only running `get_llvm` again gets it (2 GB / 900 MB). `build.bat:99` and `build.sh:114` already pass `-I$LLVM/include`, so `#include <clang-c/Index.h>` needs nothing more. `build.bat:109` copies `lld-link.exe` beside `rig.exe`; `build.sh:180` copies `ld.lld`. CI caches `deps/llvm-linux` under `llvm-23.1.5-linux-${{ hashFiles('scripts/get_llvm.sh') }}` (`ci.yml:29`; `release.yml:139` and `:217` for both hosts), so changing the scripts refreshes the caches.
3. **Loading without linking works.** `clang-c/Platform.h` defines `CINDEX_EXPORTS` itself unless `CINDEX_NO_EXPORTS` is defined, so by default `CINDEX_LINKAGE` is `__declspec(dllimport)` on Windows (and `visibility("default")` on Linux). That is harmless: `decltype(&clang_xxx)` is unevaluated and references nothing, so nothing is imported. Defining `CINDEX_NO_EXPORTS` before `#include <clang-c/Index.h>` makes `CINDEX_LINKAGE` empty on both hosts, which is cleaner; either way a direct call by mistake fails to link, since no libclang import library is on the link line. `libclang.so.23.1.5` exports only `clang_*` names (429 of them, no LLVM C++ symbol), so it can't clash with the LLVM linked statically into rig. The probe declares `static decltype(&clang_createIndex) p_clang_createIndex;` for 42 functions, fills them with `GetProcAddress` / `dlsym`, and its executable imports only KERNEL32 (Windows). `os_load_library` (`os.h:397`, `LoadLibraryExW(..., LOAD_WITH_ALTERED_SEARCH_PATH)` / `dlopen(RTLD_NOW | RTLD_LOCAL)`) and `os_library_function` (`os.h:403`) already do this for `#run`; `os_executable_directory` is `os.h:185`.
4. **libclang needs `-resource-dir`.** Without it, a `libclang.dll` that isn't in an LLVM tree (`bin/../lib/clang/23`) can't find `stdarg.h`: `raylib.h:87:10: fatal error: 'stdarg.h' file not found`. With `-resource-dir DIR`, where `DIR/include` holds the resource headers, raylib.h parses, even with `-nostdlibinc` (no system headers at all), on both hosts. A raylib parse takes about 0.14 s.
5. **What libclang reports** (probe on `hdr/rules.h`, both hosts):
   - Offsets are in bits (`clang_Cursor_getOffsetOfField`, `clang_Type_getOffsetOf`), sizes and alignments in bytes; an incomplete struct has size and alignment -2.
   - An anonymous member is a `StructDecl` / `UnionDecl` child with `clang_Cursor_isAnonymousRecordDecl` true. `struct { int x; } pos;` is a child record with it false (`struct (unnamed at ...)`) and a `FieldDecl` `pos` of that type. `clang_Type_getOffsetOf(Outer, "i")` finds a field inside an anonymous member.
   - Bit-fields: `clang_Cursor_isBitField`, `clang_getFieldDeclBitWidth`; `struct Bits { int x; unsigned a:3, b:5; int y; unsigned char z:1; }` puts `a` at bit 32, `b` at 35, `y` at 64, `z` at 96, size 16.
   - `#pragma pack(1)`'s `struct { char c; int i; }` has size 5, `i` at bit 8: a layout Rig can't make.
   - **Enums' integer types differ**: every raylib enum is `int` on Windows and `unsigned int` on Linux (`clang_getEnumDeclIntegerType`). `enum Fixed : unsigned char` is `unsigned char` on both; `enum { A = -1 }` is `int` on both.
   - `long` is 4 bytes on Windows and 8 on Linux, so a struct with one differs (`Outer`: 40 against 48 bytes). `wchar_t` is `unsigned short` / `int`. `size_t` is `unsigned long long` / `unsigned long`: 8 bytes on both.
   - **`va_list`**: on Windows a parameter of type `va_list` is the typedef (canonical `char *`); on Linux the function's type shows `struct __va_list_tag *` (the array decays), while the `ParmDecl`'s own type is still the typedef `va_list`. raylib's `TraceLogCallback` is `void (*)(int, const char *, struct __va_list_tag *)` on Linux.
   - A `FunctionDecl`'s `ParmDecl` children include those of a function pointer in its result (`int (*get_cb(void))(int)` shows a parameter `int`): parameters must be read with `clang_Cursor_getNumArguments` / `clang_Cursor_getArgument`, and their types with `clang_getArgType` on the function's type (which has arrays decayed: `int a[4]` is `int *`).
   - `static inline` functions have storage class `CX_SC_Static` and `clang_Cursor_isFunctionInlined`; a global variable is a `VarDecl`.
   - Macros (with `CXTranslationUnit_DetailedPreprocessingRecord`): `MacroDefinition` cursors, in source order among the declarations; `clang_Cursor_isMacroFunctionLike`; `clang_tokenize` of the extent gives the name then the body.
   - The macro pass: `static const __typeof__(M) __rig_macro_M = M;` for each object-like macro, in an unsaved file that `#include`s the header. `clang_Cursor_Evaluate` gives `RAYLIB_VERSION_MAJOR` 5, `PI` 3.1415927410125732 (a `float`), `DEG2RAD` 0.01745329238474369, `RAYLIB_VERSION` "5.5", `EXPR (ANSWER * 2)` 84, `ALIAS ANSWER` 42. `BIGV 0xFFFFFFFFFFFFFFFFull` comes back as -1 from `clang_EvalResult_getAsLongLong`: `clang_EvalResult_isUnsignedInt` and `getAsUnsigned` are needed. A compound literal `CLITERAL(Color){ 200, 200, 200, 255 }` isn't evaluable whole, but its `InitListExpr`'s children are (200, 200, 200, 255). A macro that names a type (`TYPEISH int`) or a function (`GetMouseRay GetScreenToWorldRay`) gives an error diagnostic on its line of the unsaved file, and the others still evaluate.
6. **raylib.h through the probe** (5.5 and 6.2; latest release is **6.2**, 2026-10-15): only `stdarg.h` and `stdbool.h` are included. 5.5 has 581 functions (6.2: 619), 34 structs (6.2: 37), 21 enums (all `typedef enum { ... } Name;`), two variadic functions (`TraceLog`, `TextFormat`), six function-pointer typedefs (`TraceLogCallback` takes a `va_list`, and `SetTraceLogCallback` takes it), two opaque structs (`rAudioBuffer`, `rAudioProcessor`), 26 `CLITERAL(Color)` macros, empty macros (`RAYLIB_H`, `RLAPI`, seven `RL_*_TYPE`), function-like ones (`RL_MALLOC`, `RL_CALLOC`, `RL_REALLOC`, `RL_FREE`, `CLITERAL`), macros naming enum members (`MOUSE_LEFT_BUTTON MOUSE_BUTTON_LEFT`, ...) and, in 5.5, one naming a function (`GetMouseRay`). No bit-fields, unions or globals. **The Windows and Linux dumps differ only in the enums' integer types and `TraceLogCallback`'s `va_list`**, so with Decision 8, raylib's bindings are the same bytes on both hosts. (Corrected in Task 3: they aren't. raylib 6.2 declares `long GetFileModTime(const char *fileName);`, whose `long` is `s32` on Windows and `s64` on Linux, so the `raylib` golden has `expected.windows.rig` and `expected.linux.rig`, which differ in that line alone. Limitation 7.)
7. **What Rig accepts** (`C:\dev\rig\bin\rig.exe` at c133453e, `rigp/a.rig`, `b.rig`):
   - Accepted and right: anonymous `union { ... };` and `struct { ... };` members; `[4][4]float32`; a field named `type`; parameters named `string`, `it`, `type`, `Vector2`, `KEY_A`, `printf` and `_bits_0`; `Callback :: (level: s32, text: *u8) -> bool #c_call;` and `#type (s32, *u8) -> bool #c_call`; a field `*((s32) -> s32 #c_call)`, `[2]() #c_call`, and `(s32) -> ((s32) -> s32 #c_call) #c_call`; `enum s32` with a duplicated value and a negative one; `enum u32`, `enum s64`, `enum u8`; an enum member and a top-level constant of the same name (`KeyboardKey.KEY_A` and `KEY_A :: 65;`); `RED :: Color.{230, 41, 55, 255};` and nested `Rect.{.{1, 2}, .{3, 4}}` at the top level; `PI :: 3.1415927;`; `18446744073709551615`; `"5.5"`; `Quaternion :: Vector2;`; `Opaque :: struct {}` behind a pointer; `context_ :: (s: *u8) -> s32 #foreign libc "puts";`; `data: [0]s32` as a flexible array member; an empty `enum s32 { }`; a foreign procedure with a default value.
   - Refused: `u8 :: s32;` and `string :: struct {}` (`'u8' is a built-in type`); a field named `context` (`expected a field's name, found 'context'`); `(cast: s32)`; unnamed parameters `(s32, s32) -> s32 #foreign` (`expected ')', found ','`); `Any :: struct {}` and `Context :: ...`, in a program and in a module alike (`'Any' is already declared at ...\modules\Preload\module.rig:228:1`); a field whose type is an inline `struct { ... }` with a name.
   - String literals have only `\n \t \r \0 \\ \"` (spec 2.10); any other byte but `"`, `\` and a line break stands for itself.
   - So every target construct the issue names is supported; nothing needs asking.
8. **Reserved names live in tables in the one translation unit** (unity build, `src/all.cpp`): the lexer's `KEYWORDS` (`lexer.cpp:131-139`), `NAMED_TYPES` and `type_from_name` (`types.cpp:75-88`: s8..u64, int, bool, float, float32, float64, void, string, Type), the checker's `predeclared_meaning` (`checker.cpp:5156`: `OS`, `Operating_System`, the resizable arrays' `array_add` ... `array_free`, `checker.cpp:5139-5151`), `size_of` and `type_info` (parsed as built-ins before `(`, `parser.cpp:422-423`), and Preload's public top-level names (`modules/Preload/module.rig`: `Allocator_Mode`, `Allocator_Proc`, `Allocator`, `heap_allocator_proc`, `HEAP_ALLOCATOR`, `Type_Info*`, `Array_Kind`, `Any`, `Temporary_Storage*`, `Context`, `TEMPORARY_STORAGE_SIZE`, `temporary_allocator_proc`, `TEMPORARY_ALLOCATOR`, `Resizable_Array`, `Source_Code_Location`, and the `__`-prefixed helpers).
9. **The front end can check text that isn't on disk.** `compilation_load_text` (`driver.cpp:197`) calls `load_program(arena, &d, path, text, options)` (`load.h:667`); `Load_Options.stdin_for` / `stdin_text` put a text in place of a `#load`ed file (`driver.cpp:229-271`). `check(tree, arena, &d, world)` (`checker.h:2043`) leaves each struct's `Type` in `Ast_Struct.declared` (`ast.h:538`): `size`, `align`, `fields` (`types.h:70-100`; an anonymous member is a field with no name), with `type_find_member` (`types.h:409`) and `type_path_offset` (`types.h:426`) to find a field through anonymous members. `diag_print` (`diag.h:129`) prints diagnostics with their source lines from the loaded text.
10. **The command line.** `main.cpp:6-15` is the usage (`build`, `check`, `get`, `fetch`, `remove`, `vendor`, `version`), `main.cpp:52-91` dispatches; a malformed command line prints the usage and exits 2 (`driver.cpp:1144-1196`), any other error is `rig: error: ...` and 1. The runner's command cases (`Command_Case`, `runner.cpp:3302-3307`) compare a prefix of stderr (`err_start`, with only `@DIRECTORY@` replaced, `:3461`) and hold at most 7 arguments (`args[7]`, read by the loop at `:3442`). The whole usage is checked only at `runner.cpp:3389`; `:3313`, `:3317` (its first line) and `:4664` (its first two) are prefixes that stay right when a line is added after `rig vendor`. A missing linker beside rig is `PATH wasn't found; rebuild Rig with build.bat, which puts it beside rig, or install Rig again` (`link.cpp:64`; tested by `no_runtime_test`, `runner.cpp:3242-3290`, which copies rig into `.build/tests/no-runtime/bin` with Preload: the precedent for Task 1's test).
11. **The runner's libraries cases** (`runner.cpp:211-264` describes them; `library_case_test` at `:5391`, `library_case_tests` at `:5480`, called from `main` at `:9536`): a case is copied to `.build/tests/libraries/NAME`, `rig check` runs, its `libraries` lines are built by the pinned clang (`build_case_library`, `:5041`), each `builds` line is built and run, then debugged when the case has `debug.cdb` / `debug.gdb`, then the program is interpreted (`case_interpreted_test`), its top-level `#run`s printing `expected.build.out`. `line_words` (`:4998`) splits a line.
12. **Packaging and installing.** `package_windows.bat:59-66` and `package_linux.sh:41-57` list the archive's files and licences; each then checks the unpacked archive by building programs. `site/public/install.sh:387-390` moves each top-level entry of the archive into place after `rm -rf` of the old `modules/` only, so a second top-level directory would make `mv` fail on an upgrade ("Directory not empty") unless it is removed first too; `install.ps1:301-306` copies with `-Recurse -Force` and replaces `modules` whole. `site/install.md:76-77` lists the archives' contents.
13. **Versions.** `build_stamp()` (`version.h`) gives `version` (`VERSION`'s line, `0.5.0` now) apart from the commit. The release workflow writes a new `VERSION` and commits it (`release.yml:85-94`), then builds and tests.

## Decisions this plan makes

Where the issue or design left a choice, this plan makes it. The Questions at the end are the ones that need the maintainer.

1. **Where libclang and its headers are.** Beside the executable (`os_executable_directory`): `libclang.dll` on Windows, `libclang.so.23.1` on Linux (its SONAME, Fact 1; Question 2), and clang's resource headers in `clang/include/`, passed as `-resource-dir <rig's directory>/clang`. The same layout in `bin/` (copied by `build.*`) and in the archives. A top-level `clang/` and not `lib/clang/23/`, so install scripts replace one obviously-ours directory, as they do `modules/`.
2. **Loading.** `clang_api_load` loads the file by its absolute path with `os_load_library`, then looks up every function of the table (`CLANG_FUNCTIONS`, an X-macro list) with `os_library_function`. Messages (status 1, nothing written):
   - missing or unloadable: `rig: error: rig bindings needs libclang, and PATH can't be loaded: REASON; rebuild Rig with build.bat, which puts it beside rig, or install Rig again` (`build.sh` on Linux), PATH absolute, REASON the system's (`os_load_library`'s);
   - a function missing: `rig: error: PATH isn't the libclang 23 rig bindings needs: it has no clang_Cursor_Evaluate`.
   It is loaded after the command line and the options file are read (both errors come first) and before the header is parsed.
3. **The command line**, in any order after `bindings`: one header, `-o OUT`, `--library NAME`, optional `--options FILE`, and everything after the first `--` for clang, verbatim. Malformed (no header, two headers, a missing or repeated `-o` / `--library` / `--options`, an option without its value or with an empty one, an unknown word starting with `-` before `--`): the usage, status 2. Then, status 1:
   - `rig: error: the output 'raylib.h' doesn't end in .rig` (so the header is never written over);
   - `rig: error: --library 'my lib' isn't a name; it's the name of the library the bindings call, as in --library raylib` (an ASCII identifier, spec 2.5);
   - `rig: error: --library context is a Rig keyword; it's the name of the library the bindings call, as in --library raylib` (also for a reserved name, Decision 12, and for `libc`: `--library libc is the C library's name; ...`);
   - `rig: error: cannot read 'raylib.h': MESSAGE` before clang runs, as `rig build` says it of `--link` files (`os_file_readable`).
4. **What clang is given:** `-x c`, `-resource-dir DIR` (Decision 1), then the user's arguments. Nothing else: the standard is clang's default for C, and the target the host's (libclang's default triple: `x86_64-pc-windows-msvc`, `x86_64-unknown-linux-gnu`). The translation unit is parsed with `CXTranslationUnit_DetailedPreprocessingRecord | CXTranslationUnit_SkipFunctionBodies`, `clang_createIndex(0, 0)` (libclang prints nothing itself).
5. **Clang's errors pass through.** Every diagnostic of severity error or fatal is printed to stderr as `clang_formatDiagnostic` with `clang_defaultDiagnosticDisplayOptions()` gives it (`raylib.h:87:10: fatal error: 'stdarg.h' file not found`), then `rig: error: clang couldn't read raylib.h (above); no bindings were written`, status 1. Warnings aren't printed. A crashed parse (`CXError_Crashed`) is `rig: error: clang crashed reading raylib.h`. The macro pass's errors are never printed: they only mark macros as skipped (Decision 11).
6. **Which declarations are bound.** Every declaration and macro not in a system header (`clang_Location_isInSystemHeader` false): the header itself and every header it includes by `-I` or a relative path. A type declared in a system header is bound only when a bound declaration needs it: a typedef of a number becomes the number's Rig type (`size_t` is `u64`, `int32_t` `s32`); a struct, union or enum is bound in full, or as `struct {}` when only pointed at (`FILE`); `va_list` is never bound (Decision 10). Redeclarations are bound once, where first declared, with the definition's contents.
7. **Numbers** (spec 7.6's table, by the canonical type's kind): `_Bool` `bool`; `signed char` `s8`, `unsigned char` `u8`; `short` `s16`, `unsigned short` `u16`; `int` `s32`, `unsigned` `u32`; `long` and `unsigned long` `s32`/`u32` on Windows, `s64`/`u64` on Linux; `long long` `s64`, `unsigned long long` `u64`; `float` `float32`, `double` `float64`; `wchar_t`, `char16_t`, `char32_t` by their canonical types. **Plain `char`** is `u8` as a pointer's target or an array's element, where C keeps text (so string literals pass as `*u8`, spec 3.13), and `s8` anywhere else, since both systems' `char` is signed and C's callee expects it sign-extended. `void *` is `*void`; `const` and `volatile` are dropped. Anything else (`long double`, `__int128`, `_Complex`, vector types, `_Atomic`, `_BitInt`, a block pointer) makes the declaration that uses it skipped: `'long double', which Rig has no type for`.
8. **Enums.** A C enum becomes `NAME :: enum T { MEMBER :: VALUE; ... }` and, right after it, one untyped constant per member, `MEMBER :: VALUE;`, in declaration order. `T` is chosen from the values, not from clang's 32-bit type, which differs between the hosts (Fact 5) while passing alike: when clang's integer type is 32 bits, `s32` if every value fits in `int`, else `u32`; any other size (a fixed type, `enum : unsigned char`, or a packed or 64-bit enum) is that type's Rig type. An anonymous enum not named by a typedef gives only the constants. (Question 1, Settled 1: its "else the smallest type that fits" is `u32` for clang's 32-bit types, C allowing only `int`'s or `unsigned int`'s range there; a fixed or non-32-bit type keeps its own size, which C's layout and calls need.)
9. **Structs and unions.**
   - A struct or union named by one typedef only, and never by its tag in a bound declaration, takes the typedef's name (`typedef struct Pair_s {...} Pair_t;` is `Pair_t :: struct`, `typedef struct _iobuf FILE` is `FILE`). Otherwise it keeps its tag, and each typedef of it is an alias (`Quaternion :: Vector4;`).
   - An anonymous member is written as `union { ... };` / `struct { ... };` at its place. A named field of a record with no name (`struct { int x; } pos;`) gets a struct of its own, named `OUTER_FIELD` (`Anon_pos`), written right after its outer struct; so does one the field holds through a pointer or an array (`struct { int x; } *ptr;`, `Holder_ptr`). A record with no name that only a typedef of a pointer to it or an array of it names (`typedef struct { ... } *PFOO;`, the reader's `parent` the typedef, with no field) has no name Rig can give it: the typedef is skipped, `a pointer to a struct with no name`, and what uses it with it.
   - A struct declared inside another is declared at the top level, as C's scope has it.
   - A flexible array member is `[0]T`; a parameter's array is a pointer (C decays it).
   - An incomplete struct or union is `NAME :: struct {}` (a union too, since it's only ever pointed at).
   - **Bit-fields.** A run of consecutive bit-fields becomes one field `_bitfields_N` (N counting runs from 0 in that struct) covering bytes B0 to B1, where B0 is the byte holding the run's first bit and B1 the next field's offset, or the struct's size after the last run; its type is `[K]uU`, U the largest of 8, 4, 2, 1 bytes that is at most the first bit-field's type's size and divides both B0 and B1 - B0, K = (B1 - B0) / U. A comment line before it names them: `// bit-fields a (3 bits) and b (5 bits), which Rig doesn't have`. In a union, each bit-field member is its own run from 0 to its type's size. The layout check (Decision 13) then proves the result or refuses the struct.
10. **Functions and procedure types.**
    - A function is `NAME :: (PARAMS) -> RESULT #foreign LIBRARY;`, no `->` for `void`, `#foreign LIBRARY "C_NAME"` when the Rig name differs. A parameter without a name is `argN`, N its position from 1 (Rig needs names, Fact 7). `int f(void)` and `int f()` both take nothing.
    - Variadic: `..` last. `void f(...)` with no named parameter is skipped: `it takes only C's '...', and Rig needs a parameter before it`.
    - A function pointer (`T (*)(...)`) is a `#c_call` procedure type, written with its parameters' names when every one has one, `(level: s32, text: *u8) -> bool #c_call`, and without otherwise, `(s32, *u8) #c_call`; a top-level alias without names is `NAME :: #type (s32, *u8) #c_call;`. A result that is a procedure type is parenthesised (Fact 7). A variadic function pointer can't be given to C from Rig (spec 7.6), so what uses one is skipped.
    - `va_list`: a type is a `va_list` when its sugar reaches a typedef named `va_list`, `__builtin_va_list` or `__gnuc_va_list`, or it is, or points to, the record `__va_list_tag` (Fact 5). A function or procedure type taking or returning one is skipped: `it takes a va_list` / `it returns a va_list`.
    - Skipped too: `static` or inline functions (`an inline function, which the library doesn't export`), a function named `main` (`'main' is where a Rig program starts`) or starting `__rig_` (`names starting with __rig_ are the compiler's own`), and a calling convention other than the platform's C one (`its calling convention isn't C's`).
    - Global variables are skipped: `a variable; Rig binds C's functions, not its variables`.
    - Anything that uses a skipped type is skipped: `it uses 'TraceLogCallback', which is skipped`.
11. **Macros** (object-like only, in bound files):
    - empty: `an empty macro`; function-like: `a function-like macro`;
    - one whose declaration in the macro pass has an error diagnostic on its line, or isn't evaluable: `a macro that isn't a constant`;
    - an integer: `NAME :: VALUE;` in decimal, unsigned when clang says so (`18446744073709551615`), negative with `-`;
    - a float: the shortest decimal that reads back as the same `float` (when its type is `float`) or `double`, by trying `%.1g` to `%.9g` (or `%.17g`), with `.0` added when there's no `.` or `e`: `PI :: 3.1415927;` (C's `PI` is a `float`), `RATIO :: 0.5;`. Infinity and NaN: `a float Rig can't write`;
    - a string: a Rig literal, escaping `\n \t \r \\ \"`, other bytes from 0x20 and from 0x80 as they are; a string with another control byte, or a zero byte before its end (its array type's size disagrees with its length): `a string Rig's literals can't write`;
    - a compound literal, `(T){...}` or anything expanding to one: `NAME :: T.{V1, V2, ...};` with each initializer evaluated, nested `{...}` as `.{...}` for a struct field and `.[...]` for an array field; designated initializers or any element that doesn't evaluate to a number: `a compound literal Rig's constants can't hold`;
    - every macro is a constant untyped as Rig's literals are, but a compound literal, typed by its struct.
12. **Names.** C names are kept, but a Rig name may not be **reserved** (Fact 8): a keyword, a built-in type's name, a predeclared name, `size_of`, `type_info`, or a public top-level name of Preload (read from Preload's `module.rig` as the loader finds it). A reserved name gets a trailing `_` (once at the top level, as many as make it unique among a struct's fields or a procedure's parameters). A procedure renamed so keeps its C name as its `#foreign` string. A typedef of a number named as Rig's own type of that number (`typedef unsigned char u8;`) is left out, its uses being that type; one with the same name and another type is renamed. Two declarations that would have the same Rig name (a tag and a function, `struct stat` and `stat`; `context` renamed onto an existing `context_`; `--library`'s name) are `rig: error: raylib.h's 'stat' (a struct) and 'stat' (a function) would both be 'stat' in Rig; rename one with the options file, as in rename struct stat stat_t` (`--library raylib names raylib.h's 'raylib' too; choose another library name`).
13. **The layout check.** Before anything is written, the text is checked as Rig (Fact 9): a virtual main file `<OUT's directory>/__rig_bindings_check.rig` holding `LIBRARY :: #system_library "LIBRARY"; #load "OUT's file name"; main :: () {}` (no file is read for it, and the loader is given a project of OUT's directory alone), with OUT's text given as `stdin_for`. Any diagnostic is printed (`diag_print`, positions in OUT's name), then `rig: error: the bindings of raylib.h don't check as Rig (above); skip or rename those declarations with the options file`. Then for each bound struct and union, Rig's `size`, `align` and each named field's offset (through anonymous members), and each `_bitfields_N` field's offset, are compared with clang's:
    - `rig: error: raylib.h's 'Packed' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Packed`,
    - `... is aligned to 1 byte in C but 4 in Rig; ...`,
    - `... puts 'i' at byte 1 in C but 4 in Rig; ...`.
    The first difference of each struct is said, all structs are checked, then status 1.
14. **The options file.** Lines as `rig.lock`'s (spec 10.1): words split at spaces and tabs, a CR before a line break ignored, a UTF-8 byte-order mark ignored at the start, blank lines and lines whose first word starts with `#` skipped. Grammar (Appendix A.5):
    ```ebnf
    OptionsFile = { OptionLine } .
    OptionLine  = ( Skip | TypeOption | Rename ) newline .
    Skip        = "skip" CName .
    TypeOption  = "type" identifier "." ( identifier | "return" ) RigType .
    Rename      = "rename" CName identifier .
    CName       = [ "struct" | "union" | "enum" ] identifier .
    RigType     = a Rig type written without white space, as in *Color or [4]u8 .
    ```
    - `skip NAME` leaves out every declaration (and macro) of that C name; `skip struct NAME` only the tag. What uses it is then skipped too (Decision 10). Listed in the header comment as `skipped by raylib.options:3`.
    - `type FUNC.PARAM TYPE` gives a function's parameter (by its C name, or its Rig name `argN` when unnamed) the Rig type TYPE; `FUNC.return` its result; `STRUCT.FIELD` a struct's or union's field (by its C or typedef name). TYPE is written into the output as it is, and the layout check proves its size is C's: `rig: error: raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'u8' is 1 byte`.
    - `rename C_NAME RIG_NAME` names a declaration in Rig: a function (keeping its C name in `#foreign`), a type, a macro or an enum member (the member and its constant). RIG_NAME must be an identifier and not reserved.
    - Errors, each `rig: error: FILE:LINE: ...`, status 1, before libclang is loaded when they're the file's own: `unknown option 'skp'; the options are skip, type and rename`; `'skip' takes one C name, as in skip TraceLog`; `'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey`; `'rename' takes a C name and a Rig name, as in rename CloseWindow close_window`; `'close window' isn't a Rig name`; `'context' is a Rig keyword; a name needs another` (`'u8' is Rig's own type ...`, `'Any' is Preload's ...`); `'TraceLog' is skipped on line 2 already` (any second line for one target); once the header is read: `raylib.h declares no 'IsKeyDwn'`, `'IsKeyDown' has no parameter 'ky'`, `'IsKeyDown' is a function, not a struct` and so on. A file that can't be read is `rig: error: cannot read 'raylib.options': MESSAGE`.
15. **The output's text.**
    ```text
    // Bindings of raylib.h for Rig, made by rig bindings 0.6.0: make them again rather than edit them.
    // library: raylib
    // options: raylib.options
    // clang arguments: -nostdlibinc
    //
    // skipped:
    //   RAYLIB_H: an empty macro
    //   TraceLogCallback: it takes a va_list
    //   SetTraceLogCallback: it uses 'TraceLogCallback', which is skipped
    ```
    `options: none`, `clang arguments: none` and `skipped: nothing` when so. The header and options are their file names alone (never a directory, so the bytes don't depend on where they are); the clang arguments as given, joined by one space, one holding a space or `"` written in double quotes with `\"`. The skipped list is in source order, by C name. Then a blank line and the declarations in source order (macros among them), each struct, union or enum on its lines (four-space indents, one field or member per line), followed and preceded by a blank line, and runs of one-line declarations (functions, aliases, constants) without blank lines between them. LF line ends; the file ends with one `\n`.
16. **The version** in line 1 is `build_stamp().version` alone, never the commit, so builds of different commits of one version write the same bytes. Test files write `@VERSION@`, which the runner replaces with `VERSION`'s line (Fact 13: the release workflow tests after writing a new `VERSION`).
17. **Writing.** The text is built whole, checked (Decision 13), then written to `OUT.tmp-PID` and moved over `OUT` (`os_replace_file`, `os.h:130`), so a failure never leaves a half-written or stale-but-touched file. On success `rig bindings` prints nothing. `rig: error: cannot write 'OUT': MESSAGE` otherwise.
18. **`#run` and the debugger.** `rig bindings` is a command, not part of a compilation: the Compiler module offers no way to run it, and a `#run` can't (spec 10.10 says so). What it writes is ordinary Rig: a `#run` calls its procedures through the library's dynamic file (spec 7.6, #257), and the debuggers show its structs, unions, enums and procedure values as any (spec 10.7). Task 6 tests both.
19. **The VS Code grammar doesn't change:** the command adds no syntax, and a generated file is ordinary Rig, coloured as any. The options file gets no grammar (it isn't Rig). (Done when asks for the grammar "updated"; Question 5.)
20. **Platforms.** `rig bindings` writes the host's bindings. When a header's bindings differ between Windows and Linux (`long`, a `wchar_t`, a system type), its author runs it on each, keeps `NAME_windows.rig` and `NAME_linux.rig`, and loads each under `#if OS == .WINDOWS { #load "NAME_windows.rig"; } else { #load "NAME_linux.rig"; }`. Spec 10.10 shows that, and Task 6's `bindings_per_platform` case does it.

## Review Focus

1. **A header that clang lays out otherwise than Rig can** (`#pragma pack`, `__attribute__((packed))` or `aligned(16)`, a bit-field sharing a unit with the field before it). Expected: an error naming the struct and the first field that differs, nothing written, never a binding with a wrong offset. Tests: Task 4's `layout_packed`, `layout_aligned` and `bitfield_shared_unit` error cases.
2. **Names that collide in Rig but not in C.** A tag and a function of one name, a keyword renamed onto an existing `name_`, a Preload name (`Context`), a built-in type name as a typedef (`typedef int s32;`, `typedef unsigned char u8;`), a field and a parameter named `context`, the `--library` name declared by the header. Expected: Decision 12's renames or its error, and a header the self-check never refuses for a name. Tests: Task 3's `names` golden and Task 4's `names_tag_and_function` and `names_library` error cases.
3. **The same bytes everywhere.** The header given by an absolute path, from another directory, with `\` on Windows; the same command twice; the platform-independent cases on both hosts. Expected: identical files, no path but file names in them. Tests: the runner runs each `tests/bindings` case twice and compares, the `absolute_path` case, the shared `expected.rig` of `resource_headers`, and `raylib`'s two files, which differ only in `GetFileModTime` (Limitation 7).
4. **A machine without libclang, or with a broken one.** Expected: `rig version`, `build`, `check` and the package commands work; `rig bindings` names the file it couldn't load and writes nothing; a file that isn't a library (a text file named `libclang.dll`) says the system's reason. Tests: Task 1's `no_libclang` runner test and its `broken_libclang` variant.
5. **Macros that look constant but aren't.** Type names, function names, casts to pointers, strings with control bytes, `0xFFFFFFFFFFFFFFFFull`, `1.0f / 3`, `-0x80000000`, a macro naming an enum member, a macro of a macro. Expected: the right value at C's precision, or a skip with its reason, never a wrong constant. Test: Task 2's unit test on `macros.h` and Task 3's `macros` golden.

---

### Task 1: libclang beside rig, loaded only by `rig bindings`

**Spec sections:**
- 10.1: the usage line `rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]` after `rig vendor`, and a paragraph **`rig bindings`** pointing to 10.10.
- 10.10 (new, **The bindings generator**), its first part: the command line (Decision 3), libclang and the headers beside rig (Decision 1), that no other command loads it (an installation without it builds programs as before), the loading messages (Decision 2), and Linux's `libz.so.1`.

**Files:**
- Modify: `scripts/get_llvm.sh:46-49` (add `'*/include/clang-c/*' '*/lib/libclang.so*'`), `scripts/get_llvm.bat:63` (add `"*/include/clang-c/*" "*/bin/libclang.dll"`), and their header comments (`get_llvm.sh:1-21`, `get_llvm.bat:1-31`).
- Modify: `build.bat` (after `:109`: `copy /y "%LLVM%\bin\libclang.dll" bin\libclang.dll`, and `xcopy /e /i /q /y /d "%LLVM%\lib\clang\23\include" bin\clang\include`, MAJOR from `llvm-config --version`; a missing `libclang.dll` or `include\clang-c\Index.h` stops the build before compiling, `:no_libclang`: `build.bat: libclang not found in %LLVM%; run scripts\get_llvm.bat again`), `build.sh` (the same: `cp -L "$LLVM/lib/libclang.so.$MAJOR.$MINOR" bin/` and `mkdir -p bin/clang && cp -R "$LLVM/lib/clang/$MAJOR/include" bin/clang/`, refreshed each build).
- Create: `src/bindings.h` (the command and, in Task 2, the model), `src/bindings_clang.cpp` (the table and its loading), `src/bindings.cpp` (`command_bindings`); add both `.cpp` to `src/all.cpp` after `package.cpp`.
- Modify: `src/main.cpp:6-15` (usage) and `:84-89` (dispatch `bindings`).
- Create: `tests/unit/test_bindings.cpp` (added to `tests/unit/unit.cpp`).
- Modify: `tests/runner.cpp` (the whole-usage expectation at `:3389`, the only one that changes, Fact 10; `Command_Case.args` grown from 7 to 9, with the loop at `:3442`, for the longer `rig bindings` cases; new command cases; `no_libclang_test`).
- Create: `third_party/clang/LICENSE.TXT` (clang's, byte for byte, Fact 1). Modify: `third_party/README.md` (its table: `clang/LICENSE.TXT`, in the archives as `LICENSE-CLANG.txt`, for libclang and clang's headers).
- Modify: `scripts/package_windows.bat` (copy `bin\libclang.dll`, `bin\clang`, `LICENSE-CLANG.txt` into the pack and the zip's list; then in the check step, `.\rig.exe bindings "%ROOT%\tests\bindings\resource_headers\header.h" -o b.rig --library b -- -nostdlibinc` must exit 0 and `b.rig` hold `ok :: (flag: bool, format: *u8, ..) -> s32 #foreign b;` (`findstr /x /c:`; the header's `ok` returns `int`, Task 3), `scripts/package_linux.sh` (the same with `libclang.so.23.1`, `cmp`-free `grep -qx`; and the packed copy of `libclang.so.23.1` stripped with `strip --strip-unneeded` before the archive is made, so the archive's checks run on the stripped file, Settled 2; `bin/`'s copy stays as it is).
- Modify: `site/public/install.sh:387` (remove the old `clang/` as `modules/` is, before the moves) and `install.ps1:301-306` (replace `clang` whole as `modules`); `scripts/test_install.sh` / `.ps1` (an archive with `clang/` installs over one that had it).
- Modify: `CONTRIBUTING.md` (Building: what `get_llvm` keeps now, and that an older `deps` needs it run again; Releasing: the licence), `site/install.md:76-77` (the archives' contents) and Requirements (Linux: zlib for `rig bindings`), `docs/rig-spec.md`.

**Interfaces:**
- Produces:
```cpp
// bindings.h
// rig bindings (spec 10.10): the command, from main.cpp. 2 with the usage for a malformed command line.
int command_bindings(Arena *a, Array<String> words, void (*print_usage)());

// The command line, parsed (pure, unit-tested). False with the usage's status 2.
struct Bindings_Command {
    String header, output, library, options;  // options empty when not given
    Array<String> clang_args;                 // after the first --, in the arena
};
bool bindings_parse_command(Arena *a, Array<String> words, Bindings_Command *command);

// bindings_clang.cpp: libclang's functions, loaded at run time (never linked). CLANG_FUNCTIONS(X) lists
// every one used; the table holds a decltype(&f) pointer per name.
#define CLANG_FUNCTIONS(X) X(clang_createIndex) X(clang_disposeIndex) X(clang_parseTranslationUnit2) ...
struct Clang_Api {
#define CLANG_FIELD(f) decltype(&::f) f;  // ::f, the declaration's; the field takes its name (compiles with -Wall -Wextra)
    CLANG_FUNCTIONS(CLANG_FIELD)
#undef CLANG_FIELD
};
// libclang's path beside the running executable: DIR/libclang.dll, DIR/libclang.so.23.1.
String libclang_path(Arena *a);
// clang's resource directory beside the executable, DIR/clang (its headers in DIR/clang/include).
String clang_resource_dir(Arena *a);
// Loads `path` and every function of the table. False with Decision 2's whole message (no "rig: error: ").
bool clang_api_load(Arena *a, String path, Clang_Api *api, String *error);
```
- `LIBCLANG_FILE` is `"libclang.dll"` / `"libclang.so.23.1"` made from `llvm/Config/llvm-config.h`'s `LLVM_VERSION_MAJOR` / `LLVM_VERSION_MINOR` (kept by `get_llvm`), so a version bump moves it. Those two are integers (`#define LLVM_VERSION_MAJOR 23`; the header has no `_STRING` form of them, only `LLVM_VERSION_STRING "23.1.5"`), so they're turned into a string literal with a two-level stringizing macro of the file's own (`src/` has none yet): `"libclang.so." STRINGIZE(LLVM_VERSION_MAJOR) "." STRINGIZE(LLVM_VERSION_MINOR)`.

- [ ] **Step 1: Change `get_llvm.*` (Step 4's part of it) first, then refresh the main checkout's `deps`** on each host with the worktree's script, `RIG_LLVM_DIR` naming them (Settled 6, Global Constraints): once per host, after checking libclang isn't there already, never again. Expected: `C:\dev\rig\deps\llvm-windows\bin\libclang.dll`, `include\clang-c\Index.h`; `~/rig/deps/llvm-linux/lib/libclang.so.23.1.5` and its two links.
- [ ] **Step 2: Write the failing tests.**
  - Unit, `test_bindings.cpp`:
    - `bindings_command_line`: `raylib.h -o raylib.rig --library raylib` parses; `--options o.txt` and `-- -DX -I "a b"` too, the clang arguments verbatim and in order, `-o` after `--` being clang's; each malformed form of Decision 3 returns false.
    - `clang_api_loads`: `clang_api_load(libclang_path())` succeeds, and `api.clang_getClangVersion` gives a string starting `clang version 23.1.5`.
    - `clang_api_missing`: a path under `.build/tests/bindings_unit/` that doesn't exist gives `rig bindings needs libclang, and PATH can't be loaded: ` followed by the system's message; a text file named like the library gives the system's reason for a file that isn't one.
  - Runner:
    - command cases: `rig bindings` alone, `rig bindings h.h -o o.rig` (no `--library`), `--library` twice, `-o` without a value: the whole usage, status 2; `rig bindings h.h -o o.h --library x`: `rig: error: the output 'o.h' doesn't end in .rig`, status 1; `--library "my lib"`, `--library context` and `--library libc`: Decision 3's messages; a header that doesn't exist: stderr starting `rig: error: cannot read 'nothing.h': ` (a prefix, as the `--link` cases' `cannot read 'tests/missing.o': `: command cases replace only `@DIRECTORY@`, Fact 10). Output paths under `.build/tests/`, since the cases run in the repository's root. `--library` twice with everything else given is 8 arguments: hence `args[9]`.
    - the whole-usage expectation (`:3389`) gains the new line; the three prefix ones stay (Fact 10).
    - `no_libclang_test` ("rig without libclang beside it builds, and rig bindings says what's missing"), modelled on `no_runtime_test`: copy rig, its linker, its runtime files and `modules/` into `.build/tests/no-libclang/bin`, but not libclang nor `clang/`. There, `rig version` exits 0; `rig build ../../../tests/run/hello.rig` builds a program that prints `hello.out`; `rig check` of it exits 0; `rig bindings h.h -o o.rig --library x` (with `h.h` written there) exits 1 with exactly `rig: error: rig bindings needs libclang, and ABS/libclang.dll can't be loaded: @NO_SUCH_LIBRARY@; rebuild Rig with build.bat, which puts it beside rig, or install Rig again\n` (`@NO_SUCH_LIBRARY@` being `os_load_library`'s message for a missing file, asked of the runner's host the same way) and no `o.rig`. Then `broken_libclang`: a text file in libclang's place gives the system's reason for it, status 1.
- [ ] **Step 3: Run them to see them fail.** `bin\unit-tests.exe bindings` (the filter matches test or file names: `clang_api_*` are found by their file, `test_bindings.cpp`): compile errors. `bin\run-tests.exe`: the usage cases and the new tests fail.
- [ ] **Step 4: Implement** `get_llvm.*`, `build.*`, `bindings_parse_command`, `Clang_Api`, `clang_api_load`, `libclang_path`, `clang_resource_dir`, and `command_bindings` as far as loading libclang (after the command line, Decision 3's checks and reading the options file's text) followed, for now, by `rig: error: rig bindings can't read headers yet` (Task 2 replaces it). Licence file, `third_party/README.md`, package and install scripts.
- [ ] **Step 5: Spec 10.1 and 10.10's first part; CONTRIBUTING, `site/install.md`.**
- [ ] **Step 6: Run everything on both hosts**, then `scripts\package_windows.bat` and `scripts/package_linux.sh` (their `rig bindings` check is skipped until Task 3 makes `resource_headers`: add it in Task 3's commit), and `scripts/test_install.sh`. Expected: all pass; `bin\rig.exe` still imports no libclang (`llvm-readobj --coff-imports`, or the `no_libclang` test).
- [ ] **Step 7: Commit:** `Ship libclang beside rig and load it in rig bindings`.

### Task 2: Reading a header into the C model

**Spec sections:** 10.10: what is bound (Decision 6), the system headers (the issue's Decisions: the Windows SDK's and the Universal C Runtime's on Windows, `libc6-dev`'s on Linux, only for headers that include them; raylib.h needs only clang's own, shipped beside rig; building with the bindings never needs any), clang's arguments and errors (Decisions 4, 5), macros (Decision 11).

**Files:**
- Modify: `src/bindings.h` (the model), `src/bindings_clang.cpp` (the walk and the macro pass), `src/bindings.cpp` (`command_bindings` reads the header and, for now, prints the model's declarations count and exits 1 with Task 2's interim message).
- Create: `tests/unit/test_bindings_clang.cpp` (added to `unit.cpp`) and its headers, written by the tests into `.build/tests/bindings_unit/NAME.h`.

**Interfaces:**
- Consumes: Task 1's `Clang_Api`, `clang_resource_dir`.
- Produces:
```cpp
// bindings.h: the header's declarations as rig bindings sees them, before any Rig name is chosen.
enum C_Kind { C_VOID, C_BOOL, C_INT, C_FLOAT, C_POINTER, C_ARRAY, C_FUNCTION, C_NAMED, C_VA_LIST, C_UNSUPPORTED };
struct C_Param;
struct C_Type {
    C_Kind kind;
    s32 size;              // C_INT, C_FLOAT: bytes
    bool is_signed;        // C_INT
    bool is_char;          // C_INT: plain char (Decision 7)
    C_Type *element;       // C_POINTER: its target (C_VOID for void *); C_ARRAY: its element
    s64 count;             // C_ARRAY: its length; 0 for a flexible array member
    Array<C_Param> params; // C_FUNCTION: a function pointer's target
    C_Type *result;        // C_FUNCTION: C_VOID for none
    bool variadic;         // C_FUNCTION
    s32 decl;              // C_NAMED: index into Bindings.decls
    String spelling;       // C_UNSUPPORTED: C's spelling, for the skip's reason ("long double")
};
struct C_Param { String name; C_Type *type; };  // name empty when C gives none
struct C_Field {
    String name;           // empty for an anonymous member
    C_Type *type;          // an anonymous member's: C_NAMED of its record
    s64 offset_bits;
    s32 bit_width;         // -1 unless a bit-field
};
struct C_Enum_Member { String name; s64 value; u64 unsigned_value; };
enum C_Value_Kind { VALUE_INT, VALUE_UNSIGNED, VALUE_FLOAT32, VALUE_FLOAT64, VALUE_STRING, VALUE_LITERAL };
struct C_Value {
    C_Value_Kind kind;
    s64 i; u64 u; f64 f; String s;
    s32 type_decl;               // VALUE_LITERAL: the compound literal's type (C_NAMED's decl)
    Array<C_Value> elements;     // VALUE_LITERAL: in order; nested literals for struct and array fields
};
enum Decl_Kind { DECL_STRUCT, DECL_UNION, DECL_ENUM, DECL_TYPEDEF, DECL_FUNCTION, DECL_VARIABLE, DECL_MACRO };
struct Bind_Decl {
    Decl_Kind kind;
    String c_name;         // a tag's for a tagged record or enum; empty for an anonymous one until named
    bool is_tag;           // a struct/union/enum (its name is in C's tag namespace)
    bool from_system;      // declared in a system header: bound only when needed (Decision 6)
    bool anonymous_member; // a record that is a struct's anonymous member
    s32 parent;            // a record named only by a field, `struct { int x; } pos;`: its struct; else -1
    String parent_field;   //   and that field's name (Decision 9's OUTER_FIELD)
    s64 size, align;       // records: clang's, bytes; -2 when incomplete
    Array<C_Field> fields;
    C_Type *integer;       // DECL_ENUM: clang's integer type
    Array<C_Enum_Member> members;
    C_Type *type;          // DECL_TYPEDEF: what it names; DECL_FUNCTION: C_FUNCTION; DECL_VARIABLE: its type
    Array<String> param_names;  // DECL_FUNCTION / DECL_TYPEDEF of a function pointer: C's, "" when unnamed
    bool is_static_or_inline;   // DECL_FUNCTION
    bool c_calling_convention;  // DECL_FUNCTION: the platform's C convention
    C_Value value;              // DECL_MACRO, when it is a constant
    String skip_reason;         // set by the reader (Decisions 7, 10, 11) or later; empty when bound
    String file; s32 line;      // where declared, for messages
};
struct Bindings {
    Array<Bind_Decl> decls;     // in source order (macros among them), then system types as first needed
    String header_name;         // the header's file name, no directory
};

// bindings_clang.cpp
// Parses `header` with `args` (Decision 4) into *out. False when clang failed: its errors are in
// *clang_errors (Decision 5's lines, each ending in \n) or *error says a crash.
bool bindings_read_header(Arena *a, const Clang_Api *api, String header, Array<String> args,
                          String resource_dir, Bindings *out, String *clang_errors, String *error);
```

- [ ] **Step 1: Write the failing tests** in `test_bindings_clang.cpp`, each writing its header and reading it through the real libclang beside `bin/unit-tests`, asserting on the model:
  - `read_numbers`: a function taking each C number type of Decision 7 and `char *`, `const char *`, `void *`, `void **`, `size_t`, `int32_t` (`<stdint.h>`, `<stddef.h>`): kinds, sizes and signedness; `long`'s size is 4 on Windows and 8 on Linux; `size_t` is an 8-byte unsigned `C_INT`, not a typedef, since it is a system header's.
  - `read_records`: `rules.h`'s `Anon` (fields `kind`, an anonymous union with `i`, `f`, an anonymous struct with `lo`, `hi`, and `pos` whose record has `parent` = Anon and `parent_field` = `pos`), `Outer` with `struct Inner` declared inside, `Bits`' bit widths and bit offsets (Fact 5), `Flex`'s `count` 0, `Handle` incomplete (size -2), and `Packed`'s size 5.
  - `read_enums`: `Fixed`'s integer type `u8`, `Neg`'s members -1 and 5, the anonymous enum's `LONELY`, typedef'd anonymous enums named by their typedef (`DECL_TYPEDEF` naming the enum's decl).
  - `read_functions`: `sum` variadic; `vlog`'s second parameter `C_VA_LIST` on both hosts; `helper` static or inline; `global_count` a variable; `unnamed`'s names empty; `takes_array`'s `int *` and `int (*)[3]`; `get_cb`'s result a pointer to a `C_FUNCTION` and its own parameters none; `Cmp`'s names `a`, `b`; `TraceLogCallback`-like `typedef void (*Log)(int, const char *, va_list);` has a `C_VA_LIST` parameter on both hosts; `long double ld(void)` a `C_UNSUPPORTED` result spelled `long double`.
  - `read_macros` (`macros.h`): `ANSWER` 42, `HEXVAL` 255, `NEGV` -3, `BIGV` unsigned 18446744073709551615, `RATIO` float64 0.5, `PI 3.14159265358979323846f` float32 3.1415927410125732, `THIRD (1.0f / 3)` float32, `NAME "rules"` a string, `CTRL "a\x01"` a string with its byte (Task 3 skips it), `PAIR (Pair_t){ 3 }` a literal of `Pair_t` with one element 3, `NESTED (Rect){ {1, 2}, {3, 4} }` nested literals, `CLIT CLITERAL(Color){ 1, 2, 3, 4 }` with `CLITERAL(type) (type)`, `EXPR (ANSWER * 2)` 84, `ALIAS ANSWER` 42, `ENUMV MEMBER_B` the member's value, `TYPEISH int`, `FNNAME some_function` and `PTR ((void *)0)` not constants (`skip_reason` `a macro that isn't a constant`), `EMPTY` empty, `FL(x) (x)` function-like.
  - `read_system_types`: a header including `<stdio.h>` with `void f(FILE *file);`: one `FILE` record from a system header, `from_system`, after the header's own declarations. (On Windows this needs the Windows SDK, on Linux `libc6-dev`: both present wherever Rig is built.)
  - `read_clang_error`: `#include "missing.h"` returns false, `clang_errors` holding `missing.h' file not found`.
  - `read_resource_headers_only`: `<stdarg.h>`, `<stdbool.h>`, `<stddef.h>` with `-nostdlibinc` reads without errors on both hosts (Decision 1's `clang/include`).
- [ ] **Step 2: Run them to see them fail.** `bin\unit-tests.exe read_`: compile errors.
- [ ] **Step 3: Implement** `bindings_read_header`. One visitor over the translation unit's children, a second over a record's; types through `clang_getCanonicalType` for numbers, but a typedef's own declaration kept as `C_NAMED` when the typedef is bound (not `from_system`), and the `va_list` test of Decision 10 on the sugared type; parameters by `clang_Cursor_getArgument` and `clang_getArgType` (Fact 5); enum values by `clang_getEnumConstantDeclValue` / `UnsignedValue` as the integer type's signedness says; record identity by `clang_getCursorUSR`, so redeclarations and the macro pass meet the same decls. The macro pass of Fact 5, its errors mapped to macros by their line in the unsaved file; strings by `clang_EvalResult_getAsStr` with their length checked against the array type's size.
- [ ] **Step 4: Run them; then everything on both hosts.** Expected: all pass.
- [ ] **Step 5: Spec 10.10's second part.**
- [ ] **Step 6: Commit:** `Read C headers through libclang into a model`.

### Task 3: Translation to Rig, the output, and the golden tests

**Spec sections:** 10.10: the translation rules (Decisions 7-12, 15, 16, 20), with an example header and its output, and the platform rule's `#if OS` loading. 9.3's table: the generator's messages so far.

**Files:**
- Modify: `src/bindings.h`, `src/bindings.cpp` (naming, types, text; `command_bindings` writes the file, Decision 17, without the check yet).
- Modify: `tests/unit/test_bindings.cpp`.
- Modify: `tests/runner.cpp`: a section `tests/bindings` (`bindings_case_tests`), called after `library_case_tests`, with its description in the file's header and in `CONTRIBUTING.md`'s Tests.
- Create: `tests/bindings/NAME/` for `numbers` (`expected.windows.rig`, `expected.linux.rig`), `structs`, `unions_anonymous`, `bitfields`, `enums`, `functions`, `function_pointers`, `macros`, `names`, `system_types`, `resource_headers` (`args`: `-nostdlibinc`; its `header.h` declares `bool ok_flag(bool flag);` and `int ok(bool flag, const char *format, ...);` using `<stdbool.h>`, `<stdarg.h>`, `<stddef.h>`, so its output holds Task 1's package check line, given `--library b` there), `absolute_path`, `clang_error` (`expected.err`), and `raylib` (Question 4, Settled 4: its `header.h` is raylib 6.2's `raylib.h` byte for byte, its `LICENSE` (zlib) beside it, `args` `-nostdlibinc`, one `expected.rig`; the probe's `probe258plan/raylib/raylib62.h` is 6.2's header, but its `LICENSE` says 2013-2024, 5.5's: take both from raylib's `6.2` tag).

**Interfaces:**
- Consumes: Task 2's model.
- Produces:
```cpp
// bindings.h
// Chooses every bound declaration's Rig name and skips what Rig can't bind (Decisions 6-12), in place:
// Bind_Decl gains `String rig_name;` and each C_Field / C_Param / C_Enum_Member a `rig_name`.
// False with *error, Decision 12's collision message (no "rig: error: ").
bool bindings_name(Arena *a, Bindings *b, String library, String *error);
// Whether Rig keeps `name` for itself (Decision 12); Preload's names are given, read once by the caller.
bool rig_name_reserved(String name, const Array<String> *preload_names);
// Preload's public top-level names, as the loader finds Preload from this rig.
Array<String> preload_public_names(Arena *a);
// A C type as Rig writes it; element_of_text: as a pointer's target or an array's element (Decision 7's char).
String bindings_rig_type(Arena *a, const Bindings *b, const C_Type *t, bool element_of_text);
// The whole file (Decisions 15, 16), LF line ends. `version` is build_stamp().version.
struct Bindings_Header { String library, options_name, version; Array<String> clang_args; };
String bindings_text(Arena *a, const Bindings *b, const Bindings_Header *h);
// Decision 11's float text: the shortest decimal that reads back as the same float32 (or float64).
String bindings_float_text(Arena *a, f64 value, bool is_float32);
```

- [ ] **Step 1: Write the failing unit tests** in `test_bindings.cpp`, on models made by hand (no libclang), each asserting exact text:
  - `rig_types`: each of Decision 7's numbers; `char` as `s8` alone and `*u8` / `[8]u8` as text; `**void`; `[2][3]s32`; `*[4]s32`; a function pointer with names, `(level: s32, text: *u8) -> bool #c_call`, and without, `(s32, *u8) #c_call`; a pointer to one, `*((s32) -> s32 #c_call)`; one returning one, `(s32) -> ((s32) -> s32 #c_call) #c_call`.
  - `enum_type_rule`: clang's `unsigned int` with values 0..5 gives `enum s32`; with 0x80000000 `enum u32`; `unsigned char` gives `enum u8`; and the constants follow the enum.
  - `names_reserved`: `context` and `cast` become `context_`, `cast_`; a field `context` beside a field `context_` becomes `context__`; `string`, `u8` (another type), `Any`, `Context`, `OS`, `array_add`, `size_of` get `_`; `typedef unsigned char u8;` is left out and its uses are `u8`; a function `context` is `context_ :: (...) #foreign lib "context";`.
  - `names_collide`: `struct stat` and `stat()` give Decision 12's message; `--library` `Vector2` beside a struct `Vector2` gives its other message.
  - `record_naming`: Decision 9's typedef merging (`Pair_t`), a tag kept with an alias when a declaration names `struct Pair_s` too, `Anon_pos`, an incomplete union as `struct {}`.
  - `bitfield_runs`: `Bits` gives `x: s32;`, the comment line, `_bitfields_0: [1]u32;`, `y: s32;`, a comment and `_bitfields_1: [4]u8;` for `z` (B0 12, B1 16, U 1 since `z`'s type is 1 byte), exactly.
  - `skips`: Decision 10's and 11's reasons, each as the header's list line, and the transitive `it uses 'Log', which is skipped`.
  - `float_text`: `3.1415927410125732` as float32 is `3.1415927`, as float64 `3.1415927410125732`; 0.5 is `0.5`; 1e-05 is `1e-05`; 100.0 is `100.0`; 1e+20 is `1e+20`.
  - `string_text`: `a"b\c` + LF + tab gives `"a\"b\\c\n\t"`; a 0x01 byte is skipped.
  - `header_comment`: Decision 15's lines exactly, with `none` and `nothing`, and an argument `-DNAME="a b"` written `"-DNAME=\"a b\""`.
  - `deterministic`: `bindings_text` of one model twice is the same bytes.
- [ ] **Step 2: Write the runner section and the golden cases.** A case `tests/bindings/NAME/` holds `header.h`, an optional `options`, an optional one-line `args`, and one of: `expected.rig`, or the host's `expected.windows.rig` / `expected.linux.rig`; or `expected.err` / the host's `.err`. Copied to `.build/tests/bindings/NAME` (emptied first), the runner runs there `RIG bindings header.h -o out.rig --library NAME [--options options] [-- ARGS...]` (`absolute_path` gives the header by its absolute path and runs from `.build/tests/bindings`, `-o NAME/out.rig`). With an expected `.rig`: exit 0, stdout and stderr empty, `out.rig` equal to it with `@VERSION@` replaced; then the same command again, and the same bytes. With an `.err`: exit 1, stderr equal to it (`@PROJECT@`, `@NO_SUCH_FILE@` as in `tests/libraries`), stdout empty, no `out.rig`. Each case reported as `tests/bindings/NAME`.
- [ ] **Step 3: Run them to see them fail.**
- [ ] **Step 4: Implement** Task 3's interface and `command_bindings`' writing. Then generate each golden, read it line by line against Decisions 6-12 and 15, and commit it only once it's right. The `raylib` golden must be one `expected.rig` for both hosts (Fact 6; it can't be, Limitation 7, so it is one file for each host), with the skipped list of Fact 6's macros, `TraceLogCallback` and `SetTraceLogCallback`, and nothing else.
- [ ] **Step 5: Add the package scripts' `rig bindings` check** (Task 1, Step 6) now that `resource_headers` exists.
- [ ] **Step 6: Spec 10.10's translation part, 9.3's rows; CONTRIBUTING's Tests.**
- [ ] **Step 7: Run everything on both hosts.** Expected: all pass, the shared goldens identical on both.
- [ ] **Step 8: Commit:** `Translate C declarations to Rig and test the output`.

### Task 4: The layout check: the output checked as Rig before it's written

**Spec sections:** 10.10: the check (Decision 13), its messages; 9.3's rows.

**Files:**
- Create: `src/bindings_check.cpp` (after `bindings.cpp` in `src/all.cpp`).
- Modify: `src/bindings.h`, `src/bindings.cpp` (`command_bindings` checks before writing).
- Modify: `tests/unit/test_bindings.cpp`.
- Create: `tests/bindings/layout_packed/` (`#pragma pack(1)`), `layout_aligned/` (`__attribute__((aligned(16)))` on a field, and on Windows `__declspec(align(16))`: the same header through `#ifdef _WIN32`), `bitfield_shared_unit/` (`struct { char c; unsigned a:3; }`, which Decision 9's rule can't keep: an alignment error), `names_tag_and_function/`, `names_library/`, each with its `expected.err` (or the host's).

**Interfaces:**
- Consumes: Task 3's `bindings_text`, the model's clang sizes and offsets.
- Produces:
```cpp
// bindings.h
// Checks `text`, the bindings of `b` to be written to `output`, as Rig (Decision 13): loads and checks a
// virtual program that declares `library` and #loads the text, prints its diagnostics if any, then compares
// every bound record's size, alignment and field offsets with clang's. False with *error the last line to
// say (Decision 13's messages, no "rig: error: ", several lines joined by "\n" for several structs).
bool bindings_check(Arena *a, const Bindings *b, String output, String library, String text, String *error);
```

- [ ] **Step 1: Write the failing tests.**
  - Unit: `check_accepts` (a model of raylib's `Color`, `Vector2`, `Camera3D` and an anonymous-member struct checks clean); `check_size` (a hand-made record whose clang size is 5 but whose fields Rig lays out in 8: Decision 13's size message); `check_offset` (clang's offset of `i` 8 bits: the offset message, in bytes); `check_align`; `check_type_option` (Task 5 adds the `type` size message here); `check_diagnostics` (a model whose text Rig refuses, a field typed with an unknown name: the diagnostics, then the message).
  - Runner: the five error cases above. `layout_packed`'s `expected.err` is exactly `rig: error: header.h's 'Packed' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Packed\n`, and no `out.rig` is left (nor an `out.rig.tmp-*`).
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Implement** `bindings_check` (Fact 9). Map each `Ast_Struct` of the loaded `#load`ed file to its `Bind_Decl` by Rig name; walk C's named fields through anonymous members with `type_find_member` and `type_path_offset`; a `_bitfields_N` field's C offset is its B0. Free the check's arena and compile-time world before writing.
- [ ] **Step 4: Run everything on both hosts.** Expected: all pass, every golden of Task 3 still written (each checks clean).
- [ ] **Step 5: Spec 10.10, 9.3.**
- [ ] **Step 6: Commit:** `Check bindings' layouts against clang's before writing`.

### Task 5: The options file

**Spec sections:** 10.10: the options (Decision 14); Appendix A: **A.5 The bindings options file**, Decision 14's grammar, with the sentence that it is read line by line as `rig.lock` is; 9.3's rows.

**Files:**
- Modify: `src/bindings.h`, `src/bindings.cpp` (parse, then apply after the header is read and before naming), `src/bindings_check.cpp` (the `type` size check).
- Modify: `tests/unit/test_bindings.cpp`.
- Create: `tests/bindings/options/` (`skip`, `skip struct`, `type` on a parameter, an unnamed parameter `argN`, `return` and a field, `rename` of a function, a type, a macro, an enum member; golden), and error cases `options_unknown/`, `options_words/`, `options_not_declared/`, `options_twice/`, `options_reserved/`, `options_type_size/`, `options_type_refused/`, each with `expected.err`.

**Interfaces:**
- Produces:
```cpp
// bindings.h
enum Option_Kind { OPTION_SKIP, OPTION_TYPE, OPTION_RENAME };
struct Bindings_Option {
    Option_Kind kind;
    s32 line;               // from 1, for messages
    String tag;             // "struct", "union", "enum" or empty (skip, rename)
    String name;            // C_NAME, or FUNC / STRUCT for type
    String member;          // type: PARAM, FIELD or "return"
    String value;           // type: the Rig type; rename: RIG_NAME
};
// Reads the options file's text (Decision 14). `shown` is its name as messages give it (the path as given).
// False with *error "FILE:LINE: ..." (no "rig: error: ").
bool bindings_read_options(Arena *a, String shown, String text, Array<Bindings_Option> *options, String *error);
// Applies them to the model read from the header. False with *error for a name the header doesn't declare,
// a member it hasn't, or a kind mismatch (Decision 14's messages).
bool bindings_apply_options(Arena *a, Bindings *b, String shown, Array<Bindings_Option> options, String *error);
```

- [ ] **Step 1: Write the failing tests.**
  - Unit: `options_read` (every form of the grammar; blank and `#` lines; CRLF; a BOM; tabs) and `options_errors` (each of Decision 14's file messages, with its line number); `options_apply` on a hand-made model (each kind, `skip` making a user of the skipped type skipped, `rename` reaching `#foreign`'s string, `type` reaching the text) and `options_apply_errors`.
  - Runner: the cases above. `options_type_size` gives `rig: error: options:2: 'f.x' is a 4-byte 'int' in C, but 'u8' is 1 byte\n`. `options_type_refused` (`type S.x Missing`, a name Rig doesn't know) is the case that covers `bindings_check`'s own printing, which no unit test reaches (`check_diagnostics` reads `bindings_check_quiet`): its `expected.err` holds the diagnostic, with its source line and caret, at `out.rig`'s place, then `rig: error: the bindings of header.h don't check as Rig (above); ...`, and `out.rig` is left as it was.
- [ ] **Step 2: Run them to see them fail.**
- [ ] **Step 3: Implement.** The options file is read and parsed before libclang is loaded; applied after the header is read. The header comment's `options:` line names its file name and each option's skip says `skipped by NAME:LINE`.
- [ ] **Step 4: Run everything on both hosts.** Expected: all pass.
- [ ] **Step 5: Spec 10.10, A.5, 9.3.**
- [ ] **Step 6: Commit:** `Read rig bindings' options file: skip, type and rename`.

### Task 6: Programs that call through bindings, `#run`, the debuggers, and the docs

**Spec sections:**
- 7.6 **Libraries**: a sentence that a module's declarations may be written by `rig bindings` (section 10.10), as raylib's are.
- 10.10: `#run` and the debugger (Decision 18), the platform files (Decision 20) with the module's `#if OS` example.

**Files:**
- Modify: `tests/runner.cpp`: a `tests/libraries` case may hold `bindings`: each line, `[windows:|linux:] WORDS...`, is `RIG bindings WORDS...` run in the copy right after it's made, before `rig check`, on that host only when prefixed; it must exit 0 and print nothing, and the file after its `-o`, which it writes over in the copy, must equal the committed one in `tests/libraries/NAME` (read before the run, or from the case's directory), `@VERSION@` replaced. Update the header description (`runner.cpp:211-264`) and `CONTRIBUTING.md`.
- Create: `tests/libraries/bindings_program/`:
  - `modules/thing/thing.h`, `modules/thing/lib/thing.c`, `modules/thing/thing.options`, `modules/thing/module.rig` (`thing :: #library "lib/thing"; #load "thing.rig";`), the committed `modules/thing/thing.rig`;
  - `bindings`: `modules/thing/thing.h -o modules/thing/thing.rig --library thing --options modules/thing/thing.options`;
  - `libraries`: `modules/thing/lib/thing both modules/thing/lib/thing.c`; `builds`: `: ` and `--dynamic thing : thing`;
  - `main.rig`, `expected.build.out` (a top-level `#run` calling `thing_add(.{1, 2}, .{3, 4})` through the dynamic library and printing it), `expected.out`;
  - `debug.cdb`, `debug.gdb` and their `.expect`s.
  The header exercises every rule a program can feel: a struct by value both ways, a struct constant from `CLITERAL`-style macro passed to C (`thing_sum_color(RED)` returning 230 + 41 + 55 + 255), an enum's untyped constant to an `int` parameter (`thing_key(KEY_A)`) and, by `type`, an enum-typed parameter (`thing_key_typed(.KEY_A)`), a callback `#c_call` procedure C calls back, a variadic sum (`thing_sum(3, cast(s32) 1, cast(s32) 2, cast(s32) 3)`), an opaque handle opened and closed, a struct with an anonymous union that C fills and Rig reads by member, a struct with bit-fields between `x` and `y` that C fills and Rig reads `x` and `y` from, a keyword-named function `context` called as `context_`, a renamed and a skipped function, string and float macros printed.
- Create: `tests/libraries/bindings_per_platform/`: `lib/sizes.h` (`struct Sizes { long l; int i; }; long sizes_twice(long x); unsigned long sizes_size(void);`), `lib/sizes.c`, `bindings` (`windows: lib/sizes.h -o sizes_windows.rig --library sizes` and `linux: lib/sizes.h -o sizes_linux.rig --library sizes`), both committed outputs, `main.rig` (`sizes :: #library "lib/sizes";` and Decision 20's `#if OS`), `libraries`, `builds`, `expected.out` (`size_of(Sizes)` agreeing with `sizes_size()` on each host, printed as text that is the same on both, since a libraries case has one `expected.out` and `expected.build.out`: only its `.err` files have host variants, `read_case_expectation`, `runner.cpp:5176`).
- Modify: `docs/rig-spec.md`; `site/features.md:43` (C interop: `rig bindings` writes a header's declarations as Rig with libclang, which ships with Rig, structs checked against clang's layouts); `README.md` one line after `:87`: `- **C bindings:** \`rig bindings raylib.h -o raylib.rig --library raylib\` writes a C header's declarations as Rig, through the libclang that ships with Rig.`.

- [ ] **Step 1: Write the failing cases.**
  - `debug.gdb`: break in a Rig procedure `show` that takes the anonymous-union struct and the enum, `run`, `info args`, `print value`; `.expect`: `kind = `, the union's member names, `KEY_A`. `debug.cdb`: `bp main!show` (the program's own procedure; both builds' programs are named `main`), `g`, `dv /t`, `dx value`; `.expect` the same names.
  - `expected.out` and `expected.build.out` as listed; the interpreted run (`case_interpreted_test`) covers every call through the dynamic library.
- [ ] **Step 2: Run them to see them fail** (the runner doesn't read `bindings` yet).
- [ ] **Step 3: Implement the runner's `bindings` step.** Generate the committed outputs on each host (`bindings_per_platform`'s `sizes_linux.rig` on Linux, pulled back into the Windows worktree), read them against the Decisions, commit.
- [ ] **Step 4: Docs** as listed.
- [ ] **Step 5: Run everything on both hosts, then the release builds, the package scripts and the site build** (Global Constraints). Expected: all pass, debuggers PASS. Put both archives' sizes (`dist/rig-windows-x64.zip`, `dist/rig-linux-x64.tar.gz`, against v0.5.0's in Fact 1) in the PR's body (Settled 2).
- [ ] **Step 6: Commit:** `Call C through generated bindings, in #run and debuggers`.

## Not in this plan

- The raylib module, its build, options file and committed bindings (#259). This plan gives #259 the generator, the `type` option for its enums, raylib.h bound identically on both hosts but for `GetFileModTime`'s `long` result (Fact 6, Decision 8, Limitation 7), and libclang in the archives.
- C++ headers, Objective-C, and macOS (non-goals).
- C's global variables (Rig has no foreign variables), function-like macros, and bit-fields as fields of their own.
- Generating both platforms' files from one host (the target's system headers aren't on the other host).
- An `#assert`-style check in the generated file itself: the layout check runs in the generator, once, against clang's own numbers.

## Limitations found

1. **The release archives grow more than the design's 30-40 MB on Linux.** libclang is 89 MB on Windows (+33 MB zipped) but 221 MB on Linux (+61 MB gzipped, Fact 1), so `rig-linux-x64.tar.gz` goes from 85 MB to about 147 MB. (Question 3.)
2. **The issue's `libclang.so.23` doesn't exist.** The pinned archive's library is `libclang.so.23.1.5` with SONAME `libclang.so.23.1`. (Question 2.)
3. **A C enum's integer type isn't one type across hosts** (Fact 5). Taken literally, every raylib enum would be `enum s32` on Windows and `enum u32` on Linux, and raylib would need two files. Decision 8 picks the type from the values instead. (Question 1.)
4. **Updating a developer's LLVM is a 2.9 GB download** (both archives), since `get_llvm` deletes the archive after extracting.
5. **On Linux, `rig bindings` needs `libz.so.1`** (libclang's dependency). Nothing else in Rig does.
6. **Bit-fields keep their bytes, not their names.** A program reads them by masking `_bitfields_N` itself, and a bit-field sharing a storage unit with a field before it (Decision 9) is a layout error to skip.
7. **raylib 6.2's bindings differ between the hosts** (found in Task 3; Fact 6 was wrong). `long GetFileModTime(const char *fileName);` returns `s32` on Windows and `s64` on Linux, so the `raylib` golden is two files, which differ in that line alone, and Settled 1's "raylib.h is one file for both hosts" doesn't hold. #259's module needs `raylib_windows.rig` and `raylib_linux.rig`, loaded by the system (spec 4.9), or must skip `GetFileModTime` with the options file; a single committed `raylib.rig` that CI regenerates on both hosts would fail on one of them.

## Questions for the maintainer

1. **What integer type does a C enum get?** clang gives every raylib enum `int` on Windows and `unsigned int` on Linux (Fact 5); the two are passed identically.
   - **(a) clang's type, as the issue's words read.** raylib's bindings then differ between the hosts and need two files, which section 10 expected not to need.
   - **(b) From the values (Decision 8):** `s32` when they all fit in `int`, as C's enumeration constants are `int` (C17 6.7.2.2), `u32` when one doesn't, and a fixed or non-32-bit type as it is. raylib's bindings are one file.
   - **(c) `u32` whenever no value is negative.** Also one file, but every raylib enum becomes unsigned, unlike C's constants.
   - **Recommendation: (b).** The plan implements it.
2. **libclang's file name on Linux.** The issue says `libclang.so.23`, which the archive doesn't have (Fact 1). Loaded by its path, any name works.
   - **(a) `libclang.so.23.1`, its SONAME.** The name the library calls itself.
   - **(b) `libclang.so.23`, as the issue says**, renamed when copied.
   - **Recommendation: (a).** One constant to change if not.
3. **The Linux archive's size.** It grows by about 61 MB, to about 147 MB (Limitation 1).
   - **(a) Accept it.**
   - **(b) Switch the Linux archive to `.tar.xz`**: libclang compresses to 39 MB, so the archive would be about 110 MB. `install.sh`, `test_install.sh`, `site/install.md`, the release workflow and the asset name change, and users need `xz`.
   - **(c) Ship libclang as a separate download** that `rig bindings` asks for. The archives stay as they are; the issue's "both release archives carry it" changes.
   - **Recommendation: (a)** in this issue, with (b) as a later one if the size matters.
4. **raylib.h as a test now?** raylib's latest release is 6.2 (2026-10-15); the task named 5.5. Both bind cleanly.
   - **(a) Vendor raylib 6.2's `raylib.h` (zlib licence, its `LICENSE` beside it) as `tests/bindings/raylib`**, generated with `-nostdlibinc`, one expected file for both hosts. It proves Fact 6 now; #259 replaces it with the module's own (and pins whatever is latest then).
   - **(b) Leave raylib to #259**, testing the generator on test headers alone.
   - **Recommendation: (a),** with 6.2. The plan includes it in Task 3; dropping it removes one case.
5. **The VS Code grammar.** "Done when" asks for it updated, but `rig bindings` adds no syntax (Decision 19).
   - **(a) No change.**
   - **(b) A small grammar for options files** (`*.options`? the file has no fixed extension now) colouring `skip`, `type`, `rename` and comments.
   - **Recommendation: (a).**

## Settled by the maintainer

Answered on 2026-12-03:

1. **Enum integer type:** taken from the values (`s32` when every member fits in `int`, else the smallest type that fits), so raylib.h is one file for both hosts.
2. **libclang in the release:** shipped beside `rig` in both archives. On Linux, the release packaging strips it (`strip`, as #281 will do for `rig` and `ld.lld`), and the PR gives both archives' sizes. No `.tar.xz` and no separate download.
3. **Linux file name:** `libclang.so.23.1`, its real SONAME; rig loads that name.
4. **raylib:** raylib 6.2's `raylib.h` is vendored now (zlib licence, with its licence text) as a generator test with golden output on both hosts; #259's module uses 6.2 too.
5. **VS Code grammar:** unchanged (the command adds no syntax). This one was the plan's recommendation, taken as is.
6. **LLVM deps:** the maintainer allows re-running `get_llvm` on the main checkouts' deps (`C:\dev\rig\deps\llvm-windows` and `~/rig/deps/llvm-linux`) once Task 1's script change exists. Do it from the worktree's script with `RIG_LLVM_DIR` pointing at those deps, once per host, and don't run it again after that.
