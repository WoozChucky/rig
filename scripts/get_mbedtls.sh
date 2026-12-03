#!/bin/sh
# get_mbedtls.sh: downloads the pinned mbedTLS release and copies the part
# of it Rig builds into third_party/mbedtls, the only way that tree changes.
# Rig fetches libraries over HTTPS (spec 10.9), and on Linux its TLS is
# mbedTLS's, which build.sh compiles into rig from that tree; Windows uses
# WinHTTP and compiles none of it. The tree is committed, so a build never
# downloads anything: this script is run only to move to another release.
#
# mbedTLS 4 keeps its cryptography in TF-PSA-Crypto, a project of its own
# that the release carries in tf-psa-crypto/. The files keep their paths in
# the release, byte for byte, and are its .c and .h files of:
#   include/                         mbedTLS's public headers (mbedtls/ssl.h,
#                                    x509_crt.h, ...) and its default config,
#                                    include/mbedtls/mbedtls_config.h
#   library/                         TLS and X.509 (33 .c files)
#   tf-psa-crypto/include/           the PSA Crypto API's public headers
#                                    (psa/crypto.h, ...) and its default
#                                    config, psa/crypto_config.h
#   tf-psa-crypto/core/              PSA Crypto itself (10)
#   tf-psa-crypto/dispatch/          one header core/ includes, which routes
#                                    PSA's calls to their drivers
#   tf-psa-crypto/drivers/builtin/include/
#                                    the built-in algorithms' public headers
#   tf-psa-crypto/drivers/builtin/src/
#                                    the built-in algorithms: hashes, ciphers,
#                                    bignums, elliptic curves (46)
#   tf-psa-crypto/extras/            public keys (pk*), message digests (md),
#                                    LMS signatures, NIST key wrap (10)
#   tf-psa-crypto/platform/          the entropy source, time, threads (4)
#   tf-psa-crypto/utilities/         ASN.1, PEM, OIDs, base64, PKCS#5,
#                                    constant-time helpers (7)
# and the two projects' licences, LICENSE and tf-psa-crypto/LICENSE, which
# the Linux release archive ships (third_party/README.md). The 110 .c files
# counted above are those the release's own library/Makefile and
# tf-psa-crypto/core/crypto-library.make compile with the default config.
# Left out: the build files (CMakeLists.txt, Makefile, *.make), which Rig
# doesn't use; the release's nested .gitignores, which would change what
# git ignores in Rig's tree; and drivers/everest and drivers/p256-m, which
# compile to nothing unless the config turns them on.
# The generated sources (error.c, version_features.c, ...) ship in the
# release, so no generator runs here.
#
# The version is pinned on purpose: changing it is a deliberate change to
# this file, its checksum and third_party/README.md. tar -xjf needs bzip2.

set -e
cd "$(dirname "$0")/.."

VERSION=4.1.2
ARCHIVE=mbedtls-$VERSION.tar.bz2
SHA256=392215e5e4846df04e2f4c4516079303bd73edde837d8f3e68fb4d4d7ddf0126
URL=https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$VERSION/$ARCHIVE
DEST=third_party/mbedtls
# The directories whose .c and .h files are copied (above), and those of
# them whose .c files build.sh compiles: keep the second list and build.sh's
# MBEDTLS_DIRECTORIES the same.
COPIED="include library tf-psa-crypto/include tf-psa-crypto/core tf-psa-crypto/dispatch
tf-psa-crypto/drivers/builtin/include tf-psa-crypto/drivers/builtin/src tf-psa-crypto/extras
tf-psa-crypto/platform tf-psa-crypto/utilities"
COMPILED="library tf-psa-crypto/core tf-psa-crypto/drivers/builtin/src tf-psa-crypto/extras
tf-psa-crypto/platform tf-psa-crypto/utilities"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# dash, Ubuntu's sh, runs the EXIT trap on a signal only if the shell exits
# through it: Ctrl+C would otherwise leave the directory behind.
trap 'exit 1' INT TERM HUP

echo "downloading $URL"
curl -fL -o "$work/$ARCHIVE" "$URL"
(cd "$work" && echo "$SHA256  $ARCHIVE" | sha256sum -c -) || {
    echo "get_mbedtls.sh: $ARCHIVE doesn't match the pinned checksum" >&2
    exit 1
}
tar -xjf "$work/$ARCHIVE" -C "$work"
release="$work/mbedtls-$VERSION"

rm -rf "$DEST"
# Recursive, since the public headers are in subdirectories (include/mbedtls/,
# tf-psa-crypto/include/psa/, .../mbedtls/private/, ...); the source
# directories have none. A directory the release no longer has stops the
# script: find's failure inside the pipeline below would go unnoticed, since
# a pipeline's status is its last command's, and the count further down
# covers only the compiled directories.
for dir in $COPIED; do
    [ -d "$release/$dir" ] || {
        echo "get_mbedtls.sh: the release has no $dir; check its layout" >&2
        exit 1
    }
    (cd "$release" && find "$dir" -type f \( -name '*.c' -o -name '*.h' \)) | while read -r file; do
        mkdir -p "$DEST/$(dirname "$file")"
        cp "$release/$file" "$DEST/$file"
    done
done
cp "$release/LICENSE" "$DEST/LICENSE"
cp "$release/tf-psa-crypto/LICENSE" "$DEST/tf-psa-crypto/LICENSE"

# A release that moved its sources would leave build.sh compiling the wrong
# set, so the count the header gives is checked.
count=0
for dir in $COMPILED; do
    count=$((count + $(find "$DEST/$dir" -maxdepth 1 -type f -name '*.c' | wc -l)))
done
if [ "$count" -ne 110 ]; then
    echo "get_mbedtls.sh: $DEST holds $count .c files to compile, not 110; check what the release's library/Makefile and tf-psa-crypto/core/crypto-library.make compile now" >&2
    exit 1
fi
echo "mbedTLS $VERSION is in $DEST"
