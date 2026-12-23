#!/bin/sh
# get_raylib.sh: downloads the pinned raylib release and builds its C
# library from source, with the pinned clang, into modules/raylib/lib/, where
# the raylib module (modules/raylib, spec 10.11) links it from. It writes:
#   modules/raylib/lib/libraylib.a
#              the static library, which rig build links by default
#   modules/raylib/lib/libraylib.so
#              the shared library, whose SONAME is libraylib.so.620 (raylib's
#              RAYLIB_API_VERSION): rig build --dynamic raylib links it and
#              copies it beside the program as that name, and a #run calls
#              raylib through it (spec 7.6). On macOS it is libraylib.dylib,
#              whose install name is @rpath/libraylib.dylib, copied as that
#   modules/raylib/raylib.h, modules/raylib/LICENSE
#              the release's src/raylib.h, which the module's bindings are
#              written from (rig bindings, spec 10.10), and its zlib licence,
#              byte for byte; both are committed, so running this again
#              shows in git status only if the release changed
# lib/ is git-ignored: a checkout runs this once to build and test raylib
# programs, and the release workflow runs it before packing the archive,
# or restores the libraries CI built with it (cached, ci.yml), and the
# archive carries modules/ whole. Windows' twin is get_raylib.bat.
#
# What it compiles is what raylib's own src/Makefile compiles for the
# desktop: its seven sources, rcore, rshapes, rtextures, rtext, rmodels,
# raudio, and rglfw, which compiles GLFW in for X11, or for Cocoa on macOS
# (there it is Objective-C, -x objective-c, and GNU C, for GLFW's blocks
# and typeof), with
# PLATFORM_DESKTOP_GLFW and GRAPHICS_API_OPENGL_33. The Makefile's flags
# are kept, -std=c99, -fno-strict-aliasing and -D_DEFAULT_SOURCE (not
# _GNU_SOURCE, with which glibc 2.38 and later would redirect strtol and
# its family to __isoc23_* names an older glibc lacks), with these
# differences:
#   - -O2 rather than its -O1, as Rig's runtime and mbedTLS are compiled;
#   - -w: raylib's warnings are raylib's to fix, not this build's;
#   - no -g: Rig promises a library's own symbols, not its source lines;
#   - one set of objects for both libraries, compiled as the Makefile's
#     shared build compiles them, with -fPIC, -fvisibility=hidden and
#     BUILD_LIBTYPE_SHARED, with which the .so exports raylib's own
#     functions (RLAPI, raylib.h's and rlgl.h's) and GLAD's loader, as
#     upstream's shared build does, and nothing else of GLFW's or the other
#     single-header libraries'. What a program takes from the static
#     library becomes part of the program, where visibility changes nothing.
# The objects are compiled in parallel, one process each.
#
# The .so is linked by the pinned LLVM's lld against the system's own
# libraries, by path, found as rig finds them (spec 10.6): libm.so.6 and
# libc.so.6, which since glibc 2.34 holds libpthread, libdl and librt too,
# from the first of the directories rig looks for glibc in that has both;
# libX11.so.6, for rcore's clipboard, the only X11 names GLFW doesn't load
# at run time, from the first of the same directories that has it, which on
# a system whose /usr isn't merged with / is another one; and glibc's
# dynamic loader. OpenGL isn't linked: GLFW loads libGL.so.1 when a window
# opens. -z defs refuses a name left undefined, and --as-needed records only
# the libraries a name comes from. The pinned LLVM keeps no llvm-ar, so
# binutils' ar writes the .a, with D for deterministic members (no dates or
# owners).
#
# On macOS the .dylib is linked by the same lld, as ld64.lld, for Apple
# Silicon and macOS 14, as rig's programs are, against the SDK's stubs of
# libSystem and of the five frameworks raylib's Makefile links: Cocoa,
# IOKit, QuartzCore, CoreVideo and OpenGL, which modules/raylib/module.rig
# names too. Apple's ar writes the .a, with no dates or owners in it
# (ZERO_AR_DATE).
#
# On Linux it needs X11's development headers, which GLFW includes, ar,
# glibc and libX11.so.6; on macOS, Apple's Command Line Tools. All are
# looked for first, so a missing one stops it before the download.
#
# The work is done in .build/raylib/, emptied first; the tarball is
# deleted when the script ends, however it ends, and the libraries are
# moved into modules/raylib/lib only once both are built, so a failure
# leaves the ones there as they were. The pinned clang and lld come from
# RIG_LLVM_DIR, or else deps/llvm-linux or deps/llvm-macos, as the build's
# do.
#
# The version is pinned on purpose: changing it is a deliberate change to
# this file, its checksum, get_raylib.bat, the SONAME's number, the
# module's bindings (modules/raylib/README.md), modules/raylib/NOTICES and
# third_party/README.md.

set -e
cd "$(dirname "$0")/.."

VERSION=6.2
# raylib's RAYLIB_API_VERSION (src/Makefile), the Linux SONAME's number.
API_VERSION=620
ARCHIVE=raylib-$VERSION.tar.gz
SHA256=df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee
URL=https://github.com/raysan5/raylib/archive/refs/tags/$VERSION.tar.gz
SOURCES="rcore rshapes rtextures rtext rmodels raudio rglfw"
# The X11 headers GLFW's X11 platform and rcore include, from the packages
# the message below names.
HEADERS="X11/Xlib.h X11/XKBlib.h X11/Xatom.h X11/Xresource.h X11/cursorfont.h X11/keysym.h
X11/Xcursor/Xcursor.h X11/extensions/Xrandr.h X11/extensions/Xinerama.h X11/extensions/XInput2.h
X11/extensions/shape.h"
SYSTEM=$(uname -s)
case "$SYSTEM" in
Linux)
    LLVM="${RIG_LLVM_DIR:-deps/llvm-linux}"
    LLD="$LLVM/bin/lld"
    SHARED=libraylib.so
    ;;
Darwin)
    LLVM="${RIG_LLVM_DIR:-deps/llvm-macos}"
    LLD="$LLVM/bin/ld64.lld"
    SHARED=libraylib.dylib
    ;;
*)
    echo "get_raylib.sh: raylib isn't built for $SYSTEM; Rig builds on Linux, macOS (Apple Silicon) and Windows (scripts\\get_raylib.bat)" >&2
    exit 1
    ;;
esac
CC="$LLVM/bin/clang"
# macOS's SDK, found below; empty on Linux.
SDK=
DEST=modules/raylib/lib
work=.build/raylib

for tool in "$CC" "$LLD"; do
    if [ ! -x "$tool" ]; then
        echo "get_raylib.sh: $tool not found; run scripts/get_llvm.sh first" >&2
        exit 1
    fi
done
# Apple's Command Line Tools: the SDK raylib compiles and links against, and
# ar. xcrun finds both, and fails without them.
if [ "$SYSTEM" = Darwin ]; then
    { SDK=$(xcrun --show-sdk-path 2>/dev/null) && SDK_VERSION=$(xcrun --show-sdk-version 2>/dev/null) &&
        AR=$(xcrun --find ar 2>/dev/null) && [ -d "$SDK" ]; } || {
        echo "get_raylib.sh: Apple's Command Line Tools are missing; install them with xcode-select --install" >&2
        exit 1
    }
fi

if [ "$SYSTEM" = Linux ]; then
    # Each header is looked for by the compiler that will include it, which
    # searches the system's include directories, as raylib's compile will.
    for header in $HEADERS; do
        echo "#include <$header>" | "$CC" -E -x c - -o /dev/null 2>/dev/null || {
            echo "get_raylib.sh: X11's development headers are missing ($header); on Debian and Ubuntu: sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev" >&2
            exit 1
        }
    done
    command -v ar >/dev/null || {
        echo "get_raylib.sh: ar isn't installed; on Debian and Ubuntu: sudo apt install binutils" >&2
        exit 1
    }
    # The directories rig looks for glibc and system libraries in, in its order
    # (spec 10.6).
    LIBRARY_DIRS="/usr/lib/x86_64-linux-gnu /usr/lib64 /usr/lib /lib/x86_64-linux-gnu /lib64"
    libc_dir=
    for dir in $LIBRARY_DIRS; do
        if [ -f "$dir/libc.so.6" ] && [ -f "$dir/libm.so.6" ]; then
            libc_dir=$dir
            break
        fi
    done
    if [ -z "$libc_dir" ]; then
        echo "get_raylib.sh: glibc's libc.so.6 and libm.so.6 weren't found in /usr/lib/x86_64-linux-gnu, /usr/lib64, /usr/lib, /lib/x86_64-linux-gnu or /lib64" >&2
        exit 1
    fi
    x11_dir=
    for dir in $LIBRARY_DIRS; do
        if [ -f "$dir/libX11.so.6" ]; then
            x11_dir=$dir
            break
        fi
    done
    if [ -z "$x11_dir" ]; then
        echo "get_raylib.sh: libX11.so.6 wasn't found in /usr/lib/x86_64-linux-gnu, /usr/lib64, /usr/lib, /lib/x86_64-linux-gnu or /lib64; on Debian and Ubuntu: sudo apt install libx11-6" >&2
        exit 1
    fi
fi

rm -rf "$work"
mkdir -p "$work"
trap 'rm -f "$work/$ARCHIVE"' EXIT
# dash, Ubuntu's sh, runs the EXIT trap on a signal only if the shell exits
# through it: Ctrl+C would otherwise leave the tarball behind.
trap 'exit 1' INT TERM HUP

echo "downloading $URL"
curl -fL -o "$work/$ARCHIVE" "$URL"
# macOS has no sha256sum; its shasum checks the same line.
if [ "$SYSTEM" = Darwin ]; then CHECK="shasum -a 256 -c -"; else CHECK="sha256sum -c -"; fi
(cd "$work" && echo "$SHA256  $ARCHIVE" | $CHECK) || {
    echo "get_raylib.sh: $ARCHIVE doesn't match the pinned checksum" >&2
    exit 1
}
tar -xzf "$work/$ARCHIVE" -C "$work" "raylib-$VERSION/src" "raylib-$VERSION/LICENSE"
src="$work/raylib-$VERSION/src"

echo "compiling raylib $VERSION"
FLAGS="-O2 -fPIC -fvisibility=hidden -fno-strict-aliasing -w -D_DEFAULT_SOURCE
-DPLATFORM_DESKTOP_GLFW -DGRAPHICS_API_OPENGL_33 -DBUILD_LIBTYPE_SHARED
-I$src -I$src/external/glfw/include"
if [ "$SYSTEM" = Darwin ]; then
    FLAGS="$FLAGS --target=arm64-apple-macos14.0"
else
    FLAGS="$FLAGS -D_GLFW_X11"
fi
pids=
objects=
for source in $SOURCES; do
    language="-std=c99"
    if [ "$SYSTEM" = Darwin ] && [ "$source" = rglfw ]; then language="-x objective-c -std=gnu99"; fi
    # The SDK's path may hold a space (an Xcode's name), so it's a word of
    # its own, in quotes.
    # shellcheck disable=SC2086 # language and FLAGS are lists of words
    "$CC" $language $FLAGS ${SDK:+-isysroot "$SDK"} -c "$src/$source.c" -o "$work/$source.o" &
    pids="$pids $!"
    objects="$objects $work/$source.o"
done
# Every compile is waited for, and each one's status checked: a plain wait
# would return 0 whatever they returned, and stopping at the first failure
# would leave the others running.
failed=0
for pid in $pids; do
    wait "$pid" || failed=1
done
if [ "$failed" -ne 0 ]; then
    echo "get_raylib.sh: compiling raylib failed (above)" >&2
    exit 1
fi

if [ "$SYSTEM" = Darwin ]; then
    # shellcheck disable=SC2086 # objects is a list of paths without spaces
    ZERO_AR_DATE=1 "$AR" rcs "$work/libraylib.a" $objects
    # shellcheck disable=SC2086 # as above
    "$LLD" -dylib -arch arm64 -platform_version macos 14.0 "$SDK_VERSION" -syslibroot "$SDK" \
        -install_name "@rpath/$SHARED" -o "$work/$SHARED" $objects \
        -framework Cocoa -framework IOKit -framework QuartzCore -framework CoreVideo -framework OpenGL -lSystem
else
    # shellcheck disable=SC2086 # objects is a list of paths without spaces
    ar rcsD "$work/libraylib.a" $objects
    # shellcheck disable=SC2086 # as above
    "$LLD" -flavor gnu -shared -z defs --as-needed -soname "libraylib.so.$API_VERSION" \
        -o "$work/$SHARED" $objects \
        "$x11_dir/libX11.so.6" "$libc_dir/libm.so.6" "$libc_dir/libc.so.6" /lib64/ld-linux-x86-64.so.2
fi

mkdir -p "$DEST"
mv -f "$work/libraylib.a" "$work/$SHARED" "$DEST/"
cp "$src/raylib.h" modules/raylib/raylib.h
cp "$work/raylib-$VERSION/LICENSE" modules/raylib/LICENSE
echo "raylib $VERSION is in $DEST"
