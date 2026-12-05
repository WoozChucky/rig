#!/bin/sh
# packed_into_bin.sh: puts the rig, ld.lld and libclang that
# scripts/package_linux.sh packed into dist/rig-linux-x64.tar.gz, stripped,
# over bin/'s, so the tests that follow run on what ships, in the
# repository's layout, which they need (modules/ is the checkout's and
# clang/ is bin/'s, both copied): an optimiser's or a strip's surprise
# shows before a release is made. ci.yml and release.yml run it after
# package_linux.sh, before the release build's tests.
#
# tar fails when a name matches nothing. Then the script fails if rig or
# ld.lld still has a symbol table or a debug section (readelf -S), as they
# would were the unstripped ones still there; package_linux.sh checked
# libclang's.

set -e
cd "$(dirname "$0")/.."
tar -xzf dist/rig-linux-x64.tar.gz -C bin --wildcards rig ld.lld 'libclang.so.*'
# readelf runs on its own first, so that a file it can't read stops the
# script rather than pass for stripped.
sections=$(readelf -S -W bin/rig bin/ld.lld)
if printf '%s\n' "$sections" | grep -E '\.symtab|\.debug_'; then
    echo "packed_into_bin.sh: bin/rig or bin/ld.lld still has its symbol table or debug information" >&2
    exit 1
fi
