#!/bin/sh
# get_llvm.sh: downloads the pinned LLVM release for Linux into
# deps/llvm-linux (or RIG_LLVM_DIR), keeping only what building Rig needs:
#   - the C API's headers, the static libraries and llvm-config, which Rig's
#     compiler is compiled against and linked with;
#   - lld, the linker build.sh puts beside rig (as ld.lld) to link programs,
#     and which scripts/get_raylib.sh links libraylib.so with;
#   - clang, the compiler that builds Rig, its runtime and mbedTLS (build.sh),
#     and raylib's libraries (scripts/get_raylib.sh):
#     bin/clang-MAJOR, the program, with bin/clang, a symlink to it, and
#     bin/clang++, a symlink to clang, kept as the symlinks they are.
#     build.sh runs both names: bin/clang++ for Rig (a clang run as clang++
#     compiles C++ and links C++'s runtime), and bin/clang, as C, for
#     runtime/linux.c (bin/rig_runtime.o) and mbedTLS's sources
#     (.build/mbedtls); and
#     lib/clang/MAJOR/include, its own headers (stddef.h, stdarg.h, the
#     intrinsics...), which it finds from where it's installed
#     (bin/../lib/clang/MAJOR). None of its other tools are kept; and
#   - libclang, clang's C API as a shared library, which rig bindings loads
#     at run time (spec 10.10) and build.sh puts beside rig:
#     lib/libclang.so.MAJOR.MINOR.PATCH, the file, with
#     lib/libclang.so.MAJOR.MINOR (its SONAME, the name rig loads) and
#     lib/libclang.so, the symlinks to it, and include/clang-c, its headers,
#     which Rig's compiler is compiled against (only for the functions'
#     types: it's never linked).
#     lib/clang/MAJOR/include, kept for clang above, is also what libclang
#     needs to read a header: build.sh copies it beside rig too.
# Running it again extracts everything again over what's there, so a
# deps/llvm-linux from before clang, or libclang, was kept gets it without
# being deleted (the archive is downloaded again, since it isn't kept).
#
# The version is pinned on purpose (spec section 3): changing it is a
# deliberate change to this file, its checksum and build.bat's twin script.

set -e
cd "$(dirname "$0")/.."

VERSION=23.1.5
MAJOR=${VERSION%%.*}  # 23: clang's resource directory, lib/clang/23, and bin/clang-23
ARCHIVE=LLVM-$VERSION-Linux-X64.tar.xz
SHA256=f72edb0b36580ece7f52e23858f00c18fad4e87395ea7ad05d7e55c39f8fc78a
URL=https://github.com/llvm/llvm-project/releases/download/llvmorg-$VERSION/$ARCHIVE
DEST="${RIG_LLVM_DIR:-deps/llvm-linux}"

mkdir -p deps "$DEST"
if [ ! -f "deps/$ARCHIVE" ]; then
    echo "downloading $URL"
    curl -fL -C - -o "deps/$ARCHIVE.part" "$URL"  # -C -: resume a broken download
    mv "deps/$ARCHIVE.part" "deps/$ARCHIVE"
fi

echo "$SHA256  deps/$ARCHIVE" | sha256sum -c - || {
    echo "get_llvm.sh: deps/$ARCHIVE doesn't match the pinned checksum; delete it and run again" >&2
    exit 1
}

echo "extracting into $DEST"
tar -xf "deps/$ARCHIVE" -C "$DEST" --strip-components=1 --wildcards \
    '*/include/llvm-c/*' '*/include/llvm/Config/*' '*/lib/libLLVM*.a' \
    '*/bin/llvm-config' '*/bin/lld' \
    "*/bin/clang-$MAJOR" '*/bin/clang' '*/bin/clang++' "*/lib/clang/$MAJOR/include/*" \
    '*/include/clang-c/*' '*/lib/libclang.so*'

rm "deps/$ARCHIVE"
echo "LLVM $VERSION is in $DEST"
