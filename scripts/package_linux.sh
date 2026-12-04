#!/bin/sh
# package_linux.sh: builds the release rig and packs it for a release, as
# dist/rig-linux-x64.tar.gz. The release workflow runs it; so can anyone.
#
# The archive holds, at its top level (no directory around them):
#   rig        the compiler, an optimised build (./build.sh release)
#   ld.lld     LLVM's linker, which rig runs from its own directory (spec
#              10.6): without it rig can't link a program
#   rig_runtime.o
#              Rig's runtime, which rig links into every program from its
#              own directory (spec 10.6): the start-up, _start, and the
#              few functions glibc's development files would add
#   libclang.so.23.1
#              clang's C API, which rig bindings loads from rig's own
#              directory (spec 10.10), named as its SONAME; no other command
#              needs it. The copy packed is stripped of its symbol tables
#              and static relocations (strip --strip-all), bin/'s left as it
#              is; the archive's checks below run with the stripped one
#   clang/include/
#              clang's own headers (stddef.h, stdarg.h...), which rig
#              bindings gives libclang
#   modules/   the modules that ship with rig (Preload, Basic, Compiler),
#              which rig finds in modules/ beside rig (spec 2.14)
#   LICENSE, README.md
#   LICENSE-LLVM.txt, LICENSE-LLD.txt, LICENSE-CLANG.txt
#              the licences of LLVM, which rig links statically, of ld.lld,
#              and of libclang and clang's headers (third_party/README.md)
#   LICENSE-ZSTD.txt
#              the licence of zstd 1.4.8, which LLVM's release build of
#              libclang links statically (third_party/README.md)
#   LICENSE-MBEDTLS.txt, LICENSE-TF-PSA-CRYPTO.txt
#              the licences of mbedTLS and TF-PSA-Crypto, rig's TLS on
#              Linux, which build.sh compiles into it (third_party/README.md);
#              Windows' archive has neither, since its rig uses WinHTTP
#
# Then it checks the archive as someone downloading it would use it: it
# unpacks it into a temporary directory and, with the rig it holds,
#   - builds tests/run/hello.rig, runs the program and compares what it
#     prints with tests/run/hello.out;
#   - builds a copy of tests/build/load_across_files, a build program,
#     which imports the Compiler module, as `rig build try/build.rig`, runs
#     the game it makes and compares what it prints with game.out;
#   - builds tests/run/basic_string.rig, which imports Basic, runs it and
#     compares what it prints with basic_string.out;
#   - writes the bindings of tests/bindings/resource_headers/header.h with
#     rig bindings, which loads the archive's stripped libclang and reads
#     clang's headers in its clang/include, and looks for ok's line in them.
# Every program imports Preload without asking, hello too, so all three
# builds find the archive's modules/, beside its rig: Preload in each,
# Compiler and Basic in theirs.

set -e
cd "$(dirname "$0")/.."
root=$(pwd)
archive=dist/rig-linux-x64.tar.gz

./build.sh release
bin/rig version
# libclang's file, as build.sh names it beside rig: its SONAME,
# libclang.so.MAJOR.MINOR, the only libclang.so.* there, as build.sh
# removes any other first. One more there, put by something else, stops
# the script rather than pack the wrong one.
libclang=
for file in bin/libclang.so.*; do
    [ -z "$libclang" ] || { echo "package_linux.sh: more than one libclang.so.* in bin/" >&2; exit 1; }
    libclang=${file#bin/}
done
[ -f "bin/$libclang" ] || { echo "package_linux.sh: build.sh put no libclang.so.* in bin/" >&2; exit 1; }
files="rig ld.lld rig_runtime.o $libclang clang modules LICENSE README.md LICENSE-LLVM.txt LICENSE-LLD.txt LICENSE-CLANG.txt LICENSE-ZSTD.txt LICENSE-MBEDTLS.txt LICENSE-TF-PSA-CRYPTO.txt"

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
# dash, Ubuntu's sh, runs the EXIT trap on a signal only if the shell exits
# through it: Ctrl+C would otherwise leave the directory behind.
trap 'exit 1' INT TERM HUP
mkdir "$stage/pack" "$stage/check"
cp bin/rig bin/ld.lld bin/rig_runtime.o "bin/$libclang" LICENSE README.md "$stage/pack/"
# libclang, 221 MB as the LLVM release has it, carries what no one running
# it needs: symbol tables, and the static relocations it was linked with
# (--emit-relocs), which refer to them. The packed copy is stripped of all
# of it (149 MB); its dynamic symbols, by which rig finds its functions,
# stay, as --strip-all keeps .dynsym and what loading needs.
strip --strip-all "$stage/pack/$libclang"
cp -R modules bin/clang "$stage/pack/"
cp third_party/llvm/LICENSE.TXT "$stage/pack/LICENSE-LLVM.txt"
cp third_party/lld/LICENSE.TXT "$stage/pack/LICENSE-LLD.txt"
cp third_party/clang/LICENSE.TXT "$stage/pack/LICENSE-CLANG.txt"
cp third_party/zstd/1.4.8/LICENSE "$stage/pack/LICENSE-ZSTD.txt"
cp third_party/mbedtls/LICENSE "$stage/pack/LICENSE-MBEDTLS.txt"
cp third_party/mbedtls/tf-psa-crypto/LICENSE "$stage/pack/LICENSE-TF-PSA-CRYPTO.txt"

mkdir -p dist
rm -f "$archive"
# Owned by root, as unpacked files usually are, not by whoever packed them.
# shellcheck disable=SC2086 # $files is a list of names
tar -czf "$archive" --owner=0 --group=0 --numeric-owner -C "$stage/pack" $files

tar -xzf "$archive" -C "$stage/check"
(cd "$stage/check" && ./rig build "$root/tests/run/hello.rig" -o hello && ./hello > hello.txt)
if ! cmp -s "$stage/check/hello.txt" tests/run/hello.out; then
    echo "package_linux.sh: the packed rig's hello doesn't print tests/run/hello.out" >&2
    exit 1
fi

# The build program, built from the directory above it, as the runner's
# fixed case does: its files and its game are relative to try/.
mkdir "$stage/check/try"
cp -R tests/build/load_across_files/. "$stage/check/try/"
if ! (cd "$stage/check" && ./rig build try/build.rig && try/game > game.txt); then
    echo "package_linux.sh: the packed rig couldn't build and run tests/build/load_across_files" >&2
    exit 1
fi
if ! cmp -s "$stage/check/game.txt" tests/build/load_across_files/game.out; then
    echo "package_linux.sh: the packed rig's build program makes a game that doesn't print tests/build/load_across_files/game.out" >&2
    exit 1
fi

if ! (cd "$stage/check" && ./rig build "$root/tests/run/basic_string.rig" -o basic && ./basic > basic.txt); then
    echo "package_linux.sh: the packed rig couldn't build and run tests/run/basic_string.rig" >&2
    exit 1
fi
if ! cmp -s "$stage/check/basic.txt" tests/run/basic_string.out; then
    echo "package_linux.sh: the packed rig's basic_string doesn't print tests/run/basic_string.out" >&2
    exit 1
fi

# rig bindings, with the archive's libclang and clang's headers beside its
# rig, and no system header (-nostdlibinc): ok's line must be among what it
# writes.
if ! (cd "$stage/check" && ./rig bindings "$root/tests/bindings/resource_headers/header.h" -o b.rig --library b \
    -- -nostdlibinc); then
    echo "package_linux.sh: the packed rig couldn't write the bindings of tests/bindings/resource_headers/header.h" >&2
    exit 1
fi
if ! grep -qx 'ok :: (flag: bool, format: \*u8, \.\.) -> s32 #foreign b;' "$stage/check/b.rig"; then
    echo "package_linux.sh: the packed rig's bindings of tests/bindings/resource_headers/header.h have no ok" >&2
    exit 1
fi
echo "package_linux.sh: wrote $archive"
