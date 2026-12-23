# raylib

raylib is [raylib](https://www.raylib.com) 6.2, a C library for games and graphics, with its bindings for Rig (spec 10.11). It ships with rig, so a program imports it by its name (spec 2.14), and calls raylib's functions by their C names:

```rig
#import "raylib";

main :: () {
    InitWindow(800, 450, "Rig and raylib");
    SetTargetFPS(60);
    while !WindowShouldClose() {
        BeginDrawing();
        ClearBackground(RAYWHITE);
        DrawText("Hello from raylib", 190, 200, 20, DARKGRAY);
        DrawCircleV(GetMousePosition(), 20, MAROON);
        EndDrawing();
    }
    CloseWindow();
}
```

raylib's window is GLFW's, with OpenGL 3.3: on Windows, Win32's and Windows' own OpenGL; on Linux, X11's, through an X server (XWayland on a Wayland desktop), with the system's `libGL.so.1` and `libX11.so.6`; on macOS, Cocoa's and macOS's own OpenGL. OpenGL is loaded when the window opens. Sound is loaded when `InitAudioDevice` is called: on Linux it needs ALSA's `libasound.so.2` or PulseAudio's `libpulse.so.0`, which a desktop has. Without either, raylib plays to a silent device, and `IsAudioDeviceReady()` is still true. On macOS it is the system's CoreAudio.

## Static or dynamic

The library is `raylib :: #library "lib/raylib";` (spec 7.6), the files in `lib/` beside `module.rig`: `raylib.lib` and `raylib.dll` on Windows, `libraylib.a` and `libraylib.so` on Linux, `libraylib.a` and `libraylib.dylib` on macOS.

- `rig build game.rig` links raylib statically, so the program needs nothing beside it. On Windows it imports only system DLLs (`user32`, `gdi32`, `winmm`, `shell32`, and the C runtime's `ucrtbase` and `kernel32`), nothing of Visual Studio or the Windows SDK, and on macOS only the system's frameworks and libraries.
- `rig build game.rig --dynamic raylib` links the dynamic library instead, and copies it next to the program: `raylib.dll` on Windows, `libraylib.so.620` on Linux, the name the program asks the loader for (its SONAME, raylib's API version), where the program finds it by its `RUNPATH` of `$ORIGIN`, and `libraylib.dylib` on macOS, by its rpath of `@executable_path` (spec 10.6). Ship the program with that file beside it.
- A build program's workspace does the same with its build options: `o.dynamic = string.["raylib"];` (spec 7.9).

## `#run`

A `#run` calls raylib's functions while compiling, through the dynamic library, whether the program links raylib statically or not (spec 7.6): those that need no window, as raylib's colour and collision functions:

```rig
#import "raylib";

RED_HSV :: #run ColorToHSV(RED);
```

A function that needs a window, or the OpenGL context one makes, would open it while compiling: leave those to `main`. `rig check` reads no library file unless a `#run` calls raylib.

## Its names

The module's public names are `raylib.h`'s, as `rig bindings` writes them (spec 10.10), in `raylib_windows.rig`, `raylib_linux.rig` and `raylib_macos.rig`: the structs (`Color`, `Vector2`, `Rectangle`, `Camera3D`, ...), the enums, with each member also a constant of its own (`KEY_SPACE`, `FLAG_WINDOW_RESIZABLE`), the colours and the other macros' constants (`RED`, `RAYWHITE`, `PI`), and the 618 functions, each with C's types, an `int` as `s32` (so `IsKeyDown(KEY_SPACE)`, as in C). Two declarations are left out: `TraceLogCallback`, the type of a callback that takes a `va_list`, which Rig can't pass, and `SetTraceLogCallback`, which takes one; the files' header comments list them, with the macros left out. And `raylib`, the library itself, is public, so a program may declare others of its exports, such as rlgl's, `rlDrawRenderBatchActive :: () #foreign raylib;`.

The system libraries raylib calls (`opengl32`, `gdi32`, `winmm`, `user32` and `shell32` on Windows; `GL`, `X11`, `m`, `pthread`, `dl` and `rt` on Linux; the frameworks `Cocoa`, `IOKit`, `QuartzCore`, `CoreVideo` and `OpenGL` on macOS) are the module's own, `#scope_module`: a program doesn't see them.

### With Basic

raylib's `PI` is 3.1415927, `float32`'s nearest value, and Basic's (`modules/Basic`) is `float64`'s nearest, 3.141592653589793; both are untyped constants. A program that imports both may use neither as `PI`: `'PI' is both Basic's (at ...) and raylib's (at ...); import one by name, as in B :: #import "Basic";` (spec 2.14). Everything else of the two is used as ever. Import one by name as well, and name its `PI` through it:

```rig
#import "Basic";
#import "raylib";
R :: #import "raylib";

main :: () {
    angle: float32 = R.PI / 4;
    print("{}\n", angle);
}
```

## Where `lib/` comes from

The release archives carry `lib/`. In a checkout of Rig's repository, `scripts\get_raylib.bat` or `scripts/get_raylib.sh` builds it from raylib's source with rig's own clang (`CONTRIBUTING.md` says what they need); git ignores it. Without it a raylib program checks, but doesn't build, and its `#run`s that call raylib fail.

## The bindings

`raylib_windows.rig`, `raylib_linux.rig` and `raylib_macos.rig` are written by `rig bindings` from `raylib.h`, raylib 6.2's own, with `raylib.options`; never edit them. They're one file a system because raylib.h's `GetFileModTime` returns a `long`, which is 4 bytes on Windows and 8 on Linux and macOS: it's `s32` in the first and `s64` in the others; besides that, only the `--target` their header comments name differs. `module.rig` loads the one for the system it's built for. Each is written on any system, since clang reads the header as the system `--target` names would (spec 10.10). From this directory:

```text
rig bindings raylib.h -o raylib_windows.rig --library raylib --options raylib.options -- -nostdlibinc --target=x86_64-pc-windows-msvc
rig bindings raylib.h -o raylib_linux.rig   --library raylib --options raylib.options -- -nostdlibinc --target=x86_64-pc-linux-gnu
rig bindings raylib.h -o raylib_macos.rig   --library raylib --options raylib.options -- -nostdlibinc --target=arm64-apple-macos14.0
```

`-nostdlibinc` keeps the system's own headers out: raylib.h needs only clang's, beside `rig`. Run them again after a change to `rig bindings`, to `raylib.options` or to `raylib.h`, and commit what they write. The tests (`bin/run-tests`, on every system and in CI) write the files the same way and compare them with these, byte for byte, but for the version on the first line, which a release changes: a difference fails, naming its first line.

## Licence

raylib is under the zlib licence, in `LICENSE` beside this file, which goes wherever the module goes. It lets a program that links raylib, statically or not, be shipped under any licence, on its three conditions: raylib's origin isn't misrepresented, an altered raylib is marked as such, and the notice stays in raylib's source. The libraries also hold code raylib bundles under licences of its own, among them cgltf's, qoi's and par_shapes' MIT licence, which asks that its notice go with every copy: `NOTICES`, beside this file, has those notices, so a program that links raylib is shipped with them too.
