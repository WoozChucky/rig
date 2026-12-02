// test_net.cpp: rig's network code (issue #254): the https:// URLs it
// fetches from, as url_parse reads them and url_resolve follows a
// redirect's Location from them. Pure, so the same on both hosts, and no
// test here opens a connection. Then, by host, that the library under each
// host's HTTPS is in the build: mbedTLS, which build.sh compiles into rig
// on Linux, and WinHTTP, which build.bat links on Windows.

#include "test.h"

#include "../../src/net.h"

#ifdef _WIN32
#include <winhttp.h>  // WinHttpCheckPlatform
#else
// From third_party/mbedtls, whose public headers build.sh puts on the
// include path.
#include "mbedtls/version.h"        // MBEDTLS_VERSION_STRING
#include "psa/crypto.h"             // psa_crypto_init, psa_hash_compute
#include "tf-psa-crypto/version.h"  // TF_PSA_CRYPTO_VERSION_STRING
#endif

// url_parse's answer for `text`: "HOST PORT PATH", or why it isn't a URL
// rig fetches, as a C string for CHECK_STR, and whether it is one.
static const char *parsed(Arena *a, const char *text, bool *ok) {
    Url url = {};
    String why = {};
    *ok = url_parse(a, str(text), &url, &why);
    if (!*ok) return string_cstr(a, why);
    return string_cstr(a, string_printf(a, STR_FMT " %d " STR_FMT, STR_ARG(url.host), url.port, STR_ARG(url.path)));
}

TEST(url_parse_rules) {
    Arena a = arena_make();
    bool ok = false;
    // The host in lower case, the port 443 unless given, and the path with
    // its query, without its fragment.
    CHECK_STR(parsed(&a, "https://GitHub.com/a/b", &ok), "github.com 443 /a/b");
    CHECK(ok);
    CHECK_STR(parsed(&a, "https://h:8443/x?q=1#f", &ok), "h 8443 /x?q=1");
    CHECK(ok);
    // No path is the root's; a query alone has the root's path before it.
    CHECK_STR(parsed(&a, "https://h", &ok), "h 443 /");
    CHECK(ok);
    CHECK_STR(parsed(&a, "https://h?q", &ok), "h 443 /?q");
    CHECK(ok);
    // The scheme in any case; an IPv4 address is a host, so tests can name
    // 127.0.0.1.
    CHECK_STR(parsed(&a, "HTTPS://127.0.0.1:1/me/rig-x", &ok), "127.0.0.1 1 /me/rig-x");
    CHECK(ok);
    // The path as it goes on the wire: a byte that can't is %XX, a '%'
    // that isn't an escape too, and an escape is kept as it is.
    CHECK_STR(parsed(&a, "https://h/Jo\xC3\xA3o/a b/50%/%41", &ok), "h 443 /Jo%C3%A3o/a%20b/50%25/%41");
    CHECK(ok);

    // Refused, each saying why.
    CHECK_STR(parsed(&a, "http://h/x", &ok), "'http://h/x' isn't an https:// URL; rig fetches only over HTTPS");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://me@h/x", &ok),
              "'https://me@h/x' holds a user name; rig fetches only public repositories");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://h:0/", &ok), "'https://h:0/' has a port that isn't 1 to 65535");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://h:70000/", &ok), "'https://h:70000/' has a port that isn't 1 to 65535");
    CHECK(!ok);
    // A port so long it would wrap a u32 round to 443 (2^32 + 443), and
    // one longer still: the number is read no further than past 65535.
    CHECK_STR(parsed(&a, "https://h:4294967739/", &ok), "'https://h:4294967739/' has a port that isn't 1 to 65535");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://h:99999999999999999999/", &ok),
              "'https://h:99999999999999999999/' has a port that isn't 1 to 65535");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://h:/", &ok), "'https://h:/' has a port that isn't 1 to 65535");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://[::1]/", &ok),
              "'https://[::1]/' has an IPv6 address for its host; rig takes a host's name or an IPv4 address");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https://h\xC3\xA9.org/", &ok),
              "'https://h\xC3\xA9.org/' has a host that isn't ASCII letters, digits, '-' and '.'");
    CHECK(!ok);
    CHECK_STR(parsed(&a, "https:///x", &ok), "'https:///x' names no host");
    CHECK(!ok);
    // A control byte is shown as an escape, so the message stays one line
    // and never moves a terminal's cursor.
    CHECK_STR(parsed(&a, "ftp://\x1b[2J", &ok), "'ftp://%1B[2J' isn't an https:// URL; rig fetches only over HTTPS");
    CHECK(!ok);
    arena_free(&a);
}

// url_resolve's answer for `reference` against `base`: the URL it gives
// (url_text), or why there's none, as a C string, and whether there's one.
static const char *resolved(Arena *a, const char *base, const char *reference, bool *ok) {
    Url from = {}, to = {};
    String why = {};
    *ok = url_parse(a, str(base), &from, &why) && url_resolve(a, &from, str(reference), &to, &why);
    return string_cstr(a, *ok ? url_text(a, &to) : why);
}

TEST(url_resolve_references) {
    Arena a = arena_make();
    bool ok = false;
    const char *base = "https://gitea.com/gitea/act_runner/archive/v1.tar.gz";
    // gitea.com's renamed repository: a path from the root, on the same
    // host.
    CHECK_STR(resolved(&a, base, "/gitea/runner/archive/v1.tar.gz", &ok),
              "https://gitea.com/gitea/runner/archive/v1.tar.gz");
    CHECK(ok);
    // GitHub's codeload: a URL of its own, as it is.
    CHECK_STR(resolved(&a, base, "https://codeload.github.com/o/r/tar.gz/refs/tags/v1", &ok),
              "https://codeload.github.com/o/r/tar.gz/refs/tags/v1");
    CHECK(ok);
    // Another host, with the base's scheme.
    CHECK_STR(resolved(&a, base, "//other.org/p", &ok), "https://other.org/p");
    CHECK(ok);
    // Relative to the base's directory, with dot segments removed.
    CHECK_STR(resolved(&a, base, "x.tar.gz", &ok), "https://gitea.com/gitea/act_runner/archive/x.tar.gz");
    CHECK(ok);
    CHECK_STR(resolved(&a, base, "../y", &ok), "https://gitea.com/gitea/act_runner/y");
    CHECK(ok);
    CHECK_STR(resolved(&a, base, "./a/./b/../c", &ok), "https://gitea.com/gitea/act_runner/archive/a/c");
    CHECK(ok);
    CHECK_STR(resolved(&a, base, "/../../x", &ok), "https://gitea.com/x");
    CHECK(ok);
    // An absolute URL's and another host's too (RFC 3986 section 5.2.2),
    // the query as it is.
    CHECK_STR(resolved(&a, base, "https://h/a/../b?x/../y", &ok), "https://h/b?x/../y");
    CHECK(ok);
    CHECK_STR(resolved(&a, base, "//h/a/./b", &ok), "https://h/a/b");
    CHECK(ok);
    // A query alone keeps the base's path; nothing at all is the base,
    // a fragment dropped.
    CHECK_STR(resolved(&a, base, "?q", &ok), "https://gitea.com/gitea/act_runner/archive/v1.tar.gz?q");
    CHECK(ok);
    CHECK_STR(resolved(&a, "https://h:8443/a?old", "#f", &ok), "https://h:8443/a?old");
    CHECK(ok);
    // A path keeps the base's port, but not its query.
    CHECK_STR(resolved(&a, "https://h:8443/a/b?old", "c?new", &ok), "https://h:8443/a/c?new");
    CHECK(ok);
    // The scheme in any case.
    CHECK_STR(resolved(&a, base, "HTTPS://H/p", &ok), "https://h/p");
    CHECK(ok);

    // Never away from https://.
    CHECK_STR(resolved(&a, base, "http://h/p", &ok), "a redirect to 'http://h/p', which isn't https://");
    CHECK(!ok);
    CHECK_STR(resolved(&a, base, "ftp:x", &ok), "a redirect to 'ftp:x', which isn't https://");
    CHECK(!ok);
    // An https:// URL that isn't one rig fetches is url_parse's reason.
    CHECK_STR(resolved(&a, base, "https://u@h/p", &ok),
              "'https://u@h/p' holds a user name; rig fetches only public repositories");
    CHECK(!ok);
    arena_free(&a);
}

TEST(url_text_leaves_out_443) {
    Arena a = arena_make();
    Url url = {str("h"), 443, str("/p?q")};
    CHECK_STR(url_text(&a, &url), "https://h/p?q");
    url.port = 8443;
    CHECK_STR(url_text(&a, &url), "https://h:8443/p?q");
    arena_free(&a);
}

// --- The libraries under HTTPS (issue #254) ---

#ifdef _WIN32
// WinHTTP is linked: WinHttpCheckPlatform, its cheapest call, which asks
// only whether this Windows has it. Every Windows rig runs on does.
TEST(winhttp_is_linked) {
    CHECK(WinHttpCheckPlatform() == TRUE);
}
#else
// mbedTLS is compiled into rig, the release third_party/README.md names:
// its version and TF-PSA-Crypto's, then its cryptography started and asked
// for SHA-256, which must agree with rig's own sha256 (base.h) on FIPS
// 180-4's "abc".
TEST(mbedtls_is_built_in) {
    Arena a = arena_make();
    CHECK_STR(MBEDTLS_VERSION_STRING, "4.1.2");
    CHECK_STR(TF_PSA_CRYPTO_VERSION_STRING, "1.1.2");
    CHECK(psa_crypto_init() == PSA_SUCCESS);
    u8 digest[32] = {};
    size_t length = 0;
    CHECK(psa_hash_compute(PSA_ALG_SHA_256, (const u8 *)"abc", 3, digest, sizeof digest, &length) == PSA_SUCCESS);
    CHECK_EQ(length, 32);
    CHECK_STR(hex_lower(&a, digest, 32), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_STR(hex_lower(&a, digest, 32), string_cstr(&a, sha256_hex(&a, str("abc"))));
    arena_free(&a);
}
#endif
