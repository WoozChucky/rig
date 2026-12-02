// net.h: rig's network code (issue #254, spec 10.9): what rig get and rig
// fetch use to download a tag's archive over HTTPS, and nothing else of
// rig's does. This part is the https:// URLs: reading one (url_parse),
// writing one (url_text), showing one in a message (url_shown), and
// following a redirect's Location from one (url_resolve). It's pure, the
// same on both hosts, and opens no connection.

#pragma once

#include "base.h"

// `text`, a URL, as a message shows it, in the arena: each control byte
// (and DEL) as '%' and two upper-case hex digits, as a URL escapes it, so
// the message stays one line, and a URL from a lock line or a server's
// Location can't move the cursor of the terminal it's shown in.
String url_shown(Arena *a, String text);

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
// when the URL it names isn't one rig fetches.
bool url_resolve(Arena *a, const Url *base, String reference, Url *out, String *why);
