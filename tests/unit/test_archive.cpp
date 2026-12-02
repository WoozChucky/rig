// test_archive.cpp: reading a library's archive (issue #253): Rig's own
// inflate, and gzip around it. The archives are made by
// tests/archive_writer.cpp, except GIT_FIXTURE, which is git archive's.

#include "test.h"

#include "../../src/archive.h"

// The bytes `hex` spells, two hex digits a byte, in the arena.
static String from_hex(Arena *a, const char *hex) {
    s64 count = (s64)strlen(hex) / 2;
    u8 *bytes = arena_new_array<u8>(a, count);
    for (s64 i = 0; i < count; i++) {
        unsigned value = 0;
        sscanf(hex + 2 * i, "%2x", &value);
        bytes[i] = (u8)value;
    }
    return String{bytes, count};
}

// inflate of `in` into a new array, its output copied into the arena; the
// array is freed either way. *why is set when it fails.
static bool inflate_into(Arena *a, String in, u64 limit, String *out, s64 *used, const char **why) {
    Array<u8> bytes = {};
    *why = nullptr;
    bool ok = inflate(in, used, limit, &bytes, why);
    *out = string_copy(a, String{bytes.data, bytes.count});
    array_free(&bytes);
    return ok;
}

// Raw deflate streams and what they inflate to, made by zlib (Python's
// zlib.compressobj with wbits -15): a stored block, a block with the fixed
// Huffman codes, one with back-references that overlap the bytes they copy
// (3 bytes from 2 back, and 72 from 15 back, so the copy reads what it has
// just written), and a single literal copied with distance 1.
struct Deflate_Vector {
    const char *hex;
    const char *text;
};

static const Deflate_Vector DEFLATE_VECTORS[] = {
    {"011800e7ff68656c6c6f2c2068656c6c6f2c2068656c6c6f207269670a", "hello, hello, hello rig\n"},
    {"cb48cdc9c9d751c840a2148a32d3b900", "hello, hello, hello rig\n"},
    {"4b4acc034285a4c4bc14284d2d2e1700",
     "banana bandana banana bandana banana bandana banana bandana banana bandana banana bandana \n"},
    {"4b040200", "aaaa"},
};

TEST(inflate_blocks) {
    Arena a = arena_make();
    for (const Deflate_Vector &vector : DEFLATE_VECTORS) {
        String in = from_hex(&a, vector.hex), out;
        s64 used = -1;
        const char *why;
        CHECK(inflate_into(&a, in, ARCHIVE_MAX_BYTES, &out, &used, &why));
        CHECK_STR(out, vector.text);
        CHECK_EQ(used, in.count);
    }

    // The output is added to what the array already holds, and `used`
    // leaves out whatever follows the stream (gzip's trailer, there).
    Array<u8> bytes = {};
    array_add(&bytes, '>');
    s64 used = -1;
    const char *why = nullptr;
    String in = from_hex(&a, "4b04020012345678");
    CHECK(inflate(in, &used, ARCHIVE_MAX_BYTES, &bytes, &why));
    CHECK_STR((String{bytes.data, bytes.count}), ">aaaa");
    CHECK_EQ(used, 4);
    array_free(&bytes);
    arena_free(&a);
}

TEST(inflate_refusals) {
    Arena a = arena_make();
    // A back-reference before any output (zlib: "invalid distance too far
    // back"); block type 3, which deflate leaves undefined; a stored block
    // whose NLEN isn't its LEN's complement. Each with its reason in place
    // of the text.
    const Deflate_Vector bad[] = {
        {"030200", "a back-reference reaches before the start"},
        {"07", "a block has type 3, which deflate reserves"},
        {"011800e8ff68656c6c6f2c2068656c6c6f2c2068656c6c6f207269670a",
         "a stored block's length and its complement don't match"},
    };
    for (const Deflate_Vector &vector : bad) {
        String out;
        s64 used;
        const char *why;
        CHECK(!inflate_into(&a, from_hex(&a, vector.hex), ARCHIVE_MAX_BYTES, &out, &used, &why));
        CHECK_STR(why, vector.text);
    }

    // A stream's start is where its own output starts: bytes already in the
    // array, a gzip file's earlier members', are no window to copy from.
    Array<u8> bytes = {};
    array_add(&bytes, 'x');
    array_add(&bytes, 'y');
    array_add(&bytes, 'z');
    s64 used;
    const char *why = nullptr;
    CHECK(!inflate(from_hex(&a, "030200"), &used, ARCHIVE_MAX_BYTES, &bytes, &why));
    CHECK_STR(why, "a back-reference reaches before the start");
    array_free(&bytes);

    // Every proper prefix of a good stream, the empty one included, ends
    // before its last block does.
    for (const Deflate_Vector &vector : DEFLATE_VECTORS) {
        String in = from_hex(&a, vector.hex);
        for (s64 count = 0; count < in.count; count++) {
            String out;
            const char *prefix_why;
            CHECK(!inflate_into(&a, string_slice(in, 0, count), ARCHIVE_MAX_BYTES, &out, &used, &prefix_why));
            CHECK_STR(prefix_why, "the data ends before its last block does");
        }
    }
    arena_free(&a);
}

TEST(inflate_limit) {
    // The banana stream unpacks to 91 bytes: a limit of 91 holds them, and
    // one of 90 or 10 doesn't. The limit counts the bytes the array held
    // before too.
    Arena a = arena_make();
    String in = from_hex(&a, DEFLATE_VECTORS[2].hex), out;
    s64 used;
    const char *why;
    CHECK(!inflate_into(&a, in, 10, &out, &used, &why));
    CHECK_STR(why, "it unpacks to more than its limit");
    CHECK(!inflate_into(&a, in, 90, &out, &used, &why));
    CHECK(inflate_into(&a, in, 91, &out, &used, &why));

    Array<u8> bytes = {};
    array_add(&bytes, '>');
    CHECK(!inflate(in, &used, 91, &bytes, &why));
    array_free(&bytes);

    // Each of the banana stream's limits runs out on a literal. A copy is
    // checked too, before it's made, since copies are what unpack a few
    // bytes to a great many: "aaaa" is the literal a and a copy of 3, which
    // a limit of 3 stops and one of 4 holds.
    in = from_hex(&a, DEFLATE_VECTORS[3].hex);
    CHECK(!inflate_into(&a, in, 3, &out, &used, &why));
    CHECK_STR(why, "it unpacks to more than its limit");
    CHECK(inflate_into(&a, in, 4, &out, &used, &why));
    arena_free(&a);
}

// --- Dynamic Huffman blocks, written bit by bit ---

// Deflate's bits, packed from each byte's least significant bit up.
struct Bit_Writer {
    Array<u8> bytes;
    int used;  // bits of the last byte taken, 8 when it's full
};

// `value`'s low `count` bits, least significant first: how deflate writes
// every number but a Huffman code.
static void put_bits(Bit_Writer *w, u32 value, int count) {
    for (int i = 0; i < count; i++) {
        if (w->bytes.count == 0 || w->used == 8) {
            array_add(&w->bytes, 0);
            w->used = 0;
        }
        w->bytes.data[w->bytes.count - 1] |= (u8)(((value >> i) & 1) << w->used);
        w->used++;
    }
}

// A Huffman code of `length` bits, its most significant bit first, as
// deflate writes codes.
static void put_code(Bit_Writer *w, u32 code, int length) {
    for (int i = length - 1; i >= 0; i--) put_bits(w, (code >> i) & 1, 1);
}

// A dynamic block's header: BFINAL set, BTYPE 2, then HLIT, HDIST and
// HCLEN as the counts minus 257, 1 and 4, and the code length code's
// lengths, three bits each, in deflate's order 16 17 18 0 8 7 9 6 10 5 11
// 4 12 3 13 2 14 1 15.
static void put_dynamic_header(Bit_Writer *w, int literals, int distances, int count, const u8 *lengths) {
    put_bits(w, 1, 1);
    put_bits(w, 2, 2);
    put_bits(w, (u32)(literals - 257), 5);
    put_bits(w, (u32)(distances - 1), 5);
    put_bits(w, (u32)(count - 4), 4);
    for (int i = 0; i < count; i++) put_bits(w, lengths[i], 3);
}

// A dynamic block whose literal/length and distance codes have `lengths`:
// `literals` of them, then `distances`, each 0, 1 or 2. The code length
// code has four codes of 2 bits: 0 is 00, 1 is 01, 2 is 10 and 18, a run
// of 11 to 138 zeros, is 11.
static void put_dynamic_block(Bit_Writer *w, const u8 *lengths, int literals, int distances) {
    // 18 is third in deflate's order, 0 fourth, 2 sixteenth, 1 eighteenth.
    const u8 code_lengths[18] = {0, 0, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2};
    put_dynamic_header(w, literals, distances, 18, code_lengths);
    int total = literals + distances;
    for (int i = 0; i < total;) {
        int zeros = 0;
        while (i + zeros < total && zeros < 138 && lengths[i + zeros] == 0) zeros++;
        if (zeros >= 11) {
            put_code(w, 3, 2);
            put_bits(w, (u32)(zeros - 11), 7);
            i += zeros;
        } else {
            put_code(w, lengths[i], 2);
            i++;
        }
    }
}

// A stored block: BFINAL, BTYPE 0, the rest of the byte padding, then LEN,
// NLEN and the bytes.
static void put_stored(Bit_Writer *w, String bytes, bool last) {
    put_bits(w, last ? 1 : 0, 1);
    put_bits(w, 0, 2);
    put_bits(w, 0, 8 - w->used);
    put_bits(w, (u32)bytes.count, 16);
    put_bits(w, (u32)bytes.count ^ 0xffff, 16);
    for (s64 i = 0; i < bytes.count; i++) put_bits(w, bytes.data[i], 8);
}

// Whether inflate takes the written stream; its reason in *why when not.
static bool inflate_written(Bit_Writer *w, const char **why) {
    Array<u8> out = {};
    s64 used;
    *why = nullptr;
    bool ok = inflate(String{w->bytes.data, w->bytes.count}, &used, ARCHIVE_MAX_BYTES, &out, why);
    array_free(&out);
    array_free(&w->bytes);
    *w = {};
    return ok;
}

TEST(inflate_dynamic_codes) {
    Bit_Writer w = {};
    const char *why;

    // The one exception to a complete code: a code of a single length-1
    // code, here the literal/length code's end of block alone and one
    // distance code, which zlib and puff both take. The code length code
    // gives 1 length 1, 0 and 18 length 2 (codes 0, 10 and 11): two runs of
    // zeros for literals 0-255, then 1 for 256 and 1 for the distance. The
    // data is the end of block, code 0.
    const u8 one_code[18] = {0, 0, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    put_dynamic_header(&w, 257, 1, 18, one_code);
    put_code(&w, 3, 2);
    put_bits(&w, 127, 7);  // 18: 11 + 127 = 138 zeros
    put_code(&w, 3, 2);
    put_bits(&w, 107, 7);  // 18: 118 zeros
    put_code(&w, 0, 1);    // 1
    put_code(&w, 0, 1);    // 1
    put_code(&w, 0, 1);    // the end of block
    CHECK(inflate_written(&w, &why));

    // More than 286 literal and length codes, or more than 30 distance
    // codes, refused as soon as the counts are read.
    const u8 none[4] = {};
    put_dynamic_header(&w, 287, 1, 4, none);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block has more than 286 literal/length codes");
    put_dynamic_header(&w, 257, 31, 4, none);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block has more than 30 distance codes");

    // A code length code that is over-subscribed (three codes of length 1),
    // or incomplete (one): the code length code has no exception.
    const u8 three[4] = {1, 1, 1, 0};
    put_dynamic_header(&w, 257, 1, 4, three);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's code length code is over-subscribed");
    const u8 one[4] = {1, 0, 0, 0};
    put_dynamic_header(&w, 257, 1, 4, one);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's code length code is incomplete");

    // The literal/length and distance codes, over-subscribed (three codes of
    // 1 bit) or incomplete: a single code of 2 bits, which the exception
    // doesn't cover, or two. Every block here has one distance code of 1
    // bit, or a literal/length code of 'a' and the end of block, 1 bit each.
    u8 lengths[258 + 3] = {};
    lengths['a'] = lengths['b'] = lengths[256] = lengths[257] = 1;
    put_dynamic_block(&w, lengths, 257, 1);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's literal/length code is over-subscribed");
    memset(lengths, 0, sizeof lengths);
    lengths[256] = 2;
    lengths[257] = 1;
    put_dynamic_block(&w, lengths, 257, 1);
    put_code(&w, 0, 2);  // the end of block
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's literal/length code is incomplete");
    lengths['a'] = 2;
    put_dynamic_block(&w, lengths, 257, 1);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's literal/length code is incomplete");

    memset(lengths, 0, sizeof lengths);
    lengths['a'] = lengths[256] = 1;
    lengths[257] = lengths[258] = lengths[259] = 1;
    put_dynamic_block(&w, lengths, 257, 3);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's distance code is over-subscribed");
    lengths[257] = 2;
    put_dynamic_block(&w, lengths, 257, 1);
    put_code(&w, 1, 1);  // the end of block
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's distance code is incomplete");
    lengths[258] = 2;
    put_dynamic_block(&w, lengths, 257, 2);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's distance code is incomplete");

    // Bits that start no code: 1 where the end of block is the only code,
    // 0, and a length where the distance code has no codes at all. The
    // second block's codes are 257 (length 3) 0, 'a' 10 and the end of
    // block 11. Each is followed by zeros enough for the longest code.
    memset(lengths, 0, sizeof lengths);
    lengths[256] = lengths[257] = 1;
    put_dynamic_block(&w, lengths, 257, 1);
    put_code(&w, 1, 1);
    put_bits(&w, 0, 16);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block uses a code its Huffman code doesn't have");
    memset(lengths, 0, sizeof lengths);
    lengths['a'] = lengths[256] = 2;
    lengths[257] = 1;
    put_dynamic_block(&w, lengths, 258, 1);
    put_code(&w, 2, 2);  // 'a'
    put_code(&w, 0, 1);  // length 3, then its distance
    put_bits(&w, 0, 16);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block uses a code its Huffman code doesn't have");

    // 16, repeat the previous length, as the first length. The code length
    // code is 0 and 16, length 1 each: 0 is code 0, 16 code 1.
    const u8 zero_and_16[4] = {1, 0, 0, 1};
    put_dynamic_header(&w, 257, 1, 4, zero_and_16);
    put_code(&w, 1, 1);
    put_bits(&w, 0, 2);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block repeats a code length before giving one");

    // Runs of zeros past the 258 lengths the header counts: 138 + 138. The
    // code is 0 and 18, length 1 each.
    const u8 zero_and_18[4] = {0, 0, 1, 1};
    put_dynamic_header(&w, 257, 1, 4, zero_and_18);
    put_code(&w, 1, 1);
    put_bits(&w, 127, 7);
    put_code(&w, 1, 1);
    put_bits(&w, 127, 7);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block repeats code lengths past the number it gives");

    // Every length zero, 138 + 120: a literal/length code with no end of
    // block, which no block could ever finish with.
    put_dynamic_header(&w, 257, 1, 4, zero_and_18);
    put_code(&w, 1, 1);
    put_bits(&w, 127, 7);
    put_code(&w, 1, 1);
    put_bits(&w, 109, 7);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block's literal/length code has no end of block");

    // The fixed codes have codes for literal/length 286 and 287 and for
    // distances 30 and 31, which deflate doesn't define: 286 is the 8-bit
    // 11000110, and distance 30 the 5-bit 11110, after a literal and length
    // code 257 (7 bits, 0000001: length 3).
    put_bits(&w, 1, 1);
    put_bits(&w, 1, 2);
    put_code(&w, 0xc6, 8);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block uses literal/length code 286 or 287, which deflate doesn't define");
    put_bits(&w, 1, 1);
    put_bits(&w, 1, 2);
    put_code(&w, 0x30 + 'a', 8);  // literals 0-143 are 00110000 and up
    put_code(&w, 1, 7);
    put_code(&w, 30, 5);
    CHECK(!inflate_written(&w, &why));
    CHECK_STR(why, "a block uses distance code 30 or 31, which deflate doesn't define");
}

TEST(inflate_dynamic_code_limits) {
    // The most codes a dynamic block may have, 286 literal/length codes and
    // 30 distance codes. The literal/length code is 'a' 0, the end of block
    // 10 and 285 (length 258) 11; the distance code is 0 (distance 1) 0 and
    // 29 1. The data is 'a', 96 copies of 258 from 1 back, which make 24769
    // bytes, then one of 258 from 24577 back, distance code 29 with its 13
    // extra bits 0, the nearest it stands for: 25027 a's. Both streams here
    // were checked with zlib (Python's zlib.decompress, wbits -15).
    Arena a = arena_make();
    Bit_Writer w = {};
    String out;
    s64 used;
    const char *why;
    u8 lengths[286 + 30] = {};
    lengths['a'] = 1;
    lengths[256] = lengths[285] = 2;
    lengths[286] = lengths[286 + 29] = 1;
    put_dynamic_block(&w, lengths, 286, 30);
    put_code(&w, 0, 1);  // 'a'
    for (int i = 0; i < 96; i++) {
        put_code(&w, 3, 2);  // 285
        put_code(&w, 0, 1);  // distance 1
    }
    put_code(&w, 3, 2);
    put_code(&w, 1, 1);   // distance code 29
    put_bits(&w, 0, 13);  // 24577 + 0
    put_code(&w, 2, 2);   // the end of block
    CHECK(inflate_into(&a, String{w.bytes.data, w.bytes.count}, ARCHIVE_MAX_BYTES, &out, &used, &why));
    CHECK_EQ(out.count, 25027);
    s64 not_a = 0;
    for (s64 i = 0; i < out.count; i++) not_a += out.data[i] != 'a';
    CHECK_EQ(not_a, 0);
    array_free(&w.bytes);
    w = {};

    // The longest codes, 15 bits. The literal/length code has lengths 1 to
    // 14 for symbols 0, 12, ..., 156, and 15 for 168 and the end of block:
    // complete, with 168 the 15-bit 111111111111110, 156 the 14-bit
    // 11111111111110, 0 the 1-bit 0 and the end of block 111111111111111.
    // The distance code is one code of 1 bit. The code length code has 16
    // codes of 4 bits: lengths 1 to 15 are 0000 to 1110, and 18, a run of
    // 11 to 138 zeros, is 1111; 16, 17 and 0 have none. The data is 168, 0
    // and 156, then the end of block.
    const u8 code_lengths[19] = {0, 0, 4, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4};
    put_dynamic_header(&w, 257, 1, 19, code_lengths);
    for (int k = 0; k < 15; k++) {
        put_code(&w, (u32)k, 4);  // symbol 12 * k: length k + 1
        put_code(&w, 15, 4);
        put_bits(&w, k < 14 ? 0 : 76, 7);  // 11 zeros, and 87 after 168
    }
    put_code(&w, 14, 4);  // the end of block: length 15
    put_code(&w, 0, 4);   // the distance: length 1
    put_code(&w, 0x7ffe, 15);
    put_code(&w, 0, 1);
    put_code(&w, 0x3ffe, 14);
    put_code(&w, 0x7fff, 15);
    CHECK(inflate_into(&a, String{w.bytes.data, w.bytes.count}, ARCHIVE_MAX_BYTES, &out, &used, &why));
    CHECK_EQ(out.count, 3);
    if (out.count == 3) {
        CHECK_EQ(out.data[0], 168);
        CHECK_EQ(out.data[1], 0);
        CHECK_EQ(out.data[2], 156);
    }
    array_free(&w.bytes);
    arena_free(&a);
}

TEST(inflate_several_blocks) {
    // Blocks one after another, to the one marked last: a fixed block "hi",
    // whose 26 bits end partway through a byte, a stored block ", " whose
    // length starts at the next byte, and a fixed block "rig" after it,
    // whose bits start on a byte again.
    Arena a = arena_make();
    Bit_Writer w = {};
    put_bits(&w, 0, 1);
    put_bits(&w, 1, 2);
    put_code(&w, 0x30 + 'h', 8);  // literals 0-143 are 00110000 and up
    put_code(&w, 0x30 + 'i', 8);
    put_code(&w, 0, 7);  // the end of block
    put_stored(&w, str(", "), false);
    put_bits(&w, 1, 1);
    put_bits(&w, 1, 2);
    put_code(&w, 0x30 + 'r', 8);
    put_code(&w, 0x30 + 'i', 8);
    put_code(&w, 0x30 + 'g', 8);
    put_code(&w, 0, 7);
    String out;
    s64 used;
    const char *why;
    CHECK(inflate_into(&a, String{w.bytes.data, w.bytes.count}, ARCHIVE_MAX_BYTES, &out, &used, &why));
    CHECK_STR(out, "hi, rig");
    CHECK_EQ(used, w.bytes.count);
    array_free(&w.bytes);

    // deflate_stored writes a block for each 65535 bytes: 65545 are two.
    u8 *data = arena_new_array<u8>(&a, 65545);
    for (s64 i = 0; i < 65545; i++) data[i] = (u8)(i * 7 % 251);
    String deflated = deflate_stored(&a, String{data, 65545});
    CHECK(inflate_into(&a, deflated, ARCHIVE_MAX_BYTES, &out, &used, &why));
    CHECK(string_eq(out, String{data, 65545}));
    CHECK_EQ(used, deflated.count);
    arena_free(&a);
}

TEST(inflate_every_length_and_distance) {
    // Every length symbol, 257 to 285, and every distance code, 0 to 29,
    // each once with its extra bits all 0 and once all 1, the shortest and
    // the longest it stands for: so every entry of inflate's four tables is
    // used, and its ends checked. The copies reach back into 33000 bytes of
    // a stored block, which an LCG makes, so a wrong length or distance
    // copies other bytes. The extra bits' counts are worked out here from
    // the RFC's pattern, not taken from inflate's tables. What the stream
    // unpacks to was checked with zlib (Python's zlib.decompress, wbits
    // -15): 36702 bytes, whose CRC-32 is 84ffc69d.
    Arena a = arena_make();
    Bit_Writer w = {};
    u8 *history = arena_new_array<u8>(&a, 33000);
    u32 x = 1;
    for (int i = 0; i < 33000; i++) {
        x = x * 1103515245u + 12345u;
        history[i] = (u8)(x >> 16);
    }
    put_stored(&w, String{history, 33000}, false);
    put_bits(&w, 1, 1);
    put_bits(&w, 1, 2);
    for (u32 ones = 0; ones < 2; ones++) {
        for (int i = 0; i < 30; i++) {
            // Length symbol 257 + l: the first 8 have no extra bits, then 4
            // each have 1 to 5, and 285 none. Its fixed code is 7 bits from
            // 0000001 up to 279, then 8 bits from 11000000.
            int l = i % 29;
            int length_extra = l < 8 || l == 28 ? 0 : (l - 4) / 4;
            if (257 + l < 280) put_code(&w, (u32)(1 + l), 7);
            else put_code(&w, (u32)(0xc0 + 257 + l - 280), 8);
            put_bits(&w, ones * ((1u << length_extra) - 1), length_extra);
            // Distance code i, 5 bits: the first 4 have no extra bits, then
            // 2 each have 1 to 13.
            int distance_extra = i < 4 ? 0 : (i - 2) / 2;
            put_code(&w, (u32)i, 5);
            put_bits(&w, ones * ((1u << distance_extra) - 1), distance_extra);
        }
    }
    put_code(&w, 0, 7);  // the end of block
    String out;
    s64 used;
    const char *why;
    CHECK(inflate_into(&a, String{w.bytes.data, w.bytes.count}, ARCHIVE_MAX_BYTES, &out, &used, &why));
    CHECK_EQ(out.count, 36702);
    CHECK_EQ(crc32(out), 0x84ffc69du);
    CHECK_EQ(used, w.bytes.count);
    array_free(&w.bytes);
    arena_free(&a);
}

// --- gzip ---

// `git archive --format=tar.gz --prefix=rig-fixture-v1.0.0/ v1.0.0`, git
// 2.53, of a repository made so (user.name and user.email set first, which
// change only the commit id, in the archive's global header):
//
//   printf 'x :: 1;\n' > module.rig; : > empty.rig
//   mkdir src; printf 'y :: 2;\n' > src/b.rig; chmod +x src/b.rig
//   N=110 n's; P=95 p's; mkdir -p src/$N src/deep/$P
//   printf 'z :: 3;\n' > src/$N/long.rig
//   printf 'w :: 4;\n' > src/deep/$P/prefixed.rig
//   git add -A
//   GIT_AUTHOR_DATE=2026-11-30T00:00:00Z GIT_COMMITTER_DATE=2026-11-30T00:00:00Z git commit -m fixture
//   git tag v1.0.0
//
// 490 bytes, which unpack to 10240: a pax global header (the commit id), a
// pax `path` header for the src/nnn.../ directory, whose last segment
// doesn't fit ustar's name field, the src/deep/ppp.../ directory's and the
// two long files' paths split into ustar's prefix and name fields, and the
// rest plain ustar entries. Its first deflate block has dynamic Huffman
// codes. The tree's checksum is
// sha256-1062065e84fbab43e48e9713ca4b2a7168fce51521778a7666c89e76bb346add.
static const u8 GIT_FIXTURE[] = {
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0xed, 0x99, 0xdf, 0x6e, 0x82, 0x30,
    0x14, 0xc6, 0xb9, 0xde, 0x53, 0xf0, 0x02, 0x62, 0xff, 0x9c, 0xb6, 0xe0, 0xe2, 0xb3, 0x98, 0x02,
    0x45, 0x4d, 0x40, 0x08, 0xe2, 0x86, 0x7b, 0xfa, 0x15, 0xbd, 0x43, 0xd1, 0xc9, 0x0a, 0x0b, 0xa3,
    0xbf, 0x1b, 0x8c, 0x35, 0x69, 0x0f, 0x1f, 0xdf, 0x77, 0x8e, 0xa1, 0x90, 0xf5, 0x66, 0x9b, 0xe6,
    0xa1, 0x4c, 0x37, 0x3b, 0x25, 0x63, 0x55, 0x3a, 0xe6, 0x41, 0x1a, 0xce, 0xf9, 0xe5, 0xaa, 0x69,
    0x5f, 0xf5, 0x22, 0x38, 0x98, 0x51, 0x44, 0x31, 0xe5, 0xe4, 0xf2, 0x3d, 0x06, 0x86, 0xa8, 0xb3,
    0x1d, 0xe0, 0x2c, 0x37, 0x9c, 0x8e, 0x95, 0x2c, 0xf5, 0x96, 0x65, 0x9e, 0x57, 0x8f, 0x7e, 0xf7,
    0x6c, 0xbd, 0x5d, 0xdc, 0x44, 0x60, 0xc4, 0x8d, 0xf2, 0x2c, 0x53, 0x87, 0x6a, 0xed, 0x47, 0xe0,
    0x23, 0x44, 0x83, 0x84, 0x49, 0x41, 0xa2, 0x10, 0xe2, 0x08, 0x14, 0x25, 0x09, 0x26, 0x04, 0x82,
    0x30, 0x94, 0x8c, 0x4b, 0x1a, 0x6a, 0x99, 0xc8, 0xdb, 0x5f, 0x9f, 0xd9, 0x62, 0x8e, 0x72, 0xbf,
    0x5d, 0x24, 0xfb, 0xba, 0x3a, 0x95, 0x6a, 0xf1, 0x81, 0x3d, 0xe4, 0xa1, 0xa5, 0xf1, 0x3d, 0x1a,
    0x3f, 0x08, 0xc1, 0xba, 0xfd, 0xaf, 0x3f, 0xb7, 0xfd, 0x8f, 0x29, 0x38, 0xcc, 0xf8, 0x49, 0xee,
    0x30, 0x73, 0xff, 0xdf, 0xd1, 0x5f, 0x65, 0x45, 0x75, 0xf6, 0xf4, 0x82, 0xa9, 0x3d, 0xae, 0xf9,
    0x0f, 0xaf, 0xe8, 0xcf, 0x04, 0xa7, 0xce, 0x28, 0x37, 0xd1, 0xea, 0xdf, 0xd6, 0x3f, 0xcb, 0xe3,
    0x53, 0xaa, 0x0c, 0x3e, 0x00, 0x4f, 0xf5, 0xc7, 0x37, 0xfa, 0x73, 0x8c, 0xad, 0xfe, 0x63, 0x50,
    0xbb, 0xab, 0x95, 0x8b, 0xdf, 0x6d, 0x4f, 0x9f, 0x29, 0x77, 0xfc, 0x7f, 0x2c, 0x23, 0xb3, 0x33,
    0x40, 0x9f, 0xfe, 0x2f, 0x08, 0xb5, 0xfd, 0x7f, 0x04, 0x3a, 0xf4, 0x0f, 0x4d, 0xf7, 0xff, 0x87,
    0xfa, 0xdf, 0xe6, 0x3f, 0xe3, 0x80, 0x6d, 0xfe, 0x8f, 0xc0, 0xb9, 0xc9, 0x7f, 0x62, 0xf3, 0x7f,
    0xae, 0x74, 0xf8, 0x3f, 0x56, 0xaa, 0x30, 0xd6, 0x04, 0x7a, 0xe4, 0xbf, 0xf6, 0x3f, 0xb2, 0xf9,
    0x3f, 0x02, 0xc5, 0xb0, 0x5c, 0x9e, 0xa1, 0xd7, 0xf5, 0x07, 0x02, 0x7c, 0xe2, 0xfa, 0x3f, 0x30,
    0x96, 0xd9, 0x02, 0x7e, 0x47, 0x51, 0x2a, 0x7d, 0x4a, 0x15, 0x9b, 0xec, 0xf7, 0x6d, 0x9a, 0xfb,
    0xf1, 0xda, 0xff, 0x3f, 0x00, 0xa1, 0xf5, 0x9f, 0x74, 0xff, 0x7f, 0x14, 0xac, 0x03, 0x9b, 0xee,
    0x95, 0xf2, 0x3f, 0x9b, 0xfe, 0x0f, 0xb6, 0xff, 0xcf, 0x15, 0x81, 0x7c, 0xe9, 0x8b, 0x20, 0x49,
    0x04, 0x85, 0x20, 0x24, 0x32, 0x12, 0x71, 0x94, 0x24, 0x58, 0xfa, 0x0c, 0x73, 0x86, 0x78, 0x10,
    0x25, 0x01, 0x62, 0x71, 0xa8, 0xbc, 0x42, 0xd6, 0x7d, 0x5f, 0x10, 0x5d, 0xfd, 0xdf, 0xfd, 0xfe,
    0x87, 0x90, 0xb6, 0xff, 0x09, 0xe2, 0x88, 0x3b, 0xb5, 0xf9, 0x72, 0x6f, 0x99, 0x79, 0xff, 0xc7,
    0x00, 0x6e, 0x21, 0xab, 0xdd, 0xba, 0x23, 0xaf, 0x0e, 0xa3, 0xb2, 0xb4, 0x39, 0x34, 0x32, 0x3f,
    0xf6, 0x7f, 0x2c, 0x2b, 0xd9, 0x73, 0x8f, 0x1e, 0xf3, 0xbf, 0x00, 0x36, 0xf1, 0xf9, 0x6f, 0x22,
    0xa4, 0xf9, 0x61, 0x3b, 0xe4, 0xec, 0xd7, 0xd0, 0x63, 0xfe, 0xd3, 0xf1, 0xff, 0x3f, 0xe7, 0xbf,
    0x71, 0xf3, 0xf4, 0x79, 0xf9, 0x5f, 0xcd, 0xfc, 0x47, 0xed, 0xfc, 0x67, 0xb1, 0x58, 0x2c, 0x73,
    0xe3, 0x1b, 0xbd, 0x60, 0x97, 0xcf, 0x00, 0x28, 0x00, 0x00,
};

static String git_fixture() {
    return String{GIT_FIXTURE, (s64)sizeof GIT_FIXTURE};
}

TEST(gzip_reads_git_archive) {
    Arena a = arena_make();
    String out, why;
    CHECK(gzip_unpack(&a, git_fixture(), ARCHIVE_MAX_BYTES, &out, &why));
    CHECK_EQ(out.count, 10240);
    // The first tar header's name field: pax_global_header, ending in a
    // zero byte.
    if (out.count >= 18) {
        CHECK_STR(string_slice(out, 0, 17), "pax_global_header");
        CHECK_EQ(out.data[17], 0);
    }
    arena_free(&a);
}

// gzip_unpack's reason for refusing `bytes`, or "" when it takes them.
static String gzip_refusal(Arena *a, String bytes, u64 limit = ARCHIVE_MAX_BYTES) {
    String out, why;
    if (gzip_unpack(a, bytes, limit, &out, &why)) return String{};
    return why;
}

// `bytes` with `with` in place of the byte at `at`.
static String with_byte(Arena *a, String bytes, s64 at, u8 with) {
    String copy = string_copy(a, bytes);
    ((u8 *)copy.data)[at] = with;
    return copy;
}

// `first` then `second`, copied byte for byte: not with string_printf,
// whose %.*s stops at a zero byte, which gzip has plenty of.
static String joined(Arena *a, String first, String second) {
    u8 *bytes = arena_new_array<u8>(a, first.count + second.count);
    memcpy(bytes, first.data, (size_t)first.count);
    memcpy(bytes + first.count, second.data, (size_t)second.count);
    return String{bytes, first.count + second.count};
}

TEST(gzip_header_fields) {
    Arena a = arena_make();
    String text = str("some text\n");
    String deflated = deflate_stored(&a, text);

    // Each optional field, and all four, are read past (FHCRC checked).
    const u8 flags[] = {0, GZIP_FTEXT, GZIP_FEXTRA, GZIP_FNAME, GZIP_FCOMMENT, GZIP_FHCRC,
                        GZIP_FEXTRA | GZIP_FNAME | GZIP_FCOMMENT | GZIP_FHCRC};
    for (u8 flag : flags) {
        String out, why = {};
        CHECK(gzip_unpack(&a, gzip_wrap(&a, deflated, text, flag), ARCHIVE_MAX_BYTES, &out, &why));
        CHECK_STR(out, "some text\n");
        CHECK_STR(why, "");
    }

    // A wrong header CRC (its first byte, right after the 10 fixed bytes),
    // another compression method, each reserved flag, and a trailer that
    // doesn't match: the CRC-32's first byte, then ISIZE's.
    String plain = gzip_wrap(&a, deflated, text, 0);
    String checked = gzip_wrap(&a, deflated, text, GZIP_FHCRC);
    CHECK_STR(gzip_refusal(&a, with_byte(&a, checked, 10, checked.data[10] ^ 1)),
              "its header's CRC-16 doesn't match the header");
    CHECK_STR(gzip_refusal(&a, with_byte(&a, plain, 2, 7)),
              "it's compressed with method 7, and rig reads only deflate, method 8");
    const u8 reserved[] = {0x20, 0x40, 0x80};
    for (u8 flag : reserved) {
        CHECK_STR(gzip_refusal(&a, with_byte(&a, plain, 3, flag)), "its header sets a flag gzip reserves");
    }
    CHECK_STR(gzip_refusal(&a, with_byte(&a, plain, plain.count - 8, plain.data[plain.count - 8] ^ 1)),
              "its CRC-32 doesn't match what it unpacks to");
    CHECK_STR(gzip_refusal(&a, with_byte(&a, plain, plain.count - 4, plain.data[plain.count - 4] ^ 1)),
              "the size it records doesn't match what it unpacks to");

    // Not gzip at all, and gzip that stops early: in the header, in the
    // compressed data, in the trailer.
    CHECK_STR(gzip_refusal(&a, str("hello")), "it isn't gzip-compressed");
    CHECK_STR(gzip_refusal(&a, String{}), "it isn't gzip-compressed");
    CHECK_STR(gzip_refusal(&a, string_slice(plain, 0, 1)), "it's cut short");
    CHECK_STR(gzip_refusal(&a, string_slice(plain, 0, 6)), "it's cut short");
    CHECK_STR(gzip_refusal(&a, string_slice(plain, 0, 14)), "it's cut short");
    CHECK_STR(gzip_refusal(&a, string_slice(plain, 0, plain.count - 1)), "it's cut short");
    // Every proper prefix, from its first byte, with each set of optional
    // fields: so a file can stop in any of them, the extra field's length
    // and bytes, the name, the comment and the header CRC.
    for (u8 flag : flags) {
        String member = gzip_wrap(&a, deflated, text, flag);
        for (s64 count = 1; count < member.count; count++) {
            CHECK_STR(gzip_refusal(&a, string_slice(member, 0, count)), "it's cut short");
        }
    }

    // Two members read as one stream; anything else after a member is
    // refused. A member's back-reference can't reach into the member
    // before it.
    String two = joined(&a, plain, checked);
    String out, why;
    CHECK(gzip_unpack(&a, two, ARCHIVE_MAX_BYTES, &out, &why));
    CHECK_STR(out, "some text\nsome text\n");
    CHECK_STR(gzip_refusal(&a, joined(&a, plain, str("xyz"))), "it has bytes after its compressed data that aren't gzip");
    CHECK_STR(gzip_refusal(&a, joined(&a, plain, gzip_wrap(&a, from_hex(&a, "030200"), str("xxx"), 0))),
              "its compressed data is damaged: a back-reference reaches before the start");

    // The limit, over both members.
    CHECK_STR(gzip_refusal(&a, two, 19), "it unpacks to more than 19 bytes, which rig doesn't unpack");
    CHECK_STR(gzip_refusal(&a, two, 20), "");
    arena_free(&a);
}

TEST(gzip_limit_message) {
    // The limit in the message, in the largest unit that writes it whole:
    // ARCHIVE_MAX_BYTES, which no unit test unpacks, is "1 GiB".
    Arena a = arena_make();
    CHECK_STR(archive_size_text(&a, ARCHIVE_MAX_BYTES), "1 GiB");
    CHECK_STR(archive_size_text(&a, 3ull << 30), "3 GiB");
    CHECK_STR(archive_size_text(&a, 5ull << 20), "5 MiB");
    CHECK_STR(archive_size_text(&a, 2048), "2 KiB");
    CHECK_STR(archive_size_text(&a, 1025), "1025 bytes");
    CHECK_STR(archive_size_text(&a, 1), "1 byte");
    CHECK_STR(archive_size_text(&a, 0), "0 bytes");
    arena_free(&a);
}

TEST(inflate_survives_damage) {
    // Every prefix of a real archive, and the archive with each byte in turn
    // changed three ways (its low bit, its high bit, all its bits), is
    // refused, or, where the change is to what gzip doesn't check (FTEXT,
    // the time, XFL, OS, the padding after the last block), unpacks to what
    // it did before. Never a crash or a failed assertion (string_slice
    // checks its bounds). A read past the end that does neither goes unseen
    // here: inflate and the header are read through pointers, not checked
    // indices, and each prefix is a slice of the whole fixture, whose bytes
    // go on after it. The exact cut-short reasons in inflate_refusals and
    // gzip_header_fields are what show the reading stops at the end.
    Arena keep = arena_make(), a = arena_make();
    String fixture = git_fixture(), original, why;
    CHECK(gzip_unpack(&keep, fixture, ARCHIVE_MAX_BYTES, &original, &why));
    for (s64 count = 0; count < fixture.count; count++) {
        CHECK(gzip_refusal(&a, string_slice(fixture, 0, count)).count > 0);
    }
    const u8 flips[] = {0x01, 0x80, 0xff};
    s64 unchanged = 0;
    for (s64 at = 0; at < fixture.count; at++) {
        for (u8 flip : flips) {
            String out;
            if (gzip_unpack(&a, with_byte(&a, fixture, at, fixture.data[at] ^ flip), ARCHIVE_MAX_BYTES, &out, &why)) {
                CHECK(string_eq(out, original));
                unchanged++;
            } else {
                CHECK(why.count > 0);
            }
        }
        arena_reset(&a);
    }
    // At least FTEXT's flip and every change to the six bytes of the time,
    // XFL and OS.
    CHECK(unchanged >= 19);
    arena_free(&a);
    arena_free(&keep);
}
