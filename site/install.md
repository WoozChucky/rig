---
title: Install
---

# Install Rig

[![The latest release](https://img.shields.io/github/v/release/WoozChucky/rig)](https://github.com/WoozChucky/rig/releases/latest)

Each release of Rig has the compiler built for Windows (x64), Linux (x86-64) and, from the release after 0.6.0 on, macOS (Apple Silicon), each with LLVM's linker, Rig's runtime (on Windows and Linux), the modules that ship with Rig, and libclang with clang's headers for `rig bindings` beside it, and the VS Code extension. The [release notes](https://github.com/WoozChucky/rig/releases/latest) say what is new; [every release](https://github.com/WoozChucky/rig/releases) is on GitHub.

Rig is early: the language will change from one release to the next.

## Install with one command

On **Linux** (x86-64) and on **macOS** (14 or later, on Apple Silicon), in a terminal:

```sh
curl -fsSL https://woozchucky.github.io/rig/install.sh | sh
```

On **Windows** (x64), in PowerShell (Windows PowerShell, which comes with Windows, or PowerShell 7):

```powershell
irm https://woozchucky.github.io/rig/install.ps1 | iex
```

On macOS, install Apple's Command Line Tools first, if you haven't got them: `xcode-select --install`. Rig builds every program with their SDK, and the script stops, saying so, when they aren't there.

Either command installs the latest release for your user alone, with no administrator rights and no questions asked. It does what the [steps by hand](#install-by-hand) below do:

1. It downloads the archive and `SHA256SUMS`, and checks the archive's SHA-256. If it doesn't match, the script stops, with nothing installed.
2. It unpacks the archive into `%LOCALAPPDATA%\Programs\rig` on Windows, or into `~/.local/share/rig` on Linux and macOS, linked as `~/.local/bin/rig`, overwriting the files already there. The `modules` and `clang` folders there are replaced whole, so a file a module or clang's headers no longer have doesn't stay behind.
3. It puts Rig on your `PATH`, unless it is there already. On Windows, it adds the folder to your user `PATH` as [step 4 for Windows](#windows) does. On Linux and macOS, when `~/.local/bin` isn't on the `PATH`, it adds the line below, once, to the end of your shell's startup files: on Linux `~/.profile` and `~/.bashrc`, and `~/.zshrc` if you have one; on macOS `~/.zshrc` and `~/.profile`, and `~/.bash_profile` if you have one:

   ```sh
   export PATH="$HOME/.local/bin:$PATH"  # added by Rig's installer
   ```

   For another shell, such as fish, it says what to add.
4. It installs the [VS Code extension](#vs-code-extension), if `code` is on your `PATH`.
5. It builds and runs hello world, to check that Rig works on your system. If the build fails, Rig stays installed, and the script says what to do. From the release after 0.3.0 on, Rig needs nothing else installed, so a failed build is a bug: the script asks you to report it, with the build's output. For 0.3.0 and earlier, it says what to install: the [requirements](#requirements) below. If hello world builds but doesn't run, the script says so: something else stopped the program, such as a temporary folder that doesn't let programs run, or an antivirus.
6. It prints `rig version`'s line, such as `rig 0.2.0 (89de631d10c7 2026-11-13) LLVM 23.1.5`. If it says to, open a new terminal (one opened before doesn't see the new `PATH`); then build a program with `rig build hello.rig`.

**To upgrade**, run the command again: it overwrites the files, and adds nothing to the `PATH` the second time.

**To uninstall**, run it with `--uninstall` on Linux and macOS, or `-Uninstall` on Windows, as the next section shows. It removes the folder (and on Linux and macOS the link), its entry in your user `PATH` (Windows) or the line it added to each shell file (Linux and macOS), and the VS Code extension when `code` is on your `PATH`.

### Options

On Linux and macOS, the options go after `sh -s --`; on Windows, the script is run as a script block to take them:

```sh
curl -fsSL https://woozchucky.github.io/rig/install.sh | sh -s -- --version 0.2.0
```

```powershell
& ([scriptblock]::Create((irm https://woozchucky.github.io/rig/install.ps1))) -Version 0.2.0
```

| Linux and macOS | Windows | |
|---|---|---|
| `--version 0.2.0` | `-Version 0.2.0` | Install that release instead of the latest. On macOS it must be one after 0.6.0: the earlier ones have no macOS download. |
| `--no-modify-path` | `-NoModifyPath` | Leave your `PATH` alone: the user `PATH` on Windows, the shell files on Linux and macOS. |
| `--no-vscode` | `-NoVSCode` | Don't install the VS Code extension (with the uninstall option: don't remove it). |
| `--uninstall` | `-Uninstall` | Remove Rig. |
| `--help` | `-Help` | Say what the script does, and list the options. |

The scripts are in the repository, to read before you run them: [install.sh](https://github.com/WoozChucky/rig/blob/main/site/public/install.sh) and [install.ps1](https://github.com/WoozChucky/rig/blob/main/site/public/install.ps1).

## Install by hand

The steps the scripts take, one at a time, for those who would rather see each one. (The scripts also build hello world, to check that Rig works; [Requirements](#requirements) says how.)

### Download

| For | File |
|---|---|
| Windows x64 | [rig-windows-x64.zip](https://github.com/WoozChucky/rig/releases/latest/download/rig-windows-x64.zip): `rig.exe`, with LLVM's `lld-link.exe`, Rig's runtime (`rig_runtime.lib`, `ucrtbase.lib`, `kernel32.lib`), libclang (`libclang.dll`) with clang's headers (the `clang` folder) for `rig bindings`, and the `modules` folder, raylib's libraries (`raylib.lib`, `raylib.dll`) among them |
| Linux x86-64 | [rig-linux-x64.tar.gz](https://github.com/WoozChucky/rig/releases/latest/download/rig-linux-x64.tar.gz): `rig`, with LLVM's `ld.lld`, Rig's runtime (`rig_runtime.o`), libclang (`libclang.so.23.1`) with clang's headers (the `clang` folder) for `rig bindings`, and the `modules` folder, raylib's libraries (`libraylib.a`, `libraylib.so`) among them |
| macOS 14 or later, Apple Silicon | [rig-macos-arm64.tar.gz](https://github.com/WoozChucky/rig/releases/latest/download/rig-macos-arm64.tar.gz): `rig`, with LLVM's `ld64.lld`, libclang (`libclang.dylib`) with clang's headers (the `clang` folder) for `rig bindings`, and the `modules` folder, raylib's libraries (`libraylib.a`, `libraylib.dylib`) among them. It needs Apple's Command Line Tools |
| VS Code 1.91 or later | [rig-vscode.vsix](https://github.com/WoozChucky/rig/releases/latest/download/rig-vscode.vsix): the extension |
| | [SHA256SUMS](https://github.com/WoozChucky/rig/releases/latest/download/SHA256SUMS): the SHA-256 of each of the release's files |

The links always get the latest release. The commands below download it, check it, and install it for your user alone, with no administrator rights. Each archive's files are at its top level: the linker, the runtime's files and the `modules` folder must stay in the same folder as `rig`, which runs the linker from there, links every program with the runtime's files from there, and finds there Preload, which every program imports, and the modules a program imports (`#import "Basic";`): without that folder rig compiles nothing. `rig bindings` loads libclang from there too, and gives it the headers in the `clang` folder; without them every other command still works.

### Windows

In PowerShell (Windows PowerShell, which comes with Windows, or PowerShell 7):

1. Download the archive and the checksums into a folder of their own:

   ```powershell
   cd (New-Item -ItemType Directory -Force "$env:TEMP\rig-download")
   irm https://github.com/WoozChucky/rig/releases/latest/download/rig-windows-x64.zip -OutFile rig-windows-x64.zip
   irm https://github.com/WoozChucky/rig/releases/latest/download/SHA256SUMS -OutFile SHA256SUMS
   ```

2. Check the archive against `SHA256SUMS`. This prints `rig-windows-x64.zip: OK`; if it stops with `rig-windows-x64.zip: FAILED` instead, the file is not the one released: download it again, and don't go on.

   ```powershell
   $sum = ((Select-String -Path SHA256SUMS -Pattern ' rig-windows-x64\.zip$').Line -split ' ')[0]
   if ((Get-FileHash -Algorithm SHA256 rig-windows-x64.zip).Hash -eq $sum) { 'rig-windows-x64.zip: OK' } else { throw 'rig-windows-x64.zip: FAILED, its checksum is not the one in SHA256SUMS' }
   ```

3. Unpack it into `%LOCALAPPDATA%\Programs\rig`, overwriting the files already there, then delete the download. The first two lines remove the `modules` and `clang` folders an older release put there, so that a file a module or clang's headers no longer have doesn't stay behind:

   ```powershell
   Remove-Item -Recurse -Force "$env:LOCALAPPDATA\Programs\rig\modules" -ErrorAction SilentlyContinue
   Remove-Item -Recurse -Force "$env:LOCALAPPDATA\Programs\rig\clang" -ErrorAction SilentlyContinue
   Expand-Archive -Force rig-windows-x64.zip "$env:LOCALAPPDATA\Programs\rig"
   cd ~; Remove-Item -Recurse "$env:TEMP\rig-download"
   ```

4. Add that folder to your user `PATH`, unless it is there already:

   ```powershell
   $rig = "$env:LOCALAPPDATA\Programs\rig"
   $path = (Get-Item HKCU:\Environment).GetValue('Path', '', 'DoNotExpandEnvironmentNames')
   if (($path -split ';') -notcontains $rig) {
       $new = if (-not $path) { $rig } elseif ($path.EndsWith(';')) { "$path$rig;" } else { "$path;$rig" }
       New-ItemProperty HKCU:\Environment Path -PropertyType ExpandString -Force -Value $new > $null
       [Environment]::SetEnvironmentVariable('RIG_PATH_CHANGED', '1', 'User'); [Environment]::SetEnvironmentVariable('RIG_PATH_CHANGED', [NullString]::Value, 'User')
   }
   ```

   This edits the user `PATH` as stored, so its other entries stay exactly as they are: one written with a variable, such as `%USERPROFILE%\.dotnet\tools`, keeps the variable. The folder goes at the end, before the `;` the `PATH` may end with, so that taking it off again gives back the `PATH` you had. The last line only tells Windows that the environment changed (setting and removing a variable broadcasts that; `[NullString]::Value` removes it in PowerShell 7 too, where `$null` would leave it set to nothing), so the terminals you open next see the new `PATH`.

5. Open a new terminal (one opened before doesn't see the new `PATH`), and check:

   ```powershell
   rig version
   ```

   It prints the version, the commit it was built from and LLVM's version, such as `rig 0.2.0 (89de631d10c7 2026-11-13) LLVM 23.1.5`.

**To upgrade**, run steps 1 to 3 again: they overwrite the files. The `PATH` is already set.

**To uninstall**, delete the folder, and take it off your user `PATH`:

```powershell
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\Programs\rig"
$path = (Get-Item HKCU:\Environment).GetValue('Path', '', 'DoNotExpandEnvironmentNames')
New-ItemProperty HKCU:\Environment Path -PropertyType ExpandString -Force -Value ((($path -split ';') -ne "$env:LOCALAPPDATA\Programs\rig") -join ';') > $null
[Environment]::SetEnvironmentVariable('RIG_PATH_CHANGED', '1', 'User'); [Environment]::SetEnvironmentVariable('RIG_PATH_CHANGED', [NullString]::Value, 'User')
```

### Linux

In a terminal:

1. Download the archive and the checksums into a folder of their own:

   ```sh
   download="$(mktemp -d)" && cd "$download"
   curl -fLO https://github.com/WoozChucky/rig/releases/latest/download/rig-linux-x64.tar.gz
   curl -fLO https://github.com/WoozChucky/rig/releases/latest/download/SHA256SUMS
   ```

2. Check the archive against `SHA256SUMS`. This prints `rig-linux-x64.tar.gz: OK`; if it prints `FAILED`, the file is not the one released: download it again, and don't go on.

   ```sh
   sha256sum -c --ignore-missing SHA256SUMS
   ```

3. Unpack it into `~/.local/share/rig`, overwriting the files already there, then delete the download. The `modules` and `clang` folders an older release put there are removed first, so that a file a module or clang's headers no longer have doesn't stay behind:

   ```sh
   mkdir -p ~/.local/share/rig && rm -rf ~/.local/share/rig/modules ~/.local/share/rig/clang && tar xzf rig-linux-x64.tar.gz -C ~/.local/share/rig
   cd ~ && rm -rf "$download"
   ```

4. Link `rig` into `~/.local/bin`, the folder for your own programs on the `PATH` (`rig` finds `ld.lld`, `rig_runtime.o`, `modules`, libclang and `clang` beside the file the link points to):

   ```sh
   mkdir -p ~/.local/bin && ln -sf ~/.local/share/rig/rig ~/.local/bin/rig
   ```

5. Check:

   ```sh
   rig version
   ```

   It prints the version, the commit it was built from and LLVM's version, such as `rig 0.2.0 (89de631d10c7 2026-11-13) LLVM 23.1.5`.

   If the shell can't find `rig`, `~/.local/bin` isn't on your `PATH` yet. Ubuntu's `~/.profile` adds it when the folder exists as you log in, so if step 4 made it, log out and in again. Otherwise add it in `~/.bashrc` and open a new terminal:

   ```sh
   echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc
   ```

**To upgrade**, run steps 1 to 3 again: they overwrite the files, and the link stays.

**To uninstall**, delete the folder and the link:

```sh
rm -rf ~/.local/share/rig
rm -f ~/.local/bin/rig
```

### macOS

In a terminal:

1. Install Apple's Command Line Tools, if you haven't got them. It opens a window that asks before it installs:

   ```sh
   xcode-select --install
   ```

2. Download the archive and the checksums into a folder of their own:

   ```sh
   download="$(mktemp -d)" && cd "$download"
   curl -fLO https://github.com/WoozChucky/rig/releases/latest/download/rig-macos-arm64.tar.gz
   curl -fLO https://github.com/WoozChucky/rig/releases/latest/download/SHA256SUMS
   ```

3. Check the archive against `SHA256SUMS`. This prints `rig-macos-arm64.tar.gz: OK`; if it prints `FAILED`, the file is not the one released: download it again, and don't go on.

   ```sh
   shasum -a 256 --ignore-missing -c SHA256SUMS
   ```

4. Unpack it into `~/.local/share/rig`, removing the folder an older release was unpacked into first, then delete the download:

   ```sh
   rm -rf ~/.local/share/rig && mkdir -p ~/.local/share/rig && tar xzf rig-macos-arm64.tar.gz -C ~/.local/share/rig
   cd ~ && rm -rf "$download"
   ```

5. Link `rig` into `~/.local/bin` (`rig` finds `ld64.lld`, `modules`, libclang and `clang` beside the file the link points to), and put that folder on your `PATH`, once:

   ```sh
   mkdir -p ~/.local/bin && ln -sf ~/.local/share/rig/rig ~/.local/bin/rig
   echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.zshrc
   ```

6. Check, in a new terminal:

   ```sh
   rig version
   ```

   It prints the version, the commit it was built from and LLVM's version.

::: warning If you downloaded the archive with a browser
macOS marks what a browser downloads, and refuses to run a marked program that isn't signed with an Apple certificate, as Rig's isn't: it says that `rig` can't be opened, or that Apple could not verify it. Once you have checked the archive (step 3) and unpacked it (step 4), take the mark off:

```sh
xattr -dr com.apple.quarantine ~/.local/share/rig
```

`curl` doesn't mark what it downloads, so the steps above and the one-line install don't need this.
:::

**To upgrade**, run steps 2 to 4 again: the link stays.

**To uninstall**, delete the folder and the link, and the line from `~/.zshrc`:

```sh
rm -rf ~/.local/share/rig
rm -f ~/.local/bin/rig
```

## Container image

Each release from 0.6.0 on is also a container image, `ghcr.io/woozchucky/rig:VERSION-slim`, with `ghcr.io/woozchucky/rig:slim` the newest release's: a small image (distroless, about 80 MB to download) holding the release's `rig`, `ld.lld`, Rig's runtime and the `modules` folder, for `linux/amd64`. It's slim because it leaves out libclang and clang's headers, so `rig bindings` says libclang is missing; for it, install the release's archive. Its programs are Linux programs, built against glibc as on Linux above, and run where glibc 2.34 or later is (a program calling newer C functions needs a newer one), the image included.

Build a program in the current directory with it, as yourself, so the files it writes are yours:

```sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" ghcr.io/woozchucky/rig:slim build hello.rig
```

The image runs `rig` in `/work`, so mount the directory with the program there, and run it as a user who can write that directory: without `--user` it's the image's own, `nonroot` (65532). A raylib program can't be built in it, as the image has no OpenGL or X libraries. `rig get`, `rig fetch`, and a build that imports libraries from `rig.lock`, need the cache: make it first, so it is yours and not made by Docker for root, then mount it and name it with `RIG_CACHE`: `mkdir -p ~/.cache/rig`, then `-v "$HOME/.cache/rig:/cache" -e RIG_CACHE=/cache`.

## Requirements

From the release after 0.3.0 on, Rig needs nothing installed besides itself. `rig build` links a program with the linker and Rig's runtime beside `rig`, against the C runtime every system has, as section 10.6 of [the specification](/spec/implementation#106-linking) says: on Windows (10 or later) the Universal C Runtime, `ucrtbase.dll`, and `kernel32.dll`; on Linux glibc's shared libraries, `libc.so.6` and `libm.so.6`; on macOS (14 or later, on Apple Silicon) `libSystem`. Visual Studio and glibc's development files aren't needed, and aren't read when they are installed.

**macOS** is the exception: Rig needs Apple's Command Line Tools there (`xcode-select --install`), or Xcode. `rig build` links every program against their SDK, and `rig bindings` reads the system's headers from it. The programs Rig builds need neither.

`rig bindings`, which writes a C header's declarations as Rig, reads the header with the libclang beside `rig`, as section 10.10 of [the specification](/spec/implementation#1010-the-bindings-generator) says. On Windows it needs nothing more. On Linux libclang needs zlib's `libz.so.1`, which most systems have (`sudo apt install zlib1g` on Debian and Ubuntu, `sudo dnf install zlib` on Fedora), as the linker `ld.lld` beside `rig` does, so `rig build` needs it too. A header that includes the C library's own headers, `<stdio.h>` or `<time.h>` say, needs them where `rig bindings` runs: on Windows the Windows SDK's, which Visual Studio's C++ workload installs, and on Linux glibc's development files (`sudo apt install libc6-dev` on Debian and Ubuntu, `sudo dnf install glibc-devel` on Fedora). A header that includes only clang's own, `<stdarg.h>`, `<stddef.h>` or `<stdbool.h>` as raylib's does, needs neither.

A raylib program (`#import "raylib";`) needs nothing more to build on Windows: raylib's libraries are in the `modules` folder, built against the system's own DLLs, as section 10.11 of [the specification](/spec/implementation#1011-the-raylib-module) says. On Linux building or running one needs `libGL.so.1` and `libX11.so.6`, which a desktop has (`sudo apt install libgl1 libx11-6` on Debian and Ubuntu, `sudo dnf install libglvnd-glx libX11` on Fedora). On macOS it needs nothing more: the frameworks raylib uses are the system's. Opening its window needs an OpenGL 3.3 driver, which a graphics card's or Mesa's has, and on Linux an X server, which XWayland is on a Wayland desktop. Playing sound on Linux needs ALSA's `libasound.so.2` or PulseAudio's `libpulse.so.0`, which a desktop has; without either, raylib plays to a silent device, and `IsAudioDeviceReady()` is still true.

Fetching libraries over HTTPS, `rig get` and `rig fetch` of an `https://` URL, checks the host's certificate against the authorities the system trusts, as section 10.9 of [the specification](/spec/implementation#109-libraries-riglock-the-cache-and-the-checksum) says. Windows has them. On macOS they're those of the system's file `/etc/ssl/cert.pem`, which hasn't got a certificate you added to the Keychain, a company's say. On Linux they're the CA certificates most systems have, which the `ca-certificates` package installs (`sudo apt install ca-certificates` on Debian and Ubuntu, `sudo dnf install ca-certificates` on Fedora); a minimal container image may have none. On either, `SSL_CERT_FILE` names a file of others to use instead. Building needs neither.

0.3.0 and earlier releases link with the platform's development files, so each system needs them:

- **Windows** needs Visual Studio, or its free [Build Tools](https://visualstudio.microsoft.com/downloads/), with the **Desktop development with C++** workload: it brings the C runtime, the Windows SDK and Microsoft's linker, `link.exe`. Rig links with the newest installation's `link.exe`, or with the `lld-link.exe` beside `rig.exe` when the installation has none, against the same libraries.
- **Linux** needs glibc's development files, among them its start files (`crt1.o`, `crti.o`, `crtn.o`), `libc.so` and `libm.so`: `sudo apt install libc6-dev` on Debian and Ubuntu, `sudo dnf install glibc-devel` on Fedora; Arch's `glibc` has them. Rig links with the `ld.lld` beside it.

To check that Rig works, whatever its release, save hello world as `hello.rig`, in a folder of your own:

```rig
puts :: (s: *u8) -> s32 #foreign libc;
main :: () { puts("Hello, World!"); }
```

Build it and run it. On Windows:

```powershell
rig build hello.rig
.\hello.exe
```

On Linux and macOS:

```sh
rig build hello.rig
./hello
```

Both print `Hello, World!`. From the release after 0.3.0 on, `rig build` also says how long each of its steps took (`--quiet` leaves that out). `rig build` writes the program in the current folder (`hello.exe` with its debug information, `hello.pdb`, on Windows; `hello` on Linux; `hello` with `hello.dSYM` on macOS) and its object file in `.build`. When the linker fails, or something it needs is missing, `rig` prints the reason, then `rig: error: linking failed`.

## VS Code extension

The extension highlights `.rig` files, `rig.lock` and `rig bindings`' options files, shows the errors of `rig lsp`, Rig's language server, as you type, with its hover, definitions, references, outline, completion, signature help, inlay hints and rename, builds, runs and debugs the current file, and lists a project's libraries in its Libraries view, which adds, removes and fetches them. The [one-line install](#install-with-one-command) installs it when `code` is on your `PATH`; to install it yourself, download [rig-vscode.vsix](https://github.com/WoozChucky/rig/releases/latest/download/rig-vscode.vsix) and install it from the folder it is in:

```sh
code --install-extension rig-vscode.vsix
```

or in VS Code: the Extensions view, its `...` menu, **Install from VSIX...**, and pick the file.

::: warning Not by double-clicking
On Windows, double-clicking the `.vsix` file opens Visual Studio's VSIX Installer when Visual Studio is installed, which fails with "One or more extensions are for Visual Studio Code. Try installing them in Visual Studio Code." Install it from VS Code, as above.
:::

The extension runs the `rig` on your `PATH` (or the one its setting `rig.compilerPath` names), and needs one with `rig lsp`, Rig's language server, as this release's is: restart VS Code after installing Rig, so it sees the new `PATH`. Debugging also needs Microsoft's [C/C++ extension](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cpptools), and gdb on Linux (`sudo apt install gdb`); on macOS the Command Line Tools' lldb serves. The extension's [README](https://github.com/WoozChucky/rig/blob/main/editors/vscode/README.md) says what it does and how to set it up.

Other editors run `rig lsp` themselves: [Editors](/editors) says how to set up Neovim, Helix and Sublime Text.

## Build from source

To build the compiler yourself, with its pinned LLVM release, [CONTRIBUTING.md](https://github.com/WoozChucky/rig/blob/main/CONTRIBUTING.md#building) says how, on Windows, Linux and macOS, and how to run its tests.
