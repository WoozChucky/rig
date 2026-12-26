// test_base.cpp: the containers' tests (issue #3), most written before the
// containers from the contract in base.h, then the tests of the helpers at
// its end: MD5's, SHA-256's, CRC-32's and hex_lower's (issue #253), and the
// paths' (path_absolute, load_path, is_rig_file).

#include "test.h"

// --- Arena ---

TEST(arena_memory_is_zeroed_and_aligned) {
    Arena a = arena_make();
    for (u64 size = 1; size <= 100; size++) {
        u8 *p = (u8 *)arena_alloc(&a, size, 16);
        CHECK_EQ((u64)p % 16, 0);
        for (u64 i = 0; i < size; i++) CHECK_EQ(p[i], 0);
    }
    arena_free(&a);
}

TEST(arena_allocations_do_not_overlap) {
    Arena a = arena_make();
    u8 *first = (u8 *)arena_alloc(&a, 64);
    memset(first, 0xAA, 64);
    u8 *second = (u8 *)arena_alloc(&a, 64);
    memset(second, 0xBB, 64);
    for (int i = 0; i < 64; i++) CHECK_EQ(first[i], 0xAA);
    arena_free(&a);
}

TEST(arena_takes_requests_bigger_than_a_block) {
    // From the heap, or, of 1 MiB or more, in the system's own pages.
    Arena a = arena_make(1024);
    const s64 sizes[] = {10000, 3000000, 10000, 3000000};
    for (int round = 0; round < 2; round++) {
        for (s64 size : sizes) {
            u8 *big = (u8 *)arena_alloc(&a, (u64)size, 4096);
            CHECK_EQ((u64)(uintptr_t)big % 4096, 0);
            CHECK(big[0] == 0 && big[size / 2] == 0 && big[size - 1] == 0);
            memset(big, 0xFF, (size_t)size);
            u8 *after = (u8 *)arena_alloc(&a, 16);
            CHECK(after + 16 <= big || after >= big + size);
        }
        arena_reset(&a);
    }
    arena_free(&a);
}

TEST(arena_reset_reuses_memory) {
    Arena a = arena_make();
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < 100000; i++) {
            u8 *p = (u8 *)arena_alloc(&a, 32);
            CHECK_EQ(p[31], 0);  // zeroed, even memory used before the reset
            p[31] = 0xFF;
        }
        arena_reset(&a);
    }
    arena_free(&a);
}

TEST(arena_reset_keeps_its_blocks) {
    // After a reset the same allocations get the same memory, and the
    // arena holds no more than before, round after round, even when a big
    // request comes first and grows every round.
    Arena a = arena_make(1024);
    u8 *first_seen = nullptr;
    u64 held = 0;
    for (int round = 0; round < 5; round++) {
        arena_alloc(&a, 5000 + 100 * (u64)round);  // bigger than a block
        u8 *mine = (u8 *)arena_alloc(&a, 16);
        for (int i = 0; i < 200; i++) arena_alloc(&a, 16);
        if (round == 0) first_seen = mine;
        CHECK(mine == first_seen);
        arena_reset(&a);
        if (round == 0) held = arena_reserved(&a);
        CHECK_EQ(arena_reserved(&a), held);
    }
    arena_free(&a);
}

TEST(a_big_request_leaves_the_current_block_alone) {
    // The big request gets a block of its own; the small ones around it
    // stay together in the current block, none of its room wasted.
    Arena a = arena_make(1024);
    u8 *before = (u8 *)arena_alloc(&a, 16, 16);
    u8 *big = (u8 *)arena_alloc(&a, 10000, 16);
    u8 *after = (u8 *)arena_alloc(&a, 16, 16);
    CHECK(after == before + 16);
    CHECK(big + 10000 <= before || big >= after + 16);
    arena_free(&a);
}

TEST(arena_aligns_beyond_malloc) {
    Arena a = arena_make(1024);
    u64 aligns[] = {1, 2, 64, 512, 4096};
    for (u64 align : aligns) {
        for (int i = 0; i < 4; i++) {
            u8 *p = (u8 *)arena_alloc(&a, 24, align);
            CHECK_EQ((u64)(uintptr_t)p % align, 0);
            CHECK_EQ(p[23], 0);
            p[23] = 1;
        }
    }
    arena_free(&a);
}

TEST(arena_free_keeps_the_block_size) {
    Arena a = arena_make(1024);
    arena_alloc(&a, 100);
    arena_free(&a);
    CHECK_EQ(arena_reserved(&a), 0);
    arena_alloc(&a, 100);  // usable again, as if new: one block of 1024
    CHECK_EQ(arena_reserved(&a), 1024);
    arena_free(&a);
}

TEST(arena_zero_initialised_works) {
    // A struct holding an arena is made with {}, so {} must be a usable,
    // empty arena with the default block size.
    Arena a = {};
    for (int i = 0; i < 1000; i++) {
        u8 *p = (u8 *)arena_alloc(&a, 100);
        CHECK_EQ(p[99], 0);
    }
    arena_free(&a);
}

TEST(arena_new_gives_zeroed_structs) {
    struct Point { s64 x, y; };
    Arena a = arena_make();
    Point *p = arena_new<Point>(&a);
    CHECK_EQ(p->x, 0);
    CHECK_EQ(p->y, 0);
    Point *many = arena_new_array<Point>(&a, 10);
    CHECK_EQ(many[9].y, 0);
    arena_free(&a);
}

// --- String ---

TEST(strings_compare_by_content) {
    Arena a = arena_make();
    String copy = string_copy(&a, str("abc"));
    CHECK(copy.data != str("abc").data || copy.count == 0);
    CHECK(string_eq(str("abc"), copy));
    CHECK(!string_eq(str("abc"), str("abd")));
    CHECK(!string_eq(str("ab"), str("abc")));
    CHECK(string_eq(str(""), str("")));
    CHECK_EQ(str("hello").count, 5);
    arena_free(&a);
}

TEST(empty_strings_may_have_no_data) {
    Arena a = arena_make();
    String none = {nullptr, 0};
    CHECK(string_eq(none, str("")));
    CHECK(string_eq(str(""), none));
    CHECK(!string_eq(none, str("x")));
    CHECK_EQ(string_copy(&a, none).count, 0);
    CHECK_EQ(string_copy(&a, str("")).count, 0);
    CHECK_STR(string_cstr(&a, none), "");
    CHECK_EQ(string_slice(none, 0, 0).count, 0);
    arena_free(&a);
}

TEST(string_cstr_and_printf_terminate) {
    Arena a = arena_make();
    const char *c = string_cstr(&a, string_slice(str("hi there"), 0, 2));
    CHECK_EQ(strlen(c), 2);
    CHECK_STR(c, "hi");
    String s = string_printf(&a, "x=%d %s", 42, "hi");
    CHECK_STR(s, "x=42 hi");
    CHECK_EQ(s.data[s.count], 0);
    arena_free(&a);
}

TEST(string_printf_has_no_length_limit) {
    // The linker's whole output goes through string_printf, so it can be
    // long: no fixed-size buffer may cut it.
    Arena a = arena_make();
    s64 n = 100000;
    char *big = (char *)arena_alloc(&a, (u64)n + 1, 1);
    memset(big, 'x', (size_t)n);
    big[n - 1] = 'y';
    String s = string_printf(&a, "[%s]", big);
    CHECK_EQ(s.count, n + 2);
    if (s.count == n + 2) {
        CHECK_EQ(s.data[n], 'y');
        CHECK_EQ(s.data[n + 1], ']');
        CHECK_EQ(s.data[s.count], 0);
    }
    arena_free(&a);
}

TEST(freeing_what_was_never_used_is_fine) {
    // A zero-initialised ({}) arena, array or table, freed before any use.
    Arena a = {};
    arena_free(&a);
    Array<s64> numbers = {};
    array_free(&numbers);
    CHECK_EQ(numbers.count, 0);
    Table<s64> table = {};
    table_free(&table);
    CHECK_EQ(table.count, 0);
}

TEST(string_slice_views_the_middle) {
    String hello = str("Hello, World!");
    String world = string_slice(hello, 7, 5);
    CHECK_STR(world, "World");
    CHECK(world.data == hello.data + 7);  // a view, not a copy
    CHECK_EQ(string_slice(hello, 13, 0).count, 0);
}

// --- Array ---

TEST(array_grows_and_keeps_values) {
    Array<s64> a = {};
    for (s64 i = 0; i < 1000; i++) array_add(&a, i);
    CHECK_EQ(a.count, 1000);
    for (s64 i = 0; i < 1000; i++) CHECK_EQ(a[i], i);
    CHECK_EQ(array_pop(&a), 999);
    CHECK_EQ(a.count, 999);
    array_free(&a);
    CHECK_EQ(a.count, 0);
}

TEST(array_reserve_keeps_count) {
    Array<s64> a = {};
    array_reserve(&a, 100);
    CHECK(a.capacity >= 100);
    CHECK_EQ(a.count, 0);
    array_add(&a, 7);
    CHECK_EQ(a[0], 7);
    array_free(&a);
}

TEST(array_holds_structs) {
    String words[] = {str("one"), str("two"), str("three")};
    Array<String> a = {};
    for (String w : words) array_add(&a, w);
    CHECK_STR(a[2], "three");
    array_free(&a);
}

TEST(array_add_of_its_own_element_while_growing) {
    // At count == capacity, array_add moves the data; the value added was
    // read from the old data, so it must be copied before the move.
    Array<String> a = {};
    for (int i = 0; i < 8; i++) array_add(&a, str("abc"));
    CHECK_EQ(a.count, a.capacity);
    array_add(&a, a[0]);
    CHECK_STR(a[8], "abc");
    array_free(&a);
}

// --- Table ---

TEST(table_finds_what_was_put) {
    Arena keys = arena_make();
    Table<s64> t = {};
    for (s64 i = 0; i < 1000; i++) table_put(&t, string_printf(&keys, "k%lld", (long long)i), i);
    CHECK_EQ(t.count, 1000);
    for (s64 i = 0; i < 1000; i++) {
        s64 *value = table_get(&t, string_printf(&keys, "k%lld", (long long)i));
        CHECK(value != nullptr);
        if (value) CHECK_EQ(*value, i);
    }
    table_free(&t);
    arena_free(&keys);
}

TEST(table_misses_and_replaces) {
    Table<s64> t = {};
    CHECK(table_get(&t, str("absent")) == nullptr);  // an empty table too
    table_put(&t, str("k1"), 1);
    table_put(&t, str("k1"), 7);
    CHECK_EQ(t.count, 1);
    CHECK_EQ(*table_get(&t, str("k1")), 7);
    CHECK(table_get(&t, str("absent")) == nullptr);
    table_put(&t, str(""), 3);
    CHECK_EQ(*table_get(&t, str("")), 3);
    table_free(&t);
    CHECK_EQ(t.count, 0);
}

TEST(table_holds_structs_and_the_empty_key_once) {
    struct Point { s64 x, y; };
    Table<Point> t = {};
    table_put(&t, str(""), Point{1, 2});
    table_put(&t, String{nullptr, 0}, Point{3, 4});  // the same key
    CHECK_EQ(t.count, 1);
    Point *p = table_get(&t, str(""));
    CHECK(p != nullptr);
    if (p) CHECK_EQ(p->y, 4);
    table_free(&t);
}

TEST(table_tells_apart_keys_that_differ_in_case) {
    // Keys like these differ only in the low bits' neighbours, the classic
    // way to make a weak hash put many keys in the same slot.
    const char *keys[] = {"x", "X", "foo", "Foo", "FOO", "a", "q", "i", "y", "tmp1", "tmpA", "tmpQ"};
    Table<s64> t = {};
    for (s64 i = 0; i < 12; i++) table_put(&t, str(keys[i]), i);
    CHECK_EQ(t.count, 12);
    for (s64 i = 0; i < 12; i++) {
        s64 *v = table_get(&t, str(keys[i]));
        CHECK(v != nullptr);
        if (v) CHECK_EQ(*v, i);
    }
    table_free(&t);
}

// How many slots a lookup of key looks at: its first slot, then each one
// after it, up to the key's own.
static s64 probes(Table<s64> *t, String key) {
    s64 n = 1;
    for (u64 i = table_first_slot(t, hash_string(key)); !string_eq(t->slots[i].key, key); i = table_next_slot(t, i)) n++;
    return n;
}

TEST(table_spreads_short_and_numbered_keys) {
    // A look inside: the keys a compiler's tables hold most, one-letter
    // names and numbered temporaries, must start in different slots, or
    // every lookup walks a long run of them. Linear probing at most three
    // quarters full averages under 2.5 probes for well-spread keys.
    Arena keys = arena_make();
    Table<s64> letters = {};
    for (char c = 'a'; c <= 'z'; c++) table_put(&letters, string_copy(&keys, String{(const u8 *)&c, 1}), c);
    bool seen[64] = {};
    s64 distinct = 0;
    CHECK_EQ(letters.capacity, 64);
    for (char c = 'a'; c <= 'z'; c++) {
        u64 slot = table_first_slot(&letters, hash_string(String{(const u8 *)&c, 1}));
        if (slot < 64 && !seen[slot]) {
            seen[slot] = true;
            distinct++;
        }
    }
    CHECK(distinct >= 20);

    Table<s64> numbered = {};
    for (s64 i = 0; i < 1000; i++) table_put(&numbered, string_printf(&keys, "k%lld", (long long)i), i);
    s64 total = 0;
    for (s64 i = 0; i < 1000; i++) total += probes(&numbered, string_printf(&keys, "k%lld", (long long)i));
    CHECK(total < 2500);

    table_free(&letters);
    table_free(&numbered);
    arena_free(&keys);
}

// A thing that hangs off a hash tree's root, found by its number.
struct Tree_Thing {
    s64 number;
    Tree_Thing *next[2];
};

// The link of the thing numbered `number`, hashed by `hash`, or the empty
// one where it would go; *steps, how many others came before it.
static Tree_Thing **tree_link(Tree_Thing **root, s64 number, u64 hash, s64 *steps) {
    *steps = 0;
    Tree_Thing **at = root;
    while (*at && (*at)->number != number) {
        at = hash_tree_next((*at)->next, &hash);
        ++*steps;
    }
    return at;
}

TEST(a_hash_tree_finds_what_hangs_off_it) {
    // Each of a thousand things is found again, in some tens of steps at
    // most, and a number none has ends at an empty link.
    static Tree_Thing things[1000] = {};
    Tree_Thing *root = nullptr;
    s64 steps = 0;
    for (s64 i = 0; i < 1000; i++) {
        things[i].number = i;
        Tree_Thing **link = tree_link(&root, i, hash_add(0, (u64)i), &steps);
        CHECK(!*link);
        *link = &things[i];
    }
    s64 most = 0;
    for (s64 i = 0; i < 1000; i++) {
        CHECK(*tree_link(&root, i, hash_add(0, (u64)i), &steps) == &things[i]);
        if (steps > most) most = steps;
    }
    CHECK(most < 40);
    CHECK(!*tree_link(&root, 1000, hash_add(0, 1000), &steps));

    // Things of one hash follow each other, past its 64 bits too.
    static Tree_Thing alike[100] = {};
    root = nullptr;
    for (s64 i = 0; i < 100; i++) {
        alike[i].number = i;
        *tree_link(&root, i, ~0ull, &steps) = &alike[i];
        CHECK_EQ(steps, i);
    }
    for (s64 i = 0; i < 100; i++) CHECK(*tree_link(&root, i, ~0ull, &steps) == &alike[i]);

    // The order of the values a hash is made of counts.
    CHECK(hash_add(hash_add(0, 1), 2) != hash_add(hash_add(0, 2), 1));
}

TEST(replacing_a_value_never_grows_the_table) {
    // A look inside: capacity is private, but growing on a replacement
    // would be wasted work, and would move every value for nothing.
    Arena keys = arena_make();
    Table<s64> t = {};
    s64 i = 0;
    while (t.count == 0 || (t.count + 1) * 4 <= t.capacity * 3) {
        table_put(&t, string_printf(&keys, "k%lld", (long long)i), i);
        i++;
    }
    s64 capacity = t.capacity;  // one more new key would grow it
    for (s64 k = 0; k < i; k++) table_put(&t, string_printf(&keys, "k%lld", (long long)k), -k);
    CHECK_EQ(t.capacity, capacity);
    CHECK_EQ(*table_get(&t, str("k0")), 0);
    CHECK_EQ(*table_get(&t, str("k1")), -1);
    table_free(&t);
    arena_free(&keys);
}

TEST(hash_string_is_fnv1a) {
    // The reference values of 64-bit FNV-1a.
    CHECK_EQ(hash_string(str("")), 0xcbf29ce484222325ull);
    CHECK_EQ(hash_string(str("a")), 0xaf63dc4c8601ec8cull);
    CHECK_EQ(hash_string(str("foobar")), 0x85944171f73967e8ull);
}

// --- MD5 and paths (milestone 2c; #load's paths, issue #112) ---

// md5 of `text`, as the 32 lowercase hex digits a checksum is written in.
static String md5_hex(Arena *a, const char *text) {
    u8 digest[16];
    md5(str(text), digest);
    return hex_lower(a, digest, 16);
}

TEST(md5_matches_rfc_1321) {
    // The test suite of RFC 1321's appendix A.5. The last two are longer
    // than a 64-byte block, and the 62-byte one leaves too little room in its
    // last block for the padding's length, which then takes a block of its
    // own.
    Arena a = arena_make();
    CHECK_STR(md5_hex(&a, ""), "d41d8cd98f00b204e9800998ecf8427e");
    CHECK_STR(md5_hex(&a, "a"), "0cc175b9c0f1b6a831c399e269772661");
    CHECK_STR(md5_hex(&a, "abc"), "900150983cd24fb0d6963f7d28e17f72");
    CHECK_STR(md5_hex(&a, "message digest"), "f96b697d7cb7938d525a2f31aaf161d0");
    CHECK_STR(md5_hex(&a, "abcdefghijklmnopqrstuvwxyz"), "c3fcd3d76192e4007dfb496cca67e13b");
    CHECK_STR(md5_hex(&a, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"),
              "d174ab98d277d9f5a5611c2c9f419d9f");
    CHECK_STR(md5_hex(&a, "12345678901234567890123456789012345678901234567890123456789012345678901234567890"),
              "57edf4a22be3c955ac49da2e2107b67a");
    arena_free(&a);
}

// --- SHA-256, CRC-32 and hex (a library's checksum and gzip's, issue #253) ---

// sha256 of `bytes`, as the 64 lowercase hex digits sha256sum prints.
static String sha256_hex(Arena *a, String bytes) {
    u8 digest[32];
    sha256(bytes, digest);
    return hex_lower(a, digest, 32);
}

// `count` copies of the letter a, in the arena.
static String letters_a(Arena *a, s64 count) {
    u8 *bytes = arena_new_array<u8>(a, count);
    memset(bytes, 'a', (size_t)count);
    return String{bytes, count};
}

TEST(sha256_matches_fips_180_4) {
    // FIPS 180-4's examples (one block, two blocks, and a million a's),
    // then the lengths around a block's end: 55 bytes leave just room for
    // the padding's 0x80 and 8-byte length in the block, 56 don't, so the
    // length takes a block of its own, and 63, 64 and 65 cross the block's
    // end itself.
    Arena a = arena_make();
    CHECK_STR(sha256_hex(&a, str("")), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_STR(sha256_hex(&a, str("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_STR(sha256_hex(&a, str("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK_STR(sha256_hex(&a, str("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmno"
                                 "pqrlmnopqrsmnopqrstnopqrstu")),
              "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
    CHECK_STR(sha256_hex(&a, letters_a(&a, 1000000)),
              "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK_STR(sha256_hex(&a, letters_a(&a, 55)), "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    CHECK_STR(sha256_hex(&a, letters_a(&a, 56)), "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
    CHECK_STR(sha256_hex(&a, letters_a(&a, 63)), "7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34");
    CHECK_STR(sha256_hex(&a, letters_a(&a, 64)), "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
    CHECK_STR(sha256_hex(&a, letters_a(&a, 65)), "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0");
    arena_free(&a);
}

TEST(sha256_in_pieces) {
    // The same digest whatever the pieces are, across a block's end, a
    // piece filling what's held exactly, pieces of nothing, and the padding
    // taking a block of its own.
    Arena a = arena_make();
    String text = str("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
                      "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu");
    const char *whole = "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1";
    const s64 sizes[] = {1, 3, 55, 63, 64, 65, 111, 112};
    for (s64 size : sizes) {
        Sha256 hash;
        sha256_begin(&hash);
        for (s64 at = 0; at < text.count; at += size) {
            sha256_add(&hash, String{nullptr, 0});
            sha256_add(&hash, string_slice(text, at, at + size <= text.count ? size : text.count - at));
        }
        u8 digest[32];
        sha256_end(&hash, digest);
        CHECK_STR(hex_lower(&a, digest, 32), whole);
    }
    Sha256 nothing;
    sha256_begin(&nothing);
    u8 digest[32];
    sha256_end(&nothing, digest);
    CHECK_STR(hex_lower(&a, digest, 32), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    arena_free(&a);
}

TEST(arena_adopt_takes_an_array) {
    // An array's bytes, after the room left for the arena's record, become
    // the arena's as they are, and go with it.
    Arena a = arena_make(1024);
    Array<u8> bytes = {};
    for (s64 i = 0; i < ARENA_ADOPT_ROOM; i++) array_add(&bytes, (u8)0xFF);  // whatever is there
    for (int i = 0; i < 5000; i++) array_add(&bytes, (u8)('a' + i % 26));
    String taken = arena_adopt(&a, &bytes);
    CHECK_EQ(bytes.count, 0);
    CHECK(bytes.data == nullptr);
    CHECK_EQ(taken.count, 5000);
    CHECK_EQ(taken.data[0], 'a');
    CHECK_EQ(taken.data[4999], (u8)('a' + 4999 % 26));
    CHECK_EQ(arena_reserved(&a), 5000);
    // The arena goes on as before, and frees the block with its own.
    CHECK_EQ(*(u8 *)arena_alloc(&a, 10), 0);
    CHECK_EQ(arena_reserved(&a), 5000 + 1024);
    arena_reset(&a);
    CHECK_EQ(arena_reserved(&a), 1024);
    arena_free(&a);
}

TEST(crc32_check_values) {
    // CRC-32's check value is that of "123456789". A CRC continued from
    // the CRC of the bytes before is the CRC of them all, which is how gzip
    // takes it over output that grows; nothing at all is 0.
    CHECK_EQ(crc32(str("123456789")), 0xcbf43926u);
    CHECK_EQ(crc32(str("abc")), 0x352441c2u);
    CHECK_EQ(crc32(str("456789"), crc32(str("123"))), 0xcbf43926u);
    CHECK_EQ(crc32(str("")), 0);

    // zlib's crc32, which LLVM calls (llvm_compression_stubs.cpp): the same
    // CRC, continued the same way, and a null buffer, zlib's way to ask for
    // the starting value, 0.
    CHECK_EQ(crc32(0ul, (const unsigned char *)"123456789", 9u), 0xcbf43926u);
    CHECK_EQ(crc32(crc32(0ul, (const unsigned char *)"123", 3u), (const unsigned char *)"456789", 6u), 0xcbf43926u);
    CHECK_EQ(crc32(0ul, nullptr, 0u), 0);
}

TEST(hex_lower_is_zero_terminated) {
    // Both of a byte's digits, high first, and the zero after the digits,
    // which a byte allocated right after them must not take.
    Arena a = arena_make();
    const u8 bytes[] = {0x0f, 0xa0, 0x00, 0xff};
    String hex = hex_lower(&a, bytes, 4);
    *arena_new_array<u8>(&a, 1) = 'x';
    CHECK_STR(hex, "0fa000ff");
    CHECK_EQ(hex.data[hex.count], 0);
    arena_free(&a);
}

// path_absolute on Windows (`windows` true) or Linux, from `directory`.
static String absolute(Arena *a, const char *directory, const char *path, bool windows) {
    return path_absolute(a, str(directory), str(path), windows);
}

TEST(source_path_is_absolute_and_normalised) {
    Arena a = arena_make();
    // Windows: either slash separates, and the result has backslashes; . and
    // .. are resolved by their text.
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "tests/run/x.rig", true), "C:\\dev\\rig\\tests\\run\\x.rig");
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "..\\other\\.\\x.rig", true), "C:\\dev\\other\\x.rig");
    // A drive makes a path absolute; a leading separator alone means the
    // root of the current directory's drive.
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "D:/a/b.rig", true), "D:\\a\\b.rig");
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "\\x.rig", true), "C:\\x.rig");
    // A drive with no separator after it, "C:x.rig", is relative to that
    // drive's current directory: the directory, when it's on the same drive
    // (whatever the letter's case); another drive's isn't known, so its root
    // stands for it.
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "C:x.rig", true), "C:\\dev\\rig\\x.rig");
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "c:..\\other\\x.rig", true), "C:\\dev\\other\\x.rig");
    CHECK_STR(absolute(&a, "c:\\dev\\rig", "C:x.rig", true), "c:\\dev\\rig\\x.rig");
    CHECK_STR(absolute(&a, "C:\\dev\\rig", "D:x.rig", true), "D:\\x.rig");
    CHECK_STR(absolute(&a, "\\\\server\\share\\dev", "C:x.rig", true), "C:\\x.rig");
    // A drive's root as the directory (os_current_directory keeps its
    // separator), doubled separators, and .. above the root, which stays
    // there.
    CHECK_STR(absolute(&a, "C:\\", "x.rig", true), "C:\\x.rig");
    CHECK_STR(absolute(&a, "C:\\dev", "a//b\\\\c.rig", true), "C:\\dev\\a\\b\\c.rig");
    CHECK_STR(absolute(&a, "C:\\dev", "..\\..\\..\\x.rig", true), "C:\\x.rig");
    // An empty path is the directory itself, and nothing of it is read: not
    // even its first byte, which a {} String doesn't have.
    CHECK_STR(absolute(&a, "C:\\dev", "", true), "C:\\dev");
    CHECK_STR(path_absolute(&a, str("C:\\dev"), String{}, true), "C:\\dev");
    CHECK_STR(path_absolute(&a, str("/home"), String{}, false), "/home");
    // A network share's \\server\share is its root, as a drive is.
    CHECK_STR(absolute(&a, "\\\\server\\share\\dev", "..\\..\\x.rig", true), "\\\\server\\share\\x.rig");
    CHECK_STR(absolute(&a, "C:\\dev", "//server/share/x.rig", true), "\\\\server\\share\\x.rig");
    // A path with the \\?\ prefix has the drive, or the network share,
    // after it as its root: "\\?\C:", "\\?\UNC\server\share".
    CHECK_STR(absolute(&a, "C:\\dev", "\\\\?\\C:\\a\\..\\..\\x.rig", true), "\\\\?\\C:\\x.rig");
    CHECK_STR(absolute(&a, "C:\\dev", "\\\\?\\UNC\\server\\share\\a\\..\\..\\x.rig", true),
              "\\\\?\\UNC\\server\\share\\x.rig");
    // UNC in any case.
    CHECK_STR(absolute(&a, "C:\\dev", "\\\\?\\unc\\server\\share\\a\\..\\..\\x.rig", true),
              "\\\\?\\unc\\server\\share\\x.rig");
    // Linux: only / separates (a backslash is part of a name).
    CHECK_STR(absolute(&a, "/home/n/rig", "../x.rig", false), "/home/n/x.rig");
    CHECK_STR(absolute(&a, "/home/n/rig", "/abs/./y.rig", false), "/abs/y.rig");
    CHECK_STR(absolute(&a, "/home/n/rig", "tests/run/x.rig", false), "/home/n/rig/tests/run/x.rig");
    CHECK_STR(absolute(&a, "/", "x.rig", false), "/x.rig");
    CHECK_STR(absolute(&a, "/home", "../../x.rig", false), "/x.rig");
    CHECK_STR(absolute(&a, "/home", "a\\b.rig", false), "/home/a\\b.rig");
    arena_free(&a);
}

TEST(path_last_name_after_the_last_separator) {
    // '/' always; '\' and a drive's ':' only by Windows' rules. A name
    // alone, or a path ending in a separator, is itself, or nothing.
    CHECK_STR(path_last_name(str("lib/libgreet.so"), false), "libgreet.so");
    CHECK_STR(path_last_name(str("/usr/lib/libz.so.1"), false), "libz.so.1");
    CHECK_STR(path_last_name(str("lib\\greet.dll"), false), "lib\\greet.dll");
    CHECK_STR(path_last_name(str("C:\\lib/greet.dll"), true), "greet.dll");
    CHECK_STR(path_last_name(str("C:\\lib\\greet.dll"), true), "greet.dll");
    CHECK_STR(path_last_name(str("C:main.exe"), true), "main.exe");
    CHECK_STR(path_last_name(str("C:main.exe"), false), "C:main.exe");
    CHECK_STR(path_last_name(str("main"), true), "main");
    CHECK_STR(path_last_name(str("out/"), false), "");
    CHECK_STR(path_last_name(str(""), false), "");
}

TEST(path_directory_is_before_the_last_name) {
    // The separators ending it dropped, however many and of either kind on
    // Windows; on Linux a backslash is part of a name.
    CHECK_STR(path_directory(str("nodir/prog.exe"), true), "nodir");
    CHECK_STR(path_directory(str("n1/n2/prog"), false), "n1/n2");
    CHECK_STR(path_directory(str("with space/prog"), false), "with space");
    CHECK_STR(path_directory(str("a//prog"), false), "a");
    CHECK_STR(path_directory(str("a\\/prog"), true), "a");
    CHECK_STR(path_directory(str("a\\b/prog"), false), "a\\b");  // Linux: one name
    CHECK_STR(path_directory(str("prog"), true), "");
    // A root keeps one separator: without it, "" would be no directory, and
    // "C:" the drive's current directory.
    CHECK_STR(path_directory(str("/prog"), false), "/");
    CHECK_STR(path_directory(str("//prog"), false), "/");
    CHECK_STR(path_directory(str("\\prog.exe"), true), "\\");
    CHECK_STR(path_directory(str("C:\\prog.exe"), true), "C:\\");
    CHECK_STR(path_directory(str("\\\\?\\C:\\prog.exe"), true), "\\\\?\\C:\\");
    // A directory ending in no separator stays as it is.
    CHECK_STR(path_directory(str("C:prog.exe"), true), "C:");
    // A share's root names the same directory without its separator, so it
    // drops it, as any directory does, where a drive's root keeps its own.
    CHECK_STR(path_directory(str("\\\\server\\share\\prog.exe"), true), "\\\\server\\share");
}

TEST(path_names_directory_by_its_last_name) {
    CHECK(path_names_directory(str("out/"), false));
    CHECK(path_names_directory(str("out\\"), true));
    CHECK(!path_names_directory(str("out\\"), false));  // Linux: a file named out backslash
    CHECK(path_names_directory(str("."), false));
    CHECK(path_names_directory(str(".."), true));
    CHECK(path_names_directory(str("a/."), false));
    CHECK(path_names_directory(str("bin/.."), false));
    CHECK(path_names_directory(str("C:"), true));
    CHECK(!path_names_directory(str("prog"), false));
    CHECK(!path_names_directory(str(".hidden"), false));
    CHECK(!path_names_directory(str("..."), false));
    CHECK(!path_names_directory(str("out/prog"), true));
    // Windows drops the dots and spaces that end a name, so one of dots,
    // and spaces after a dot, is the directory's; spaces alone get .exe.
    CHECK(path_names_directory(str("out/..."), true));
    CHECK(path_names_directory(str(". ."), true));
    CHECK(path_names_directory(str("out\\. "), true));
    CHECK(!path_names_directory(str("out/ "), true));
    CHECK(!path_names_directory(str("out/a."), true));
}

TEST(string_list_joins_for_a_message) {
    Arena a = arena_make();
    Array<String> items = {};
    CHECK_STR(string_list(&a, items, " and "), "");
    array_add(&items, str("a"));
    CHECK_STR(string_list(&a, items, " and "), "a");
    array_add(&items, str("b"));
    CHECK_STR(string_list(&a, items, " or "), "a or b");
    array_add(&items, str("c"));
    CHECK_STR(string_list(&a, items, " and "), "a, b and c");
    array_free(&items);
    arena_free(&a);
}

// load_path on Windows (`windows` true) or Linux: `written`, the path of a
// #load, from the file at `from`.
static String loaded(Arena *a, const char *from, const char *written, bool windows) {
    return load_path(a, str(from), str(written), windows);
}

TEST(load_path_joins_and_keeps_absolute) {
    Arena a = arena_make();
    // A relative path is the loading file's directory, as its path names
    // it, followed by the path as written (on Windows its separators then
    // take the directory's, see load_path_joins_in_its_directorys_separator).
    CHECK_STR(loaded(&a, "src/main.rig", "world/map.rig", false), "src/world/map.rig");
    CHECK_STR(loaded(&a, "main.rig", "a.rig", false), "a.rig");
    CHECK_STR(loaded(&a, "src\\main.rig", "a.rig", true), "src\\a.rig");
    // On Windows either separator ends the directory, whichever comes last,
    // and the path keeps the ones it had.
    CHECK_STR(loaded(&a, "src/main.rig", "a.rig", true), "src/a.rig");
    CHECK_STR(loaded(&a, "src\\sub/main.rig", "a.rig", true), "src\\sub/a.rig");
    CHECK_STR(loaded(&a, "src/sub\\main.rig", "a.rig", true), "src/sub\\a.rig");
    // On Linux a backslash is part of a name, so src\main.rig is a file in
    // the current directory.
    CHECK_STR(loaded(&a, "src\\main.rig", "a.rig", false), "a.rig");
    // On Windows a drive with no separator after it, C:main.rig, is a file
    // in that drive's current directory, so the files it loads are too: the
    // drive is its directory. On Linux C: is a name like any other.
    CHECK_STR(loaded(&a, "C:main.rig", "a.rig", true), "C:a.rig");
    CHECK_STR(loaded(&a, "C:main.rig", "a.rig", false), "a.rig");
    // An absolute path stays as it is: on Linux one starting with '/'; on
    // Windows one with a drive, or starting with either separator.
    CHECK_STR(loaded(&a, "src/main.rig", "/x/a.rig", false), "/x/a.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "/x/a.rig", true), "/x/a.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "C:\\x\\a.rig", true), "C:\\x\\a.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "\\x\\a.rig", true), "\\x\\a.rig");
    // A drive alone is enough, with no separator after it: C:a.rig is a
    // file in that drive's current directory, not in src.
    CHECK_STR(loaded(&a, "src/main.rig", "C:a.rig", true), "C:a.rig");
    // On Linux neither a drive nor a backslash makes a path absolute: both
    // are part of a name.
    CHECK_STR(loaded(&a, "src/main.rig", "C:\\x\\a.rig", false), "src/C:\\x\\a.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "C:a.rig", false), "src/C:a.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "\\x\\a.rig", false), "src/\\x\\a.rig");
    // On Windows a file named with the \\?\ prefix, as some tools name
    // files, is opened by its path as it is: '/' doesn't separate there, and
    // ".." isn't resolved. So the path of a file it loads is resolved here,
    // with \ only, no higher than the prefix's drive or share.
    CHECK_STR(loaded(&a, "\\\\?\\C:\\x\\main.rig", "sub/b.rig", true), "\\\\?\\C:\\x\\sub\\b.rig");
    CHECK_STR(loaded(&a, "\\\\?\\C:\\x\\y\\main.rig", "./../b.rig", true), "\\\\?\\C:\\x\\b.rig");
    CHECK_STR(loaded(&a, "\\\\?\\C:\\x\\main.rig", "../../b.rig", true), "\\\\?\\C:\\b.rig");
    CHECK_STR(loaded(&a, "\\\\?\\UNC\\server\\share\\main.rig", "../b.rig", true),
              "\\\\?\\UNC\\server\\share\\b.rig");
    CHECK_STR(loaded(&a, "\\\\?\\unc\\server\\share\\main.rig", "../b.rig", true),
              "\\\\?\\unc\\server\\share\\b.rig");
    // On Linux \\?\ is a name like any other.
    CHECK_STR(loaded(&a, "\\\\?\\C:\\x\\main.rig", "sub/b.rig", false), "sub/b.rig");
    arena_free(&a);
}

TEST(load_path_joins_in_its_directorys_separator) {
    // On Windows a joined path is written in the separator that ends from's
    // directory, each '/' and '\' of `written` made that one, so a module's
    // paths, absolute with \, have \ only (issue #285), and a file named
    // src/main.rig keeps '/'. Only the last separator of from decides, and
    // from's own text is kept.
    Arena a = arena_make();
    // Windows: the joined part takes the separator that ends from's directory.
    CHECK_STR(loaded(&a, "C:\\r\\modules\\foo\\module.rig", "lib/foo", true), "C:\\r\\modules\\foo\\lib\\foo");
    CHECK_STR(loaded(&a, "src\\main.rig", "world/map.rig", true), "src\\world\\map.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "world\\map.rig", true), "src/world/map.rig");
    CHECK_STR(loaded(&a, "src/main.rig", "world/map.rig", true), "src/world/map.rig");
    CHECK_STR(loaded(&a, "src\\sub/main.rig", "x\\a.rig", true), "src\\sub/x/a.rig");
    CHECK_STR(loaded(&a, "src/sub\\main.rig", "x/y\\a.rig", true), "src/sub\\x\\y\\a.rig");
    CHECK_STR(loaded(&a, "\\\\server\\share\\main.rig", "lib/foo", true), "\\\\server\\share\\lib\\foo");
    // Not joined (no directory, or an absolute path): as written.
    CHECK_STR(loaded(&a, "main.rig", "lib/foo", true), "lib/foo");
    CHECK_STR(loaded(&a, "main.rig", "lib\\foo", true), "lib\\foo");
    CHECK_STR(loaded(&a, "src\\main.rig", "C:/x/a.rig", true), "C:/x/a.rig");
    CHECK_STR(loaded(&a, "src\\main.rig", "/x/a.rig", true), "/x/a.rig");
    // A directory that is a drive alone, C:, ends in no separator: the
    // joined part keeps its own.
    CHECK_STR(loaded(&a, "C:main.rig", "lib/foo", true), "C:lib/foo");
    // Linux: unchanged, a backslash is a name's.
    CHECK_STR(loaded(&a, "src/main.rig", "world\\map.rig", false), "src/world\\map.rig");
    CHECK_STR(loaded(&a, "/r/modules/foo/module.rig", "lib/foo", false), "/r/modules/foo/lib/foo");
    arena_free(&a);
}

TEST(only_rig_files_end_in_rig) {
    CHECK(is_rig_file(str("hello.rig")));
    CHECK(is_rig_file(str("out/HELLO.RIG")));
    CHECK(!is_rig_file(str("hello.rig.exe")));
    CHECK(!is_rig_file(str("rig")));
    CHECK(!is_rig_file(str("hellorig")));
}
