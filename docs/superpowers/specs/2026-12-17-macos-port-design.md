# Rig on macOS (Apple Silicon)

Status: design, 2026-12-17.

## Intent

Rig on macOS, for people on Macs, with releases: the same Rig as on Linux, from the same specification, installed the
same way. Every Mac sold since 2020 is Apple Silicon, and Apple's support for Intel Macs ends with macOS 27, so the port
is **macOS on arm64**. Intel Macs are not part of it.

Success: a Mac user runs the install command, and everything the Linux release does works the same: `rig build`, `#run`,
`rig test`, `rig check`, `rig get`/`fetch`/`vendor`/`remove`, `rig bindings`, `rig lsp`, raylib windows, and debugging
a program (lldb, and VS Code). The test suite runs on macOS in CI and passes, as it does on Linux and Windows.

## Goals, non-goals, anti-goals

- **Goals:** parity with Linux (above); `rig-macos-arm64.tar.gz` in every release from the milestone's end on;
  `install.sh` installs it; CI builds and tests every change on macOS.
- **Non-goals:** Intel Macs (x86-64 macOS); signing and notarization; universal binaries; building macOS programs from
  Windows or Linux, or the reverse (rig builds for the system it runs on, as now); iOS; a `CPU` constant in the
  language (on the three systems the system implies the processor, until a fourth breaks that); Rig's own backend for
  arm64 (milestone 9's backend is x86-64's).
- **Anti-goals:** docs that say "except on macOS" beyond the one requirement below; macOS behaviour the specification
  doesn't state; any regression on Windows or Linux.

## Constraints

- **LLVM:** the pinned release, 23.1.5, from LLVM's own release files: `LLVM-23.1.5-macOS-ARM64.tar.xz`, checked by its
  SHA-256 in `scripts/get_llvm.sh`, as the Linux archive is. Its lld (`ld64.lld`), clang and libclang
  serve as the Linux archive's do.
- **Apple's Command Line Tools are required** on macOS (`xcode-select --install`): the SDK's stubs for libSystem and the
  frameworks, which linking needs, `dsymutil`, and `lldb`. This is the one exception to "Rig needs nothing installed besides
  itself", and the Requirements section says so. rig finds the SDK with `xcrun --show-sdk-path`; without the tools it
  is an error saying to install them.
- **Minimum macOS: 14 (Sonoma).** Programs are built for it (`arm64-apple-macosx14.0`), and Rig's own binaries too.
- **Unsigned.** The release isn't signed or notarized. `install.sh` (curl, which marks nothing as downloaded) is the
  documented way to install on macOS; the manual steps say to clear the quarantine attribute
  (`xattr -dr com.apple.quarantine`). Programs rig builds are ad-hoc signed by the linker, as arm64 macOS requires, and
  run on the machine that built them. The release is built so that signing is one added step later.
- **The specification is the authority:** every macOS behaviour is written into `docs/rig-spec.md` in the part that
  adds it, as Windows' and Linux's are.

## Approaches

1. **Apple Silicon first, Intel later or never (chosen).** Official LLVM, pinned as on Linux; the Macs people have;
   GitHub's free macOS runners are Apple Silicon. Costs a bigger first step: the operating system and the processor at
   once.
2. **Intel first, then Apple Silicon.** A smaller first step (the operating system only: x86-64's C ABI and call thunk
   stay), but LLVM has no macOS x86-64 build: Rig would build and host its own, and rebuild it at every LLVM update, for
   a shrinking group of users whose CI runners are being retired. Rejected.
3. **Homebrew's LLVM.** Not the pinned release. Rejected.
4. **Command line first, then bindings, raylib and debugging in patch releases.** A release sooner, with gaps. Rejected
   for parity in one milestone.
5. **Shipping stubs of libSystem instead of requiring the Command Line Tools.** Keeps "nothing installed" for
   `rig build` only (raylib and lldb need the tools anyway), needs a list of libSystem's functions kept by hand, and
   shipping Apple's stub files is legally unclear. Rejected.

## Design

### Where it sits

A milestone of its own on the roadmap (#85): **8, macOS**, after Tools (7). Rig's own x86-64 backend, not started,
moves from 8 to 9 (its GitHub milestone renamed "9: Rig's own x86-64 backend", the roadmap's table updated), so the
port ships as **0.8.0**. Its parts land one by one on the milestone's branch, `milestone/macos`, each by a pull
request with its tests and its part of the specification, behind CI on Linux and macOS and a local run on Windows
(Testing, below). `main` is merged into the branch regularly while the milestone isn't done, so it never drifts far;
the branch is merged into `main` when the last part is in, and released as a whole (CONTRIBUTING.md, "Releasing").

### The parts, in order

1. **Building Rig on macOS.**
   - `scripts/get_llvm.sh` takes the macOS archive on Darwin (`deps/llvm-macos`).
   - `build.sh` builds `rig`, the unit tests and mbedTLS on Darwin with the pinned clang against the SDK.
   - The host is a third: `HOST_IS_MACOS` beside `HOST_IS_WINDOWS` (src/base.h), and every `HOST_IS_WINDOWS ? ... :`
     that means "else Linux" is looked at.
   - A `macos` job in `ci.yml` on `macos-15` (GitHub-hosted, arm64) builds, runs the unit tests and the suite with its
     pending list (Testing, below).
2. **Hello world.**
   - The target `TARGET_MACOS_ARM64`, triple `arm64-apple-macosx14.0`, and `Operating_System`'s third member,
     `MACOS :: 3` (spec 3.x, `OS` and `#if`).
   - Linking (spec 10.6): `ld64.lld` beside rig, `-platform_version macos 14.0 SDK_VERSION`, `-syslibroot SDK`,
     `-lSystem`, Rig's runtime `rig_runtime.o` from `runtime/macos.c` (dyld calls `main`; the stack protector's guard
     and thread-local storage come from libSystem). Ad-hoc signing by the linker.
   - The C ABI of the code rig generates, for `#foreign` calls and C-callable procedures: AAPCS64 as Apple has it
     (structs of up to 16 bytes in registers, homogeneous float aggregates in `v0`–`v3`, larger ones by address, the
     indirect result in `x8`, every variadic argument on the stack).
3. **`#run` on arm64.** The interpreter's calls into C: an arm64 `rig_thunk_call` (src/thunk.cpp, with `.cfi_`
   unwind directives) and the host's C ABI in `c_abi.cpp` for AAPCS64 as above. Loading C libraries at compile time
   with `dlopen`.
4. **The operating system.**
   - `os_`, `net_` and `lsp_os_` for macOS. What Linux and macOS share (POSIX) is shared, not copied.
   - The differences: the executable's path (`_NSGetExecutablePath`), file watching for `rig lsp` (kqueue), and the CA
     certificates for HTTPS (`/etc/ssl/cert.pem`, with `SSL_CERT_FILE` as on Linux).
   - mbedTLS as on Linux.
5. **The modules.**
   - Basic's and Network's places that branch per system get a macOS branch where macOS differs:
     - `errno` through `__error()`;
     - `stdin` and friends as `__stdinp`;
     - `stat`'s and `dirent`'s layouts;
     - `open`'s flag values;
     - the clocks;
     - `sockaddr`'s length byte.
   - An `else` that meant Linux becomes `#if OS == .LINUX`, or covers both where they agree.
6. **The test suite.**
   - `tests/runner.cpp` knows the host `macos`: `expected.macos.*` where macOS's output differs, the `macos:` prefix in
     a case's `bindings` and `builds` lines, and every case that branches on Windows or Linux.
   - The pending list holds only debugging, bindings and raylib cases, which come next.
7. **Debug information and debugging** (spec 10.7).
   - DWARF, version 4: Xcode 15.3's `lldb` refuses version 5, which Linux has. On macOS the linker leaves it in the
     object files, so rig runs Apple's `dsymutil` (`xcrun dsymutil`) after linking, writing `PROGRAM.dSYM` beside the
     program, as Windows writes the PDB beside it. LLVM's own `dsymutil` is 101 MB, too much to ship.
   - The debugger tests get `debug.lldb` scripts and expectations beside the `.gdb` and `.cdb` ones, run with
     `lldb --batch`. They need macOS's developer mode (`sudo DevToolsSecurity -enable`), and are skipped without it.
   - VS Code's extension debugs with the C/C++ extension's `cppdbg` and `MIMode: lldb` on macOS.
8. **`rig bindings`** (spec 10.10).
   - libclang (`libclang.dylib`) and clang's headers beside rig.
   - The SDK's headers through `-isysroot`.
   - The bindings cases get `expected.macos.rig` where macOS's layout or types differ.
9. **raylib** (spec 10.11).
   - `scripts/get_raylib.sh` builds raylib 6.2 for macOS: GLFW on Cocoa, its Objective-C sources with the pinned clang,
     `libraylib.a` and `libraylib.dylib`.
   - The module links Cocoa, IOKit, QuartzCore, CoreVideo and OpenGL. macOS's system libraries of that kind are frameworks, which
     the language can't name yet: a new directive, `#system_framework "NAME"`, valid only when building for macOS,
     linked by the SDK's stub for it, as `-framework NAME` does (spec 7.6). raylib's window test passes on macOS CI, whose runners have a desktop
     session.
10. **Release.**
    - `scripts/package_macos.sh`: `rig-macos-arm64.tar.gz`, with rig's debug information as
      `rig-macos-arm64-debug.tar.gz` (`rig.dSYM`).
    - A `macos` job in `release.yml`; `publish` waits for it and lists the two files and their checksums.
    - `install.sh` on Darwin arm64: checks for the Command Line Tools first, says how to get them, installs as on
      Linux. Darwin on Intel is refused with a message naming Apple Silicon.
    - `scripts/test_install.sh` on the macOS runner.
    - The website's Install page (macOS steps, the quarantine note) and Requirements (the Command Line Tools).
    - The roadmap issue is updated.

### Testing

- **CI from part 1.** The runner learns the host `macos` in part 1, not part 6, and the macOS job runs the whole suite
  from then on, with a list of the cases not expected to pass yet on macOS (`tests/macos-pending`, one case per line),
  which every part shrinks and part 9 empties; a listed case that passes is an error, so the list can't go stale. The
  job runs on every pull request to the milestone's branch and every push to it, and becomes a required check of
  `main` when the branch is merged there.
- **Windows** has no CI, as now (CONTRIBUTING.md): every part that touches shared code (the host checks, `c_abi.cpp`,
  the runner, Basic's `#if`s) runs the whole suite on Windows before it is pushed, as every change does today. Linux
  stays in CI.
- Interactive work and debugging happen on an Apple Silicon Mac a maintainer can reach; CI is the record. Each part's
  specification text comes with the tests that hold it, as the repository's other parts do.

### Decided while designing

- **A `#library` dylib's install name.** Spec 10.6 copies a program's own dynamic library beside it and promises it is
  found there. On macOS that holds only when its install name is `@rpath/NAME.dylib` (programs get the rpath
  `@executable_path`). A dylib with another install name, `/usr/local/lib/libfoo.dylib` say, is refused, as Linux
  refuses a SONAME that isn't a file's name: `lib/libfoo.dylib has the install name '/usr/local/lib/libfoo.dylib',
  not @rpath/libfoo.dylib; set it with install_name_tool -id`, naming the fix. Rig doesn't rewrite and re-sign
  libraries. A system library's (`#system_library`) is linked as it is and never copied.
- **File names.** macOS's file systems are case-insensitive by default, but case-sensitive volumes exist. Where the
  specification says a name is the same file on Windows whatever its case (`B.RIG` and `b.rig`), on macOS it asks the
  volume (`pathconf(_PC_CASE_SENSITIVE)`): folded on a case-insensitive volume, exact on a case-sensitive one. Names
  that differ only in Unicode normalization are the same file when the file system says so: rig compares files by
  identity (device and inode) where it decides "the same file", as it does for links.

## Left to the builder

The exact refactoring of the POSIX code shared by Linux and macOS; how the runner selects per-host files (a table
beside the two existing names, or otherwise); the spec section numbers of each addition; which framework list raylib
needs exactly; whether `dsymutil` is skipped when a build asks for no debug information; how the unit tests split by
host. Each part gets its own plan.
