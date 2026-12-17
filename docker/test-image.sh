#!/bin/sh
# Tests a slim image of Rig: docker/test-image.sh IMAGE VERSION.
#
# Checks, in order, stopping at the first that fails (exit 1):
#   1. `rig version` names VERSION;
#   2. hello world builds in a mounted directory, as the user running this,
#      and the program it wrote runs in the same image;
#   3. `rig bindings` fails with Rig's own error that libclang is missing;
#   4. the image's files: rig where the entrypoint expects it, no libclang
#      or clang/, and the CA certificates `rig get` and `rig fetch` need.
# Then it prints the image's size. Needs only Docker and a POSIX shell.
set -eu

if [ $# -ne 2 ]; then
    echo "usage: $0 IMAGE VERSION" >&2
    exit 2
fi
image=$1
version=$2

ok() { echo "ok: $*"; }
fail() { echo "FAIL: $*" >&2; exit 1; }

dir=$(mktemp -d)
container=
cleanup() {
    if [ -n "$container" ]; then docker rm -f "$container" > /dev/null 2>&1 || true; fi
    rm -rf "$dir"
}
trap cleanup EXIT

# 1. The version.
out=$(docker run --rm "$image" version 2>&1) || fail "rig version failed: $out"
case "$out" in
    "rig $version "*) ok "rig version: $out" ;;
    *) fail "rig version printed '$out', not 'rig $version ...'" ;;
esac

# 2. Hello world, built and run as the caller, in a directory it owns.
cat > "$dir/hello.rig" << 'EOF'
puts :: (s: *u8) -> s32 #foreign libc;
main :: () { puts("Hello, World!"); }
EOF
as_me="--user $(id -u):$(id -g)"
# shellcheck disable=SC2086 # $as_me is two words on purpose
out=$(docker run --rm $as_me -v "$dir:/work" "$image" build hello.rig --quiet 2>&1) \
    || fail "rig build hello.rig failed: $out"
[ -f "$dir/hello" ] || fail "rig build left no program: $(ls -A "$dir")"
# shellcheck disable=SC2086
out=$(docker run --rm $as_me -v "$dir:/work" --entrypoint /work/hello "$image" 2>&1) \
    || fail "the program failed: $out"
[ "$out" = "Hello, World!" ] || fail "the program printed '$out'"
ok "hello world builds and runs"

# 3. rig bindings: no libclang in a slim image, said by Rig itself.
: > "$dir/h.h"
status=0
# shellcheck disable=SC2086
out=$(docker run --rm $as_me -v "$dir:/work" "$image" bindings h.h -o out.rig --library h 2>&1) || status=$?
[ "$status" -eq 1 ] || fail "rig bindings exited with $status, not 1: $out"
case "$out" in
    *"rig bindings needs libclang"*) ok "rig bindings says libclang is missing" ;;
    *) fail "rig bindings printed '$out'" ;;
esac

# 4. The files. No shell in the image, so list its filesystem from outside.
docker run --rm --entrypoint /opt/rig/rig "$image" version > /dev/null 2>&1 \
    || fail "/opt/rig/rig doesn't run"
container=$(docker create "$image")
files=$(docker export "$container" | tar -t)
for absent in opt/rig/libclang.so.23.1 opt/rig/clang/; do
    if printf '%s\n' "$files" | grep -qx "$absent"; then fail "the image has $absent"; fi
done
for present in opt/rig/ld.lld opt/rig/rig_runtime.o opt/rig/modules/ etc/ssl/certs/ca-certificates.crt \
               usr/lib/x86_64-linux-gnu/libz.so.1; do
    printf '%s\n' "$files" | grep -qx "$present" || fail "the image lacks $present"
done
ok "the image's files"

# 5. The size.
size=$(docker image inspect -f '{{.Size}}' "$image")
ok "size $((size / 1000000)) MB"
