# Dynamic

Dynamic loads shared libraries at run time, with the same names and the same signatures on Windows, Linux and macOS. A library a program declares with `#library`, `#system_library` or `#system_framework` (spec 7.6) is linked when it is built; Dynamic is for one it finds while it runs: a plugin, or a library the system may not have. It is written in Rig over the system's own calls: kernel32's `LoadLibraryW`, `GetProcAddress` and `FreeLibrary` on Windows, and the C library's `dlopen`, `dlsym` and `dlclose` on Linux and macOS. It ships with rig, so a program imports it by its name (spec 2.14), beside Basic, with `#import "Dynamic";`.

A library loaded here is a **C library**, a `.dll`, a `.so` or a `.dylib`, built by any tool that makes one. `rig build` makes executables only, so a plugin can't be written in Rig yet; this is the host's half, which loads a library and calls what it exports.

## What it gives

- `Library :: struct { handle: *void; }` — a loaded library: kernel32's `HMODULE` on Windows, `dlopen`'s `void*` on Linux and macOS, a pointer here, and the system's to keep. A zeroed `Library`, `handle` null, is one that isn't loaded. The value is the system's; load, look up and unload with the procedures below, and never read the handle itself.
- `library_load(path: string) -> Library, bool` — loads the library the path names and gives it, or a `Library` that isn't loaded and false when the system refuses one. The path is a file name or a library's name on the system's search path, as the system takes it; on Windows it goes to `LoadLibraryW` as UTF-16, so a path with a character outside the system's ANSI code page still names the file it says. An empty path is refused, as it names nothing, and so is one with a zero byte in it, since C would see a shorter path. Each load is a reference the system keeps until `library_unload` gives it back, so loading a library already loaded gives another reference to the same one.
- `library_symbol(lib: Library, name: string) -> *void` — the address of the loaded library's exported function `name`, or null when the library isn't loaded or has no such symbol. The caller casts the `*void` to the `#c_call` procedure type the function is and calls it; a runtime string does not reach C on its own, so the module copies the name for the system and gives it back.
- `library_unload(lib: Library) -> bool` — gives one reference to the loaded library back and says whether the system took it; a `Library` that isn't loaded gives false and does nothing. A symbol cast and called from the library must not be used after this and the library's last reference is gone: its code is gone with it.
- `library_error(allocator: Allocator = context.allocator, ...) -> string` — the text of the last error this module's calls ran into: the system's message for the error code the failed call set on Windows, `dlerror`'s text on Linux and macOS. It is a copy in memory from the allocator given, the context's unless another is, for the caller to give back with `free(err.data, allocator)`, with no line break at its end; the empty string when the last call succeeded, or when the module refused it itself without asking the system: an empty path, a zero byte, a `Library` that isn't loaded. Reading the error clears it. Read it after a `library_load`, `library_symbol` or `library_unload` that gave a failure, before anything else of the thread's runs, since the error is the thread's last one and another call may set another.

## Using it

A symbol is a `*void` until the program says what it is. Cast it to the procedure type the exported function has — written with `#c_call`, the C convention, as a library's functions are called — and call it:

```rig
#import "Basic";
#import "Dynamic";

main :: () {
    #if OS == .WINDOWS {
        lib, ok := library_load("kernel32.dll");
        if !ok { return; }
        get_tick_count := cast(() -> u32 #c_call) library_symbol(lib, "GetTickCount");
        print("{} ticks since the system started\n", get_tick_count());
        library_unload(lib);
    } else {
        #if OS == .MACOS { MATHS :: "libm.dylib"; } else { MATHS :: "libm.so.6"; }
        lib, ok := library_load(MATHS);
        if !ok { return; }
        sqrt := cast((float64) -> float64 #c_call) library_symbol(lib, "sqrt");
        print("sqrt(144) = {}\n", sqrt(144.0));       // 12.0
        library_unload(lib);
    }
}
```

The procedure type in the cast is the function's, exactly: its arguments and its result, in the order and the types C gives them, with `#c_call` after them. A `#c_call` value is called with C's convention and is given no context. A symbol the library hasn't is null, and Rig checks a procedure value is not null just before the call, so calling a missing symbol ends the program with a clear message rather than jumping to no address.

## A plugin, the whole way

The module is the host's half. A plugin is a C library that exports a function a Rig program loads and calls — the library is built by any tool that produces a `.dll`, a `.so` or a `.dylib`, and the host finds its entry point by name:

```c
// plugin.c — built as plugin.dll, plugin.so or plugin.dylib
#ifdef _WIN32
__declspec(dllexport)   // a DLL exports only what it says it does
#endif
int plugin_add(int a, int b) { return a + b; }
```

```rig
#if OS == .WINDOWS { PLUGIN :: "./plugin.dll"; } else #if OS == .MACOS { PLUGIN :: "./plugin.dylib"; } else { PLUGIN :: "./plugin.so"; }

lib, ok := library_load(PLUGIN);
if ok {
    // C's int is 32 bits, an s32; Rig's int is 64.
    add := cast((s32, s32) -> s32 #c_call) library_symbol(lib, "plugin_add");
    print("3 + 4 = {}\n", add(3, 4));
    library_unload(lib);
}
```

What a plugin may do is what C may do: it shares the program's address space, so a plugin that crashes takes the program with it, and one that keeps state must be given and take it through its functions, since the host and the plugin have no shared types. A plugin written in Rig would need `rig build` to make shared libraries, which it does not yet; until it does, plugins are C libraries, and this module is how a Rig program reaches them.

## When a load fails

A failed `library_load` gives false and a `Library` that isn't loaded, and `library_error` gives the system's reason — the code's message on Windows, `dlerror`'s text on Linux and macOS:

```rig
lib, ok := library_load("no_such_library");
if !ok {
    err := library_error();
    print("could not load: {}\n", err);
    free(err.data);
}
```

Read the error right after the failure, before anything else of the thread's runs: on Windows it is the thread's last-error code, and another call may set another, and on Linux and macOS `dlerror`'s text is cleared by the next `dlopen`, `dlsym` or `dlclose`.

## Testing

`rig test tests/dynamic/dynamic.rig`, from the repository's root, runs the module's tests, under the Testing module's memory debugger: a library the system already has loaded, one of its functions called, in a `#run` too, each kind of failure, and that the error text is the last call's and no older one's. `tests/libraries/dynamic_plugin` builds a plugin in C and calls it. `bin/run-tests` runs both on every system.
