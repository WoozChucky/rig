#!/bin/sh
# packed_into_bin.sh: puts the rig, linker and libclang that
# scripts/package_linux.sh packed into dist/rig-linux-x64.tar.gz, or, on
# macOS, scripts/package_macos.sh into dist/rig-macos-arm64.tar.gz,
# stripped, over bin/'s, so the tests that follow run on what ships, in the
# repository's layout, which they need (modules/ is the checkout's and
# clang/ is bin/'s, both copied): an optimiser's or a strip's surprise
# shows before a release is made. ci.yml and release.yml run it after the
# system's packing script, before the release build's tests.
#
# tar fails when a name matches nothing. Then the script fails if rig, or
# on Linux ld.lld, still has a symbol table or debug information, as they
# would were the unstripped ones still there; the packing script checked
# the others.

set -e
cd "$(dirname "$0")/.."

if [ "$(uname -s)" = Darwin ]; then
    # Removed first, so each is a new file: macOS remembers a signed file it
    # has run, and kills a program whose file was then written over.
    (cd bin && rm -f rig ld64.lld libclang.dylib)
    tar -xzf dist/rig-macos-arm64.tar.gz -C bin rig ld64.lld libclang.dylib
    # What nm says goes to a file, so that a file it can't read stops the
    # script rather than pass for stripped. rig's debug map (OSO) names the
    # objects it was linked from; .build is build.sh's own directory.
    nm -ap bin/rig > .build/packed_symbols.txt
    if grep -q ' OSO ' .build/packed_symbols.txt; then
        echo "packed_into_bin.sh: bin/rig still has its debug information" >&2
        exit 1
    fi
    exit 0
fi

tar -xzf dist/rig-linux-x64.tar.gz -C bin --wildcards rig ld.lld 'libclang.so.*'
# readelf runs on its own first, so that a file it can't read stops the
# script rather than pass for stripped.
sections=$(readelf -S -W bin/rig bin/ld.lld)
if printf '%s\n' "$sections" | grep -E '\.symtab|\.debug_'; then
    echo "packed_into_bin.sh: bin/rig or bin/ld.lld still has its symbol table or debug information" >&2
    exit 1
fi
