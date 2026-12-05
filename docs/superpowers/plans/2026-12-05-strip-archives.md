# Strip rig and ld.lld in the Linux release archive, Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Linux release archive ships `rig` and `ld.lld` stripped, as `libclang.so.23.1` already is. Rig's debug information is kept beside the release: `rig.debug` on Linux, `rig.pdb` on Windows. The release's end-to-end tests run on the stripped files. Both archives carry the notices of what is built into the shipped linkers.

**Architecture:**
- **Stripping happens when packing**, in `scripts/package_linux.sh`, on the staged copies. `build.sh` doesn't change, so local and CI builds keep `-g`.
- **Debug information:** before `rig` is stripped, `objcopy --only-keep-debug` writes `rig.debug`, and `objcopy --add-gnu-debuglink` points the stripped `rig` at it. `package_linux.sh` packs it as `dist/rig-linux-x64-debug.tar.gz`. `package_windows.bat` packs `bin\rig.pdb` as `dist\rig-windows-x64-debug.zip`. Both become release assets (Question 1).
- **The tests run on what ships:** after packing, the workflows unpack the archive's `rig`, `ld.lld` and `libclang.so.*` over `bin/`, and the end-to-end tests run on them. CI packs too, with `package_linux.sh` taking the place of `Build (release)`, so every PR tests the stripped files (Question 2).
- **Licences:** both linkers link libxml2 statically: 2.15.1 on Linux, 2.9.12 on Windows. Both archives get `LICENSE-LIBXML2.txt`. The zstd and zlib notices the archives already carry for libclang also cover the linkers, at the same versions (Fact 6).

**Tech Stack:** POSIX sh, cmd batch, GitHub Actions YAML, GNU binutils (`strip`, `objcopy`, `readelf`), gdb, Markdown.

**Spec:** GitHub issue #281 (`gh issue view 281 --comments </dev/null`): its body's decisions, and its comment adding the licence requirement. `docs/rig-spec.md` doesn't change (Decision 9).

## Global Constraints

- **Base:** `main` at `09a4af26` (#259 merged as PR #284). Every line number below was checked there.
  - Branch `issue/281-strip-archives`, worktree `C:\dev\rig-wt\281` (WSL: `~/rig-wt/281`).
  - This plan is the first commit, as `docs/superpowers/plans/2026-12-05-strip-archives.md`.
- **Fixed names are a contract** (CONTRIBUTING.md:145-151). The existing four assets keep their names. The two new ones are `rig-linux-x64-debug.tar.gz` and `rig-windows-x64-debug.zip`, and they never change after this.
- **Nothing an installer reads changes.** `site/public/install.sh` and `install.ps1` unpack the archive whole, and neither lists its files, so they don't change.
- **Tools:** binutils' `strip`, `objcopy` and `readelf`, which `package_linux.sh` already relies on (`strip` `:125`, `objdump` `:89`). The pinned LLVM keeps no `llvm-strip` or `llvm-objcopy` (Fact 3), and `get_llvm.sh` doesn't change. `gdb` becomes required by `package_linux.sh` (Decision 4). Both workflows install it before packing (`release.yml:148-153`, `ci.yml:58-63`).
- **Repository rules:**
  - `docs/rig-spec.md`: unchanged (Decision 9).
  - `README.md`: unchanged. Its Licence lines (`:184-185`) stay true.
  - `site/install.md`: unchanged. It lists what users install (`:76-77`), and the debug archives are for debugging Rig itself.
  - Scripts and workflow steps get comments in the files' style: what each does, why, and its edge cases. Each package script's header lists everything its archive holds.
- **Release notes:** a list in the PR body, under `## Changed`, kept current by every task. It starts with:
  - The Linux archive is about 17 MB smaller (137.2 MB to 120.3 MB): `rig` and `ld.lld` are now stripped, as libclang already was. `rig` still runs the same.
  - Rig's debug information is published beside each release: `rig-linux-x64-debug.tar.gz` (`rig.debug`, which gdb finds beside `rig`) and `rig-windows-x64-debug.zip` (`rig.pdb`).
  - Both archives carry `LICENSE-LIBXML2.txt`, the notice of libxml2, which LLVM's linkers link statically.
- **Both hosts for every commit.** Run Windows before the push and Linux right after.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\281`):
    ```powershell
    $env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c C:\dev\rig-wt\281\build.bat
    .\bin\unit-tests.exe; $env:RIG_DEBUGGER_TESTS = 'required'; $env:RIG_NETWORK_TESTS = 'required'; $env:RIG_RAYLIB_TESTS = 'required'; .\bin\run-tests.exe
    ```
    The raylib window test needs Mesa first: `scripts\get_mesa.bat` with `RIG_MESA_DIR=C:\dev\rig-wt\281\deps\mesa-windows`.
    Packing (Tasks 1 and 3) needs raylib's libraries first, from `scripts\get_raylib.bat` (with `%SystemRoot%\System32` first on the `PATH`), then `cmd /c C:\dev\rig-wt\281\scripts\package_windows.bat`.
  - **Linux** (WSL, `~/rig-wt/281`; never `/mnt/c`). If the worktree is missing, first run `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/281 issue/281-strip-archives`. Then, from Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl --cd '~' -e bash -s <<'EOF'
    set -e
    cd ~/rig-wt/281 && git pull -q --ff-only
    export RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux
    ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests
    EOF
    ```
  - **Packing on Linux locally:** run `scripts/get_raylib.sh` once in the worktree. WSL's glibc is 2.43 and rig needs 2.38, so `package_linux.sh` refuses the local `libraylib.so` (`:97-100`). Pack from a throwaway copy of the script with that one comparison disabled, never committed (scratch files go under `~/rig-scratch`):
    ```bash
    mkdir -p ~/rig-scratch && sed '/!= "\$rig_glibc" \]; then/c\if false; then' scripts/package_linux.sh > ~/rig-scratch/package_local.sh
    cp ~/rig-scratch/package_local.sh scripts/package_local.sh && sh scripts/package_local.sh; rm scripts/package_local.sh
    ```
    The script finds the repository from its own path, so the copy must sit in `scripts/`. CI's Pack step (Task 4) runs the real script on noble, where the comparison passes.
  - **Before the final review:** `build.bat release` and `./build.sh release`, each followed by both test programs, and both package scripts.
- **Work flow:**
  - Push and open a draft PR after the first commit. Its body is `Fixes #281`, the archive sizes (Task 4, Step 5), and the `## Changed` list.
  - Label `tooling` (the issue's). Milestone `6: Libraries`.
  - Push after each commit. If `main` moves, `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:** a summary of at most 72 characters, in the imperative, then a blank line and an optional body.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.email` first: never the work address.
    - No assistant, tool or session is mentioned anywhere: no `Co-Authored-By`, no trailers, no session links, in commits or in the PR.
  - A reviewer checks each task before the next starts. An independent review of the whole branch runs before the PR is marked ready. Every code and test finding gets fixed, minor ones included, and so does any wrong comment. Doc polish never holds the PR: it becomes `documentation` issues.
  - **Don't trigger the Release workflow** from this branch: it refuses anything but `main` anyway (`release.yml:65-68`). A dry run after merge proves Tasks 2 and 3 on GitHub's runners (Question 3).
  - **Order:** Task 1 is independent. Task 2 comes before 3, and 3 before 4.

## Facts (read and probed at `09a4af26`, 2026-12-05)

1. **What's unstripped today:**
   - `rig`: `build.sh:132` compiles with `-g` in both kinds of build, and `:191` links `bin/rig`. A release `rig` is 64,178,512 bytes, with 2.8 MB of DWARF (`.debug_*`) and 11.8 MB of `.symtab` (2.3 MB) and `.strtab` (9.5 MB): stripping removes 14.7 MB. It has no build-id note (`readelf -n` shows only the ABI tag).
   - `ld.lld`: `build.sh:200` copies LLVM's `bin/lld` as it is: 213,113,960 bytes, not stripped, with `.symtab`, `.strtab` and `.rela.*` sections from `--emit-relocs`.
   - `libclang.so.23.1`: already stripped when packed, `strip --strip-all` (`package_linux.sh:120-125`, #258).
   - Windows has nothing to strip. `lld-link.exe` has no COFF symbol table, and `rig.exe`'s debug information is in `bin\rig.pdb` (51,027,968 bytes), which isn't packed (`package_windows.bat:88`).
2. **Stripping is safe for rig.** Probed on a scratch release build in WSL:
   - `rig` exports 5 dynamic symbols and doesn't use `-rdynamic`. It finds C functions with `dlsym` (`os_linux.cpp:6`), which reads `.dynsym`, not `.symtab`. It installs no LLVM crash handler (no `PrintStackTrace` or `InitLLVM` in `src/`), so no symbolised backtrace is lost.
   - `--strip-all` keeps `.dynsym` in both files. `ld.lld` keeps its 0xdffb0-byte `.dynsym`.
   - The stripped `rig version` prints the same line, `rig 0.5.0 (09a4af262940 2026-12-05) LLVM 23.1.5`. The stamp is compile-time `-D`s (`build.sh:124-125`), so publish's check (`release.yml:351-361`) is unaffected. `strip` and `objcopy` are deterministic.
   - `package_linux.sh`'s archive checks pass with `rig` and `ld.lld` stripped: hello, the build program, basic_string, the bindings, and raylib static and `--dynamic`.
   - With the archive's stripped `rig`, `ld.lld` and `libclang.so.23.1` unpacked over `bin/`, `RIG_DEBUGGER_TESTS=required bin/run-tests` gave `1813 passed, 0 failed, 4 skipped` (the four network cases, as `RIG_NETWORK_TESTS` wasn't set; WSL has the network, and WSLg's display ran the raylib programs).
   - `--strip-unneeded` leaves `ld.lld` at 199,101,512 bytes, since it keeps the `.rela.*` sections. `--strip-debug` leaves it at 212 MB. So `--strip-all`, as for libclang.
3. **Tools.** `deps/llvm-linux/bin` holds only `clang`, `clang++`, `clang-23`, `lld` and `llvm-config` (`get_llvm.sh:58-62`): no `llvm-strip` or `llvm-objcopy`. binutils is on GitHub's Ubuntu images. WSL has GNU strip 2.46, and noble has 2.42.
4. **The debug link works.** `objcopy --only-keep-debug rig rig.debug`, then `strip --strip-all rig`, then `objcopy --add-gnu-debuglink=rig.debug rig`:
   - The debug link costs 96 bytes. `.gnu_debuglink` names `rig.debug` (the basename) and holds its CRC.
   - With `rig.debug` beside the stripped `rig`, `gdb -batch -ex 'info line main' ./rig` prints `Line 102 of "src/main.cpp" starts at address …`. Without it, gdb prints `Function "main" not defined.`
   - gdb also looks in `.debug/` beside the program and in `/usr/lib/debug/` plus the program's directory.
   - `rig.debug` is 25,902,608 bytes, 4,132,431 with `gzip -6`. `--compress-debug-sections=zlib` saves under 20 KB after gzip, so it isn't used.
   - `rig.pdb` zipped with Windows' `tar.exe --format zip` is 9,955,312 bytes.
5. **The end-to-end runner takes a RIG** (`runner.cpp:2`, `:11409`), but can't run on the archive's layout. `bin/run-tests ~/…/unpacked/rig` failed 60 tests:
   - a module found beside that `rig` is `@BIN_MODULES@`, where expectations say `@MODULES@` (`runner.cpp:848-869`);
   - C tests look for clang relative to the checkout.

   So the workflows put the packed files into `bin/` (Decision 5), and the tests keep the repository's layout.
6. **What the shipped linkers contain** (pinned LLVM 23.1.5; `nm`, `readelf`, `objdump -p` and `strings`; LLVM's build configs fetched at `llvmorg-23.1.5`):
   - **Linux `ld.lld`:**
     - **zlib:** dynamic, the system's `libz.so.1` (`NEEDED`). Nothing is shipped, so no notice is needed. `site/install.md:202` already says `ld.lld` needs it.
     - **zstd:** static, `ZSTD_versionString` and the string `1.4.8` (`Release.cmake:174`, `LLVM_USE_STATIC_ZSTD ON`). This is the same zstd 1.4.8 as libclang's, whose notice `LICENSE-ZSTD.txt` already ships (`third_party/zstd/1.4.8`).
     - **libxml2 2.15.1:** static. `xmlParserVersion` is `21501`, and the path `/mnt/libxml2-build/libxml2-2.15.1/xpath.c` is in the binary. `.github/workflows/release-binaries.yml:261-292` builds it from `libxml2-2.15.1.tar.xz` (sha256 `c008bac0…c54c`) with ICU, iconv and modules off and zlib on. Its `dict.c`, `list.c` and `timsort.h` (`libxml_domnode_tim_sort`) are linked in. Each carries a notice of its own.
     - No ICU, lzma, terminfo, libedit, Z3, curl or ffi symbols. The other `NEEDED` libraries are libstdc++, libgcc_s, libm, libc and the loader: the system's.
   - **Windows `lld-link.exe`:**
     - **zlib 1.3.2:** static (`deflate 1.3.2 Copyright 1995-2026 …`).
     - **zstd 1.5.7:** static (zstd's error strings, `ZSTD_*` names). `build_llvm_release.bat:158-165` builds the same versions as libclang's, whose `LICENSE-ZLIB.txt` and `LICENSE-ZSTD.txt` (1.5.7) already ship.
     - **libxml2 2.9.12:** static (`build_llvm_release.bat:148-150`, `:481-500`). It is built with XPath, the writer and trio off. Trio and `xmlwriter.c` aren't compiled. `timsort.h` is: 2.9.12's `xpath.c` defines `WITH_TIM_SORT` unconditionally (`:83`) and includes `timsort.h` (`:480`) before its `LIBXML_XPATH_ENABLED || LIBXML_SCHEMAS_ENABLED` guard (`:483`), so `xpath.obj` defines `libxml_domnode_tim_sort`. But it isn't linked: with XPath and Schemas off nothing refers to `xpath.obj`'s code, so the linker doesn't pull that member from `libxml2s.lib` (and `/OPT:REF` would drop the functions if it did). `lld-link.exe` exports libxml2's names: `xmlDictCreate`, `xmlHashCreate` and `xmlListCreate` are there, and `xmlXPathEval` and `xmlNewTextWriter` aren't.
     - Imports only `KERNEL32`, `ADVAPI32`, `ntdll` and `OLEAUT32`: the static MSVC runtime, which asks for no notice. `LLVM_ENABLE_RPMALLOC=ON` (`:187`) may add rpmalloc. LLVM's copy, `llvm/lib/Support/rpmalloc/rpmalloc.c`, carries LLVM's own Apache-2.0 WITH LLVM-exception header, so `LICENSE-LLVM.txt` covers it.
   - **libclang:** neither `libclang.so.23.1` nor `libclang.dll` contains libxml2 (no `xml` symbols or strings; `CLANG_ENABLE_LIBXML2=OFF` on Windows). Only the linkers need the new notice.
   - **Code from LLVM's own tree** in both linkers, such as BLAKE3 1.8.2 (CC0 or Apache-2.0) and rpmalloc, is under or offers LLVM's licence. Rig's own `rig` links the same LLVM Support code. Two pieces of it aren't, and ask for their notices in binary copies: the OpenBSD regex (`llvm/lib/Support/reg*`, BSD-3-Clause and Henry Spencer's `COPYRIGHT.regex`) and xxHash (`xxhash.cpp`, BSD-2-Clause), in `rig`, the linkers and libclang alike, with Unicode, Inc.'s `ConvertUTF.cpp` and character-name table and Microsoft's `MSVCSetupApi.h` (Windows). The review of PR #289 found them; `LICENSE-LLVM-THIRD-PARTY.txt` carries their notices (`third_party/README.md`).
7. **libxml2's licences** (both upstream archives checked against the pinned SHA-256s; `Copyright` files fetched from `gitlab.gnome.org/GNOME/libxml2/-/raw/vX/Copyright`):
   - **2.15.1 `Copyright`** (1,314 bytes): MIT, `Copyright (C) 1998-2012 Daniel Veillard` and `Copyright (C) The Libxml2 Contributors`. Its preamble says files such as `dict.c` and `list.c` carry "a similar licence but with different Copyright notices".
   - **2.9.12 `Copyright`** (1,289 bytes): the same MIT text, Veillard only. Its preamble names `hash.c`, `list.c` and the trio files.
   - **Files with their own notice** (grep of each release for a licence text without "See Copyright for the status"):
     - **2.15.1:** `dict.c` (Veillard 2003-2012, ISC-style "appear in all copies"), `list.c` (Gary Pennington and Veillard 2000, the same), `timsort.h` (MIT: Christopher Swenson 2010-2017, Vojtech Fried 2012, Google 2012) and `xmlwriter.c`. `xmlwriter.c` defers to libxml2's licence, and the linker doesn't link it.
     - **2.9.12:** `dict.c`, `hash.c` (Bjorn Reese and Veillard 2000, 2012), `list.c`, the trio files (not compiled), `timsort.h` (compiled into `xpath.obj`, but not linked: see Fact 6) and `xmlwriter.c` (not compiled).
8. **Sizes today** (scratch release builds of `09a4af26`, packed by the scripts; bytes):

   | | Before | After (probe) |
   |---|---|---|
   | `rig-linux-x64.tar.gz` | 137,248,582 | 120,308,103 |
   | Linux `rig` (raw / gzip -6) | 64,178,512 / 25,456,319 | 49,514,216 / 21,339,254 |
   | Linux `ld.lld` (raw / gzip -6) | 213,113,960 / 60,544,764 | 145,017,104 / 47,712,636 |
   | `rig-windows-x64.zip` | 88,337,970 | before + `LICENSE-LIBXML2.txt` (~1 KB) |
   | `rig-linux-x64-debug.tar.gz` | none | ~4.13 MB |
   | `rig-windows-x64-debug.zip` | none | ~9.96 MB |

   v0.5.0's 81 MB, the issue's figure, predates libclang (#258) and raylib (#259). Packing without the build took 14.4 s before and 12.8 s after.
9. **The workflows:**
   - **`release.yml`, Linux:** System packages, gdb included (`:148-153`); Get raylib (`:169-170`); Pack (`:176-177`); Unit tests (`:181-182`); End-to-end tests on `bin/` (`:184-189`); rig version from `bin/rig` (`:195-196`); upload (`:198-205`).
   - **`release.yml`, Windows:** Pack (`:281-282`), tests (`:287-298`), upload (`:305-311`).
   - **`release.yml`, publish:** SHA256SUMS (`:338-346`), Keep the files (`:365-370`), Draft the release (`:398-402`).
   - **`ci.yml`, linux job:** System packages (`:58-63`), Get raylib (`:89-91`), the debug build's tests, then Build (release) (`:127-128`), raylib's glibc (`:130-157`), and the release tests (`:159-167`). The steps run in GitHub's default `bash -e` (no `pipefail`); only `raylib's glibc` sets `shell: bash`. CI never packs. The top comment (`:12-18`), `package_linux.sh:66-70` and CONTRIBUTING.md:147 all say so.
10. **The docs that list the archives' files:** CONTRIBUTING.md:139 (the dry run) and `:145-151` (the fixed names, the contents, what the scripts check); `third_party/README.md:3` (the intro, with "(LLVM's linkers hold zstd too, which issue #281 tracks.)"), `:5-14` (the table) and `:16` (how to update on an LLVM bump); the scripts' headers (`package_linux.sh:1-70`, `package_windows.bat:1-66`).

## Decisions this plan makes

1. **Strip with binutils `--strip-all`**, in `package_linux.sh`, on the staged copies of `rig` and `ld.lld`, as for libclang (Facts 2 and 3). `bin/` is left as it is. Local and CI builds keep `-g`, as the issue asks.
2. **`rig.debug`.** In the stage, before stripping, run `objcopy --only-keep-debug pack/rig debug/rig.debug`. Then run `strip --strip-all pack/rig pack/ld.lld` and `objcopy --add-gnu-debuglink=debug/rig.debug pack/rig`. The order matters: the link's CRC is the final `rig.debug`'s. Pack it as `dist/rig-linux-x64-debug.tar.gz`, holding `rig.debug` at its top level, with the same `--owner=0 --group=0 --numeric-owner`. Unpacked beside `rig`, an installation's `~/.local/share/rig/`, gdb finds it by the link (Fact 4).
3. **`rig.pdb`.** `package_windows.bat` zips `bin\rig.pdb` as `dist\rig-windows-x64-debug.zip`, with `rig.pdb` at its top level. Unpacked beside `rig.exe`, Visual Studio, WinDbg and cdb find it there by the PDB path and GUID in `rig.exe`.
4. **The package scripts check what they pack.** After unpacking, before the existing checks:
   - **Linux:**
     - `rig`, `ld.lld` and the libclang file each have no `.symtab` section and no `.debug_*` section (`readelf -S -W`).
     - `rig` has a `.gnu_debuglink` that names `rig.debug` (`readelf --string-dump=.gnu_debuglink`).
     - With the debug archive unpacked into the check directory, `gdb -batch -nx -iex 'set debuginfod enabled off' -ex 'info line main' ./rig` prints a line containing `of "src/main.cpp"`. gdb checks the CRC, so this proves the pair.
     - `LICENSE-LIBXML2.txt` is non-empty.
     - `package_linux.sh` refuses before building, as it does for raylib, when `gdb` isn't on the PATH: `package_linux.sh: gdb is needed to check rig.debug; install it (sudo apt install gdb)`.
   - **Windows:** `LICENSE-LIBXML2.txt` is there, and the debug zip's `rig.pdb` is `bin\rig.pdb`, byte for byte (`fc /b`).
5. **The tests run on the packed files.** In `release.yml`'s Linux job and in `ci.yml`, a step right after Pack, named `The packed files in bin/`, runs:
   ```sh
   tar -xzf dist/rig-linux-x64.tar.gz -C bin --wildcards rig ld.lld 'libclang.so.*'
   readelf -S -W bin/rig bin/ld.lld | grep -E '\.symtab|\.debug_' && exit 1 || true
   ```
   tar fails when a name matches nothing. The unit tests, the end-to-end tests and `rig version` then run on what ships. Unpacking `modules/` and `clang/` isn't needed: they're the checkout's, copied (`package_linux.sh:126`). The archive's layout can't be tested in place (Fact 5).
6. **CI packs** (Question 2). In `ci.yml`, `Pack (release)` runs `scripts/package_linux.sh`, which builds the release itself (`:84`), in place of `Build (release)` (`:127-128`). `The packed files in bin/` follows it.
   - `raylib's glibc` (`:130-157`) goes: the script makes the same comparison and refuses (`:86-100`), on the same image.
   - The comments that say CI doesn't pack change: `ci.yml:12-18`, `package_linux.sh:62-70` and CONTRIBUTING.md:147.
   - Cost: about 15 s of packing and checks per run (Fact 8).
7. **libxml2's notice.**
   - **Files:** one committed file per version, `third_party/libxml2/2.15.1/LICENSE` and `third_party/libxml2/2.9.12/LICENSE`, LF like the rest (`.gitattributes:1`). Each is:
     1. that tag's `Copyright`, byte for byte (Fact 7);
     2. one blank line;
     3. a paragraph in `modules/raylib/NOTICES`' style: "The files below, which LLVM's release build of the linker compiles in, carry notices of their own, as the preamble above says; here they are, as each file states them.";
     4. for each file, a heading of its name underlined with `-`, then its header comment's licence text with the comment markers (` * `) removed. 2.15.1: `dict.c`, `list.c`, `timsort.h`. 2.9.12: `dict.c`, `hash.c`, `list.c` (Fact 7).
   - **In the archives:** the scripts copy the file for their system as `LICENSE-LIBXML2.txt`, as zstd's is copied per version (`package_linux.sh:130`, `package_windows.bat:94`).
   - **Verification:** `head -c 1314 third_party/libxml2/2.15.1/LICENSE | cmp - <(curl -fsSL https://gitlab.gnome.org/GNOME/libxml2/-/raw/v2.15.1/Copyright)`, and the same with 1289 and `v2.9.12`.
8. **zstd and zlib** need no new file (Fact 6). The docs now say each notice covers libclang and the linker.
9. **No spec change.** Section 10.6 says what ships beside `rig` and how it links, and stripping changes neither. The spec lists no licence files. README stays as it is.
10. **Release assets** (Question 1). `release.yml` uploads both debug archives with their job's artifact. Publish copies them into `dist/`, adds them to `SHA256SUMS` and attaches them in `gh release create`. They're also in `release-files` (`:365-370`), so a dry run keeps them.

## Review Focus

1. **A stripped `rig` whose `rig.debug` doesn't match.** For example, `--add-gnu-debuglink` run before the final `rig.debug` is written, or `rig.debug` taken from `bin/` after a rebuild. gdb then silently shows no source. Decision 4's gdb check fails it. Task 2, Step 1 shows the check failing on a mismatched pair.
2. **The tests quietly running on the unstripped `bin/`.** For example, the swap step dropped, or its wildcard matching nothing. Decision 5's `readelf` line fails the step. Task 3, Step 3 checks it against an unstripped `bin/rig`.
3. **Noble's binutils 2.42 on clang 23's output** (DWARF 5, possibly new relocation kinds). WSL has 2.46 (Fact 3). CI's Pack step (Task 4) is the first run on 2.42: read its log for `strip:` or `objcopy:` warnings, not just its status.
4. **gdb prompting or fetching in batch mode.** Ubuntu sets `DEBUGINFOD_URLS`. The check passes `-nx` and `-iex 'set debuginfod enabled off'`, so it never waits on the network. Task 2, Step 4 runs it with `DEBUGINFOD_URLS` set.
5. **The notices drifting on an LLVM bump.** The next pinned LLVM may build another libxml2, zstd or zlib. `third_party/README.md`'s update paragraph (`:16`) gets the commands of Fact 6 (`nm`/`strings` for `xmlParserVersion` and `ZSTD_versionString`; `release-binaries.yml` and `build_llvm_release.bat`) in Task 1.

---

### Task 1: libxml2's notice in both archives

**Files:**
- Create: `third_party/libxml2/2.15.1/LICENSE`, `third_party/libxml2/2.9.12/LICENSE` (Decision 7).
- Modify:
  - `scripts/package_linux.sh`: header `:30-35`; `files` `:111`; a `cp` after `:130`; a check after `:140`;
  - `scripts/package_windows.bat`: header `:28-35`; a `copy` after `:95`; the `tar` list `:99`; a check after the unpack;
  - `third_party/README.md`:
    - `:3`: the linkers link zstd (and zlib on Windows) as libclang does, and libxml2, whose MIT licence asks for its notice in every copy. Drop "(… which issue #281 tracks.)";
    - the table `:10-12`: zstd's and zlib's rows say "for libclang's and the linker's …";
    - two new rows: `libxml2/2.15.1/LICENSE` → `LICENSE-LIBXML2.txt`, Linux only; `libxml2/2.9.12/LICENSE` → `LICENSE-LIBXML2.txt`, Windows only. Each row's "From" names the tag's `Copyright` and the build that pins it (Fact 6);
    - `:16`: how the files are composed and checked (Decision 7), and how to find the linker's libxml2, zstd and zlib on an LLVM bump (Review Focus 5);
  - `CONTRIBUTING.md:147`: the archives' licence files gain `LICENSE-LIBXML2.txt`, and zstd's and zlib's cover the linker too.

**Interfaces:**
- Produces: `LICENSE-LIBXML2.txt` at both archives' top level. Task 2 adds its non-empty check to the Linux check list.

- [ ] **Step 1: Write the checks.** In each script, after the unpack, check that `LICENSE-LIBXML2.txt` is there and non-empty. Linux: `[ -s "$stage/check/LICENSE-LIBXML2.txt" ] || { echo "package_linux.sh: the archive has no LICENSE-LIBXML2.txt" >&2; exit 1; }`. Windows: the same, there and non-empty (`if not exist` alone doesn't see an empty file: also test its size, `%%~zA` in a `for`), with `goto failed` and the script's message style.
- [ ] **Step 2: Run both package scripts** (Global Constraints: Windows directly, Linux through the local copy). Expected: each fails with the new message.
- [ ] **Step 3: Write the two `LICENSE` files** per Decision 7, from the pinned release archives (download them into a scratch directory and check each SHA-256 first: Fact 6). Verify each with Decision 7's `head -c … | cmp` command. Expected: no output.
- [ ] **Step 4: Copy each file in its script** as `LICENSE-LIBXML2.txt` and add it to the archive's list (`files` on Linux, the `tar` arguments on Windows). Update the headers' contents lists.
- [ ] **Step 5: Run both package scripts again.** Expected: `wrote dist/…`. List each archive (`tar -tzf`, or `tar.exe -tf` on Windows). Expected: `LICENSE-LIBXML2.txt` at the top level, equal to the right version's file (`cmp` after unpacking).
- [ ] **Step 6: The docs** (Files, above). Commit `Ship libxml2's notice for the linkers in both archives`. Push, open the draft PR, and update `## Changed`.

### Task 2: Strip rig and ld.lld, and keep rig.debug

**Files:**
- Modify: `scripts/package_linux.sh`:
  - the header `:1-70`: what is stripped and how; the debug archive; the new checks; gdb's refusal;
  - the gdb refusal beside raylib's (`:77-82`);
  - the stage `:118-125`: a `debug` directory beside `pack` and `check`;
  - after `:138`, the debug archive;
  - after `:140`, Decision 4's checks;
  - `:206`: also say `wrote dist/rig-linux-x64-debug.tar.gz`.

**Interfaces:**
- Consumes: Task 1's `LICENSE-LIBXML2.txt` check, kept.
- Produces:
  - `dist/rig-linux-x64.tar.gz`, with stripped `rig` (a debug link to `rig.debug`), `ld.lld` and `libclang.so.23.1`;
  - `dist/rig-linux-x64-debug.tar.gz`, holding `rig.debug` alone. Task 3 uploads it.

  Both are written on every successful run, and neither is ever left from an earlier run: remove both before packing, as `:135` removes the archive. (A run whose checks fail leaves what it packed, as today.)

- [ ] **Step 1: Write the checks** (Decision 4), Linux only:
  - for each of `rig`, `ld.lld` and `$libclang` in `$stage/check`, `readelf -S -W` shows no `.symtab` and no `.debug_` section. The message is `package_linux.sh: the packed FILE still has its symbol table or debug information`;
  - `readelf --string-dump=.gnu_debuglink "$stage/check/rig"` contains `rig.debug`. Otherwise: `package_linux.sh: the packed rig has no debug link to rig.debug`;
  - unpack `dist/rig-linux-x64-debug.tar.gz` into `$stage/check`; then gdb (Decision 4) must print `of "src/main.cpp"`. Otherwise: `package_linux.sh: gdb finds no source line for main in the packed rig with rig.debug beside it`.

  Then run the local copy. Expected: the first check fails, on `rig`, with its message. Next, by hand in a throwaway stage, pair a stripped `rig` with a `rig.debug` from another build (`./build.sh release` again after adding a comment line above `main` in `src/main.cpp`, which moves `main`'s line and so changes the DWARF; a comment changed in place can leave the build byte for byte the same; undo the change after), and run the gdb command. Expected: no `of "src/main.cpp"` line: gdb warns that the CRC doesn't match.
- [ ] **Step 2: Add the gdb refusal** right after raylib's (`:77-82`), before building, and see it. Up to there the script runs only `dirname` and shell builtins, so a `PATH` holding `dirname` alone hides gdb: `mkdir -p ~/rig-scratch/nogdb && ln -sf /usr/bin/dirname ~/rig-scratch/nogdb/ && PATH=$HOME/rig-scratch/nogdb /bin/sh scripts/package_local.sh`. (`/bin` is `/usr/bin` on Ubuntu, so it can't be on that `PATH`.) Expected: the refusal message, and no build.
- [ ] **Step 3: Strip and link** (Decision 2), after the libclang strip `:125`. Comment the order, and why `--strip-all` (Fact 2: `--strip-unneeded` keeps lld's `.rela.*`, leaving it 54 MB bigger than `--strip-all` does). Pack the debug archive after the main one.
- [ ] **Step 4: Run the local copy.** Expected: `wrote` for both archives, and every check passes. Then run it again with `DEBUGINFOD_URLS=https://debuginfod.ubuntu.com` exported. Expected: the same, with no prompt and no delay.
  - Record `ls -l dist/` and each file's size in the archive (`tar -tvzf`). Expected: near Fact 8's.
  - Unpack the archive's `rig`, `ld.lld` and `libclang.so.*` over a scratch copy of `bin/`. Run `RIG_DEBUGGER_TESTS=required RIG_NETWORK_TESTS=required RIG_RAYLIB_TESTS=required bin/run-tests` there. Expected: no failure and no skip (Fact 2: 1813 passed, plus the four network cases).
- [ ] **Step 5:** Commit `Strip rig and ld.lld in the Linux archive, keeping rig.debug`. Push, and update `## Changed` with the measured sizes.

### Task 3: The Windows debug archive, and the release workflow

**Files:**
- Modify:
  - `scripts/package_windows.bat`:
    - header `:1-66`: the debug zip;
    - after the zip `:99`, `"%TAR%" --format zip -cf dist\rig-windows-x64-debug.zip -C bin rig.pdb`, after deleting an old one;
    - the `fc /b` check of it (Decision 4);
    - the final `echo` names both;
  - `.github/workflows/release.yml`:
    - the header comment `:7-13`: the debug archives, and publish drafts the release with six files, not "the four files" (`:13`);
    - Linux: Pack's comment `:173-175`; the new `The packed files in bin/` step after `:177` (Decision 5); the tests' comment `:179-180` (they run on the packed files); the upload `:201-204` adds `dist/rig-linux-x64-debug.tar.gz`;
    - Windows: the upload `:308-310` adds `dist/rig-windows-x64-debug.zip`;
    - publish: SHA256SUMS `:340-346` copies and sums both. Draft the release `:401-402` attaches both. The dry-run summary is unchanged.
  - `CONTRIBUTING.md`:
    - `:139`: "packs the release's files", plus the debug archives, and the tests run on the packed Linux files;
    - `:145-151`: two new bullets for the debug assets, naming the files and how to use them; `SHA256SUMS`'s bullet (`:149`) says "each of the five", not "each of the three". Linux: unpack beside `rig` (`~/.local/share/rig`), and gdb finds `rig.debug` by its debug link. Windows: unpack `rig.pdb` beside `rig.exe`, for Visual Studio, WinDbg or cdb. Also: Linux's `rig` and `ld.lld` are stripped like libclang (`strip --strip-all`), and what the scripts check (Decision 4).

**Interfaces:**
- Consumes: Task 2's `dist/rig-linux-x64-debug.tar.gz`.
- Produces: `dist\rig-windows-x64-debug.zip`, holding `rig.pdb` alone. The release's six assets are the four existing ones, `rig-linux-x64-debug.tar.gz` and `rig-windows-x64-debug.zip`, all six in `SHA256SUMS` (but `SHA256SUMS` itself).

- [ ] **Step 1: Write the Windows check** (`fc /b` of the zip's `rig.pdb` against `bin\rig.pdb`, after unpacking the zip into a folder of its own in the stage). Run `package_windows.bat`. Expected: it fails, since there's no zip.
- [ ] **Step 2: Write the zip.** Run again. Expected: `wrote` for both. `dist\rig-windows-x64-debug.zip` is about 10 MB (Fact 4). Record both zips' sizes for the PR.
- [ ] **Step 3: The workflow.** Edit `release.yml` (Files, above). Then check the swap step by hand in WSL:
  - Run its two lines in a scratch checkout whose `dist/` holds Task 2's archive and whose `bin/` holds an unstripped release build. Expected: exit 0, and `bin/rig` stripped.
  - Then copy the unstripped `rig` back into `bin/` and run only the `readelf` line. Expected: it exits 1.
  - Then pack an archive missing `ld.lld` (a scratch `tar`) and run the `tar` line. Expected: `Not found in archive`, exit 2.
  - Check the YAML parses: `python3 -c 'import sys,yaml; yaml.safe_load(open(sys.argv[1]))' .github/workflows/release.yml`, or `actionlint` if installed.
- [ ] **Step 4:** Commit `Publish rig's debug information beside each release`. Push, and update `## Changed`.

### Task 4: CI packs, and tests what it packed

**Files:**
- Modify:
  - `.github/workflows/ci.yml`:
    - the top comment `:12-18`: the Pack step refuses where the glibc check failed before;
    - `:124-128`: `Build (release)` becomes `Pack (release)`, `run: scripts/package_linux.sh`, with a comment saying it builds the release compiler as release.yml does, packs it, and checks the archive;
    - then `The packed files in bin/` (Decision 5);
    - remove `raylib's glibc` `:130-157`;
    - the release tests' comment: they run on the packed files;
  - `scripts/package_linux.sh:62-70`: CI runs this script too, so there's no other copy of the glibc comparison;
  - `CONTRIBUTING.md`:
    - `:139`, the sentence about `vars.CI_RUNNER`: packing refuses there; it no longer says the release alone packs;
    - `:147`, "CI's `raylib's glibc` step makes the same comparison" becomes "CI runs the script too";
    - `:160`, the Tests rule: CI's release-build tests run on the files the archive ships, `rig` and `ld.lld` stripped.

**Interfaces:**
- Consumes: Tasks 2 and 3 (`package_linux.sh`; the swap step's two lines, kept identical in both workflows).

- [ ] **Step 1: Edit `ci.yml`** (Files, above). Check the YAML parses (Task 3, Step 3).
- [ ] **Step 2: Commit** `Pack in CI, and run the release tests on the packed files`. Push.
- [ ] **Step 3: Watch CI.** The `linux` job must show:
  - `Pack (release)` printing `rig version`, then `wrote dist/rig-linux-x64.tar.gz` and `wrote dist/rig-linux-x64-debug.tar.gz`, with no `strip:` or `objcopy:` warning (Review Focus 3);
  - `The packed files in bin/` passing;
  - `End-to-end tests (release)` passing with gdb, network and raylib required, now on the stripped files.

  If noble's binutils fails on clang 23's output, stop and report it: the fallback (`llvm-objcopy` from the pinned LLVM, which `get_llvm.sh` would have to keep) is a maintainer's choice.
- [ ] **Step 4: The full commands** (Global Constraints, before the final review), both release builds included, and both package scripts.
- [ ] **Step 5: The PR body.** Give the sizes, measured in Tasks 2 and 3, against `main`'s (Fact 8):
  - both archives, before and after, in bytes and MB;
  - `rig` and `ld.lld` raw and gzipped;
  - both debug archives.

  Note that the Linux numbers come from WSL's build. CI's and the release's may differ by a few hundred KB, and a Release dry run after merge (Question 3) gives the real ones.

## Not in this plan

- **Stripping on Windows:** there is nothing to strip (Fact 1).
- **`build.sh` without `-g` in release builds:** the issue keeps local debug information.
- **A build-id note in `rig`** (`-Wl,--build-id`), which would let debuginfod and `/usr/lib/debug/.build-id/` find `rig.debug`. The debug link is enough beside an installation. A build-id is a `build.sh` change for another issue, if wanted.
- **Reproducible archives** (tar's file times): unchanged by this plan.
- **Notices for code inside LLVM's own tree** (Fact 6): rig links the same code, and that's outside this issue.

## Questions for the maintainer

1. **Where rig's debug information goes.** The issue leaves this open. Sizes are about 4.1 MB for Linux's `rig.debug` and about 10 MB for Windows' `rig.pdb`, compressed (Fact 4).
   - **(a) Release assets** `rig-linux-x64-debug.tar.gz` and `rig-windows-x64-debug.zip`, in `SHA256SUMS`. Kept as long as the release, and anyone can debug a crash in any release's `rig`. It adds two files to the Releases page and two fixed names to the contract.
   - **(b) Workflow artifacts only** (the run's `linux` and `windows` artifacts). There's no new public file, but GitHub deletes artifacts after the retention period (90 days by default), so an older release's crash can't be debugged with them. A rebuild of the tag doesn't reliably reproduce the same addresses (absolute paths, the runner's checkout).
   - **(c) Neither.** The simplest option: a release `rig` can only be debugged by rebuilding it.
   - **Recommendation: (a).** It's cheap, durable, and matches the exact binaries shipped. This plan is written for (a). (b) drops Decision 10's publish changes, and (c) drops the debug archives and gdb's check, keeping only the strip and the `readelf` checks.
2. **CI packing.** Today CI never runs `package_linux.sh`. It copies only its glibc comparison.
   - **(a) CI packs** (Decision 6). `Pack (release)` replaces `Build (release)` and `raylib's glibc`, and CI's release tests run on the stripped files. A broken strip, a missing notice or a broken archive check fails the PR, not the release. It costs about 15 s.
   - **(b) CI doesn't pack.** Only the release workflow's dry run would show a packing problem, and CI's release tests stay on the unstripped `bin/`.
   - **Recommendation: (a).**
3. **A Release dry run after merge.** `release.yml` refuses anything but `main`, so Task 3's workflow changes are first run for real after merge: the debug uploads, publish's `SHA256SUMS`, and the Windows debug zip on `windows-latest`.
   - **(a) Run the Release workflow as a dry run** right after this PR merges (as after #259), and fix what it shows in a follow-up.
   - **(b) Wait for 0.6.0's release.**
   - **Recommendation: (a).** A dry run is running now. Start the next one only after it finishes.
4. **libxml2's per-file notices** (Decision 7). Ship only upstream's `Copyright`, or also the notices of `dict.c`, `list.c`, `hash.c` and `timsort.h`?
   - The ISC-style ones ask that the notice "appear in all copies", and `timsort.h`'s MIT notice must be "included in all copies or substantial portions". `modules/raylib/NOTICES` set the precedent of carrying such notices.
   - **Recommendation: ship both,** as Decision 7 says. It adds about 2 KB.

## Settled by the maintainer

1. **Debug files: release assets.** `rig-linux-x64-debug.tar.gz` (`rig.debug`) and `rig-windows-x64-debug.zip` (`rig.pdb`) are published with each release and listed in `SHA256SUMS`.
2. **CI packing: yes.** CI runs `package_linux.sh` on every push, in place of its release build step; its separate glibc check is dropped, since the script does it. CI's release tests run on the stripped files.
3. **Release dry run:** one runs right after this PR merges.
4. **libxml2 notices: all of them.** `LICENSE-LIBXML2.txt` carries libxml2's `Copyright` file and the notices of `dict.c`, `list.c`, `hash.c` and `timsort.h`, per version.
