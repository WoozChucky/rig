# Milestone 6, libraries: design

## Intent

Milestone 6 lets a Rig program use code it didn't write: Rig libraries fetched from a repository, and C libraries brought in as modules. The measuring sticks are two real libraries:

- **`rig-json`**, a JSON library in a public repository of its own (`WoozChucky/rig-json`, tag `v0.1.0`), which a program adds with `rig get` and imports with `#import "json";`.
- **raylib**, bundled with Rig in `modules/raylib`, its bindings made by Rig's own bindings generator: `#import "raylib";` opens a window.

Milestone 6 is done when a program can fetch `rig-json`, build offline against it, and open a raylib window from the same program, on Windows and Linux, compiled, with no Visual Studio or Windows SDK on the machine that builds it.

## Scope

**In:**
- modules with scopes of their own (`#scope_module`, `#scope_file`, named imports), promised for this milestone by spec 2.14;
- a program's own modules, in `./modules` beside its main file;
- fetched modules: `rig.lock`, the cache, the checksum, offline builds;
- the commands `rig get`, `rig fetch`, `rig vendor`, `rig remove`, and the network module under them;
- dependencies of dependencies, flat, marked `via` in the lock file;
- the `rig-json` repository and library;
- structs and unions to and from C by value (#236);
- the printf family beside C objects built with the Windows SDK's headers (#217);
- `#library` and `#system_library`, static and dynamic linking, `rig build --dynamic`, and `#run` calling a library's functions;
- `rig bindings`, the bindings generator, on libclang, shipped in Rig's release archives;
- the raylib module.

**Out (non-goals):**
- A central registry, version ranges or automatic choice between versions. A dependency is a URL and a git tag *(original design, section 8)*.
- Private repositories, authentication tokens, and proxies beyond what WinHTTP takes from Windows' own settings.
- The git protocol: `rig` never runs or implements git *(original design)*.
- C++ headers. The generator reads C.
- Bindings for other C libraries bundled with Rig. raylib is the one.
- macOS, and cross-compiling.
- Two versions of one library in one program.

**Anti-goals** (failures even if the features technically work):
- A `rig build` or `rig check` that opens a network connection, or whose result depends on anything in the cache but the checksummed trees the lock file names.
- A library's private helper name breaking a program that imports it, or another library.
- A raylib program that needs Visual Studio or the Windows SDK to be built (spec 10.6 links nothing of theirs, and that stays true).
- Bindings whose layouts differ from C's without an error. The generator checks every struct's size and field offsets against clang's.
- A feature that works compiled but not in `#run` where C allows it: a `#run` can call a dynamic library.
- Making today's programs harder. Every program that builds today still builds, except one that declares a name Basic also declares and relied on the error (below, section 1).

## Constraints

- Jai's syntax and meaning unless there's a reason to differ, and the reason is written down.
- Windows x64 and Linux x64. Each feature works compiled and, where it can, in `#run`. Debug information covers it: the PDB and DWARF, and the cdb and gdb debugger tests.
- `docs/rig-spec.md` is the source of truth. Each issue updates:
  - the spec, the grammar (Appendix A) and the directive lists;
  - `site/features.md`;
  - the VS Code grammar for new directives;
  - at most one README line per feature.
- Error messages in the spec's style: one plain sentence, names quoted, with an "as in ..." example where it helps.
- LLVM stays at the pinned 23.1.5. libclang comes from the same pinned archive.
- **Licences:** mbedTLS (Apache-2.0), libclang (Apache-2.0 with LLVM exception) and raylib (zlib). Each one's licence text ships beside it in the release archives.
- The network code is a separate module that only `rig get` and `rig fetch` call. The compiler core never calls it *(original design)*.
- One PR per issue, done by the usual workflow, in the order below.

## Approaches considered

**For module names, the maintainer chose (a):**
- **(a) Modules get scopes of their own, Jai's way. Chosen.** Helper names stay private, two libraries can share a name, `via` dependencies are only seen by the modules they serve, and raylib's ~500 names stay in the files that import it. It costs a checker change before `rig-json` and raylib can land.
- **(b) One top level, with only `#scope_module` for private helpers.** Smaller, but public names from every library still collide, so libraries must prefix everything.
- **(c) Nothing now.** Libraries prefix every name, and `rig-json` gets written in a way that changes later.

**For how a program names a fetched module, the maintainer chose (a):**
- **(a) A short name, mapped to its URL by the lock file. Chosen.** `#import "json";` reads like `#import "Basic";`, and moving hosts edits one lock line.
- **(b) The URL in the source, as Go does.** Its origin is visible, but long, and every import changes when a host moves.

**For who runs the bindings generator, the maintainer chose (a):**
- **(a) `rig bindings`, shipped in the release with libclang. Chosen.** Anyone can wrap their own C library. It costs about 30–40 MB per release archive; libclang is loaded only by this command.
- **(b) A maintainers' tool, built from the repository.** The release stays the same size, but users write `#foreign` by hand.
- **(c) Rig's own header parser.** No dependency, but real headers (macros, `#if`, platform `#include`s) break it.

**For linking, the maintainer chose (a) with (b) available:** static when the module has a static library, dynamic when asked for or when only a dynamic one exists.

**For dependencies of dependencies, the maintainer chose (a), marked in the lock file:**
- **(a) Flat, one version of each. Chosen.** A clash between two tags stops `rig get`, which names both.
- **(b) Each dependency keeps its own versions.** There are no clashes, but there are two copies of the same types that don't match.
- **(c) None for now.**

**For the order, the maintainer chose (a):**
- **(a) Two tracks in parallel, after module scopes. Chosen.** One track is C libraries, the other packages. They share little: the driver's command line, CI and the release packaging.
- **(b) One track after the other.** There are no conflicts, but it takes about twice as long.
- **(c) A raylib window first, through hand-written bindings, then the generator.** The demo comes soonest, but its bindings are thrown away.

## The design, feature by feature

Everything below is a design choice of this milestone unless marked *(original design)*: those come from `docs/superpowers/specs/2026-11-11-rig-language-design.md`, sections 5, 8 and 12. The maintainer settled each choice listed under Approaches; the rest is marked as the designer's call where the maintainer hasn't seen it spelled out.

### 1. Module scopes

**Scopes.**
- Each module is a scope of its own: every file its `module.rig` reaches by `#load`.
- The program is a scope too: its main file and every file it loads.
- Preload is visible everywhere, as today.
- A module sees:
  - its own declarations;
  - the public names of the modules it imports;
  - Preload.

  It doesn't see the program's names, or those of modules it doesn't import.

**Visibility.** Following Jai, two directives at the top level of a file switch the visibility of the declarations after them, until the next such directive or the file's end:
- **`#scope_module`:** visible in the declaring module only, in all of its files.
- **`#scope_file`:** visible in this file only.
- **`#scope_export`:** public again, which is where every file starts.

In the program's own files, `#scope_module` means the same as `#scope_export`, because the program is one scope.

**Importing.**
- `#import "json";` makes json's public names visible throughout the importing module, or the program.
- An `#import` after `#scope_file` makes them visible in that file only.
- Imports aren't passed on. Importing `json` doesn't make json's own imports visible: that's what keeps `via` dependencies (section 4) to the modules they serve.

**A named import:** `J :: #import "json";` makes the names reachable only as `J.json_parse`, `J.Json_Value`.
- `J` is a name of the scope it's declared in, so it can clash like any other name.
- The same module may be imported both plainly and by name.
- `J.x` for a name json doesn't export is `'x' isn't one of json's public names`. When `x` is under `#scope_module`, the message says so.

**Lookup.** An identifier is looked up in this order:
1. the procedure's locals, as today;
2. the scope's own top-level names, including this file's `#scope_file` names;
3. the public names of the scope's plain imports;
4. Preload.

Two imports that both export a name used here are an error at the use: `'Color' is both raylib's (at PATH:L:C) and paint's (at PATH:L:C); import one by name, as in R :: #import "raylib";`. An unused clash is no error.

**The program against its imports.** A program's own top-level name takes precedence over an imported one, so a program may declare `min` while importing Basic. This **replaces #230's rule** that a module keeps its name and the program's declaration is the error: Basic's code still finds its own `min`, because Basic looks up in Basic's scope. Preload's names stay reserved everywhere. A declaration of one is still `'Allocator' is already declared at .../Preload/module.rig:L:C`, since the language itself refers to them.

**Operators** stay program-wide, in no scope (spec 7.13). One of an operator's operands must already be a program's or module's own type, so clashes are rare. A duplicate across two modules is reported as a duplicate is today. *(designer's call)*

**Generics** are checked and instantiated in the scope of their declaration. A generic in json that calls a `#scope_module` helper works when a program instantiates it, and `#modify` blocks run there too.

**Types** have one identity program-wide. `json.Json_Value` is the same type wherever it's named.

**Symbols, debuggers and names shown** *(designer's call, after the builder's read)*:
- **Linker symbols:** no two declarations of the program may share one, so two modules' private `skip_spaces` link side by side. Foreign and `#c_call` procedures keep their C names. The mangling is left to the builder.
- **In the debug information:** a module's declarations and types are in a namespace named after the module: a DWARF `DW_TAG_namespace`, and CodeView's `Module::name`. So gdb shows `json::skip_spaces`, and its `break skip_spaces` still finds it, as it finds a C++ function in a namespace.
  - This covers Basic too. `break print_line` keeps working in gdb, and the existing gdb and cdb tests change only where they print a qualified name.
  - The program's own declarations stay outside every namespace.
  - Generic instances and operators are named in their declaring module's namespace.
  - cdb names them as `app!json::skip_spaces`.
- **`Type_Info.name`** stays the plain name, `Color`, as Jai's is.
- **Diagnostics:** a type or declaration is named plainly, unless one message would name two different ones alike. Then each is qualified with its module: `can't convert 'paint.Color' to 'raylib.Color'`. The program's own are qualified as `program.Color`.
- **The interpreter's frames** use the debugger's names.

**Which scope a file belongs to** *(designer's call, after the builder's read)*:
- **Inside a module:** a file belongs to the scope that reached it: a module's files are those its `module.rig` reaches by `#load`, including files outside its directory.
- **A `#load` of a module's file:** a `#load` whose path names a file called `module.rig` in a directory holding a module, `#load "../../modules/Basic/module.rig"`, is a plain `#import` of that module. So today's tests and Basic's header comment keep working.
- **A file reached from two scopes,** such as a file both a module and the program `#load`, is `'PATH' is loaded by both json and the program; a file belongs to one module`.
- **Spec 2.14's "a module's file":**
  - it now covers `./modules` and cached trees;
  - the case-insensitive path rules, and the rest, hold for them;
  - except that `#compiler` stays allowed only in Rig's own `Compiler` module.

**Basic and Compiler** move their internal helpers under `#scope_module`. Their READMEs keep listing exactly the public names.

**The project directory** *(the maintainer's choice)*:
- **Builds:** `rig build FILE` and `rig check FILE` start at FILE's directory and go up to the first directory holding a `rig.lock`.
- **Commands:** `rig get`, `fetch`, `vendor` and `remove` start at the current directory.
- **No `rig.lock` found:** the project directory is the main file's directory, or the current one for the commands. `rig get` then creates `rig.lock` there. A lone program builds exactly as today.
- **Build programs:** a build program's workspaces (spec 7.9) use the build program's project.

**The project's own module.** A library's `rig.lock` may begin with `module NAME` (section 2), naming the module whose `module.rig` sits in the project directory. Inside that project, its tests and examples included, `#import "NAME";` finds it, and it is a module like any other: its `#scope_module` names are hidden from the tests, as from real users.

**The program's own modules.**
- `#import "NAME";` first looks at the project's own module (above).
- Then it looks in `PROJECT/modules/NAME/module.rig`.
- Next it looks in the lock file (section 2), then at Rig's own modules (spec 2.14's two places).
- The first to have it wins. The "there's no module" message lists every place it looked.

### 2. The lock file, the cache and offline builds

**`rig.lock`** sits in the project directory and is meant to be committed. `rig get` writes it, and nobody needs to edit it by hand, though anyone can read it:

```
# rig.lock: written by rig get; commit it
rig.lock 1
module chess
json   https://github.com/WoozChucky/rig-json   v0.1.0  sha256-9f2c...
utf8   https://github.com/someone/rig-utf8      v1.2.0  sha256-41ab...  via json
```

- The first non-comment line is the format and its version.
- An optional `module NAME` line comes next. It's present when the project is itself a library (section 1).
- Then each line is one dependency: its import name, repository URL, tag and checksum. A transitive dependency adds `via NAME[,NAME...]`, naming the direct dependencies that brought it in.
- The lines are sorted by name. A malformed line is an error naming `rig.lock:LINE`.

**The cache:**
- **Where:**
  - `%LOCALAPPDATA%\rig\cache` on Windows;
  - `$XDG_CACHE_HOME/rig`, or `~/.cache/rig`, on Linux;
  - `RIG_CACHE` overrides both, which the tests use.
- **Layout:** one directory per checksum, `sha256-HEX/`, holding the extracted tree. A tree is written to a temporary directory, checked, then renamed into place, so a half-written entry never exists. *(designer's call)*

**The checksum** is of the extracted file tree *(original design)*:
- It's computed after the archive's top directory is removed.
- The hash is SHA-256 over the lines `HEX_SHA256_OF_FILE  PATH\n`, one per regular file, sorted by the bytes of `PATH`, with `/` as the separator. This is Go's `h1` tree hash with SHA-256.
- Empty directories and file modes don't count.
- An archive that holds a link, a device, an absolute path or a `..` is refused.

*(designer's call)*

**Offline builds** *(original design)*:
- `rig build` and `rig check` read only the source, `./modules`, `rig.lock` and the cache.
- An import whose lock line names a tree missing from the cache is `'json' (v0.1.0) isn't in the cache; run rig fetch`.
- A cached tree is trusted by its directory's name and isn't re-hashed on every build. `rig fetch --verify` re-hashes. *(designer's call)*
- A program without a `rig.lock` builds as today.

### 3. The commands and the network

**The commands** are new, run in the project directory:
- **`rig get URL@TAG [as NAME]`:**
  1. fetches the tag's archive;
  2. checks it, then stores it in the cache;
  3. reads its `rig.lock`, if it has one, and fetches its dependencies in turn (section 4);
  4. writes the lines.
  - The name defaults to the library's own, from the `module NAME` line of its `rig.lock`. A library without one is named after the repository, with a leading `rig-` removed (`rig-json` is `json`).
  - Running it on a dependency already present with a new tag is the update.
  - A name that isn't a module's name (spec 2.14) is refused, and so is one taken by another URL: `'json' is already https://...; choose another name with as NAME`.
- **`rig fetch`:** fetches every lock line missing from the cache, and checks it against its checksum. A mismatch is an error naming the dependency, both checksums and the URL, and nothing is stored.
- **`rig vendor`:** copies every locked dependency into `./modules/NAME`, which the lookup then finds first (section 1). It writes nothing to `rig.lock`.
- **`rig remove NAME`:** removes a direct dependency, and the `via` lines left serving nothing (section 4).

**Hosts** *(original design)*:
- **GitHub:** `https://github.com/OWNER/REPO/archive/refs/tags/TAG.tar.gz`.
- **GitLab:** `https://gitlab.com/GROUP/PROJECT/-/archive/TAG/PROJECT-TAG.tar.gz`.
- **Gitea and Forgejo:** `https://HOST/OWNER/REPO/archive/TAG.tar.gz`.
  - Codeberg and gitea.com are known by name.
  - Any other host is declared: `rig get --gitea https://HOST/OWNER/REPO@TAG`, and its lock line then carries `gitea` after the URL.
  - An unknown host without the option is refused, and the message names the option.

**Testing without the network.** `file://` URLs name a local directory of archives, laid out as `DIR/TAG.tar.gz`, and go through every step but the network. This is how the lock and checksum tests run offline, and how a mirror works. *(designer's call)*

**The network** *(original design)*:
- **Windows:** WinHTTP.
- **Linux:** mbedTLS, vendored at its pinned 3.6 LTS release, compiled into `rig`, and reading the system's CA certificates.
- **HTTP:** HTTPS only. Up to 5 redirects are followed, each to HTTPS.
- **Its own module:** it lives in its own source files, which only the `get` and `fetch` commands call.
- **Archives:** `.tar.gz` is read by Rig's own code. A small inflate is either written for Rig or vendored under a permissive licence; the choice is left to the builder.

### 4. Dependencies of dependencies

- **Reading:** when `rig get` stores a dependency that has its own `rig.lock`, it reads that file's lines. Each one joins the program's lock file with `via` naming the direct dependency that brought it.
- **One version of each:**
  - A line already present with the same URL and tag only adds to its `via`.
  - The same name with another URL or tag stops `rig get`, which writes nothing: `json wants utf8 v1.2.0 but chess wants utf8 v2.0.0; run rig get https://.../rig-utf8@TAG to choose one`.
  - A direct `rig get` of the transitive dependency settles it. Its line loses `via`, and it serves everyone.
- **Who can import it:** a `via` dependency can be imported only by the modules named in its `via`, and by the dependencies those reach in turn. The program importing it is `'utf8' is json's dependency, not this program's; rig get https://... to use it directly`.
- **How a fetched module's imports resolve:** a fetched module's `#import`s look in the program's `rig.lock` (direct and `via` lines), then at Rig's own modules. Never in the program's `./modules`, and never in the library's own `./modules`.
- **Removing:** `rig remove json` deletes json's line and removes `json` from every `via`. Lines left with an empty `via` are deleted.

### 5. The `rig-json` library

- **Repository:** `https://github.com/WoozChucky/rig-json`, public, MIT licence, created only with the maintainer's go-ahead.
  - `module.rig` at its root, and a `rig.lock` saying `module json`, so its tests `#import "json";`;
  - tests in `tests/`, run by its own CI with the latest Rig release;
  - Rig's `main` until 0.6.0 ships.
- **Releases:** tag `v0.1.0` comes once module scopes have landed. Rig's CI fetches that tag for real in one test, the only test that uses the network.
- **The API** *(the designer's proposal; the builder may adjust names within it)*:
  ```rig
  Json_Value :: union #tagged {
      null: void; boolean: bool; number: float64; text: string;
      array: [..]Json_Value; object: Json_Object;
  }
  Json_Error :: struct { message: string; line: int; column: int; }   // empty message: no error

  json_parse :: (text: string) -> Json_Value, Json_Error;
  json_write :: (value: Json_Value, pretty := false) -> string;
  json_get   :: (value: Json_Value, name: string) -> *Json_Value;   // null when missing or not an object
  json_at    :: (value: Json_Value, index: int) -> *Json_Value;
  json_free  :: (value: *Json_Value);
  ```
- **Objects** keep their members' order: writing back keeps the order of parsing. Lookup by name goes through a `Table(string, int)`.
- **Strings:**
  - `\u` escapes, surrogate pairs included, become UTF-8;
  - invalid UTF-8 and lone surrogates are errors;
  - each error has its line and column, counted from 1.
- **Numbers** are `float64`. Writing one back gives the shortest text that reads back as the same value.
- **Allocation:** everything is allocated with `context.allocator`.
- **Internals:** its helpers are under `#scope_module`. It imports only Basic.

### 6. Structs and unions to and from C by value (#236)

As issue #236 describes it:
- Structs and unions are passed to and returned from `#foreign` and `#c_call` procedures by value:
  - **Linux:** the SysV eightbyte classes;
  - **Windows:** sizes 1, 2, 4 and 8 in a register, others by reference;
  - `byval` and `sret` as C does.
- The interpreter's thunks do the same.
- Tests link their own C file. raylib's `Color`, `Vector2` and `Rectangle` are the shapes it has to get right.

### 7. The printf family beside the Windows SDK's C objects (#217)

As issue #217 describes it: the printf family as COMDATs in `runtime/windows_stdio.c`, with shared options functions, so a C object compiled against the SDK's headers links beside Rig's runtime. raylib's objects are such objects (section 10).

### 8. C libraries: `#library` and `#system_library`

**Declaring** *(Jai's form)*:

```rig
raylib :: #library "lib/raylib";          // a file in this module's folder
opengl :: #system_library "opengl32";     // the OS's own
InitWindow :: (width: s32, height: s32, title: *u8) #foreign raylib;
```

- **`#library "PATH"`:**
  - `PATH` is relative to the declaring file's directory, with no extension and no `lib` prefix.
  - **Windows:** it names `PATH.lib`, a static library, and/or `PATH.dll`.
  - **Linux:** it names `DIR/libBASE.a` and/or `DIR/libBASE.so`.
  - Neither existing is an error at the declaration, naming the files looked for.
- **`#library,dynamic "PATH"`:** uses the dynamic one even when a static one exists. It's for a licence that asks for it.
- **`#system_library "NAME"`:**
  - **Windows:** `NAME.dll` from the system directory, through an import library Rig makes itself.
  - **Linux:** the system's `libNAME.so`, or else its highest `libNAME.so.N`, looked up in spec 10.6's directories. It's linked dynamically.
- **`libc`** stays as it is, needing no declaration.
- **Library values:** a library is a constant of a new kind, usable only after `#foreign`. `#foreign NAME` with a name that isn't a library is `'NAME' isn't a library; declare one with #library or #system_library`.
- **What #foreign accepts:** the spec 7.6 message "the only one so far is 'libc'" goes.

**Import libraries on Windows** are made by Rig, so nothing of the Windows SDK is needed (spec 10.6):
- the export table is read from the DLL: the module's `PATH.dll`, or the system's `NAME.dll`;
- the import library is written with LLVM's COFF import-library writer, already linked into `rig`;
- it's cached in the build's temporary directory, or in the cache. Where is left to the builder.

**Static or dynamic:**
- A library links statically when its static file exists, dynamically when only its dynamic file exists or when asked.
- `rig build FILE --dynamic NAME` links library `NAME` dynamically, and `--dynamic all` does so for every library. The option may repeat. A name used by two modules is written `MODULE.NAME`.
- A library linked dynamically is copied next to the executable. On Linux the executable gets a `RUNPATH` of `$ORIGIN`.

**Order and system libraries:**
- Libraries are linked in the order they're declared, module by module in load order.
- A static library's own system needs are declared by its module with `#system_library`. raylib's module declares `opengl32`, `gdi32`, `winmm`, `user32` and `shell32` on Windows, and `GL`, `X11`, `m`, `pthread`, `dl` and `rt` on Linux, under `#if OS == ...`.

**`#run` and the interpreter:**
- A foreign call to a library's procedure loads the library's dynamic file (`LoadLibraryW` / `dlopen`) and calls through the thunks.
- When only a static file exists, the call is an error at it: `#run can't call 'InitWindow': raylib has no dynamic library here (looked for .../lib/raylib.dll)`.
- `rig check` needs no library files.

**Debug information:** a dynamic library's frames appear in a debugger's backtrace through its own symbols, if it ships them. Nothing more is promised.

### 9. The bindings generator: `rig bindings`

**The command:**

```
rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [-- CLANG_ARGS...]
```

- It parses `HEADER.h` with libclang, as C, for the host platform.
- It writes Rig declarations to `OUT.rig`, each foreign procedure `#foreign NAME`.
- Arguments after `--` go to clang (`-I`, `-D`).
- The `--options` file is small and line-based:
  - `skip NAME` leaves a declaration out;
  - `type FUNC.PARAM TYPE` gives one parameter a Rig type, such as an enum for a C `int`;
  - `rename C_NAME RIG_NAME` renames one.

  Its exact syntax is left to the builder.

**System headers** *(designer's call, after the builder's read)*: `rig bindings` may need the platform's C headers when the header it reads includes them:
- **Windows:** the Windows SDK's and the Universal C Runtime's;
- **Linux:** `libc6-dev`.

Only the binding's author runs the generator. The module's users only build with its committed output, which never needs those headers, so the rule that building needs nothing of Visual Studio's or the SDK's holds. raylib.h needs only clang's own headers. The spec documents this, and a missing header is clang's own message, passed through.

**libclang:**
- It's `libclang.dll` and `libclang.so.23`, taken from the pinned LLVM 23.1.5 archive by `scripts/get_llvm.*`, with `include/clang-c` for building `rig` and clang's resource headers, which are already kept.
- It's shipped beside `rig` in both release archives, with its licence.
- `rig` loads it only when `rig bindings` runs. If it's missing, that's an error naming the file, and every other command works without it.

**Translation:**
- **Numbers:** C's types map as in spec 7.6's table. `long` is `s32` on Windows and `s64` on Linux.
- **Platforms:** when a header's output differs between the two platforms, the module keeps one generated file per platform, loaded under `#if OS == ...`. raylib's are expected to be the same.
- **Structs and unions:** they become Rig structs and unions, with C's layout, anonymous members included.
  - The generator checks each one's size, alignment and field offsets against clang's. A mismatch is an error, not a binding.
  - Bit-fields are skipped, with a comment in the output.
- **Opaque structs** become an empty `struct {}` used through pointers.
- **Enums:** a C enum becomes a Rig `enum` of its C integer type. Its members are also written as top-level untyped constants, so C's style, `IsKeyDown(KEY_A)` with an `int` parameter, reads as it does in C. A `type` option can give a parameter the enum type instead. *(designer's call)*
- **Functions:**
  - function pointers become `#c_call` procedure types;
  - variadic functions become `..`;
  - a function taking or returning `va_list` is skipped, with a comment.
- **Object-like macros** become constants when they're:
  - an integer, a float or a string;
  - a compound literal of constants, `(Color){230, 41, 55, 255}` or raylib's `CLITERAL(Color){...}`, which becomes `RED :: Color.{230, 41, 55, 255};`.

  Other macros are skipped, with a comment.
- **Names:** C names are kept. A name that is a Rig keyword gets a trailing `_`, with the C name as the `#foreign` string.
- **The output:**
  - It starts with a comment: the header, the generator's version and the clang arguments, then every declaration skipped and why.
  - It's deterministic: the same header and options give the same bytes, which CI checks for raylib.

### 10. The raylib module

**Version and build:**
- raylib is pinned to its latest release when the issue starts, by tag and SHA-256 in `scripts/get_raylib.bat` / `.sh`.
- It's built from that source with Rig's own pinned clang. A static library and a dynamic one are built for each platform, into `modules/raylib/lib/` (git-ignored, as `deps/` is).
- *Designer's call:* building it ourselves rather than taking raylib's official prebuilt archives. The official Windows static library is built by MSVC and needs MSVC's static C runtime (`/DEFAULTLIB:MSVCRT`, the `/GS` cookie functions), which Rig never links (spec 10.6). Built with our clang against the Universal C Runtime, it needs only what Rig's runtime gives, with #217.

**What's in the module:**
- `module.rig` declares the libraries (section 8) and loads `raylib.rig`, the generated bindings, which are committed.
- The options file used to generate them is committed.
- A README explains how to regenerate them.

**Releases:** the release archives ship `modules/raylib` with its libraries and raylib's zlib licence.

**Tests:**
- **The generator:** CI regenerates `raylib.rig` on both hosts and fails on any difference.
- **A program:** a test program `#import "raylib"`s, opens a small window, draws, reads back a pixel it drew, and closes itself after a few frames. It's built statically and with `--dynamic raylib`, and runs on both hosts in CI:
  - **Linux:** under Xvfb with Mesa's llvmpipe;
  - **Windows:** with a software OpenGL. Mesa's `opengl32.dll`, put next to the executable in CI only, is one way; the builder chooses.
- **`#run`:** a test calls a raylib function that needs no window, such as `ColorToHSV`. It covers the dynamic loading and the struct-by-value thunks.
- **An example:** `examples/raylib_window.rig` sits beside the other examples, if there are any. The README gets one line.

## Issues, in order

Module scopes come first, since `rig-json` and raylib both build on them. #236 can run beside it, since its work is in the ABI and the thunks. After them, the two tracks run in parallel.

1. **Module scopes and the program's own modules** (#252) (section 1), with Basic's and Compiler's helpers moved under `#scope_module`.
2. **Structs and unions to and from C by value** (#236, section 6).

**Packages track:**

3. (#253) `rig.lock`, the cache, the checksum, offline builds, `file://` archives, and `rig fetch` from them (section 2, and section 3's local path).
4. (#254) The network module, the hosts, and `rig get` / `rig fetch` over HTTPS (section 3).
5. (#255) Dependencies of dependencies, `via`, `rig remove` and `rig vendor` (sections 3 and 4).
6. (#256) *(Gate: the maintainer's go-ahead to create the repository, asked when the issue starts.)* The `rig-json` library, its repository and tag `v0.1.0`, and the CI test that fetches it (section 5).

**C libraries track:**

7. The printf family beside the Windows SDK's C objects (#217, section 7).
8. (#257) `#library`, `#system_library`, static and dynamic linking, `--dynamic`, and `#run` loading libraries (section 8).
9. (#258) `rig bindings`, with libclang kept and shipped (section 9).
10. (#259) The raylib module (section 10). It needs issues 1, 2, 7, 8 and 9.

The milestone ends with the Release workflow, as Rig 0.6.0.

## Settled after a builder's read

- **The project directory** is the nearest `rig.lock` going up, and a library names itself with `module NAME`. *(maintainer)*
- **Names:** module declarations go in debug namespaces, `Type_Info.name` stays plain, and diagnostics qualify only when names would read alike. *(designer)*
- **Files and scopes:** a file belongs to the module that loads it, a `#load` of a module's `module.rig` is an `#import`, and a file loaded by two scopes is an error. *(designer)*
- **C headers:** `rig bindings` may need the platform's C headers; building with the bindings never does. *(designer)*
- **The `rig-json` repository** is created only on the maintainer's go-ahead, when issue 6 starts. *(designer)*

## Left to the builder

- **Internals:**
  - how scopes are stored in the checker, and how the lookup is cached;
  - the mangling of module symbols, within section 1's rules;
  - where Windows' import libraries are cached.
- **Formats:**
  - the inflate implementation, written or vendored under a permissive licence;
  - the exact syntax of the generator's options file.
- **The raylib test:** how Windows CI gets a software OpenGL.
- **Wording:** the exact text of messages not given above, in the spec's style.
- **Tests:** how each issue's tests are split between `tests/run`, `tests/errors`, the debugger tests and the unit tests.
