// test_archive.cpp: reading a library's archive (issue #253): Rig's own
// inflate, gzip around it, tar inside it with the rules for its entries,
// and the tree hash. The archives are made by tests/archive_writer.cpp,
// except GIT_FIXTURE, which is git archive's.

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
    CHECK_STR(gzip_refusal(&a, joined(&a, plain, str("xyz"))),
              "it has bytes after its compressed data that aren't gzip");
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

// --- The tree hash ---

// The tree hash of `count` files, each a path and its text.
static String hash_of(Arena *a, const char *const (*files)[2], s64 count) {
    Array<Archive_File> list = {};
    for (s64 i = 0; i < count; i++) array_add(&list, Archive_File{str(files[i][0]), str(files[i][1])});
    String hash = tree_hash(a, list);
    array_free(&list);
    return hash;
}

// sha256 of `bytes`, as the 64 lowercase hex digits sha256sum shows.
static String sha256_text(Arena *a, String bytes) {
    u8 digest[32];
    sha256(bytes, digest);
    return hex_lower(a, digest, 32);
}

TEST(tree_hash_vector) {
    // The tree checksum is the SHA-256 of what sha256sum prints for the
    // tree's files, sorted by path: `find . -type f -printf '%P\n' |
    // LC_ALL=C sort | xargs -r -d '\n' sha256sum -- | sha256sum` gives this
    // one.
    // The files' order in the list changes nothing; an empty file counts.
    Arena a = arena_make();
    const char *const tree[3][2] = {{"module.rig", "x :: 1;\n"}, {"a/b.rig", "y\n"}, {"a/empty.rig", ""}};
    const char *const reversed[3][2] = {{"a/empty.rig", ""}, {"a/b.rig", "y\n"}, {"module.rig", "x :: 1;\n"}};
    const char *expected = "sha256-7a97f02e5e505e45632ffbe5b0a162bb767d91ebb06b9af935efe0c8abc0d0ad";
    CHECK_STR(hash_of(&a, tree, 3), expected);
    CHECK_STR(hash_of(&a, reversed, 3), expected);

    // No files: the SHA-256 of nothing.
    CHECK_STR(hash_of(&a, tree, 0), "sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    // Paths are sorted by their bytes, as LC_ALL=C sort does: B (0x42)
    // before a (0x61), whatever a locale's order would be.
    const char *const cased[2][2] = {{"a.rig", "1\n"}, {"B.rig", "2\n"}};
    String lines = string_printf(&a, STR_FMT "  B.rig\n" STR_FMT "  a.rig\n", STR_ARG(sha256_text(&a, str("2\n"))),
                                 STR_ARG(sha256_text(&a, str("1\n"))));
    String by_bytes = string_printf(&a, "sha256-" STR_FMT, STR_ARG(sha256_text(&a, lines)));
    CHECK_STR(hash_of(&a, cased, 2), (const char *)by_bytes.data);

    // The whole path's bytes, not its segments one by one as a directory
    // walk would take them: a-b.rig (0x2d), a.rig (0x2e), then a/b.rig
    // (0x2f). And the list given isn't sorted itself, only a copy of it.
    Array<Archive_File> unsorted = {};
    array_add(&unsorted, Archive_File{str("a/b.rig"), str("3\n")});
    array_add(&unsorted, Archive_File{str("a.rig"), str("2\n")});
    array_add(&unsorted, Archive_File{str("a-b.rig"), str("1\n")});
    lines = string_printf(&a, STR_FMT "  a-b.rig\n" STR_FMT "  a.rig\n" STR_FMT "  a/b.rig\n",
                         STR_ARG(sha256_text(&a, str("1\n"))), STR_ARG(sha256_text(&a, str("2\n"))),
                         STR_ARG(sha256_text(&a, str("3\n"))));
    by_bytes = string_printf(&a, "sha256-" STR_FMT, STR_ARG(sha256_text(&a, lines)));
    CHECK_STR(tree_hash(&a, unsorted), (const char *)by_bytes.data);
    CHECK_STR(unsorted.data[0].path, "a/b.rig");
    CHECK_STR(unsorted.data[1].path, "a.rig");
    CHECK_STR(unsorted.data[2].path, "a-b.rig");
    array_free(&unsorted);
    arena_free(&a);
}

// --- tar ---

TEST(tar_reads_git_archive) {
    // git archive's own archive: a pax global header, which is skipped, a
    // directory named in a pax `path` record (read without it, the entry's
    // name would be its header's, HASH.data, a second top directory), and
    // paths split into ustar's prefix and name fields. Directories aren't
    // listed; the files are, in the archive's order, under the top
    // directory rig-fixture-v1.0.0/, which is removed.
    Arena a = arena_make();
    Array<Archive_File> files = {};
    String why;
    CHECK(archive_files(&a, git_fixture(), &files, &why));
    CHECK_STR(why, "");
    String n110 = {}, p95 = {};
    for (int i = 0; i < 110; i++) n110 = string_printf(&a, STR_FMT "n", STR_ARG(n110));
    for (int i = 0; i < 95; i++) p95 = string_printf(&a, STR_FMT "p", STR_ARG(p95));
    String long_path = string_printf(&a, "src/" STR_FMT "/long.rig", STR_ARG(n110));
    String prefixed_path = string_printf(&a, "src/deep/" STR_FMT "/prefixed.rig", STR_ARG(p95));
    CHECK_EQ(long_path.count, 123);
    CHECK_EQ(prefixed_path.count, 117);
    CHECK_EQ(files.count, 5);
    if (files.count == 5) {
        CHECK_STR(files.data[0].path, "empty.rig");
        CHECK_STR(files.data[0].data, "");
        CHECK_STR(files.data[1].path, "module.rig");
        CHECK_STR(files.data[1].data, "x :: 1;\n");
        CHECK_STR(files.data[2].path, "src/b.rig");
        CHECK_STR(files.data[2].data, "y :: 2;\n");
        CHECK_STR(files.data[3].path, (const char *)prefixed_path.data);
        CHECK_STR(files.data[3].data, "w :: 4;\n");
        CHECK_STR(files.data[4].path, (const char *)long_path.data);
        CHECK_STR(files.data[4].data, "z :: 3;\n");
    }
    CHECK_STR(tree_hash(&a, files), "sha256-1062065e84fbab43e48e9713ca4b2a7168fce51521778a7666c89e76bb346add");
    array_free(&files);

    // archive_files passes on gzip_unpack's reason when it isn't gzip.
    CHECK(!archive_files(&a, str("not gzip"), &files, &why));
    CHECK_STR(why, "it isn't gzip-compressed");
    CHECK_EQ(files.count, 0);
    array_free(&files);
    arena_free(&a);
}

// An entry named `name` of type `type` for tar_build, with its data `data`
// and its link's target `link`, and a POSIX header (`gnu` false).
static Tar_Entry entry(const char *name, char type = '0', const char *data = "", const char *link = "") {
    return Tar_Entry{str(name), type, str(data), str(link), false};
}

// The archive of `count` entries, made by tar_build with no global header.
static String tar_of(Arena *a, const Tar_Entry *entries, s64 count) {
    Array<Tar_Entry> list = {};
    for (s64 i = 0; i < count; i++) array_add(&list, entries[i]);
    String tar = tar_build(a, list, String{});
    array_free(&list);
    return tar;
}

// What tar_files makes of `tar`: each file's path and data, "PATH=DATA" a
// line, or "error: WHY".
static String tar_listing(Arena *a, String tar) {
    Array<Archive_File> files = {};
    String why;
    String listing = {};
    if (!tar_files(a, tar, &files, &why)) {
        listing = string_printf(a, "error: " STR_FMT, STR_ARG(why));
    } else {
        listing = string_printf(a, "");
        for (s64 i = 0; i < files.count; i++) {
            listing = string_printf(a, STR_FMT STR_FMT "=" STR_FMT "\n", STR_ARG(listing), STR_ARG(files.data[i].path),
                                    STR_ARG(files.data[i].data));
        }
    }
    array_free(&files);
    return listing;
}

// The header at `at` with its size field set to `size`, 11 octal digits,
// and its checksum made right again.
static void set_header_size(String tar, s64 at, u64 size) {
    u8 *header = (u8 *)tar.data + at;
    for (int i = 10; i >= 0; i--) {
        header[124 + i] = (u8)('0' + (size & 7));
        size >>= 3;
    }
    tar_seal_header(header);
}

TEST(tar_formats) {
    Arena a = arena_make();

    // GNU's magic, and a name past 100 bytes in an 'L' entry before it,
    // which the entry after it doesn't take.
    String long_name = str("t/");
    for (int i = 0; i < 120; i++) long_name = string_printf(&a, STR_FMT "g", STR_ARG(long_name));
    long_name = string_printf(&a, STR_FMT ".rig", STR_ARG(long_name));
    Tar_Entry gnu[] = {{str("t/"), '5', {}, {}, true},
                       {long_name, '0', str("long"), {}, true},
                       {str("t/short.rig"), '0', str("s"), {}, true}};
    CHECK_STR(tar_listing(&a, tar_of(&a, gnu, 3)),
              (const char *)string_printf(&a, STR_FMT "=long\nshort.rig=s\n", STR_ARG(string_slice(long_name, 2, 124)))
                  .data);

    // A long name in a pax `path` record instead, as tar_build writes it
    // for a POSIX header, behind a pax global header (git archive's).
    Tar_Entry posix_long[] = {{long_name, '0', str("pax"), {}, false}};
    Array<Tar_Entry> list = {};
    array_add(&list, posix_long[0]);
    CHECK_STR(tar_listing(&a, tar_build(&a, list, str("0000000000000000000000000000000000000000"))),
              (const char *)string_printf(&a, STR_FMT "=pax\n", STR_ARG(string_slice(long_name, 2, 124))).data);
    array_free(&list);

    // A pax header as bsdtar writes it, a `path` and an `mtime`: the path
    // is taken, the time ignored, and the next entry's own name is not
    // used. The header after an entry is no longer it.
    String records = string_printf(&a, STR_FMT STR_FMT, STR_ARG(pax_record(&a, str("mtime"), str("1764460800.25"))),
                                   STR_ARG(pax_record(&a, str("path"), str("t/from-pax.rig"))));
    Tar_Entry bsdtar[] = {entry("t/", '5'), {str("t/PaxHeaders/short"), 'x', records, {}, false},
                          entry("t/short", '0', "1"), entry("t/next.rig", '0', "2")};
    CHECK_STR(tar_listing(&a, tar_of(&a, bsdtar, 4)), "from-pax.rig=1\nnext.rig=2\n");

    // An archive made with tar -C dir .: every path starts with ./, under a
    // ./ entry, so the top directory is "." itself.
    Tar_Entry dot[] = {entry("./", '5'), entry("./module.rig", '0', "m"), entry("./src/", '5'),
                       entry("./src/x.rig", '0', "x")};
    CHECK_STR(tar_listing(&a, tar_of(&a, dot, 4)), "module.rig=m\nsrc/x.rig=x\n");

    // A V7 directory, a regular file's type with a name ending in /, and
    // an empty directory: neither is a file, and neither is listed.
    Tar_Entry dirs[] = {entry("t/"), entry("t/v7/"), entry("t/v7/a.rig", '0', "a"), entry("t/empty/", '5')};
    CHECK_STR(tar_listing(&a, tar_of(&a, dirs, 4)), "v7/a.rig=a\n");

    // Files of V7's type, a zero byte, and of type '7', a "contiguous"
    // file, are files like '0'. A 'K' entry, a long link target, is
    // skipped.
    Tar_Entry types[] = {entry("t/v7.rig", 0, "v"), entry("t/c.rig", '7', "c"),
                         {str("././@LongLink"), 'K', str("t/target.rig"), {}, true}, entry("t/f.rig", '0', "f")};
    CHECK_STR(tar_listing(&a, tar_of(&a, types, 4)), "v7.rig=v\nc.rig=c\nf.rig=f\n");

    // A pax `path` record wins over an 'L' entry's name, whichever comes
    // first, as in GNU tar; one with an empty value takes back the record
    // before it, and the entry keeps its own name.
    Tar_Entry both[] = {{str("t/PaxHeaders/gnu"), 'x', pax_record(&a, str("path"), str("t/pax.rig")), {}, false},
                        {str("././@LongLink"), 'L', str("t/gnu.rig"), {}, true},
                        entry("t/own.rig", '0', "p")};
    CHECK_STR(tar_listing(&a, tar_of(&a, both, 3)), "pax.rig=p\n");
    Tar_Entry swapped[] = {both[1], both[0], both[2]};
    CHECK_STR(tar_listing(&a, tar_of(&a, swapped, 3)), "pax.rig=p\n");
    String revoked = string_printf(&a, STR_FMT STR_FMT, STR_ARG(pax_record(&a, str("path"), str("t/p.rig"))),
                                   STR_ARG(pax_record(&a, str("path"), String{})));
    Tar_Entry taken_back[] = {{str("t/PaxHeaders/own"), 'x', revoked, {}, false}, entry("t/own.rig", '0', "o")};
    CHECK_STR(tar_listing(&a, tar_of(&a, taken_back, 2)), "own.rig=o\n");
    // So does a `size` record with an empty value: the entry's own size,
    // 3, is read, not 0.
    String unsized = string_printf(&a, STR_FMT STR_FMT, STR_ARG(pax_record(&a, str("size"), str("5"))),
                                   STR_ARG(pax_record(&a, str("size"), String{})));
    Tar_Entry size_back[] = {{str("t/PaxHeaders/own"), 'x', unsized, {}, false}, entry("t/own.rig", '0', "abc")};
    CHECK_STR(tar_listing(&a, tar_of(&a, size_back, 2)), "own.rig=abc\n");
    // A pax global header is ignored, its `path` and `size` records too.
    String global = string_printf(&a, STR_FMT STR_FMT, STR_ARG(pax_record(&a, str("path"), str("t/other.rig"))),
                                  STR_ARG(pax_record(&a, str("size"), str("99"))));
    Tar_Entry global_ignored[] = {{str("pax_global_header"), 'g', global, {}, false}, entry("t/a.rig", '0', "a")};
    CHECK_STR(tar_listing(&a, tar_of(&a, global_ignored, 2)), "a.rig=a\n");

    // A name as long as rig reads, 4096 bytes, whose path below the top is
    // as long as rig takes, 3072 bytes, in segments of 99: after the top,
    // 511 "./", which are dropped.
    String below = {};
    for (int i = 0; i < 3068; i++) below = string_printf(&a, STR_FMT "%c", STR_ARG(below), i % 100 == 99 ? '/' : 'x');
    below = string_printf(&a, STR_FMT ".rig", STR_ARG(below));
    CHECK_EQ(below.count, 3072);
    String longest = str("t/");
    for (int i = 0; i < 511; i++) longest = string_printf(&a, STR_FMT "./", STR_ARG(longest));
    longest = string_printf(&a, STR_FMT STR_FMT, STR_ARG(longest), STR_ARG(below));
    CHECK_EQ(longest.count, 4096);
    Tar_Entry at_limit[] = {{longest, '0', str("ok"), {}, true}};
    CHECK_STR(tar_listing(&a, tar_of(&a, at_limit, 1)),
              (const char *)string_printf(&a, STR_FMT "=ok\n", STR_ARG(below)).data);

    // A pax `size` record takes the place of the header's size, here 0.
    // Read with the header's, the file's data would be taken for the next
    // header. The entry after it has its own size again.
    Tar_Entry sized[] = {entry("t/", '5'),
                         {str("t/PaxHeaders/s.rig"), 'x', pax_record(&a, str("size"), str("5")), {}, false},
                         entry("t/s.rig", '0', "hello"), entry("t/after.rig", '0', "after!")};
    String tar = tar_of(&a, sized, 4);
    set_header_size(tar, 3 * 512, 0);
    CHECK_STR(tar_listing(&a, tar), "s.rig=hello\nafter.rig=after!\n");

    // The end of the data at a block boundary, with no zero blocks, ends
    // the archive as they would; so does a single zero block, and what
    // comes after it isn't read. No entries at all is an empty archive.
    Tar_Entry two[] = {entry("t/a.rig", '0', "a"), entry("t/b.rig", '0', "b")};
    tar = tar_of(&a, two, 2);
    CHECK_STR(tar_listing(&a, string_slice(tar, 0, tar.count - 1024)), "a.rig=a\nb.rig=b\n");
    CHECK_STR(tar_listing(&a, string_slice(tar, 0, 1024)), "a.rig=a\n");
    String after_zero = string_copy(&a, tar);
    memset((u8 *)after_zero.data + 1024, 0, 512);
    CHECK_STR(tar_listing(&a, after_zero), "a.rig=a\n");
    CHECK_STR(tar_listing(&a, String{}), "");

    // Empty and . segments are dropped after the top, whatever the top is.
    Tar_Entry dotted[] = {entry("a/./b//c.rig", '0', "c")};
    CHECK_STR(tar_listing(&a, tar_of(&a, dotted, 1)), "b/c.rig=c\n");

    // UTF-8 names are names like any other, and a header checksummed with
    // its bytes taken as signed, as some old tars did, is read too: the
    // name's bytes from 0x80 up make the two sums differ.
    Tar_Entry utf8[] = {entry("t/ação.rig", '0', "ç")};
    tar = tar_of(&a, utf8, 1);
    CHECK_STR(tar_listing(&a, tar), "ação.rig=ç\n");
    u8 *header = (u8 *)tar.data;
    memset(header + 148, ' ', 8);
    s32 sum = 0;
    for (int i = 0; i < 512; i++) sum += (s8)header[i];
    snprintf((char *)header + 148, 8, "%06o", (unsigned)sum);
    CHECK_STR(tar_listing(&a, tar), "ação.rig=ç\n");

    // A header's ustar prefix field is read for POSIX headers alone: GNU
    // tar keeps other fields there.
    tar = tar_of(&a, two, 1);
    memcpy((u8 *)tar.data + 345, "t/deep", 6);
    memmove((u8 *)tar.data, "a.rig\0\0", 7);
    tar_seal_header((u8 *)tar.data);
    CHECK_STR(tar_listing(&a, tar), "deep/a.rig=a\n");
    Tar_Entry gnu_prefix[] = {{str("t/a.rig"), '0', str("a"), {}, true}};
    tar = tar_of(&a, gnu_prefix, 1);
    memcpy((u8 *)tar.data + 345, "junk", 4);
    tar_seal_header((u8 *)tar.data);
    CHECK_STR(tar_listing(&a, tar), "a.rig=a\n");

    // A size field with spaces before its digits and a space after them,
    // or its digits first and zero bytes after them, as tools differ.
    const char *size_fields[] = {"         1 ", "1\0\0\0\0\0\0\0\0\0\0"};
    for (const char *field : size_fields) {
        tar = tar_of(&a, two, 1);
        memcpy((u8 *)tar.data + 124, field, 11);
        tar_seal_header((u8 *)tar.data);
        CHECK_STR(tar_listing(&a, tar), "a.rig=a\n");
    }
    arena_free(&a);
}

// What tar_files makes of the archive of `count` entries (tar_listing): its
// reason for refusing it, or its files.
static String tar_refusal(Arena *a, const Tar_Entry *entries, s64 count) {
    return tar_listing(a, tar_of(a, entries, count));
}

TEST(tar_refusals) {
    Arena a = arena_make();

    // Entries that aren't files or directories.
    Tar_Entry symlink[] = {entry("t/", '5'), entry("t/l.rig", '2', "", "x.rig")};
    CHECK_STR(tar_refusal(&a, symlink, 2),
              "error: 't/l.rig' is a symbolic link; rig unpacks only files and directories");
    // A link with a long target, in a 'K' entry before it: the link is
    // named, not the 'K' entry.
    Tar_Entry long_target[] = {{str("././@LongLink"), 'K', str("t/target.rig"), {}, true},
                               entry("t/l.rig", '2', "", "t/target.rig")};
    CHECK_STR(tar_refusal(&a, long_target, 2),
              "error: 't/l.rig' is a symbolic link; rig unpacks only files and directories");
    Tar_Entry hard[] = {entry("t/x.rig"), entry("t/h.rig", '1', "", "t/x.rig")};
    CHECK_STR(tar_refusal(&a, hard, 2), "error: 't/h.rig' is a hard link; rig unpacks only files and directories");
    Tar_Entry character[] = {entry("t/c", '3')};
    CHECK_STR(tar_refusal(&a, character, 1), "error: 't/c' is a device; rig unpacks only files and directories");
    Tar_Entry block[] = {entry("t/b", '4')};
    CHECK_STR(tar_refusal(&a, block, 1), "error: 't/b' is a device; rig unpacks only files and directories");
    Tar_Entry pipe[] = {entry("t/p", '6')};
    CHECK_STR(tar_refusal(&a, pipe, 1), "error: 't/p' is a pipe; rig unpacks only files and directories");
    Tar_Entry sparse[] = {entry("t/s", 'S')};
    CHECK_STR(tar_refusal(&a, sparse, 1),
              "error: 't/s' is an entry of type 'S'; rig unpacks only files and directories");

    // Paths that reach out of the archive, or out of its top directory.
    Tar_Entry absolute[] = {entry("/etc/x")};
    CHECK_STR(tar_refusal(&a, absolute, 1), "error: '/etc/x' is an absolute path");
    Tar_Entry dotdot[] = {entry("t/../x.rig")};
    CHECK_STR(tar_refusal(&a, dotdot, 1), "error: 't/../x.rig' reaches outside the archive with '..'");
    Tar_Entry dotdot_top[] = {entry("../x.rig")};
    CHECK_STR(tar_refusal(&a, dotdot_top, 1), "error: '../x.rig' reaches outside the archive with '..'");
    Tar_Entry outside[] = {entry("t/a.rig"), entry("README.md")};
    CHECK_STR(tar_refusal(&a, outside, 2),
              "error: 'README.md' is outside the archive's top directory; rig takes archives whose files are all "
              "in one directory, as a tag's archive is");
    Tar_Entry top_itself[] = {entry("t/.", '0', "x")};
    CHECK_STR(tar_refusal(&a, top_itself, 1),
              "error: 't/.' is outside the archive's top directory; rig takes archives whose files are all in one "
              "directory, as a tag's archive is");
    Tar_Entry two_tops[] = {entry("t/a.rig"), entry("u/b.rig")};
    CHECK_STR(tar_refusal(&a, two_tops, 2),
              "error: 't/a.rig' and 'u/b.rig' are in two top directories; rig takes archives whose files are all "
              "in one directory, as a tag's archive is");
    Tar_Entry two_top_dirs[] = {entry("t/", '5'), entry("u", '5')};
    CHECK_STR(tar_refusal(&a, two_top_dirs, 2),
              "error: 't/' and 'u' are in two top directories; rig takes archives whose files are all in one "
              "directory, as a tag's archive is");

    // The top directory's name is never checked, as it's never written: a
    // device's name, one ending in a dot, one holding a backslash or a
    // colon, or one that isn't UTF-8, is taken, and the paths come out
    // without it.
    const char *tops[] = {"CON", "x.", "a\\b", "C:", "\xff", "LONGDI~1"};
    for (const char *top : tops) {
        Tar_Entry under[] = {entry(string_cstr(&a, string_printf(&a, "%s/", top)), '5'),
                             entry(string_cstr(&a, string_printf(&a, "%s/m.rig", top)), '0', "1")};
        CHECK_STR(tar_refusal(&a, under, 2), "m.rig=1\n");
    }

    // A path twice, or both a file and a directory, however it's written.
    Tar_Entry twice[] = {entry("t/a.rig", '0', "1"), entry("t/a.rig", '0', "2")};
    CHECK_STR(tar_refusal(&a, twice, 2), "error: 't/a.rig' is in the archive twice");
    Tar_Entry twice_written[] = {entry("t/a.rig", '0', "1"), entry("t/./a.rig", '0', "2")};
    CHECK_STR(tar_refusal(&a, twice_written, 2), "error: 't/./a.rig' is in the archive twice");
    Tar_Entry file_and_dir[] = {entry("t/a"), entry("t/a/b.rig")};
    CHECK_STR(tar_refusal(&a, file_and_dir, 2), "error: 't/a' is both a file and a directory");
    Tar_Entry dir_then_file[] = {entry("t/a/", '5'), entry("t/a")};
    CHECK_STR(tar_refusal(&a, dir_then_file, 2), "error: 't/a' is both a file and a directory");
    // Found with paths between them that sort after a and before a/ by
    // their bytes: a-b.rig and a.rig.
    Tar_Entry between[] = {entry("t/a"), entry("t/a-b.rig"), entry("t/a.rig"), entry("t/a/b.rig")};
    CHECK_STR(tar_refusal(&a, between, 4), "error: 't/a' is both a file and a directory");
    // A directory listed twice is harmless, and so is one listed after its
    // files.
    Tar_Entry dir_twice[] = {entry("t/a/", '5'), entry("t/a/b.rig", '0', "b"), entry("t/a/", '5')};
    CHECK_STR(tar_refusal(&a, dir_twice, 3), "a/b.rig=b\n");
    // A path that starts like another, but not to a '/', is neither.
    Tar_Entry prefix[] = {entry("t/a", '0', "1"), entry("t/a.rig", '0', "2")};
    CHECK_STR(tar_refusal(&a, prefix, 2), "a=1\na.rig=2\n");

    // Names Windows can't hold, refused on every host.
    Tar_Entry backslash[] = {entry("t/a\\b.rig")};
    CHECK_STR(tar_refusal(&a, backslash, 1),
              "error: 't/a\\b.rig' holds a backslash, which Windows takes for a separator");
    Tar_Entry escape[] = {entry("t/a\\..\\..\\x")};
    CHECK_STR(tar_refusal(&a, escape, 1),
              "error: 't/a\\..\\..\\x' holds a backslash, which Windows takes for a separator");
    // A colon, which also makes a drive (C:x) or a stream (x:y); the other
    // characters Windows reserves; a segment ending in a dot or a space,
    // which Windows drops; and the device names, in any case, with any
    // extension, a space before it, or a superscript digit (COM¹, COM²,
    // LPT³), and the console's CONIN$ and CONOUT$.
    const char *unholdable[] = {"t/x:y.rig",    "t/C:x",         "t/x*y",         "t/x?",
                                "t/\"q\"",      "t/<a",          "t/a>",          "t/a|b",
                                "t/x.",         "t/x ",          "t/d./a.rig",    "t/CON.rig",
                                "t/aux",        "t/Prn",         "t/nul.tar.gz",  "t/Com1",
                                "t/LPT9.c",     "t/con .rig",    "t/COM\xc2\xb9", "t/com\xc2\xb2.rig",
                                "t/LPT\xc2\xb3", "t/CONIN$",     "t/conout$.txt"};
    for (const char *name : unholdable) {
        Tar_Entry one[] = {entry(name)};
        CHECK_STR(tar_refusal(&a, one, 1),
                  (const char *)string_printf(&a, "error: '%s' has a name Windows can't hold", name).data);
    }
    // Names that only look like them are held, COM with a character that
    // isn't a superscript digit among them (U+00B4), and so is one with a
    // character of four bytes in UTF-8, U+1F600.
    Tar_Entry fine[] = {entry("t/console.rig", '0', "1"), entry("t/COM10", '0', "2"),
                        entry("t/.hidden", '0', "3"),     entry("t/a.b.c", '0', "4"),
                        entry("t/LPT", '0', "5"),         entry("t/\xf0\x9f\x98\x80", '0', "6"),
                        entry("t/COM\xc2\xb4", '0', "7"), entry("t/CONIN", '0', "8")};
    CHECK_STR(tar_refusal(&a, fine, 8),
              "console.rig=1\nCOM10=2\n.hidden=3\na.b.c=4\nLPT=5\n\xf0\x9f\x98\x80=6\nCOM\xc2\xb4=7\nCONIN=8\n");
    Tar_Entry newline[] = {entry("t/new\nline")};
    CHECK_STR(tar_refusal(&a, newline, 1), "error: 't/new\\nline' has a name Windows can't hold");
    Tar_Entry tab[] = {entry("t/a\tb\x01")};
    CHECK_STR(tar_refusal(&a, tab, 1), "error: 't/a\\tb\\x01' has a name Windows can't hold");
    Tar_Entry carriage[] = {entry("t/a\rb")};
    CHECK_STR(tar_refusal(&a, carriage, 1), "error: 't/a\\rb' has a name Windows can't hold");
    // A zero byte, which only a pax `path` record can put in a name (a
    // record written here, since pax_record's printf would stop there).
    Tar_Entry zero[] = {{str("t/PaxHeaders/z"), 'x', String{(const u8 *)"14 path=t/a\0b\n", 14}, {}, false},
                        entry("t/z")};
    CHECK_STR(tar_refusal(&a, zero, 2), "error: 't/a\\0b' has a name Windows can't hold");
    // DEL and a C1 control character, U+009B, which a terminal may take
    // for the start of an escape sequence, shown as their bytes; Windows
    // holds both, so a colon is what refuses these.
    Tar_Entry del[] = {entry("t/a\x7f:b")};
    CHECK_STR(tar_refusal(&a, del, 1), "error: 't/a\\x7f:b' has a name Windows can't hold");
    Tar_Entry c1[] = {entry("t/x\xc2\x9b" "31m:y")};
    CHECK_STR(tar_refusal(&a, c1, 1), "error: 't/x\\xc2\\x9b31m:y' has a name Windows can't hold");

    // Paths that differ only in case: two files, or two directories that
    // would be one, so their files would go in one.
    Tar_Entry cases[] = {entry("t/A.rig"), entry("t/a.rig")};
    CHECK_STR(tar_refusal(&a, cases, 2), "error: 't/A.rig' and 't/a.rig' differ only in case");
    Tar_Entry dir_cases[] = {entry("t/Src/x.rig"), entry("t/src/y.rig")};
    CHECK_STR(tar_refusal(&a, dir_cases, 2), "error: 't/Src' and 't/src' differ only in case");
    // Found with a path between them that sorts after a and before a/ by
    // its bytes, a-b.rig, and for a file and a directory.
    Tar_Entry dir_cases_between[] = {entry("t/A/x.rig"), entry("t/a-b.rig"), entry("t/a/y.rig")};
    CHECK_STR(tar_refusal(&a, dir_cases_between, 3), "error: 't/A' and 't/a' differ only in case");
    Tar_Entry file_dir_cases[] = {entry("t/A"), entry("t/a/y.rig")};
    CHECK_STR(tar_refusal(&a, file_dir_cases, 2), "error: 't/A' and 't/a' differ only in case");
    // A segment that is only the start of another's, but for case, isn't
    // a twin: A and a.rig, as a file and as a directory.
    Tar_Entry case_prefix[] = {entry("t/A", '0', "1"), entry("t/a.rig", '0', "2")};
    CHECK_STR(tar_refusal(&a, case_prefix, 2), "A=1\na.rig=2\n");
    Tar_Entry case_prefix_dir[] = {entry("t/A/x.rig", '0', "1"), entry("t/a.rig", '0', "2")};
    CHECK_STR(tar_refusal(&a, case_prefix_dir, 2), "A/x.rig=1\na.rig=2\n");
    // In any letters' case, not ASCII's alone, by Unicode's simple case
    // folding: é and É, σ, ς and Σ, as files and as directories; the
    // Kelvin sign, three bytes in UTF-8, and k, one; and the dotless ı and
    // i, whose upper case is I for both. NTFS keeps ς and σ, the Kelvin
    // sign and k, and ı and i apart, but they're refused on every host all
    // the same, so the same archives unpack on each, and on any file
    // system that ignores case. Each pair is named in the archive's order.
    Tar_Entry e_cases[] = {entry("t/\xc3\xa9.rig"), entry("t/\xc3\x89.rig")};
    CHECK_STR(tar_refusal(&a, e_cases, 2), "error: 't/\xc3\xa9.rig' and 't/\xc3\x89.rig' differ only in case");
    Tar_Entry e_dir_cases[] = {entry("t/\xc3\xa9/x.rig"), entry("t/a.rig"), entry("t/\xc3\x89/y.rig")};
    CHECK_STR(tar_refusal(&a, e_dir_cases, 3), "error: 't/\xc3\xa9' and 't/\xc3\x89' differ only in case");
    Tar_Entry sigma_cases[] = {entry("t/\xcf\x83.rig"), entry("t/\xce\xa3.rig")};
    CHECK_STR(tar_refusal(&a, sigma_cases, 2), "error: 't/\xcf\x83.rig' and 't/\xce\xa3.rig' differ only in case");
    Tar_Entry final_sigma[] = {entry("t/\xcf\x82"), entry("t/\xce\xa3")};
    CHECK_STR(tar_refusal(&a, final_sigma, 2), "error: 't/\xcf\x82' and 't/\xce\xa3' differ only in case");
    Tar_Entry kelvin[] = {entry("t/k.rig"), entry("t/\xe2\x84\xaa.rig")};
    CHECK_STR(tar_refusal(&a, kelvin, 2), "error: 't/k.rig' and 't/\xe2\x84\xaa.rig' differ only in case");
    Tar_Entry kelvin_dirs[] = {entry("t/\xe2\x84\xaa/x.rig"), entry("t/k/y.rig")};
    CHECK_STR(tar_refusal(&a, kelvin_dirs, 2), "error: 't/\xe2\x84\xaa' and 't/k' differ only in case");
    Tar_Entry dotless[] = {entry("t/\xc4\xb1.rig"), entry("t/i.rig")};
    CHECK_STR(tar_refusal(&a, dotless, 2), "error: 't/\xc4\xb1.rig' and 't/i.rig' differ only in case");
    // Letters that don't fold alike are held: the dotted İ, which Windows
    // takes for itself in upper case, beside i; the sharp s, whose upper
    // case is two letters, beside ss.
    Tar_Entry unfolded[] = {entry("t/\xc4\xb0", '0', "1"), entry("t/i", '0', "2"), entry("t/\xc3\x9f", '0', "3"),
                            entry("t/ss", '0', "4")};
    CHECK_STR(tar_refusal(&a, unfolded, 4), "\xc4\xb0=1\ni=2\n\xc3\x9f=3\nss=4\n");

    // A name of the form of a Windows short name (8.3), which Windows may
    // take for another file's: a file, or a directory on the way to one.
    // Each is refused alone, as which file one names is up to the volume.
    const char *short_names[] = {"t/LONGFI~1.RIG", "t/longfi~1.rig", "t/LONGDI~1/b.rig", "t/x~12345.r", "t/~1",
                                 "t/\xc3\xa9t\xc3\xa9~1.r\xc3\xa9"};
    for (const char *name : short_names) {
        Tar_Entry one[] = {entry("t/longfilename.rig"), entry(name)};
        CHECK_STR(tar_refusal(&a, one, 2),
                  (const char *)string_printf(&a,
                                              "error: '%s' has the form of a Windows short name (8.3), which can "
                                              "name another file",
                                              name)
                      .data);
    }
    // Names that only look like one are held: a base of 9 characters, an
    // extension of 4, two dots, no digit after the '~', or something after
    // the digits.
    Tar_Entry not_short[] = {entry("t/LONGFIL~1.RIG", '0', "1"), entry("t/A~1.RIGS", '0', "2"),
                             entry("t/A~1.B.C", '0', "3"),        entry("t/A~.RIG", '0', "4"),
                             entry("t/A~1B.RIG", '0', "5")};
    CHECK_STR(tar_refusal(&a, not_short, 5), "LONGFIL~1.RIG=1\nA~1.RIGS=2\nA~1.B.C=3\nA~.RIG=4\nA~1B.RIG=5\n");

    // Names that aren't UTF-8: a byte that starts nothing, a sequence cut
    // short, overlong ones of 2, 3 and 4 bytes (each a '/'), a surrogate,
    // a number past U+10FFFF, and sequences of 3 and 4 bytes whose last
    // byte isn't a continuation byte.
    Tar_Entry not_utf8[] = {entry("t/\xff.rig")};
    CHECK_STR(tar_refusal(&a, not_utf8, 1), "error: 't/\\xff.rig' isn't UTF-8");
    Tar_Entry cut[] = {entry("t/\xc3")};
    CHECK_STR(tar_refusal(&a, cut, 1), "error: 't/\\xc3' isn't UTF-8");
    Tar_Entry overlong[] = {entry("t/\xc0\xaf")};
    CHECK_STR(tar_refusal(&a, overlong, 1), "error: 't/\\xc0\\xaf' isn't UTF-8");
    Tar_Entry surrogate[] = {entry("t/\xed\xa0\x80")};
    CHECK_STR(tar_refusal(&a, surrogate, 1), "error: 't/\\xed\\xa0\\x80' isn't UTF-8");
    Tar_Entry overlong3[] = {entry("t/\xe0\x80\xaf")};
    CHECK_STR(tar_refusal(&a, overlong3, 1), "error: 't/\\xe0\\x80\\xaf' isn't UTF-8");
    Tar_Entry overlong4[] = {entry("t/\xf0\x80\x80\xaf")};
    CHECK_STR(tar_refusal(&a, overlong4, 1), "error: 't/\\xf0\\x80\\x80\\xaf' isn't UTF-8");
    Tar_Entry past_unicode[] = {entry("t/\xf4\x90\x80\x80")};
    CHECK_STR(tar_refusal(&a, past_unicode, 1), "error: 't/\\xf4\\x90\\x80\\x80' isn't UTF-8");
    Tar_Entry bad_third[] = {entry("t/\xe2\x82" "A")};
    CHECK_STR(tar_refusal(&a, bad_third, 1), "error: 't/\\xe2\\x82A' isn't UTF-8");
    Tar_Entry bad_fourth[] = {entry("t/\xf0\x9f\x98" "A")};
    CHECK_STR(tar_refusal(&a, bad_fourth, 1), "error: 't/\\xf0\\x9f\\x98A' isn't UTF-8");

    // A segment longer than 255 bytes, though in UTF-16 it would be 204
    // units, few enough for Windows: 200 é and ".rig". One of 255 bytes is
    // taken: 125 é and "x.rig".
    String long_segment = str("t/");
    for (int i = 0; i < 200; i++) long_segment = string_printf(&a, STR_FMT "\xc3\xa9", STR_ARG(long_segment));
    long_segment = string_printf(&a, STR_FMT ".rig", STR_ARG(long_segment));
    CHECK_EQ(long_segment.count, 2 + 404);
    Tar_Entry past_segment[] = {{long_segment, '0', str("no"), {}, true}};
    CHECK_STR(tar_refusal(&a, past_segment, 1),
              (const char *)string_printf(&a, "error: '" STR_FMT "' has a name longer than 255 bytes, which rig "
                                              "doesn't unpack",
                                          STR_ARG(long_segment))
                  .data);
    String longest_segment = str("t/");
    for (int i = 0; i < 125; i++) longest_segment = string_printf(&a, STR_FMT "\xc3\xa9", STR_ARG(longest_segment));
    longest_segment = string_printf(&a, STR_FMT "x.rig", STR_ARG(longest_segment));
    CHECK_EQ(longest_segment.count, 2 + 255);
    Tar_Entry at_segment[] = {{longest_segment, '0', str("ok"), {}, true}};
    CHECK_STR(tar_refusal(&a, at_segment, 1),
              (const char *)string_printf(&a, STR_FMT "=ok\n", STR_ARG(string_slice(longest_segment, 2, 255))).data);

    // A path longer than 4096 bytes, shown by its first 100.
    String too_long = str("t/");
    for (int i = 0; i < 4091; i++) too_long = string_printf(&a, STR_FMT "x", STR_ARG(too_long));
    too_long = string_printf(&a, STR_FMT ".rig", STR_ARG(too_long));
    CHECK_EQ(too_long.count, 4097);
    Tar_Entry past_limit[] = {{too_long, '0', str("no"), {}, true}};
    CHECK_STR(tar_refusal(&a, past_limit, 1),
              (const char *)string_printf(&a, "error: '" STR_FMT "...' is a path longer than 4096 bytes, which rig "
                                              "doesn't unpack",
                                          STR_ARG(string_slice(too_long, 0, 100)))
                  .data);
    // A path below the top directory longer than 3072 bytes, which a cache
    // on Linux might not hold, though the name is within 4096: refused on
    // every host, shown by its first 100. In segments of 99, so none is
    // past 255 bytes.
    String too_deep = str("t/");
    for (int i = 0; i < 3069; i++) {
        too_deep = string_printf(&a, STR_FMT "%c", STR_ARG(too_deep), i % 100 == 99 ? '/' : 'x');
    }
    too_deep = string_printf(&a, STR_FMT ".rig", STR_ARG(too_deep));
    CHECK_EQ(too_deep.count, 2 + 3073);
    Tar_Entry past_depth[] = {{too_deep, '0', str("no"), {}, true}};
    CHECK_STR(tar_refusal(&a, past_depth, 1),
              (const char *)string_printf(&a, "error: '" STR_FMT "...' is a path longer than 3072 bytes below its "
                                              "top directory, which rig doesn't unpack",
                                          STR_ARG(string_slice(too_deep, 0, 100)))
                  .data);

    // Damaged archives: a header whose checksum doesn't match (its time
    // changed after it was sealed), data cut short, a header cut short,
    // something that isn't tar, a block after an entry that isn't a
    // header, a size that isn't octal, and a size in base-256, GNU's form
    // for sizes past 8 GiB.
    Tar_Entry one_file[] = {entry("t/a.rig", '0', "x")};
    String tar = tar_of(&a, one_file, 1);
    ((u8 *)tar.data)[136] ^= 1;
    CHECK_STR(tar_listing(&a, tar), "error: the header of 't/a.rig' has a wrong checksum");
    char thousand[1001];
    memset(thousand, 'd', 1000);
    thousand[1000] = 0;
    Tar_Entry big[] = {entry("t/a.rig", '0', thousand)};
    tar = tar_of(&a, big, 1);
    CHECK_STR(tar_listing(&a, string_slice(tar, 0, 512 + 600)), "error: it's cut short, in 't/a.rig'");
    CHECK_STR(tar_listing(&a, string_slice(tar, 0, 512 + 1000)), "error: it's cut short, in 't/a.rig'");
    tar = tar_of(&a, one_file, 1);
    CHECK_STR(tar_listing(&a, string_slice(tar, 0, 1024 + 100)), "error: it's cut short");
    u8 xs[512];
    memset(xs, 'x', 512);
    CHECK_STR(tar_listing(&a, String{xs, 512}), "error: it isn't a tar archive");
    CHECK_STR(tar_listing(&a, str("hello")), "error: it isn't a tar archive");
    String followed = string_copy(&a, tar);
    memset((u8 *)followed.data + 1024, 'x', 512);
    CHECK_STR(tar_listing(&a, followed), "error: it has a block that isn't a tar header after 't/a.rig'");
    tar = tar_of(&a, one_file, 1);
    memcpy((u8 *)tar.data + 124, "00000000009", 11);
    tar_seal_header((u8 *)tar.data);
    CHECK_STR(tar_listing(&a, tar), "error: the header of 't/a.rig' has a size that isn't an octal number");
    tar = tar_of(&a, one_file, 1);
    memset((u8 *)tar.data + 124, 0, 12);
    ((u8 *)tar.data)[124] = 0x80;
    ((u8 *)tar.data)[135] = 1;
    tar_seal_header((u8 *)tar.data);
    CHECK_STR(tar_listing(&a, tar), "error: 't/a.rig' is larger than rig unpacks");

    // A pax header whose records aren't LENGTH KEY=VALUE\n, each in its own
    // way: a length that isn't a number, one past the data, a record with
    // no '=', or not ending in a line break; and a size that isn't a
    // number.
    const char *bad_records[] = {"x path=a\n", "99 path=a\n", "9 patha\n\n", "10 path=ab", "11 size=5x\n"};
    for (const char *records : bad_records) {
        Tar_Entry pax[] = {{str("t/PaxHeaders/a"), 'x', str(records), {}, false}, entry("t/a.rig")};
        CHECK_STR(tar_refusal(&a, pax, 2), "error: the pax header 't/PaxHeaders/a' is malformed");
    }
    // A pax size past what a size can be: just past 2^62, past 2^64, and
    // one that 64 bits would wrap to 4.
    const char *huge_sizes[] = {"4611686018427387905", "99999999999999999999", "18446744073709551620"};
    for (const char *huge_size : huge_sizes) {
        Tar_Entry huge[] = {{str("t/PaxHeaders/a"), 'x', pax_record(&a, str("size"), str(huge_size)), {}, false},
                            entry("t/a.rig")};
        CHECK_STR(tar_refusal(&a, huge, 2), "error: 't/a.rig' is larger than rig unpacks");
    }

    // A refused archive leaves the list as it was, the files it took
    // before the fault gone again.
    Array<Archive_File> files = {};
    array_add(&files, Archive_File{str("kept.rig"), str("")});
    Tar_Entry late[] = {entry("t/a.rig"), entry("t/b.rig"), entry("t/l", '2')};
    String why;
    CHECK(!tar_files(&a, tar_of(&a, late, 3), &files, &why));
    CHECK_EQ(files.count, 1);
    array_free(&files);
    arena_free(&a);
}

// `tar`, cut at every byte and with each byte changed three ways, is
// either refused with a reason or read: never a crash or a failed
// assertion. As in inflate_survives_damage, a read past the end of a
// prefix goes unseen, since it's a slice of the whole; the cut-short
// reasons tar_refusals checks show the reading stops there.
static void check_tar_damage(String tar) {
    Arena a = arena_make();
    String why;
    Array<Archive_File> files = {};
    for (s64 count = 0; count < tar.count; count++) {
        if (!tar_files(&a, string_slice(tar, 0, count), &files, &why)) CHECK(why.count > 0);
        files.count = 0;
        arena_reset(&a);
    }
    const u8 flips[] = {0x01, 0x80, 0xff};
    for (s64 at = 0; at < tar.count; at++) {
        for (u8 flip : flips) {
            if (!tar_files(&a, with_byte(&a, tar, at, tar.data[at] ^ flip), &files, &why)) CHECK(why.count > 0);
            files.count = 0;
        }
        arena_reset(&a);
    }
    array_free(&files);
    arena_free(&a);
}

TEST(tar_survives_damage) {
    // The git archive's tar: a pax global header, a pax `path` record and
    // ustar prefixes.
    Arena a = arena_make();
    String tar, why;
    CHECK(gzip_unpack(&a, git_fixture(), ARCHIVE_MAX_BYTES, &tar, &why));
    check_tar_damage(tar);

    // GNU's 'L' long name and 'K' long link target, and a pax header with
    // `path` and `size` records.
    String long_name = str("t/");
    for (int i = 0; i < 120; i++) long_name = string_printf(&a, STR_FMT "g", STR_ARG(long_name));
    String records = string_printf(&a, STR_FMT STR_FMT, STR_ARG(pax_record(&a, str("path"), str("t/p.rig"))),
                                   STR_ARG(pax_record(&a, str("size"), str("5"))));
    Tar_Entry entries[] = {{str("t/"), '5', {}, {}, true},
                           {long_name, '0', str("long"), {}, true},
                           {str("././@LongLink"), 'K', str("t/target.rig"), {}, true},
                           {str("t/PaxHeaders/s"), 'x', records, {}, false},
                           entry("t/s", '0', "hello"),
                           entry("t/after.rig", '0', "after")};
    tar = tar_of(&a, entries, 6);
    CHECK_STR(tar_listing(&a, tar),
              (const char *)string_printf(&a, STR_FMT "=long\np.rig=hello\nafter.rig=after\n",
                                          STR_ARG(string_slice(long_name, 2, 120)))
                  .data);
    check_tar_damage(tar);
    arena_free(&a);
}
