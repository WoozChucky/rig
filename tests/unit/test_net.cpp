// test_net.cpp: rig's network code (issue #254): the https:// URLs it
// fetches from, as url_parse reads them and url_resolve follows a
// redirect's Location from them; the HTTP/1.1 request Linux sends and the
// answers it reads; https_get's redirects and its reasons, through a fake
// transport; and the two guards that keep the network out of the compiler's
// core; and how Linux's transport reads an answer, through a fake reader.
// These are the same on both hosts, and none opens a connection: the gate's
// test sets the gate (net_permit), which nothing undoes, and the source
// scan reads src/ from the disk; the rest are pure.
// Then, by host, that the library under each host's HTTPS is in the build:
// mbedTLS, which build.sh compiles into rig on Linux, and WinHTTP, which
// build.bat links on Windows. Last, the transports themselves: how each
// says its host's errors (Windows, a body cut short too; Linux, which of a
// host's addresses' failures it reports), and what each makes of a server
// on 127.0.0.1 that refuses, or answers with no TLS; no test reaches past
// this machine.

#include "test.h"

#include "../../src/net.h"

#ifdef _WIN32
#include <winsock2.h>  // the test server's sockets
#include <ws2tcpip.h>  // socklen_t
#include <winhttp.h>   // WinHttpCheckPlatform
#else
#include <arpa/inet.h>   // htonl, htons, for the test server's address
#include <errno.h>       // the socket errors, for errno_fault
#include <netinet/in.h>  // sockaddr_in
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>  // timeval, the test server's receive timeout
#include <unistd.h>    // close
// From third_party/mbedtls, whose public headers build.sh puts on the
// include path.
#include "mbedtls/ssl.h"            // MBEDTLS_ERR_SSL_*, for tls_failure
#include "mbedtls/version.h"        // MBEDTLS_VERSION_STRING
#include "mbedtls/x509.h"           // MBEDTLS_ERR_X509_CERT_VERIFY_FAILED, MBEDTLS_X509_BADCERT_*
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

// --- HTTP: the request, the answer, redirects and the gate ---

TEST(http_request_text_exact) {
    Arena a = arena_make();
    Url url = {};
    String why = {};
    CHECK(url_parse(&a, str("https://codeberg.org/dnkl/tllist/archive/1.1.0.tar.gz"), &url, &why));
    String expected = string_printf(&a,
                                    "GET /dnkl/tllist/archive/1.1.0.tar.gz HTTP/1.1\r\n"
                                    "Host: codeberg.org\r\n"
                                    "User-Agent: rig/" STR_FMT "\r\n"
                                    "Accept: */*\r\n"
                                    "Accept-Encoding: identity\r\n"
                                    "Connection: close\r\n"
                                    "\r\n",
                                    STR_ARG(build_stamp().version));
    CHECK_STR(http_request_text(&a, &url), string_cstr(&a, expected));
    // A port other than 443 is in Host, and the query is in the path.
    CHECK(url_parse(&a, str("https://h:8443/p?q=1"), &url, &why));
    String request = http_request_text(&a, &url);
    CHECK_STR(string_slice(request, 0, 38), "GET /p?q=1 HTTP/1.1\r\nHost: h:8443\r\nUse");
    arena_free(&a);
}

// http_parse_response's answer for `raw` from host "h", at most `limit`
// bytes of body: "STATUS [LOCATION] [ENCODING] [RETRY-AFTER] BODY", or why
// it isn't one rig reads, as a C string, and whether it is one.
static const char *http_parsed(Arena *a, String raw, u64 limit, bool *ok) {
    Http_Response response = {};
    String why = {};
    *ok = http_parse_response(a, str("h"), raw, limit, &response, &why);
    if (!*ok) return string_cstr(a, why);
    return string_cstr(a, string_printf(a, "%d [" STR_FMT "] [" STR_FMT "] [" STR_FMT "] " STR_FMT, response.status,
                                        STR_ARG(response.location), STR_ARG(response.content_encoding),
                                        STR_ARG(response.retry_after), STR_ARG(response.body)));
}

TEST(http_parse_bodies) {
    Arena a = arena_make();
    bool ok = false;
    u64 limit = ARCHIVE_MAX_BYTES;
    // Content-Length: that many bytes, and nothing after them.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello, and more"), limit, &ok),
              "200 [] [] [] hello");
    CHECK(ok);
    // Chunked, a chunk's extension and the trailers skipped.
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                              "5;ext=1\r\nhello\r\n6\r\n world\r\n0\r\nX-T: 1\r\n\r\n"),
                          limit, &ok),
              "200 [] [] [] hello world");
    CHECK(ok);
    // A size's hex digits in either case, with leading zeros.
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                              "0000000000000000000A\r\n0123456789\r\n0\r\n\r\n"),
                          limit, &ok),
              "200 [] [] [] 0123456789");
    CHECK(ok);
    // Header names in any case, chunked too.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\ncOnTeNt-LeNgTh: 2\r\n\r\nhi"), limit, &ok), "200 [] [] [] hi");
    CHECK(ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nTRANSFER-ENCODING: Chunked\r\n\r\n2\r\nhi\r\n0\r\n\r\n"), limit,
                          &ok),
              "200 [] [] [] hi");
    CHECK(ok);
    // A bare LF ends a line, in the headers and the chunks alike.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\nContent-Length: 2\n\nhi"), limit, &ok), "200 [] [] [] hi");
    CHECK(ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\nTransfer-Encoding: chunked\n\n2\nhi\n0\n\n"), limit, &ok),
              "200 [] [] [] hi");
    CHECK(ok);
    // A 1xx answer is skipped: the one after it is the answer, and none of
    // the 1xx's headers are its, a Content-Length that would be a second
    // one among them.
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 103 Early Hints\r\nLink: </x>\r\n"
                              "Content-Length: 0\r\nLocation: /x\r\nTransfer-Encoding: chunked\r\n"
                              "Content-Encoding: br\r\nRetry-After: 1\r\n\r\n"
                              "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhi"),
                          limit, &ok),
              "200 [] [] [] hi");
    CHECK(ok);
    // Neither length: the bytes to the close. HTTP/1.0, and a status line
    // with no reason phrase, are read too.
    CHECK_STR(http_parsed(&a, str("HTTP/1.0 200\r\n\r\nto the end"), limit, &ok), "200 [] [] [] to the end");
    CHECK(ok);
    // Chunked beside a Content-Length: the chunks win.
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 200 OK\r\nContent-Length: 100\r\nTransfer-Encoding: chunked\r\n\r\n"
                              "2\r\nhi\r\n0\r\n\r\n"),
                          limit, &ok),
              "200 [] [] [] hi");
    CHECK(ok);
    // The headers https_get needs, their values without the blanks around
    // them; the same Content-Length twice is one.
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 302 Found\r\n"
                              "Location:  https://codeload.github.com/o/r/tar.gz/refs/tags/v1 \r\n"
                              "Content-Length: 0\r\nContent-Length: 0\r\n\r\n"),
                          limit, &ok),
              "302 [https://codeload.github.com/o/r/tar.gz/refs/tags/v1] [] [] ");
    CHECK(ok);
    // A list of one number repeated is that number (RFC 9110 section 8.6).
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 5, 5\r\n\r\nhello"), limit, &ok),
              "200 [] [] [] hello");
    CHECK(ok);
    // A 304 or a 204 has no body, whatever its Content-Length says (RFC
    // 9112 section 6.3).
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 304 Not Modified\r\nContent-Length: 1234\r\n\r\n"), limit, &ok),
              "304 [] [] [] ");
    CHECK(ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 204 No Content\r\nContent-Length: 5\r\n\r\nhello"), limit, &ok),
              "204 [] [] [] ");
    CHECK(ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 429 Too Many Requests\r\nRetry-After: 60\r\nContent-Length: 0\r\n\r\n"),
                          limit, &ok),
              "429 [] [] [60] ");
    CHECK(ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Encoding:\tbr\r\nContent-Length: 1\r\n\r\nx"), limit,
                          &ok),
              "200 [] [br] [] x");
    CHECK(ok);
    // Of two Location, Content-Encoding or Retry-After headers, the first.
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 302 Found\r\nLocation: /a\r\nLocation: /b\r\nContent-Encoding: x\r\n"
                              "Content-Encoding: y\r\nRetry-After: 1\r\nRetry-After: 2\r\nContent-Length: 0\r\n\r\n"),
                          limit, &ok),
              "302 [/a] [x] [1] ");
    CHECK(ok);
    // A body of exactly the limit is taken, however it's framed.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\n12345678"), 8, &ok),
              "200 [] [] [] 12345678");
    CHECK(ok);
    CHECK_STR(http_parsed(&a,
                          str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                              "5\r\n12345\r\n3\r\n678\r\n0\r\n\r\n"),
                          8, &ok),
              "200 [] [] [] 12345678");
    CHECK(ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\n\r\n12345678"), 8, &ok), "200 [] [] [] 12345678");
    CHECK(ok);
    // A header block of exactly 64 KiB, its blank line's LF its last byte.
    Array<u8> block = {};
    for (const char *c = "HTTP/1.1 200 OK\r\nX-Big: "; *c; c++) array_add(&block, (u8)*c);
    while (block.count < HTTP_MAX_HEADER_BYTES - 4) array_add(&block, (u8)'x');
    for (const char *c = "\r\n\r\n"; *c; c++) array_add(&block, (u8)*c);
    CHECK_EQ(block.count, HTTP_MAX_HEADER_BYTES);
    CHECK_STR(http_parsed(&a, {block.data, block.count}, limit, &ok), "200 [] [] [] ");
    CHECK(ok);
    array_free(&block);
    arena_free(&a);
}

TEST(http_parse_refusals) {
    Arena a = arena_make();
    bool ok = false;
    u64 limit = ARCHIVE_MAX_BYTES;
    // A status line that isn't HTTP/1.x and three digits, shown with its
    // control bytes and those outside ASCII escaped.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 2x\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is 'HTTP/1.1 2x'");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("ICY 200 OK\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is 'ICY 200 OK'");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/2 200\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is 'HTTP/2 200'");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("\x1b[2J\xff\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is '%1B[2J%FF'");
    CHECK(!ok);
    // A status outside 100 to 599, one with no space after it, and a status
    // line's first 100 bytes alone, then "...".
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 600 X\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is 'HTTP/1.1 600 X'");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 099 X\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is 'HTTP/1.1 099 X'");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200OK\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its status line is 'HTTP/1.1 200OK'");
    CHECK(!ok);
    String long_line = string_printf(&a, "ICY %0150d\r\n\r\n", 7);
    String shown = string_printf(&a, "h's answer isn't HTTP rig reads: its status line is 'ICY %096d...'", 0);
    CHECK_STR(http_parsed(&a, long_line, limit, &ok), string_cstr(&a, shown));
    CHECK(!ok);
    // Nothing at all, and a header block with no end, are cut short.
    CHECK_STR(http_parsed(&a, str(""), limit, &ok), "the answer was cut short");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n"), limit, &ok), "the answer was cut short");
    CHECK(!ok);
    // A header block one byte past 64 KiB, its blank line's LF that byte.
    Array<u8> block = {};
    for (const char *c = "HTTP/1.1 200 OK\r\nX-Big: "; *c; c++) array_add(&block, (u8)*c);
    while (block.count < HTTP_MAX_HEADER_BYTES - 3) array_add(&block, (u8)'x');
    for (const char *c = "\r\n\r\n"; *c; c++) array_add(&block, (u8)*c);
    CHECK_EQ(block.count, HTTP_MAX_HEADER_BYTES + 1);
    CHECK_STR(http_parsed(&a, {block.data, block.count}, limit, &ok),
              "h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK(!ok);
    array_free(&block);
    // Headers far past 64 KiB, ended or not.
    Array<u8> big = {};
    const char *start = "HTTP/1.1 200 OK\r\nX-Big: ";
    for (const char *c = start; *c; c++) array_add(&big, (u8)*c);
    for (s64 i = 0; i < 65536; i++) array_add(&big, (u8)'x');
    String unended = {big.data, big.count};
    CHECK_STR(http_parsed(&a, unended, limit, &ok),
              "h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK(!ok);
    for (const char *c = "\r\n\r\n"; *c; c++) array_add(&big, (u8)*c);
    CHECK_STR(http_parsed(&a, {big.data, big.count}, limit, &ok),
              "h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK(!ok);
    array_free(&big);
    // A status line past 64 KiB with no end.
    Array<u8> status = {};
    for (const char *c = "HTTP/1.1 200 "; *c; c++) array_add(&status, (u8)*c);
    for (s64 i = 0; i < 65536; i++) array_add(&status, (u8)'x');
    CHECK_STR(http_parsed(&a, {status.data, status.count}, limit, &ok),
              "h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK(!ok);
    array_free(&status);
    // A 1xx answer's bytes count toward the 64 KiB: a 100 of 40000 and a
    // 200 of 30000, each under it, are past it together.
    Array<u8> continued = {};
    for (const char *c = "HTTP/1.1 100 Continue\r\nX-Pad: "; *c; c++) array_add(&continued, (u8)*c);
    while (continued.count < 40000) array_add(&continued, (u8)'x');
    for (const char *c = "\r\n\r\nHTTP/1.1 200 OK\r\nX-Big: "; *c; c++) array_add(&continued, (u8)*c);
    while (continued.count < 70000) array_add(&continued, (u8)'x');
    for (const char *c = "\r\nContent-Length: 0\r\n\r\n"; *c; c++) array_add(&continued, (u8)*c);
    CHECK_STR(http_parsed(&a, {continued.data, continued.count}, limit, &ok),
              "h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK(!ok);
    array_free(&continued);
    // A header folded onto a second line, and a line with no ':'.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nX-A: 1\r\n  more\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: it folds a header onto a second line");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nNo colon\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its header line 'No colon' has no ':' after a name");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nX-A : 1\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its header line 'X-A : 1' has no ':' after a name");
    CHECK(!ok);
    // A server's bytes are shown escaped in every message that holds them,
    // DEL among the control bytes.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nX\x7f\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its header line 'X%7F' has no ':' after a name");
    CHECK(!ok);
    // A transfer coding but chunked, written on one line or two, which are
    // one list.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its Transfer-Encoding is 'gzip, chunked', and rig reads only chunked");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip\r\nTransfer-Encoding: chunked\r\n\r\n"),
                          limit, &ok),
              "h's answer isn't HTTP rig reads: its Transfer-Encoding is 'gzip, chunked', and rig reads only chunked");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\x1b\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its Transfer-Encoding is 'chunked%1B', and rig reads only chunked");
    CHECK(!ok);
    // Content-Length: two of them that differ, and one that isn't a number.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Length: 6\r\n\r\nhello!"), limit,
                          &ok),
              "h's answer isn't HTTP rig reads: it has two Content-Lengths, 5 and 6");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 5, 6\r\n\r\nhello!"), limit, &ok),
              "h's answer isn't HTTP rig reads: it has two Content-Lengths, 5 and 6");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its Content-Length '-1' isn't a number");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 5\xff\r\n\r\n"), limit, &ok),
              "h's answer isn't HTTP rig reads: its Content-Length '5%FF' isn't a number");
    CHECK(!ok);
    // Fewer bytes than Content-Length says.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nfour"), limit, &ok),
              "the answer was cut short");
    CHECK(!ok);
    // A chunk past the data, and no last chunk. A chunk past the limit is
    // that, whether its data came or not; a size that would wrap a u64
    // round to 5 (2^64 + 5) is past it too.
    const char *chunked = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
    CHECK_STR(http_parsed(&a, string_printf(&a, "%sffffffffffffffff\r\nhello\r\n0\r\n\r\n", chunked), limit, &ok),
              "it's larger than 1 GiB, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s10000000000000005\r\nhello\r\n0\r\n\r\n", chunked), limit, &ok),
              "it's larger than 1 GiB, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%sfffffffffffffffffffffffff\r\nhello", chunked), limit, &ok),
              "it's larger than 1 GiB, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s9\r\nhello", chunked), 8, &ok),
              "it's larger than 8 bytes, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s10\r\nshort", chunked), limit, &ok), "the answer was cut short");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s5\r\nhello\r\n", chunked), limit, &ok), "the answer was cut short");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s5\r\nhello\r\n0\r\nX-T: 1\r\n", chunked), limit, &ok),
              "the answer was cut short");
    CHECK(!ok);
    // A chunk size that isn't hex, and a chunk longer than its size.
    CHECK_STR(http_parsed(&a, string_printf(&a, "%szz\r\n", chunked), limit, &ok),
              "h's answer isn't HTTP rig reads: its chunk size 'zz' isn't hex");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s5\x1b\r\nhello\r\n0\r\n\r\n", chunked), limit, &ok),
              "h's answer isn't HTTP rig reads: its chunk size '5%1B' isn't hex");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s5\r\nhello!!\r\n0\r\n\r\n", chunked), limit, &ok),
              "h's answer isn't HTTP rig reads: a chunk doesn't end where its size says");
    CHECK(!ok);
    // A body past the limit, however it's framed: archive_size_text's
    // words, "8 bytes" for 8.
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\n123456789"), 8, &ok),
              "it's larger than 8 bytes, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 4294967296\r\n\r\n"), 8, &ok),
              "it's larger than 8 bytes, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, string_printf(&a, "%s5\r\n12345\r\n4\r\n6789\r\n0\r\n\r\n", chunked), 8, &ok),
              "it's larger than 8 bytes, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\n\r\n123456789"), 8, &ok),
              "it's larger than 8 bytes, which rig doesn't fetch");
    CHECK(!ok);
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 99999999999999999999999\r\n\r\n"), limit, &ok),
              "it's larger than 1 GiB, which rig doesn't fetch");
    CHECK(!ok);
    // A Content-Length that would wrap a u64 round to 5 (2^64 + 5).
    CHECK_STR(http_parsed(&a, str("HTTP/1.1 200 OK\r\nContent-Length: 18446744073709551621\r\n\r\nhello"), limit, &ok),
              "it's larger than 1 GiB, which rig doesn't fetch");
    CHECK(!ok);
    arena_free(&a);
}

// The fake transport https_get is given below: a table of the answers it
// gives, by URL, and the URLs it was asked for, in order, one per line. An
// answer with no status is a transport's failure, `body` its reason. An
// answer with a status and no body gives fake_archive's bytes, which a C
// string can't hold (a .tar.gz has zero bytes). A URL it has no answer for
// fails the test.
struct Fake_Answer {
    const char *url;
    s32 status;  // 0: the transport fails, of `kind`, `body` its reason
    const char *location, *content_encoding, *retry_after, *body;
    Net_Failure_Kind kind;
};
static const Fake_Answer *fake_answers;
static s64 fake_answer_count;
static String fake_asked;
static u64 fake_limit;       // the limit the transport was last given
static String fake_archive;  // the body of an answer with none

static bool fake_get_once(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure) {
    fake_limit = limit;
    String text = url_text(a, url);
    fake_asked = string_printf(a, STR_FMT STR_FMT "\n", STR_ARG(fake_asked), STR_ARG(text));
    for (s64 i = 0; i < fake_answer_count; i++) {
        const Fake_Answer *answer = &fake_answers[i];
        if (!string_eq(text, str(answer->url))) continue;
        if (answer->status == 0) {
            *failure = {answer->kind, str(answer->body)};
            return false;
        }
        response->status = answer->status;
        response->location = str(answer->location ? answer->location : "");
        response->content_encoding = str(answer->content_encoding ? answer->content_encoding : "");
        response->retry_after = str(answer->retry_after ? answer->retry_after : "");
        response->body = answer->body ? str(answer->body) : fake_archive;
        return true;
    }
    test_fail(__FILE__, __LINE__, string_cstr(a, string_printf(a, "nothing answers " STR_FMT, STR_ARG(text))));
    *failure = {NET_NO_CONNECTION, str("no answer")};
    return false;
}

// https_get of `url` from the answers, at most `limit` bytes: "ok BODY" or
// "failed WHY", then " (STATUS from LAST_URL)", as a C string; *asked is
// the URLs the transport was asked for, one per line.
static const char *fake_fetched(Arena *a, const char *url, const Fake_Answer *answers, s64 count, u64 limit,
                                const char **asked) {
    fake_answers = answers;
    fake_answer_count = count;
    fake_asked = {};
    Net_Result result = https_get(a, str(url), limit, fake_get_once);
    *asked = string_cstr(a, fake_asked);
    return string_cstr(a, string_printf(a, "%s " STR_FMT " (%d from " STR_FMT ")", result.ok ? "ok" : "failed",
                                        STR_ARG(result.ok ? result.body : result.why), result.status,
                                        STR_ARG(result.last_url)));
}

// Defined before every test that calls net_permit(), which nothing undoes,
// since the tests run in the order they're defined.
TEST(network_refused_unless_permitted) {
    Arena a = arena_make();
    static const Fake_Answer answers[] = {{"https://h/x", 200, nullptr, nullptr, nullptr, "body", NET_ANSWER}};
    const char *asked = nullptr;
    // The assertion that stops rig (on in every build) is off for this
    // test, so the refusal is seen instead.
    CHECK(net_assert_permitted);
    net_assert_permitted = false;
    CHECK_STR(fake_fetched(&a, "https://h/x", answers, 1, 100, &asked),
              "failed rig opens network connections only for rig get and rig fetch (0 from )");
    CHECK_STR(asked, "");
    net_assert_permitted = true;
    arena_free(&a);
}

TEST(https_get_redirects) {
    net_permit();
    Arena a = arena_make();
    const char *asked = nullptr;
    // GitHub's archive is at codeload, which answers last.
    static const Fake_Answer github[] = {
        {"https://github.com/o/r/archive/refs/tags/v1.tar.gz", 302,
         "https://codeload.github.com/o/r/tar.gz/refs/tags/v1", nullptr, nullptr, "", NET_ANSWER},
        {"https://codeload.github.com/o/r/tar.gz/refs/tags/v1", 200, nullptr, nullptr, nullptr, "archive", NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://github.com/o/r/archive/refs/tags/v1.tar.gz", github, 2, 100, &asked),
              "ok archive (200 from https://codeload.github.com/o/r/tar.gz/refs/tags/v1)");
    CHECK_STR(asked,
              "https://github.com/o/r/archive/refs/tags/v1.tar.gz\n"
              "https://codeload.github.com/o/r/tar.gz/refs/tags/v1\n");
    // A renamed repository: a 301 to its new name, then GitHub's 302.
    static const Fake_Answer renamed[] = {
        {"https://github.com/old/r/archive/refs/tags/v1.tar.gz", 301,
         "https://github.com/new/r/archive/refs/tags/v1.tar.gz", nullptr, nullptr, "", NET_ANSWER},
        {"https://github.com/new/r/archive/refs/tags/v1.tar.gz", 302,
         "https://codeload.github.com/new/r/tar.gz/refs/tags/v1", nullptr, nullptr, "", NET_ANSWER},
        {"https://codeload.github.com/new/r/tar.gz/refs/tags/v1", 200, nullptr, nullptr, nullptr, "archive",
         NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://github.com/old/r/archive/refs/tags/v1.tar.gz", renamed, 3, 100, &asked),
              "ok archive (200 from https://codeload.github.com/new/r/tar.gz/refs/tags/v1)");
    // A relative Location after a redirect to another host is resolved
    // against the URL that answered, codeload's, not the one first asked.
    static const Fake_Answer moved_on[] = {
        {"https://github.com/o/r/archive/refs/tags/v1.tar.gz", 302,
         "https://codeload.github.com/o/r/tar.gz/refs/tags/v1", nullptr, nullptr, "", NET_ANSWER},
        {"https://codeload.github.com/o/r/tar.gz/refs/tags/v1", 302, "../heads/v2", nullptr, nullptr, "",
         NET_ANSWER},
        {"https://codeload.github.com/o/r/tar.gz/refs/heads/v2", 200, nullptr, nullptr, nullptr, "archive",
         NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://github.com/o/r/archive/refs/tags/v1.tar.gz", moved_on, 3, 100, &asked),
              "ok archive (200 from https://codeload.github.com/o/r/tar.gz/refs/heads/v2)");
    CHECK_STR(asked,
              "https://github.com/o/r/archive/refs/tags/v1.tar.gz\n"
              "https://codeload.github.com/o/r/tar.gz/refs/tags/v1\n"
              "https://codeload.github.com/o/r/tar.gz/refs/heads/v2\n");
    // gitea.com's relative Location, on the same host, and one with a
    // query, which is kept.
    static const Fake_Answer relative[] = {
        {"https://gitea.com/gitea/act_runner/archive/v1.tar.gz", 301, "/gitea/runner/archive/v1.tar.gz?x=1", nullptr,
         nullptr, "", NET_ANSWER},
        {"https://gitea.com/gitea/runner/archive/v1.tar.gz?x=1", 200, nullptr, nullptr, nullptr, "archive",
         NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://gitea.com/gitea/act_runner/archive/v1.tar.gz", relative, 2, 100, &asked),
              "ok archive (200 from https://gitea.com/gitea/runner/archive/v1.tar.gz?x=1)");
    // 303, 307 and 308 are followed as 301 and 302 are.
    s32 others[] = {303, 307, 308};
    for (s32 status : others) {
        Fake_Answer moved[] = {
            {"https://h/a", status, "https://h/b", nullptr, nullptr, "", NET_ANSWER},
            {"https://h/b", 200, nullptr, nullptr, nullptr, "archive", NET_ANSWER},
        };
        CHECK_STR(fake_fetched(&a, "https://h/a", moved, 2, 100, &asked), "ok archive (200 from https://h/b)");
    }
    // Five redirects are followed; a sixth is refused, before it's asked.
    static const Fake_Answer six[] = {
        {"https://h/0", 302, "/1", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/1", 302, "/2", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/2", 302, "/3", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/3", 302, "/4", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/4", 302, "/5", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/5", 302, "/6", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/6", 200, nullptr, nullptr, nullptr, "archive", NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://h/1", six, 7, 100, &asked), "ok archive (200 from https://h/6)");
    CHECK_STR(fake_fetched(&a, "https://h/0", six, 7, 100, &asked),
              "failed more than 5 redirects (302 from https://h/5)");
    CHECK_STR(asked, "https://h/0\nhttps://h/1\nhttps://h/2\nhttps://h/3\nhttps://h/4\nhttps://h/5\n");
    // A loop ends there too.
    static const Fake_Answer loop[] = {
        {"https://h/a", 302, "/b", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/b", 302, "/a", nullptr, nullptr, "", NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://h/a", loop, 2, 100, &asked),
              "failed more than 5 redirects (302 from https://h/b)");
    // Never to http://: nothing more is asked.
    static const Fake_Answer downgrade[] = {{"https://h/a", 302, "http://h/p", nullptr, nullptr, "", NET_ANSWER}};
    CHECK_STR(fake_fetched(&a, "https://h/a", downgrade, 1, 100, &asked),
              "failed a redirect to 'http://h/p', which isn't https:// (302 from https://h/a)");
    CHECK_STR(asked, "https://h/a\n");
    // A redirect with no Location.
    static const Fake_Answer nowhere[] = {{"https://h/a", 302, nullptr, nullptr, nullptr, "", NET_ANSWER}};
    CHECK_STR(fake_fetched(&a, "https://h/a", nowhere, 1, 100, &asked),
              "failed a redirect (HTTP 302) with no Location (302 from https://h/a)");
    // A Location is a server's bytes, shown as http_parse_response shows
    // them: a byte outside ASCII escaped, and only the first 100 bytes, in
    // the redirect's refusal and in url_parse's.
    String location = str("ftp://x/");
    String shown_location = location;
    for (s64 i = 0; i < 200; i++) location = string_printf(&a, STR_FMT "\xff", STR_ARG(location));
    for (s64 i = 0; i < 92; i++) shown_location = string_printf(&a, STR_FMT "%%FF", STR_ARG(shown_location));
    Fake_Answer elsewhere[] = {
        {"https://h/a", 302, string_cstr(&a, location), nullptr, nullptr, "", NET_ANSWER},
        {"https://h/b", 302, "https://h\xC3\xA9.org/x", nullptr, nullptr, "", NET_ANSWER},
    };
    CHECK_STR(fake_fetched(&a, "https://h/a", elsewhere, 2, 100, &asked),
              string_cstr(&a, string_printf(&a,
                                            "failed a redirect to '" STR_FMT "...', which isn't https:// (302 from "
                                            "https://h/a)",
                                            STR_ARG(shown_location))));
    CHECK_STR(fake_fetched(&a, "https://h/b", elsewhere, 2, 100, &asked),
              "failed 'https://h%C3%A9.org/x' has a host that isn't ASCII letters, digits, '-' and '.' (302 from "
              "https://h/b)");
    // A transport's failure after a redirect: the URL asked last, which
    // failed, and no status, since it gave none.
    static const Fake_Answer lost[] = {
        {"https://h/a", 302, "https://h/b", nullptr, nullptr, "", NET_ANSWER},
        {"https://h/b", 0, nullptr, nullptr, nullptr, "h refused the connection", NET_NO_CONNECTION},
    };
    CHECK_STR(fake_fetched(&a, "https://h/a", lost, 2, 100, &asked),
              "failed h refused the connection (0 from https://h/b)");
    arena_free(&a);
}

TEST(https_get_failures) {
    net_permit();
    Arena a = arena_make();
    const char *asked = nullptr;
    // Any status but 200 is a failure, said by http_status_reason, from the
    // URL that answered.
    static const Fake_Answer answers[] = {
        {"https://github.com/o/r/archive/refs/tags/v9.tar.gz", 302,
         "https://codeload.github.com/o/r/tar.gz/refs/tags/v9", nullptr, nullptr, "", NET_ANSWER},
        {"https://codeload.github.com/o/r/tar.gz/refs/tags/v9", 404, nullptr, nullptr, nullptr, "404: Not Found",
         NET_ANSWER},
        {"https://h/429", 429, nullptr, nullptr, "60", "", NET_ANSWER},
        {"https://h/429-1", 429, nullptr, nullptr, "1", "", NET_ANSWER},
        {"https://h/429-date", 429, nullptr, nullptr, "Wed, 21 Oct 2026 07:28:00 GMT", "", NET_ANSWER},
        {"https://h/403", 403, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/500", 500, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/502", 502, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/503", 503, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/504", 504, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/599", 599, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/410", 410, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/304", 304, nullptr, nullptr, nullptr, "", NET_ANSWER},
        {"https://h/br", 200, nullptr, "br", nullptr, "x", NET_ANSWER},
        {"https://h/esc", 200, nullptr, "b\x1br", nullptr, "x", NET_ANSWER},
        {"https://h/identity", 200, nullptr, "Identity", nullptr, "x", NET_ANSWER},
        {"https://h/big", 200, nullptr, nullptr, nullptr, "123456789", NET_ANSWER},
        {"https://h/tls", 0, nullptr, nullptr, nullptr, "a TLS failure: the handshake with h failed", NET_TLS},
    };
    s64 count = sizeof answers / sizeof answers[0];
    CHECK_STR(fake_fetched(&a, "https://github.com/o/r/archive/refs/tags/v9.tar.gz", answers, count, 100, &asked),
              "failed HTTP 404 (not found) (404 from https://codeload.github.com/o/r/tar.gz/refs/tags/v9)");
    CHECK_STR(fake_fetched(&a, "https://h/429", answers, count, 100, &asked),
              "failed HTTP 429 (too many requests); try again later in 60 seconds (429 from https://h/429)");
    CHECK_STR(fake_fetched(&a, "https://h/429-1", answers, count, 100, &asked),
              "failed HTTP 429 (too many requests); try again later in 1 second (429 from https://h/429-1)");
    CHECK_STR(fake_fetched(&a, "https://h/429-date", answers, count, 100, &asked),
              "failed HTTP 429 (too many requests); try again later (429 from https://h/429-date)");
    CHECK_STR(fake_fetched(&a, "https://h/403", answers, count, 100, &asked),
              "failed HTTP 403 (forbidden); the host may be limiting how often it's asked, so try again later "
              "(403 from https://h/403)");
    CHECK_STR(fake_fetched(&a, "https://h/500", answers, count, 100, &asked),
              "failed HTTP 500 (internal server error); the host failed, so try again later (500 from https://h/500)");
    CHECK_STR(fake_fetched(&a, "https://h/502", answers, count, 100, &asked),
              "failed HTTP 502 (bad gateway); the host failed, so try again later (502 from https://h/502)");
    CHECK_STR(fake_fetched(&a, "https://h/503", answers, count, 100, &asked),
              "failed HTTP 503 (service unavailable); the host failed, so try again later (503 from https://h/503)");
    CHECK_STR(fake_fetched(&a, "https://h/504", answers, count, 100, &asked),
              "failed HTTP 504 (gateway timeout); the host failed, so try again later (504 from https://h/504)");
    CHECK_STR(fake_fetched(&a, "https://h/599", answers, count, 100, &asked),
              "failed HTTP 599; the host failed, so try again later (599 from https://h/599)");
    CHECK_STR(fake_fetched(&a, "https://h/410", answers, count, 100, &asked),
              "failed HTTP 410 (410 from https://h/410)");
    CHECK_STR(fake_fetched(&a, "https://h/304", answers, count, 100, &asked),
              "failed HTTP 304 (304 from https://h/304)");
    // An encoded body is refused; identity, in any case, is no encoding.
    CHECK_STR(fake_fetched(&a, "https://h/br", answers, count, 100, &asked),
              "failed h sent it encoded as 'br', which rig doesn't read (200 from https://h/br)");
    CHECK_STR(fake_fetched(&a, "https://h/esc", answers, count, 100, &asked),
              "failed h sent it encoded as 'b%1Br', which rig doesn't read (200 from https://h/esc)");
    CHECK_STR(fake_fetched(&a, "https://h/identity", answers, count, 100, &asked),
              "ok x (200 from https://h/identity)");
    // A body past the limit, which the transport, given that limit, should
    // have refused.
    CHECK_STR(fake_fetched(&a, "https://h/big", answers, count, 8, &asked),
              "failed it's larger than 8 bytes, which rig doesn't fetch (200 from https://h/big)");
    CHECK_EQ(fake_limit, 8);
    // The transport's failure is the reason, with no status.
    CHECK_STR(fake_fetched(&a, "https://h/tls", answers, count, 100, &asked),
              "failed a TLS failure: the handshake with h failed (0 from https://h/tls)");
    // A URL that isn't one rig fetches is never asked for.
    CHECK_STR(fake_fetched(&a, "http://h/x", answers, count, 100, &asked),
              "failed 'http://h/x' isn't an https:// URL; rig fetches only over HTTPS (0 from )");
    CHECK_STR(asked, "");
    // http_status_reason's Retry-After: it's a number of seconds only when
    // it's all digits, at most 9 of them.
    CHECK_STR(http_status_reason(&a, 429, str("999999999")),
              "HTTP 429 (too many requests); try again later in 999999999 seconds");
    CHECK_STR(http_status_reason(&a, 429, str("9999999999")), "HTTP 429 (too many requests); try again later");
    CHECK_STR(http_status_reason(&a, 429, str("12345678901")), "HTTP 429 (too many requests); try again later");
    CHECK_STR(http_status_reason(&a, 429, str("6x")), "HTTP 429 (too many requests); try again later");
    arena_free(&a);
}

// Whether `needle` is somewhere in `text`.
static bool text_holds(String text, const char *needle) {
    s64 n = (s64)strlen(needle);
    for (s64 i = 0; i + n <= text.count; i++) {
        if (memcmp(text.data + i, needle, (size_t)n) == 0) return true;
    }
    return false;
}

// The network stays out of the compiler's core (issue #254): no file of
// src/ but the network's own, the package commands' and all.cpp, which
// includes them, names the network's code, rig get's and rig fetch's, or
// a host's TLS and socket APIs. main.cpp alone may include package.h and
// call the two commands. A later edit that calls https_get, or
// fetch_files, from load.cpp or driver.cpp fails here; net_permit's gate
// (above) is the second line, at run time.
TEST(network_code_stays_in_its_files) {
    Arena a = arena_make();
    Array<String> names = {};
    CHECK(os_list_directory(&a, str("src"), &names));
    const char *own[] = {"net.h", "net.cpp", "net_windows.cpp", "net_linux.cpp", "package.h", "package.cpp", "all.cpp"};
    const char *words[] = {"https_get", "net_get_once", "net_permit", "Net_Get_Once", "fetch_files", "\"net.h\"",
                           "\"package.h\"", "winhttp", "WinHttp", "mbedtls", "psa_crypto", "getaddrinfo",
                           "socket(", "command_get", "command_fetch"};
    s64 scanned = 0;
    for (s64 i = 0; i < names.count; i++) {
        bool exempt = false;
        for (const char *name : own) exempt = exempt || string_eq(names[i], str(name));
        if (exempt) continue;
        String text = {};
        CHECK(os_read_file(&a, string_printf(&a, "src/" STR_FMT, STR_ARG(names[i])), &text));
        scanned++;
        bool main_file = string_eq(names[i], str("main.cpp"));
        for (const char *word : words) {
            if (main_file && (strcmp(word, "\"package.h\"") == 0 || strcmp(word, "command_get") == 0 ||
                              strcmp(word, "command_fetch") == 0)) {
                continue;
            }
            if (text_holds(text, word)) {
                test_fail(__FILE__, __LINE__,
                          string_cstr(&a, string_printf(&a, "src/" STR_FMT " names %s, which only the network's "
                                                            "files and the package commands may",
                                                        STR_ARG(names[i]), word)));
            }
        }
    }
    // The scan saw the compiler: a listing gone wrong would pass it empty.
    CHECK(scanned > 50);
    arena_free(&a);
}

// --- Reading an answer, and where Linux looks for CA certificates ---

// A Net_Failure as a C string, "KIND: REASON", KIND one of "no connection",
// "TLS" and "answer".
static const char *failure_text(Arena *a, Net_Failure failure) {
    const char *kind = failure.kind == NET_NO_CONNECTION ? "no connection" : failure.kind == NET_TLS ? "TLS" : "answer";
    return string_cstr(a, string_printf(a, "%s: " STR_FMT, kind, STR_ARG(failure.reason)));
}

// The fake connection http_read_answer reads below: `head`, then `fill`
// over and over when it isn't 0 (a server that never stops sending), else
// the end, or a failure when `fails`; at most `piece` bytes a read. `given`
// counts the bytes it has handed over, which shows how much the reader
// held before it stopped.
struct Fake_Reader {
    String head;
    u8 fill;
    bool fails;
    s64 piece;
    s64 given;
};

static s64 fake_read(void *context, u8 *buffer, s64 room, Net_Failure *failure) {
    Fake_Reader *reader = (Fake_Reader *)context;
    s64 n = room < reader->piece ? room : reader->piece;
    if (reader->given < reader->head.count) {
        s64 left = reader->head.count - reader->given;
        if (n > left) n = left;
        memcpy(buffer, reader->head.data + reader->given, (size_t)n);
    } else if (reader->fill) {
        memset(buffer, reader->fill, (size_t)n);
    } else if (reader->fails) {
        *failure = {NET_NO_CONNECTION, str("h stopped sending for 60 seconds")};
        return -1;
    } else {
        return 0;
    }
    reader->given += n;
    return n;
}

// http_read_answer's answer from `reader`, at most `limit` bytes of body:
// "STATUS [LOCATION] BODY", or the failure, as a C string.
static const char *read_answer(Arena *a, Fake_Reader *reader, u64 limit) {
    Http_Response response = {};
    Net_Failure failure = {};
    if (!http_read_answer(a, str("h"), limit, fake_read, reader, &response, &failure)) return failure_text(a, failure);
    return string_cstr(a, string_printf(a, "%d [" STR_FMT "] " STR_FMT, response.status, STR_ARG(response.location),
                                        STR_ARG(response.body)));
}

TEST(http_read_answer_pieces) {
    Arena a = arena_make();
    // Read in pieces of 3 bytes, then of 1, to the connection's close: the
    // answer whole, its headers and body kept past the reading.
    Fake_Reader reader = {str("HTTP/1.1 302 Found\r\nLocation: /x\r\nContent-Length: 5\r\n\r\nhello"), 0, false, 3, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "302 [/x] hello");
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n"), 0, false, 1, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] hello");
    // A body far past the headers' 64 KiB, within the limit.
    Array<u8> big = {};
    for (const char *c = "HTTP/1.1 200 OK\r\nContent-Length: 200000\r\n\r\n"; *c; c++) array_add(&big, (u8)*c);
    s64 head = big.count;
    for (s64 i = 0; i < 200000; i++) array_add(&big, (u8)('a' + i % 26));
    reader = {{big.data, big.count}, 0, false, 1 << 20, 0};
    Http_Response response = {};
    Net_Failure failure = {};
    CHECK(http_read_answer(&a, str("h"), ARCHIVE_MAX_BYTES, fake_read, &reader, &response, &failure));
    CHECK_EQ(response.body.count, 200000);
    CHECK(response.body.count == 200000 && memcmp(response.body.data, big.data + head, 200000) == 0);
    array_free(&big);
    // A chunked body of exactly the limit, 1 MiB in chunks of 64 bytes:
    // with its framing, 6 bytes a chunk, it's past the limit and the
    // headers, but within the eighth more held for the framing.
    big = {};
    for (const char *c = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"; *c; c++) array_add(&big, (u8)*c);
    for (s64 chunk = 0; chunk < (1 << 20) / 64; chunk++) {
        for (const char *c = "40\r\n"; *c; c++) array_add(&big, (u8)*c);
        for (s64 i = 0; i < 64; i++) array_add(&big, (u8)('a' + (chunk * 64 + i) % 26));
        array_add(&big, (u8)'\r');
        array_add(&big, (u8)'\n');
    }
    for (const char *c = "0\r\n\r\n"; *c; c++) array_add(&big, (u8)*c);
    CHECK((u64)big.count > (1 << 20) + (u64)HTTP_MAX_HEADER_BYTES);
    reader = {{big.data, big.count}, 0, false, 1 << 20, 0};
    response = {};
    CHECK(http_read_answer(&a, str("h"), 1 << 20, fake_read, &reader, &response, &failure));
    CHECK_EQ(response.body.count, 1 << 20);
    bool same = response.body.count == 1 << 20;
    for (s64 i = 0; same && i < response.body.count; i++) same = response.body.data[i] == (u8)('a' + i % 26);
    CHECK(same);
    array_free(&big);
    // What the answer's framing says is cut short, at the close.
    reader = {str("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nfour"), 0, false, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "answer: the answer was cut short");
    // The connection's failure is the reader's, as it said it.
    reader = {str("HTTP/1.1 200 OK\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "no connection: h stopped sending for 60 seconds");
    arena_free(&a);
}

TEST(http_read_answer_stops_at_its_end) {
    // An answer whose framing says where it ends is read to there, and no
    // further: a server that keeps the connection open after it (the fake
    // reader then fails, as a read that waited 60 seconds does) has still
    // answered. Only a body with neither Content-Length nor chunking runs to
    // the close.
    Arena a = arena_make();
    Fake_Reader reader = {str("HTTP/1.1 404 Not Found\r\nContent-Length: 5\r\n\r\nhello"), 0, true, 7, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "404 [] hello");
    reader = {str("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] ");
    // Chunked, a byte a read, in a chunk's size its extension, then the
    // last chunk and a trailer, to the blank line after them.
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3;x=y\r\nhel\r\n2\nlo\n0\r\nT: 1\r\n\r\n"), 0,
              true, 1, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] hello");
    // A chunk of more than 15 bytes, its size two hex digits, read in
    // pieces that split it.
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n1A\r\nabcdefghijklmnopqrstuvwxyz\r\n0\r\n\r\n"),
              0, true, 5, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] abcdefghijklmnopqrstuvwxyz");
    // A redirect, after a 1xx answer, and a 204 and a 304, which end at
    // their headers whatever their Content-Length says.
    reader = {str("HTTP/1.1 100 Continue\r\n\r\n"
                  "HTTP/1.1 302 Found\r\nLocation: /x\r\nContent-Length: 0\r\n\r\n"),
              0, true, 10, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "302 [/x] ");
    reader = {str("HTTP/1.1 204 No Content\r\n\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "204 [] ");
    reader = {str("HTTP/1.1 304 Not Modified\r\nContent-Length: 99\r\n\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "304 [] ");
    // Bytes after the end aren't the answer's: more after a body of
    // Content-Length's bytes, then the connection kept open, or bytes that
    // never end, which, were they read, would be past the limit of 64.
    reader = {str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhelloEXTRA"), 0, true, 4, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] hello");
    reader = {str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n"), 'z', false, 3, 0};
    CHECK_STR(read_answer(&a, &reader, 64), "200 [] zzzzz");
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nhi\r\n0\r\n\r\n"), 'q', false, 3, 0};
    CHECK_STR(read_answer(&a, &reader, 64), "200 [] hi");
    // Chunked beside a Content-Length: the chunks win, so the reading ends
    // at their end, not after Content-Length's 3 bytes (which, as the
    // chunks are then cut short, would say so), with a quoted extension,
    // a trailer and bytes after the blank line, read in pieces of every
    // size.
    String beside = str("HTTP/1.1 200 OK\r\nContent-Length: 3\r\nTransfer-Encoding: chunked\r\n\r\n"
                        "5;x=\"a b\"\r\nhello\r\n1\r\n!\r\n0\r\nT: 1\r\n\r\nGARBAGE");
    for (s64 piece = 1; piece <= beside.count; piece++) {
        reader = {beside, 0, true, piece, 0};
        CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] hello!");
    }
    // A chunk whose size takes the body past the limit is refused as soon
    // as its size is read, not once that much has come: the first chunk's,
    // or a later one's past what the chunks before it left; one that takes
    // it to the limit is read. In pieces of every size, so the size comes
    // in the read that ends the headers, which parses it, or in one after,
    // which only the chunks' tracker looks at.
    struct {
        const char *body;
        u64 limit;
        const char *answer;
    } sized[] = {
        {"ffffffff\r\n", ARCHIVE_MAX_BYTES, "answer: it's larger than 1 GiB, which rig doesn't fetch"},
        {"5\r\nhello\r\n4\r\n", 8, "answer: it's larger than 8 bytes, which rig doesn't fetch"},
        {"1\r\n", 0, "answer: it's larger than 0 bytes, which rig doesn't fetch"},
        {"5\r\nhello\r\n3\r\n678\r\n0\r\n\r\n", 8, "200 [] hello678"},
    };
    for (auto &c : sized) {
        String text = string_printf(&a, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%s", c.body);
        for (s64 piece = 1; piece <= text.count; piece++) {
            reader = {text, 0, true, piece, 0};
            CHECK_STR(read_answer(&a, &reader, c.limit), c.answer);
        }
    }
    // A chunked body that goes wrong is said at once, without waiting for
    // the close: a size that isn't hex, and a chunk's data with more after
    // it than its line break.
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES),
              "answer: h's answer isn't HTTP rig reads: its chunk size 'zz' isn't hex");
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nhello\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES),
              "answer: h's answer isn't HTTP rig reads: a chunk doesn't end where its size says");
    // Headers rig refuses are refused once they've ended, without waiting.
    reader = {str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Length: 6\r\n\r\n"), 0, true, 100, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES),
              "answer: h's answer isn't HTTP rig reads: it has two Content-Lengths, 5 and 6");
    // Not yet at its end: a body short of its Content-Length, a chunked
    // body before its last chunk or before the blank line after it, a 1xx
    // answer alone, and a body with no framing, which only the close ends.
    const char *unended[] = {
        "HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nhello",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\nT: 1\r\n",
        "HTTP/1.1 100 Continue\r\n\r\n",
        "HTTP/1.1 200 OK\r\n\r\nhello",
    };
    for (const char *head : unended) {
        reader = {str(head), 0, true, 3, 0};
        CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "no connection: h stopped sending for 60 seconds");
    }
    arena_free(&a);
}

TEST(http_read_answer_bounds) {
    Arena a = arena_make();
    s64 piece = 1 << 20;
    // Headers that never end: once it holds more than 64 KiB, the headers
    // are looked at, and refused; nothing more is read.
    Fake_Reader reader = {str("HTTP/1.1 200 OK\r\nX-Big: "), 'x', false, piece, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES),
              "answer: h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK(reader.given > HTTP_MAX_HEADER_BYTES && reader.given <= 2 * HTTP_MAX_HEADER_BYTES);
    // A Content-Length past the limit, its body never ending: refused at
    // the same point.
    reader = {str("HTTP/1.1 200 OK\r\nContent-Length: 2000000000\r\n\r\n"), 'y', false, piece, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "answer: it's larger than 1 GiB, which rig doesn't fetch");
    CHECK(reader.given <= 2 * HTTP_MAX_HEADER_BYTES);
    // A body that never ends, with no length, and one chunked whose chunks
    // never end: never more held than the limit, an eighth of it for the
    // framing, and the headers' 64 KiB, and one byte past that.
    reader = {str("HTTP/1.1 200 OK\r\n\r\n"), 'z', false, 7, 0};
    CHECK_STR(read_answer(&a, &reader, 8), "answer: it's larger than 8 bytes, which rig doesn't fetch");
    CHECK(reader.given <= 8 + 1 + HTTP_MAX_HEADER_BYTES + 1);
    reader = {str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"), '1', false, piece, 0};
    CHECK_STR(read_answer(&a, &reader, 1 << 20), "answer: it's larger than 1 MiB, which rig doesn't fetch");
    CHECK(reader.given <= (1 << 20) + (1 << 20) / 8 + HTTP_MAX_HEADER_BYTES + 1);
    arena_free(&a);
}

// Headers that come a line a read, as a server that sends each in a TLS
// record of its own has mbedTLS read them, are parsed once, and cost
// memory that grows with their bytes alone: 2000 Transfer-Encoding lines,
// which HTTP joins into one list, parsed when their blank line comes and
// refused then; and 2000 1xx answers before the answer, each parse
// starting past those the last one ended. So each answer's status line is
// read at most twice: by the parse that ends the answer before it (the
// reads, cut short by the room left, end mid-answer), and by the one that
// ends its own headers.
TEST(http_read_answer_headers_a_line_a_read) {
    Arena a = arena_make();
    Array<u8> head = {};
    for (const char *c = "HTTP/1.1 200 OK\r\n"; *c; c++) array_add(&head, (u8)*c);
    for (s64 i = 0; i < 2000; i++) {
        for (const char *c = "Transfer-Encoding: a\r\n"; *c; c++) array_add(&head, (u8)*c);
    }
    for (const char *c = "\r\n"; *c; c++) array_add(&head, (u8)*c);
    // The list's first 100 bytes, then "...".
    Array<u8> shown = {};
    while (shown.count < 100) array_add(&shown, (u8)"a, "[shown.count % 3]);
    String first = {shown.data, shown.count};
    String refused = string_printf(&a,
                                   "answer: h's answer isn't HTTP rig reads: its Transfer-Encoding is '" STR_FMT
                                   "...', and rig reads only chunked",
                                   STR_ARG(first));
    u64 before = arena_reserved(&a);
    s64 lines_before = http_status_lines_read;
    Fake_Reader reader = {{head.data, head.count}, 0, true, 22, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), string_cstr(&a, refused));
    CHECK(http_status_lines_read - lines_before == 1);
    u64 used = arena_reserved(&a) - before;
    CHECK(used < 4 * (u64)head.count + (u64)HTTP_MAX_HEADER_BYTES);
    array_free(&head);
    array_free(&shown);

    head = {};
    for (s64 i = 0; i < 2000; i++) {
        for (const char *c = "HTTP/1.1 100 Continue\r\n\r\n"; *c; c++) array_add(&head, (u8)*c);
    }
    for (const char *c = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhi"; *c; c++) array_add(&head, (u8)*c);
    before = arena_reserved(&a);
    lines_before = http_status_lines_read;
    reader = {{head.data, head.count}, 0, true, 25, 0};
    CHECK_STR(read_answer(&a, &reader, ARCHIVE_MAX_BYTES), "200 [] hi");
    CHECK(http_status_lines_read - lines_before <= 2 * 2001);
    used = arena_reserved(&a) - before;
    CHECK(used < 4 * (u64)head.count + (u64)HTTP_MAX_HEADER_BYTES);
    array_free(&head);
    arena_free(&a);
}

TEST(ca_bundle_candidates_order) {
    Arena a = arena_make();
    Array<String> candidates = ca_bundle_candidates(str(""));
#ifdef __APPLE__
    // macOS's own file, which the system keeps from its keychain's roots.
    CHECK_STR(string_list(&a, candidates, " and "), "/etc/ssl/cert.pem");
#else
    // Go's six files, in its order, then the directory.
    CHECK_STR(string_list(&a, candidates, " and "),
              "/etc/ssl/certs/ca-certificates.crt, /etc/pki/tls/certs/ca-bundle.crt, /etc/ssl/ca-bundle.pem, "
              "/etc/pki/tls/cacert.pem, /etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem, /etc/ssl/cert.pem and "
              "/etc/ssl/certs");
#endif
    array_free(&candidates);
    // SSL_CERT_FILE alone, when it's set.
    candidates = ca_bundle_candidates(str("/x.pem"));
    CHECK_STR(string_list(&a, candidates, " and "), "/x.pem");
    array_free(&candidates);
    // What a fetch says when none holds a certificate.
#ifdef __APPLE__
    CHECK_STR(failure_text(&a, ca_bundle_failure(&a, str("github.com"), str(""))),
              "TLS: a TLS failure: there are no CA certificates to check github.com's with; rig looked in "
              "/etc/ssl/cert.pem (set SSL_CERT_FILE)");
#else
    CHECK_STR(failure_text(&a, ca_bundle_failure(&a, str("github.com"), str(""))),
              "TLS: a TLS failure: there are no CA certificates to check github.com's with; rig looked in "
              "/etc/ssl/certs/ca-certificates.crt, /etc/pki/tls/certs/ca-bundle.crt, /etc/ssl/ca-bundle.pem, "
              "/etc/pki/tls/cacert.pem, /etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem, /etc/ssl/cert.pem and "
              "/etc/ssl/certs (install ca-certificates, or set SSL_CERT_FILE)");
#endif
    CHECK_STR(failure_text(&a, ca_bundle_failure(&a, str("github.com"), str("/x.pem"))),
              "TLS: a TLS failure: SSL_CERT_FILE names '/x.pem', which holds no certificate rig can read");
    // Its control bytes escaped, so the message stays one line.
    CHECK_STR(failure_text(&a, ca_bundle_failure(&a, str("h"), str("/x\n.pem"))),
              "TLS: a TLS failure: SSL_CERT_FILE names '/x%0A.pem', which holds no certificate rig can read");
    arena_free(&a);
}

TEST(net_failure_reasons) {
    Arena a = arena_make();
    String host = str("github.com");
    // Each of the transports' reasons, worded once for both hosts.
    CHECK_STR(failure_text(&a, net_failure(&a, NET_NAME_NOT_FOUND, host)),
              "no connection: github.com's name wasn't found");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_REFUSED, host)), "no connection: github.com refused the connection");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_CONNECT_TIMEOUT, host)),
              "no connection: github.com didn't answer in 30 seconds");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_READ_TIMEOUT, host)),
              "no connection: github.com stopped sending for 60 seconds");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_LOST, host)), "no connection: the connection to github.com was lost");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_NO_ROUTE, host)),
              "no connection: there's no network route to github.com");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_CERTIFICATE_UNTRUSTED, host)),
              "TLS: a TLS failure: github.com's certificate isn't signed by an authority this system trusts");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_CERTIFICATE_NAME, host)),
              "TLS: a TLS failure: github.com's certificate is for another name");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_CERTIFICATE_DATE, host)),
              "TLS: a TLS failure: github.com's certificate has expired or isn't valid yet");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_HANDSHAKE, host)),
              "TLS: a TLS failure: the handshake with github.com failed");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_HEADERS_TOO_LONG, host)),
              "answer: github.com's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_UNREADABLE, host)),
              "answer: github.com's answer isn't HTTP rig reads: WinHTTP couldn't read it");
    CHECK_STR(failure_text(&a, net_failure(&a, NET_CUT_SHORT, host)), "answer: the answer was cut short");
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

// --- The transports: each host's net_get_once ---

#ifdef _WIN32
// WinHTTP's errors, Fact 6 of the plan's probe among them, and the flags of
// a certificate's failure, as Windows says them.
static const char *winhttp_said(Arena *a, u32 error, u32 flags) {
    return failure_text(a, winhttp_failure(a, error, flags, str("h")));
}

TEST(winhttp_failure_reasons) {
    Arena a = arena_make();
    CHECK_STR(winhttp_said(&a, 12007, 0), "no connection: h's name wasn't found");
    CHECK_STR(winhttp_said(&a, 12029, 0), "no connection: h refused the connection");
    CHECK_STR(winhttp_said(&a, 12002, 0), "no connection: h didn't answer in 30 seconds");
    CHECK_STR(winhttp_said(&a, 12030, 0), "no connection: the connection to h was lost");
    // 12175, a secure failure: what failed is in the status callback's
    // flags, the certificate's authority first, then its name, then its
    // dates; with none of those, the handshake.
    CHECK_STR(winhttp_said(&a, 12175, 0x8), "TLS: a TLS failure: h's certificate isn't signed by an authority this "
                                            "system trusts");
    CHECK_STR(winhttp_said(&a, 12175, 0x10), "TLS: a TLS failure: h's certificate is for another name");
    CHECK_STR(winhttp_said(&a, 12175, 0x20), "TLS: a TLS failure: h's certificate has expired or isn't valid yet");
    CHECK_STR(winhttp_said(&a, 12175, 0x8 | 0x20), "TLS: a TLS failure: h's certificate isn't signed by an "
                                                   "authority this system trusts");
    CHECK_STR(winhttp_said(&a, 12175, 0x10 | 0x20), "TLS: a TLS failure: h's certificate is for another name");
    // A self-signed certificate served for another name.
    CHECK_STR(winhttp_said(&a, 12175, 0x8 | 0x10), "TLS: a TLS failure: h's certificate isn't signed by an "
                                                   "authority this system trusts");
    CHECK_STR(winhttp_said(&a, 12175, 0), "TLS: a TLS failure: the handshake with h failed");
    CHECK_STR(winhttp_said(&a, 12175, 0x80000000), "TLS: a TLS failure: the handshake with h failed");
    // The certificate's own errors, should WinHTTP give one of them.
    CHECK_STR(winhttp_said(&a, 12045, 0), "TLS: a TLS failure: h's certificate isn't signed by an authority this "
                                          "system trusts");
    CHECK_STR(winhttp_said(&a, 12038, 0), "TLS: a TLS failure: h's certificate is for another name");
    CHECK_STR(winhttp_said(&a, 12037, 0), "TLS: a TLS failure: h's certificate has expired or isn't valid yet");
    CHECK_STR(winhttp_said(&a, 12157, 0), "TLS: a TLS failure: the handshake with h failed");
    // Headers past 64 KiB, WinHTTP's limit, which rig sets to Linux's.
    CHECK_STR(winhttp_said(&a, 12182, 0), "answer: h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    // Anything else: the connection failed, as far as rig can tell
    // (ERROR_WINHTTP_INTERNAL_ERROR).
    CHECK_STR(winhttp_said(&a, 12004, 0), "no connection: the connection to h was lost");
    arena_free(&a);
}

// winhttp_request_failure's answer for `error` at `stage`.
static const char *winhttp_request_said(Arena *a, u32 error, Winhttp_Stage stage) {
    return failure_text(a, winhttp_request_failure(a, error, 0, stage, str("h")));
}

// A timeout while connecting is the connection's; once connected, in the
// TLS handshake (a server that takes the connection and never answers
// it), the request or the answer, it's the answer's, as Linux says it. An
// answer WinHTTP can't read (12152) is one rig doesn't read before its body
// (a status line WinHTTP can't parse, say), and cut short in it (a chunked
// body that stops before its last chunk), as Linux says each. Any other
// error is winhttp_failure's.
TEST(winhttp_request_failure_reasons) {
    Arena a = arena_make();
    CHECK_STR(winhttp_request_said(&a, 12002, WINHTTP_CONNECTING), "no connection: h didn't answer in 30 seconds");
    CHECK_STR(winhttp_request_said(&a, 12002, WINHTTP_CONNECTED), "no connection: h stopped sending for 60 seconds");
    CHECK_STR(winhttp_request_said(&a, 12002, WINHTTP_ANSWERING), "no connection: h stopped sending for 60 seconds");
    CHECK_STR(winhttp_request_said(&a, 12002, WINHTTP_READING), "no connection: h stopped sending for 60 seconds");
    CHECK_STR(winhttp_request_said(&a, 12152, WINHTTP_ANSWERING),
              "answer: h's answer isn't HTTP rig reads: WinHTTP couldn't read it");
    CHECK_STR(winhttp_request_said(&a, 12152, WINHTTP_READING), "answer: the answer was cut short");
    CHECK_STR(winhttp_request_said(&a, 12030, WINHTTP_READING), "no connection: the connection to h was lost");
    CHECK_STR(winhttp_request_said(&a, 12029, WINHTTP_CONNECTING), "no connection: h refused the connection");
    CHECK_STR(winhttp_request_said(&a, 12182, WINHTTP_ANSWERING),
              "answer: h's answer isn't HTTP rig reads: its headers are longer than 64 KiB");
    CHECK_STR(failure_text(&a, winhttp_request_failure(&a, 12175, 0x10, WINHTTP_CONNECTED, str("h"))),
              "TLS: a TLS failure: h's certificate is for another name");
    arena_free(&a);
}

// A body WinHTTP read to its end is cut short when it's shorter than its
// Content-Length, as WinHTTP reads `Content-Length: 10` then `four` and a
// clean close: but with a Transfer-Encoding, which wins, and in a 204 or a
// 304, which has none.
TEST(winhttp_cut_short_bodies) {
    CHECK(winhttp_cut_short(200, false, true, 10, 4));
    CHECK(winhttp_cut_short(302, false, true, 10, 0));
    CHECK(!winhttp_cut_short(200, false, true, 10, 10));
    CHECK(!winhttp_cut_short(200, false, true, 0, 0));
    CHECK(!winhttp_cut_short(200, false, false, 0, 4));
    CHECK(!winhttp_cut_short(200, true, true, 10, 4));
    CHECK(!winhttp_cut_short(204, false, true, 10, 0));
    CHECK(!winhttp_cut_short(304, false, true, 10, 0));
}

// A body whose Content-Length is past the limit is refused before it's
// read, as Linux refuses it once it holds 64 KiB: but with a
// Transfer-Encoding, which wins, and in a 204 or a 304, which has none.
TEST(winhttp_too_big_bodies) {
    CHECK(winhttp_too_big(200, false, true, 2000000000, ARCHIVE_MAX_BYTES));
    CHECK(winhttp_too_big(302, false, true, 9, 8));
    CHECK(!winhttp_too_big(200, false, true, 8, 8));
    CHECK(!winhttp_too_big(200, false, false, 0, 8));
    CHECK(!winhttp_too_big(200, true, true, 9, 8));
    CHECK(!winhttp_too_big(204, false, true, 9, 8));
    CHECK(!winhttp_too_big(304, false, true, 9, 8));
}
#else
// mbedTLS's errors, Fact 7 of the plan's probe, and the verification's
// flags, as Linux says them.
static const char *tls_said(Arena *a, int error, u32 flags) {
    return failure_text(a, tls_failure(a, error, flags, str("h")));
}

TEST(tls_failure_reasons) {
    Arena a = arena_make();
    int verify = MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
    // A certificate that failed: the authority first, then the name, then
    // the dates; with none of those flags, the handshake.
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_NOT_TRUSTED),
              "TLS: a TLS failure: h's certificate isn't signed by an authority this system trusts");
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_CN_MISMATCH),
              "TLS: a TLS failure: h's certificate is for another name");
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_EXPIRED),
              "TLS: a TLS failure: h's certificate has expired or isn't valid yet");
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_FUTURE),
              "TLS: a TLS failure: h's certificate has expired or isn't valid yet");
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_NOT_TRUSTED | MBEDTLS_X509_BADCERT_EXPIRED),
              "TLS: a TLS failure: h's certificate isn't signed by an authority this system trusts");
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_CN_MISMATCH | MBEDTLS_X509_BADCERT_EXPIRED),
              "TLS: a TLS failure: h's certificate is for another name");
    // A self-signed certificate served for another name.
    CHECK_STR(tls_said(&a, verify, MBEDTLS_X509_BADCERT_NOT_TRUSTED | MBEDTLS_X509_BADCERT_CN_MISMATCH),
              "TLS: a TLS failure: h's certificate isn't signed by an authority this system trusts");
    CHECK_STR(tls_said(&a, verify, 0), "TLS: a TLS failure: the handshake with h failed");
    // Any other error: a fatal alert, a server that isn't TLS, a missing
    // hostname (which net_get_once always sets), or the crypto's own.
    CHECK_STR(tls_said(&a, MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE, 0), "TLS: a TLS failure: the handshake with h failed");
    CHECK_STR(tls_said(&a, MBEDTLS_ERR_SSL_INVALID_RECORD, 0), "TLS: a TLS failure: the handshake with h failed");
    CHECK_STR(tls_said(&a, MBEDTLS_ERR_SSL_CERTIFICATE_VERIFICATION_WITHOUT_HOSTNAME, 0),
              "TLS: a TLS failure: the handshake with h failed");
    CHECK_STR(tls_said(&a, -0x3e00, 0), "TLS: a TLS failure: the handshake with h failed");
    arena_free(&a);
}

// errno_fault's answer for `error`, with net_failure's words.
static const char *errno_said(Arena *a, int error, bool connecting) {
    return failure_text(a, net_failure(a, errno_fault(error, connecting), str("h")));
}

// A socket's errors, as Linux says them, in the words Windows says its own
// in (winhttp_failure_reasons).
TEST(errno_failure_reasons) {
    Arena a = arena_make();
    CHECK_STR(errno_said(&a, ECONNREFUSED, true), "no connection: h refused the connection");
    CHECK_STR(errno_said(&a, ENETUNREACH, true), "no connection: there's no network route to h");
    CHECK_STR(errno_said(&a, EHOSTUNREACH, true), "no connection: there's no network route to h");
    CHECK_STR(errno_said(&a, ENETDOWN, false), "no connection: there's no network route to h");
    CHECK_STR(errno_said(&a, EAFNOSUPPORT, true), "no connection: there's no network route to h");
    // A timeout while connecting is the connection's; once connected,
    // TCP's own, which gave up on a connection that was up.
    CHECK_STR(errno_said(&a, ETIMEDOUT, true), "no connection: h didn't answer in 30 seconds");
    CHECK_STR(errno_said(&a, ETIMEDOUT, false), "no connection: the connection to h was lost");
    CHECK_STR(errno_said(&a, ECONNRESET, false), "no connection: the connection to h was lost");
    CHECK_STR(errno_said(&a, EPIPE, false), "no connection: the connection to h was lost");
    arena_free(&a);
}

// No route to a host's later address never hides an earlier address's
// failure, but takes the place of none, and of another no route; any
// other failure takes the place of the one before.
TEST(connect_fault_kept) {
    CHECK_EQ(connect_fault(NET_NAME_NOT_FOUND, NET_NO_ROUTE), NET_NO_ROUTE);
    CHECK_EQ(connect_fault(NET_REFUSED, NET_NO_ROUTE), NET_REFUSED);
    CHECK_EQ(connect_fault(NET_CONNECT_TIMEOUT, NET_NO_ROUTE), NET_CONNECT_TIMEOUT);
    CHECK_EQ(connect_fault(NET_NO_ROUTE, NET_NO_ROUTE), NET_NO_ROUTE);
    CHECK_EQ(connect_fault(NET_NO_ROUTE, NET_REFUSED), NET_REFUSED);
    CHECK_EQ(connect_fault(NET_REFUSED, NET_CONNECT_TIMEOUT), NET_CONNECT_TIMEOUT);
    CHECK_EQ(connect_fault(NET_NAME_NOT_FOUND, NET_REFUSED), NET_REFUSED);
}
#endif

// A server on 127.0.0.1, at a port the system picks, for the transports'
// tests: a thread that accepts a connection, reads what the client sends
// first (at most 4 KiB), writes its reply, and closes. Before it closes it
// reads what more the client sends, until the client closes too, at most
// 10 seconds: a socket closed with bytes unread sends a reset, which the
// client could see before the reply. With no reply (null), it writes
// nothing and keeps the connection open, as a server that stalls does,
// until the client closes it. It serves each connection that comes
// so, until the test stops it: WinHTTP, its handshake failed, connects
// again. Waiting at most 30 seconds in all for a connection, a client that
// never comes can't hang the tests.
#ifdef _WIN32
typedef SOCKET Test_Socket;
const Test_Socket TEST_NO_SOCKET = INVALID_SOCKET;

static void test_socket_close(Test_Socket s) {
    closesocket(s);
}

// Whether `s` has a connection to accept within `milliseconds`.
static bool test_socket_ready(Test_Socket s, int milliseconds) {
    WSAPOLLFD p = {s, POLLRDNORM, 0};
    return WSAPoll(&p, 1, milliseconds) > 0;
}
#else
typedef int Test_Socket;
const Test_Socket TEST_NO_SOCKET = -1;

static void test_socket_close(Test_Socket s) {
    close(s);
}

static bool test_socket_ready(Test_Socket s, int milliseconds) {
    pollfd p = {s, POLLIN, 0};
    return poll(&p, 1, milliseconds) > 0;
}
#endif

// A TCP socket bound to 127.0.0.1 at a port the system picks, into *port,
// listening for a connection when `listening`; TEST_NO_SOCKET when it
// couldn't be made.
static Test_Socket test_socket_bound(u16 *port, bool listening) {
#ifdef _WIN32
    // Winsock, once; it's never stopped, so it lasts the tests' process.
    static bool started = false;
    WSADATA data;
    if (!started && WSAStartup(MAKEWORD(2, 2), &data) != 0) return TEST_NO_SOCKET;
    started = true;
#endif
    Test_Socket s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == TEST_NO_SOCKET) return s;
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    if (bind(s, (sockaddr *)&address, sizeof address) != 0 || getsockname(s, (sockaddr *)&address, &size) != 0 ||
        (listening && listen(s, 1) != 0)) {
        test_socket_close(s);
        return TEST_NO_SOCKET;
    }
    *port = ntohs(address.sin_port);
    return s;
}

static struct {
    Test_Socket listener;
    const char *reply;
    s64 count;
    bool stopping;  // set by test_server_stop, on the test's thread: read and written atomically
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
} test_server;

static void test_server_serve() {
    s64 idle = 0;  // milliseconds waited for a connection
    while (!__atomic_load_n(&test_server.stopping, __ATOMIC_ACQUIRE) && idle < 30000) {
        if (!test_socket_ready(test_server.listener, 100)) {
            idle += 100;
            continue;
        }
        Test_Socket client = accept(test_server.listener, nullptr, nullptr);
        if (client != TEST_NO_SOCKET) {
#ifdef _WIN32
            DWORD timeout = 10000;
            int no_signal = 0, write_side = SD_SEND;
#else
            timeval timeout = {10, 0};
            int no_signal = MSG_NOSIGNAL, write_side = SHUT_WR;
#endif
            setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof timeout);
            char buffer[4096];
            recv(client, buffer, sizeof buffer, 0);
            if (test_server.reply) {
                s64 sent = 0;
                while (sent < test_server.count) {
                    s64 n = (s64)send(client, test_server.reply + sent, (int)(test_server.count - sent), no_signal);
                    if (n <= 0) break;
                    sent += n;
                }
                shutdown(client, write_side);
            }
            while (recv(client, buffer, sizeof buffer, 0) > 0) {
            }
            test_socket_close(client);
        }
    }
    test_socket_close(test_server.listener);
}

#ifdef _WIN32
static DWORD WINAPI test_server_thread(void *) {
    test_server_serve();
    return 0;
}
#else
static void *test_server_thread(void *) {
    test_server_serve();
    return nullptr;
}
#endif

// Starts the test server, to write the `count` bytes of `reply`, its port
// into *port; false when it couldn't. test_server_stop stops it.
static bool test_server_start(const char *reply, s64 count, u16 *port) {
    test_server.reply = reply;
    test_server.count = count;
    test_server.stopping = false;
    test_server.listener = test_socket_bound(port, true);
    if (test_server.listener == TEST_NO_SOCKET) return false;
#ifdef _WIN32
    test_server.thread = CreateThread(nullptr, 0, test_server_thread, nullptr, 0, nullptr);
    if (test_server.thread) return true;
#else
    if (pthread_create(&test_server.thread, nullptr, test_server_thread, nullptr) == 0) return true;
#endif
    test_socket_close(test_server.listener);
    return false;
}

static void test_server_stop() {
    __atomic_store_n(&test_server.stopping, true, __ATOMIC_RELEASE);
#ifdef _WIN32
    WaitForSingleObject(test_server.thread, INFINITE);
    CloseHandle(test_server.thread);
#else
    pthread_join(test_server.thread, nullptr);
#endif
}

// net_get_once of https://127.0.0.1:PORT/: "answered STATUS", or its
// failure, as a C string.
static const char *got_from(Arena *a, u16 port) {
    Url url = {str("127.0.0.1"), port, str("/")};
    Http_Response response = {};
    Net_Failure failure = {};
    if (net_get_once(a, &url, 1000, &response, &failure)) {
        return string_cstr(a, string_printf(a, "answered %d", response.status));
    }
    return failure_text(a, failure);
}

// got_from the test server, which writes `reply`.
static const char *got_reply(Arena *a, const char *reply, s64 count) {
    u16 port = 0;
    if (!test_server_start(reply, count, &port)) return "the test server didn't start";
    const char *got = got_from(a, port);
    test_server_stop();
    return got;
}

// A TLS fatal alert (handshake_failure, 40), as a server that won't take
// the client's hello sends one, and an answer in plain HTTP, as a server
// that isn't TLS on that port gives.
static const char tls_alert[] = "\x15\x03\x03\x00\x02\x02\x28";
static const char plain_http[] = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nplain";

TEST(net_connection_refused) {
    net_permit();
    Arena a = arena_make();
    // A port bound, then closed: nothing listens on it.
    u16 port = 0;
    Test_Socket s = test_socket_bound(&port, false);
    CHECK(s != TEST_NO_SOCKET);
    test_socket_close(s);
#ifdef _WIN32
    CHECK_STR(got_from(&a, port), "no connection: 127.0.0.1 refused the connection");
#else
    // With no CA certificates to be had, so that the refusal is said
    // whatever they are: Linux reads them once it has connected.
    Saved_Variable saved = variable_save(&a, "SSL_CERT_FILE");
    variable_set(&a, "SSL_CERT_FILE", "/nonexistent.pem");
    CHECK_STR(got_from(&a, port), "no connection: 127.0.0.1 refused the connection");
    variable_restore(&a, saved);
#endif
    arena_free(&a);
}

// got_reply, with Linux's CA certificates the tests' own, so that the
// tests need none of the system's, which are loaded before the handshake
// (a debian:stable-slim container has none).
static const char *got_reply_with_test_ca(Arena *a, const char *reply, s64 count) {
#ifdef _WIN32
    return got_reply(a, reply, count);
#else
    Saved_Variable saved = variable_save(a, "SSL_CERT_FILE");
    variable_set(a, "SSL_CERT_FILE", "tests/net/untrusted-ca.pem");
    const char *got = got_reply(a, reply, count);
    variable_restore(a, saved);
    return got;
#endif
}

// A TLS client never takes a server that won't speak TLS, and both hosts
// say so alike: Linux's mbedTLS reads the alert, or a record that isn't
// one; WinHTTP gives a secure failure, its flag the channel's
// (WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR), once it has tried
// a second connection, as it does after a failed handshake.
TEST(net_tls_alert) {
    net_permit();
    Arena a = arena_make();
    CHECK_STR(got_reply_with_test_ca(&a, tls_alert, sizeof tls_alert - 1),
              "TLS: a TLS failure: the handshake with 127.0.0.1 failed");
    arena_free(&a);
}

TEST(net_plain_http_answer) {
    net_permit();
    Arena a = arena_make();
    CHECK_STR(got_reply_with_test_ca(&a, plain_http, sizeof plain_http - 1),
              "TLS: a TLS failure: the handshake with 127.0.0.1 failed");
    arena_free(&a);
}

// A server that takes the connection and never answers the client's hello:
// the handshake stalls, which both hosts say as an answer that stopped
// coming, not as a connection never made, since it was. Windows tells the
// two apart by WinHTTP's callback, which says when it has connected
// (winhttp_request_failure's stage). The wait is shortened from the
// minute the message still says.
TEST(net_stalled_handshake) {
    net_permit();
    Arena a = arena_make();
    s64 saved = net_read_milliseconds;
    net_read_milliseconds = 300;
    CHECK_STR(got_reply_with_test_ca(&a, nullptr, 0), "no connection: 127.0.0.1 stopped sending for 60 seconds");
    net_read_milliseconds = saved;
    arena_free(&a);
}

#ifndef _WIN32
// SSL_CERT_FILE naming a file that isn't there: its own failure, after the
// connection's, which comes first, so the server is needed.
TEST(net_missing_ca_file) {
    net_permit();
    Arena a = arena_make();
    Saved_Variable saved = variable_save(&a, "SSL_CERT_FILE");
    variable_set(&a, "SSL_CERT_FILE", "/nonexistent.pem");
    CHECK_STR(got_reply(&a, tls_alert, sizeof tls_alert - 1),
              "TLS: a TLS failure: SSL_CERT_FILE names '/nonexistent.pem', which holds no certificate rig can read");
    variable_restore(&a, saved);
    arena_free(&a);
}
#endif

#ifdef __APPLE__
// With no SSL_CERT_FILE, macOS's own file of root certificates is read, as
// a file: every Mac has it, and rig get and rig fetch need it for any
// https:// URL.
TEST(net_macos_ca_file) {
    Arena a = arena_make();
    Saved_Variable saved = variable_save(&a, "SSL_CERT_FILE");
    variable_set(&a, "SSL_CERT_FILE", "");
    mbedtls_x509_crt ca;
    mbedtls_x509_crt_init(&ca);
    Net_Failure failure = {};
    CHECK(net_load_ca(&a, str("github.com"), &ca, &failure));
    CHECK_STR(failure.reason, "");
    mbedtls_x509_crt_free(&ca);
    variable_restore(&a, saved);
    arena_free(&a);
}
#endif
