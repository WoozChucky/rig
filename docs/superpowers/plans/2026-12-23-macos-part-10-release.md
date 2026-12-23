# macOS Release Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Rig release has a download for Apple Silicon, the one-line installer installs it, and the website and README say Rig runs on macOS.

**Architecture:** `scripts/package_macos.sh` is `package_linux.sh`'s counterpart: it builds the release, strips it, packs it with its notices, and tries the archive. A composite action, `prepare-macos`, gives the three jobs that run on a Mac the same LLVM, mbedTLS and raylib. `install.sh` picks its archive by system and checks what macOS needs before downloading. `test_install.sh` runs on both systems; on a Mac it installs the archive just packed, served from a `file://` release, since no published release has one yet.

**Tech Stack:** POSIX sh, Apple's `strip`, `codesign`, `dwarfdump`, `otool` and `lldb`, GitHub Actions (`macos-15`), VitePress.

**Spec:** `docs/superpowers/specs/2026-12-17-macos-port-design.md`, "Release and install" in the list of parts.

## Global Constraints

- Files: `rig-macos-arm64.tar.gz`, and `rig-macos-arm64-debug.tar.gz` holding `rig.dSYM`. The names are a contract, as the others are.
- Apple Silicon only, macOS 14.0 or later. An Intel Mac is refused by a message naming Apple Silicon.
- Unsigned: no Developer ID and no notarization. The linker's ad-hoc signatures stay valid. Signing must fit in later as one step between stripping and packing.
- The Command Line Tools are required, and looked for before anything is downloaded. Nothing asks for administrator rights, and nothing opens a window.
- Linux and Windows archives, installers and jobs do what they did.
- `site/` and the root README name macOS now: they reach the website only when the milestone branch is merged into `main`.
- No comment, message or commit names this plan, its tasks or the design. LF line endings, scripts committed as executable. Pull request into `milestone/macos`.

## Measured before this plan

A trial archive on an M1 Pro, macOS 26.6, from `./build.sh release` (50 s):

- Apple's `strip` on `rig` and `ld64.lld`, and `strip -x` on `libclang.dylib`, take them from 61, 146 and 150 MB to 50, 127 and 130 MB, and **leave the ad-hoc signature valid** (`codesign -v`). The archive is 105 MB; `rig.dSYM`, packed, is 3.4 MB.
- The packed `rig` builds and runs hello and `tests/raylib/colors.rig`, and writes the bindings of `resource_headers`.
- `rig`, `ld64.lld` and `libclang.dylib` each say `minos 14.0`.
- LLVM's macOS `lld` and libclang hold zstd **1.5.7** (the string is in `lld`), whose licence `third_party/zstd/1.5.7` already has. zlib and libxml2 are the system's, so neither needs a notice.
- There is no `rig_runtime.o` on macOS. `install.sh` takes its absence for a release up to 0.3.0 and says to install glibc's files.
- zsh, macOS's shell, doesn't read `~/.profile`, and a new Mac has no `~/.zshrc`: `install.sh` as it is would leave `rig` off the `PATH`.
- `uname -m` says `x86_64` in a terminal run under Rosetta on an Apple Silicon Mac; `sysctl -n hw.optional.arm64` still says `1`.
- macOS has no `wget`, and its `sed -i` needs an argument.
- The Release workflow runs from `main` only, so its macOS job first runs in the dry run after the milestone's merge.

## Review Focus

1. **A Mac whose terminal runs under Rosetta** is Apple Silicon: it installs, and isn't refused as Intel. (Task 2)
2. **A new Mac with zsh and no `~/.zshrc`:** a new terminal finds `rig`. `--uninstall` takes the line out again. (Task 2)
3. **No Command Line Tools, or tools that don't work** (Xcode's licence not accepted): the installer stops first, says `xcode-select --install`, shows what `xcrun` said, and leaves nothing behind. `--uninstall` still works. (Task 2)
4. **A release without a macOS file** (`--version 0.6.0`, or the hours between the merge and the release): the message says that Rig 0.6.0 and earlier have no macOS download, not that the release doesn't exist. (Task 2)
5. **An archive that only works on the machine that built it:** a file needing a newer macOS than 14.0, or a library loaded from Homebrew's folders, stops the packing. (Task 1)

---

### Task 1: The archive

**Files:**
- Create: `scripts/package_macos.sh`
- Modify: `scripts/packed_into_bin.sh`, `third_party/README.md`

**Interfaces:**
- Produces: `dist/rig-macos-arm64.tar.gz` and `dist/rig-macos-arm64-debug.tar.gz`; `packed_into_bin.sh` works on both systems, picking the archive by `uname -s`.

- [ ] **Step 1: Write `package_macos.sh`'s checks, over an archive packed without stripping**

The checks run on the archive unpacked into a temporary directory, each failing with `package_macos.sh: ...` on stderr and status 1:

| Check | How |
|---|---|
| `LICENSE-ZSTD.txt`, `LICENSE-LLVM-THIRD-PARTY.txt`, `LICENSE-MBEDTLS.txt` there and not empty | `[ -s ]` |
| `rig`, `ld64.lld`, `libclang.dylib` hold no debug map and `rig` no local symbols | `nm -ap FILE` has no ` OSO `; `nm -a rig` has no `_main` line of type `t` |
| Each is signed, still validly | `codesign -v FILE` |
| Each, and `modules/raylib/lib/libraylib.dylib`, needs macOS 14.0 at most | `otool -l FILE`, `minos` |
| Each loads only the system's libraries | every `otool -L` path but the file's own id begins with `/usr/lib/` or `/System/Library/` |
| `rig` and `rig.dSYM` are a pair | the same `dwarfdump --uuid`, not empty |
| `rig.dSYM` beside `rig` gives source lines | `lldb --batch --no-lldbinit -o 'image lookup -v -n main' ./rig` names `src/main.cpp` |
| The programs `package_linux.sh` tries: `hello`, `load_across_files`, `basic_string`, `rig test` on `pass` and on `network/readme_example.rig`, the bindings of `resource_headers`, `raylib/colors` statically and with `--dynamic raylib` | the same commands and comparisons |

It refuses to start without `libraylib.a` and `libraylib.dylib` in `modules/raylib/lib` (`run scripts/get_raylib.sh first`), and on any system but Darwin on arm64.

- [ ] **Step 2: Run it on the Mac and watch it fail**

Run: `scripts/get_raylib.sh; scripts/package_macos.sh`
Expected: status 1, `package_macos.sh: the packed rig still has its debug information`.

- [ ] **Step 3: Strip**

`strip` on `rig` and `ld64.lld`, `strip -x` on `libclang.dylib`, in the staged copies. A comment marks the place where signing with a certificate would go. Packed: `rig ld64.lld libclang.dylib clang modules LICENSE README.md`, and the notices `LLVM`, `LLD`, `CLANG`, `LLVM-THIRD-PARTY`, `ZSTD` (1.5.7), `MBEDTLS`, `TF-PSA-CRYPTO`. `tar` with `--uid 0 --gid 0` and `COPYFILE_DISABLE=1`, so no `._` files go in.

- [ ] **Step 4: Run it, then prove four of the checks can fail**

Run: `scripts/package_macos.sh`
Expected: status 0, both files in `dist/`, the archive under 115 MB.
Then, one at a time in a scratch copy of the script: skip a notice, pack a `rig.dSYM` of the debug build, set the `minos` limit to 13.0, corrupt one byte of `ld64.lld`. Expected: each stops with its own message.

- [ ] **Step 5: `packed_into_bin.sh` on macOS**

It unpacks `rig`, `ld64.lld` and `libclang.dylib` from the macOS archive over `bin/`'s, by replacing the files, never writing into them (macOS kills a program whose signed file was written over). It fails if `bin/rig` still has a debug map.

Run: `scripts/packed_into_bin.sh && bin/unit-tests && bin/run-tests`
Expected: the whole suite passes with the packed files. On Linux the script does what it did.

- [ ] **Step 6: Licences, and commit**

`third_party/README.md`: `zstd/1.5.7` is the Windows and the macOS archives'; mbedTLS's two are the Linux and the macOS archives'; how the macOS version was read (`strings` on `lld`), and that zlib and libxml2 are the system's there.

```bash
git add --chmod=+x scripts/package_macos.sh && git add scripts third_party
git commit -m "Pack Rig for macOS"
```

### Task 2: The installer

**Files:**
- Modify: `site/public/install.sh`, `site/public/install.ps1`, `scripts/test_install.sh`, `scripts/test_install.ps1`

**Interfaces:**
- Consumes: Task 1's `dist/rig-macos-arm64.tar.gz`.
- Produces: `test_install.sh` reads `RIG_TEST_ARCHIVE`, the path of an archive to install in the real-install tests; on macOS it is required, on Linux it isn't read.

- [ ] **Step 1: Write the failing tests**

With stand-ins for `uname`, `sysctl`, `sw_vers`, `xcode-select` and `xcrun`, so they run on Linux too. Each failure leaves `HOME` empty, and says:

| System | Expected |
|---|---|
| Darwin x86_64, `hw.optional.arm64` missing | `Rig for macOS needs a Mac with Apple Silicon` |
| Darwin x86_64, `hw.optional.arm64` = 1 | installs the stand-in macOS release |
| Darwin arm64, macOS 13.6 | `Rig needs macOS 14 or later; this is macOS 13.6` |
| Darwin arm64, `xcode-select -p` fails | `xcode-select --install` |
| Darwin arm64, `xcrun --show-sdk-path` fails | the same, and what `xcrun` said |
| Darwin arm64, `--uninstall`, no tools | succeeds |
| Darwin arm64, a release with no macOS file, with `--version` and without | `Rig 0.6.0 and earlier have no macOS download` |
| Darwin arm64, a hello world that doesn't build | the bug message, never `glibc` |
| Linux aarch64 | `Rig is built for x86-64 Linux, x64 Windows and Apple Silicon Macs` |

And the shell files, on Darwin with an empty `HOME`: `~/.zshrc` and `~/.profile` are made and hold the line once; `~/.bash_profile` gets it only if it exists (bash then doesn't read `~/.profile`); no `~/.bashrc` is made; a second run adds nothing; `--uninstall` removes all of them.

- [ ] **Step 2: Run them and watch them fail**

Run: `scripts/test_install.sh` on Linux
Expected: FAILED at the first Darwin case, with today's message, "Rig is built for 64-bit Linux and Windows only for now".

- [ ] **Step 3: Implement**

`check_platform` sets `archive` and `system` (`linux` or `macos`). `check_macos_tools`, called by `install_rig` alone, before the first download. `xcode-select -p` is asked first: it never opens the window `xcrun` may. `add_path_line` and `remove_path_lines` take their files from one list for each system. The usage text names both systems.

`install.ps1`: on macOS its message gives the `install.sh` line, as on Linux; the two "only for now" messages become the sentence above.

- [ ] **Step 4: `test_install.sh` on a Mac**

`shasum -a 256` where there is no `sha256sum`, a portable edit in place of `sed -i`, the three `wget` cases skipped with a line saying so when there is none. The real installs (install, upgrade, `~/.local/bin` already on the `PATH`, uninstall) use `RIG_TEST_ARCHIVE` in a `file://` release with a stand-in `rig-vscode.vsix`. `--version 0.2.0` there expects the message about 0.6.0. The Linux run still downloads the published releases.

Run, on the Mac: `RIG_TEST_ARCHIVE=dist/rig-macos-arm64.tar.gz scripts/test_install.sh`
Run, on Linux: `shellcheck site/public/install.sh scripts/*.sh && scripts/test_install.sh`
Expected: `test_install.sh: all passed` on both. On Windows, `scripts/test_install.ps1` passes.

- [ ] **Step 5: Commit**

```bash
git add site/public scripts && git commit -m "Install Rig on macOS with install.sh"
```

### Task 3: CI and the Release workflow

**Files:**
- Create: `.github/actions/prepare-macos/action.yml`
- Modify: `.github/workflows/ci.yml`, `.github/workflows/release.yml`

**Interfaces:**
- Consumes: Task 1's scripts, Task 2's `RIG_TEST_ARCHIVE`.
- Produces: CI job `macos-release`; release job `macos`, artifact `macos` with both archives and `stamp/macos.txt`.

- [ ] **Step 1: `prepare-macos`**

The `macos` job's steps moved as they are, cache keys unchanged: LLVM, mbedTLS with its stamp, raylib with its `git diff`, and developer mode for lldb. The `macos` job uses it.

- [ ] **Step 2: `macos-release` in `ci.yml`**

`macos-15`, 90 minutes, beside `macos`: `package_macos.sh`, `packed_into_bin.sh`, unit tests, end-to-end tests with `RIG_DEBUGGER_TESTS`, `RIG_NETWORK_TESTS` and `RIG_RAYLIB_TESTS` required, then `test_install.sh` on the packed archive. The `install-script` job shellchecks `scripts/package_macos.sh` too.

- [ ] **Step 3: `macos` in `release.yml`**

The same steps on the release commit from the bundle, checked out as the `linux` job does, then `stamp/macos.txt` and the artifact. `publish` needs it, copies and lists both files in `SHA256SUMS`, checks its stamp, and attaches them: eight files in all. The header comment and the messages say three systems.

- [ ] **Step 4: Check**

Run: `actionlint` on both workflows, and `publish`'s "SHA256SUMS" and stamp steps by hand in a scratch directory with stand-in artifacts: once whole, once with `stamp/macos.txt` ending in `-dirty`.
Expected: no finding; eight files, `sha256sum -c` all OK; the dirty one stops with `The macos build says`.
The pull request's own run proves `macos-release`.

- [ ] **Step 5: Commit**

```bash
git add .github && git commit -m "Test and release the macOS archive"
```

### Task 4: The documentation

**Files:**
- Modify: `site/install.md`, `site/index.md`, `site/.vitepress/config.mts`, `site/editors.md`, `README.md`, `CONTRIBUTING.md`, `editors/vscode/README.md`, `docs/rig-spec.md`

- [ ] **Step 1: `site/install.md`**

macOS (Apple Silicon, 14 or later) in the introduction, the one command (Linux's, the same line), the shell files it writes there, the download table, "Install by hand" and "Requirements". By hand: `xcode-select --install` first; `shasum -a 256 --ignore-missing -c SHA256SUMS`; and for an archive downloaded with a browser, which macOS marks and then refuses to run, `xattr -dr com.apple.quarantine ~/.local/share/rig` once it is unpacked, with a sentence saying why: the release isn't signed with an Apple certificate. `curl`'s downloads aren't marked. Requirements: the Command Line Tools, whose SDK `rig build` links against and `rig bindings` reads; raylib needs nothing more; certificates are the system's. Debugging in VS Code as `editors/vscode/README.md` says.

- [ ] **Step 2: The rest**

Every sentence that says "Windows and Linux" and is about where Rig runs names macOS: `README.md` lines 5, 90, 92 and 93, `site/index.md` lines 7 and 28 (arm64 beside x86-64), `config.mts`'s description, `install.md`'s last section, and `docs/rig-spec.md` where the statement holds on macOS. `site/editors.md` line 9 says what was checked, so it stays unless a setup is checked on a Mac.

`CONTRIBUTING.md`: "Releasing" gets the `macos` job, the two files (what is stripped, how `rig.dSYM` is found, by its UUID), step 5's install on a Mac, and "eight files"; the CI section gets `macos-release`; "On macOS Rig builds and runs its tests, and builds programs for Linux" becomes what is true.

- [ ] **Step 3: Check and commit**

Run: `npm --prefix site ci && npm --prefix site run build`, and on the Mac the by-hand steps pasted from the built page, with the archive marked first (`xattr -w com.apple.quarantine "0081;0;Safari;" FILE`).
Expected: no dead link; `rig version` runs after the `xattr` line.

```bash
git add site README.md CONTRIBUTING.md editors docs && git commit -m "Say that Rig runs on macOS"
```

### Task 5: Everything together

- [ ] **Step 1:** Both whole suites on the Mac, with the packed files, and on Windows; `test_install.sh` on the Mac and on Linux; `package_linux.sh` and its suite in CI. Expected: 0 failed.
- [ ] **Step 2:** The whole-branch review and its fix pass, then the pull request into `milestone/macos`.

## After the pull request

Each is the owner's to start or approve:

1. Merge `main` into `milestone/macos` one last time, then a pull request of `milestone/macos` into `main`, merged with a merge commit.
2. The Release workflow as a dry run, which runs its `macos` job for the first time, then for real, soon after the merge: until the release is published, the website offers a macOS download that isn't there, and `install.sh` says so.
3. The one-line install on a Mac from the published release.
4. The roadmap issue names macOS.
