# The raylib module Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `#import "raylib";` opens a window. raylib 6.2 ships with Rig in `modules/raylib`:
- its static and dynamic libraries are built from raylib's source by Rig's pinned clang;
- its bindings are written by `rig bindings` and committed with their options file;
- it links statically by default and dynamically with `--dynamic raylib`;
- a `#run` calls its functions that need no window;
- the release archives carry it, with raylib's zlib licence.

**Architecture:**
- **No compiler change.** `#library`, `#system_library`, `--dynamic`, the `#run` loader (#257) and `rig bindings` (#258) do everything. This issue adds files, scripts, tests, CI and docs (Facts 6-9).
- **`scripts/get_raylib.bat` / `.sh`** download the pinned source tarball and check its SHA-256. They compile raylib's seven sources with the pinned clang and write the libraries to `modules/raylib/lib/`, which git ignores. They also copy `raylib.h` and `LICENSE` beside the module, where both are committed.
- **`modules/raylib/`:**
  - `module.rig` declares `raylib :: #library "lib/raylib";`, public, and loads `raylib_windows.rig` or `raylib_linux.rig` by `OS`;
  - after `#scope_module`, it declares the system libraries for each system;
  - the two bindings files differ only in `GetFileModTime`'s `long`. Both are written on either host with `-- --target=...`, so one host checks both (Fact 5).
- **Tests:**
  - The runner always checks the committed bindings: it regenerates both files and compares them, on both hosts.
  - The runner's new section, `tests/raylib/`, builds two programs static and `--dynamic raylib`, runs them, and interprets, checks and debugs one of them.
  - These programs need the libraries, plus on Linux `libGL` and `libX11`, and for the window a display. They SKIP without them unless `RIG_RAYLIB_TESTS=required`.
  - Windows gets a software OpenGL from Mesa's llvmpipe: `scripts/get_mesa.bat` fetches mesa-dist-win's `opengl32.dll` and `libgallium_wgl.dll`, and the runner copies them next to the window test's programs. Linux uses Xvfb in CI, or WSLg locally, with `LIBGL_ALWAYS_SOFTWARE=1`.

**Tech Stack:** cmd and POSIX sh scripts, Rig (module, tests, example), C-style C++23 (`tests/runner.cpp`), GitHub Actions YAML, Markdown.

**Spec:** GitHub issue #259 (`gh issue view 259 </dev/null`). Its Decisions are binding, with the version settled by the maintainer as **raylib 6.2**. Also binding are `docs/superpowers/specs/2026-11-29-milestone-6-libraries-design.md` section 10 and its Scope, Non-goals and Anti-goals; one anti-goal binds this plan directly: "A raylib program that needs Visual Studio or the Windows SDK to be built". Read `docs/rig-spec.md` 2.14, 7.6, 10.1, 10.6, 10.8 and 10.10, and the plans `2026-12-02-library-and-system-library.md` (#257) and `2026-12-03-bindings-generator.md` (#258).

## Global Constraints

- **Base:** `main` at `ab36a64e` (#258 merged as #282). Every `file:line` below was read there.
  - Branch `issue/259-raylib-module`, worktree `C:\dev\rig-wt\259` (WSL: `~/rig-wt/259`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-04-raylib-module.md`.
- **Pins:**
  - raylib `6.2`: `https://github.com/raysan5/raylib/archive/refs/tags/6.2.tar.gz`, SHA-256 `df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee`. Both hosts computed the same hash.
  - raylib's SONAME number is `620`, raylib's own `RAYLIB_API_VERSION`.
  - Mesa for Windows, tests only: mesa-dist-win `26.3.1`, `https://github.com/pal1000/mesa-dist-win/releases/download/26.3.1/mesa3d-26.3.1-release-msvc.7z`, SHA-256 `64e84cf13d67dd354640bf443ed0445e6a83afd06a5729f0750b3744d633b3f1`.
  - LLVM stays 23.1.5. No new LLVM tool: the `.a` is written by binutils' `ar` (Fact 4).
- **Nothing of Visual Studio or the Windows SDK is linked into a raylib program** (spec 10.6). `get_raylib.bat` compiles raylib against the SDK's and the UCRT's headers, as any library's C may be compiled (spec 10.6, "C built against the Windows SDK's headers"). It then links `raylib.dll` against Rig's own `ucrtbase`/`kernel32` import libraries and import libraries made from the system DLLs, never the SDK's `.lib`s.
- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth, and each task changes it in the commit that changes the behaviour. The changes are 2.14 (`:319`, `:555`), 10.1 (`:5765`), 10.6 (`:6098`), 10.10 (`:6533`), and a new **10.11 The raylib module** before Appendix A (`:6648`). No grammar, directive or command changes.
  - `site/features.md` (a new bullet after C interop, `:43`), `site/install.md` (`:76-77`, Requirements `:198-204`), exactly one new `README.md` line (after `:88`), `CONTRIBUTING.md` (Building `:9-37`, Tests `:90-115`, Releasing `:126-148`), and `third_party/README.md`.
  - The VS Code grammar doesn't change: there's no new directive. Its check still runs.
  - Every new script, runner function and rule gets a comment in its file's style: what it does, its edge cases, and why. Fix any comment this change makes wrong, such as the package scripts' headers, `third_party/README.md:18`, and `runner.cpp:1649`'s "as raylib's will be (#259)" above `sdk_compile_command`.
- **Both hosts, debug and release, for every commit.** Run Windows before the push and Linux right after. The debugger, network and raylib tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\259`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\259\build.bat
    cmd /c C:\dev\rig-wt\259\scripts\get_raylib.bat   # once Task 1 exists, and whenever the script changes
    $env:RIG_MESA_DIR = 'C:\dev\rig-wt\259\deps\mesa-windows' # filled once by scripts\get_mesa.bat (Task 4); never under C:\dev\rig
    $env:RIG_CACHE = 'C:\Users\nunol\AppData\Local\Temp\claude\rig259-cache'
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS='required'; $env:RIG_NETWORK_TESTS='required'; $env:RIG_RAYLIB_TESTS='required'; .\bin\run-tests.exe
    node editors/vscode/test/check.js
    ```
  - **Linux** (WSL, `~/rig-wt/259`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/259 issue/259-raylib-module`. `get_raylib.sh` needs X11's headers, which are installed (Settled 1). Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/259 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux RIG_CACHE=$HOME/rig-scratch/cache259
    ./build.sh && scripts/get_raylib.sh
    bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    $(ls -d ~/.vscode-server/bin/*/node | head -1) editors/vscode/test/check.js
    EOF
    ```
    WSLg sets `DISPLAY=:0`, and the window test runs there under llvmpipe (Fact 7). `~/rig/bin` is stale (it has no `rig bindings`), so always build in the worktree.
  - **Before the final review:**
    - `build.bat release` and `./build.sh release`, each followed by both test programs;
    - one run on each host without `RIG_RAYLIB_TESTS`, and with `modules/raylib/lib` renamed away, to see the SKIPs (Task 3 Step 6);
    - both package scripts (Task 5);
    - `cd site && npm ci && npm run docs:build`.
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #259`, then `## Changed` (the release notes, kept current by every task), then `## Limitations`. Label `library`, milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then a blank line and an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - Mention no assistant, tool or session anywhere: no `Co-Authored-By`, no trailers, no session links, in code, docs, commits or the PR.
  - A reviewer checks each task before the next starts, and an independent review of the whole branch runs before the PR is marked ready.
    - Every code and test finding is fixed, minor ones included, and so is any wrong comment.
    - Doc polish never holds the PR: it becomes `documentation` issues.
- **Release notes** (`## Changed`), extended by each task:
  - New: the raylib module. `#import "raylib";` opens a window. raylib 6.2 ships with Rig in `modules/raylib`, built from raylib's source by Rig's pinned clang, with its bindings written by `rig bindings`.
  - New: a raylib program links raylib statically, and `rig build --dynamic raylib` links `raylib.dll` / `libraylib.so.620`, copied next to the program. On Windows it needs nothing of Visual Studio or the Windows SDK.
  - New: a `#run` calls raylib's functions that need no window, such as `ColorToHSV`.
  - New: `examples/raylib_window.rig`.
  - New: the release archives carry `modules/raylib`, with raylib's libraries, `raylib.h` and its zlib licence. Each archive grows by about 2 MB.
  - New: `scripts/get_raylib.bat` and `get_raylib.sh` build raylib for a checkout, and `scripts/get_mesa.bat` fetches the software OpenGL the Windows tests use.
  - Spec: 10.10 says how one system writes the other's bindings, with `-- --target=...`.
  - Tests: a new `tests/raylib` section, gated by `RIG_RAYLIB_TESTS=required`. CI installs X11's headers, Xvfb and Mesa, and runs the tests under `xvfb-run`.
  - Removed: `tests/bindings/raylib`. The module's own check covers it (Decision 7).

## Facts (read and probed at `ab36a64e`, 2026-12-04)

The probes are in the scratchpad's `probe259plan/` on Windows and in `~/rig-scratch/p259` on WSL. `C:\dev\rig` and `~/rig` were only read. For Linux, `rig` was built from a clone at `ab36a64e` in `~/rig-scratch/rig259`.

1. **The version.** raylib's releases are 6.2 (2026-10-15), 6.0 and 5.5, so 6.2 is the latest. The tarball is 53 MB; its `src/` and `LICENSE` come to 15 MB. Its `src/raylib.h` and `LICENSE` are byte for byte `tests/bindings/raylib/header.h` and `LICENSE`. raylib is Zlib-licensed, and mesa-dist-win is MIT.
2. **raylib's own build** (`src/Makefile`):
   - The desktop target is `PLATFORM_DESKTOP_GLFW` with `GRAPHICS_API_OPENGL_33` (`:72`, `:243`).
   - The sources are `rcore rshapes rtextures rtext rmodels raudio rglfw` (`:736-765`). `rglfw.c` compiles GLFW in, Win32 or X11 (`rglfw.c:64-70`).
   - `RAYLIB_API_VERSION = 620`, and the SONAME is `libraylib.so.620` (`:79`, `:602`).
   - Linux uses `-D_DEFAULT_SOURCE`, not `_GNU_SOURCE`, so glibc doesn't redirect `strtol` to `__isoc23_*` (`:358-366`). Windows adds `-DUNICODE` (`:399-401`).
   - The shared build adds `-DBUILD_LIBTYPE_SHARED`, which makes `RLAPI` `__declspec(dllexport)` on Windows and `visibility("default")` elsewhere (`raylib.h:101-113`). On Linux it also adds `-fvisibility=hidden` (`:470-472`).
   - The release flags are `-O1 -fno-strict-aliasing -Wno-missing-braces` (`:383`, `:406-410`).
3. **Windows build, proven.** The pinned `clang++.exe -x c --target=x86_64-pc-windows-msvc -std=c99 -O2 -fms-runtime-lib=dll -fno-stack-protector -w -DPLATFORM_DESKTOP_GLFW -DGRAPHICS_API_OPENGL_33 -DUNICODE -D_CRT_SECURE_NO_WARNINGS -I src -I src/external/glfw/include` compiles all seven sources. clang finds the SDK and Visual Studio's headers itself.
   - Two object sets are needed: one plain, for the static library, and one with `-DBUILD_LIBTYPE_SHARED`, for the DLL.
   - `lld-link /lib` makes `raylib.lib` (3,819,738 B).
   - `lld-link /dll /noentry /nodefaultlib /noimplib /machine:x64` links the second set with:
     - an object defining `int _fltused = 0x9875;`. It's the only name left undefined, as for the runner's DLLs (`runner.cpp:1224-1240`);
     - import libraries of `opengl32 gdi32 winmm user32 shell32`, made by `scripts/def_from_dll.ps1` plus `lld-link /lib /def:`;
     - `ucrtbase.lib` and `kernel32.lib`, made from `runtime/*.def`.

     The result, `raylib.dll`, is 1,886,208 B.
   - Nothing asks for `__security_cookie`, `_tls_index` or the POSIX names. stb's thread-locals are off (`rtextures.c:140`).
   - `raylib.dll` imports only `gdi32 winmm user32 shell32 ucrtbase kernel32`. GLFW loads `opengl32.dll` at run time. The DLL exports raylib's functions and GLAD's symbols (2,085 exports), as upstream's does.
   - Gzipped, the two are 1,239,191 and 822,281 B.
4. **Linux build, proven** (WSL, Ubuntu 26.04).
   - The pinned `clang -std=c99 -O2 -fPIC -fvisibility=hidden -fno-strict-aliasing -w -D_DEFAULT_SOURCE -DPLATFORM_DESKTOP_GLFW -DGRAPHICS_API_OPENGL_33 -D_GLFW_X11 -DBUILD_LIBTYPE_SHARED` compiles all seven. One object set serves both libraries.
   - It needs X11's headers: `X11/Xlib.h`, `XKBlib.h`, `Xatom.h`, `Xresource.h`, `cursorfont.h`, `keysym.h`, `Xcursor/Xcursor.h`, and `extensions/{Xrandr,Xinerama,XInput2,shape}.h`. These come from `libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev`, none of which the maintainer's WSL has. The probe used their `.deb`s, extracted with `dpkg-deb -x` into scratch.
   - Only `XCheckTypedEvent XConvertSelection XFree XGetWindowProperty XInternAtom XSync` are left undefined from X11, used by rcore's clipboard. GL is reached through GLFW at run time.
   - The pinned LLVM keeps no `llvm-ar` (`build.sh:148-149`), so `ar rcsD` (binutils) writes `libraylib.a` (3,358,136 B).
   - `deps/llvm-linux/bin/lld -flavor gnu -shared -z defs --as-needed -soname libraylib.so.620` links `libraylib.so` (2,249,448 B) from the objects and `libGL.so.1 libX11.so.6 libm.so.6 libc.so.6 /lib64/ld-linux-x86-64.so.2`. `-z defs` passes, so nothing is left unresolved. Its NEEDED are `libX11.so.6 libm.so.6 libc.so.6`.
   - Gzipped, the two are 1,017,827 and 928,435 B.
   - **glibc:** built on 26.04 (glibc 2.43), `libraylib.so` needs `GLIBC_2.43`, through libm's `sqrtf`, `atan2f`, `acosf` and `asinf`. `bin/rig` itself needs only `GLIBC_2.38`. CI's and the release's Linux runner is `ci-vm-rig`, which is Ubuntu **noble** (24.04, glibc 2.39): its apt log shows `noble`, and `vars.CI_RUNNER` is `ci-vm-rig`. So the release's `.so` will need at most 2.39. A static raylib links the user's own glibc.
5. **The bindings** (`rig bindings` at `ab36a64e`):
   - `-- -nostdlibinc --target=x86_64-pc-windows-msvc` and `--target=x86_64-pc-linux-gnu` write byte-identical files on both hosts. Windows' SHA-256 is `66e015e1…` and Linux's `a1d194fa…`.
   - The two differ only in `GetFileModTime :: (fileName: *u8) -> s32` (Windows) or `-> s64` (Linux), and in the `clang arguments:` line. That's raylib 6.2's `long`, which spec 10.10 (`:6533`) already names.
   - The output has 618 foreign procedures and no renames. It skips only the function-like and empty macros, `TraceLogCallback` (va_list) and `SetTraceLogCallback`.
   - An options file holding only comments is accepted. It's named in the comment's third line and changes nothing else.
   - Against Basic and Preload, the only shared public name is `PI`: both are untyped constants, Basic's `math.rig:110` float64's nearest value, raylib's float32's. Spec 2.14's "Two imports" rule (`:407`) makes a use of it an error only when the program imports both.
6. **The module's shape, proven on both hosts.**
   - `#scope_module` inside an `#if` branch is `#scope_module can't be in an #if's branch, for now`.
   - `raylib :: #library "lib/raylib";` comes first, then an `#if` that loads one bindings file, then `#scope_module`, then an `#if` of the system libraries. That shape works, and the private system libraries are still linked.
   - Static: Windows imports `ucrtbase kernel32 user32 winmm gdi32 shell32`. Linux NEEDED is `libGL libX11 libm libpthread libdl librt libc`.
   - `--dynamic raylib` copies `raylib.dll` / `libraylib.so.620`, with `RUNPATH $ORIGIN`, and the program imports only `raylib.dll` besides the C runtime.
   - `HSV :: #run ColorToHSV(...)` runs through the dynamic library, from a static build too.
   - A test program calling `ColorToHSV`, `ColorFromHSV`, `GetCollisionRec` and `CheckCollisionRecs` (16-byte structs both ways) and `TextFormat` (variadic) prints the same compiled, `--dynamic` and interpreted (`bin/unit-tests --interpret`), on both hosts. Its output is under Decision 9.
   - The same program with `#import "Basic";` added, ending with `print("Basic and raylib in one program\n");`, builds and prints that line after the others, on Windows, in a pipe.
   - `gdb` shows `print h` as `{x = 240, y = 1, z = 1}`, and `ptype h` as `struct Vector3 {float32 x; ...}`. cdb wasn't probed.
7. **A window, proven.**
   - The probe draws into a render texture, `LoadRenderTexture`, `BeginTextureMode`, `ClearBackground(BLUE)`, `DrawRectangle(0, 0, 32, 64, RED)`, `EndTextureMode`, which flushes raylib's batch. It reads the pixels back with `LoadImageFromTexture` and `GetImageColor`.
   - It prints `left 230 41 55 right 0 121 241` with `FLAG_WINDOW_HIDDEN`, under each of these:
     - the native NVIDIA driver;
     - Mesa 26.3.1's llvmpipe beside the program on Windows, static and dynamic;
     - WSLg's X server through d3d12;
     - WSLg with `LIBGL_ALWAYS_SOFTWARE=1`, which is llvmpipe, static and dynamic.
   - Each run took about 0.5 s.
   - **Windows Mesa needs `GALLIUM_DRIVER=llvmpipe`.** Without it Mesa took the GPU through D3D12, and a program that only opened and closed a window hung in `CloseWindow` until killed.
   - Xvfb couldn't be tried in WSL: it isn't installed, and the extracted package lacks `xkbcomp`.
8. **Without the libraries:**
   - `rig check` of a program that only calls raylib works, since a check needs no library files.
   - `rig check` with a raylib `#run` fails: `#run can't call 'ColorToHSV': raylib has no dynamic library here (looked for …\modules\raylib\lib/raylib.dll)`.
   - `rig build` fails: `there's no library '…\lib/raylib' (looked for …/raylib.lib and …/raylib.dll)`.
   - On Windows both messages mix `\` and `/` (Not in this plan).
   - `rig build -o dir/prog` fails at the link when `dir/` doesn't exist: `ld.lld: error: cannot open output file`. The runner makes its directories first.
9. **The pipeline today:**
   - CI is Linux-only by policy (`ci.yml:1-2`). Its job is `linux` (`ci.yml:11-93`), with `sudo apt-get install` already used for gdb (`:44-48`). Its slim Debian run (`:59-73`) has no X11 and no GL.
   - The release's Windows job is GitHub's `windows-latest`, which needs no debugger (`release.yml:178-254`). In both release jobs `Pack` (`:146-147`, `:227-228`) comes before the tests, and the Linux job's gdb step (`:153-154`) after `Pack`.
   - The package scripts copy `modules` whole (`package_windows.bat:72`, `package_linux.sh:84`), and the installers replace `modules` whole (`site/public/install.sh:391`, `site/public/install.ps1:304`). So shipping needs no installer change.
   - There's no self-hosted Windows runner.
10. **The runner:**
    - Its sections are called from `main` (`runner.cpp:10330-10336`). `report` is at `:4569`, `run_within` at `:925`, and `TIMEOUT` (60 s) at `:702`.
    - `network_required` (`:9269`) and `debugger_required` (`:10121`) are the precedents for a `required` variable.
    - Other helpers: `case_debug_test` (`:5899`), `is_dynamic_library_name` (`:5741`), and `rig_modules`, which is `<rig>/../modules` (`:778`, `module_places_of` `:786`).
    - The environment for every child is set in `main` (`:10243-10267`): `_putenv_s` / `setenv`.
    - The runner includes `src/common.cpp`, `base.cpp` and `os_*.cpp` (`:675-685`). `system_library_find` (`src/library.h:92`) is rig's own lookup of `libNAME.so[.N]` in spec 10.6's directories.
11. **There is no `examples/` directory.** "Beside the other examples" therefore means `examples/raylib_window.rig`, the first one. Fact 6's build of a draft of it works.

## Decisions this plan makes

1. **Where things live:**
   - **`modules/raylib/` (committed):**
     - `module.rig`;
     - `raylib_windows.rig` and `raylib_linux.rig`;
     - `raylib.options`;
     - `raylib.h` and `LICENSE`: raylib 6.2's, byte for byte, written by `get_raylib`;
     - `README.md`.
   - **`modules/raylib/lib/` (git-ignored, `/modules/raylib/lib/` in `.gitignore`):**
     - `raylib.lib` and `raylib.dll` (Windows);
     - `libraylib.a` and `libraylib.so`, SONAME `libraylib.so.620` (Linux).
   - **`scripts/get_raylib.bat`, `scripts/get_raylib.sh`** and **`scripts/get_mesa.bat`.**
   - **Tests:**
     - `tests/raylib/colors.rig`, `colors.out`, `colors.gdb`, `colors.cdb` and their `.expect`s;
     - `tests/raylib/window.rig` and `window.out`.
   - **`examples/raylib_window.rig`.**
2. **`module.rig`**, exactly this order (Fact 6):
   ```rig
   raylib :: #library "lib/raylib";
   #if OS == .WINDOWS { #load "raylib_windows.rig"; } else { #load "raylib_linux.rig"; }
   #scope_module
   #if OS == .WINDOWS {
       opengl32 :: #system_library "opengl32";  gdi32 :: …;  winmm :: …;  user32 :: …;  shell32 :: …;
   } else {
       GL :: #system_library "GL";  X11 :: …;  m :: …;  pthread :: …;  dl :: …;  rt :: …;
   }
   ```
   - The system libraries are the issue's, in its order, one per line, with a header comment saying why each system needs them.
   - `raylib` stays public, so a program may declare raylib's other exports with `#foreign raylib`, such as rlgl's `rlDrawRenderBatchActive`.
3. **Two bindings files, not one `raylib.rig`.** raylib 6.2's `long` makes them differ (Fact 5). Spec 10.10 already prescribes one file per system, under `#if`. Neither alternative is acceptable:
   - a `type GetFileModTime.return s64` is refused on Windows, where `long` is 4 bytes;
   - `skip GetFileModTime` loses a function.

   The README names both files and says why.
4. **Both files are written with an explicit `--target`, on either host** (Fact 5):
   ```
   rig bindings raylib.h -o raylib_windows.rig --library raylib --options raylib.options -- -nostdlibinc --target=x86_64-pc-windows-msvc
   rig bindings raylib.h -o raylib_linux.rig   --library raylib --options raylib.options -- -nostdlibinc --target=x86_64-pc-linux-gnu
   ```
   So Linux-only CI checks both. Spec 10.10's "One file for each system" (`:6533`) gains one paragraph: the words after `--` may name another target, as `--target=x86_64-pc-linux-gnu`, which writes that system's bindings, since what the header means is clang's.
5. **The options file holds only comments**, saying that raylib.h needs no option and why. `rig bindings` leaves out `TraceLogCallback` and `SetTraceLogCallback` itself, and keeps C's `int` parameters, with each enum's members as top-level constants (design section 9). The issue asks for the file to be committed, so a later option has its place.
6. **The check ignores the version on line 1.**
   - The committed files' first line says `made by rig bindings 0.5.0`, and the release commit turns `VERSION` into `0.6.0`.
   - So the runner compares the written file and the committed one byte for byte, except the text between `rig bindings ` and the next `:` on line 1. Every other byte counts, the clang arguments and the options file's name included.
   - The README says so.
7. **`tests/bindings/raylib` goes.** Its header is `modules/raylib/raylib.h` (Fact 1). The module's check is stronger: it covers both targets on both hosts, with the real options file, on the files the module loads. The per-host default case stays covered by `numbers` and `enums_wide`. Update `CONTRIBUTING.md:105` and `third_party/README.md:18`.
8. **How the libraries are built** (Facts 3 and 4):
   - **Common:**
     - `-std=c99 -O2 -fno-strict-aliasing -w`. `-O2` rather than upstream's `-O1` because Rig's own runtime and mbedTLS use `-O2`. `-w`: raylib's warnings are upstream's to fix.
     - No `-g`. The design promises no more than a library's own symbols (#257 Debug information).
     - `-DPLATFORM_DESKTOP_GLFW -DGRAPHICS_API_OPENGL_33`.
   - **Windows:**
     - `-x c --target=x86_64-pc-windows-msvc -fms-runtime-lib=dll -fno-stack-protector -DUNICODE`. Not `-D_CRT_SECURE_NO_WARNINGS`, which Fact 3's probe had: upstream's Makefile doesn't define it, and it only silences the UCRT's deprecation warnings, which `-w` silences anyway, so the objects are the same without it;
     - the DLL's set adds `-DBUILD_LIBTYPE_SHARED`;
     - `-fms-runtime-lib=dll` declares the UCRT's functions as `ucrtbase.dll`'s, as spec 10.6's "C built against the Windows SDK's headers" assumes.
   - **Linux:** `-fPIC -fvisibility=hidden -D_DEFAULT_SOURCE -D_GLFW_X11 -DBUILD_LIBTYPE_SHARED`, one object set for both libraries.
   - **Work and outputs:**
     - The work directory is `.build/raylib/`, emptied first.
     - The tarball is downloaded there and deleted when the script ends.
     - The outputs are written only once everything has built, so a failure leaves the old libraries in place.
   - **The `.dll`** is linked as Fact 3 says. Its import libraries are made in `.build/raylib/` by `def_from_dll.ps1` from `%SystemRoot%\System32`, and by `lld-link /lib /def:runtime\ucrtbase.def` (and `kernel32.def`).
   - **The `.so`** is linked by `"$LLVM/bin/lld" -flavor gnu -shared -z defs --as-needed -soname libraylib.so.620`. Its system libraries are found by path in the first of spec 10.6's five directories that has both `libc.so.6` and `libm.so.6`.
   - **Checks first:**
     - `get_raylib.sh` checks every Fact 4 header and `ar` before compiling. A missing one stops it with the apt line (Task 1).
     - `get_raylib.bat` finds Visual Studio as `build.bat:203-211` (`:find_msvc`) does, duplicated with a comment naming its twin.
   - The scripts honour `RIG_LLVM_DIR` as `get_llvm` and the builds do.
9. **The tests** (`tests/raylib/`, runner section `raylib_tests`, after `bindings_case_tests` at `runner.cpp:10333`):
   - **The bindings check:** `modules/raylib/raylib_windows.rig is what rig bindings writes` and the Linux twin. They always run, since they need only libclang and `-nostdlibinc`.
   - **`colors.rig`** imports Basic and raylib. Fact 5's `PI` clash is an error only when used, and this program shows the two coexist. It declares `RED_HSV :: #run ColorToHSV(Color.{255, 0, 0, 255});` and prints, through libc's `printf`:
     ```text
     #run: 0 1 1
     blue: 240 1 1
     green: 0 255 0 255
     overlap: 5 5 5 5, collide 1
     7 raylib
     ```
     followed by `Basic and raylib in one program`, printed with Basic's `print`. Fact 6 proved the five lines above on both hosts. The runner:
     - runs `rig check` on it;
     - builds it static and `--dynamic raylib` and runs both;
     - interprets it with `bin/unit-tests --interpret`;
     - runs `colors.gdb` / `colors.cdb` on both builds. The script breaks after `green :=` (the first line where both locals are set), prints `blue` and `green`, a `Color`, and shows `bt`/`k`.
   - **`window.rig`:**
     - Its steps: `SetTraceLogLevel(LOG_WARNING)`, `SetConfigFlags(FLAG_WINDOW_HIDDEN)`, `InitWindow(64, 64, …)`, then 3 frames, each drawing Fact 7's render texture and clearing the screen to `GREEN`. Then `LoadImageFromTexture`, and the pixels at (8, 8) and (56, 8). Then the screen's (8, 8), read with `LoadImageFromScreen` *before* the last `EndDrawing`, while the cleared back buffer is defined. Then unload and `CloseWindow`.
     - On a wrong pixel or a window that isn't ready, it prints why and calls `exit(1)`.
     - The runner builds it static and `--dynamic raylib` and runs both. It isn't interpreted: an interpreted window would open in `unit-tests`, beside which no Mesa is.
   - **Builds:**
     - Each goes to `.build/tests/raylib/NAME/static/NAME` or `NAME/dynamic/NAME`, each program's two directories emptied (`os_remove_tree`) and made first (Fact 8). Shared directories would break the next check: `window`'s Mesa DLLs, copied beside it, would be in `colors`' `static/` on the next run.
     - After `--dynamic`, the directory holds `raylib.dll` / `libraylib.so.620` and no other library. After a static build, it holds none.
     - **What the libraries and programs import**, so a broken `get_raylib` fails a test, not only Task 1's manual check, and a raylib program never needs Visual Studio (Global Constraints). On Windows the runner reads the PE import directory, as `imported_dlls` in `tests/unit/test_link.cpp` does: `modules/raylib/lib/raylib.dll` imports exactly `gdi32.dll winmm.dll user32.dll shell32.dll ucrtbase.dll kernel32.dll` (case ignored); the static `colors.exe` imports none but those six, and the `--dynamic` one none but `raylib.dll`, `ucrtbase.dll` and `kernel32.dll`. On Linux it reads the dynamic section, as `elf_soname` in `src/library.cpp` does, adding DT_NEEDED (1): `libraylib.so`'s SONAME is `libraylib.so.620` and its NEEDED are exactly `libX11.so.6`, `libm.so.6` and `libc.so.6`.
     - Every built program runs by its absolute path, prints its `.out` exactly, writes nothing to stderr, and exits 0, all within `TIMEOUT`. The interpreted run has `INTERPRETED_TIMEOUT`, as `case_interpreted_test` does.
   - **Gates:**
     - `RIG_RAYLIB_TESTS=required` makes every unmet need a failure, `WHY (RIG_RAYLIB_TESTS is required)`. Otherwise the program is `SKIP tests/raylib/NAME: WHY`, counted as skipped.
     - Both programs need the host's two files in `rig_modules/raylib/lib`. Otherwise: `modules/raylib/lib has no raylib.dll; run scripts\get_raylib.bat` (`.sh` on Linux).
     - On Linux they also need `system_library_find` (Fact 10) to find `GL` and `X11`. Otherwise: `there's no system library 'X11' here (raylib needs X11 and GL)`.
     - `window` also needs a display. On Linux that's a non-empty `DISPLAY` (`DISPLAY isn't set; run the tests under xvfb-run`). On Windows it's Mesa's two DLLs in `RIG_MESA_DIR`, or else `deps/mesa-windows` (`there's no Mesa in DIR; run scripts\get_mesa.bat`).
   - **Software rendering, always:**
     - At the section's start the runner sets `GALLIUM_DRIVER=llvmpipe` on Windows (Fact 7) and `LIBGL_ALWAYS_SOFTWARE=1` on Linux, for every child. Neither variable affects other tests.
     - On Windows Mesa's two DLLs are copied next to each window program, never next to `bin/`. Windows looks for `opengl32.dll` in the program's directory first, as it isn't a KnownDLL.
   - **The example:** `examples/raylib_window.rig` gets `rig check` (`examples/raylib_window.rig checks`), always. It loops until the window closes, so it's never run.
10. **Linux displays:** CI wraps both end-to-end steps in `xvfb-run -a -s "-screen 0 1024x768x24"`. Locally, WSLg's `DISPLAY` serves, with llvmpipe forced (Fact 7), so Xvfb isn't needed in WSL.
11. **CI and the release:**
    - **The `ci.yml` `linux` job:**
      - The gdb step becomes `System packages`: `gdb libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev xvfb libgl1 libglx-mesa0 libgl1-mesa-dri`.
      - A `Cache raylib` step caches `modules/raylib/lib`, keyed `raylib-6.2-linux-${{ hashFiles('scripts/get_raylib.sh', 'scripts/get_llvm.sh') }}`. It and `Get raylib` come after `System packages`, since `get_raylib.sh` needs the X11 headers.
      - A `Get raylib` step runs on a miss: `scripts/get_raylib.sh && git diff --exit-code -- modules/raylib`. That proves the committed `raylib.h` and `LICENSE` are the pinned release's.
      - A `raylib's glibc` step, after `Build` and `Get raylib`, always runs, cache hit or not. It makes the same comparison `package_linux.sh` makes: the highest `GLIBC_x.y` of `libraylib.so` against `bin/rig`'s (`objdump -T`), failing as the package script would. CI never runs the package scripts, so without this step noble's result would first show in the release's dry run after merge.
      - Both end-to-end steps get `RIG_RAYLIB_TESTS: required` and `xvfb-run`.
      - The slim Debian run passes nothing, and its raylib programs SKIP (no X11). Its bindings check still runs.
    - **`release.yml`:**
      - Linux gets the same packages, cache and `Get raylib`, all before `Pack`: its `gdb` step (`:153-154`), which today runs after `Pack`, becomes `System packages` and moves before `Get raylib`, since `get_raylib.sh` needs the X11 headers and the package script's `colors.rig` check links `GL` and `X11`. Its tests get `xvfb-run` plus `RIG_RAYLIB_TESTS: required`.
      - Windows gets `Get raylib` (`call scripts\get_raylib.bat`) before `Pack`.
      - Windows also gets a cached `deps/mesa-windows` from `call scripts\get_mesa.bat` (key `mesa-26.3.1-${{ hashFiles('scripts/get_mesa.bat') }}`), and `RIG_RAYLIB_TESTS: required` on its tests (Question 2).
    - **The package scripts:**
      - They refuse to pack without the host's two library files, saying `run scripts/get_raylib.sh first`.
      - They copy `modules` as now.
      - Each checks the archive with one more build: the unpacked rig builds `tests/raylib/colors.rig` static and `--dynamic raylib`, and each must print `colors.out`. That proves the shipped libraries, their `#run` and the copy.
      - `package_linux.sh` also refuses a `libraylib.so` whose highest `GLIBC_x.y` (`objdump -T`) is above `rig`'s own, so raylib never raises the release's glibc floor (Fact 4).
12. **Mesa for Windows** (the builder's choice, per the issue):
    - The source is mesa-dist-win's MSVC release. `scripts/get_mesa.bat` downloads it into `deps\`, checks it with `certutil`, and extracts `x64/opengl32.dll` and `x64/libgallium_wgl.dll` with Windows' `tar.exe`, which reads `.7z`. They go to `%RIG_MESA_DIR%`, or else `deps\mesa-windows`, flat, and the archive is deleted.
    - It's only for tests: it's never packed and never committed.
    - `third_party/README.md` gets a paragraph, and so does CONTRIBUTING.

## Review Focus

1. **A checkout without the libraries**, such as a fresh clone or a worktree where `get_raylib` hasn't run. The raylib programs must SKIP and name the script, never fail with Fact 8's link error. With `RIG_RAYLIB_TESTS=required`, the run fails with that reason. The bindings check still runs. Task 3 Step 6 pins it.
2. **The committed bindings drifting**, from a later change to `rig bindings`, a hand edit, or `raylib.h` moving to another release. The check must fail and name the README's commands. A version bump alone must not fail it (Decision 6). Task 2 Step 2 pins both: one changed byte fails, a changed version on line 1 passes.
3. **Machines without graphics**, such as CI's slim Debian run (no `libX11`), a Linux with no `DISPLAY`, or a Windows without Mesa. They must SKIP, and never hang. On Windows a missing `GALLIUM_DRIVER` would pick D3D12 and could hang (Fact 7). The runner sets it, and `TIMEOUT` bounds every run. Task 4 Step 5 runs with `DISPLAY` unset and with `RIG_MESA_DIR` pointing at an empty directory.
4. **A release packed without raylib, or with a `.so` that needs a newer glibc than `rig`.** The package scripts refuse both (Decision 11). Task 5 Step 3 runs `package_linux.sh` once with `lib/` renamed away.
5. **A program importing Basic and raylib.** It must build, and `colors.rig` does. A use of `PI` there is Rig's two-imports error, which the module README states with its fix: `R :: #import "raylib";`, then `R.PI`. Task 2 adds that README paragraph, and Task 3's `colors.rig` imports both.

---

### Task 1: `get_raylib` builds raylib into `modules/raylib/lib`

**Files:**
- Create:
  - `scripts/get_raylib.bat` and `scripts/get_raylib.sh` (mode 100755);
  - `modules/raylib/raylib.h` and `modules/raylib/LICENSE`, written by the script.
- Modify:
  - `.gitignore`: `/modules/raylib/lib/`, with a comment;
  - `CONTRIBUTING.md` Building (`:9-37`): a paragraph on `get_raylib`, its requirements (the six `-dev` packages and `ar` on Linux; on Windows, Visual Studio's C++ workload, as `build.bat` needs), and that it's needed to run raylib programs from a checkout, and its tests;
  - `third_party/README.md`: raylib's source, licence and where its copies are.

**Interfaces:**
- Produces:
  - `modules/raylib/lib/{raylib.lib,raylib.dll}` and `{libraylib.a,libraylib.so}`, with SONAME `libraylib.so.620`;
  - `modules/raylib/raylib.h` and `LICENSE`, identical to `tests/bindings/raylib/header.h` and `LICENSE`;
  - exit 0 and a last line `raylib 6.2 is in modules/raylib/lib`.

- [ ] **Step 1: Write `get_raylib.sh`**, in `get_mbedtls.sh`'s style: `set -e`, Decision 8's work directory `.build/raylib/` (emptied first, not a `mktemp` one) with `get_mbedtls.sh`'s two traps deleting the tarball when the script ends, `curl -fL`, `sha256sum -c`, and a header comment listing what it builds and why. Its order:
  1. Check the headers and `ar`.
  2. Download and check the tarball.
  3. Extract `raylib-6.2/src` and `raylib-6.2/LICENSE`.
  4. Compile the seven sources in parallel. Each runs in the background and every `wait` status is checked.
  5. Write `ar rcsD .build/raylib/libraylib.a` and the `.so`.
  6. Move both into `modules/raylib/lib/`, and copy `raylib.h` and `LICENSE`.

  The missing-header message is: `get_raylib.sh: X11's development headers are missing (X11/Xlib.h); on Debian and Ubuntu: sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev`.
- [ ] **Step 2: Write `get_raylib.bat`**, in `get_llvm.bat`'s style: `curl.exe -fL`, `certutil`, `%SystemRoot%\System32\tar.exe`, and `:find_msvc`. It writes `fltused.c` with `echo`, makes the seven import libraries, compiles both object sets, and runs `lld-link /lib` and `/dll` (Decision 8). Every step is followed by `|| goto failed`.
- [ ] **Step 3: Run both** (Global Constraints). Expected on Windows: exit 0, `raylib.lib` about 3.8 MB and `raylib.dll` about 1.9 MB, and `git status` showing `modules/raylib/raylib.h` and `LICENSE` new.
  - The pinned LLVM keeps no `llvm-objdump.exe` (its `bin` has only `clang++.exe`, `libclang.dll`, `lld-link.exe` and `llvm-config.exe`), so use Visual Studio's `dumpbin /imports modules\raylib\lib\raylib.dll` (from a developer prompt) or a separately installed LLVM's `llvm-objdump -p modules\raylib\lib\raylib.dll | findstr "DLL Name"`: either lists only `gdi32 winmm user32 shell32 ucrtbase kernel32`. The runner's `raylib_library_test` makes the same check on every run.
  - Expected on Linux: `readelf -d modules/raylib/lib/libraylib.so` shows `SONAME [libraylib.so.620]` and NEEDED `libX11.so.6 libm.so.6 libc.so.6`.
  - Both hosts: `cmp modules/raylib/raylib.h tests/bindings/raylib/header.h` succeeds.
- [ ] **Step 4: See them fail cleanly.**
  - Run `get_raylib.sh` where a header is missing. WSL has the packages now (Settled 1), so use a scratch copy of the script (under `~/rig-scratch`) that checks for `X11/NoSuchHeader.h`. Expected: the Step 1 message, exit 1, and `lib/` untouched.
  - Corrupt the pinned SHA by one digit in a scratch copy of the script. Expected: `doesn't match the pinned checksum`, exit 1.
- [ ] **Step 5: Run the full test commands on both hosts.** Nothing has changed yet, so all pass. Commit, push and update `## Changed`: `Build raylib 6.2 from source with get_raylib`.

### Task 2: The module, its bindings, and their check

**Files:**
- Create:
  - `modules/raylib/module.rig`;
  - `raylib_windows.rig` and `raylib_linux.rig` (from Decision 4's commands);
  - `raylib.options` and `README.md`.
- Delete: `tests/bindings/raylib/` (Decision 7).
- Modify:
  - `tests/runner.cpp`: its header comment (after `:302`), the new section, and `main`;
  - `docs/rig-spec.md` `:319`, `:555`, `:5765`, `:6533`, and a new 10.11;
  - `CONTRIBUTING.md:105` and the Tests list;
  - `third_party/README.md:18`.

**Interfaces:**
- Consumes: Task 1's `modules/raylib/raylib.h`.
- Produces:
  - `static String raylib_bindings_test(Arena *a, String rig, const char *file, const char *target)`. It runs Decision 4's command for `file`, with `rig_modules`' `raylib/raylib.h` and `raylib/raylib.options` by absolute path and `-o .build/tests/raylib/FILE`, the directory made first, since rig bindings won't write into a missing one (`bindings_write_failure_test`). It returns `{}` when rig exits 0 with nothing printed and the file equals the committed one under Decision 6. Otherwise it says why, naming the first differing line and `run the commands in modules/raylib/README.md`.
  - `static bool same_but_bindings_version(String written, String committed)`, Decision 6's comparison.
  - The two report names: `modules/raylib/raylib_windows.rig is what rig bindings writes` and `modules/raylib/raylib_linux.rig is what rig bindings writes`.

- [ ] **Step 1: Write the runner's check first**, called after `bindings_case_tests` (`runner.cpp:10333`) from a new `raylib_tests(&a, rig, &passed, &failed)`, which Task 3 extends with `unit_tests` and `&skipped` when it first uses them (`-Wextra`'s `-Wunused-parameter` would warn on them here). Build it, then run `bin\run-tests.exe`. Expected: both checks FAIL, since neither `raylib.options` nor the committed files exist yet: rig bindings' own message for the options file, or the runner's `can't read PATH` (its wording, `runner.cpp:2336`) for the committed file.
- [ ] **Step 2: Write the module's files.**
  - Write `module.rig` (Decision 2) and `raylib.options` (Decision 5).
  - Generate the two bindings files with Decision 4's commands, from `modules/raylib/`.
  - Read them against `tests/bindings/raylib/expected.*.rig`. They must differ only in the comment's lines 1, 3 and 4.
  - Then pin Review Focus 2: change one byte of `raylib_linux.rig`'s body and see its check fail naming the line; change its line-1 version to `9.9.9` and see it pass. Restore both.
- [ ] **Step 3: Write `modules/raylib/README.md`**:
  - what the module is (raylib 6.2, `#import "raylib";`), with a short program;
  - static by default, `--dynamic raylib`, and what is copied;
  - what a `#run` can call;
  - its public names: raylib.h's, as the two files write them, plus `raylib`. The system libraries are `#scope_module`;
  - the `PI` clash with Basic and its fix;
  - where `lib/` comes from: the release, or `scripts/get_raylib.*` in a checkout;
  - regenerating: Decision 4's two commands, and that CI compares them, ignoring line 1's version;
  - the licence.
- [ ] **Step 4: Delete `tests/bindings/raylib/`**, and fix `CONTRIBUTING.md:105` (drop "and `raylib`, whose `GetFileModTime` …" and the closing sentence) and `third_party/README.md:18`. The header now lives in `modules/raylib` and ships in the archives.
- [ ] **Step 5: The spec:**
  - **`:319` and `:555`:** four modules ship with rig. Add `raylib`, raylib 6.2's C library with its bindings (section 10.11). Its README lists no names one by one: they are `raylib.h`'s.
  - **`:5765`:** `libraylib.so.550` becomes `libraylib.so.620`.
  - **`:6533`:** Decision 4's paragraph.
  - **New 10.11 "The raylib module":**
    - the module's files and `module.rig`'s declarations, the system libraries listed per system;
    - the libraries, static and dynamic, with what `--dynamic raylib` copies;
    - built from raylib's source by `scripts/get_raylib.*` with the pinned clang, desktop GLFW and OpenGL 3.3, against the UCRT on Windows. A program needs nothing of Visual Studio or the SDK, and the libraries need only the system's DLLs, `ucrtbase.dll` and `kernel32.dll`;
    - OpenGL is loaded when a window opens, so running a window needs OpenGL 3.3 and, on Linux, an X server;
    - `#run` calls its functions through the dynamic library, and `rig check` needs no library file;
    - the bindings, and how they're regenerated and checked;
    - a project's own `modules/raylib` takes its place;
    - the licence;
    - one ` ```rig fragment ` that imports raylib and draws a frame. `spec_tests` checks fragments with `rig check`, which needs no libraries, as the slim Debian run proves.
- [ ] **Step 6: Run the full commands on both hosts.** Expected: both bindings checks PASS on both. `docs/rig-spec.md:LINE` passes for the new fragment. No `tests/bindings/raylib` line remains. Commit `Add the raylib module and check its committed bindings`. Push, and update `## Changed`.

### Task 3: Raylib programs, static and dynamic, run, interpreted and debugged

**Files:**
- Create: `tests/raylib/colors.rig`, `colors.out`, `colors.gdb`, `colors.gdb.expect`, `colors.cdb` and `colors.cdb.expect`.
- Modify:
  - `tests/runner.cpp`: the header comment, `raylib_tests`, and the helpers below. `#include "../src/library.cpp"`, with what it needs, if that compiles cleanly in the runner; otherwise look in spec 10.6's five directories directly, as `system_library_find` does. What it needs is more than it looks: `library_host_rules` calls `linux_libc_candidates`, which is in `src/link.cpp`, and `library.cpp` includes `link.h`, which includes `llvm_backend.h` and `ir.h`;
  - `CONTRIBUTING.md`: a `tests/raylib/` bullet, and `RIG_RAYLIB_TESTS` beside the debugger and network paragraph.

**Interfaces:**
- Consumes: Task 2's `raylib_tests`, `rig_modules`, `case_debug_test` (or the same steps `debug_test` takes), `is_dynamic_library_name`, `run_within`, `report`, `TIMEOUT`.
- Produces:
  - `static bool raylib_required()`;
  - `static String raylib_unavailable(Arena *a)`: `{}`, or Decision 9's reasons for the libraries and, on Linux, `GL`/`X11`;
  - `static String raylib_program_test(Arena *a, String rig, String unit_tests, const char *name, bool window, bool *debugger_skipped)`; Task 4 adds `String mesa` after `window` (unused here, it would warn under `-Wextra`). It does the check, the two builds, the copied-library checks, the runs, the interpretation (unless `window`) and the debugger (when `NAME.gdb`/`.cdb` exist);
  - `static void raylib_gate(const char *name, String why, s64 *passed, s64 *failed, s64 *skipped)`: SKIP or fail, as Decision 9 says.

- [ ] **Step 1: Write `colors.rig` and `colors.out`** (Decision 9). The program has a header comment saying what each call covers: the `#run` through the dynamic library, 4-byte and 16-byte structs both ways, a variadic call, Basic beside raylib.
- [ ] **Step 2: Write the runner's part for `colors`**, without the debugger. Build, then run it before `get_raylib` in a fresh worktree, or with `lib/` renamed. Expected: `SKIP tests/raylib/colors: modules/raylib/lib has no raylib.dll; run scripts\get_raylib.bat`. With `RIG_RAYLIB_TESTS=required` it is a FAIL with the same reason.
- [ ] **Step 3: With the libraries, run it.** Expected PASS on both hosts:
  - `rig check` prints nothing;
  - `colors/static/` holds no `.dll`/`.so`;
  - `colors/dynamic/` holds exactly `raylib.dll` / `libraylib.so.620`;
  - all three runs print `colors.out`;
  - the libraries and both programs import only what Decision 9 lists.

  Then corrupt `colors.out` by one character and see all three runs report it. Restore it. Then link a copy of `raylib.dll` with Visual Studio's `msvcrt.lib` among its inputs (Windows), or a `libraylib.so` with one more NEEDED (Linux), put it in `lib/`, and see the import check fail. Restore it.
- [ ] **Step 4: The debugger.** Write `colors.gdb` (`break colors.rig:L`, `run`, `print blue`, `print green`, `bt`) and `colors.cdb` (`l+t`, `l+s`, `l+l`, `` bp `colors.rig:L` ``, `g`, `dx blue`, `dx green`, `k`, `q`), where L is the line after `green :=`: at the line after `blue :=`, `green` isn't assigned yet.
  - Generate each `.expect` from the debugger's own output once it's right, keeping only stable pieces (Fact 6 for gdb), as `tests/libraries/debug_frames/debug.*` do.
  - Run with `RIG_DEBUGGER_TESTS=required`: PASS on both builds, on both hosts.
- [ ] **Step 5: Linux's system-library gate.**
  - If `docker` works in WSL, run CI's slim command (`ci.yml:71-73`) in `~/rig-wt/259`. Expected: `SKIP tests/raylib/colors: there's no system library 'X11' here …`, both bindings checks PASS, and no failure.
  - If it doesn't, Task 5 Step 4's CI run is where this is first seen. Say so in the task's report.
- [ ] **Step 6: Review Focus 1 on both hosts:** without `RIG_RAYLIB_TESTS` and with `lib/` renamed, the run passes with `SKIP tests/raylib/colors`. Commit `Test raylib programs static, dynamic, interpreted and debugged`. Push, and update `## Changed`.

### Task 4: A window, on a software OpenGL

**Files:**
- Create: `tests/raylib/window.rig`, `window.out` (`left 230 41 55 right 0 121 241` / `screen 0 228 48`), and `scripts/get_mesa.bat`.
- Modify:
  - `tests/runner.cpp`: `display_unavailable`, the Mesa copy, the environment, and the header comment;
  - `CONTRIBUTING.md`: Mesa, `RIG_MESA_DIR`, and Xvfb or WSLg;
  - `third_party/README.md`: Mesa, test-only.

**Interfaces:**
- Consumes: Task 3's `raylib_program_test` (with `window = true`) and `raylib_gate`.
- Produces:
  - `static String display_unavailable([[maybe_unused]] Arena *a, String *mesa)`: `{}` or Decision 9's reason. On Windows `*mesa` is Mesa's directory, absolute; on Linux `{}`, where `a` may go unused (`[[maybe_unused]]`, as `normalise_newlines` has it);
  - `raylib_program_test` gains `String mesa` after `window`: when it isn't empty, the two DLLs are copied from it (written for both hosts, so the parameter is used on Linux too);
  - `scripts/get_mesa.bat`: exit 0 and `Mesa 26.3.1's llvmpipe is in DIR`.

- [ ] **Step 1: Write `window.rig`** (Decision 9) and `window.out`, then `get_mesa.bat` (Decision 12). Run `cmd /c 'set "RIG_MESA_DIR=C:\dev\rig-wt\259\deps\mesa-windows" && C:\dev\rig-wt\259\scripts\get_mesa.bat'` (the worktree's git-ignored `deps\`, never the main checkout's). The quotes matter: an unquoted `set X=DIR && ...` puts a trailing space in the value. Expected: `opengl32.dll` (139,264 B) and `libgallium_wgl.dll` (61,728,256 B) there.
- [ ] **Step 2: Write the runner's part:**
  - set `GALLIUM_DRIVER=llvmpipe` / `LIBGL_ALWAYS_SOFTWARE=1` at the section's start, in `main`'s way (`runner.cpp:10243-10267`);
  - gate `window` on `raylib_unavailable` and then `display_unavailable`;
  - copy the two DLLs into `window/static/` and `window/dynamic/` after the copied-library check and before the runs.
- [ ] **Step 3: Run it.** Expected PASS: on Windows through Mesa, static and dynamic; in WSL through WSLg with llvmpipe. Then make a scratch copy of `window.rig` that expects `BLUE` at (8, 8), build and run it beside Mesa, and see it print why and exit 1. Delete the copy.
- [ ] **Step 4: The variables matter.** Temporarily remove the `GALLIUM_DRIVER` line on Windows. The run must still end within `TIMEOUT`, PASS or FAIL, never hang the runner. Note what happens in the PR's `## Limitations` if it fails, then restore the line.
- [ ] **Step 5: Review Focus 3.** In WSL with `env -u DISPLAY`, and on Windows with `RIG_MESA_DIR` pointing at an empty scratch directory, expected `SKIP tests/raylib/window: …`, and a FAIL with `RIG_RAYLIB_TESTS=required`. Commit `Test a raylib window on Mesa's software OpenGL`. Push, and update `## Changed`.

### Task 5: CI, the release, and the archives

**Files:**
- Modify:
  - `.github/workflows/ci.yml` (`:44-88`);
  - `.github/workflows/release.yml` (`:132-160`, `:210-241`);
  - `scripts/package_windows.bat` (header `:1-53`, the refusal before `build.bat release` at `:67`, the checks after `:142`);
  - `scripts/package_linux.sh` (header `:1-50`, the refusal before `./build.sh release` at `:57`, the glibc check after `bin/rig version` at `:58`, the checks after `:138`);
  - `CONTRIBUTING.md` Releasing (`:126-148`, the archives' contents);
  - `site/install.md` `:76-77` and Requirements `:198-204`: running a raylib window needs an OpenGL 3.3 driver, and on Linux `libGL.so.1` and `libX11.so.6` (`libgl1 libx11-6`) and an X server;
  - `docs/rig-spec.md:6098`: the archives carry raylib in `modules`, with its libraries and licence.

**Interfaces:**
- Consumes: Tasks 1, 3 and 4's scripts and tests.
- Produces: no new names. Decision 11's steps and checks.

- [ ] **Step 1: The workflows** (Decision 11). Comments in their style say what each step is for. The Windows release job's comment says the window runs on Mesa (Question 2).
- [ ] **Step 2: The package scripts.**
  - Add the refusal before `build.bat release` / `./build.sh release`.
  - Add the `colors.rig` checks, static and `--dynamic raylib` from the unpacked archive. Each compares with `colors.out` through `fc /l` or `cmp`, and the dynamic one's directory must hold the copy.
  - Add Linux's glibc check.
  - Update the headers' contents lists.
- [ ] **Step 3: Run both package scripts on both hosts.** Expected `wrote dist/…`.
  - The zip and tar.gz each grow by about 2 MB: compare with `main`'s.
  - Then rename `modules/raylib/lib` away. Expected: the refusal, and no archive.
  - In WSL the glibc check fails: the local `.so` needs 2.43 (Fact 4). Expected: the refusal names both versions. On noble it should pass. Step 4's CI run proves that through ci.yml's `raylib's glibc` step, since CI doesn't run the package scripts. Note the local failure in the PR.
- [ ] **Step 4: Push and watch CI.** `linux` must show:
  - the packages installed;
  - `Get raylib` (a cache miss), then a hit on a rerun;
  - `raylib's glibc` passing on noble;
  - `tests/raylib/window` PASS under `xvfb-run`;
  - in the slim run, `SKIP tests/raylib/colors … 'X11'` and both bindings checks PASS.

  If Xvfb prints a benign raylib warning on stdout, lower `window.rig`'s log level to `LOG_ERROR` rather than loosening the compare. Commit `Build raylib in CI and the release, and ship it in the archives`. Push, and update `## Changed`.

### Task 6: The example, and the docs

**Files:**
- Create: `examples/raylib_window.rig`.
- Modify:
  - `tests/runner.cpp`: `examples_test`, reported as `examples/raylib_window.rig checks`;
  - `README.md` (one line after `:88`);
  - `site/features.md` (a bullet after `:43`).

**Interfaces:**
- Produces: `static String examples_test(Arena *a, String rig)`. It runs `rig check` on every `examples/*.rig` and expects exit 0 with nothing printed.

- [ ] **Step 1: Write the example:**
  - a header comment, with `rig build examples/raylib_window.rig` and how to end it;
  - `InitWindow(800, 450, "Rig and raylib")`, `SetTargetFPS(60)`, and a `while !WindowShouldClose()` loop drawing text and a circle at `GetMousePosition()`;
  - `CloseWindow()`.

  Write the test and see it pass. Then add a typo to the example and see the test fail with rig's diagnostic. Restore it.
- [ ] **Step 2: Build and run the example by hand** on Windows and in WSL (WSLg). Expected: the window shows and Escape ends it. Its static build needs nothing beside it.
- [ ] **Step 3: The docs:**
  - **README:** `- **raylib:** `#import "raylib";` opens a window: raylib 6.2 ships with Rig, built from source, with bindings written by `rig bindings` ([examples/raylib_window.rig](examples/raylib_window.rig)).`
  - **features.md:** the module, static and `--dynamic`, `#run`, no Visual Studio or SDK, the bindings and their check, and the licence, with the example's main loop as a block.
  - Run `cd site && npm ci && npm run docs:build`. Expected: success.
- [ ] **Step 4: Run the full commands, release builds included** (Global Constraints, before the final review). Commit `Add a raylib example, and the README and features lines`. Push, and update `## Changed`.

## Not in this plan

- **A Windows CI job:** CI is Linux-only by policy. Windows runs the tests locally and in `release.yml`.
- **raymath, rlgl and raygui bindings, and Wayland.** The module binds `raylib.h` only, as the design says. GLFW runs on X11, and XWayland covers Wayland desktops.
- **Audio tests.** miniaudio needs a device. Nothing here plays sound.
- **The mixed separators in #257's messages** (Fact 8: `…\modules\raylib\lib/raylib.dll`). That's a separate `bug` issue to file. This plan doesn't change #257's code.

## Questions for the maintainer

raylib 6.2 is still the latest release (checked 2026-12-04, Fact 1), so the version isn't a question.

1. **Packages in WSL.** `get_raylib.sh` needs X11's headers, which your WSL lacks (Fact 4). The Linux tests need them to build raylib locally.
   - **(a) Install them:** `sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev` (about 2 MB). Xvfb isn't needed, since WSLg gives a display.
   - **(b) Don't install them.** The Linux raylib programs SKIP locally, and only CI runs them. Each push's Linux check is weaker.
   - **Recommendation: (a).**
2. **The window test on GitHub's Windows runner.** It has been proven only on this machine (Fact 7), never on `windows-latest`, which runs only in the release workflow. A release run from a branch isn't possible: `release.yml` refuses anything but `main`.
   - **(a) Require it there (`RIG_RAYLIB_TESTS: required`),** and run the Release workflow as a dry run right after this PR merges. If the hosted image can't open a window, the dry run shows it long before 0.6.0, and a follow-up adjusts it.
   - **(b) Don't require it there.** It SKIPs if Mesa or a window isn't available. The release can't fail on it, but could ship untested on Windows CI.
   - **Recommendation: (a),** with the dry run as the PR's last step after merge.

## Settled by the maintainer

1. **Packages in WSL: (a).** X11's development headers are installed in WSL (`libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev`). The Linux raylib tests run locally, required.
2. **The window test on GitHub's Windows runner: (a).** Windows is verified on the maintainer's machine for every change, with `RIG_RAYLIB_TESTS=required`. The release workflow's Windows job requires the test too (`RIG_RAYLIB_TESTS: required`), and the Release workflow runs as a dry run right after this PR merges.
3. **Two bindings files.** The module commits `raylib_windows.rig` and `raylib_linux.rig`, both generated unchanged, and `module.rig` picks one with `#if OS`, as Decision 3 says. This replaces the issue's single `raylib.rig`, since `GetFileModTime`'s `long` differs between the systems.
