// net.h: rig's network code (issue #254, spec 10.9): what rig get and rig
// fetch use to download a tag's archive over HTTPS, and nothing else of
// rig's does. Its parts:
//   - the https:// URLs: reading one (url_parse), writing one (url_text),
//     showing one in a message (url_shown), and following a redirect's
//     Location from one (url_resolve);
//   - HTTP/1.1: the request Linux's transport sends (http_request_text),
//     and the answer it reads (http_parse_response);
//   - https_get: one archive's GET, following redirects, with the reasons
//     a failure gives, through a host's transport that does one request;
//   - the gate (net_permit), which lets only rig get and rig fetch reach
//     the network;
//   - what the transports share: the reasons a failure gives
//     (net_failure), the reading of an answer to its end
//     (http_read_answer), and where Linux looks for CA certificates
//     (ca_bundle_candidates).
// All of these are the same on both hosts, and none opens a connection
// itself: https_get and http_read_answer reach the network only through
// the transport or the reader they're given. The transports, which do,
// are net_windows.cpp's and net_linux.cpp's, each one net_get_once,
// declared in the last part, with the pure functions each host's
// transport says its errors with (winhttp_failure and the rest on
// Windows, tls_failure and the rest on Linux), which that host's file
// defines.

#pragma once

#include "base.h"

// `text`, a URL, as a message shows it, in the arena: each control byte
// (and DEL) as '%' and two upper-case hex digits, as a URL escapes it, so
// the message stays one line, and a URL from a lock line can't move the
// cursor of the terminal it's shown in. (A server's Location is shown as
// the rest of a server's bytes are: see url_resolve.)
String url_shown(Arena *a, String text);

// Adds the byte `c` to *out as a URL escapes it (RFC 3986): '%' and two
// upper-case hex digits. Every escape rig writes is so: a URL's path, a
// tag in an archive's URL, a file:// URL in a lock, a byte a message
// shows.
void url_escape(Array<u8> *out, u8 c);

// The value of `c` as a hex digit, of either case, as an escape's are; -1
// when it isn't one.
int url_hex_digit(u8 c);

// Whether `c` stands for itself in a segment of a URL's path: RFC 3986's
// pchar, letters, digits, "-._~", "!$&'()*+,;=", ':' and '@', but '%',
// which starts an escape.
bool url_pchar(u8 c);

// An https:// URL, as rig asks a server for it. Nothing else has a field:
// the scheme is always https, and a URL with a user is refused.
struct Url {
    String host;  // ASCII, lowercase
    u16 port;     // 443 unless given
    String path;  // starts with '/', with its query, without a fragment; escaped as it goes on the wire
};

// Reads `text` into *url, its strings in the arena (spec 10.9): `https://`,
// in any case, then the host, an optional `:PORT`, and the path, which may
// be empty (the root's, "/"). A fragment, '#' and what follows it, is
// dropped, as it's never sent; a query is kept. The host is ASCII letters,
// digits, '-' and '.', a name or an IPv4 address (so a test can name
// 127.0.0.1), kept in lower case; the port is 1 to 65535. The path is
// written as it goes on the wire: a byte that can't be in one (a space, a
// control byte, '"', '<', '>', '[', '\', ']', '^', '`', '{', '|', '}', or
// one outside ASCII) as '%' and two upper-case hex digits, as is a '%' not
// followed by two hex digits; an escape is kept as it is. False with *why,
// the text shown with its control bytes escaped so (a message stays one
// line):
//   'http://h/x' isn't an https:// URL; rig fetches only over HTTPS
//   'https://me@h/x' holds a user name; rig fetches only public repositories
//   'https://[::1]/' has an IPv6 address for its host; rig takes a host's name or an IPv4 address
//   'https://h:0/' has a port that isn't 1 to 65535       (an empty one too)
//   'https://hé.org/' has a host that isn't ASCII letters, digits, '-' and '.'
//   'https:///x' names no host
// A user is refused since rig fetches only public repositories (spec 10.9:
// no authentication), and IPv6 literals since nothing needs them yet.
bool url_parse(Arena *a, String text, Url *url, String *why);

// `url` as text, in the arena: https://HOST[:PORT]PATH, the port left out
// when it's 443. url_parse reads it back as the same Url.
String url_text(Arena *a, const Url *url);

// The URL that `reference`, a redirect's Location, names from `base`, the
// URL that answered, into *out, by RFC 3986 section 5.2: an absolute URL
// as it is; "//host/p" on the base's scheme; "/p" on the base's host and
// port; a relative path from the base's directory ("x", "../x"); "?q" the
// base's path with that query; and nothing, or a fragment alone, the base
// itself. Dot segments are removed, from an absolute URL's path and a
// "//host/p"'s as from the others, the base's query is never kept for
// another path, and a fragment is dropped. The result is read as url_parse
// reads a URL, so it's escaped and checked as one. False with *why when the
// reference has a scheme that isn't https, `a redirect to 'http://h/p',
// which isn't https://` (never followed: a downgrade to plain HTTP would
// let anyone on the way change the archive), or with url_parse's reason
// when the URL it names isn't one rig fetches. The first shows the
// reference, and the second the URL it names (for "//host/p", https: put
// in front; for a path, merged with the base), both from a server's
// bytes, shown as http_parse_response shows them: each control byte and
// each byte outside ASCII escaped, at most 100 of them, then "...".
bool url_resolve(Arena *a, const Url *base, String reference, Url *out, String *why);

// ---------------------------------------------------------------------------
// HTTP

// The most redirects one fetch follows (spec 10.9): GitHub takes one to
// codeload, and a renamed repository one more, so five leave room, while a
// loop between two URLs still ends.
const s64 NET_MAX_REDIRECTS = 5;

// The most bytes an answer's headers take, the status lines of any 1xx
// answers before it included (spec 9.4): http_parse_response refuses a
// header block past it. That check sees an answer already read, so it
// bounds no memory by itself: what keeps a server whose headers never end
// from filling memory is the transport, Linux's stopping its read once
// what it holds shows headers past this and never reading more than a
// fixed cap, Windows' given this as WinHTTP's own limit.
const s64 HTTP_MAX_HEADER_BYTES = 64 * 1024;

// A body bigger than any limit: a Content-Length's digits, or a chunk's
// size, stop adding up past it, so a long one can't overflow (2^60 * 10 +
// 9 still fits a u64); and a limit past it is held to it, so the room the
// transports make for a body plus its framing can't either.
const u64 HTTP_TOO_BIG = 1ull << 60;

// One answer to a GET, as https_get reads it from a transport: its status,
// the three headers rig looks at, and its body. A header that's absent is
// empty.
struct Http_Response {
    s32 status;
    String location, content_encoding, retry_after;  // empty when absent
    String body;
};

// What went wrong in a transport's request, for https_get to pass on: the
// kind of failure, for the tests, and the reason, one of spec 10.9's
// sentences, which name the host ("github.com refused the connection").
enum Net_Failure_Kind {
    NET_NO_CONNECTION,  // the name, the connection or the reading failed
    NET_TLS,            // the certificate or the handshake failed
    NET_ANSWER,         // the server's answer isn't one rig reads
};
struct Net_Failure {
    Net_Failure_Kind kind;
    String reason;
};

// One GET of `url`, following no redirect, with at most `limit` bytes of
// body: true with *response, whatever its status, or false with *failure.
// A host's transport is one (net_get_once, net_windows.cpp's or
// net_linux.cpp's); the tests give https_get a fake one.
typedef bool (*Net_Get_Once)(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure);

// What https_get got.
struct Net_Result {
    bool ok;
    String body;      // when ok: the 200 answer's body
    s32 status;       // last_url's HTTP status, 0 when none came (its transport failed, or none was asked)
    String last_url;  // the URL asked last, after a redirect its target, answered or not; empty when none was
    String why;       // when !ok: the reason, one of spec 10.9's sentences
};

// GETs `url`, an https:// URL as url_parse reads it, through `get_once`,
// with at most `limit` bytes of body, following the redirects spec 10.9
// allows: 301, 302, 303, 307 and 308, at most NET_MAX_REDIRECTS of them,
// each Location resolved against the URL that answered (url_resolve) and
// so to https:// alone. Nothing of one answer goes into the next request:
// no cookie and no Referer. Only a 200 is the archive; its body is
// refused when the answer is encoded (a Content-Encoding but identity),
// since rig asks for none and reads only the archive's own gzip. No
// request is tried again. The reasons, besides the transport's and
// url_resolve's:
//   rig opens network connections only for rig get and rig fetch   (no net_permit)
//   more than 5 redirects
//   a redirect (HTTP 302) with no Location
//   HOST sent it encoded as 'br', which rig doesn't read
//   it's larger than 1 GiB, which rig doesn't fetch      (`limit` in archive_size_text's words)
//   HTTP 404 (not found), and the others of http_status_reason
// A 404 or a 410 is the failure the package turns into a missing tag, by
// `status`.
Net_Result https_get(Arena *a, String url, u64 limit, Net_Get_Once get_once);

// The gate (spec 10.9): rig get and rig fetch call this first thing, and
// https_get refuses to run before it's called. With the source scan of the
// unit tests (network_code_stays_in_its_files), it keeps rig build, rig
// check and the rest of the compiler off the network: a call that reaches
// https_get from anywhere else is a bug in rig, which stops rig with an
// assertion (RIG_ASSERT, in every build) when net_assert_permitted is
// true. Nothing undoes it: a process that may fetch may fetch till it
// exits.
void net_permit();

// Whether https_get, called before net_permit, stops rig with an assertion,
// as it does in rig (true); a unit test sets it false to see the refusal
// itself.
extern bool net_assert_permitted;

// The bytes of Linux's GET of `url` (spec 10.9), in the arena: HTTP/1.1,
// with Host (the port in it unless 443), User-Agent: rig/VERSION (the
// build stamp's), Accept: */*, Accept-Encoding: identity, so the archive
// comes as it is, and Connection: close, so the server closes the
// connection after its answer (which http_read_answer doesn't wait for
// when the answer's framing ends it first).
String http_request_text(Arena *a, const Url *url);

// Reads `raw`, the whole of an answer from `host`, as http_read_answer
// read it, into *response (spec 10.9), its strings slices of raw
// or in the arena: the status line, HTTP/1.x and a status, 100 to 599; the
// headers, whose names are in any case, a bare LF ending a line as a CRLF
// does, and which with the status lines are at most HTTP_MAX_HEADER_BYTES;
// then the body. 1xx answers before the answer are skipped. The body is
// chunked when Transfer-Encoding says so, which wins over a Content-Length
// (chunk extensions and trailers skipped); else Content-Length's bytes;
// else the bytes to the close. At most `limit` bytes of body are taken.
// False with *why, one of spec 10.9's sentences: the answer's own two,
//   the answer was cut short       (a status line or headers with no end, fewer bytes than
//                                   Content-Length says, a chunk past the data, no last chunk)
//   it's larger than 1 GiB, which rig doesn't fetch      (`limit` in archive_size_text's words: a body
//                                   past it, or a chunk whose size takes the body past it, come or not)
// or `HOST's answer isn't HTTP rig reads: WHY`, WHY one of
//   its status line is 'ICY 200 OK'
//   its headers are longer than 64 KiB
//   it folds a header onto a second line            (RFC 9112 forbids it in an answer to a client)
//   its header line 'LINE' has no ':' after a name
//   its Transfer-Encoding is 'gzip, chunked', and rig reads only chunked
//   it has two Content-Lengths, 5 and 6
//   its Content-Length '-1' isn't a number
//   its chunk size 'zz' isn't hex
//   a chunk doesn't end where its size says
// The server's bytes in these (a line, a header's value, a chunk's size)
// are shown with each control byte and each byte outside ASCII as '%' and
// two hex digits, at most 100 of them, then "..." when there are more. A
// Location, Content-Encoding or Retry-After header is read without the
// blanks around its value; of two, the first is kept. Nothing is checked
// against `host`, which only names the server in the reasons.
bool http_parse_response(Arena *a, String host, String raw, u64 limit, Http_Response *response, String *why);

// The reason a body past `limit` gives, in the arena: `it's larger than 1
// GiB, which rig doesn't fetch`, `limit` in archive_size_text's words.
String http_too_big(Arena *a, u64 limit);

// The reason for an answer of HTTP `status` that isn't 200 or a redirect
// (spec 10.9), in the arena, `retry_after` the answer's Retry-After:
//   HTTP 403 (forbidden); the host may be limiting how often it's asked, so try again later
//   HTTP 429 (too many requests); try again later in 60 seconds
//   HTTP 503 (service unavailable); the host failed, so try again later
//   HTTP 404 (not found)
//   HTTP 418
// A 429's " in N seconds" is there only when Retry-After is a number of
// seconds, at most 9 digits; a date isn't worked out. A 5xx's phrase is
// one of 500's, 502's, 503's and 504's, and others have none: a server's
// own reason phrase isn't shown, so a message never holds what a server
// wrote there.
String http_status_reason(Arena *a, s32 status, String retry_after);

// ---------------------------------------------------------------------------
// The transports

// How long a transport waits (spec 9.4): for a connection, and then, each
// time, for the next of the answer's bytes.
const s64 NET_CONNECT_SECONDS = 30;
const s64 NET_READ_SECONDS = 60;

// How long, in milliseconds, the transports wait for the next of the
// answer's bytes: NET_READ_SECONDS, which their messages say. A unit test
// shortens it, to see a stalled server said without waiting a minute.
extern s64 net_read_milliseconds;

// What went wrong in a transport, as both hosts' errors are told apart:
// net_failure says each in the same words on both.
enum Net_Fault {
    NET_NAME_NOT_FOUND,         // github.com's name wasn't found
    NET_REFUSED,                // github.com refused the connection
    NET_CONNECT_TIMEOUT,        // github.com didn't answer in 30 seconds
    NET_READ_TIMEOUT,           // github.com stopped sending for 60 seconds
    NET_LOST,                   // the connection to github.com was lost
    NET_NO_ROUTE,               // there's no network route to github.com
    NET_CERTIFICATE_UNTRUSTED,  // a TLS failure: github.com's certificate isn't signed by an authority this system trusts
    NET_CERTIFICATE_NAME,       // a TLS failure: github.com's certificate is for another name
    NET_CERTIFICATE_DATE,       // a TLS failure: github.com's certificate has expired or isn't valid yet
    NET_HANDSHAKE,              // a TLS failure: the handshake with github.com failed
    NET_HEADERS_TOO_LONG,       // github.com's answer isn't HTTP rig reads: its headers are longer than 64 KiB
    NET_UNREADABLE,             // github.com's answer isn't HTTP rig reads: WinHTTP couldn't read it (Windows')
    NET_CUT_SHORT,              // the answer was cut short
};

// `fault` with `host`, as a transport's failure (spec 10.9), its reason in
// the arena: the sentence beside its name above, its kind the first six's
// NET_NO_CONNECTION, the next four's NET_TLS, and the last three's
// NET_ANSWER.
Net_Failure net_failure(Arena *a, Net_Fault fault, String host);

// Where Linux's transport looks for the CA certificates it trusts, in the
// order it looks (spec 10.9), in an array the caller frees, its strings
// `ssl_cert_file` or constants: when `ssl_cert_file`, SSL_CERT_FILE's
// value, isn't empty, that file alone; else the files that hold them on
// the common distributions, Go's list (Debian and Ubuntu's, Fedora's,
// openSUSE's, OpenELEC's, CentOS and RHEL 7's, Alpine's), then the
// directory /etc/ssl/certs, the one entry that isn't a file; on macOS its
// one file of root certificates, /etc/ssl/cert.pem. The first
// that holds a certificate rig can read is the one used. Pure, so tested
// on both hosts.
Array<String> ca_bundle_candidates(String ssl_cert_file);

// The failure when none of ca_bundle_candidates(ssl_cert_file) holds a
// certificate rig can read, fetching from `host`, in the arena (spec 10.9):
//   a TLS failure: there are no CA certificates to check github.com's with; rig looked in
//     /etc/ssl/certs/ca-certificates.crt, ... and /etc/ssl/certs (install ca-certificates, or set SSL_CERT_FILE)
//   a TLS failure: SSL_CERT_FILE names '/x.pem', which holds no certificate rig can read
// the second when `ssl_cert_file` isn't empty, the path shown with its
// control bytes escaped.
Net_Failure ca_bundle_failure(Arena *a, String host, String ssl_cert_file);

// Room for the next read in `bytes`, an answer, or a body, read so far
// into an array on the heap, ARENA_ADOPT_ROOM bytes left at its start for
// arena_adopt, when it's full: its room for them doubled, at least to
// HTTP_MAX_HEADER_BYTES, but never past one byte more than `most`, which
// is enough to see they're past it. Both transports read so.
void net_make_room(Array<u8> *bytes, u64 most);

// One read of a transport's connection, into the `room` bytes at `buffer`:
// how many bytes it read, 0 at the answer's end, when the connection
// closed, or -1 with *failure.
typedef s64 (*Net_Read)(void *context, u8 *buffer, s64 room, Net_Failure *failure);

// Reads the answer from `host` through `read` to its end, then parses it
// with http_parse_response into *response, its strings in the arena; false
// with *failure, the reader's, or http_parse_response's reason as
// NET_ANSWER. Linux's transport reads so. Its end is where its framing says
// (RFC 9112 section 6.3), once its headers have come: at the headers, for
// a 204 or a 304; after Content-Length's bytes; past a chunked body's last
// chunk and the trailers' blank line; or, for a body with neither, the
// connection's close. So a server that answers whole and keeps the
// connection open isn't waited for, as WinHTTP doesn't wait for it either.
// A chunked body that goes wrong (a size that isn't hex, or that takes the
// body past `limit`, data that doesn't end at a line break) ends the
// reading there too, for http_parse_response to say why. As the answer is
// read whole before it's parsed, the reading is bounded (spec 9.4): until
// the headers have ended, what it holds is parsed each time a blank line
// comes, which may end them, and once past HTTP_MAX_HEADER_BYTES, and a
// failure there but `the answer was cut short` (headers past 64 KiB, two
// Content-Lengths, a Content-Length past `limit`) is the answer's, and
// nothing more is read; and it never holds more than `limit`, an eighth
// of it again for a chunked body's framing, and HTTP_MAX_HEADER_BYTES,
// past which it's http_too_big's. Each byte is looked at a bounded number
// of times, however many reads bring them, and the parses before the
// headers have ended allocate nothing, so what the reading costs grows
// only with what it holds. So a server whose headers or body never end,
// or that sends them a line a read, can't fill the memory.
bool http_read_answer(Arena *a, String host, u64 limit, Net_Read read, void *context, Http_Response *response,
                      Net_Failure *failure);

// One GET of `url` (Net_Get_Once): the host's transport, which https_get
// is given in rig. It follows no redirect, and opens a connection only
// after net_permit (the gate), which it asserts. Windows' (net_windows.cpp)
// is WinHTTP, with the system's proxy settings, certificate store and TLS;
// Linux's (net_linux.cpp) is mbedTLS over the system's sockets, with no
// proxy, and the CA certificates of ca_bundle_candidates, loaded for each
// request once it's connected, so a fetch that can't connect never depends
// on them. Both speak TLS 1.2 or 1.3, and check the certificate's name
// against url's host. They wait as NET_CONNECT_SECONDS and
// NET_READ_SECONDS say. They fail with net_failure's reasons (Windows'
// through winhttp_failure and winhttp_request_failure, Linux's through
// tls_failure and errno_fault) or http_too_big's; Linux's also with
// http_read_answer's, ca_bundle_failure's, and `a TLS failure: rig's
// cryptography couldn't start (PSA error -N)` should PSA fail to start.
bool net_get_once(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure);

#ifdef _WIN32
// A WinHTTP `error` (GetLastError's after a WinHTTP call) as net_get_once's
// failure, `secure_flags` the flags of WinHTTP's secure-failure callback
// (WINHTTP_CALLBACK_STATUS_FLAG_*), for `host`. Pure. A secure failure
// (12175) is told by its flags: the certificate's authority (0x8) first,
// then its name (0x10), then its dates (0x20), and the handshake with none
// of them, as when a server sends a TLS alert, or answers in plain HTTP
// (the channel's flag, 0x80000000). ERROR_WINHTTP_TIMEOUT (12002) is the
// connection's, as WinHTTP gives it while connecting; a timeout once
// connected is winhttp_request_failure's. An error rig doesn't know is a
// lost connection, as is 12030, which WinHTTP gives for a connection reset
// in the handshake too: a failure there that isn't TLS's own can't be told
// from one that is.
Net_Failure winhttp_failure(Arena *a, u32 error, u32 secure_flags, String host);

// How far a WinHTTP request had got when it failed
// (winhttp_request_failure).
enum Winhttp_Stage {
    WINHTTP_CONNECTING,  // finding the host and connecting to it
    WINHTTP_CONNECTED,   // connected (WinHTTP's status callback said so): the TLS handshake and the request
    WINHTTP_ANSWERING,   // the request sent: the answer's status line and headers
    WINHTTP_READING,     // the answer's body
};

// winhttp_failure, for an error WinHTTP gives at `stage` of a request. A
// timeout once connected is the answer's, `stopped sending for 60
// seconds`, as on Linux, not the connection's: a server that takes the
// connection and never answers the TLS handshake gives one after WinHTTP's
// receive timeout, NET_READ_SECONDS. An answer WinHTTP can't read (12152,
// ERROR_WINHTTP_INVALID_SERVER_RESPONSE) is, before its body, one that
// isn't HTTP rig reads (NET_UNREADABLE: a status line WinHTTP can't parse,
// say), and in its body, cut short, as Linux's http_parse_response says a
// chunked body that stops before its last chunk. Pure.
Net_Failure winhttp_request_failure(Arena *a, u32 error, u32 secure_flags, Winhttp_Stage stage, String host);

// Whether an answer of HTTP `status` whose body WinHTTP read to its end,
// `got` bytes, was cut short, as Linux's http_parse_response says it is:
// one with a Content-Length (`has_length`, `length`) and fewer bytes than
// that, which WinHTTP gives with no error when the server closes early.
// Not one with a Transfer-Encoding (`has_transfer_encoding`), which wins
// over its Content-Length, and whose chunks WinHTTP reads and checks
// itself; nor a 204 or a 304, which has no body whatever its
// Content-Length says. Pure.
bool winhttp_cut_short(s32 status, bool has_transfer_encoding, bool has_length, u64 length, u64 got);

// Whether an answer of HTTP `status` is past `limit` before its body is
// read, as Linux's http_read_answer refuses it once it holds 64 KiB: one
// whose Content-Length (`has_length`, `length`) is more than `limit`. Not
// one with a Transfer-Encoding, nor a 204 or a 304, as winhttp_cut_short
// says. Pure.
bool winhttp_too_big(s32 status, bool has_transfer_encoding, bool has_length, u64 length, u64 limit);
#else
// An mbedTLS `error` (mbedtls_ssl_handshake's) as net_get_once's failure,
// `verify_flags` the certificate's verification's
// (mbedtls_ssl_get_verify_result, MBEDTLS_X509_BADCERT_*), for `host`.
// Pure. A certificate that failed verification
// (MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) is told by its flags: its
// authority first, then its name, then its dates (expired, or not valid
// yet); any other error, or a verification with none of those flags, is
// the handshake's.
Net_Failure tls_failure(Arena *a, int error, u32 verify_flags, String host);

// What a socket's error, errno's `error`, means for a fetch: a refusal, no
// route (an address family the system can't use among them), a timeout
// (`connecting`: the connection's own, after NET_CONNECT_SECONDS; else
// TCP's, which gave up on a connection that was up), or, for anything
// else, a connection lost. Pure.
Net_Fault errno_fault(int error, bool connecting);

// The failure net_connect reports when none of a host's addresses
// connects, given `kept`, the failure so far (NET_NAME_NOT_FOUND before the
// first address), and `next`, the next address's: the next, but that no
// route to an address never hides an earlier one's failure. So on a
// machine with IPv4 alone, a host's IPv6 address, tried after its IPv4
// one, can't say there's no route to a host that refused the connection
// or didn't answer. Pure.
Net_Fault connect_fault(Net_Fault kept, Net_Fault next);
#endif
