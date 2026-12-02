// net.cpp: rig's network code that is the same on both hosts (see net.h):
// the https:// URLs it fetches from.

#include "net.h"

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
// as '%' and two upper-case hex digits, as a URL escapes it, so the message
// stays one line, and a server's Location can't move the cursor of the
// terminal it's shown in.
static String net_shown(Arena *a, String text) {
    Array<u8> out = {};
    for (s64 i = 0; i < text.count; i++) {
        u8 c = text.data[i];
        if (c < 0x20 || c == 0x7f) {
            const char *hex = "0123456789ABCDEF";
            array_add(&out, (u8)'%');
            array_add(&out, (u8)hex[c >> 4]);
            array_add(&out, (u8)hex[c & 15]);
        } else {
            array_add(&out, c);
        }
    }
    String shown = string_copy(a, {out.data, out.count});
    array_free(&out);
    return shown;
}

// Whether `c` is a hex digit, of either case: a '%' escape's.
static bool net_is_hex(u8 c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// Whether `c` may be in a URL's path or query as it is (RFC 3986's pchar,
// '/' and '?'): letters, digits, "-._~", "!$&'()*+,;=", ':', '@', '/' and
// '?', and '%', which starts an escape.
static bool net_path_byte(u8 c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
    return c != 0 && strchr("-._~!$&'()*+,;=:@/?%", c) != nullptr;
}

bool url_parse(Arena *a, String text, Url *url, String *why) {
    *url = {};
    String shown = net_shown(a, text);
    if (!net_starts_with_folded(text, "https://")) {
        *why = string_printf(a, "'" STR_FMT "' isn't an https:// URL; rig fetches only over HTTPS", STR_ARG(shown));
        return false;
    }
    // The authority, up to the path, the query or the fragment.
    s64 start = 8, end = 8;
    while (end < text.count && text.data[end] != '/' && text.data[end] != '?' && text.data[end] != '#') end++;
    String authority = string_slice(text, start, end - start);
    for (s64 i = 0; i < authority.count; i++) {
        if (authority.data[i] == '@') {
            *why = string_printf(a, "'" STR_FMT "' holds a user name; rig fetches only public repositories",
                                 STR_ARG(shown));
            return false;
        }
    }
    if (authority.count && authority.data[0] == '[') {
        *why = string_printf(a,
                             "'" STR_FMT "' has an IPv6 address for its host; rig takes a host's name or an IPv4 "
                             "address",
                             STR_ARG(shown));
        return false;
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
            *why = string_printf(a, "'" STR_FMT "' has a port that isn't 1 to 65535", STR_ARG(shown));
            return false;
        }
        url->port = (u16)port;
    }
    if (host.count == 0) {
        *why = string_printf(a, "'" STR_FMT "' names no host", STR_ARG(shown));
        return false;
    }
    // The host, in lower case: names are compared so (github.com is
    // GitHub.com), and a known host is told by its name.
    u8 *lower = arena_new_array<u8>(a, host.count);
    for (s64 i = 0; i < host.count; i++) {
        u8 c = host.data[i];
        bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!letter && !(c >= '0' && c <= '9') && c != '-' && c != '.') {
            *why = string_printf(a, "'" STR_FMT "' has a host that isn't ASCII letters, digits, '-' and '.'",
                                 STR_ARG(shown));
            return false;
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
        bool escape = c == '%' && i + 2 < rest.count && net_is_hex(rest.data[i + 1]) && net_is_hex(rest.data[i + 2]);
        if (net_path_byte(c) && (c != '%' || escape)) {
            array_add(&path, c);
        } else {
            const char *hex = "0123456789ABCDEF";
            array_add(&path, (u8)'%');
            array_add(&path, (u8)hex[c >> 4]);
            array_add(&path, (u8)hex[c & 15]);
        }
    }
    url->path = string_copy(a, {path.data, path.count});
    array_free(&path);
    return true;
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

// url_parse of `text` into *out, then its path, up to its query, without
// its dot segments: a reference with a host of its own, whose path RFC
// 3986 section 5.2.2 takes them out of too.
static bool net_parse_reference(Arena *a, String text, Url *out, String *why) {
    if (!url_parse(a, text, out, why)) return false;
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
                                 STR_ARG(net_shown(a, reference)));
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
    return url_parse(a, text, out, why);
}
