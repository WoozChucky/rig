#!/bin/sh
# package_linux.sh: builds the release rig and packs it for a release, as
# dist/rig-linux-x64.tar.gz, with rig's debug information beside it, as
# dist/rig-linux-x64-debug.tar.gz. The release workflow runs it, and CI
# on every pull request and every push to main, which then tests the packed
# files; so can anyone.
#
# The archive holds, at its top level (no directory around them):
#   rig        the compiler, an optimised build (./build.sh release),
#              stripped (strip --strip-all) of its debug information and
#              symbol tables, with a debug link to rig.debug (below)
#   ld.lld     LLVM's linker, which rig runs from its own directory (spec
#              10.6): without it rig can't link a program. Stripped as rig
#              is, of its symbol tables and static relocations
#   rig_runtime.o
#              Rig's runtime, which rig links into every program from its
#              own directory (spec 10.6): the start-up, _start, and the
#              few functions glibc's development files would add
#   libclang.so.23.1
#              clang's C API, which rig bindings loads from rig's own
#              directory (spec 10.10), named as its SONAME; no other command
#              needs it. Stripped as ld.lld is
#   clang/include/
#              clang's own headers (stddef.h, stdarg.h...), which rig
#              bindings gives libclang
#   modules/   the modules that ship with rig (Preload, Basic, Compiler,
#              Testing, Network, Encoding, Dynamic, Threads, raylib), which
#              rig finds in modules/ beside rig (spec 2.14);
#              raylib's (spec 10.11) holds its libraries, libraylib.a and
#              libraylib.so, which scripts/get_raylib.sh builds into
#              modules/raylib/lib (git-ignored), with raylib.h, raylib's
#              zlib licence, LICENSE, and the notices of the code it
#              bundles, NOTICES
#   LICENSE, README.md
#   LICENSE-LLVM.txt, LICENSE-LLD.txt, LICENSE-CLANG.txt
#              the licences of LLVM, which rig links statically, of ld.lld,
#              and of libclang and clang's headers (third_party/README.md)
#   LICENSE-LLVM-THIRD-PARTY.txt
#              the notices of the code by others in LLVM's own source tree
#              that rig, ld.lld and libclang are built with, such as its
#              regular expressions and xxHash (third_party/README.md)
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
# Only the copies packed are stripped: bin/'s files are left as they are,
# so a local build keeps its debug information, and the archive's checks
# below run with the stripped ones.
#
# The debug archive holds rig.debug alone, at its top level: the packed
# rig's debug information, kept apart (objcopy --only-keep-debug) before
# rig was stripped. Unpacked beside rig, as in ~/.local/share/rig, it is
# what gdb reads for rig's source lines and names: gdb finds it by rig's
# debug link, which names it and holds its CRC.
#
# Then it checks the archive as someone downloading it would use it: it
# unpacks it into a temporary directory and checks that
# LICENSE-LIBXML2.txt and LICENSE-LLVM-THIRD-PARTY.txt are there and not
# empty, that rig, ld.lld and libclang have no symbol table and no debug
# section left (readelf -S), and that rig's debug link names rig.debug.
# With the debug archive unpacked there too, gdb must find main's line in
# src/main.cpp through that link, and rig and rig.debug must hold the
# same GNU build ID (readelf -n), which build.sh links rig with. Then,
# with the rig it holds, it
#   - builds tests/run/hello.rig, runs the program and compares what it
#     prints with tests/run/hello.out;
#   - builds a copy of tests/build/load_across_files, a build program,
#     which imports the Compiler module, as `rig build try/build.rig`, runs
#     the game it makes and compares what it prints with game.out;
#   - builds tests/run/basic_string.rig, which imports Basic, runs it and
#     compares what it prints with basic_string.out;
#   - runs rig test on tests/test/pass/main.rig, whose tests import
#     Testing and Basic, and compares what it prints with expected.out;
#   - runs rig test on tests/network/readme_example.rig, the echo server
#     of Network's README against its clients over the loopback, which
#     imports Network, and must pass (its output isn't compared: rig
#     test's report is checked above);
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
# Compiler, Basic, Testing, Network and raylib in theirs.
#
# It refuses to pack, before building anything, without raylib's two
# libraries in modules/raylib/lib (run scripts/get_raylib.sh first) or
# without gdb, which the check of rig.debug runs, and, once rig is built,
# if libraylib.so needs a newer glibc than rig does: the highest
# GLIBC_x.y among the versions of the names each takes from glibc
# (objdump -T). The release would then need that glibc, where rig alone
# runs on an older one: get_raylib.sh links against the glibc of the
# system it runs on, so build raylib where rig is built, on the release's
# runner. CI runs this script too (ci.yml's Pack step), on the same image
# as the release, so the comparison is made here alone.

set -e
cd "$(dirname "$0")/.."
root=$(pwd)
archive=dist/rig-linux-x64.tar.gz
debug_archive=dist/rig-linux-x64-debug.tar.gz

for file in libraylib.a libraylib.so; do
    if [ ! -f "modules/raylib/lib/$file" ]; then
        echo "package_linux.sh: modules/raylib/lib has no $file; run scripts/get_raylib.sh first" >&2
        exit 1
    fi
done
if ! command -v gdb > /dev/null; then
    echo "package_linux.sh: gdb is needed to check rig.debug; install it (sudo apt install gdb)" >&2
    exit 1
fi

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
    echo "package_linux.sh: modules/raylib/lib/libraylib.so needs glibc $raylib_glibc, newer than rig's $rig_glibc, which would raise the glibc a release needs; get_raylib.sh links against the glibc of the system it runs on, so run get_raylib.sh and this script on a system whose glibc is no newer than the release's runner's; in CI and the release workflow, set vars.CI_RUNNER to such an image, noble (24.04) today" >&2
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
files="rig ld.lld rig_runtime.o $libclang clang modules LICENSE README.md LICENSE-LLVM.txt LICENSE-LLD.txt LICENSE-CLANG.txt LICENSE-LLVM-THIRD-PARTY.txt LICENSE-ZSTD.txt LICENSE-LIBXML2.txt LICENSE-MBEDTLS.txt LICENSE-TF-PSA-CRYPTO.txt"

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
# dash, Ubuntu's sh, runs the EXIT trap on a signal only if the shell exits
# through it: Ctrl+C would otherwise leave the directory behind.
trap 'exit 1' INT TERM HUP
mkdir "$stage/pack" "$stage/check" "$stage/debug"
cp bin/rig bin/ld.lld bin/rig_runtime.o "bin/$libclang" LICENSE README.md "$stage/pack/"
# libclang, 221 MB as the LLVM release has it, carries what no one running
# it needs: symbol tables, and the static relocations it was linked with
# (--emit-relocs), which refer to them. The packed copy is stripped of all
# of it (149 MB); its dynamic symbols, by which rig finds its functions,
# stay, as --strip-all keeps .dynsym and what loading needs.
strip --strip-all "$stage/pack/$libclang"
# rig and ld.lld carry what no one running them needs too: rig, built with
# -g, its debug information and symbol tables; ld.lld, as the LLVM release
# has it, its symbol tables and static relocations. Both are stripped as
# libclang is: rig finds C functions with dlsym, which reads .dynsym, and
# installs no crash handler that would print symbol names. --strip-all,
# as --strip-unneeded keeps ld.lld's static relocations, leaving it 54 MB
# bigger.
# rig's debug information is kept apart first, as rig.debug, for the debug
# archive; then rig is stripped, and given a debug link to rig.debug: its
# name, by which gdb finds it beside rig, and its CRC, by which gdb checks
# that it is this rig's. The order matters: the link holds the CRC of
# rig.debug as written, so it is added last, to the stripped rig.
objcopy --only-keep-debug "$stage/pack/rig" "$stage/debug/rig.debug"
# objcopy gives it rig's mode, executable; it is data, which gdb only
# reads.
chmod 644 "$stage/debug/rig.debug"
strip --strip-all "$stage/pack/rig" "$stage/pack/ld.lld"
objcopy --add-gnu-debuglink="$stage/debug/rig.debug" "$stage/pack/rig"
cp -R modules bin/clang "$stage/pack/"
cp third_party/llvm/LICENSE.TXT "$stage/pack/LICENSE-LLVM.txt"
cp third_party/lld/LICENSE.TXT "$stage/pack/LICENSE-LLD.txt"
cp third_party/clang/LICENSE.TXT "$stage/pack/LICENSE-CLANG.txt"
cp third_party/llvm/THIRD-PARTY.TXT "$stage/pack/LICENSE-LLVM-THIRD-PARTY.txt"
cp third_party/zstd/1.4.8/LICENSE "$stage/pack/LICENSE-ZSTD.txt"
cp third_party/libxml2/2.15.1/LICENSE "$stage/pack/LICENSE-LIBXML2.txt"
cp third_party/mbedtls/LICENSE "$stage/pack/LICENSE-MBEDTLS.txt"
cp third_party/mbedtls/tf-psa-crypto/LICENSE "$stage/pack/LICENSE-TF-PSA-CRYPTO.txt"

mkdir -p dist
# Neither archive is left from an earlier run: both are written anew.
rm -f "$archive" "$debug_archive"
# Owned by root, as unpacked files usually are, not by whoever packed them.
# shellcheck disable=SC2086 # $files is a list of names
tar -czf "$archive" --owner=0 --group=0 --numeric-owner -C "$stage/pack" $files
tar -czf "$debug_archive" --owner=0 --group=0 --numeric-owner -C "$stage/debug" rig.debug

tar -xzf "$archive" -C "$stage/check"
# libxml2's notice, which ld.lld's static copy asks for, and those of the
# code by others in LLVM's tree: there, and not empty.
for notice in LICENSE-LIBXML2.txt LICENSE-LLVM-THIRD-PARTY.txt; do
    [ -s "$stage/check/$notice" ] || { echo "package_linux.sh: the archive has no $notice" >&2; exit 1; }
done
# The stripped files: no symbol table and no debug section left in any of
# them. readelf runs on its own first, so that a file it can't read stops
# the script rather than pass for stripped.
for file in rig ld.lld "$libclang"; do
    sections=$(readelf -S -W "$stage/check/$file")
    if printf '%s\n' "$sections" | grep -qE '\.symtab|\.debug_'; then
        echo "package_linux.sh: the packed $file still has its symbol table or debug information" >&2
        exit 1
    fi
done
# rig's debug link names rig.debug, and gdb, with the debug archive
# unpacked beside rig, finds main's source line through it. gdb checks the
# CRC the link holds against rig.debug's, so a rig.debug that isn't this
# rig's shows no line. -nx reads no gdbinit, and debuginfod off keeps gdb
# from asking for, or fetching, rig.debug over the network
# (DEBUGINFOD_URLS, which Ubuntu sets).
if ! readelf --string-dump=.gnu_debuglink "$stage/check/rig" | grep -q ' rig\.debug$'; then
    echo "package_linux.sh: the packed rig has no debug link to rig.debug" >&2
    exit 1
fi
tar -xzf "$debug_archive" -C "$stage/check"
if ! (cd "$stage/check" && gdb -batch -nx -iex 'set debuginfod enabled off' -ex 'info line main' ./rig < /dev/null) \
    | grep -q 'of "src/main\.cpp"'; then
    echo "package_linux.sh: gdb finds no source line for main in the packed rig with rig.debug beside it" >&2
    exit 1
fi
# The build ID, by which other tools pair the two: there, and the same in
# both. readelf runs on its own first, as above. Of what it says on
# stderr, one line is dropped: for rig.debug it can't find the program
# interpreter's name, whose section --only-keep-debug emptied, which is
# no error of the file's.
build_id() {
    notes=$(readelf -n "$1" 2> "$stage/readelf.txt") || { cat "$stage/readelf.txt" >&2; return 1; }
    grep -v 'Unable to find program interpreter name' "$stage/readelf.txt" >&2 || true
    printf '%s\n' "$notes" | sed -n 's/^ *Build ID: *//p'
}
rig_id=$(build_id "$stage/check/rig")
debug_id=$(build_id "$stage/check/rig.debug")
if [ -z "$rig_id" ] || [ "$rig_id" != "$debug_id" ]; then
    echo "package_linux.sh: the packed rig and rig.debug don't hold the same build ID (rig: ${rig_id:-none}, rig.debug: ${debug_id:-none})" >&2
    exit 1
fi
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

# rig test, with the archive's Testing: the test program is built into
# .build and run there.
if ! (cd "$stage/check" && ./rig test "$root/tests/test/pass/main.rig" > tested.txt); then
    echo "package_linux.sh: the packed rig couldn't test tests/test/pass/main.rig" >&2
    exit 1
fi
if ! cmp -s "$stage/check/tested.txt" tests/test/pass/expected.out; then
    echo "package_linux.sh: the packed rig's rig test of tests/test/pass/main.rig doesn't print its expected.out" >&2
    exit 1
fi

# A Network program, from the archive's modules/Network: the README's echo
# server and its clients, over the loopback alone.
if ! (cd "$stage/check" && ./rig test "$root/tests/network/readme_example.rig" > network.txt); then
    echo "package_linux.sh: the packed rig couldn't test tests/network/readme_example.rig" >&2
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
echo "package_linux.sh: wrote $debug_archive"
