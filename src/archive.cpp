// archive.cpp: reading a library's .tar.gz (see archive.h): inflate, gzip
// around it, tar inside it with the rules for its entries, and the tree
// hash of the files it holds.

#include "archive.h"

#include "case_folding.h"  // CASE_FOLD_RUNS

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
    if (length != (~complement & 0xffff)) {
        return inflate_fail(s, "a stored block's length and its complement don't match");
    }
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
static const u16 inflate_length_bases[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                             31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const u8 inflate_length_extra_bits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};

// The distances distance symbols 0 to 29 stand for, the same way: up to
// 32768 back, deflate's window.
static const u16 inflate_distance_bases[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,   25,
                                               33,   49,   65,   97,   129,  193,   257,   385,   513,  769,
                                               1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
static const u8 inflate_distance_extra_bits[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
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
        if (symbol >= 29) {
            return inflate_fail(s, "a block uses literal/length code 286 or 287, which deflate doesn't define");
        }
        u32 length = inflate_length_bases[symbol] + inflate_bits(s, inflate_length_extra_bits[symbol]);
        int d = huffman_decode(s, distances);
        if (s->why) return;
        if (d >= 30) return inflate_fail(s, "a block uses distance code 30 or 31, which deflate doesn't define");
        u32 distance = inflate_distance_bases[d] + inflate_bits(s, inflate_distance_extra_bits[d]);
        if (s->why) return;
        if ((s64)distance > s->out->count - s->start) {
            return inflate_fail(s, "a back-reference reaches before the start");
        }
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
static const u8 inflate_code_length_order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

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
    for (int i = 0; i < code_length_count; i++) lengths[inflate_code_length_order[i]] = (u8)inflate_bits(s, 3);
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
// Sizes in messages

String archive_size_text(Arena *a, u64 bytes) {
    if (bytes != 0 && bytes % (1ull << 30) == 0) return string_printf(a, "%llu GiB", (unsigned long long)(bytes >> 30));
    if (bytes != 0 && bytes % (1ull << 20) == 0) return string_printf(a, "%llu MiB", (unsigned long long)(bytes >> 20));
    if (bytes != 0 && bytes % 1024 == 0) return string_printf(a, "%llu KiB", (unsigned long long)(bytes >> 10));
    if (bytes == 1) return str("1 byte");
    return string_printf(a, "%llu bytes", (unsigned long long)bytes);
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

static const char gzip_cut_short[] = "it's cut short";

static u32 gzip_read_u16(const u8 *p) {
    return (u32)p[0] | (u32)p[1] << 8;
}

static u32 gzip_read_u32(const u8 *p) {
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
    if (!magic) {
        return str(first ? "it isn't gzip-compressed" : "it has bytes after its compressed data that aren't gzip");
    }
    if (rest < 10) return str(gzip_cut_short);
    if (p[2] != 8) {
        return string_printf(a, "it's compressed with method %d, and rig reads only deflate, method 8", p[2]);
    }
    u8 flags = p[3];
    if (flags & RESERVED) return str("its header sets a flag gzip reserves");
    *at += 10;
    if (flags & FEXTRA) {
        if (bytes.count - *at < 2) return str(gzip_cut_short);
        s64 length = gzip_read_u16(bytes.data + *at);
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
        if (header_crc != gzip_read_u16(bytes.data + *at)) return str("its header's CRC-16 doesn't match the header");
        *at += 2;
    }
    return String{};
}

// The data is unpacked into an array on the heap, after room for the
// arena's record of it, and then handed to the arena as it is
// (arena_adopt), never copied: a copy would hold the archive's bytes, up
// to 1 GiB, twice at once.
bool gzip_unpack(Arena *a, String bytes, u64 limit, String *out, String *why) {
    Array<u8> data = {};
    for (s64 i = 0; i < ARENA_ADOPT_ROOM; i++) array_add(&data, 0);
    limit += (u64)ARENA_ADOPT_ROOM;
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
                                      STR_ARG(archive_size_text(a, limit - (u64)ARENA_ADOPT_ROOM)));
            } else fault = string_printf(a, "its compressed data is damaged: %s", damage);
            break;
        }
        at += used;

        if (bytes.count - at < 8) {
            fault = str(gzip_cut_short);
            break;
        }
        String unpacked = {data.data + start, data.count - start};
        if (crc32(unpacked) != gzip_read_u32(bytes.data + at)) {
            fault = str("its CRC-32 doesn't match what it unpacks to");
            break;
        }
        if ((u32)unpacked.count != gzip_read_u32(bytes.data + at + 4)) {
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
    *out = arena_adopt(a, &data);
    *why = String{};
    return true;
}

// ---------------------------------------------------------------------------
// tar (POSIX ustar and pax, and GNU tar's)
//
// A tar archive is a series of 512-byte blocks: each entry is a header
// block, then its data padded with zeros to a whole block. A zero block
// ends the archive (POSIX asks for two; one is enough to know), and so
// does the end of the data at a block's end. The header holds text and
// octal numbers at fixed places:
//
//   0    name, 100 bytes          156  type, 1 byte
//   124  size, 12 bytes, octal    157  the name a link points to
//   148  checksum, 8 bytes        257  magic, 8 bytes with the version
//   345  prefix, 155 bytes (POSIX only)
//
// The rest (mode, owner, time) rig doesn't use. A name past 100 bytes is
// written in one of three ways: POSIX's prefix field, the path up to a '/'
// with the name field after it; a pax 'x' header before the entry, whose
// data holds records, "LENGTH KEY=VALUE\n", `path` among them; or GNU's
// 'L' entry before it, whose data is the name. git archive writes the
// first two (and a pax 'g' header first, the commit's id in a comment),
// GNU tar the last, and bsdtar pax headers with a time in them.

// How an entry's name is shown in a message: as it is, but for the bytes
// that would garble the message or the terminal, which are written as C
// writes them: \n, \t, \r, \0, and \xHH for the other control characters
// (C0's, DEL, and C1's, U+0080 to U+009F, C2 80 to C2 9F in UTF-8, which
// some terminals act on: U+009B starts an escape sequence) and for each
// byte that isn't part of a UTF-8 character. A backslash is shown as it is.
static String archive_shown_name(Arena *a, String name) {
    // Each byte is at most 4 of the result, and snprintf's zero 1 more.
    u8 *out = arena_new_array<u8>(a, 4 * name.count + 1);
    s64 n = 0;
    for (s64 i = 0; i < name.count;) {
        u8 c = name.data[i];
        int length = utf8_length(name, i);
        bool c1 = c == 0xc2 && length == 2 && name.data[i + 1] < 0xa0;
        if (length > 0 && c >= 0x20 && c != 0x7f && !c1) {
            memcpy(out + n, name.data + i, (size_t)length);
            n += length;
            i += length;
            continue;
        }
        const char *named = c == '\n' ? "\\n" : c == '\t' ? "\\t" : c == '\r' ? "\\r" : c == 0 ? "\\0" : nullptr;
        if (named) {
            memcpy(out + n, named, 2);
            n += 2;
        } else {
            n += snprintf((char *)out + n, 5, "\\x%02x", c);
        }
        i++;
    }
    return String{out, n};
}

static u8 ascii_lower(u8 c) {
    return c >= 'A' && c <= 'Z' ? (u8)(c - 'A' + 'a') : c;
}

// Whether a and b are the same but for ASCII letters' case: for the
// devices' names, which are ASCII.
static bool ascii_equal_folded(String a, String b) {
    if (a.count != b.count) return false;
    for (s64 i = 0; i < a.count; i++) {
        if (ascii_lower(a.data[i]) != ascii_lower(b.data[i])) return false;
    }
    return true;
}

// The code point `c` with its case folded, by Unicode's simple case
// folding (case_folding.h): É as é, Σ and ς as σ, K as k, and ı as i. Two
// names that fold to one are refused together (tar_check_paths), on every
// host. That's more pairs than NTFS takes for one: it compares names in
// upper case, by a table of its own, which keeps ı and i, ς and σ, ſ and
// s, and K and the Kelvin sign apart, though they fold alike. But every
// pair it takes for one folds alike, so each is refused, and refusing the
// rest too keeps the archives that unpack the same on every host, and on
// other file systems that ignore case. ASCII's letters fold to their
// lower case at once; any other code point by a binary search of the
// table's runs.
static u32 fold_code_point(u32 c) {
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
    s64 low = 0, high = (s64)(sizeof CASE_FOLD_RUNS / sizeof CASE_FOLD_RUNS[0]) - 1;
    while (low <= high) {
        s64 middle = (low + high) / 2;
        const Case_Fold_Run &run = CASE_FOLD_RUNS[middle];
        if (c < run.first) {
            high = middle - 1;
        } else if (c > run.last) {
            low = middle + 1;
        } else {
            return (c - run.first) % run.step == 0 ? (u32)((s64)c + run.delta) : c;
        }
    }
    return c;
}

// The code point that starts at s.data[*at], moving *at past it. The
// paths it's given are UTF-8 (tar_take_entry has checked them), but a
// byte that starts no character is taken as itself, so it never reads
// past the end.
static u32 utf8_next(String s, s64 *at) {
    u32 c = s.data[*at];
    if (c < 0x80) {
        (*at)++;
        return c;
    }
    int length = utf8_length(s, *at);
    if (length <= 1) {
        (*at)++;
        return c;
    }
    c &= length == 2 ? 0x1f : length == 3 ? 0x0f : 0x07;
    for (int i = 1; i < length; i++) c = c << 6 | (s.data[*at + i] & 0x3f);
    *at += length;
    return c;
}

// The bytes the code point `c` is in UTF-8, at most 4, written to `out`,
// when it isn't null: their count.
static int utf8_put(u32 c, u8 *out) {
    if (c < 0x80) {
        if (out) out[0] = (u8)c;
        return 1;
    }
    int length = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (out) {
        for (int i = length - 1; i > 0; i--) {
            out[i] = (u8)(0x80 | (c & 0x3f));
            c >>= 6;
        }
        out[0] = (u8)((length == 2 ? 0xc0 : length == 3 ? 0xe0 : 0xf0) | c);
    }
    return length;
}

// Whether `segment` has the form of a short name, which Windows gives a
// file whose name isn't one already (on volumes that keep them, as the
// system's drive does): at most 8 characters, the last of them '~' and
// digits, then, after a dot, an extension of at most 3 characters and no
// dot: LONGFI~1.RIG for longfilename.rig, LONGDI~1 for longdirectory.
// Windows opens the file by either name, so such a segment beside the
// file it names would write that file twice; which file a short name
// names is up to the volume, so any segment of the form is refused.
static bool looks_like_short_name(String segment) {
    s64 dot = 0;
    while (dot < segment.count && segment.data[dot] != '.') dot++;
    s64 base_characters = 0, extension_characters = 0;
    for (s64 i = 0; i < dot; i++) base_characters += (segment.data[i] & 0xc0) != 0x80;
    for (s64 i = dot + 1; i < segment.count; i++) {
        if (segment.data[i] == '.') return false;
        extension_characters += (segment.data[i] & 0xc0) != 0x80;
    }
    if (base_characters > 8 || extension_characters > 3) return false;
    s64 digits = dot;
    while (digits > 0 && segment.data[digits - 1] >= '0' && segment.data[digits - 1] <= '9') digits--;
    return digits < dot && digits > 0 && segment.data[digits - 1] == '~';
}

// Whether Windows can hold `segment`, one non-empty segment of a path with
// no backslash in it (the caller refuses that first, with its own reason),
// as a file's or a directory's name. It can't when the name has a control
// character or one of : * ? " < > | (a colon would also make C:x a drive
// and x:y a stream); when it ends in a dot or a space, which Windows
// drops, so x. would be written as x; or when its part before the first
// dot, spaces at its end dropped, is a device's name in any case: CON,
// PRN, AUX, NUL, COM1 to COM9 and LPT1 to LPT9, and COM and LPT with a
// superscript 1, 2 or 3, which Windows takes for those too; or CONIN$ and
// CONOUT$, which open the console as CON does. NUL.tar.gz and "con .rig"
// are the device, so writing them would write nothing, or to a serial
// port.
static bool windows_holds(String segment) {
    for (s64 i = 0; i < segment.count; i++) {
        u8 c = segment.data[i];
        if (c < 0x20 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
    }
    u8 last = segment.data[segment.count - 1];
    if (last == '.' || last == ' ') return false;

    s64 stem = 0;
    while (stem < segment.count && segment.data[stem] != '.') stem++;
    while (stem > 0 && segment.data[stem - 1] == ' ') stem--;
    String name = string_slice(segment, 0, stem);
    const char *const devices[] = {"con", "prn", "aux", "nul", "conin$", "conout$"};
    for (const char *device : devices) {
        if (ascii_equal_folded(name, str(device))) return false;
    }
    if (name.count < 4) return true;
    String head = string_slice(name, 0, 3), number = string_slice(name, 3, name.count - 3);
    if (!ascii_equal_folded(head, str("com")) && !ascii_equal_folded(head, str("lpt"))) return true;
    if (number.count == 1 && number.data[0] >= '1' && number.data[0] <= '9') return false;
    // ¹ is U+00B9, ² U+00B2 and ³ U+00B3: C2 B9, C2 B2 and C2 B3 in UTF-8.
    if (number.count == 2 && number.data[0] == 0xc2 &&
        (number.data[1] == 0xb9 || number.data[1] == 0xb2 || number.data[1] == 0xb3)) {
        return false;
    }
    return true;
}

// A path tar_files has taken, one for each file and each directory entry,
// kept until every entry is read to check the paths against each other.
// The directories a path passes through, listed or not, aren't kept apart:
// they're the starts of the paths, which the checks compare too, since
// files in A/x and a/y are refused as much as files A and a are. So what's
// kept grows with the entries, never with how deep their paths go.
struct Tar_Path {
    String path;  // below the top directory
    String name;  // the archive's name for it, its entry's
    s64 order;    // its entry's place in the archive: of equal paths, the earlier sorts first
    bool file;
    String key;   // what it's sorted by (tar_sort_keys), while tar_check_paths sorts
};

// What tar_files keeps from one header to the next.
struct Tar_Reader {
    Arena *a;
    // What the pax and GNU headers before an entry said of it: its name,
    // from a pax `path` record or an 'L' entry (pax's wins, as in GNU
    // tar), and its size, from a pax `size` record. The entry uses them up.
    bool has_pax_path, has_long_name, has_pax_size, pax_size_too_big;
    String pax_path, long_name;
    u64 pax_size;
    // The top directory, once an entry has given it, and that entry's name
    // for a message about another top.
    bool has_top;
    String top, top_entry;
    s64 entries;  // the files and directories read so far
    Array<Tar_Path> paths;
};

// The largest size rig reads, 2^62 bytes: far past anything an archive it
// unpacks holds (ARCHIVE_MAX_BYTES), and small enough that rounding it up
// to whole blocks can't wrap.
static const u64 TAR_MAX_SIZE = 1ull << 62;

// The longest entry name rig reads, in bytes, its top directory and any
// empty and "." segments included: Linux's PATH_MAX, a bound on what rig
// reads and shows, checked as soon as the name is read.
static const s64 TAR_MAX_PATH = 4096;

// The longest path below the top directory rig takes, in bytes: 3072, a
// bound every host can write. The file is written at CACHE/TEMPORARY/PATH
// (cache.h), and Linux holds that whole path to PATH_MAX, 4096 bytes with
// its zero byte; the temporary directory's name takes up to about 190
// (cache_partial_name), so a path within this bound is written on Linux
// whenever the cache's own path is under about 800 bytes. Windows holds
// paths of up to 32,767 characters as rig reaches them (os_windows.cpp),
// far past it. With no such bound, a path a little short of 4096 bytes
// would install on Windows and not on Linux; this one is the same on both
// hosts, so a tree installs on both or on neither. A cache deep enough
// that the system can't write a path all the same is reported when the
// files are written out, before anything is installed.
static const s64 TAR_MAX_TREE_PATH = 3072;

// The longest segment rig takes, in bytes: Linux's NAME_MAX. A segment
// within it is within NTFS's limit too, 255 UTF-16 units, since no
// character takes more units of UTF-16 than bytes of UTF-8. A longer one
// would be written on one host and not the other.
static const s64 TAR_MAX_SEGMENT = 255;

// A header's text field: its bytes up to its first zero byte, or all of
// them when it fills the field.
static String tar_text(const u8 *field, s64 width) {
    s64 count = 0;
    while (count < width && field[count] != 0) count++;
    return String{field, count};
}

// A header's octal number field: spaces, octal digits, then zero bytes or
// spaces to the field's end (tools differ in which, and some fill the
// field with digits). No digits is 0. False when the field holds anything
// else. Twelve octal digits, the most a field has, can't overflow.
static bool tar_octal(const u8 *field, s64 width, u64 *value) {
    s64 i = 0;
    while (i < width && field[i] == ' ') i++;
    u64 v = 0;
    while (i < width && field[i] >= '0' && field[i] <= '7') v = v * 8 + (u64)(field[i++] - '0');
    for (; i < width; i++) {
        if (field[i] != 0 && field[i] != ' ') return false;
    }
    *value = v;
    return true;
}

// Whether a header's checksum field matches its bytes: their sum, with
// the checksum field itself taken as eight spaces. POSIX sums the bytes as
// unsigned numbers; some old tars summed them as signed ones, which
// differs when a name has bytes from 0x80 up, so either is taken, as GNU
// tar and bsdtar take either.
static bool tar_checksum_matches(const u8 *header) {
    u64 recorded;
    if (!tar_octal(header + 148, 8, &recorded)) return false;
    s64 unsigned_sum = 0, signed_sum = 0;
    for (int i = 0; i < 512; i++) {
        u8 c = i >= 148 && i < 156 ? (u8)' ' : header[i];
        unsigned_sum += c;
        signed_sum += (s8)c;
    }
    return (s64)recorded == unsigned_sum || (s64)recorded == signed_sum;
}

// Why a pax header named `name` is refused when tar_pax_records can't read
// its records.
static String tar_pax_malformed(Arena *a, String name) {
    return string_printf(a, "the pax header '" STR_FMT "' is malformed", STR_ARG(archive_shown_name(a, name)));
}

// Reads a pax 'x' header's records, `data`, into what the next entry
// takes: `path` and `size`. An empty value takes back what an earlier
// record said, as POSIX has it. Other keys (times, owners, linkpath) are
// ignored. `name` is the header's own name, for the message when a record
// isn't LENGTH KEY=VALUE\n, with LENGTH the record's own length in
// decimal, its digits and line break included, or a size isn't a number.
static String tar_pax_records(Tar_Reader *r, String name, String data) {
    for (s64 at = 0; at < data.count;) {
        s64 length = 0, i = at;
        while (i < data.count && data.data[i] >= '0' && data.data[i] <= '9') {
            length = length * 10 + (data.data[i++] - '0');
            if (length > data.count) return tar_pax_malformed(r->a, name);
        }
        if (i == at || i == data.count || data.data[i] != ' ') return tar_pax_malformed(r->a, name);
        // The line break that ends the record must come after the space.
        s64 end = at + length - 1;
        if (length > data.count - at || end <= i || data.data[end] != '\n') return tar_pax_malformed(r->a, name);
        String record = string_slice(data, i + 1, end - (i + 1));
        s64 equals = 0;
        while (equals < record.count && record.data[equals] != '=') equals++;
        if (equals == 0 || equals == record.count) return tar_pax_malformed(r->a, name);
        String key = string_slice(record, 0, equals);
        String value = string_slice(record, equals + 1, record.count - equals - 1);
        if (string_eq(key, str("path"))) {
            r->has_pax_path = value.count > 0;
            r->pax_path = value;
        } else if (string_eq(key, str("size"))) {
            // A number that would pass TAR_MAX_SIZE / 10 before its next
            // digit is held at TAR_MAX_SIZE + 1, and its digits are still
            // checked, so it can't wrap round to a small one.
            u64 size = 0;
            for (s64 k = 0; k < value.count; k++) {
                u8 c = value.data[k];
                if (c < '0' || c > '9') return tar_pax_malformed(r->a, name);
                size = size > TAR_MAX_SIZE / 10 ? TAR_MAX_SIZE + 1 : size * 10 + (u64)(c - '0');
            }
            r->has_pax_size = value.count > 0;
            r->pax_size = size;
            r->pax_size_too_big = size > TAR_MAX_SIZE;
        }
        at += length;
    }
    return String{};
}

// Takes the entry `name`, a file with `data` or a directory, applying
// archive.h's rules for its path: the empty string, or why it's refused.
// The file goes in *files, and its path in r->paths, for tar_check_paths.
// The entry that is the top directory itself is passed over.
static String tar_take_entry(Tar_Reader *r, String name, bool directory, String data, Array<Archive_File> *files) {
    Arena *a = r->a;
    const char *one_top = "rig takes archives whose files are all in one directory, as a tag's archive is";
    s64 order = r->entries++;
    if (name.count && name.data[0] == '/') {
        return string_printf(a, "'" STR_FMT "' is an absolute path", STR_ARG(archive_shown_name(a, name)));
    }
    // ".." anywhere, the top included, before anything else: it's what an
    // archive that means harm writes.
    for (s64 start = 0; start <= name.count;) {
        s64 end = start;
        while (end < name.count && name.data[end] != '/') end++;
        if (string_eq(string_slice(name, start, end - start), str(".."))) {
            return string_printf(a, "'" STR_FMT "' reaches outside the archive with '..'",
                                 STR_ARG(archive_shown_name(a, name)));
        }
        start = end + 1;
    }

    // The top directory: the first segment, the same for every entry. Its
    // name isn't checked further, since it's removed from every path and
    // never written.
    s64 slash = 0;
    while (slash < name.count && name.data[slash] != '/') slash++;
    if (slash == name.count && !directory) {
        return string_printf(a, "'" STR_FMT "' is outside the archive's top directory; %s",
                             STR_ARG(archive_shown_name(a, name)), one_top);
    }
    String top = string_slice(name, 0, slash);
    if (!r->has_top) {
        r->has_top = true;
        r->top = top;
        r->top_entry = name;
    } else if (!string_eq(top, r->top)) {
        return string_printf(a, "'" STR_FMT "' and '" STR_FMT "' are in two top directories; %s",
                             STR_ARG(archive_shown_name(a, r->top_entry)), STR_ARG(archive_shown_name(a, name)),
                             one_top);
    }

    // The path below the top, its empty and "." segments dropped, each one
    // left checked. It's never longer than the name.
    u8 *path = arena_new_array<u8>(a, name.count);
    s64 count = 0;
    for (s64 start = slash + 1; start <= name.count;) {
        s64 end = start;
        while (end < name.count && name.data[end] != '/') end++;
        String segment = string_slice(name, start, end - start);
        start = end + 1;
        if (segment.count == 0 || string_eq(segment, str("."))) continue;
        if (!utf8_valid(segment)) {
            return string_printf(a, "'" STR_FMT "' isn't UTF-8", STR_ARG(archive_shown_name(a, name)));
        }
        for (s64 i = 0; i < segment.count; i++) {
            if (segment.data[i] == '\\') {
                return string_printf(a, "'" STR_FMT "' holds a backslash, which Windows takes for a separator",
                                     STR_ARG(archive_shown_name(a, name)));
            }
        }
        if (!windows_holds(segment)) {
            return string_printf(a, "'" STR_FMT "' has a name Windows can't hold",
                                 STR_ARG(archive_shown_name(a, name)));
        }
        if (looks_like_short_name(segment)) {
            return string_printf(a,
                                 "'" STR_FMT "' has the form of a Windows short name (8.3), which can name another "
                                 "file",
                                 STR_ARG(archive_shown_name(a, name)));
        }
        if (segment.count > TAR_MAX_SEGMENT) {
            return string_printf(a, "'" STR_FMT "' has a name longer than %d bytes, which rig doesn't unpack",
                                 STR_ARG(archive_shown_name(a, name)), (int)TAR_MAX_SEGMENT);
        }
        if (count > 0) path[count++] = '/';
        memcpy(path + count, segment.data, (size_t)segment.count);
        count += segment.count;
    }

    if (count == 0) {
        // The top directory itself, as "t/", "./" or "t/./": passed over. A
        // file there ("t/.") is a file at the top.
        if (directory) return String{};
        return string_printf(a, "'" STR_FMT "' is outside the archive's top directory; %s",
                             STR_ARG(archive_shown_name(a, name)), one_top);
    }
    // Its start is shown, as of a name past TAR_MAX_PATH.
    if (count > TAR_MAX_TREE_PATH) {
        return string_printf(a,
                             "'" STR_FMT "...' is a path longer than %d bytes below its top directory, which rig "
                             "doesn't unpack",
                             STR_ARG(archive_shown_name(a, string_slice(name, 0, 100))), (int)TAR_MAX_TREE_PATH);
    }
    array_add(&r->paths, Tar_Path{String{path, count}, name, order, !directory, {}});
    if (!directory) array_add(files, Archive_File{String{path, count}, data});
    return String{};
}

// Gives each path its key, what it sorts by, in the arena: its bytes, with
// each '/' a zero byte, which no path holds (windows_holds refuses control
// characters), so '/' sorts below every other character; with `fold`, its
// characters' case folded first (fold_code_point), and written back in
// UTF-8. UTF-8's bytes sort as its code points do, so keys compared by
// their bytes sort as the paths' characters, and each path is folded once,
// here, rather than at each of the sort's comparisons. Folding keeps '/'
// as it is and makes no other character '/' or a zero byte, so a key has
// a segment for each of its path's, between zero bytes.
static void tar_sort_keys(Arena *a, Tar_Path *paths, s64 count, bool fold) {
    s64 total = 0;
    for (s64 i = 0; i < count; i++) {
        String path = paths[i].path;
        if (!fold) {
            total += path.count;
            continue;
        }
        for (s64 at = 0; at < path.count;) total += utf8_put(fold_code_point(utf8_next(path, &at)), nullptr);
    }
    u8 *out = arena_new_array<u8>(a, total ? total : 1);
    for (s64 i = 0; i < count; i++) {
        String path = paths[i].path;
        u8 *key = out;
        for (s64 at = 0; at < path.count;) {
            u32 c = fold ? fold_code_point(utf8_next(path, &at)) : path.data[at++];
            if (c == '/') {
                *out++ = 0;
            } else {
                out += utf8_put(c, out);
            }
        }
        paths[i].key = String{key, out - key};
    }
}

// Orders paths by their keys (tar_sort_keys), then by their entries'
// order. So a directory's paths come right after it, before any path that
// only starts like it: a/b after a, but before a-b and a.b; and, with the
// keys folded, paths that differ only in case come together too.
static int compare_tar_paths(const void *x, const void *y) {
    const Tar_Path *p = (const Tar_Path *)x, *q = (const Tar_Path *)y;
    s64 both = p->key.count < q->key.count ? p->key.count : q->key.count;
    int order = both ? memcmp(p->key.data, q->key.data, (size_t)both) : 0;
    if (order) return order < 0 ? -1 : 1;
    if (p->key.count != q->key.count) return p->key.count < q->key.count ? -1 : 1;
    return p->order < q->order ? -1 : p->order > q->order;
}

// The part of the entry name `name` that gives its path's first `count`
// bytes, which end at a segment's end: the whole name for the whole path,
// else the name up to that segment, its top and the empty and "."
// segments tar_take_entry dropped included.
static String tar_name_up_to(String name, String path, s64 count) {
    if (count == path.count) return name;
    s64 start = 0;
    while (start < name.count && name.data[start] != '/') start++;
    s64 taken = 0;
    for (start++; start <= name.count;) {
        s64 end = start;
        while (end < name.count && name.data[end] != '/') end++;
        String segment = string_slice(name, start, end - start);
        if (segment.count && !string_eq(segment, str("."))) {
            taken += (taken ? 1 : 0) + segment.count;
            if (taken >= count) return string_slice(name, 0, end);
        }
        start = end + 1;
    }
    return name;
}

// The checks of every path against the others, once all are read, by
// sorting them: equal paths come together, each directory's paths right
// after it, and, sorted with case ignored, paths whose starts differ only
// in case. A path may be a directory many times over (a directory may be
// listed more than once), which is no fault; it may be a file once, and
// not a file and a directory both, listed or with paths under it. The
// empty string when they're all right, else the first fault in the sorted
// order.
static String tar_check_paths(Tar_Reader *r) {
    Arena *a = r->a;
    Tar_Path *paths = r->paths.data;
    s64 count = r->paths.count;
    if (count == 0) return String{};
    // The keys, each sort's in turn, in an arena of the call's own.
    Arena keys = arena_make();
    String fault = {};
    tar_sort_keys(&keys, paths, count, false);
    qsort(paths, (size_t)count, sizeof(Tar_Path), compare_tar_paths);
    for (s64 i = 0; i < count && !fault.count;) {
        const Tar_Path *file = nullptr;
        bool directory = false;
        s64 end = i;
        for (; end < count && string_eq(paths[end].path, paths[i].path); end++) {
            if (!paths[end].file) {
                directory = true;
            } else if (file) {
                fault = string_printf(a, "'" STR_FMT "' is in the archive twice",
                                      STR_ARG(archive_shown_name(a, paths[end].name)));
                break;
            } else {
                file = &paths[end];
            }
        }
        if (fault.count) break;
        // A path under the file would be the next one.
        if (file && end < count) {
            String under = paths[end].path, path = file->path;
            if (under.count > path.count && under.data[path.count] == '/' &&
                string_eq(string_slice(under, 0, path.count), path)) {
                directory = true;
            }
        }
        if (file && directory) {
            fault = string_printf(a, "'" STR_FMT "' is both a file and a directory",
                                  STR_ARG(archive_shown_name(a, file->name)));
        }
        i = end;
    }
    // In a run of paths whose starts are equal but for case, two
    // neighbours differ there when any two do. Neighbours are compared a
    // segment at a time, as long as their segments are equal but for case,
    // which their folded keys' segments say: the first that differs in
    // case is the fault, the two paths up to it its names. Two segments
    // equal but for case may differ in their bytes' count (the Kelvin sign
    // is 3 bytes, the k it folds to 1), so each path and each key is
    // walked on its own.
    if (!fault.count) {
        arena_reset(&keys);
        tar_sort_keys(&keys, paths, count, true);
        qsort(paths, (size_t)count, sizeof(Tar_Path), compare_tar_paths);
    }
    for (s64 i = 1; i < count && !fault.count; i++) {
        String p = paths[i - 1].path, q = paths[i].path, p_key = paths[i - 1].key, q_key = paths[i].key;
        s64 p_start = 0, q_start = 0, p_key_start = 0, q_key_start = 0;
        while (p_start < p.count && q_start < q.count) {
            s64 p_end = p_start, q_end = q_start, p_key_end = p_key_start, q_key_end = q_key_start;
            while (p_end < p.count && p.data[p_end] != '/') p_end++;
            while (q_end < q.count && q.data[q_end] != '/') q_end++;
            while (p_key_end < p_key.count && p_key.data[p_key_end] != 0) p_key_end++;
            while (q_key_end < q_key.count && q_key.data[q_key_end] != 0) q_key_end++;
            String folded_x = string_slice(p_key, p_key_start, p_key_end - p_key_start);
            String folded_y = string_slice(q_key, q_key_start, q_key_end - q_key_start);
            if (!string_eq(folded_x, folded_y)) break;
            String x = string_slice(p, p_start, p_end - p_start), y = string_slice(q, q_start, q_end - q_start);
            if (!string_eq(x, y)) {
                String first = tar_name_up_to(paths[i - 1].name, p, p_end);
                String second = tar_name_up_to(paths[i].name, q, q_end);
                fault = string_printf(a, "'" STR_FMT "' and '" STR_FMT "' differ only in case",
                                      STR_ARG(archive_shown_name(a, first)), STR_ARG(archive_shown_name(a, second)));
                break;
            }
            p_start = p_end + 1;
            q_start = q_end + 1;
            p_key_start = p_key_end + 1;
            q_key_start = q_key_end + 1;
        }
    }
    // The keys are gone with their arena.
    for (s64 i = 0; i < count; i++) paths[i].key = {};
    arena_free(&keys);
    return fault;
}

// Reads the archive's headers, one after another, to its end, taking each
// file and directory as tar_take_entry does: the empty string, or why the
// archive is refused.
static String tar_read(Tar_Reader *r, String tar, Array<Archive_File> *files) {
    Arena *a = r->a;
    String previous = {};  // the last header's name, for a block after it that isn't one
    for (s64 at = 0; at < tar.count;) {
        if (tar.count - at < 512) return str(at == 0 ? "it isn't a tar archive" : "it's cut short");
        const u8 *header = tar.data + at;
        bool zero = true;
        for (int i = 0; i < 512 && zero; i++) zero = header[i] == 0;
        if (zero) break;

        // POSIX's magic is "ustar" and a zero byte, then the version, "00";
        // GNU's is "ustar  " and a zero byte, across both fields.
        bool posix = memcmp(header + 257, "ustar", 6) == 0;
        bool gnu = memcmp(header + 257, "ustar  ", 8) == 0;
        if (!posix && !gnu) {
            if (at == 0) return str("it isn't a tar archive");
            return string_printf(a, "it has a block that isn't a tar header after '" STR_FMT "'",
                                 STR_ARG(archive_shown_name(a, previous)));
        }

        // The entry's name: the header's own, after POSIX's prefix, which
        // GNU uses for other things; for a file or a directory, the one a
        // pax header or an 'L' entry before it gave, if one did.
        u8 type = header[156];
        bool meta = type == 'x' || type == 'g' || type == 'L' || type == 'K';
        String name = tar_text(header, 100);
        String prefix = posix ? tar_text(header + 345, 155) : String{};
        if (prefix.count) name = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(prefix), STR_ARG(name));
        String own_name = name;
        if (!meta && r->has_pax_path) name = r->pax_path;
        else if (!meta && r->has_long_name) name = r->long_name;
        // A pax record or an 'L' entry could make a name of most of the
        // archive, which no host can create, and which would cost memory
        // many times its size to check and to show. Its start is shown.
        if (name.count > TAR_MAX_PATH) {
            return string_printf(a, "'" STR_FMT "...' is a path longer than %d bytes, which rig doesn't unpack",
                                 STR_ARG(archive_shown_name(a, string_slice(name, 0, 100))), (int)TAR_MAX_PATH);
        }
        previous = name;
        if (!tar_checksum_matches(header)) {
            return string_printf(a, "the header of '" STR_FMT "' has a wrong checksum",
                                 STR_ARG(archive_shown_name(a, name)));
        }

        // The entry's size: a pax header's, else the header's own in
        // octal. A size field whose first byte has its high bit set is
        // GNU's base-256, for sizes past the 8 GiB eleven octal digits
        // hold, which is far past what rig unpacks.
        u64 size;
        bool from_pax = !meta && r->has_pax_size;
        if (from_pax ? r->pax_size_too_big : (header[124] & 0x80) != 0) {
            return string_printf(a, "'" STR_FMT "' is larger than rig unpacks", STR_ARG(archive_shown_name(a, name)));
        }
        if (from_pax) {
            size = r->pax_size;
        } else if (!tar_octal(header + 124, 12, &size)) {
            return string_printf(a, "the header of '" STR_FMT "' has a size that isn't an octal number",
                                 STR_ARG(archive_shown_name(a, name)));
        }
        // The data and its padding to a whole block must be there: the
        // padding rounds the size up, so it's past the room whenever the
        // size is.
        u64 room = (u64)(tar.count - at - 512);
        u64 padded = (size + 511) & ~511ull;
        if (padded > room) {
            return string_printf(a, "it's cut short, in '" STR_FMT "'", STR_ARG(archive_shown_name(a, name)));
        }
        String data = string_slice(tar, at + 512, (s64)size);
        at += 512 + (s64)padded;

        if (type == 'x') {
            String fault = tar_pax_records(r, own_name, data);
            if (fault.count) return fault;
            continue;
        }
        if (type == 'L') {
            // GNU's long name, ending in a zero byte.
            r->has_long_name = true;
            r->long_name = tar_text(data.data, data.count);
            continue;
        }
        // A pax global header applies to every entry after it, and holds
        // nothing rig uses (git archive's is the commit's id); 'K' is a
        // long link target, for a link, which is refused anyway.
        if (type == 'g' || type == 'K') continue;

        // A file or a directory, or an entry that is refused: what the
        // headers before it said was for it alone.
        r->has_pax_path = r->has_long_name = r->has_pax_size = r->pax_size_too_big = false;
        const char *refused = type == '1'                  ? "a hard link"
                              : type == '2'                ? "a symbolic link"
                              : type == '3' || type == '4' ? "a device"
                              : type == '6'                ? "a pipe"
                                                           : nullptr;
        if (refused) {
            return string_printf(a, "'" STR_FMT "' is %s; rig unpacks only files and directories",
                                 STR_ARG(archive_shown_name(a, name)), refused);
        }
        // '0' is a file, and so are V7 tar's zero byte and '7', a
        // "contiguous" file, which no system makes differently; a file
        // whose name ends in '/' is V7's directory.
        bool directory = type == '5';
        if (!directory && type != '0' && type != 0 && type != '7') {
            return string_printf(a, "'" STR_FMT "' is an entry of type '" STR_FMT
                                    "'; rig unpacks only files and directories",
                                 STR_ARG(archive_shown_name(a, name)),
                                 STR_ARG(archive_shown_name(a, String{&header[156], 1})));
        }
        if (name.count && name.data[name.count - 1] == '/') directory = true;
        String fault = tar_take_entry(r, name, directory, data, files);
        if (fault.count) return fault;
    }
    return String{};
}

bool tar_files(Arena *a, String tar, Array<Archive_File> *files, String *why) {
    Tar_Reader r = {};
    r.a = a;
    s64 first = files->count;
    String fault = tar_read(&r, tar, files);
    if (!fault.count) fault = tar_check_paths(&r);
    array_free(&r.paths);
    if (fault.count) {
        files->count = first;
        *why = fault;
        return false;
    }
    *why = String{};
    return true;
}

bool archive_files(Arena *a, String bytes, Array<Archive_File> *files, String *why) {
    String tar;
    if (!gzip_unpack(a, bytes, ARCHIVE_MAX_BYTES, &tar, why)) return false;
    return tar_files(a, tar, files, why);
}

// ---------------------------------------------------------------------------
// The tree hash

static int compare_tree_hash_lines(const void *x, const void *y) {
    const Tree_Hash_Line *p = (const Tree_Hash_Line *)x, *q = (const Tree_Hash_Line *)y;
    s64 n = p->path.count < q->path.count ? p->path.count : q->path.count;
    int c = n ? memcmp(p->path.data, q->path.data, (size_t)n) : 0;
    if (c) return c;
    return p->path.count < q->path.count ? -1 : p->path.count > q->path.count;
}

String tree_hash(Arena *a, Array<Archive_File> files) {
    Array<Tree_Hash_Line> lines = {};
    for (s64 i = 0; i < files.count; i++) {
        Tree_Hash_Line line = {files[i].path, {}};
        sha256(files[i].data, line.digest);
        array_add(&lines, line);
    }
    String checksum = tree_hash_lines(a, lines);
    array_free(&lines);
    return checksum;
}

String tree_hash_lines(Arena *a, Array<Tree_Hash_Line> lines) {
    Tree_Hash_Line *sorted = arena_new_array<Tree_Hash_Line>(a, lines.count);
    if (lines.count) memcpy(sorted, lines.data, (size_t)lines.count * sizeof(Tree_Hash_Line));
    qsort(sorted, (size_t)lines.count, sizeof(Tree_Hash_Line), compare_tree_hash_lines);

    // The lines sha256sum prints, "HEX  PATH\n", hashed one after another.
    Sha256 hash;
    sha256_begin(&hash);
    for (s64 i = 0; i < lines.count; i++) {
        sha256_add(&hash, hex_lower(a, sorted[i].digest, 32));
        sha256_add(&hash, str("  "));
        sha256_add(&hash, sorted[i].path);
        sha256_add(&hash, str("\n"));
    }
    u8 digest[32];
    sha256_end(&hash, digest);
    return string_printf(a, "sha256-" STR_FMT, STR_ARG(hex_lower(a, digest, 32)));
}
