// archive_writer.cpp: writing the archives the tests read (issue #253). Rig
// only ever reads a library's .tar.gz, so writing one is the tests' part,
// and this is the simplest gzip that is still gzip: deflate's stored blocks,
// the data as it is, with no compression. A real tool's archive is in the
// tests too (test_archive.cpp's GIT_FIXTURE), so the reader is checked
// against both.
//
// Test-only. The unit tests include it (tests/unit/unit.cpp), and so does
// the runner, which makes the test libraries' archives; the runner has only
// common and base of the compiler, so this uses nothing else (base's crc32
// among it).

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
