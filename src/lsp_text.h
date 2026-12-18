// lsp_text.h: the language server's texts (issue #311): positions as the
// editor gives them and as Rig gives them, made byte offsets and back; the
// documents the editor has open, kept through its edits, and offsets
// mapped through those edits; and file URIs, which name them, made paths
// and back.
//
// A document's text is bytes, UTF-8 as the client sends it (the JSON
// reader makes any byte of a message's string that isn't part of valid
// UTF-8 U+FFFD, json.h), and every position the server works with is a
// byte offset into it. A file's text read from the disk may hold any
// bytes. Positions come
// in two other forms, with lines of their own:
// - The editor's (LSP's Position): a 0-based line and a 0-based character.
//   Its lines end at \n, \r\n or \r. Its characters are UTF-16 code units,
//   unless both sides agreed on UTF-8 at initialize (positionEncoding,
//   LSP 3.17), when they're bytes: é is one unit in UTF-16 and two in
//   UTF-8, 😀 (U+1F600) two in UTF-16 (a surrogate pair) and four in UTF-8.
// - Rig's (spec 2.2, as diagnostics give them): a 1-based line and a
//   1-based column counting bytes. Its lines end at \n or \r\n; a lone \r
//   is white space, a column like any other byte.
// The two disagree on a lone \r, which ends a line for the editor and not
// for Rig, so neither is made into the other directly: a Rig position
// becomes a byte offset by Rig's lines (rig_offset), and that offset an
// editor's position by the editor's lines (lsp_position). Each is right by
// its own rules, and in "a\rb" Rig's 1:3 is the editor's (1,0): the b,
// where the editor shows it.
//
// The rules where a position doesn't fall on a character:
// - A character past the line's end is the line's end (before its \r\n,
//   \n or \r); a line past the text's end is the text's end.
// - A position inside a character (UTF-16: between a surrogate pair's two
//   halves; UTF-8: inside a multi-byte sequence) is that character's start,
//   and so is an offset inside one, an offset inside \r\n being the line's
//   end. So an edit never splits a character.
// - A byte that isn't part of valid UTF-8, which only a text read from the
//   disk holds, is one unit in both encodings, as an editor that shows it
//   as U+FFFD counts it (one UTF-16 unit).
// - A UTF-8 byte-order mark (EF BB BF) at the start of a text read from the
//   disk is no character of the first line: an editor drops it as it
//   reads the file, and Rig's columns are counted after it (spec 2.2).
//   Offset 3 of such a text is (0,0), and so is any offset inside the
//   mark. A text the client sent holds no mark: EF BB BF at its start is
//   U+FEFF, a character the editor shows, one UTF-16 unit and three bytes,
//   so its offset 3 is (0,1) in UTF-16. Rig's lines skip it in either
//   (rig_offset), as the compiler skips it in any text it reads, an open
//   document's included.
//
// A check reads a document's text as it is when the check starts, and the
// editor goes on typing while it runs, so the offsets its index gives are
// in an older text than the one the editor shows. Each document records
// the edits made to it (Lsp_Edit: which bytes of the text before were
// replaced, and by how many), and an offset is mapped through them, from
// the index's text to the current one (lsp_edits_map) or back
// (lsp_edits_unmap). That costs three numbers an edit, where keeping each
// check's text would cost the whole text a check. An offset in the bytes an
// edit replaced has no answer: what was there is gone. A range's start
// stands for the byte after it and its end for the byte before it, so
// each has a rule of its own where an edit meets it:
// - Its start stays where it is before an edit that starts after it, and
//   moves with one that ends at or before it. So an insert (an edit that
//   replaces nothing) at a range's start goes before the range: text typed
//   there isn't the range's.
// - Its end stays where it is before an edit that starts at or after it,
//   and moves with one that ends before it. So an insert at a range's end
//   goes after the range.
// - So a range around an edit grows with it, and one whose start or end
//   falls inside replaced bytes has no answer. An empty range maps as its
//   start, both ends: after an insert at it.

#pragma once

#include "base.h"
#include "json.h"

// The units an editor's characters count, as initialize agreed.
enum Lsp_Encoding {
    LSP_UTF16,  // the protocol's default, what every client supports
    LSP_UTF8,   // bytes, when the client offers it
};

// An editor's position: LSP's Position, both numbers 0-based.
struct Lsp_Position {
    s64 line, character;
};

// The byte offset in `text` of the editor's position `p`, counted in `e`'s
// units, by the rules above: from 0 to text.count. `from_disk`: the text is
// a file's, read from the disk, whose byte-order mark is no character;
// else it's one the client sent, an open document's. A negative line or
// character, which no client sends, is the first one.
s64 lsp_offset(String text, Lsp_Position p, Lsp_Encoding e, bool from_disk);

// The editor's position of the byte offset `offset` in `text`, read from
// the disk or not as for lsp_offset: the one lsp_offset makes `offset` of,
// when it is a character's start. An offset inside a character is that
// character's; one past the end, the end's; a negative one the start's.
Lsp_Position lsp_position(String text, s64 offset, Lsp_Encoding e, bool from_disk);

// The editor's lines of a text, for many positions in it: where each line
// starts, the first after a byte-order mark when the text is the disk's,
// as lsp_position counts them. lsp_position walks the text from its start
// for each offset; a request that answers with thousands of places in one
// file (a name's references, a file's symbols) finds each one's line
// here, by a binary search, and walks that line alone.
struct Lsp_Lines {
    Array<s64> starts;
};

// The lines of `text`, read from the disk or not as for lsp_position, in
// *lines, which lsp_lines_free frees.
void lsp_lines_make(Lsp_Lines *lines, String text, bool from_disk);
void lsp_lines_free(Lsp_Lines *lines);

// lsp_position(text, offset, e, from_disk), `lines` being lsp_lines_make's
// of that text: the same position, in the time of a binary search and a
// walk along the offset's line.
Lsp_Position lsp_lines_position(const Lsp_Lines *lines, String text, s64 offset, Lsp_Encoding e);

// The byte offset in `text` of Rig's line `line` and column `col`, both
// 1-based, columns counting bytes and, on line 1, starting after a
// byte-order mark (spec 2.2): from 0 to text.count. A column past the
// line's end is its end (before its \n or \r\n), a line past the text's end
// the text's end; a line or column before the first is the first.
s64 rig_offset(String text, s32 line, s32 col);

// Rig's place of the byte offset `offset` in `text` (spec 2.2), rig_offset's
// inverse: its 1-based line in *line, lines ending at \n, and its 1-based
// column in *col, counting bytes, on line 1 after a byte-order mark.
// rig_offset gives `offset` back from it, but for an offset inside the
// mark, which is 1:1, and the \n of a \r\n, whose column is past the
// line's end, which rig_offset makes the \r's offset. One past the text's
// end is the end's place; a negative one is 1:1.
void rig_place(String text, s64 offset, s64 *line, s64 *col);

// One edit of a document's text: the bytes [start, end) of the text before
// it became `inserted` bytes, [start, start + inserted) of the text after.
struct Lsp_Edit {
    s64 start, end, inserted;
};

// A document the editor has open (didOpen to didClose), as the server keeps
// it. The editor sends its whole text when it opens it, then each edit,
// which lsp_document_change applies; the server reads this text in place of
// the file's.
struct Lsp_Document {
    // The URI the client named it by, kept as given: everything sent about
    // the document names it so, so two spellings of one URI (file:///c%3A/
    // and file:///C:/) never meet.
    String uri;
    String path;     // its file, by lsp_path_from_uri; empty for a URI that isn't a local file (untitled:)
    s64 version;     // the client's, from didOpen and each didChange
    Array<u8> text;  // on the heap, freed with the document
    s64 serial;      // the server's number for this opening of it, never given to another
    // hash_string of the text its edits start from: its text when it was
    // opened, or the disk's when that differed from it by a byte-order mark
    // alone, whose removal (or addition) is then its first edit (lsp.cpp's
    // lsp_did_open).
    u64 open_hash;
    // The edits made to it, numbered from its opening: edits[0] is number
    // edits_from, and the next edit's number is edits_from + edits.count.
    // Those no check still maps through are forgotten
    // (lsp_document_forget_edits). On the heap, freed with the document.
    Array<Lsp_Edit> edits;
    s64 edits_from;
};

// Applies one TextDocumentContentChangeEvent, `change`, to d's text: with
// a `range` (an object with `start` and `end`, each a Position whose line
// and character are integers), the bytes from its start to its end, each
// made an offset with lsp_offset in `e`'s units, are replaced by `text`
// (an end before its start is the start: the text is inserted there);
// without one, or with a null one, `text` is the whole new text.
// rangeLength, which LSP deprecates, is ignored. False, with *why and the
// document unchanged, when the change is none of those:
//
//   a change needs a string 'text'
//   a range needs 'start' and 'end' positions
//
// It doesn't touch d->version, which comes with the didChange around the
// changes, not with each. A change applied is recorded in d->edits, in
// the text before it (a change with no range replaces all of it); one
// refused records nothing.
bool lsp_document_change(Lsp_Document *d, const Json *change, Lsp_Encoding e, String *why);

// Drops d's edits numbered below `before`, which no check maps through any
// more. The numbers of those left, and of the edits to come, don't change:
// a `before` past the last edit drops them all, and the next edit keeps
// its number.
void lsp_document_forget_edits(Lsp_Document *d, s64 before);

// Maps the range [*start, *end] of the text before `edits[0]` to the text
// after `edits[count - 1]`, through each edit in turn, by the rules above:
// false, with *start and *end unchanged, when either end falls in bytes an
// edit replaced.
bool lsp_edits_map(const Lsp_Edit *edits, s64 count, s64 *start, s64 *end);

// lsp_edits_map's inverse: maps the range [*start, *end] of the text after
// `edits[count - 1]` back to the text before `edits[0]`, the edits taken
// last first. False, with *start and *end unchanged, when either end falls
// in bytes an edit inserted: a position in text typed since has no answer
// in the text before. A range lsp_edits_map gives comes back to the one it
// was given.
bool lsp_edits_unmap(const Lsp_Edit *edits, s64 count, s64 *start, s64 *end);

// The same for the lone offset *offset as a range's end, where an empty
// range moves as its start: text typed at it, or bytes deleted just after
// it, leave it where it is, so a cursor just past a name is still that
// name's end in the text before. False, with *offset unchanged, when it
// is past the start of bytes an edit inserted, up to and including their
// end: a cursor just past text typed since ends that text, which the text
// before doesn't have.
bool lsp_edits_unmap_end(const Lsp_Edit *edits, s64 count, s64 *offset);

// The lone offset *offset mapped back as near as the text before has it,
// for completion, whose place is almost always in text typed since
// (lsp_completion.h): through each edit, last first, an offset at or before
// the edit's start stays; one inside the bytes it inserted is the start of
// the bytes it replaced, where the typing happened; one at or past their
// end moves with the text after, so one just past them is the replaced
// bytes' end. So a cursor in a word typed since stands where it was typed,
// among the declarations above it and before those below. At a deletion,
// which inserted nothing, it stays before the bytes deleted, as
// lsp_edits_unmap_end keeps it. False, with *offset unchanged, only for a
// negative offset: any other has a place.
bool lsp_edits_unmap_near(const Lsp_Edit *edits, s64 count, s64 *offset);

// The local path a file URI names, by this host's rules, in the arena:
// false, with *path empty, for any other URI. Only file:// URIs are paths,
// the scheme in any case, with no host or "localhost" for this machine, no
// query (?) and no fragment (#). Percent-escapes are decoded (in either
// case of hex); a malformed one (%zz, or % cut short), one that is a NUL,
// and one that is a separator (%2F, and on Windows %5C) make no path: a
// name can't hold it, and as a separator it would name another file than
// the URI's path does. The path's . and .. names are gone, as path_absolute
// takes them away (.. at the root staying there).
// - Windows: file:///c%3A/x/y.rig and file:///C:/x/y.rig are C:\x\y.rig,
//   the drive's letter upper-cased and every / a \; file://server/share/y.rig
//   and file:////server/share/y.rig (RFC 8089, E.3.2) are
//   \\server\share\y.rig, a network share's. A path with no drive and no
//   share (file:///home/y.rig) isn't a Windows path, and neither is a drive
//   with no / after it (file:///C:y.rig, relative to that drive's current
//   directory).
// - Linux: file:///home/u/y.rig is /home/u/y.rig; a URI with a host is
//   another machine's file, no local path.
bool lsp_path_from_uri(Arena *a, String uri, String *path);

// The file URI of `path`, an absolute path of this host's (path_absolute
// gives one), in the arena: file:///C:/x/a%20b.rig on Windows (\ made /,
// the drive's letter upper-cased, \\server\share\x.rig made
// file://server/share/x.rig, and a \\?\ prefix before a drive or a share,
// \\?\C: or \\?\UNC\server\share, dropped), file:///home/u/%C3%A9.rig on
// Linux. Every byte but the unreserved ones (A-Z a-z 0-9 - . _ ~), / and a
// drive's ':' is percent-encoded, in upper-case hex, so lsp_path_from_uri
// gives the path back, its drive's letter upper-cased and with no
// \\?\ prefix before a drive or a share. After any other \\?\ root
// (\\?\Volume{...}) the prefix stays, its '?' the URI's host.
String lsp_uri_from_path(Arena *a, String path);
