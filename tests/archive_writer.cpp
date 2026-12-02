// archive_writer.cpp: writing the archives the tests read (issue #253). Rig
// only ever reads a library's .tar.gz, so writing one is the tests' part,
// and this is the simplest gzip that is still gzip: deflate's stored blocks,
// the data as it is, with no compression. Its tar writes each of the forms
// the reader takes (POSIX ustar, pax headers, GNU's long names) as the
// tests ask, and whatever entries they ask for, hostile ones included. A
// real tool's archive is in the tests too (test_archive.cpp's GIT_FIXTURE),
// so the reader is checked against both.
//
// Test-only. The unit tests include it (tests/unit/unit.cpp), and so does
// bin/run-tests (tests/runner.cpp), to pack the test archives
// (pack_test_archives). It uses only common and base of the compiler
// (base's crc32 among them), so a program that has only those of it, as
// the runner has, can include it.

#include "../src/base.h"

// gzip's header flags (RFC 1952, 2.3.1), for gzip_wrap's `flags`. FTEXT
// says only that the data is probably text, and the reader ignores it.
enum : u8 {
    GZIP_FTEXT = 1,
    GZIP_FHCRC = 2,     // a CRC-16 of the header, after its other fields
    GZIP_FEXTRA = 4,    // an extra field: its length, two bytes, then its bytes
    GZIP_FNAME = 8,     // the original file's name, ending in a zero byte
    GZIP_FCOMMENT = 16, // a comment, ending in a zero byte
};

// `value`'s low `count` bytes, least significant first, as deflate and
// gzip write every number.
static void add_little_endian(Array<u8> *out, u32 value, int count) {
    for (int i = 0; i < count; i++) array_add(out, (u8)(value >> (8 * i)));
}

static void add_bytes(Array<u8> *out, String bytes) {
    for (s64 i = 0; i < bytes.count; i++) array_add(out, bytes.data[i]);
}

// The array's bytes copied into the arena, and the array freed.
static String array_to_arena(Arena *a, Array<u8> *bytes) {
    String copy = string_copy(a, String{bytes->data, bytes->count});
    array_free(bytes);
    return copy;
}

// `data` as raw deflate (RFC 1951) in stored blocks. Each block is a header
// byte (bit 0 BFINAL, set on the last block; bits 1-2 BTYPE, 00 for
// stored; the rest of the byte padding, since a stored block's length
// starts at a byte), then LEN, the block's bytes, at most 65535, and NLEN,
// its complement, two bytes each, then the bytes themselves. Empty data is
// one final block of none.
String deflate_stored(Arena *a, String data) {
    Array<u8> out = {};
    s64 at = 0;
    do {
        s64 count = data.count - at < 65535 ? data.count - at : 65535;
        bool last = at + count == data.count;
        array_add(&out, last ? 1 : 0);
        add_little_endian(&out, (u32)count, 2);
        add_little_endian(&out, (u32)count ^ 0xffff, 2);
        add_bytes(&out, string_slice(data, at, count));
        at += count;
    } while (at < data.count);
    return array_to_arena(a, &out);
}

// A gzip member (RFC 1952): its header, `deflated` (data compressed by the
// caller), then the CRC-32 and the size, modulo 2^32, of `data`, what
// `deflated` unpacks to, each four bytes. The header is ID1 ID2 (1f 8b), CM
// 8 (deflate), FLG `flags`, a zero MTIME, XFL 0 and OS 3 (Unix), as
// git archive writes it, and then the optional fields FLG asks for, in the
// RFC's order: an extra field holding one subfield ("Rg", 4 bytes), a
// name, a comment, and a CRC-16 of all of the header before it (the CRC-32's
// low 16 bits). Several members one after another are one gzip file, which
// reads as their data concatenated.
String gzip_wrap(Arena *a, String deflated, String data, u8 flags) {
    Array<u8> out = {};
    const u8 fixed[10] = {0x1f, 0x8b, 8, flags, 0, 0, 0, 0, 0, 3};
    add_bytes(&out, String{fixed, 10});
    if (flags & GZIP_FEXTRA) {
        // A subfield is two identifying letters, its length and its bytes.
        add_little_endian(&out, 8, 2);
        add_bytes(&out, str("Rg"));
        add_little_endian(&out, 4, 2);
        add_bytes(&out, str("rig!"));
    }
    if (flags & GZIP_FNAME) {
        add_bytes(&out, str("data.tar"));
        array_add(&out, 0);
    }
    if (flags & GZIP_FCOMMENT) {
        add_bytes(&out, str("written by the tests"));
        array_add(&out, 0);
    }
    if (flags & GZIP_FHCRC) add_little_endian(&out, crc32(String{out.data, out.count}), 2);
    add_bytes(&out, deflated);
    add_little_endian(&out, crc32(data), 4);
    add_little_endian(&out, (u32)data.count, 4);
    return array_to_arena(a, &out);
}

// --- tar ---

// An entry for tar_build: its name, its type (tar's typeflag: '0' a file,
// '5' a directory, '2' a symbolic link, 'x' a pax header whose records are
// `data`, and so on), its bytes, the name a link points to, and whether its
// header is GNU tar's ("ustar  \0" as its magic) rather than POSIX's
// ("ustar\0" and version "00"). A name too long for the header's 100 bytes
// goes before the entry in a GNU 'L' entry when `gnu` is set, else in a pax
// 'x' header's `path` record, as the tools that write each format do.
struct Tar_Entry {
    String name;
    char type;
    String data;
    String link;
    bool gnu;
};

// A pax record (POSIX pax, "extended header"): "LENGTH KEY=VALUE\n", where
// LENGTH is the length of the whole record, its own digits included. So
// LENGTH is found by trying: the rest's length plus the digits of the
// length so far, until adding the digits changes nothing.
String pax_record(Arena *a, String key, String value) {
    s64 rest = 1 + key.count + 1 + value.count + 1;  // " KEY=VALUE\n"
    s64 length = rest;
    for (;;) {
        s64 digits = 1;
        for (s64 n = length; n >= 10; n /= 10) digits++;
        if (rest + digits == length) break;
        length = rest + digits;
    }
    return string_printf(a, "%lld " STR_FMT "=" STR_FMT "\n", (long long)length, STR_ARG(key), STR_ARG(value));
}

// `text`'s bytes in a header field of `width` bytes at `at`, cut to fit:
// what's left of the field stays zero, which ends the text.
static void tar_text_field(u8 *header, s64 at, s64 width, String text) {
    s64 count = text.count < width ? text.count : width;
    if (count) memcpy(header + at, text.data, (size_t)count);
}

// `value` in octal in a header field of `width` bytes at `at`: width - 1
// digits, zeros first, then a zero byte, as tar writes numbers.
static void tar_octal_field(u8 *header, s64 at, s64 width, u64 value) {
    for (s64 i = width - 2; i >= 0; i--) {
        header[at + i] = (u8)('0' + (value & 7));
        value >>= 3;
    }
    header[at + width - 1] = 0;
}

// The checksum of a header whose other fields are written: the sum of its
// 512 bytes as unsigned numbers, its own 8-byte field at 148 taken as
// spaces, written as six octal digits, a zero byte and a space.
void tar_seal_header(u8 *header) {
    memset(header + 148, ' ', 8);
    u32 sum = 0;
    for (int i = 0; i < 512; i++) sum += header[i];
    tar_octal_field(header, 148, 7, sum);
    header[155] = ' ';
}

// One entry's header, then its data padded with zeros to a whole number of
// 512-byte blocks. Its mode is 755 for a directory and 644 for the rest,
// its owner and time zero: the reader ignores them all.
static void tar_add_entry(Array<u8> *out, String name, char type, String data, String link, bool gnu) {
    u8 header[512] = {};
    tar_text_field(header, 0, 100, name);
    tar_octal_field(header, 100, 8, type == '5' ? 0755 : 0644);
    tar_octal_field(header, 108, 8, 0);
    tar_octal_field(header, 116, 8, 0);
    tar_octal_field(header, 124, 12, (u64)data.count);
    tar_octal_field(header, 136, 12, 0);
    header[156] = (u8)type;
    tar_text_field(header, 157, 100, link);
    if (gnu) tar_text_field(header, 257, 8, String{(const u8 *)"ustar  ", 8});  // with its zero byte
    else tar_text_field(header, 257, 8, String{(const u8 *)"ustar\0" "00", 8});
    tar_seal_header(header);
    add_bytes(out, String{header, 512});
    add_bytes(out, data);
    while (out->count % 512) array_add(out, 0);
}

// A tar archive of `entries`, in their order. When `global_comment` isn't
// empty a pax global header ('g', named pax_global_header) comes first,
// holding a `comment` record, as git archive writes the commit's id. Two
// zero blocks end it, as POSIX asks.
String tar_build(Arena *a, Array<Tar_Entry> entries, String global_comment) {
    Array<u8> out = {};
    if (global_comment.count) {
        tar_add_entry(&out, str("pax_global_header"), 'g', pax_record(a, str("comment"), global_comment), String{},
                      false);
    }
    for (s64 i = 0; i < entries.count; i++) {
        Tar_Entry e = entries.data[i];
        if (e.name.count > 100) {
            // GNU's long name is its own bytes and a zero; pax's a record.
            if (e.gnu) {
                u8 *name = arena_new_array<u8>(a, e.name.count + 1);
                memcpy(name, e.name.data, (size_t)e.name.count);
                name[e.name.count] = 0;
                tar_add_entry(&out, str("././@LongLink"), 'L', String{name, e.name.count + 1}, String{}, true);
            } else {
                tar_add_entry(&out, str("PaxHeader/long"), 'x', pax_record(a, str("path"), e.name), String{}, false);
            }
        }
        tar_add_entry(&out, e.name, e.type, e.data, e.link, e.gnu);
    }
    for (int i = 0; i < 1024; i++) array_add(&out, 0);
    return array_to_arena(a, &out);
}

// tar_build's archive as a .tar.gz: deflate's stored blocks, in one gzip
// member with no optional fields.
String tar_gz(Arena *a, Array<Tar_Entry> entries, String global_comment) {
    String tar = tar_build(a, entries, global_comment);
    return gzip_wrap(a, deflate_stored(a, tar), tar, 0);
}
