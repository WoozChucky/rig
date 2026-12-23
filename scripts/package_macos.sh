#!/bin/sh
# package_macos.sh: builds the release rig on a Mac with Apple Silicon and
# packs it for a release, as dist/rig-macos-arm64.tar.gz, with rig's debug
# information beside it, as dist/rig-macos-arm64-debug.tar.gz. The release
# workflow runs it, and CI, which then tests the packed files; so can
# anyone with such a Mac. package_linux.sh is its counterpart on Linux, and
# package_windows.bat on Windows.
#
# The archive holds, at its top level (no directory around them):
#   rig        the compiler, an optimised build (./build.sh release),
#              stripped of its debug information and its own symbols
#   ld64.lld   LLVM's linker, which rig runs from its own directory (spec
#              10.6): without it rig can't link a program. Stripped as rig
#              is
#   libclang.dylib
#              clang's C API, which rig bindings loads from rig's own
#              directory (spec 10.10); no other command needs it. Stripped
#              of its local symbols
#   clang/include/
#              clang's own headers (stddef.h, stdarg.h...), which rig
#              bindings gives libclang
#   modules/   the modules that ship with rig, which rig finds in modules/
#              beside rig (spec 2.14); raylib's (spec 10.11) holds its
#              libraries, libraylib.a and libraylib.dylib, which
#              scripts/get_raylib.sh builds into modules/raylib/lib
#              (git-ignored)
#   LICENSE, README.md
#   LICENSE-LLVM.txt, LICENSE-LLD.txt, LICENSE-CLANG.txt,
#   LICENSE-LLVM-THIRD-PARTY.txt, LICENSE-ZSTD.txt, LICENSE-MBEDTLS.txt,
#   LICENSE-TF-PSA-CRYPTO.txt
#              the licences and notices of what the three files above are
#              built with (third_party/README.md). zlib and libxml2 have
#              none here: on macOS both are the system's
#
# There is no runtime of Rig's: a program's start-up is the system's, in
# libSystem.
#
# The debug archive holds rig.dSYM alone, the packed rig's debug
# information, for debugging Rig itself. Unpacked beside rig, as in
# ~/.local/share/rig, lldb finds it there, and takes it because it holds
# the UUID rig holds.
#
# The files aren't signed with an Apple certificate, only as every program
# on Apple Silicon must be, ad hoc, by the linker that made them. strip
# signs what it changes again in the same way.
#
# Then it checks the archive as someone downloading it would use it,
# unpacked into a temporary directory: the notices, that rig, the linker and
# libclang were stripped, the signatures, that each file runs on macOS 14.0 (the oldest Rig
# supports, build.sh's MACOS_MIN) and loads the system's libraries alone,
# not one of this Mac's own (Homebrew's, say), and that rig and rig.dSYM
# are a pair. With the rig it holds it then builds, runs and tests the
# programs package_linux.sh does.
#
# It refuses to pack, before building anything, without raylib's two
# libraries in modules/raylib/lib (run scripts/get_raylib.sh first).

set -e
cd "$(dirname "$0")/.."
root=$(pwd)
archive=dist/rig-macos-arm64.tar.gz
debug_archive=dist/rig-macos-arm64-debug.tar.gz
oldest=14.0

die() {
    echo "package_macos.sh: $*" >&2
    exit 1
}

[ "$(uname -s)/$(uname -m)" = Darwin/arm64 ] || die "it packs Rig for macOS on a Mac with Apple Silicon; this is $(uname -s) $(uname -m)"
for file in libraylib.a libraylib.dylib; do
    [ -f "modules/raylib/lib/$file" ] || die "modules/raylib/lib has no $file; run scripts/get_raylib.sh first"
done

./build.sh release
bin/rig version

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' INT TERM HUP
mkdir "$stage/pack" "$stage/check" "$stage/debug"
cp bin/rig bin/ld64.lld bin/libclang.dylib LICENSE README.md "$stage/pack/"
cp -R bin/rig.dSYM "$stage/debug/"
# What no one running them needs goes: rig's debug information, which
# rig.dSYM holds, and the symbols of all three, some 50 MB. rig finds C
# functions, and libclang's, by the names they export, which stay: -x takes
# a library's local symbols alone. strip then signs each again, ad hoc. A
# signature with an Apple certificate would be made here, after it.
strip "$stage/pack/rig" "$stage/pack/ld64.lld"
strip -x "$stage/pack/libclang.dylib"
cp -R modules bin/clang "$stage/pack/"
cp third_party/llvm/LICENSE.TXT "$stage/pack/LICENSE-LLVM.txt"
cp third_party/lld/LICENSE.TXT "$stage/pack/LICENSE-LLD.txt"
cp third_party/clang/LICENSE.TXT "$stage/pack/LICENSE-CLANG.txt"
cp third_party/llvm/THIRD-PARTY.TXT "$stage/pack/LICENSE-LLVM-THIRD-PARTY.txt"
cp third_party/zstd/1.5.7/LICENSE "$stage/pack/LICENSE-ZSTD.txt"
cp third_party/mbedtls/LICENSE "$stage/pack/LICENSE-MBEDTLS.txt"
cp third_party/mbedtls/tf-psa-crypto/LICENSE "$stage/pack/LICENSE-TF-PSA-CRYPTO.txt"

mkdir -p dist
# Neither archive is left from an earlier run: both are written anew.
rm -f "$archive" "$debug_archive"
# Owned by root, as unpacked files usually are, not by whoever packed them.
# COPYFILE_DISABLE keeps macOS's tar from adding a ._NAME file for each
# file with extended attributes.
export COPYFILE_DISABLE=1
(cd "$stage/pack" && tar -czf "$root/$archive" --uid 0 --gid 0 --numeric-owner -- *)
tar -czf "$debug_archive" --uid 0 --gid 0 --numeric-owner -C "$stage/debug" rig.dSYM

tar -xzf "$archive" -C "$stage/check"
tar -xzf "$debug_archive" -C "$stage/check"
cd "$stage/check"

for notice in LLVM LLD CLANG LLVM-THIRD-PARTY ZSTD MBEDTLS TF-PSA-CRYPTO; do
    [ -s "LICENSE-$notice.txt" ] || die "the archive has no LICENSE-$notice.txt"
done
[ -z "$(find . -name '._*')" ] || die "the archive has files of extended attributes: $(find . -name '._*' | head -3)"

# Each tool's output is kept first, so that a file it can't read stops the
# script (set -e) rather than pass.
for file in rig ld64.lld libclang.dylib modules/raylib/lib/libraylib.dylib; do
    nm -ap "$file" > symbols.txt
    if grep -q ' OSO ' symbols.txt; then
        die "the packed $file still has its debug information"
    fi
    # LLVM's own files never had a debug map, only symbols, so what says
    # they were stripped is that they are smaller than bin/'s.
    if [ -f "$root/bin/$file" ] && [ "$(wc -c < "$file")" -ge "$(wc -c < "$root/bin/$file")" ]; then
        die "the packed $file is no smaller than bin/$file: it wasn't stripped"
    fi
    codesign -v "$file" || die "the packed $file has no valid signature"
    # The oldest macOS it says it runs on.
    commands=$(otool -l "$file")
    needs=$(printf '%s\n' "$commands" | awk '$1 == "minos" { print $2; exit }')
    [ -n "$needs" ] || die "the packed $file doesn't say which macOS it needs"
    if ! awk -v needs="$needs" -v oldest="$oldest" 'BEGIN {
        split(needs, n, "."); split(oldest, o, ".")
        exit !(n[1] + 0 < o[1] + 0 || (n[1] + 0 == o[1] + 0 && n[2] + 0 <= o[2] + 0)) }'; then
        die "the packed $file needs macOS $needs, newer than $oldest"
    fi
    # The libraries it loads, without its own name (a dynamic library's).
    # Every file loads libSystem, so none at all means they weren't read.
    otool -L "$file" > libraries.txt
    otool -D "$file" > own.txt
    libraries=$(awk 'NR > 1 { print $1 }' libraries.txt)
    own=$(awk 'NR > 1 { print $1 }' own.txt)
    [ -n "$libraries" ] || die "otool lists no library that the packed $file loads"
    for library in $libraries; do
        case $library in
            /usr/lib/* | /System/Library/*) ;;
            "$own") ;;
            *) die "the packed $file loads $library, which another Mac may not have" ;;
        esac
    done
done

# rig and rig.dSYM hold one UUID, by which lldb and Apple's crash reports
# pair them, and lldb finds main's source line through it.
uuid=$(dwarfdump --uuid rig | awk '{ print $2 }')
debug_uuid=$(dwarfdump --uuid rig.dSYM | awk '{ print $2 }')
if [ -z "$uuid" ] || [ "$uuid" != "$debug_uuid" ]; then
    die "the packed rig and rig.dSYM don't hold the same UUID (rig: ${uuid:-none}, rig.dSYM: ${debug_uuid:-none})"
fi
xcrun lldb --batch --no-lldbinit -o 'image lookup -v -n main' ./rig < /dev/null > lldb.txt
grep -q 'src/main\.cpp' lldb.txt || die "lldb finds no source line for main in the packed rig with rig.dSYM beside it"

# same FILE EXPECTED WHAT: what a program printed is what it should.
same() {
    cmp -s "$1" "$root/$2" || die "the packed rig's $3 doesn't print $2"
}

{ ./rig build "$root/tests/run/hello.rig" -o hello && ./hello > hello.txt; } ||
    die "the packed rig couldn't build and run tests/run/hello.rig"
same hello.txt tests/run/hello.out hello

# The build program, built from the directory above it, as the runner's
# fixed case does: its files and its game are relative to try/.
mkdir try
cp -R "$root/tests/build/load_across_files/." try/
{ ./rig build try/build.rig && try/game > game.txt; } ||
    die "the packed rig couldn't build and run tests/build/load_across_files"
same game.txt tests/build/load_across_files/game.out "build program's game"

{ ./rig build "$root/tests/run/basic_string.rig" -o basic && ./basic > basic.txt; } ||
    die "the packed rig couldn't build and run tests/run/basic_string.rig"
same basic.txt tests/run/basic_string.out basic_string

./rig test "$root/tests/test/pass/main.rig" > tested.txt || die "the packed rig couldn't test tests/test/pass/main.rig"
same tested.txt tests/test/pass/expected.out "rig test"

# A Network program: the README's echo server and its clients, over the
# loopback alone.
./rig test "$root/tests/network/readme_example.rig" > network.txt ||
    die "the packed rig couldn't test tests/network/readme_example.rig"

# rig bindings, with the archive's libclang and clang's headers, and no
# system header (-nostdlibinc): ok's line must be among what it writes.
./rig bindings "$root/tests/bindings/resource_headers/header.h" -o b.rig --library b -- -nostdlibinc ||
    die "the packed rig couldn't write the bindings of tests/bindings/resource_headers/header.h"
grep -qx 'ok :: (flag: bool, format: \*u8, \.\.) -> s32 #foreign b;' b.rig ||
    die "the packed rig's bindings of tests/bindings/resource_headers/header.h have no ok"

# A raylib program, linked statically and dynamically, each into a
# directory of its own, made first, as rig build writes into an existing
# one only. The dynamic one's gets a copy of libraylib.dylib, which the
# program finds beside itself.
mkdir static dynamic
for link in static dynamic; do
    dynamic=
    [ "$link" = static ] || dynamic="--dynamic raylib"
    # shellcheck disable=SC2086 # $dynamic is two words, or none
    { ./rig build "$root/tests/raylib/colors.rig" -o "$link/colors" $dynamic && "$link/colors" > "$link/colors.txt"; } ||
        die "the packed rig couldn't build and run tests/raylib/colors.rig ($link)"
    same "$link/colors.txt" tests/raylib/colors.out "colors ($link)"
done
[ -f dynamic/libraylib.dylib ] || die "the packed rig's --dynamic raylib didn't copy libraylib.dylib beside colors"

echo "package_macos.sh: wrote $archive"
echo "package_macos.sh: wrote $debug_archive"
