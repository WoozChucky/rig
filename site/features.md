---
title: Features
---

# Features

What works today, as [the specification](/spec/) describes it. The specification is the full account; this page is the tour.

- **Numbers and bools:** integers of every width (`s8` to `s64`, `u8` to `u64`, `int`) with arithmetic, bitwise operators and shifts, which wrap; `float32` and `float64` (`float` is `float32`), IEEE 754's; `bool`, with comparisons, `&&`, `||` and `!`. Casts are checked: `cast(u8) x` stops the program if the number would change, `cast,trunc(u8) x` keeps the low bits, and a float cast to an integer truncates and saturates.
- **Data:** pointers (`*int`, `*x`, `p.*`, `null`, pointer arithmetic, `*void`, `size_of(T)`), structs laid out as C lays them out (`Vec2.{1, 2}`), C's unions (`Value :: union { i: s64; f: float64; }`, every member at offset 0, `Value.{f = 1.5}`) and anonymous `union { ... };` and `struct { ... };` members, whose fields are reached directly (`e.key`), `using` fields (`Player :: struct { using entity: Entity; health: int; }`), whose struct's fields the struct reaches as its own (`p.position`), through a pointer too (`using transform: *Transform;`), a value one letting a `*Player` convert to a `*Entity`, tagged unions, which know which member they hold (`Shape :: union #tagged { circle: Circle; empty: void; }`, `Shape.{circle = c}` or `.empty`; read in a switch with a case for every member or a `case;`, `if s == { case .circle; ... }`, where `it` is the member; tested with `s == .empty`), enums over an integer type (`Mode :: enum { ALLOCATE; FREE; }`, their members `Mode.FREE`, or `.FREE` where the type is known) and sets of flags (`enum_flags`, with `| & ^ ~`), type aliases, the same type under a second name (`Ints :: []int;`, `Cb :: (n: int) -> int;`), generic structs, whose parameters are types and constants (`Map :: struct (K: Type, V: Type)`, `Ring :: struct (T: Type, N: int) { items: [N]T; }`) and whose instances are types (`Map(string, int)`, one type for each set of arguments, program-wide), fixed arrays (`[3]int`, `int.[1, 2, 3]`), views (`[]int`, a count and a pointer), resizable arrays (`[..]int`, which converts to a view of its elements and grows from its own `.allocator`, the context's allocator, taken when it first grows, unless it was given another, with the built-in `array_add`, `array_insert`, `array_pop`, `array_remove_ordered`, `array_remove_unordered`, `array_reserve`, `array_resize`, `array_reset` and `array_free`) and strings (a view of bytes: `s.count`, `s[0]`, `==`), gone over with `for a` or, to change them, `for * a`.
- **Procedures** that return several results (`q, r := divmod(7, 2);`), parameters with default values (`times: int = 2`), which a call may leave out, `#caller_location` among them, the place of each call that leaves its parameter out (`loc: Source_Code_Location = #caller_location`), variadic procedures (`args: ..Any`), whose parameters after the `..` one take their default values, `using` parameters, whose struct's fields the body names directly (`move :: (using e: *Entity, dx: float) { position.x += dx; }`), and procedure values: types such as `(int, int) -> int`, procedures kept in variables, fields and arrays and called through them, and `#c_call` procedures that C can call back; generic procedures, `max :: (a: $T, b: T) -> T`, whose `$T` each call works out from its arguments (`max(1, 2)`, `first(names)` with `first :: (items: []$T) -> T`), compiled once for each set of types and shared by every call that needs it, with `T` a type in the body (`#if T == string`, `size_of(T)`), and types and constants given as parameters, `get :: (w: *World, $T: Type) -> *T` called `get(w, Position)`, `ring :: ($N: int, $T: Type) -> [N]T` whose `N` sizes an array, parameters worked out through a generic struct's instance (`map_add :: (m: *Map($K, $V), key: K, value: V)` takes `K` and `V` from a `*Map(string, int)`, and a `$N` where the struct takes a constant is one, `dot :: (a: Vec($N), b: Vec(N))`), `..$T` (`sum :: (values: ..$T) -> T`), default values and `#run`s each instance has of its own, instances a debugger names `max(T = int)`, and `#modify` blocks that check or change a generic's types and constants before an instance is made, run while compiling, a generic struct's too (`sum :: (values: []$T) -> T #modify { return T != string, "sum needs numbers"; }`); operators declared for structs, unions and enums, `operator + :: (a: Vec2, b: Vec2) -> Vec2 { ... }`, chosen by their operands' types, generic ones too (`operator + :: (a: Vec($N), b: Vec(N)) -> Vec(N)`), with `#symmetric` serving `2 * v` as `v * 2`, `!=` and `+=` worked out from `==` and `+` unless declared, and named `operator+(Vec2, Vec2)` in a debugger; types written where values go and compared while compiling (`int == s64` is false, `[]int != [..]int`, `#type (int) -> int == #type (int) -> int`), constants an `#if` decides on; the context, which every procedure but `main` and a `#c_call` one is given without naming it, so code deep in a call chain takes its memory from `context.allocator` or the temporary storage, an allocator reads the place it is asked from in `context.allocation_location`, and `push_context` runs a block with another context; variables, constants and globals, with top-level declarations in any order; `if`, the switch, `if x == { case 1; ... }`, with `#through` and `#complete`, `while`, and `for` over a range or a sequence with `it` and `it_index`, `break` and `continue`, and `defer`, which runs a statement when its block is left, however it is left.
- **Programs of several files:** `#load "world/map.rig";` makes another file part of the program, its declarations joining those of the file that loads it, the program's or a module's. Each file is loaded once, so files may load each other.
- **Code run while compiling:** `#run` runs the program's own code on the compiler's interpreter while it compiles. `PRIMES :: #run primes();` bakes what `primes` returns into the program as a constant, an array's count may be a `#run`, and a top-level `#run { ... }` runs for its effect.
- **Conditional compilation:** `#if OS == .WINDOWS { ... } else { ... }` is decided while compiling, and only the branch it takes is part of the program, at the top level or in a body. The predeclared constant `OS`, of the predeclared enum `Operating_System` (`.WINDOWS` or `.LINUX`), says which system the program is built for.
- **Modules:** `#import "Basic";` makes a module part of the program: one of the project's own, then a library its `rig.lock` names (from the cache), then one that ships with rig. A program's project is the directory of the nearest `rig.lock` above it (or its own directory): its modules are in its `modules/`, and the lock's `module NAME` line makes the project's own `module.rig` a module too, so a project's `modules/Basic` takes the place of rig's for the program's own files (its libraries keep rig's). Each file belongs to the program or to one module, and a `#load` of a module's `module.rig` imports it. The program and each module are scopes of their own: an `#import` makes a module's public names visible, a name the program declares itself takes precedence over an imported one in the program's files, and a module's code keeps using its own, so two modules may each declare a `helper` or a `Color`. `#scope_module` keeps the declarations after it to the module's files, `#scope_file` to their own file, and `#scope_export` makes them public again. A named import, `J :: #import "json";`, makes no name visible plainly, and reaches the module's as `J.json_parse(text)` and `J.Json_Value`. Every program imports Preload, always rig's own, without asking: it holds what the language itself refers to, for now the `Allocator`, its procedure's type, `Allocator_Proc`, its modes, an enum, `Allocator_Mode`, and the heap allocator, type information, an enum's members' names and values among it, and `Any`, the context, its default and the temporary storage with its allocator, the resizable arrays' layout, `Resizable_Array`, with the procedures, written in Rig, that grow and shrink them, `Source_Code_Location`, the place a `#caller_location` is, and the command-line arguments, saved before `main` runs. Basic is Rig's first library, written in Rig, generic where one procedure serves many types: text and numbers, math (min, max and clamp for any ordered type and abs for any number, π and C's math functions, one name each for float32 and float64), allocators and the context's temporary storage, a string builder, hash tables typed by key and value, `Table(string, int)`, sorting and searching over any view, by a typed comparison, paths, files and directories, the clock, the calendar and sleeping, random numbers, the environment's variables, commands and their output (files, directories, variables and commands all in UTF-8, on Windows too), the command-line arguments, formatted printing, which writes an enum by its members' names, standard error and `assert`, and a memory debugger, an allocator that wraps another and reports what a program never freed, and what it freed twice, each at its line. Compiler is what build programs use, and Testing what tests use (below).
- **Libraries:** `rig get https://github.com/OWNER/REPO@TAG [as NAME]` locks a library in the project's `rig.lock` by its tree's checksum, its lines sorted and aligned in columns, and puts its files in a cache every project shares; `rig fetch` fills the cache from the lock, checking each tree against its checksum, and `rig fetch --verify` checks the trees the cache holds. A library is a tag's archive from github.com, gitlab.com (nested groups too), codeberg.org or gitea.com, or from any Gitea or Forgejo server with `rig get --gitea`, fetched over HTTPS alone, through WinHTTP on Windows and mbedTLS on Linux, following at most 5 redirects, each to `https://`; or from a local `file://` directory, a mirror or the archives a project keeps beside its lock, never a network share. Only `rig get` and `rig fetch` open a connection: builds read only the lock and the cache, never the network, and `#import "json";` finds a locked library after the project's `modules/` and before rig's own modules. `rig get` follows a library's own `rig.lock` too: the libraries it needs, at any depth, join the project's lock marked `via` the direct dependencies that need them, one version of each, so two that want different tags of one library stop `rig get` with nothing written, until a direct `rig get` of the tag to use settles it. A `via` library can be imported only by the libraries whose own `rig.lock` names it, and is invisible to every other importer, so a library's own dependency named `Basic` leaves rig's Basic to the program and the other libraries, and a library's own `#import`s look only in the lock and rig's modules. `rig remove NAME` takes a direct dependency out, with the lines nothing needs then, and `rig vendor` copies every locked library into the project's `modules/`, for a project that commits its libraries and builds with no cache: a copy whose line `rig get` or `rig remove` has since moved is one they say, and a build refuses it until `rig vendor` copies the line again. A lock's names may not differ in case alone, so the copies fit on every system. Rig reads the libraries' `.tar.gz` archives itself, refusing links, paths that escape and names Windows can't hold, on every system alike. For example, `rig get https://github.com/WoozChucky/rig-json@v0.1.0` adds [rig-json](https://github.com/WoozChucky/rig-json), a JSON library, as `json`, and the library it uses, [rig-utf8](https://github.com/WoozChucky/rig-utf8), as `utf8`, marked `via json`, since only json may import it. Commit the lock, and another clone runs `rig fetch` once and builds offline:
  ```text
  json  https://github.com/WoozChucky/rig-json  v0.1.0  sha256-1d95…
  utf8  https://github.com/WoozChucky/rig-utf8  v0.1.0  sha256-e9e4…  via json
  ```
  ```rig
  #import "Basic";
  #import "json";

  main :: () {
      value, error := json_parse("{\"name\": \"rig\", \"tags\": [\"compiler\"]}");
      if error.message.count > 0 {
          print("{}:{}: {}\n", error.line, error.column, error.message);
          free(error.message.data);
          return;
      }
      defer json_free(*value);
      name := json_get(value, "name");
      if name.* == { case .text; print("name: {}\n", it); case; }
      json_append(json_get(value, "tags"), json_text("json"));
      text := json_write(value);
      defer free(text.data);
      print("{}\n", text);
  }
  ```
- **Build programs:** a `build.rig`, written in Rig in place of a build script, that imports the Compiler module and has no `main`. Its `#run`s make workspaces, each a program to build with its own options (its output's name, optimised with LLVM's O2 pipeline or not, bounds checks on or off, the libraries it links dynamically), and `rig build` with no file runs it and builds them ([the README](https://github.com/WoozChucky/rig#building-with-buildrig)).
- **Tests:** a procedure marked `#test`, taking a `*Test_State`, is a test, kept beside the code it tests, in the program's files or a module's. `rig build` checks the tests and leaves them out of the executable; `rig test main.rig` builds them into a program of their own, `.build/main-test` (`main-test.exe`, with its PDB, on Windows), whose `main` it makes, so a program needs none to be tested, and runs it: the program's tests and those of the project's own modules it imports, never a library's or rig's own modules'. `rig test modules/geo` tests one module of the project alone, its tests named `geo.test_area`, and a second word is a filter, `rig test main.rig area`, running only the tests whose names contain it. `--no-bounds-checks`, `--optimize`, `--link` and `--dynamic` mean what they mean to `rig build`. The checks are Testing's, a module that ships with Rig: `expect`, `expect_equal` and `expect_not_equal`, which compare any two values deeply, by their types' information, a struct field by field, an array, a view or a resizable array element by element, a tagged union by its tag then its member, and say where two differ (`they differ at .tags[1]`); `expect_near` for floats, where a NaN is near nothing, `expect_less`, `expect_greater` and `expect_in_range`, `expect_contains`, `expect_count`, `expect_starts_with` and the rest, `fail` and `skip`; and `values_equal`, the same comparison as a `bool`. Each test runs with a memory debugger as its context's allocator, so one that doesn't free what it allocated, or frees what it shouldn't, fails, naming each allocation's line. Each test's name is written before it runs, then `PASS`, `FAIL` or `SKIP` on the same line, a failure as `PATH:LINE:COL: error: MESSAGE`, which an editor reads, and a summary, with no times, so the output is the same from one run to the next, and a test that hangs or crashes is the output's last. The exit status is 0 when every test passed, 1 when one failed or the filter matched none, and 101 when a runtime error ended a test, as it ends any program; any other end of the test program gives its own status. With no tests, `rig test` says so, with status 0, and builds nothing. A program's own `main` can run a list of tests too, with Testing's `test_main` or `run_tests`, and a `#run` of `assert_all_passed(run_tests(TESTS))` fails the build when one fails. ([Section 7.14](/spec/procedures#714-test), [section 10.1](/spec/implementation#101-the-rig-command).)
  ```rig
  #import "Testing";

  add :: (a: int, b: int) -> int { return a + b; }

  test_add :: (t: *Test_State) #test {
      expect_equal(t, add(2, 2), 4);
      expect(t, add(-1, 1) == 0, "add cancels out");
  }

  main :: () {}
  ```
  ```text
  $ rig test add.rig
  test_add ... PASS (2 checks)

  1 passed, 0 failed, 0 skipped
  ```
- **Runtime checks, on by default:** an index out of bounds, a null pointer dereference, an integer division by zero or a checked cast that would change a number stops the program with `PATH:LINE:COL: runtime error: MESSAGE` and exit status 101, and so does a failed `assert`. `#no_abc` or `--no-bounds-checks` turns the bounds checks off; `rig build --optimize`, LLVM's O2 pipeline, keeps them.
- **C interop:** a C function declared once with `#foreign libc` is called like any procedure, with the platform's C calling convention: the C runtime's, or your own, from object files and static libraries given to `rig build --link`, which on Windows may be C compiled against the Windows SDK's headers, whose printf shares the program's options, and with Visual Studio's and clang-cl's defaults: the stack protector, `/GS`, whose failed check ends the program at once, and thread-locals (`_Thread_local`). The C's constructors (`__attribute__((constructor))`) run before `main`, and its destructors as the program exits, on every system. A module, or the program, declares the C libraries it calls, `raylib :: #library "lib/raylib";` beside its procedures, or a system one, `opengl :: #system_library "opengl32";`, and names them after `#foreign`: `rig build` finds each one's files for the system and links a `#library` statically when it has a static library, and dynamically when it has only a DLL or `.so`, when it is a `#library,dynamic`, or when asked to with `--dynamic raylib` (or `--dynamic all`), copying a dynamic one next to the program, which finds it there; a system library always links dynamically, from the system. On Windows Rig makes the import libraries of those DLLs itself, from their export tables, with nothing of the Windows SDK, and a `.lib` that is a DLL's import library, as Visual Studio writes one, links the DLL. A `#run` calls a library's functions while compiling, through its DLL or `.so`, and a debugger shows a library's frames from its own symbols. Structs, unions and tagged unions are passed to and from C by value, both ways, as the platform's C compiler passes them: to C's functions and from them, and to and from the `#c_call` procedures C calls back, which a debugger shows by value (but on Windows, cdb shows a struct or union C passes by a pointer to a copy as that pointer). `rig bindings raylib.h -o raylib.rig --library raylib` writes a C header's declarations as Rig, through libclang, which ships with Rig: its structs and unions, anonymous members and bit-fields' bytes included, with C's layout, each checked field by field against clang's own before the file is written; its enums, its function pointers as `#c_call` procedure types, its functions as foreign procedures, variadic ones too, and its object-like macros as constants, a `CLITERAL(Color){ ... }` as a `Color`; what Rig can't bind is left out with a comment saying why, and an options file leaves out, renames or retypes declarations.
- **raylib:** `#import "raylib";` opens a window. [raylib](https://www.raylib.com) 6.2, a C library for games and graphics, ships with Rig in the `modules` folder, its libraries built from raylib's source by the clang Rig is built with, and its functions, structs, enums and colours called by their C names. `rig build` links it statically, so the program needs nothing beside it, and `rig build --dynamic raylib` links `raylib.dll` or `libraylib.so.620` and copies it next to the program. On Windows a raylib program imports only the system's DLLs and the C runtime's (and, with `--dynamic raylib`, `raylib.dll`), built with nothing of Visual Studio or the Windows SDK; on Linux it needs `libGL.so.1` and `libX11.so.6`, and its window an X server. A `#run` calls raylib's functions that need no window while compiling, `RED_HSV :: #run ColorToHSV(RED);`, through its dynamic library. Its bindings, `raylib_windows.rig` and `raylib_linux.rig`, are what `rig bindings` writes from raylib's own `raylib.h`, and the tests write them again and compare, so they can't drift. raylib is under the zlib licence, whose `LICENSE` goes with the module, with `NOTICES`, the notices that code it bundles under the MIT licence and the like asks for, which a program that links raylib is shipped with too ([section 10.11](/spec/implementation#1011-the-raylib-module), and [examples/raylib_window.rig](https://github.com/WoozChucky/rig/blob/main/examples/raylib_window.rig)):
  ```rig
  #import "raylib";

  main :: () {
      InitWindow(800, 450, "Rig and raylib");
      SetTargetFPS(60);
      while !WindowShouldClose() {
          BeginDrawing();
          ClearBackground(RAYWHITE);
          DrawText("Hello from Rig and raylib. Escape ends it.", 190, 200, 20, DARKGRAY);
          DrawCircleV(GetMousePosition(), 20, MAROON);
          EndDrawing();
      }
      CloseWindow();
  }
  ```
- **Network:** `#import "Network";` gives a program sockets, written in Rig over each system's own calls (Winsock on Windows, the C library's on Linux), with the same names, the same results and the same errors on both. IPv4 and IPv6 addresses, parsed and printed as RFC 5952 writes them (`[::1]:80`); name lookup through the system's resolver, ASCII names only, with `.invalid` answered locally; TCP listeners and streams, connected at once, with a timeout, or started and finished around a poll; UDP, unconnected or connected; and `net_poll`, which waits on many sockets at once, so a program without threads serves many clients. Every failure is a `Net_Error` returned beside the result, never printed, and nothing ends the program: a write to a closed peer is `RESET`, not Linux's `SIGPIPE`. Read and write timeouts are Network's own, so a stream that timed out goes on working, and where the systems differ (an IPv6 socket's dual stack, what a peer's close looks like to a poll, Windows' UDP reset reports, the any address, an IPv4-mapped address or port 0 as a destination) Network gives one behaviour; [its README](https://github.com/WoozChucky/rig/blob/main/modules/Network/README.md) lists the few things left to each system. It is for programs that run, not for a `#run`; TLS and HTTP will be modules of their own ([section 2.14](/spec/source-and-lexical-structure#214-modules-and-import)):
  ```rig
  #import "Basic";
  #import "Network";

  main :: () {
      stream, error := tcp_connect(endpoint(IPV4_LOOPBACK, 7000), 5000);
      if error != .NONE {
          print("cannot connect: {}\n", net_error_string(error));
          return;
      }
      defer stream_close(*stream);
      hello := "hello\n";
      data: []u8;
      data.data = hello.data;
      data.count = hello.count;
      stream_write_all(stream, data);
  }
  ```
- **Encoding:** `#import "Encoding";` turns bytes into base64, URL-safe base64 and hex, and back, written in Rig over Basic, in a `#run` too. The decoders are strict, as RFC 4648 is: text with a character outside the alphabet, the wrong padding or leftover bits that aren't zero gives `false`, not a guess ([its README](https://github.com/WoozChucky/rig/blob/main/modules/Encoding/README.md), [section 2.14](/spec/source-and-lexical-structure#214-modules-and-import)):
  ```rig
  #import "Basic";
  #import "Encoding";

  main :: () {
      text := "foobar";
      encoded := base64_encode(cast([]u8) text);
      print("{}\n", encoded);                      // Zm9vYmFy

      decoded, ok := base64_decode(encoded);
      if ok { print("{}\n", cast(string) decoded); } // foobar

      free(encoded.data);
      free(decoded.data);
  }
  ```
- **Dynamic:** `#import "Dynamic";` loads a C library while the program runs, a plugin or one the system may not have, and finds its functions by name, with the same calls on Windows (`LoadLibraryW`) and Linux (`dlopen`). A failure is returned, and `library_error` gives the system's reason; a symbol the library hasn't is null, which Rig checks before a call. A plugin is written in C for now, since `rig build` makes executables only ([its README](https://github.com/WoozChucky/rig/blob/main/modules/Dynamic/README.md), [section 2.14](/spec/source-and-lexical-structure#214-modules-and-import)):
  ```rig
  #import "Basic";
  #import "Dynamic";

  main :: () {
      #if OS == .WINDOWS { PLUGIN :: "./plugin.dll"; } else { PLUGIN :: "./plugin.so"; }

      lib, ok := library_load(PLUGIN);
      if !ok {
          reason := library_error();
          print("no plugin: {}\n", reason);
          free(reason.data);
          return;
      }
      defer library_unload(lib);
      add := cast((s32, s32) -> s32 #c_call) library_symbol(lib, "plugin_add"); // int plugin_add(int, int)
      print("3 + 4 = {}\n", add(3, 4));
  }
  ```
- **Threads:** `#import "Threads";` gives a program the system's own threads (`CreateThread` on Windows, pthreads on Linux), with mutexes, condition variables whose waits may have a time, and thread-local storage, the same on both. A thread's body is a `#c_call` procedure given one pointer, its work; to allocate or print it pushes a context of its own, and `thread_context_setup` gives it a temporary storage of its own. Threads are for programs that run: a `#run` can't start one ([its README](https://github.com/WoozChucky/rig/blob/main/modules/Threads/README.md), [section 2.14](/spec/source-and-lexical-structure#214-modules-and-import)):
  ```rig
  #import "Basic";
  #import "Threads";

  Sum_Job :: struct { first: int; last: int; sum: int; }

  add_up :: (arg: *void) -> *void #c_call {
      job := cast(*Sum_Job) arg;
      for job.first..job.last { job.sum += it; }
      return null;
  }

  main :: () {
      low := Sum_Job.{1, 500, 0};
      high := Sum_Job.{501, 1000, 0};
      a := thread_spawn(add_up, *low);
      b := thread_spawn(add_up, *high);
      thread_join(*a);
      thread_join(*b);
      print("1..1000 sums to {}\n", low.sum + high.sum);   // 500500
  }
  ```
- **Diagnostics** that name the file, line and column and show the line.
- **Debug information** in every build: a PDB on Windows, DWARF on Linux, a `.dSYM` on macOS. gdb, lldb, cdb, WinDbg, Visual Studio and VS Code stop at a line of any of the program's `.rig` files or at a procedure by its Rig name, show the call stack, step a line at a time, and show the variables and the named constants with their values, in an unoptimised build (`rig build` without `--optimize`). To cdb, WinDbg, Visual Studio and VS Code on Windows a module's declarations are in a namespace named after the module (`json::skip_spaces`, `Basic::Table(string, int)`); gdb keeps plain names for them, `skip_spaces`, but both write a module's types qualified where an instance, an operator or a view names them (`Table(string, json::Value)`, `[]json::Color`, `show(T = n1::Hidden)`), so two that read alike are told apart.
- **VS Code:** [the extension](https://github.com/WoozChucky/rig/tree/main/editors/vscode) colours `.rig` files, `rig.lock` and `rig bindings`' options files, shows the errors of `rig lsp`, Rig's language server, as you type, with its hover, go to definition, references, outline, completion, signature help, inlay hints and rename, and builds, runs and debugs the current file; a task of `tasks.json` runs `rig test` on a file or a module's folder, its failed checks and runtime errors listed in the Problems panel, and a snippet writes a test. Its Libraries view, in the Explorer, lists the project's libraries from its `rig.lock`, those brought in `via` another under each that needs them and those missing from the cache marked, and adds, removes and fetches them with `rig get`, `rig remove` and `rig fetch`.
- **Other editors:** `rig lsp` serves any editor that speaks the Language Server Protocol; [Editors](/editors) sets up Neovim, Helix and Sublime Text.
- **Windows x64, Linux x86-64 and macOS on Apple Silicon**, linked by the linker that ships with Rig, and on Windows and Linux its runtime, against the system's C runtime: `ucrtbase.dll` and `kernel32.dll` on Windows, glibc's `libc.so.6` and `libm.so.6` on Linux, `libSystem` on macOS. Nothing else to install, but for Apple's Command Line Tools on macOS.

Where each milestone stands is on [the roadmap](https://github.com/WoozChucky/rig/issues/85).
