#!/bin/sh
# build.sh: builds Rig on Linux, and on macOS (Apple Silicon).
#
#   ./build.sh            a debug build (-O0)
#   ./build.sh release    an optimised build (-O2)
#
# Unity build: each program is one translation unit (src/rig.cpp includes
# every source file), so this script is the whole build system; rig and the
# unit tests also link mbedTLS's C objects, which it compiles too, and only
# when they've changed (below). LLVM comes
# from scripts/get_llvm.sh, in deps/llvm-linux unless RIG_LLVM_DIR says
# otherwise, and is linked statically. The compiler that builds Rig comes
# from there too: the pinned release's clang++, so every build, here or on
# CI, is made by the same clang whatever the system has installed. CXX names
# another compiler to try one (CXX=clang++-22 ./build.sh). Rig's runtime,
# which rig links into every program, is built here too (at the end), with
# the pinned clang whatever CXX says, freestanding, so the programs rig
# builds need nothing of glibc's development files (spec 10.6). mbedTLS,
# rig's TLS on Linux, from third_party/mbedtls, is compiled with that clang
# too, but before rig, which links it, and as ordinary C against glibc's
# headers (below). Beside rig in bin/ it also puts LLVM's linker and
# libclang, with clang's own headers in bin/clang/include, which rig
# bindings reads C headers with (spec 10.10): rig is compiled against
# libclang's headers but never linked with it, and loads it only for rig
# bindings.
#
# Every build is stamped with Rig's version, from the VERSION file, and the
# commit it is built from, from git (below; `rig version` shows them).
# build.bat does the same.
#
# On macOS LLVM is in deps/llvm-macos, and Rig is compiled and linked
# against the SDK of Apple's Command Line Tools, which xcrun names, for
# macOS 14 or later. On macOS it puts libclang beside rig, but not the
# linker and runtime that Linux's build puts there.

set -e
cd "$(dirname "$0")"

SYSTEM=$(uname -s)
if [ "$SYSTEM" = Darwin ]; then
    LLVM="${RIG_LLVM_DIR:-deps/llvm-macos}"
    # The SDK clang compiles and links against: the Command Line Tools'
    # (or Xcode's), as xcrun finds it. clang reads SDKROOT.
    if ! SDKROOT=$(xcrun --show-sdk-path 2> /dev/null) || [ -z "$SDKROOT" ]; then
        echo "build.sh: Apple's Command Line Tools are needed: xcode-select --install" >&2
        exit 1
    fi
    export SDKROOT
    MACOS_MIN=-mmacosx-version-min=14.0
    # clang on arm64 macOS makes no unwind tables when exceptions are off,
    # and with -g it then puts the call frame information of thunk.cpp's
    # assembly in __debug_frame, which no unwinder reads: a debugger, a
    # crash report or _Unwind_Backtrace couldn't step through the thunk.
    # Unwind tables for every function, as clang makes by default on Linux,
    # put it in __eh_frame.
    UNWIND=-funwind-tables
    JOBS=$(sysctl -n hw.ncpu)
else
    LLVM="${RIG_LLVM_DIR:-deps/llvm-linux}"
    MACOS_MIN=
    UNWIND=
    JOBS=$(nproc)
fi
OPT=-O0
BUILD=debug
if [ "$1" = release ]; then OPT=-O2 BUILD=release; fi

if [ ! -x "$LLVM/bin/llvm-config" ]; then
    echo "build.sh: LLVM not found in $LLVM; run scripts/get_llvm.sh first" >&2
    exit 1
fi
PINNED_CXX=0
if [ -z "$CXX" ]; then
    CXX="$LLVM/bin/clang++"
    PINNED_CXX=1
    # A deps/ made before get_llvm.sh kept clang has LLVM but no compiler.
    if [ ! -x "$CXX" ]; then
        echo "build.sh: clang not found in $LLVM; run scripts/get_llvm.sh again" >&2
        exit 1
    fi
fi
# mbedTLS (before rig) and Rig's runtime (at the end) are compiled by the
# pinned clang whatever CXX says, so that clang is looked for now, with CXX
# set too, before anything is compiled.
RUNTIME_CC="$LLVM/bin/clang"
if [ ! -x "$RUNTIME_CC" ]; then
    echo "build.sh: clang not found in $LLVM; run scripts/get_llvm.sh again" >&2
    exit 1
fi
# libclang, which build.sh puts beside rig (at the end), and its headers,
# which src/bindings.h includes, are looked for now too: a deps/ made before
# get_llvm.sh kept them has neither. Its file beside rig is named as its
# SONAME, libclang.so.MAJOR.MINOR (libclang.so.23.1), from llvm-config's
# version, 23.1.5; clang's own headers are in lib/clang/MAJOR/include.
LLVM_VERSION=$("$LLVM/bin/llvm-config" --version)
LLVM_MAJOR=${LLVM_VERSION%%.*}
LLVM_MINOR=${LLVM_VERSION#*.}
LLVM_MINOR=${LLVM_MINOR%%.*}
LIBCLANG="libclang.so.$LLVM_MAJOR.$LLVM_MINOR"
# The macOS release has one libclang file, with no version in its name.
if [ "$SYSTEM" = Darwin ]; then LIBCLANG=libclang.dylib; fi
if [ ! -e "$LLVM/lib/$LIBCLANG" ] || [ ! -f "$LLVM/include/clang-c/Index.h" ]; then
    echo "build.sh: libclang not found in $LLVM; run scripts/get_llvm.sh again" >&2
    exit 1
fi
# Which compiler made this build, first in its log: "clang version 23.1.5 ...",
# the first line clang prints. A compiler that doesn't run stops here, with
# what it said on stderr left in place, since that names the cause (a shared
# library the system lacks, say), and a message naming where the compiler
# came from: the pinned clang, or CXX.
if ! CXX_OUTPUT=$($CXX --version) || [ -z "$CXX_OUTPUT" ]; then
    if [ $PINNED_CXX = 1 ]; then
        echo "build.sh: the pinned clang, $CXX, failed to run (above); run scripts/get_llvm.sh again, or install the libraries it needs (libstdc++, libgcc_s, zlib)" >&2
    else
        echo "build.sh: CXX=$CXX failed to run (above); name a C++ compiler in CXX, or unset it to use the pinned clang" >&2
    fi
    exit 1
fi
CXX_VERSION=$(printf '%s\n' "$CXX_OUTPUT" | head -n 1)
echo "build.sh: $CXX: $CXX_VERSION"

# Progress: a unity build's compiles each take a while and print nothing
# when they succeed, so each step says what it's doing as it starts,
# numbered against the steps there are (STEPS: five, or four on macOS, which
# has no runtime to compile, and mbedTLS's when it's compiled, below), and the
# end says how long it all took. step's line names the step; its compile's
# warnings, if any, follow it.
START=$(date +%s)
STEP=0
STEPS=5
if [ "$SYSTEM" = Darwin ]; then STEPS=4; fi
step() {
    STEP=$((STEP + 1))
    echo "build.sh: [$STEP/$STEPS] $1"
}

# The stamp: the defines src/version.h reads.
#   RIG_VERSION        VERSION's one line, three numbers: 0.1.0
#   RIG_COMMIT         the commit's full hash, from git rev-parse HEAD
#   RIG_COMMIT_DIRTY   1 when git status lists a changed tracked file
#                      (untracked files don't make a build dirty), else 0
#   RIG_COMMIT_DATE    the commit's date, not the build's, so building the
#                      same commit again gives the same compiler: 2026-11-13
#   RIG_BUILD          debug or release
# Without git on the PATH, or outside a checkout (no .git here: a source
# archive), the commit and its date are "unknown" and the build isn't dirty.
# (.git is a directory in a clone and a file in a worktree; asking for it
# here keeps git from finding some other repository above this one.)
if [ ! -f VERSION ]; then
    echo "build.sh: VERSION is missing; it holds Rig's version, such as 0.1.0" >&2
    exit 1
fi
# Its first line, as build.bat reads it (a carriage return, should an editor
# leave one, isn't part of it).
VERSION_NUMBER=$(head -n 1 VERSION | tr -d '\r')
if ! printf '%s\n' "$VERSION_NUMBER" | grep -Eqx '[0-9]+\.[0-9]+\.[0-9]+'; then
    echo "build.sh: VERSION holds \"$VERSION_NUMBER\", not a version such as 0.1.0" >&2
    exit 1
fi
COMMIT=unknown
COMMIT_DATE=unknown
DIRTY=0
if [ -e .git ] && command -v git > /dev/null 2>&1 && HEAD_HASH=$(git rev-parse --verify -q HEAD 2> /dev/null); then
    COMMIT=$HEAD_HASH
    COMMIT_DATE=$(git log -1 --format=%cs 2> /dev/null) || COMMIT_DATE=unknown
    if [ -n "$(git --no-optional-locks status --porcelain --untracked-files=no 2> /dev/null)" ]; then DIRTY=1; fi
fi
# Each string becomes -DNAME="VALUE", a C string literal: the quotes are
# part of the word, which the shell splits FLAGS into but doesn't unquote.
STAMP="-DRIG_VERSION=\"$VERSION_NUMBER\" -DRIG_COMMIT=\"$COMMIT\" -DRIG_COMMIT_DIRTY=$DIRTY"
STAMP="$STAMP -DRIG_COMMIT_DATE=\"$COMMIT_DATE\" -DRIG_BUILD=\"$BUILD\""

# mbedTLS's public headers (third_party/mbedtls, below) are on the path as
# system headers, so the compiler's warnings are about Rig's code, not
# theirs.
MBEDTLS=third_party/mbedtls
MBEDTLS_PUBLIC="-isystem $MBEDTLS/include -isystem $MBEDTLS/tf-psa-crypto/include -isystem $MBEDTLS/tf-psa-crypto/drivers/builtin/include"
FLAGS="-std=c++23 -fno-exceptions -fno-rtti -g $OPT -Wall -Wextra $MACOS_MIN $UNWIND -I$LLVM/include $MBEDTLS_PUBLIC $STAMP"
# The LLVM components Rig uses: the IR (core), the optimiser's pipelines
# (passes), run when a build asks to be optimised, and the targets that turn
# it into object files: x86-64's everywhere, and on macOS AArch64's, the
# Mac's own (llvm_backend.cpp's target_is_built).
TARGETS="x86codegen x86asmparser x86desc x86info"
if [ "$SYSTEM" = Darwin ]; then
    TARGETS="$TARGETS aarch64codegen aarch64asmparser aarch64desc aarch64info"
fi
LLVM_LIBS="$("$LLVM/bin/llvm-config" --link-static --libfiles core passes target $TARGETS)"
# The system libraries LLVM uses. llvm-config --system-libs also names
# zlib, zstd and libxml2, which would make their development packages a
# requirement: the parts of LLVM Rig links don't need libxml2, and
# src/llvm_compression_stubs.cpp stands in for zlib and zstd.
# On macOS libSystem, which every program links, has them all.
SYSTEM_LIBS="-lpthread -lrt -ldl -lm"
LINK_ID=-Wl,--build-id
LINK_LLVM=
# LLVM's macOS release has its static libraries as LLVM bitcode (it's built
# with ThinLTO), which only a linker of the same LLVM can read: Apple's ld
# can't. So on macOS clang links with the pinned lld (bin/ld64.lld), which
# compiles that bitcode as it links, keeping what it compiled in
# .build/lto-cache for the next link.
if [ "$SYSTEM" = Darwin ]; then
    SYSTEM_LIBS= LINK_ID=
    LINK_LLVM="-fuse-ld=lld -Wl,-cache_path_lto,.build/lto-cache"
fi

# mbedTLS, rig's TLS on Linux, for rig get and rig fetch (spec 10.9): the
# release scripts/get_mbedtls.sh copies into third_party/mbedtls, with its
# default configs, unmodified. Its 110 .c files, those of the directories
# below, which are what the release's own Makefiles compile, are compiled
# as C by the pinned clang whatever CXX says, with those Makefiles' include
# directories, into .build/mbedtls; rig and the unit tests link the objects
# as they are, since the pinned LLVM keeps no llvm-ar to archive them.
# Each object is named from its source's path (library/ssl_tls.c becomes
# library_ssl_tls.o), so two sources of one name can't overwrite each
# other. They're the same for both kinds of build, at -O2 without -g, like
# the runtime: no one steps through mbedTLS. Most builds don't compile them:
# they're compiled again only when .build/mbedtls/stamp is missing, or a
# file of third_party/mbedtls or this script, which holds their flags, is
# newer than it, or the clang that compiled them isn't this one: the stamp
# holds the first line of its --version, so another clang release (a new
# LLVM, or a RIG_LLVM_DIR holding another one) compiles them again too; the
# same release in another directory doesn't. Then all of them are, in parallel,
# so a file a new release removed leaves no object behind. A warning of
# theirs is shown but fails nothing; the pinned clang gives none for 4.1.2.
# The directories are scripts/get_mbedtls.sh's COMPILED too, the ones it
# copies: a change to one list is a change to both.
MBEDTLS_DIRECTORIES="library tf-psa-crypto/core tf-psa-crypto/drivers/builtin/src tf-psa-crypto/extras
tf-psa-crypto/platform tf-psa-crypto/utilities"
MBEDTLS_FLAGS="-std=c99 -O2 -Wall -Wextra $MACOS_MIN -D_FILE_OFFSET_BITS=64 -I$MBEDTLS/include -I$MBEDTLS/library
-I$MBEDTLS/tf-psa-crypto/include -I$MBEDTLS/tf-psa-crypto/drivers/builtin/include -I$MBEDTLS/tf-psa-crypto/core
-I$MBEDTLS/tf-psa-crypto/drivers/builtin/src -I$MBEDTLS/tf-psa-crypto/dispatch -I$MBEDTLS/tf-psa-crypto/extras
-I$MBEDTLS/tf-psa-crypto/platform -I$MBEDTLS/tf-psa-crypto/utilities"
MBEDTLS_COMPILER="$("$RUNTIME_CC" --version | head -n 1)"
if [ ! -f .build/mbedtls/stamp ] || [ -n "$(find "$MBEDTLS" build.sh -newer .build/mbedtls/stamp | head -n 1)" ] ||
    [ "$(cat .build/mbedtls/stamp)" != "$MBEDTLS_COMPILER" ]; then
    # The first step, so the count can still grow by it.
    STEPS=$((STEPS + 1))
    MBEDTLS_SOURCES=$(for directory in $MBEDTLS_DIRECTORIES; do
        find "$MBEDTLS/$directory" -maxdepth 1 -type f -name '*.c'
    done)
    step "compiling mbedTLS ($(printf '%s\n' "$MBEDTLS_SOURCES" | wc -l | tr -d ' ') files, in parallel)"
    rm -rf .build/mbedtls
    mkdir -p .build/mbedtls
    export RUNTIME_CC MBEDTLS MBEDTLS_FLAGS
    # xargs runs the compiles in batches of 8 sources, as many batches at
    # once as there are processors; it fails when any batch did.
    printf '%s\n' "$MBEDTLS_SOURCES" | xargs -n 8 -P "$JOBS" sh -c '
        for source; do
            object=.build/mbedtls/$(printf %s "${source#"$MBEDTLS"/}" | tr / _)
            "$RUNTIME_CC" $MBEDTLS_FLAGS -c "$source" -o "${object%.c}.o" || exit 1
        done' sh
    printf '%s\n' "$MBEDTLS_COMPILER" > .build/mbedtls/stamp
fi
MBEDTLS_OBJECTS=".build/mbedtls/*.o"

mkdir -p bin
# rig carries a GNU build ID (.note.gnu.build-id), which the pinned clang,
# unlike a distribution's, doesn't ask the linker for. strip and objcopy
# --only-keep-debug keep it, so a release's rig and its rig.debug
# (scripts/package_linux.sh) both hold it, and the tools that pair a
# program with its debug information by it find the pair:
# systemd-coredump, eu-unstrip, debuginfod and /usr/lib/debug/.build-id/.
# (A Mach-O program carries its own UUID, which Apple's linker writes
# unasked: LINK_ID is empty on macOS.)
step "compiling rig, src/rig.cpp (the whole compiler)"
$CXX $FLAGS src/rig.cpp $MBEDTLS_OBJECTS $LLVM_LIBS $SYSTEM_LIBS $LINK_ID $LINK_LLVM -o bin/rig
# The unit tests: the whole compiler again, with the tests and their own main.
step "compiling the unit tests, tests/unit/unit.cpp (the whole compiler again)"
$CXX $FLAGS tests/unit/unit.cpp $MBEDTLS_OBJECTS $LLVM_LIBS $SYSTEM_LIBS $LINK_LLVM -o bin/unit-tests
# The end-to-end tests' runner: no LLVM library, it only runs rig and its
# programs; it reads libclang's file name from bindings.h, whose headers
# (clang-c, llvm-config.h) it needs, as -I gives them.
step "compiling the test runner, tests/runner.cpp"
$CXX $FLAGS tests/runner.cpp -o bin/run-tests

step "copying LLVM's linker, libclang and clang's headers into bin/"
# rig bindings reads C headers with libclang, which it loads at run time
# from beside rig, never linked (spec 10.10): the library itself, copied
# through its links (-L) as the one name rig loads, $LIBCLANG; and clang's
# own headers (stddef.h, stdarg.h...), which it gives libclang, beside it in
# clang/include. Both are made again each build so nothing of an older
# LLVM's stays: an older libclang.so.MAJOR.MINOR is removed, so the one
# there is always the one rig loads, which package_linux.sh packs.
rm -f bin/libclang.so.* bin/libclang.dylib
cp -L "$LLVM/lib/$LIBCLANG" "bin/$LIBCLANG"
rm -rf bin/clang
mkdir -p bin/clang
cp -R "$LLVM/lib/clang/$LLVM_MAJOR/include" bin/clang/

# Rig links programs with LLVM's lld, shipped beside rig (spec section 3),
# under the name that makes it the system's linker: ld.lld, the ELF one, on
# Linux; ld64.lld, Apple's, on macOS. A Mac needs nothing more beside rig:
# a program's start-up is the system's, in libSystem (spec 10.6).
if [ "$SYSTEM" = Darwin ]; then
    # Removed first, so it is a new file: macOS remembers a signed file it
    # has run, and packed_into_bin.sh leaves the stripped one here.
    rm -f bin/ld64.lld
    cp "$LLVM/bin/lld" bin/ld64.lld
else
    cp "$LLVM/bin/lld" bin/ld.lld
fi

# Rig's runtime, beside rig too, which rig links into every program against
# glibc's libc.so.6 and libm.so.6 (spec 10.6): runtime/linux.c, the
# start-up and the three functions glibc keeps out of libc.so.6. Always
# compiled by the pinned clang, whatever CXX says, so that every rig links
# programs with the same runtime, and at -O2 without -g in both kinds of
# build: it has no source on a user's machine to step through. As C,
# freestanding: no header, no C library of its own (it is the C library's
# static part), no builtin turned into a call of the C library's, and no
# stack protector, which would need one more.
if [ "$SYSTEM" != Darwin ]; then
    step "compiling Rig's runtime, runtime/linux.c"
    "$RUNTIME_CC" --target=x86_64-linux-gnu -std=c17 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector -O2 \
        -Wall -Wextra -c runtime/linux.c -o bin/rig_runtime.o
fi

ELAPSED=$(($(date +%s) - START))
printf 'build.sh: built Rig (%s) in %dm%02ds\n' "$BUILD" $((ELAPSED / 60)) $((ELAPSED % 60))
