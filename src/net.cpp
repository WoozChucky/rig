// net.cpp: rig's network code that is the same on both hosts (see net.h):
// the https:// URLs it fetches from, the HTTP/1.1 it speaks, https_get's
// redirects and reasons, the gate, and what the transports share: the
// reasons a failure gives (net_failure), where Linux looks for CA
// certificates, and the reading of an answer to its end
// (http_read_answer).

#include "net.h"

#include "archive.h"  // archive_size_text
#include "version.h"  // build_stamp, for User-Agent

// Whether `s` starts with `prefix`, ASCII letters in either case: a URL's
// scheme, which RFC 3986 says is case-insensitive.
static bool net_starts_with_folded(String s, const char *prefix) {
    s64 n = (s64)strlen(prefix);
    if (s.count < n) return false;
    for (s64 i = 0; i < n; i++) {
        u8 c = s.data[i];
        if (c >= 'A' && c <= 'Z') c = (u8)(c | 0x20);
        if (c != (u8)prefix[i]) return false;
    }
    return true;
}

// `text` as a message shows it, in the arena: each control byte (and DEL)
// as '%' and two upper-case hex digits; and when it's a server's
// (`server`), each byte outside ASCII so too, and only its first 100 bytes,
// with "..." after them when there are more.
static String net_shown(Arena *a, String text, bool server) {
    Array<u8> out = {};
    s64 shown = server && text.count > 100 ? 100 : text.count;
    for (s64 i = 0; i < shown; i++) {
        u8 c = text.data[i];
        if (c < 0x20 || c == 0x7f || (server && c > 0x7f)) {
            url_escape(&out, c);
        } else {
            array_add(&out, c);
        }
    }
    if (shown < text.count) {
        for (s64 i = 0; i < 3; i++) array_add(&out, (u8)'.');
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    return result;
}

String url_shown(Arena *a, String text) {
    return net_shown(a, text, false);
}

// `text`, some of a server's answer, as a message shows it (net_shown's
// server form): a server's bytes are anyone's, so they can't move the
// cursor of the terminal they're shown in, or be invalid UTF-8 in a
// message.
static String http_shown(Arena *a, String text) {
    return net_shown(a, text, true);
}

void url_escape(Array<u8> *out, u8 c) {
    const char *hex = "0123456789ABCDEF";
    array_add(out, (u8)'%');
    array_add(out, (u8)hex[c >> 4]);
    array_add(out, (u8)hex[c & 15]);
}

int url_hex_digit(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool url_pchar(u8 c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
    return c != 0 && strchr("-._~!$&'()*+,;=:@", c) != nullptr;
}

// Whether `c` may be in a URL's path or query as it is: url_pchar's, '/'
// and '?', and '%', which starts an escape.
static bool net_path_byte(u8 c) {
    return url_pchar(c) || c == '/' || c == '?' || c == '%';
}

// net_parse's refusal of `text`: false, with *why `'TEXT' FAULT`, the text
// shown as net_shown shows it, which only a refusal needs.
static bool net_refused(Arena *a, String text, bool server, const char *fault, String *why) {
    *why = string_printf(a, "'" STR_FMT "' %s", STR_ARG(net_shown(a, text, server)), fault);
    return false;
}

// url_parse, `server` saying whether `text` is a server's bytes, a
// redirect's Location, which the reasons show as http_shown does.
static bool net_parse(Arena *a, String text, bool server, Url *url, String *why) {
    *url = {};
    if (!net_starts_with_folded(text, "https://")) {
        return net_refused(a, text, server, "isn't an https:// URL; rig fetches only over HTTPS", why);
    }
    // The authority, up to the path, the query or the fragment.
    s64 start = 8, end = 8;
    while (end < text.count && text.data[end] != '/' && text.data[end] != '?' && text.data[end] != '#') end++;
    String authority = string_slice(text, start, end - start);
    for (s64 i = 0; i < authority.count; i++) {
        if (authority.data[i] == '@') {
            return net_refused(a, text, server, "holds a user name; rig fetches only public repositories", why);
        }
    }
    if (authority.count && authority.data[0] == '[') {
        return net_refused(a, text, server,
                           "has an IPv6 address for its host; rig takes a host's name or an IPv4 address", why);
    }
    // The port, after the authority's last ':': digits, 1 to 65535, the
    // number read no further than past that, so a long one can't overflow.
    String host = authority;
    url->port = 443;
    s64 colon = authority.count - 1;
    while (colon >= 0 && authority.data[colon] != ':') colon--;
    if (colon >= 0) {
        host = string_slice(authority, 0, colon);
        String digits = string_slice(authority, colon + 1, authority.count - colon - 1);
        u32 port = 0;
        bool ok = digits.count > 0;
        for (s64 i = 0; ok && i < digits.count; i++) {
            u8 c = digits.data[i];
            ok = c >= '0' && c <= '9' && port <= 65535;
            port = port * 10 + (u32)(c - '0');
        }
        if (!ok || port == 0 || port > 65535) {
            return net_refused(a, text, server, "has a port that isn't 1 to 65535", why);
        }
        url->port = (u16)port;
    }
    if (host.count == 0) return net_refused(a, text, server, "names no host", why);
    // The host, in lower case: names are compared so (github.com is
    // GitHub.com), and a known host is told by its name.
    u8 *lower = arena_new_array<u8>(a, host.count);
    for (s64 i = 0; i < host.count; i++) {
        u8 c = host.data[i];
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!letter && !(c >= '0' && c <= '9') && c != '-' && c != '.') {
            return net_refused(a, text, server, "has a host that isn't ASCII letters, digits, '-' and '.'", why);
        }
        lower[i] = letter ? (u8)(c | 0x20) : c;
    }
    url->host = {lower, host.count};

    // The path and its query, without the fragment, escaped where a byte
    // can't go on the wire as it is. No path is the root's.
    s64 fragment = end;
    while (fragment < text.count && text.data[fragment] != '#') fragment++;
    String rest = string_slice(text, end, fragment - end);
    Array<u8> path = {};
    if (rest.count == 0 || rest.data[0] != '/') array_add(&path, (u8)'/');
    for (s64 i = 0; i < rest.count; i++) {
        u8 c = rest.data[i];
        bool escape = c == '%' && i + 2 < rest.count && url_hex_digit(rest.data[i + 1]) >= 0 &&
                      url_hex_digit(rest.data[i + 2]) >= 0;
        if (net_path_byte(c) && (c != '%' || escape)) {
            array_add(&path, c);
        } else {
            url_escape(&path, c);
        }
    }
    url->path = string_copy(a, {path.data, path.count});
    array_free(&path);
    return true;
}

bool url_parse(Arena *a, String text, Url *url, String *why) {
    return net_parse(a, text, false, url, why);
}

String url_text(Arena *a, const Url *url) {
    if (url->port == 443) return string_printf(a, "https://" STR_FMT STR_FMT, STR_ARG(url->host), STR_ARG(url->path));
    return string_printf(a, "https://" STR_FMT ":%u" STR_FMT, STR_ARG(url->host), (unsigned)url->port,
                         STR_ARG(url->path));
}

// Removes the last segment of *out, and the '/' before it: what ".." does
// to the path written so far.
static void net_drop_segment(Array<u8> *out) {
    while (out->count > 0 && out->data[out->count - 1] != '/') out->count--;
    if (out->count > 0) out->count--;
}

// Whether `s` starts with `prefix`, byte for byte.
static bool net_starts_with(String s, const char *prefix) {
    s64 n = (s64)strlen(prefix);
    return s.count >= n && memcmp(s.data, prefix, (size_t)n) == 0;
}

// `path` without its "." and ".." segments, in the arena: RFC 3986 section
// 5.2.4's remove_dot_segments, which a redirect's path goes through, so a
// ".." never climbs above the root.
static String net_remove_dot_segments(Arena *a, String path) {
    Array<u8> out = {};
    String in = path;
    while (in.count) {
        if (net_starts_with(in, "../")) {
            in = string_slice(in, 3, in.count - 3);
        } else if (net_starts_with(in, "./")) {
            in = string_slice(in, 2, in.count - 2);
        } else if (net_starts_with(in, "/./")) {
            in = string_slice(in, 2, in.count - 2);
        } else if (string_eq(in, str("/."))) {
            in = str("/");
        } else if (net_starts_with(in, "/../")) {
            in = string_slice(in, 3, in.count - 3);
            net_drop_segment(&out);
        } else if (string_eq(in, str("/.."))) {
            in = str("/");
            net_drop_segment(&out);
        } else if (string_eq(in, str(".")) || string_eq(in, str(".."))) {
            in = {};
        } else {
            // The first segment, with the '/' before it, moved to the
            // output.
            s64 n = in.data[0] == '/' ? 1 : 0;
            while (n < in.count && in.data[n] != '/') n++;
            for (s64 i = 0; i < n; i++) array_add(&out, in.data[i]);
            in = string_slice(in, n, in.count - n);
        }
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    return result;
}

// url_parse of `text`, a server's, into *out, then its path, up to its
// query, without its dot segments: a reference with a host of its own,
// whose path RFC 3986 section 5.2.2 takes them out of too.
static bool net_parse_reference(Arena *a, String text, Url *out, String *why) {
    if (!net_parse(a, text, true, out, why)) return false;
    s64 question = 0;
    while (question < out->path.count && out->path.data[question] != '?') question++;
    String path = net_remove_dot_segments(a, string_slice(out->path, 0, question));
    out->path = string_printf(a, STR_FMT STR_FMT, STR_ARG(path),
                              STR_ARG(string_slice(out->path, question, out->path.count - question)));
    return true;
}

bool url_resolve(Arena *a, const Url *base, String reference, Url *out, String *why) {
    // A scheme: a letter, then letters, digits, '+', '-' and '.', then ':',
    // all before any '/', '?' or '#'.
    s64 i = 0;
    while (i < reference.count) {
        u8 c = reference.data[i];
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!(letter || (i > 0 && ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.')))) break;
        i++;
    }
    if (i > 0 && i < reference.count && reference.data[i] == ':') {
        if (!net_starts_with_folded(reference, "https:")) {
            *why = string_printf(a, "a redirect to '" STR_FMT "', which isn't https://",
                                 STR_ARG(http_shown(a, reference)));
            return false;
        }
        return net_parse_reference(a, reference, out, why);
    }
    // Another host on the base's scheme.
    if (reference.count >= 2 && reference.data[0] == '/' && reference.data[1] == '/') {
        return net_parse_reference(a, string_printf(a, "https:" STR_FMT, STR_ARG(reference)), out, why);
    }

    // A path, a query or neither, on the base's host and port. The
    // reference's own parts: its path, then its query, a fragment dropped.
    s64 fragment = 0;
    while (fragment < reference.count && reference.data[fragment] != '#') fragment++;
    String ref = string_slice(reference, 0, fragment);
    s64 question = 0;
    while (question < ref.count && ref.data[question] != '?') question++;
    String ref_path = string_slice(ref, 0, question);
    String ref_query = string_slice(ref, question, ref.count - question);  // with its '?', or empty
    s64 base_question = 0;
    while (base_question < base->path.count && base->path.data[base_question] != '?') base_question++;
    String base_path = string_slice(base->path, 0, base_question);
    String base_query = string_slice(base->path, base_question, base->path.count - base_question);

    String path = {}, query = ref_query;
    if (ref_path.count == 0) {
        // No path: the base's, and its query unless the reference has one.
        path = base_path;
        if (question == ref.count) query = base_query;
    } else if (ref_path.data[0] == '/') {
        path = net_remove_dot_segments(a, ref_path);
    } else {
        // From the base's directory: its path up to its last '/'.
        s64 slash = base_path.count;
        while (slash > 0 && base_path.data[slash - 1] != '/') slash--;
        String merged = string_printf(a, STR_FMT STR_FMT, STR_ARG(string_slice(base_path, 0, slash)),
                                      STR_ARG(ref_path));
        path = net_remove_dot_segments(a, merged);
    }
    Url host_only = {base->host, base->port, {}};
    String text = string_printf(a, STR_FMT STR_FMT STR_FMT, STR_ARG(url_text(a, &host_only)), STR_ARG(path),
                                STR_ARG(query));
    return net_parse(a, text, true, out, why);
}

// ---------------------------------------------------------------------------
// HTTP

String http_request_text(Arena *a, const Url *url) {
    String host = url->port == 443 ? url->host
                                   : string_printf(a, STR_FMT ":%u", STR_ARG(url->host), (unsigned)url->port);
    return string_printf(a,
                         "GET " STR_FMT " HTTP/1.1\r\n"
                         "Host: " STR_FMT "\r\n"
                         "User-Agent: rig/" STR_FMT "\r\n"
                         "Accept: */*\r\n"
                         "Accept-Encoding: identity\r\n"
                         "Connection: close\r\n"
                         "\r\n",
                         STR_ARG(url->path), STR_ARG(host), STR_ARG(build_stamp().version));
}

// Whether `s` is `lower`, ASCII letters in either case: a header's name, or
// a value HTTP compares so ("chunked", "identity").
static bool http_eq_folded(String s, const char *lower) {
    return (s64)strlen(lower) == s.count && net_starts_with_folded(s, lower);
}

// `s` without the blanks (spaces and tabs) at either end: a header's value,
// or an item of a list in one.
static String http_trim(String s) {
    while (s.count && (s.data[0] == ' ' || s.data[0] == '\t')) s = string_slice(s, 1, s.count - 1);
    while (s.count && (s.data[s.count - 1] == ' ' || s.data[s.count - 1] == '\t')) s.count--;
    return s;
}

// How reading a line of an answer went.
enum Http_Line {
    HTTP_LINE,          // *line is the line
    HTTP_LINE_ENDLESS,  // no line break before `end`, which is before the answer's end
    HTTP_LINE_SHORT,    // no line break before the answer ends
};

// The line of `raw` at *at, before `end`, into *line without its line
// break, a CRLF or a bare LF, and *at moved past it.
static Http_Line http_read_line(String raw, s64 *at, s64 end, String *line) {
    s64 i = *at;
    while (i < end && raw.data[i] != '\n') i++;
    if (i == end) return end < raw.count ? HTTP_LINE_ENDLESS : HTTP_LINE_SHORT;
    s64 n = i - *at;
    if (n > 0 && raw.data[i - 1] == '\r') n--;
    *line = string_slice(raw, *at, n);
    *at = i + 1;
    return HTTP_LINE;
}

// Whether `c` may be in a header's name: RFC 9110's tchar.
static bool http_name_byte(u8 c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
    return c != 0 && strchr("!#$%&'*+-.^_`|~", c) != nullptr;
}

// The three-digit status of `line`, an answer's status line, `HTTP/1.x
// NNN`, then a space and a reason phrase or nothing; 0 when it isn't one.
// The status is 100 to 599, the classes HTTP defines.
static s32 http_status(String line) {
    if (line.count < 12 || !net_starts_with(line, "HTTP/1.") || !(line.data[7] >= '0' && line.data[7] <= '9') ||
        line.data[8] != ' ') {
        return 0;
    }
    s32 status = 0;
    for (s64 i = 9; i < 12; i++) {
        u8 c = line.data[i];
        if (!(c >= '0' && c <= '9')) return 0;
        status = status * 10 + (c - '0');
    }
    if (line.count > 12 && line.data[12] != ' ') return 0;
    return status >= 100 && status <= 599 ? status : 0;
}

// How a chunked body went (http_chunks).
enum Http_Chunks {
    HTTP_CHUNKS,          // the body is whole
    HTTP_CHUNKS_SHORT,    // a chunk past the data, or no last chunk
    HTTP_CHUNKS_BIG,      // more than the limit, by a chunk's size whether its data came or not
    HTTP_CHUNKS_NOT_HEX,  // a chunk's size isn't hex; *bad is its line
    HTTP_CHUNKS_UNENDED,  // a chunk's data isn't followed by a line break
};

// The size of a chunk from its size line `line` (RFC 9112 section 7.1):
// hex digits, then nothing but blanks or an extension after a ';',
// skipped. False when it isn't one. A size stops growing once it's past
// HTTP_TOO_BIG / 16, more than any answer held, so `ffffffffffffffff`
// can't overflow: it's past the limit, or the data.
static bool http_chunk_size(String line, u64 *size) {
    *size = 0;
    s64 digits = 0;
    while (digits < line.count && url_hex_digit(line.data[digits]) >= 0) {
        if (*size <= HTTP_TOO_BIG / 16) *size = *size * 16 + (u64)url_hex_digit(line.data[digits]);
        digits++;
    }
    String after = http_trim(string_slice(line, digits, line.count - digits));
    return digits > 0 && (after.count == 0 || after.data[0] == ';');
}

// Reads the chunked body of `raw` at `at` (RFC 9112 section 7.1): each
// chunk's size (http_chunk_size), its data and a line break, then the last
// chunk, of size 0, and the trailers, skipped, up to a blank line. *total
// is the body's size; when `out` isn't null, the data is copied into it
// too, so a first call can size the body and a second fill it.
static Http_Chunks http_chunks(String raw, s64 at, u64 limit, u8 *out, u64 *total, String *bad) {
    *total = 0;
    for (;;) {
        String line = {};
        if (http_read_line(raw, &at, raw.count, &line) != HTTP_LINE) return HTTP_CHUNKS_SHORT;
        u64 size = 0;
        if (!http_chunk_size(line, &size)) {
            *bad = line;
            return HTTP_CHUNKS_NOT_HEX;
        }
        if (size == 0) break;
        if (*total + size > limit) return HTTP_CHUNKS_BIG;
        if (size > (u64)(raw.count - at)) return HTTP_CHUNKS_SHORT;
        if (out) memcpy(out + *total, raw.data + at, (size_t)size);
        *total += size;
        at += (s64)size;
        // The line break after the data.
        String rest = {};
        Http_Line ended = http_read_line(raw, &at, raw.count, &rest);
        if (ended != HTTP_LINE) return HTTP_CHUNKS_SHORT;
        if (rest.count) return HTTP_CHUNKS_UNENDED;
    }
    // The trailers, to the blank line that ends the body.
    for (;;) {
        String line = {};
        if (http_read_line(raw, &at, raw.count, &line) != HTTP_LINE) return HTTP_CHUNKS_SHORT;
        if (!line.count) return HTTP_CHUNKS;
    }
}

// The reason an answer gives that ends before its framing says it does:
// http_read_answer tells it from the others, and it's NET_CUT_SHORT's, as
// Windows' transport says it.
static const char http_cut_short[] = "the answer was cut short";

// `HOST's answer isn't HTTP rig reads: WHY`, in the arena: the reason for
// every answer rig refuses to read, http_parse_response's and the
// transports'.
static String http_unread(Arena *a, String host, String why) {
    return string_printf(a, STR_FMT "'s answer isn't HTTP rig reads: " STR_FMT, STR_ARG(host), STR_ARG(why));
}

// Why headers past HTTP_MAX_HEADER_BYTES aren't read, in the arena: `its
// headers are longer than 64 KiB`.
static String http_headers_too_long(Arena *a) {
    return string_printf(a, "its headers are longer than " STR_FMT,
                         STR_ARG(archive_size_text(a, (u64)HTTP_MAX_HEADER_BYTES)));
}

String http_too_big(Arena *a, u64 limit) {
    return string_printf(a, "it's larger than " STR_FMT ", which rig doesn't fetch",
                         STR_ARG(archive_size_text(a, limit)));
}

// Where an answer's body ends, as its status and headers say (RFC 9112
// section 6.3), for http_read_answer to stop reading there.
enum Http_Body_End {
    HTTP_END_HEADERS,  // no body: a 204 or a 304
    HTTP_END_LENGTH,   // Content-Length's bytes after the headers
    HTTP_END_CHUNKS,   // past the last chunk and the trailers' blank line
    HTTP_END_CLOSE,    // neither: the bytes to the connection's close
};
struct Http_Framing {
    bool known;          // the answer's headers have ended, so the rest is known
    Http_Body_End end;   // where its body ends
    s64 body;            // where its body starts, after its headers
    u64 length;          // HTTP_END_LENGTH's Content-Length
    s64 next;            // unknown: where the answer whose headers haven't ended starts
};

// The values of the Transfer-Encoding lines among the headers at `at` in
// `raw`, read already to their blank line, joined as one list, as HTTP
// joins a header's lines, in the arena. Made only for the message that
// refuses them, and on the heap until it's whole, so a server's many lines
// cost their bytes once.
static String http_transfer_encodings(Arena *a, String raw, s64 at) {
    Array<u8> list = {};
    bool first = true;
    String line = {};
    while (http_read_line(raw, &at, raw.count, &line) == HTTP_LINE && line.count) {
        s64 colon = 0;
        while (colon < line.count && line.data[colon] != ':') colon++;
        if (!http_eq_folded(string_slice(line, 0, colon), "transfer-encoding")) continue;
        if (!first) {
            array_add(&list, (u8)',');
            array_add(&list, (u8)' ');
        }
        first = false;
        String value = http_trim(string_slice(line, colon + 1, line.count - colon - 1));
        for (s64 i = 0; i < value.count; i++) array_add(&list, value.data[i]);
    }
    String joined = string_copy(a, {list.data, list.count});
    array_free(&list);
    return joined;
}

// http_parse_response, its answers' status lines read from `from` (0, or
// where http_read_answer's last parse found an answer's headers unended,
// past the 1xx answers before it, which it needn't read again), telling
// *framing too, when it isn't null: known once the answer's headers have
// ended and were read, whether its body has come or not, so a parse that
// fails with `the answer was cut short` may know it; else where to parse
// from next. Until the answer's headers have ended, it allocates nothing
// in the arena but to say why it refuses one, so parsing an answer as it
// comes costs no memory.
//
// http_status_lines_read counts the status lines it reads, in all. Only
// the unit tests, which see net.cpp's statics, read it, to check that
// http_read_answer doesn't parse an answer again with each read that
// brings more of it. Rig reads answers on one thread.
static s64 http_status_lines_read = 0;
static bool http_parse(Arena *a, String host, String raw, s64 from, u64 limit, Http_Response *response, String *why,
                       Http_Framing *framing) {
    *response = {};
    if (framing) *framing = {};
    // The status line and headers end within HTTP_MAX_HEADER_BYTES.
    s64 head_end = raw.count < HTTP_MAX_HEADER_BYTES ? raw.count : HTTP_MAX_HEADER_BYTES;
    String fault = {};  // why the answer isn't HTTP rig reads
    String cut_short = str(http_cut_short);
    s64 at = from;
    s64 headers = 0;  // where the answer's headers start, after its status line
    // Whether the answer has Transfer-Encoding lines, and whether they're
    // one, which is `chunked`: their list, joined, is that alone.
    bool has_transfer_encoding = false;
    bool chunked = false;
    String length_text = {};  // the first Content-Length, as written
    u64 length = 0;
    bool has_length = false;
    for (;;) {
        // An answer: its status line, then its headers to a blank line.
        if (framing) framing->next = at;
        String line = {};
        Http_Line read = http_read_line(raw, &at, head_end, &line);
        if (read == HTTP_LINE_SHORT) {
            *why = cut_short;
            return false;
        }
        if (read == HTTP_LINE_ENDLESS) {
            fault = http_headers_too_long(a);
            break;
        }
        http_status_lines_read++;
        response->status = http_status(line);
        if (!response->status) {
            fault = string_printf(a, "its status line is '" STR_FMT "'", STR_ARG(http_shown(a, line)));
            break;
        }
        // A 1xx answer's headers are none of the answer's.
        headers = at;
        response->location = response->content_encoding = response->retry_after = {};
        length_text = {};
        has_transfer_encoding = chunked = has_length = false;
        length = 0;
        for (;;) {
            read = http_read_line(raw, &at, head_end, &line);
            if (read != HTTP_LINE) break;
            if (!line.count) break;
            if (line.data[0] == ' ' || line.data[0] == '\t') {
                fault = str("it folds a header onto a second line");
                break;
            }
            s64 colon = 0;
            while (colon < line.count && http_name_byte(line.data[colon])) colon++;
            if (colon == 0 || colon == line.count || line.data[colon] != ':') {
                fault = string_printf(a, "its header line '" STR_FMT "' has no ':' after a name",
                                      STR_ARG(http_shown(a, line)));
                break;
            }
            String name = string_slice(line, 0, colon);
            String value = http_trim(string_slice(line, colon + 1, line.count - colon - 1));
            if (http_eq_folded(name, "location")) {
                if (!response->location.data) response->location = value;
            } else if (http_eq_folded(name, "content-encoding")) {
                if (!response->content_encoding.data) response->content_encoding = value;
            } else if (http_eq_folded(name, "retry-after")) {
                if (!response->retry_after.data) response->retry_after = value;
            } else if (http_eq_folded(name, "transfer-encoding")) {
                // Its lines are one list, as HTTP joins a header's lines:
                // two or more of them are never `chunked` alone.
                chunked = !has_transfer_encoding && http_eq_folded(value, "chunked");
                has_transfer_encoding = true;
            } else if (http_eq_folded(name, "content-length")) {
                // A list of the same number is that number (RFC 9110
                // section 8.6); two numbers are refused, since which one
                // ends the body is what smuggling plays on.
                s64 start = 0;
                while (!fault.count && start <= value.count) {
                    s64 comma = start;
                    while (comma < value.count && value.data[comma] != ',') comma++;
                    String item = http_trim(string_slice(value, start, comma - start));
                    start = comma + 1;
                    u64 number = 0;
                    bool digits = item.count > 0;
                    for (s64 i = 0; digits && i < item.count; i++) {
                        u8 c = item.data[i];
                        digits = c >= '0' && c <= '9';
                        if (number < HTTP_TOO_BIG) number = number * 10 + (u64)(c - '0');
                    }
                    if (!digits) {
                        fault = string_printf(a, "its Content-Length '" STR_FMT "' isn't a number",
                                              STR_ARG(http_shown(a, item)));
                    } else if (has_length && number != length) {
                        fault = string_printf(a, "it has two Content-Lengths, " STR_FMT " and " STR_FMT,
                                              STR_ARG(http_shown(a, length_text)), STR_ARG(http_shown(a, item)));
                    } else if (!has_length) {
                        length = number;
                        length_text = item;
                        has_length = true;
                    }
                }
            }
            if (fault.count) break;
        }
        if (fault.count) break;
        if (read == HTTP_LINE_SHORT) {
            *why = cut_short;
            return false;
        }
        if (read == HTTP_LINE_ENDLESS) {
            fault = http_headers_too_long(a);
            break;
        }
        if (response->status >= 200) break;
    }
    if (fault.count) {
        *why = http_unread(a, host, fault);
        return false;
    }
    // A 204 or a 304 ends at its headers, whatever they say (RFC 9112
    // section 6.3): a 304's Content-Length is the length of what it didn't
    // send.
    bool bodiless = response->status == 204 || response->status == 304;
    if (framing) {
        framing->known = true;
        framing->body = at;
        framing->end = bodiless                ? HTTP_END_HEADERS
                       : has_transfer_encoding ? HTTP_END_CHUNKS
                       : has_length            ? HTTP_END_LENGTH
                                               : HTTP_END_CLOSE;
        framing->length = length;
    }
    if (bodiless) return true;

    // The body.
    if (has_transfer_encoding) {
        // Only chunked, which wins over a Content-Length (RFC 9112
        // section 6.3): another coding would need its own reader, and
        // rig asks for none.
        if (!chunked) {
            String list = http_transfer_encodings(a, raw, headers);
            *why = http_unread(a, host,
                               string_printf(a, "its Transfer-Encoding is '" STR_FMT "', and rig reads only chunked",
                                             STR_ARG(http_shown(a, list))));
            return false;
        }
        u64 total = 0;
        String bad = {};
        Http_Chunks chunks = http_chunks(raw, at, limit, nullptr, &total, &bad);
        if (chunks == HTTP_CHUNKS) {
            // Sized by the first reading, filled by the second, so the
            // body is held once, not grown and copied.
            if (total) {
                u8 *body = arena_new_array<u8>(a, (s64)total);
                http_chunks(raw, at, limit, body, &total, &bad);
                response->body = {body, (s64)total};
            }
            return true;
        }
        if (chunks == HTTP_CHUNKS_SHORT) *why = cut_short;
        if (chunks == HTTP_CHUNKS_BIG) *why = http_too_big(a, limit);
        if (chunks == HTTP_CHUNKS_NOT_HEX) {
            *why = http_unread(a, host,
                               string_printf(a, "its chunk size '" STR_FMT "' isn't hex", STR_ARG(http_shown(a, bad))));
        }
        if (chunks == HTTP_CHUNKS_UNENDED) *why = http_unread(a, host, str("a chunk doesn't end where its size says"));
        return false;
    }
    u64 left = (u64)(raw.count - at);
    if (has_length) {
        if (length > limit) {
            *why = http_too_big(a, limit);
            return false;
        }
        if (left < length) {
            *why = cut_short;
            return false;
        }
        response->body = string_slice(raw, at, (s64)length);
        return true;
    }
    // Neither: the bytes to the close, where a cut is the archive's to
    // find, by its own CRC-32 and size.
    if (left > limit) {
        *why = http_too_big(a, limit);
        return false;
    }
    response->body = string_slice(raw, at, (s64)left);
    return true;
}

bool http_parse_response(Arena *a, String host, String raw, u64 limit, Http_Response *response, String *why) {
    return http_parse(a, host, raw, 0, limit, response, why, nullptr);
}

String http_status_reason(Arena *a, s32 status, String retry_after) {
    if (status == 403) {
        return str("HTTP 403 (forbidden); the host may be limiting how often it's asked, so try again later");
    }
    if (status == 429) {
        bool seconds = retry_after.count > 0 && retry_after.count <= 9;
        u32 n = 0;
        for (s64 i = 0; seconds && i < retry_after.count; i++) {
            u8 c = retry_after.data[i];
            seconds = c >= '0' && c <= '9';
            n = n * 10 + (u32)(c - '0');
        }
        if (!seconds) return str("HTTP 429 (too many requests); try again later");
        return string_printf(a, "HTTP 429 (too many requests); try again later in %u second%s", n, n == 1 ? "" : "s");
    }
    if (status == 404) return str("HTTP 404 (not found)");
    if (status >= 500 && status <= 599) {
        const char *phrase = status == 500   ? " (internal server error)"
                             : status == 502 ? " (bad gateway)"
                             : status == 503 ? " (service unavailable)"
                             : status == 504 ? " (gateway timeout)"
                                             : "";
        return string_printf(a, "HTTP %d%s; the host failed, so try again later", status, phrase);
    }
    return string_printf(a, "HTTP %d", status);
}

// ---------------------------------------------------------------------------
// https_get and the gate

// Whether net_permit was called: by rig get or rig fetch, the only callers.
static bool net_permitted = false;
bool net_assert_permitted = true;
s64 net_read_milliseconds = NET_READ_SECONDS * 1000;

void net_permit() {
    net_permitted = true;
}

Net_Result https_get(Arena *a, String url, u64 limit, Net_Get_Once get_once) {
    Net_Result result = {};
    if (!net_permitted) {
        // A bug in rig, which only the unit tests' refusal test sees past.
        RIG_ASSERT(net_permitted || !net_assert_permitted);
        result.why = str("rig opens network connections only for rig get and rig fetch");
        return result;
    }
    Url asked = {};
    if (!url_parse(a, url, &asked, &result.why)) return result;
    s64 redirects = 0;
    for (;;) {
        Http_Response response = {};
        Net_Failure failure = {};
        result.last_url = url_text(a, &asked);
        if (!get_once(a, &asked, limit, &response, &failure)) {
            // No status came from last_url, so an earlier one's isn't kept.
            result.status = 0;
            result.why = failure.reason;
            return result;
        }
        s32 status = response.status;
        result.status = status;
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            if (redirects == NET_MAX_REDIRECTS) {
                result.why = string_printf(a, "more than %lld redirects", (long long)NET_MAX_REDIRECTS);
                return result;
            }
            if (!response.location.count) {
                result.why = string_printf(a, "a redirect (HTTP %d) with no Location", status);
                return result;
            }
            Url next = {};
            if (!url_resolve(a, &asked, response.location, &next, &result.why)) return result;
            asked = next;
            redirects++;
            continue;
        }
        if (status != 200) {
            result.why = http_status_reason(a, status, response.retry_after);
            return result;
        }
        if (response.content_encoding.count && !http_eq_folded(response.content_encoding, "identity")) {
            result.why = string_printf(a, STR_FMT " sent it encoded as '" STR_FMT "', which rig doesn't read",
                                       STR_ARG(asked.host), STR_ARG(http_shown(a, response.content_encoding)));
            return result;
        }
        // The transport keeps to the limit; this is so a transport that
        // didn't can't hand on more.
        if ((u64)response.body.count > limit) {
            result.why = http_too_big(a, limit);
            return result;
        }
        result.ok = true;
        result.body = response.body;
        return result;
    }
}

// ---------------------------------------------------------------------------
// What the transports share

Net_Failure net_failure(Arena *a, Net_Fault fault, String host) {
    switch (fault) {
    case NET_NAME_NOT_FOUND:
        return {NET_NO_CONNECTION, string_printf(a, STR_FMT "'s name wasn't found", STR_ARG(host))};
    case NET_REFUSED:
        return {NET_NO_CONNECTION, string_printf(a, STR_FMT " refused the connection", STR_ARG(host))};
    case NET_CONNECT_TIMEOUT:
        return {NET_NO_CONNECTION, string_printf(a, STR_FMT " didn't answer in %lld seconds", STR_ARG(host),
                                                 (long long)NET_CONNECT_SECONDS)};
    case NET_READ_TIMEOUT:
        return {NET_NO_CONNECTION, string_printf(a, STR_FMT " stopped sending for %lld seconds", STR_ARG(host),
                                                 (long long)NET_READ_SECONDS)};
    case NET_LOST:
        return {NET_NO_CONNECTION, string_printf(a, "the connection to " STR_FMT " was lost", STR_ARG(host))};
    case NET_NO_ROUTE:
        return {NET_NO_CONNECTION, string_printf(a, "there's no network route to " STR_FMT, STR_ARG(host))};
    case NET_CERTIFICATE_UNTRUSTED:
        return {NET_TLS, string_printf(a,
                                       "a TLS failure: " STR_FMT "'s certificate isn't signed by an authority this "
                                       "system trusts",
                                       STR_ARG(host))};
    case NET_CERTIFICATE_NAME:
        return {NET_TLS, string_printf(a, "a TLS failure: " STR_FMT "'s certificate is for another name", STR_ARG(host))};
    case NET_CERTIFICATE_DATE:
        return {NET_TLS, string_printf(a, "a TLS failure: " STR_FMT "'s certificate has expired or isn't valid yet",
                                       STR_ARG(host))};
    case NET_HANDSHAKE:
        return {NET_TLS, string_printf(a, "a TLS failure: the handshake with " STR_FMT " failed", STR_ARG(host))};
    case NET_HEADERS_TOO_LONG: return {NET_ANSWER, http_unread(a, host, http_headers_too_long(a))};
    case NET_UNREADABLE: return {NET_ANSWER, http_unread(a, host, str("WinHTTP couldn't read it"))};
    case NET_CUT_SHORT:
        return {NET_ANSWER, str(http_cut_short)};
    }
    RIG_ASSERT(false);
    return {};
}

Array<String> ca_bundle_candidates(String ssl_cert_file) {
    Array<String> candidates = {};
    if (ssl_cert_file.count) {
        array_add(&candidates, ssl_cert_file);
        return candidates;
    }
#ifdef __APPLE__
    // The file macOS keeps from its keychain's root certificates.
    const char *defaults[] = {"/etc/ssl/cert.pem"};
#else
    const char *defaults[] = {
        "/etc/ssl/certs/ca-certificates.crt",                 // Debian, Ubuntu
        "/etc/pki/tls/certs/ca-bundle.crt",                   // Fedora
        "/etc/ssl/ca-bundle.pem",                             // openSUSE
        "/etc/pki/tls/cacert.pem",                            // OpenELEC
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",  // CentOS, RHEL 7
        "/etc/ssl/cert.pem",                                  // Alpine
        "/etc/ssl/certs",                                     // a directory of them, a file each
    };
#endif
    for (const char *path : defaults) array_add(&candidates, str(path));
    return candidates;
}

Net_Failure ca_bundle_failure(Arena *a, String host, String ssl_cert_file) {
    if (ssl_cert_file.count) {
        return {NET_TLS, string_printf(a,
                                       "a TLS failure: SSL_CERT_FILE names '" STR_FMT "', which holds no certificate "
                                       "rig can read",
                                       STR_ARG(url_shown(a, ssl_cert_file)))};
    }
    Array<String> candidates = ca_bundle_candidates({});
    String looked = string_list(a, candidates, " and ");
    array_free(&candidates);
#ifdef __APPLE__
    const char *remedy = "set SSL_CERT_FILE";  // the file is the system's: there's no package to install
#else
    const char *remedy = "install ca-certificates, or set SSL_CERT_FILE";
#endif
    return {NET_TLS, string_printf(a,
                                   "a TLS failure: there are no CA certificates to check " STR_FMT "'s with; rig "
                                   "looked in " STR_FMT " (%s)",
                                   STR_ARG(host), STR_ARG(looked), remedy)};
}

void net_make_room(Array<u8> *bytes, u64 most) {
    if (bytes->count < bytes->capacity) return;
    u64 room = (u64)(bytes->capacity - ARENA_ADOPT_ROOM) * 2;
    if (room < (u64)HTTP_MAX_HEADER_BYTES) room = HTTP_MAX_HEADER_BYTES;
    if (room > most) room = most + 1;
    array_reserve(bytes, ARENA_ADOPT_ROOM + (s64)room);
}

// What comes next in a chunked body (Http_Chunks_Seen).
enum Http_Chunk_Part {
    HTTP_PART_SIZE,      // a chunk's size line
    HTTP_PART_DATA,      // a chunk's data
    HTTP_PART_DATA_END,  // the line break after a chunk's data
    HTTP_PART_TRAILER,   // a trailer, or the blank line that ends the body
};

// http_read_answer's progress through a chunked body as it comes
// (http_chunks_ended), so each byte is looked at once, however many reads
// bring it.
struct Http_Chunks_Seen {
    Http_Chunk_Part next;  // what comes at `at`
    s64 at;                // where it starts
    s64 looked;            // how far a line break has been looked for: `at` or past it
    u64 size;              // HTTP_PART_DATA's: the chunk's size
    u64 total;             // the sizes of the chunks before it
};

// Whether the chunked body of `raw`, an answer read so far, has ended or
// gone wrong, by the same rules as http_chunks: past the last chunk and the
// trailers' blank line, or at a size line that isn't one, or that takes
// the body past `limit`, or a chunk's data followed by more than a line
// break. http_read_answer then reads no more, and http_parse_response says
// which. False while more is to come.
static bool http_chunks_ended(String raw, u64 limit, Http_Chunks_Seen *seen) {
    for (;;) {
        if (seen->next == HTTP_PART_DATA) {
            if (seen->size > (u64)(raw.count - seen->at)) return false;
            seen->at = seen->looked = seen->at + (s64)seen->size;
            seen->total += seen->size;
            seen->next = HTTP_PART_DATA_END;
        }
        // The next line, its line break looked for from where the last look
        // stopped.
        s64 i = seen->looked;
        while (i < raw.count && raw.data[i] != '\n') i++;
        seen->looked = i;
        if (i == raw.count) return false;
        String line = string_slice(raw, seen->at, i - seen->at);
        if (line.count && line.data[line.count - 1] == '\r') line.count--;
        seen->at = seen->looked = i + 1;
        if (seen->next == HTTP_PART_DATA_END) {
            if (line.count) return true;
            seen->next = HTTP_PART_SIZE;
        } else if (seen->next == HTTP_PART_TRAILER) {
            if (!line.count) return true;
        } else {
            if (!http_chunk_size(line, &seen->size) || seen->size > limit - seen->total) return true;
            seen->next = seen->size ? HTTP_PART_DATA : HTTP_PART_TRAILER;
        }
    }
}

bool http_read_answer(Arena *a, String host, u64 limit, Net_Read read, void *context, Http_Response *response,
                      Net_Failure *failure) {
    *response = {};
    *failure = {};
    // The most it holds: the body's limit, an eighth more for the framing
    // of a chunked body of that size (a chunk of a few bytes has as many
    // more of size and line breaks: GitHub's are 8 KiB or more), and the
    // headers. A limit too large to matter is held to HTTP_TOO_BIG, so the
    // sum can't overflow.
    u64 body_most = limit < HTTP_TOO_BIG ? limit : HTTP_TOO_BIG;
    u64 most = body_most + body_most / 8 + (u64)HTTP_MAX_HEADER_BYTES;
    // Read into an array on the heap, which grows as the answer does (each
    // growth reallocates it, as any array's does), room left at its start
    // for arena_adopt to hand it to the arena whole, without a copy: so a
    // body of Content-Length's bytes, a slice of it, is held once when the
    // read is done. A chunked body is copied once, out of its framing, into
    // an array of its own (http_parse_response).
    Array<u8> raw = {};
    for (s64 i = 0; i < ARENA_ADOPT_ROOM; i++) array_add(&raw, (u8)0);
    Http_Framing framing = {};
    Http_Chunks_Seen chunks = {};
    // Until the headers have ended, where the line being looked at starts
    // and how far its line break has been looked for: each byte is looked
    // at once, however many reads bring it.
    s64 line = 0, looked = 0;
    for (;;) {
        net_make_room(&raw, most);
        s64 got = read(context, raw.data + raw.count, raw.capacity - raw.count, failure);
        if (got < 0) {
            array_free(&raw);
            return false;
        }
        if (got == 0) break;
        raw.count += got;
        u64 held = (u64)(raw.count - ARENA_ADOPT_ROOM);
        if (held > most) {
            *failure = {NET_ANSWER, http_too_big(a, limit)};
            array_free(&raw);
            return false;
        }
        String held_text = {raw.data + ARENA_ADOPT_ROOM, (s64)held};
        bool blank_line = false;
        for (; !framing.known && looked < held_text.count; looked++) {
            if (held_text.data[looked] != '\n') continue;
            s64 n = looked - line;
            blank_line = blank_line || n == 0 || (n == 1 && held_text.data[line] == '\r');
            line = looked + 1;
        }
        if (!framing.known && (blank_line || held > (u64)HTTP_MAX_HEADER_BYTES)) {
            // What it holds is parsed when a blank line has come, which may
            // end the headers, and once it's past 64 KiB, where they must
            // have ended: an answer refused on what it holds is refused
            // then, whatever more would come. Only `cut short` waits for the
            // rest. A parse that ends at a 1xx answer's blank line says
            // where the next answer starts, and the next parse starts
            // there, so each answer's bytes are parsed once.
            Http_Response so_far = {};
            String why = {};
            if (!http_parse(a, host, held_text, framing.next, limit, &so_far, &why, &framing) &&
                !string_eq(why, str(http_cut_short))) {
                *failure = {NET_ANSWER, why};
                array_free(&raw);
                return false;
            }
            chunks = {HTTP_PART_SIZE, framing.body, framing.body, 0, 0};
        }
        // Once the headers say where the answer ends, it ends there, and
        // nothing more is read: a server needn't close the connection after
        // it, as one asked to (Connection: close) should. A body with
        // neither Content-Length nor chunking runs to the close.
        bool ended = framing.known && (framing.end == HTTP_END_HEADERS ||
                                       (framing.end == HTTP_END_LENGTH &&
                                        held - (u64)framing.body >= framing.length) ||
                                       (framing.end == HTTP_END_CHUNKS &&
                                        http_chunks_ended(held_text, limit, &chunks)));
        if (ended) break;
    }
    String answer = arena_adopt(a, &raw);
    String why = {};
    if (!http_parse_response(a, host, answer, limit, response, &why)) {
        *failure = {NET_ANSWER, why};
        return false;
    }
    return true;
}
