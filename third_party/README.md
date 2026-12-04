# Third-party licences

Rig's compiler links LLVM's libraries statically, and its release archives ship LLVM's linker beside it (`ld.lld` on Linux, `lld-link.exe` on Windows), and libclang, which `rig bindings` loads (`libclang.so.23.1` on Linux, `libclang.dll` on Windows), with clang's own headers in `clang/include/`. LLVM and clang are under the Apache License 2.0 with LLVM Exceptions, which asks that whoever receives it gets a copy of the licence. LLVM's release builds of libclang link zstd statically, and on Windows zlib too: zstd is under the BSD 3-Clause licence, which asks a binary's documentation to reproduce its copyright notice and conditions, and zlib under its own licence, whose notice the archive carries as well. (LLVM's linkers hold zstd too, which issue #281 tracks.) On Linux the compiler also links mbedTLS and TF-PSA-Crypto, its TLS for `rig get` and `rig fetch`, each under Apache-2.0 OR GPL-2.0-or-later; Rig takes them under the Apache License 2.0, which asks the same. Windows' compiler uses WinHTTP and links neither. So the archives carry these files (CONTRIBUTING.md, "Releasing"):

| File | In the archives as | From |
|---|---|---|
| `llvm/LICENSE.TXT` | `LICENSE-LLVM.txt` | `llvm/LICENSE.TXT` of llvm-project at `llvmorg-23.1.5` |
| `lld/LICENSE.TXT` | `LICENSE-LLD.txt` | `lld/LICENSE.TXT` of llvm-project at `llvmorg-23.1.5` |
| `clang/LICENSE.TXT` | `LICENSE-CLANG.txt`, for libclang and clang's headers | `clang/LICENSE.TXT` of llvm-project at `llvmorg-23.1.5` |
| `zstd/1.4.8/LICENSE` | `LICENSE-ZSTD.txt`, in the Linux archive only, for libclang's zstd | `LICENSE` of zstd at `v1.4.8`, Ubuntu 22.04's, whose static library LLVM's Linux release links (its `libclang.so.23.1.5` holds the string `1.4.8`) |
| `zstd/1.5.7/LICENSE` | `LICENSE-ZSTD.txt`, in the Windows archive only, for libclang's zstd | `LICENSE` of zstd at `v1.5.7`, which `llvm/utils/release/build_llvm_release.bat` builds at `llvmorg-23.1.5` |
| `zlib/LICENSE` | `LICENSE-ZLIB.txt`, in the Windows archive only, for libclang's zlib | `LICENSE` of zlib at `v1.3.2`, which that script builds (the Linux libclang loads the system's `libz.so.1` instead) |
| `mbedtls/LICENSE` | `LICENSE-MBEDTLS.txt`, in the Linux archive only | `LICENSE` of the mbedTLS 4.1.2 release |
| `mbedtls/tf-psa-crypto/LICENSE` | `LICENSE-TF-PSA-CRYPTO.txt`, in the Linux archive only | `tf-psa-crypto/LICENSE` of the mbedTLS 4.1.2 release (TF-PSA-Crypto 1.1.2) |

LLVM's, lld's and clang's licences, the first three, are copied by hand, byte for byte: LLVM's release archives, which `scripts/get_llvm.sh` and `get_llvm.bat` download, don't include them. When those scripts' pinned version changes, copy the new release's three files here and change the tag above; and see which zstd and zlib its release builds use, in `build_llvm_release.bat` for Windows and in the Linux libclang's strings, and copy their licences here in the same way, byte for byte from those releases' tags. mbedTLS's and TF-PSA-Crypto's, the last two, come with the rest of `mbedtls/`, below.

One test's input is third-party too, and isn't in the archives: `tests/bindings/raylib/header.h` is raylib 6.2's `src/raylib.h`, byte for byte, which `rig bindings` is tested on, with raylib's zlib licence beside it as `LICENSE`, both from raylib's `6.2` tag.

`mbedtls/` is upstream's source of mbedTLS 4.1.2 LTS and of TF-PSA-Crypto 1.1.2, which its release carries in `tf-psa-crypto/`: the subset `build.sh` compiles, the `.c` and `.h` files of the directories `scripts/get_mbedtls.sh` lists, with the two licences, byte for byte and at their paths in the release, its default configs included. That script is the only way it changes: it downloads the pinned release, checks its SHA-256, and copies the subset in again, so never edit a file here. When its pinned version changes, run it and change the versions above.
