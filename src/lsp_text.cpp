// lsp_text.cpp: positions, documents and URIs (see lsp_text.h).

#include "lsp_text.h"

// ---------------------------------------------------------------------------
// Positions
//
// Each conversion walks the text from its start, line by line and then
// character by character: a few microseconds for a source file, and the
// server makes a handful per message, so nothing is kept between calls
// that an edit would have to keep right.

// Where the first line's characters start: after a UTF-8 byte-order mark,
// for Rig's lines and for the editor's in a text read from the disk
// (`mark`); 0 for the editor's in a text it sent, where EF BB BF is
// U+FEFF, a character like any.
static s64 lsp_first_line_start(String text, bool mark = true) {
    bool there = mark && text.count >= 3 && text.data[0] == 0xEF && text.data[1] == 0xBB && text.data[2] == 0xBF;
    return there ? 3 : 0;
}

// The end of the editor's line that starts at `start`: its first \r or \n,
// or the text's end when it is the last line.
static s64 lsp_line_end(String text, s64 start) {
    s64 at = start;
    while (at < text.count && text.data[at] != '\n' && text.data[at] != '\r') at++;
    return at;
}

// The start of the editor's line after the one that ends at `end`, which
// is a \r or a \n (lsp_line_end's, not the text's end): past its \r\n, \n
// or \r.
static s64 lsp_next_line(String text, s64 end) {
    if (text.data[end] == '\r' && end + 1 < text.count && text.data[end + 1] == '\n') return end + 2;
    return end + 1;
}

// The bytes of the character at `at`, with its units in `e` in *units: in
// UTF-8 its bytes, in UTF-16 one unit, or two for a character past U+FFFF
// (four bytes in UTF-8, a surrogate pair in UTF-16). A byte that isn't part
// of valid UTF-8 is a character of one byte and one unit. A line's \r or \n
// is never inside a character: every byte of a multi-byte one is 0x80 or
// above.
static s64 lsp_character_bytes(String text, s64 at, Lsp_Encoding e, s64 *units) {
    int n = utf8_length(text, at);
    if (n == 0) {
        *units = 1;
        return 1;
    }
    *units = e == LSP_UTF8 ? n : (n == 4 ? 2 : 1);
    return n;
}

s64 lsp_offset(String text, Lsp_Position p, Lsp_Encoding e, bool from_disk) {
    s64 start = lsp_first_line_start(text, from_disk);
    for (s64 line = 0; line < p.line; line++) {
        s64 end = lsp_line_end(text, start);
        if (end == text.count) return text.count;  // no line p.line: the text's end
        start = lsp_next_line(text, end);
    }
    // Characters while they end at or before p.character's units: one that
    // would go past them holds the position, which is its start.
    s64 end = lsp_line_end(text, start);
    s64 at = start;
    s64 units = 0;
    while (at < end) {
        s64 u = 0;
        s64 n = lsp_character_bytes(text, at, e, &u);
        if (units + u > p.character) break;
        units += u;
        at += n;
    }
    return at;
}

// The character, in `e`'s units, of `offset` on the line that starts at
// `start` and ends at `end` (its \r or \n, or the text's end): the units
// of the characters before it, up to the line's end.
static s64 lsp_line_character(String text, s64 start, s64 end, s64 offset, Lsp_Encoding e) {
    s64 character = 0;
    s64 at = start;
    while (at < end) {
        s64 u = 0;
        s64 n = lsp_character_bytes(text, at, e, &u);
        if (at + n > offset) break;  // the offset is at or inside this character
        character += u;
        at += n;
    }
    return character;
}

Lsp_Position lsp_position(String text, s64 offset, Lsp_Encoding e, bool from_disk) {
    if (offset > text.count) offset = text.count;
    Lsp_Position p = {0, 0};
    s64 start = lsp_first_line_start(text, from_disk);
    for (;;) {
        s64 end = lsp_line_end(text, start);
        // The offset is on this line when it comes before the next line's
        // start: inside the line, or inside its \r\n, which is the line's
        // end. One before `start` (inside a byte-order mark, or negative)
        // is the first line's start.
        if (end == text.count || offset < lsp_next_line(text, end)) {
            p.character = lsp_line_character(text, start, end, offset, e);
            return p;
        }
        p.line++;
        start = lsp_next_line(text, end);
    }
}

void lsp_lines_make(Lsp_Lines *lines, String text, bool from_disk) {
    lines->starts.count = 0;
    s64 start = lsp_first_line_start(text, from_disk);
    array_add(&lines->starts, start);
    for (;;) {
        s64 end = lsp_line_end(text, start);
        if (end == text.count) return;
        start = lsp_next_line(text, end);
        array_add(&lines->starts, start);
    }
}

void lsp_lines_free(Lsp_Lines *lines) {
    array_free(&lines->starts);
}

Lsp_Position lsp_lines_position(const Lsp_Lines *lines, String text, s64 offset, Lsp_Encoding e) {
    if (offset > text.count) offset = text.count;
    // The last line that starts at or before the offset; the first for
    // one before its start (inside a byte-order mark, or negative), as
    // lsp_position has it. An offset inside a line's \r\n is before the
    // next line's start, so on the line it ends.
    s64 low = 0, high = lines->starts.count - 1;
    while (low < high) {
        s64 middle = low + (high - low + 1) / 2;
        if (lines->starts.data[middle] <= offset) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    s64 start = lines->starts.data[low];
    return Lsp_Position{low, lsp_line_character(text, start, lsp_line_end(text, start), offset, e)};
}

s64 rig_offset(String text, s32 line, s32 col) {
    // Rig's lines end at \n only: a \r before it is the \r\n's, and any
    // other \r a column of its line.
    s64 start = lsp_first_line_start(text);
    for (s32 l = 1; l < line; l++) {
        s64 lf = start;
        while (lf < text.count && text.data[lf] != '\n') lf++;
        if (lf == text.count) return text.count;  // no such line: the text's end
        start = lf + 1;
    }
    s64 end = start;
    while (end < text.count && text.data[end] != '\n') end++;
    if (end < text.count && end > start && text.data[end - 1] == '\r') end--;  // \r\n: the line ends before it
    s64 at = start + (col < 1 ? 0 : (s64)col - 1);
    return at < end ? at : end;
}

void rig_place(String text, s64 offset, s64 *line, s64 *col) {
    if (offset > text.count) offset = text.count;
    s64 start = lsp_first_line_start(text);
    *line = 1;
    for (s64 i = start; i < offset; i++) {
        if (text.data[i] == '\n') {
            (*line)++;
            start = i + 1;
        }
    }
    *col = offset > start ? offset - start + 1 : 1;
}

// ---------------------------------------------------------------------------
// Documents

// `j` as an editor's position: false unless it is an object whose line and
// character are integers.
static bool lsp_position_of(const Json *j, Lsp_Position *p) {
    return json_s64(json_get(j, "line"), &p->line) && json_s64(json_get(j, "character"), &p->character);
}

bool lsp_document_change(Lsp_Document *d, const Json *change, Lsp_Encoding e, String *why) {
    String text = {};
    if (!json_string(json_get(change, "text"), &text)) {
        *why = str("a change needs a string 'text'");
        return false;
    }
    String old = {d->text.data, d->text.count};
    s64 start = 0;
    s64 end = old.count;
    Json *range = json_get(change, "range");
    if (range && range->kind != JSON_NULL) {
        Lsp_Position from = {}, to = {};
        if (!lsp_position_of(json_get(range, "start"), &from) || !lsp_position_of(json_get(range, "end"), &to)) {
            *why = str("a range needs 'start' and 'end' positions");
            return false;
        }
        // The client's text: a U+FEFF at its start is a character of it.
        start = lsp_offset(old, from, e, false);
        end = lsp_offset(old, to, e, false);
        if (end < start) end = start;
    }

    // In place: the bytes after the range move to just after where the new
    // text goes, then the new text is copied in. The text lives in the
    // JSON's arena, never in the document, so the move can't overwrite it.
    s64 tail = old.count - end;
    s64 count = start + text.count + tail;
    array_reserve(&d->text, count);
    if (tail > 0) memmove(d->text.data + start + text.count, d->text.data + end, (size_t)tail);
    if (text.count > 0) memcpy(d->text.data + start, text.data, (size_t)text.count);
    d->text.count = count;
    array_add(&d->edits, Lsp_Edit{start, end, text.count});
    return true;
}

void lsp_document_forget_edits(Lsp_Document *d, s64 before) {
    s64 drop = before - d->edits_from;
    if (drop <= 0) return;
    if (drop > d->edits.count) drop = d->edits.count;
    s64 left = d->edits.count - drop;
    if (left > 0) memmove(d->edits.data, d->edits.data + drop, (size_t)left * sizeof(Lsp_Edit));
    d->edits.count = left;
    d->edits_from += drop;
}

// ---------------------------------------------------------------------------
// Offsets through edits
//
// Both directions are one rule: an edit makes the bytes [s, from_end) of
// one text [s, to_end) of the other, forward [start, end) into [start,
// start + inserted), back the other way. An offset before s stays, one at
// or after from_end moves by to_end - from_end, and one between has no
// answer; a range's start and end differ only at s and from_end
// themselves (lsp_text.h).

// Moves the offset *o through one edit, `end` saying whether it is a
// range's end: false when it falls in the replaced bytes.
static bool lsp_edit_move(s64 *o, bool end, s64 s, s64 from_end, s64 to_end) {
    // At s, a start moves past an insert (from_end is s): text typed at a
    // range's start isn't the range's. An end at s stays, before anything
    // there. A start at from_end moves; an end at from_end, when the edit
    // replaced bytes, falls in them.
    bool stays = end ? *o <= s : *o < s;
    bool moves = end ? *o > from_end : *o >= from_end;
    if (stays) return true;
    if (!moves) return false;
    *o += to_end - from_end;
    return true;
}

// Moves [*start, *end] through one edit; an empty range moves as its start.
static bool lsp_edit_move_range(s64 *start, s64 *end, s64 s, s64 from_end, s64 to_end) {
    if (*start == *end) {
        if (!lsp_edit_move(start, false, s, from_end, to_end)) return false;
        *end = *start;
        return true;
    }
    return lsp_edit_move(start, false, s, from_end, to_end) && lsp_edit_move(end, true, s, from_end, to_end);
}

bool lsp_edits_map(const Lsp_Edit *edits, s64 count, s64 *start, s64 *end) {
    s64 a = *start, b = *end;
    for (s64 i = 0; i < count; i++) {
        const Lsp_Edit &e = edits[i];
        if (!lsp_edit_move_range(&a, &b, e.start, e.end, e.start + e.inserted)) return false;
    }
    *start = a;
    *end = b;
    return true;
}

bool lsp_edits_unmap(const Lsp_Edit *edits, s64 count, s64 *start, s64 *end) {
    s64 a = *start, b = *end;
    for (s64 i = count - 1; i >= 0; i--) {
        const Lsp_Edit &e = edits[i];
        if (!lsp_edit_move_range(&a, &b, e.start, e.start + e.inserted, e.end)) return false;
    }
    *start = a;
    *end = b;
    return true;
}

bool lsp_edits_unmap_end(const Lsp_Edit *edits, s64 count, s64 *offset) {
    s64 o = *offset;
    for (s64 i = count - 1; i >= 0; i--) {
        const Lsp_Edit &e = edits[i];
        if (!lsp_edit_move(&o, true, e.start, e.start + e.inserted, e.end)) return false;
    }
    *offset = o;
    return true;
}

bool lsp_edits_unmap_near(const Lsp_Edit *edits, s64 count, s64 *offset) {
    s64 o = *offset;
    if (o < 0) return false;
    for (s64 i = count - 1; i >= 0; i--) {
        const Lsp_Edit &e = edits[i];
        s64 inserted_end = e.start + e.inserted;
        if (o <= e.start) continue;
        o = o >= inserted_end ? o + e.end - inserted_end : e.start;
    }
    *offset = o;
    return true;
}

// ---------------------------------------------------------------------------
// URIs
//
// Both directions are written for either system's rules (`windows`), as
// path_absolute is, so the unit tests check Windows' URIs on Linux and
// Linux's on Windows; the functions lsp_text.h declares pass the host's.

// Whether `s` is `word`, ASCII letters in either case.
static bool lsp_same_letters(String s, const char *word) {
    s64 n = (s64)strlen(word);
    if (s.count != n) return false;
    for (s64 i = 0; i < n; i++) {
        u8 c = s.data[i];
        u8 w = (u8)word[i];
        if (c >= 'A' && c <= 'Z') c = (u8)(c + ('a' - 'A'));
        if (c != w) return false;
    }
    return true;
}

static bool lsp_is_letter(u8 c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// A hex digit's value, in either case, or -1.
static int lsp_hex_value(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// `s` with its percent-escapes decoded, in the arena: false for an escape
// that isn't % and two hex digits, for a NUL, written or escaped, which no
// path can hold, and for an escaped separator (%2F, and with `windows`
// %5C): it's a byte of a name, which no name of the system can hold, and
// taken as a separator it would make another path of the URI's.
static bool lsp_percent_decode(Arena *a, String s, String *out, bool windows) {
    u8 *bytes = arena_new_array<u8>(a, s.count);
    s64 n = 0;
    for (s64 i = 0; i < s.count; i++) {
        u8 c = s.data[i];
        if (c == '%') {
            if (i + 2 >= s.count) return false;
            int high = lsp_hex_value(s.data[i + 1]);
            int low = lsp_hex_value(s.data[i + 2]);
            if (high < 0 || low < 0) return false;
            c = (u8)(high * 16 + low);
            if (c == '/' || (windows && c == '\\')) return false;
            i += 2;
        }
        if (c == 0) return false;
        bytes[n++] = c;
    }
    *out = String{bytes, n};
    return true;
}

// Copies `s` to `to`, each / made a \.
static void lsp_copy_backslashed(u8 *to, String s) {
    for (s64 i = 0; i < s.count; i++) to[i] = s.data[i] == '/' ? '\\' : s.data[i];
}

// lsp_path_from_uri, by Windows' rules when `windows`, else Linux's.
static bool lsp_path_from_uri_for(Arena *a, String uri, String *path, bool windows) {
    *path = {};
    s64 scheme = 7;  // "file://"
    if (uri.count < scheme || !lsp_same_letters(string_slice(uri, 0, scheme), "file://")) return false;
    for (s64 i = scheme; i < uri.count; i++) {
        if (uri.data[i] == '?' || uri.data[i] == '#') return false;  // a query or a fragment: no file's name
    }
    // The host runs to the path's first /.
    s64 slash = scheme;
    while (slash < uri.count && uri.data[slash] != '/') slash++;
    String host = {};
    String rest = {};
    if (!lsp_percent_decode(a, string_slice(uri, scheme, slash - scheme), &host, windows)) return false;
    if (!lsp_percent_decode(a, string_slice(uri, slash, uri.count - slash), &rest, windows)) return false;
    if (lsp_same_letters(host, "localhost")) host = {};  // this machine, as no host is (RFC 8089)

    if (!windows) {
        if (host.count > 0 || rest.count == 0) return false;
        // From the root: it starts at the /. Its . and .. names gone, as
        // from every path the server makes.
        *path = path_absolute(a, rest, rest, false);
        return true;
    }
    // A share's with no host and the share's \\ written in the path,
    // file:////server/share/x.rig (RFC 8089, E.3.2): the server is the
    // name after the //.
    if (host.count == 0 && rest.count >= 2 && rest.data[0] == '/' && rest.data[1] == '/') {
        s64 end = 2;
        while (end < rest.count && rest.data[end] != '/') end++;
        host = string_slice(rest, 2, end - 2);
        rest = string_slice(rest, end, rest.count - end);
        if (host.count == 0) return false;
    }
    if (host.count > 0) {
        // A share's: \\server, then the share and the rest. Something must
        // follow the server: \\server alone names no file.
        if (rest.count < 2) return false;
        s64 count = 2 + host.count + rest.count;
        u8 *bytes = arena_new_array<u8>(a, count);
        bytes[0] = '\\';
        bytes[1] = '\\';
        memcpy(bytes + 2, host.data, (size_t)host.count);
        lsp_copy_backslashed(bytes + 2 + host.count, rest);
        *path = path_absolute(a, String{bytes, count}, String{bytes, count}, true);
        return true;
    }
    // A drive's: /C: then nothing or a /. A drive with no / after it
    // (/C:x.rig) is relative to that drive's current directory, no path the
    // editor could mean.
    if (rest.count < 3 || rest.data[0] != '/' || !lsp_is_letter(rest.data[1]) || rest.data[2] != ':') return false;
    if (rest.count > 3 && rest.data[3] != '/') return false;
    String after = rest.count > 3 ? string_slice(rest, 3, rest.count - 3) : str("/");  // C: alone is its root
    s64 count = 2 + after.count;
    u8 *bytes = arena_new_array<u8>(a, count);
    u8 letter = rest.data[1];
    bytes[0] = letter >= 'a' && letter <= 'z' ? (u8)(letter - ('a' - 'A')) : letter;
    bytes[1] = ':';
    lsp_copy_backslashed(bytes + 2, after);
    *path = path_absolute(a, String{bytes, count}, String{bytes, count}, true);
    return true;
}

// Whether a URI holds `c` as it is: an unreserved byte (RFC 3986).
static bool lsp_uri_unreserved(u8 c) {
    return lsp_is_letter(c) || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
}

// Appends `s` to `out` for a URI: unreserved bytes as they are, each
// separator as / (\ too with `windows`), every other byte as %XX.
static void lsp_percent_encode(Array<u8> *out, String s, bool windows) {
    static const char HEX[] = "0123456789ABCDEF";
    for (s64 i = 0; i < s.count; i++) {
        u8 c = s.data[i];
        if (c == '/' || (windows && c == '\\')) {
            array_add(out, '/');
        } else if (lsp_uri_unreserved(c)) {
            array_add(out, c);
        } else {
            array_add(out, '%');
            array_add(out, (u8)HEX[c >> 4]);
            array_add(out, (u8)HEX[c & 15]);
        }
    }
}

static bool lsp_is_separator(u8 c, bool windows) {
    return c == '/' || (windows && c == '\\');
}

// lsp_uri_from_path, by Windows' rules when `windows`, else Linux's.
static String lsp_uri_from_path_for(Arena *a, String path, bool windows) {
    Array<u8> out = {};
    for (const char *c = "file://"; *c; c++) array_add(&out, (u8)*c);
    String rest = path;
    // Where a share's server starts in `rest`, when the path is a share's.
    s64 server = -1;
    if (windows && path.count >= 4 && memcmp(path.data, "\\\\?\\", 4) == 0) {
        // The \\?\ prefix, which path_absolute keeps, names the same file as
        // the path after it, and that path is the one an editor names:
        // \\?\C:\x.rig is C:\x.rig, \\?\UNC\server\share\x.rig (UNC in any
        // case) \\server\share\x.rig. After any other prefixed root the path
        // stays as it is, its server "?".
        String after = string_slice(path, 4, path.count - 4);
        if (after.count >= 4 && lsp_same_letters(string_slice(after, 0, 3), "unc") && after.data[3] == '\\') {
            rest = after;
            server = 4;
        } else if (after.count >= 2 && lsp_is_letter(after.data[0]) && after.data[1] == ':') {
            rest = after;
        } else {
            server = 2;
        }
    } else if (windows && path.count >= 2 && lsp_is_separator(path.data[0], true) &&
               lsp_is_separator(path.data[1], true)) {
        server = 2;
    }
    if (server >= 0) {
        // \\server\share\x.rig: the server is the URI's host, the rest its
        // path.
        s64 end = server;
        while (end < rest.count && !lsp_is_separator(rest.data[end], true)) end++;
        lsp_percent_encode(&out, string_slice(rest, server, end - server), true);
        rest = string_slice(rest, end, rest.count - end);
    } else if (windows && rest.count >= 2 && lsp_is_letter(rest.data[0]) && rest.data[1] == ':') {
        // C:\x.rig: /C: and then the rest, the drive's ':' as it is and its
        // letter upper-cased, as lsp_path_from_uri gives it.
        u8 letter = rest.data[0];
        array_add(&out, '/');
        array_add(&out, letter >= 'a' && letter <= 'z' ? (u8)(letter - ('a' - 'A')) : letter);
        array_add(&out, ':');
        rest = string_slice(rest, 2, rest.count - 2);
    }
    lsp_percent_encode(&out, rest, windows);
    String uri = string_copy(a, String{out.data, out.count});
    array_free(&out);
    return uri;
}

bool lsp_path_from_uri(Arena *a, String uri, String *path) {
    return lsp_path_from_uri_for(a, uri, path, HOST_IS_WINDOWS);
}

String lsp_uri_from_path(Arena *a, String path) {
    return lsp_uri_from_path_for(a, path, HOST_IS_WINDOWS);
}
