// archive.cpp: reading a library's .tar.gz (see archive.h): inflate, then
// gzip around it.

#include "archive.h"

// ---------------------------------------------------------------------------
// Inflate (RFC 1951)
//
// A deflate stream is a series of blocks, the last one marked. Each starts
// with 3 bits: BFINAL, set on the last block, then BTYPE, how the block is
// written:
//
//   0  stored: its bytes as they are, after a length and the length's
//      complement, from the next byte boundary
//   1  compressed with the fixed Huffman codes the RFC gives
//   2  compressed with Huffman codes the block describes first
//   3  reserved, and an error
//
// A compressed block is a run of symbols from the literal/length code: 0 to
// 255 a byte as it is, 256 the end of the block, 257 to 285 a length (with
// extra bits), which a symbol from the distance code (with extra bits too)
// follows: copy `length` bytes from `distance` bytes back in the output.
// The copy may overlap what it writes (distance 1 and length 10 repeat one
// byte ten times), so it goes a byte at a time.
//
// Bits are packed from each byte's least significant bit up. A number is
// read least significant bit first, a Huffman code most significant first.
//
// This follows zlib's contrib/puff (Mark Adler's reference decoder) in how
// it decodes: a canonical Huffman code is known from how many codes there
// are of each length, so a code is found a bit at a time by counting, from
// two small tables, with no lookup table built. That's slower than zlib's
// inflate, tens of megabytes a second, and plenty for a library's archive.
// Like puff, it never reads past the end of its input; where puff jumps
// out with longjmp, running out of bits here fails the stream as any other
// fault does, and the code that follows checks Inflate.why.

// The two reasons gzip_unpack tells apart from the others, by their
// address: the stream ending early is the file being cut short, and the
// limit is the file's size, not damage.
static const char inflate_cut_short[] = "the data ends before its last block does";
static const char inflate_too_big[] = "it unpacks to more than its limit";

// One call's state: the input, the bits taken from it but not yet used,
// and the output.
struct Inflate {
    String in;
    s64 next;         // the next byte of `in` to take bits from
    u32 bit_buffer;   // bits taken but not used, the next one lowest
    int bit_count;    // how many: fewer than 8 between reads, at most 23
    Array<u8> *out;
    s64 start;        // out->count when the stream began: no back-reference reaches before it
    u64 limit;        // how many bytes *out may hold, those before `start` included
    const char *why;  // the first fault, or null; once set, everything after it gives up
};

static void inflate_fail(Inflate *s, const char *why) {
    if (!s->why) s->why = why;
}

// The next `count` bits (at most 16), the first one lowest. Running out of
// input fails the stream and gives 0, so a caller can go on to its next
// check of s->why without its own.
static u32 inflate_bits(Inflate *s, int count) {
    u32 value = s->bit_buffer;
    while (s->bit_count < count) {
        if (s->next == s->in.count) {
            inflate_fail(s, inflate_cut_short);
            return 0;
        }
        value |= (u32)s->in.data[s->next++] << s->bit_count;
        s->bit_count += 8;
    }
    s->bit_buffer = value >> count;
    s->bit_count -= count;
    return value & ((1u << count) - 1);
}

// Whether `count` more bytes fit under the limit; fails the stream if not.
static bool inflate_room(Inflate *s, u64 count) {
    if ((u64)s->out->count + count <= s->limit) return true;
    inflate_fail(s, inflate_too_big);
    return false;
}

// Appends `count` bytes at once, the array's capacity at least doubling, as
// array_add's does: a stored block reserving just its own bytes would copy
// the whole output again for each block.
static void inflate_append(Array<u8> *out, const u8 *bytes, s64 count) {
    if (out->count + count > out->capacity) {
        s64 capacity = out->capacity * 2;
        if (capacity < out->count + count) capacity = out->count + count;
        array_reserve(out, capacity);
    }
    if (count) memcpy(out->data + out->count, bytes, (size_t)count);
    out->count += count;
}

// A stored block, after its 3 header bits: the rest of the current byte is
// padding, then LEN and NLEN, two bytes each, least significant first, NLEN
// LEN's complement, then LEN bytes.
static void inflate_stored(Inflate *s) {
    s->bit_buffer = 0;
    s->bit_count = 0;
    if (s->in.count - s->next < 4) return inflate_fail(s, inflate_cut_short);
    const u8 *p = s->in.data + s->next;
    u32 length = (u32)p[0] | (u32)p[1] << 8;
    u32 complement = (u32)p[2] | (u32)p[3] << 8;
    s->next += 4;
    if (length != (~complement & 0xffff)) return inflate_fail(s, "a stored block's length and its complement don't match");
    if (s->in.count - s->next < (s64)length) return inflate_fail(s, inflate_cut_short);
    if (!inflate_room(s, length)) return;
    inflate_append(s->out, s->in.data + s->next, length);
    s->next += length;
}

// The longest code deflate allows, and the most symbols a code has: 288
// for the literal/length code (286 used, and the fixed code's 286 and 287,
// which are never valid), 32 for the distance code (30 used, and the fixed
// code's 30 and 31).
static const int HUFFMAN_MAX_BITS = 15;
static const int HUFFMAN_MAX_SYMBOLS = 288;

// A canonical Huffman code, as puff keeps one: how many codes there are of
// each length, and the symbols in the order of their codes. Canonical
// means the codes are given out in order: shorter codes first, and among
// codes of one length, the smaller symbol first, each code one more than
// the one before (and doubled on going to the next length). So the lengths
// alone say which code is which symbol's.
struct Huffman {
    u16 count[HUFFMAN_MAX_BITS + 1];  // count[n]: the codes of n bits; count[0], the symbols with none
    u16 symbol[HUFFMAN_MAX_SYMBOLS];  // the symbols with a code, by code
};

// The code whose symbols 0 to n-1 have `lengths` (0: no code). The result
// says whether the lengths make a code: 0 when they're complete, every
// string of bits starting some code; negative when they're over-subscribed,
// more codes of some length than there's room for, which no decoder could
// read; positive when they're incomplete, some bits starting no code. A set
// of lengths that are all 0 is complete, as puff says, but has nothing to
// decode: reading a symbol from it fails.
static int huffman_build(Huffman *h, const u8 *lengths, int n) {
    for (int length = 0; length <= HUFFMAN_MAX_BITS; length++) h->count[length] = 0;
    for (int symbol = 0; symbol < n; symbol++) h->count[lengths[symbol]]++;
    if (h->count[0] == n) return 0;

    // There's 1 code of 0 bits, the empty one. Each length doubles the codes
    // there's room for, and the codes of that length take some of them.
    int left = 1;
    for (int length = 1; length <= HUFFMAN_MAX_BITS; length++) {
        left <<= 1;
        left -= h->count[length];
        if (left < 0) return left;
    }

    // Where each length's symbols start in h->symbol, then the symbols in
    // order: by length, then by value, which is the order of their codes.
    u16 offsets[HUFFMAN_MAX_BITS + 2];
    offsets[1] = 0;
    for (int length = 1; length <= HUFFMAN_MAX_BITS; length++) offsets[length + 1] = offsets[length] + h->count[length];
    for (int symbol = 0; symbol < n; symbol++) {
        if (lengths[symbol] != 0) h->symbol[offsets[lengths[symbol]]++] = (u16)symbol;
    }
    return left;
}

// The next symbol in code h, read a bit at a time. `code` is the bits read
// so far; `first` is the first code of the current length, and `index`
// where that length's symbols start. The codes of one length are
// consecutive, so the bits are one of them when they're less than `first`
// plus that length's count; otherwise they're the start of a longer code.
// A bit string no code has (in an incomplete code, or one with no codes)
// fails the stream.
static int huffman_decode(Inflate *s, const Huffman *h) {
    int code = 0, first = 0, index = 0;
    for (int length = 1; length <= HUFFMAN_MAX_BITS; length++) {
        code |= (int)inflate_bits(s, 1);
        if (s->why) return -1;
        int count = h->count[length];
        if (code - first < count) return h->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    inflate_fail(s, "a block uses a code its Huffman code doesn't have");
    return -1;
}

// The lengths that symbols 257 to 285 stand for: a base, and how many extra
// bits after the symbol are added to it. 285 is 258 with none, the longest.
static const u16 length_bases[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                     31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const u8 length_extra_bits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                         2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};

// The distances distance symbols 0 to 29 stand for, the same way: up to
// 32768 back, deflate's window.
static const u16 distance_bases[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                       193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const u8 distance_extra_bits[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// A compressed block's symbols, to its end of block, with the codes its
// header gave or the fixed ones.
static void inflate_codes(Inflate *s, const Huffman *literals, const Huffman *distances) {
    for (;;) {
        int symbol = huffman_decode(s, literals);
        if (s->why) return;
        if (symbol < 256) {
            if (!inflate_room(s, 1)) return;
            array_add(s->out, (u8)symbol);
            continue;
        }
        if (symbol == 256) return;

        symbol -= 257;
        if (symbol >= 29) return inflate_fail(s, "a block uses literal/length code 286 or 287, which deflate doesn't define");
        u32 length = length_bases[symbol] + inflate_bits(s, length_extra_bits[symbol]);
        int d = huffman_decode(s, distances);
        if (s->why) return;
        if (d >= 30) return inflate_fail(s, "a block uses distance code 30 or 31, which deflate doesn't define");
        u32 distance = distance_bases[d] + inflate_bits(s, distance_extra_bits[d]);
        if (s->why) return;
        if ((s64)distance > s->out->count - s->start) return inflate_fail(s, "a back-reference reaches before the start");
        if (!inflate_room(s, length)) return;
        // A byte at a time, each read after the one before it is written,
        // since the copy may overlap itself.
        for (u32 i = 0; i < length; i++) {
            u8 byte = s->out->data[s->out->count - distance];
            array_add(s->out, byte);
        }
    }
}

// A block with the fixed codes (RFC 1951, 3.2.6): literal/length symbols 0
// to 143 have 8 bits, 144 to 255 have 9, 256 to 279 have 7 and 280 to 287
// have 8; every distance symbol has 5. Both codes are complete. They're
// built for each block that uses them, which costs a few hundred steps.
static void inflate_fixed(Inflate *s) {
    u8 lengths[HUFFMAN_MAX_SYMBOLS];
    for (int symbol = 0; symbol < 288; symbol++) {
        lengths[symbol] = symbol < 144 ? 8 : symbol < 256 ? 9 : symbol < 280 ? 7 : 8;
    }
    Huffman literals, distances;
    huffman_build(&literals, lengths, 288);
    for (int symbol = 0; symbol < 32; symbol++) lengths[symbol] = 5;
    huffman_build(&distances, lengths, 32);
    inflate_codes(s, &literals, &distances);
}

// The order a dynamic block gives the code length code's lengths in: the
// ones most often used first, so a block can stop early and leave the rest
// 0.
static const u8 code_length_order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

// A block whose codes it describes itself (RFC 1951, 3.2.7). The header
// gives HLIT + 257 literal/length codes' lengths and HDIST + 1 distance
// codes', themselves compressed with a third code, the code length code,
// whose HCLEN + 4 lengths come first, 3 bits each. In that code, symbols 0
// to 15 are a length; 16 repeats the previous length 3 to 6 times, 17 gives
// 3 to 10 zeros and 18 gives 11 to 138, their counts in the extra bits
// after them. One run may go on from the literal/length lengths into the
// distance ones.
static void inflate_dynamic(Inflate *s) {
    int literal_count = (int)inflate_bits(s, 5) + 257;
    int distance_count = (int)inflate_bits(s, 5) + 1;
    int code_length_count = (int)inflate_bits(s, 4) + 4;
    if (s->why) return;
    if (literal_count > 286) return inflate_fail(s, "a block has more than 286 literal/length codes");
    if (distance_count > 30) return inflate_fail(s, "a block has more than 30 distance codes");

    u8 lengths[286 + 30] = {};
    for (int i = 0; i < code_length_count; i++) lengths[code_length_order[i]] = (u8)inflate_bits(s, 3);
    if (s->why) return;
    // The code length code must be complete: no decoder takes one that
    // isn't (puff and zlib refuse it too).
    Huffman code_lengths;
    int fit = huffman_build(&code_lengths, lengths, 19);
    if (fit < 0) return inflate_fail(s, "a block's code length code is over-subscribed");
    if (fit > 0) return inflate_fail(s, "a block's code length code is incomplete");

    int total = literal_count + distance_count;
    for (int i = 0; i < total;) {
        int symbol = huffman_decode(s, &code_lengths);
        if (s->why) return;
        if (symbol < 16) {
            lengths[i++] = (u8)symbol;
            continue;
        }
        u8 length = 0;
        int repeat;
        if (symbol == 16) {
            if (i == 0) return inflate_fail(s, "a block repeats a code length before giving one");
            length = lengths[i - 1];
            repeat = 3 + (int)inflate_bits(s, 2);
        } else if (symbol == 17) {
            repeat = 3 + (int)inflate_bits(s, 3);
        } else {
            repeat = 11 + (int)inflate_bits(s, 7);
        }
        if (s->why) return;
        if (i + repeat > total) return inflate_fail(s, "a block repeats code lengths past the number it gives");
        while (repeat--) lengths[i++] = length;
    }

    // With no code for the end of a block, no block could end.
    if (lengths[256] == 0) return inflate_fail(s, "a block's literal/length code has no end of block");

    // An incomplete literal/length or distance code is refused, but for a
    // code of a single 1-bit code, which a block with one distance, or with
    // only its end of block, has: there's no other way to write it, and
    // zlib and puff both take it. As puff does, that's an incomplete code
    // whose every code is 1 bit long: there's room for only two, so it's
    // one. A distance code with no codes at all is a block with no
    // back-references.
    Huffman literals, distances;
    fit = huffman_build(&literals, lengths, literal_count);
    if (fit < 0) return inflate_fail(s, "a block's literal/length code is over-subscribed");
    if (fit > 0 && literals.count[0] + literals.count[1] != literal_count) {
        return inflate_fail(s, "a block's literal/length code is incomplete");
    }
    fit = huffman_build(&distances, lengths + literal_count, distance_count);
    if (fit < 0) return inflate_fail(s, "a block's distance code is over-subscribed");
    if (fit > 0 && distances.count[0] + distances.count[1] != distance_count) {
        return inflate_fail(s, "a block's distance code is incomplete");
    }
    inflate_codes(s, &literals, &distances);
}

bool inflate(String in, s64 *used, u64 limit, Array<u8> *out, const char **why) {
    Inflate s = {};
    s.in = in;
    s.out = out;
    s.start = out->count;
    s.limit = limit;
    bool last = false;
    while (!last && !s.why) {
        last = inflate_bits(&s, 1) == 1;
        u32 type = inflate_bits(&s, 2);
        if (s.why) break;
        if (type == 0) inflate_stored(&s);
        else if (type == 1) inflate_fixed(&s);
        else if (type == 2) inflate_dynamic(&s);
        else inflate_fail(&s, "a block has type 3, which deflate reserves");
    }
    // The bits left in the last byte are padding: the stream ends with it.
    *used = s.next;
    *why = s.why;
    return !s.why;
}

// ---------------------------------------------------------------------------
// gzip (RFC 1952)
//
// A gzip file is one or more members, each a header, raw deflate, and a
// trailer: the CRC-32 of what the member unpacks to and its size modulo
// 2^32, four bytes each, least significant first. The header is ID1 ID2
// (1f 8b), CM (8, deflate: the only method defined), FLG, a time, XFL and
// OS, 10 bytes, then the optional fields FLG asks for. Only what checks the
// data is read: the time, XFL and OS are ignored, as are the extra field,
// the name and the comment, which are skipped.

String archive_size_text(Arena *a, u64 bytes) {
    if (bytes != 0 && bytes % (1ull << 30) == 0) return string_printf(a, "%llu GiB", (unsigned long long)(bytes >> 30));
    if (bytes != 0 && bytes % (1ull << 20) == 0) return string_printf(a, "%llu MiB", (unsigned long long)(bytes >> 20));
    if (bytes != 0 && bytes % 1024 == 0) return string_printf(a, "%llu KiB", (unsigned long long)(bytes >> 10));
    if (bytes == 1) return str("1 byte");
    return string_printf(a, "%llu bytes", (unsigned long long)bytes);
}

static const char gzip_cut_short[] = "it's cut short";

static u32 read_u16_le(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8;
}

static u32 read_u32_le(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

// Moves *at past a zero-terminated field, its zero included; false if the
// bytes end first.
static bool gzip_skip_text(String bytes, s64 *at) {
    while (*at < bytes.count && bytes.data[*at] != 0) (*at)++;
    if (*at == bytes.count) return false;
    (*at)++;
    return true;
}

// Reads the member header at *at, moving *at past it. The empty string
// when it's good, else why not. `first` is whether it's the file's first
// member: anything that doesn't start like gzip there isn't gzip at all,
// and after a member it's bytes that don't belong.
static String gzip_read_header(Arena *a, String bytes, s64 *at, bool first) {
    // FLG's bits. FTEXT says only that the data is probably text, and
    // changes nothing; the top three are reserved, and must be zero, since
    // a flag no reader knows may change what follows it.
    enum : u8 {
        FHCRC = 2,     // a CRC-16 of the header, after its other fields
        FEXTRA = 4,    // an extra field: its length, two bytes, then its bytes
        FNAME = 8,     // the original file's name, ending in a zero byte
        FCOMMENT = 16, // a comment, ending in a zero byte
        RESERVED = 0xe0,
    };
    s64 start = *at, rest = bytes.count - start;
    const u8 *p = bytes.data + start;
    // A file whose bytes are a start of gzip's two first bytes is gzip cut
    // short, not something else.
    bool magic = rest >= 2 ? p[0] == 0x1f && p[1] == 0x8b : rest == 1 && p[0] == 0x1f;
    if (!magic) return str(first ? "it isn't gzip-compressed" : "it has bytes after its compressed data that aren't gzip");
    if (rest < 10) return str(gzip_cut_short);
    if (p[2] != 8) return string_printf(a, "it's compressed with method %d, and rig reads only deflate, method 8", p[2]);
    u8 flags = p[3];
    if (flags & RESERVED) return str("its header sets a flag gzip reserves");
    *at += 10;
    if (flags & FEXTRA) {
        if (bytes.count - *at < 2) return str(gzip_cut_short);
        s64 length = read_u16_le(bytes.data + *at);
        *at += 2;
        if (bytes.count - *at < length) return str(gzip_cut_short);
        *at += length;
    }
    if ((flags & FNAME) && !gzip_skip_text(bytes, at)) return str(gzip_cut_short);
    if ((flags & FCOMMENT) && !gzip_skip_text(bytes, at)) return str(gzip_cut_short);
    if (flags & FHCRC) {
        // The low 16 bits of the CRC-32 of the header before it.
        if (bytes.count - *at < 2) return str(gzip_cut_short);
        u32 header_crc = crc32(string_slice(bytes, start, *at - start)) & 0xffff;
        if (header_crc != read_u16_le(bytes.data + *at)) return str("its header's CRC-16 doesn't match the header");
        *at += 2;
    }
    return String{};
}

bool gzip_unpack(Arena *a, String bytes, u64 limit, String *out, String *why) {
    Array<u8> data = {};
    String fault = {};
    s64 at = 0;
    do {
        fault = gzip_read_header(a, bytes, &at, at == 0);
        if (fault.count) break;

        // The member's data. Its stream can't reach back into the members
        // before it: inflate starts its window where this member's output
        // starts.
        s64 start = data.count, used;
        const char *damage;
        if (!inflate(string_slice(bytes, at, bytes.count - at), &used, limit, &data, &damage)) {
            if (damage == inflate_cut_short) fault = str(gzip_cut_short);
            else if (damage == inflate_too_big) {
                fault = string_printf(a, "it unpacks to more than " STR_FMT ", which rig doesn't unpack",
                                      STR_ARG(archive_size_text(a, limit)));
            } else fault = string_printf(a, "its compressed data is damaged: %s", damage);
            break;
        }
        at += used;

        if (bytes.count - at < 8) {
            fault = str(gzip_cut_short);
            break;
        }
        String unpacked = {data.data + start, data.count - start};
        if (crc32(unpacked) != read_u32_le(bytes.data + at)) {
            fault = str("its CRC-32 doesn't match what it unpacks to");
            break;
        }
        if ((u32)unpacked.count != read_u32_le(bytes.data + at + 4)) {
            fault = str("the size it records doesn't match what it unpacks to");
            break;
        }
        at += 8;
    } while (at < bytes.count);

    if (fault.count) {
        array_free(&data);
        *why = fault;
        return false;
    }
    *out = string_copy(a, String{data.data, data.count});
    array_free(&data);
    *why = String{};
    return true;
}
