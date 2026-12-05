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
#   modules/   the modules that ship with rig (Preload, Basic, Compiler,
#              raylib), which rig finds in modules/ beside rig (spec 2.14);
#              raylib's (spec 10.11) holds its libraries, libraylib.a and
#              libraylib.so, which scripts/get_raylib.sh builds into
#              modules/raylib/lib (git-ignored), with raylib.h, raylib's
#              zlib licence, LICENSE, and the notices of the code it
#              bundles, NOTICES
#   LICENSE, README.md
#   LICENSE-LLVM.txt, LICENSE-LLD.txt, LICENSE-CLANG.txt
#              the licences of LLVM, which rig links statically, of ld.lld,
#              and of libclang and clang's headers (third_party/README.md)
#   LICENSE-ZSTD.txt
#              the licence of zstd 1.4.8, which LLVM's release builds of
#              libclang and ld.lld link statically (third_party/README.md)
#   LICENSE-LIBXML2.txt
#              the licence of libxml2 2.15.1, which LLVM's release build of
#              ld.lld links statically, with the notices of its files that
#              carry their own (third_party/README.md)
#   LICENSE-MBEDTLS.txt, LICENSE-TF-PSA-CRYPTO.txt
#              the licences of mbedTLS and TF-PSA-Crypto, rig's TLS on
#              Linux, which build.sh compiles into it (third_party/README.md);
#              Windows' archive has neither, since its rig uses WinHTTP
#
# Then it checks the archive as someone downloading it would use it: it
# unpacks it into a temporary directory, checks that LICENSE-LIBXML2.txt
# is there and not empty, and, with the rig it holds,
#   - builds tests/run/hello.rig, runs the program and compares what it
#     prints with tests/run/hello.out;
#   - builds a copy of tests/build/load_across_files, a build program,
#     which imports the Compiler module, as `rig build try/build.rig`, runs
#     the game it makes and compares what it prints with game.out;
#   - builds tests/run/basic_string.rig, which imports Basic, runs it and
#     compares what it prints with basic_string.out;
#   - writes the bindings of tests/bindings/resource_headers/header.h with
#     rig bindings, which loads the archive's stripped libclang and reads
#     clang's headers in its clang/include, and looks for ok's line in them;
#   - builds tests/raylib/colors.rig, which imports raylib and Basic, twice,
#     statically and with --dynamic raylib, the second with
#     libraylib.so.620 copied beside it, runs both and compares what each
#     prints with colors.out: its #run calls raylib through the archive's
#     libraylib.so while compiling, either way.
# Every program imports Preload without asking, hello too, so every build
# here finds the archive's modules/, beside its rig: Preload in each,
# Compiler, Basic and raylib in theirs.
#
# It refuses to pack, before building anything, without raylib's two
# libraries in modules/raylib/lib (run scripts/get_raylib.sh first), and,
# once rig is built, if libraylib.so needs a newer glibc than rig does:
# the highest GLIBC_x.y among the versions of the names each takes from
# glibc (objdump -T). The release would then need that glibc, where rig
# alone runs on an older one: get_raylib.sh links against the glibc of
# the system it runs on, so build raylib where rig is built, on the
# release's runner. ci.yml's "raylib's glibc" step makes the same
# comparison, since CI doesn't pack.

set -e
cd "$(dirname "$0")/.."
root=$(pwd)
archive=dist/rig-linux-x64.tar.gz

for file in libraylib.a libraylib.so; do
    if [ ! -f "modules/raylib/lib/$file" ]; then
        echo "package_linux.sh: modules/raylib/lib has no $file; run scripts/get_raylib.sh first" >&2
        exit 1
    fi
done

./build.sh release
bin/rig version
# The highest glibc version the file's names need: GLIBC_PRIVATE, which
# only glibc's own libraries use, isn't a version.
highest_glibc() {
    objdump -T "$1" | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/^GLIBC_//' | sort -uV | tail -1
}
rig_glibc=$(highest_glibc bin/rig)
raylib_glibc=$(highest_glibc modules/raylib/lib/libraylib.so)
if [ -z "$rig_glibc" ] || [ -z "$raylib_glibc" ]; then
    echo "package_linux.sh: objdump -T (binutils) found no glibc version in bin/rig or modules/raylib/lib/libraylib.so" >&2
    exit 1
fi
if [ "$(printf '%s\n%s\n' "$rig_glibc" "$raylib_glibc" | sort -V | tail -1)" != "$rig_glibc" ]; then
    echo "package_linux.sh: modules/raylib/lib/libraylib.so needs glibc $raylib_glibc, newer than rig's $rig_glibc, which would raise the glibc a release needs; get_raylib.sh links against the glibc of the system it runs on, so run get_raylib.sh and this script on a system whose glibc is no newer than the release's runner's, or leave packing to the release workflow" >&2
    exit 1
fi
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
files="rig ld.lld rig_runtime.o $libclang clang modules LICENSE README.md LICENSE-LLVM.txt LICENSE-LLD.txt LICENSE-CLANG.txt LICENSE-ZSTD.txt LICENSE-LIBXML2.txt LICENSE-MBEDTLS.txt LICENSE-TF-PSA-CRYPTO.txt"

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
cp third_party/libxml2/2.15.1/LICENSE "$stage/pack/LICENSE-LIBXML2.txt"
cp third_party/mbedtls/LICENSE "$stage/pack/LICENSE-MBEDTLS.txt"
cp third_party/mbedtls/tf-psa-crypto/LICENSE "$stage/pack/LICENSE-TF-PSA-CRYPTO.txt"

mkdir -p dist
rm -f "$archive"
# Owned by root, as unpacked files usually are, not by whoever packed them.
# shellcheck disable=SC2086 # $files is a list of names
tar -czf "$archive" --owner=0 --group=0 --numeric-owner -C "$stage/pack" $files

tar -xzf "$archive" -C "$stage/check"
# libxml2's notice, which ld.lld's static copy asks for: there, and not
# empty.
[ -s "$stage/check/LICENSE-LIBXML2.txt" ] || { echo "package_linux.sh: the archive has no LICENSE-LIBXML2.txt" >&2; exit 1; }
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

# A raylib program, from the archive's modules/raylib, linked statically
# and dynamically, each into a directory of its own, made first, as rig
# build writes into an existing one only. The dynamic one's must hold the
# copy of libraylib.so, named by its SONAME, which the program finds there
# by its RUNPATH; the program runs with it.
mkdir "$stage/check/static" "$stage/check/dynamic"
for link in static dynamic; do
    dynamic=
    [ "$link" = static ] || dynamic="--dynamic raylib"
    # shellcheck disable=SC2086 # $dynamic is two words, or none
    if ! (cd "$stage/check" && ./rig build "$root/tests/raylib/colors.rig" -o "$link/colors" $dynamic \
        && "$link/colors" > "$link/colors.txt"); then
        echo "package_linux.sh: the packed rig couldn't build and run tests/raylib/colors.rig ($link)" >&2
        exit 1
    fi
    if ! cmp -s "$stage/check/$link/colors.txt" tests/raylib/colors.out; then
        echo "package_linux.sh: the packed rig's colors ($link) doesn't print tests/raylib/colors.out" >&2
        exit 1
    fi
done
if [ ! -f "$stage/check/dynamic/libraylib.so.620" ]; then
    echo "package_linux.sh: the packed rig's --dynamic raylib didn't copy libraylib.so.620 beside colors" >&2
    exit 1
fi
echo "package_linux.sh: wrote $archive"
