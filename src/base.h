// base.h: the compiler's containers. Every other part of Rig is built on
// these four, so they're written first (issue #3).
//
//   Arena   memory handed out in order and freed all at once
//   String  a view of bytes: a pointer and a count, not zero-terminated
//   Array   a growable array
//   Table   a hash table from String keys to values
//
// and hash trees, links in the things themselves that find one by its hash.
//
// Arena's fields, and Table's but count, are private: nothing outside this
// file and base.cpp looks inside them. Array's and String's fields are
// public, because the rest of the compiler reads them directly.
//
// At the end, helpers on bytes that need nothing else: making a path absolute
// (milestone 2c's debug information) and joining one (a cached library's,
// issue #253), the path a #load names and whether a path names a .rig file
// (issue #112), MD5 (the debug information's too), and SHA-256, CRC-32, UTF-8
// and hex digits (a library's checksum, its archive's, and its names, issue
// #253).

#pragma once

#include "common.h"

// Whether the compiler runs on Windows: the host whose paths it reads and
// writes, whichever system a program is built for (target_host() answers
// that, the LLVM backend's, which the front end doesn't depend on). The
// compiler building rig answers it, as it does for all.cpp's choice of
// os_windows.cpp.
#ifdef _WIN32
static const bool HOST_IS_WINDOWS = true;
#else
static const bool HOST_IS_WINDOWS = false;
#endif
// The other two hosts Rig builds on, asked the same way: Linux, and macOS
// (Apple Silicon). Exactly one of the three is true.
#ifdef __linux__
static const bool HOST_IS_LINUX = true;
#else
static const bool HOST_IS_LINUX = false;
#endif
#ifdef __APPLE__
static const bool HOST_IS_MACOS = true;
#else
static const bool HOST_IS_MACOS = false;
#endif

// ---------------------------------------------------------------------------
// Arena

// An arena is a chain of blocks, each a header followed by its bytes.
// Allocating moves `used` forward in the current block; when it's full the
// next block takes over. Blocks are never moved, so a pointer the arena
// gave out stays valid until arena_reset or arena_free.
struct Arena_Block {
    Arena_Block *next;
    u64 size;       // bytes after the header
    u64 used;       // of those, how many are taken, alignment padding included
    bool is_pages;  // its memory is os_zeroed_pages', not the heap's: only for a large request
};

struct Arena {
    Arena_Block *first;    // the chain of blocks of block_size bytes, in order
    Arena_Block *current;  // the one being filled; the ones after it are free
    Arena_Block *big;      // blocks of their own, for requests bigger than a block
    u64 block_size;        // 0 means the default, so {} works
};

// Running out of memory isn't a bug in the compiler, so it isn't an
// assertion: it says so and exits with status 1. heap_realloc is realloc
// that never returns null, for the containers that live on the heap.
[[noreturn]] void out_of_memory();
void *heap_realloc(void *p, u64 size);

// The bytes count elements of element_size take. A negative count is a bug
// in the compiler. One too big for memory is out of memory: unchecked, the
// product would wrap around to a small size, and the writes that follow
// would run past the end.
inline u64 array_bytes(u64 element_size, s64 count) {
    RIG_ASSERT(count >= 0);
    if ((u64)count > UINT64_MAX / element_size) out_of_memory();
    return element_size * (u64)count;
}

// An empty arena. Its first block, block_size bytes, is allocated on the
// first arena_alloc that fits in one. A zero-initialised arena
// (Arena a = {};) must work too, as an empty arena with the default block
// size: other structs hold arenas, and {} is how they're made.
Arena arena_make(u64 block_size = 64 * 1024);

// size bytes aligned to align (a power of two), zeroed. A request larger
// than the block size gets a block of its own. Never returns null: running
// out of memory stops the compiler.
void *arena_alloc(Arena *a, u64 size, u64 align = 8);

// Frees everything allocated at once, keeping the blocks to reuse. The
// blocks of requests bigger than a block go back to the system.
void arena_reset(Arena *a);

// How many bytes the arena's blocks hold, handed out or not: what it
// costs, for tests and statistics.
u64 arena_reserved(Arena *a);

// Gives the memory back to the system. The arena can be used again after,
// as if new. Fine on an arena never used.
void arena_free(Arena *a);


template<typename T>
T *arena_new(Arena *a) {
    return (T *)arena_alloc(a, sizeof(T), alignof(T));
}

template<typename T>
T *arena_new_array(Arena *a, s64 count) {
    return (T *)arena_alloc(a, array_bytes(sizeof(T), count), alignof(T));
}

// ---------------------------------------------------------------------------
// String

struct String {
    const u8 *data;
    s64 count;
};

// For printf: printf("name: " STR_FMT "\n", STR_ARG(name));
#define STR_FMT "%.*s"
#define STR_ARG(s) (int)(s).count, (const char *)(s).data

// A view of a C string, no copy.
String str(const char *cstr);

// Same bytes, same length.
bool string_eq(String a, String b);

// A copy in the arena.
String string_copy(Arena *a, String s);

// A zero-terminated copy in the arena, for C functions.
const char *string_cstr(Arena *a, String s);

// printf into the arena. The result is also zero-terminated (the zero is
// past count, not counted). No fixed limit on its length: a fixed buffer
// won't do (the C library's own limit is INT_MAX bytes). The attribute has
// clang check each call's arguments against its format, as for printf.
String string_printf(Arena *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

// count bytes from start; asserts they're inside s.
String string_slice(String s, s64 start, s64 count);

// ---------------------------------------------------------------------------
// Array

// No_Deduce<T>::Type is T, written so C++ doesn't use that parameter to work
// out T. Without it, array_add(&numbers, 7) on an Array<s64> fails to
// compile: T would be s64 from the array and int from the 7.
template<typename T>
struct No_Deduce {
    typedef T Type;
};

// A growable array on the heap (malloc and realloc), its capacity doubling
// from 8 when full. Zero-initialised ({}) is a valid empty array.
template<typename T>
struct Array {
    T *data;
    s64 count;
    s64 capacity;

    // Asserts 0 <= i < count.
    T &operator[](s64 i) {
        RIG_ASSERT(i >= 0 && i < count);
        return data[i];
    }
};

// Makes room for at least `capacity` elements without changing count; it
// never shrinks the array.
template<typename T>
void array_reserve(Array<T> *a, s64 capacity) {
    if (capacity <= a->capacity) return;
    // realloc keeps the elements and moves them if it has to, so pointers
    // into the old data are invalid after this (as after any array_add).
    a->data = (T *)heap_realloc(a->data, array_bytes(sizeof(T), capacity));
    a->capacity = capacity;
}

template<typename T>
void array_add(Array<T> *a, typename No_Deduce<T>::Type value) {
    // Doubling makes adding n elements cost O(n) copies in all: on average
    // each element is copied at most once more, however big the array gets.
    if (a->count == a->capacity) array_reserve(a, a->capacity == 0 ? 8 : a->capacity * 2);
    // value is a copy, so this is safe even when it came from the array
    // itself and the reserve above moved the data.
    a->data[a->count] = value;
    a->count++;
}

// Removes and returns the last element; asserts there is one.
template<typename T>
T array_pop(Array<T> *a) {
    RIG_ASSERT(a->count > 0);
    a->count--;
    return a->data[a->count];
}

// Frees the memory; the array is empty again. Fine on an array never used.
template<typename T>
void array_free(Array<T> *a) {
    free(a->data);  // free(nullptr) does nothing, so a never-used array is fine
    *a = {};
}

// The room arena_adopt needs before an array's bytes: its record of them.
const s64 ARENA_ADOPT_ROOM = sizeof(Arena_Block);

// Hands the bytes of `bytes`, an array on the heap, to the arena `a`
// without copying them, as a block of its own, freed with the arena's;
// *bytes is left empty. Their first ARENA_ADOPT_ROOM bytes are room the
// caller left for the arena's record of the block, and what's after them
// is returned, the arena's from now. For a result too big to copy
// cheaply, built in an array as it grows: gzip's unpacked archive, up to
// 1 GiB, which a copy would hold twice at once.
String arena_adopt(Arena *a, Array<u8> *bytes);

// `items` joined for a message, in the arena: the last two by `last`
// (" and ", " or "), any others by ", ". So "a", "a and b", "a, b and c";
// "" for none.
String string_list(Arena *a, Array<String> items, const char *last);

// ---------------------------------------------------------------------------
// Table

// 64-bit FNV-1a: start from 0xcbf29ce484222325; for each byte, xor it in,
// then multiply by 0x100000001b3.
u64 hash_string(String s);

// A hash table from String keys to V, open addressing. Zero-initialised
// ({}) is a valid empty table. Keys aren't copied: the caller keeps their
// bytes alive as long as the table.
// Open addressing: every key lives in the slots array itself, not in
// lists hanging off it. A key's hash picks its first slot; if that slot
// holds another key, it tries the next one, and so on (linear probing),
// until it finds the key or an empty slot. Keeping at least a quarter of
// the slots empty keeps those runs short.
//
// The slot count is a power of two, 2^k, so a slot is k bits of the hash.
// Which k bits matters, because FNV-1a spreads its input unevenly:
// - Not the bottom k (the usual hash % capacity). FNV-1a multiplies, and in
//   a product the low bits depend only on the low bits, so its low k bits
//   come from each byte's low k bits alone: "x" and "X", or "foo" and
//   "Foo", differ by 32 = 2^5 and share a slot in tables of 32 or fewer.
// - Not the top k either. The last byte is xored into the low 8 bits just
//   before the last multiplication, by 2^40 + 0x1b3, which moves it up to
//   about bit 48 and only rarely further: "a" to "z" all have the same top
//   4 bits, and t0 to t9 the same top 5.
// So the hash is mixed first: multiplied by 2^64 divided by the golden
// ratio, an odd number whose bits look random. The top bits of that
// product depend on every bit of the hash, and they're the slot. This is
// Fibonacci hashing (Knuth, The Art of Computer Programming, volume 3).
template<typename V>
struct Table_Slot {
    String key;
    V value;
    u64 hash;   // the key's: most mismatches are told apart without comparing
                // the strings, and growing doesn't hash every key again
    bool used;  // an empty slot has used == false (the empty string is a valid key)
};

template<typename V>
struct Table {
    s64 count;     // how many keys it holds
    s64 capacity;  // slots, 0 or a power of two
    s32 shift;     // 64 - k when capacity is 2^k: x >> shift is x's top k bits
    Table_Slot<V> *slots;
};

// The first slot a hash tries, then the next one, wrapping around.
template<typename V>
u64 table_first_slot(Table<V> *t, u64 hash) {
    return (hash * 0x9E3779B97F4A7C15ull) >> t->shift;  // 2^64 / 1.6180339887...
}

template<typename V>
u64 table_next_slot(Table<V> *t, u64 i) {
    return (i + 1) & ((u64)t->capacity - 1);
}

// The slot holding key, or the empty slot where it would go. The table
// must have at least one empty slot, which the load limit guarantees.
template<typename V>
Table_Slot<V> *table_find_slot(Table<V> *t, String key, u64 hash) {
    for (u64 i = table_first_slot(t, hash);; i = table_next_slot(t, i)) {
        Table_Slot<V> *slot = &t->slots[i];
        if (!slot->used) return slot;
        if (slot->hash == hash && string_eq(slot->key, key)) return slot;
    }
}

// Moves every key into a slots array twice as big (16 to start). Each key
// goes to a new place, because its slot depends on the capacity. The keys
// are all different, so each one goes to the first empty slot on its way,
// with no need to compare it with the others.
template<typename V>
void table_grow(Table<V> *t) {
    Table<V> old = *t;
    t->capacity = old.capacity == 0 ? 16 : old.capacity * 2;
    t->shift = old.capacity == 0 ? 64 - 4 : old.shift - 1;  // 16 = 2^4; doubling adds a bit
    u64 bytes = array_bytes(sizeof(Table_Slot<V>), t->capacity);
    t->slots = (Table_Slot<V> *)heap_realloc(nullptr, bytes);
    memset(t->slots, 0, bytes);  // every slot empty: used == false
    for (s64 i = 0; i < old.capacity; i++) {
        if (!old.slots[i].used) continue;
        u64 j = table_first_slot(t, old.slots[i].hash);
        while (t->slots[j].used) j = table_next_slot(t, j);
        t->slots[j] = old.slots[i];
    }
    free(old.slots);
}

// Adds key, or replaces its value if it's already there.
template<typename V>
void table_put(Table<V> *t, String key, typename No_Deduce<V>::Type value) {
    u64 hash = hash_string(key);
    Table_Slot<V> *slot = t->capacity > 0 ? table_find_slot(t, key, hash) : nullptr;
    if (!slot || !slot->used) {
        // A new key. If it would make the table more than three quarters
        // full, grow first; growing moves every key, so look for its place
        // again. (Replacing a value never grows the table.)
        if ((t->count + 1) * 4 > t->capacity * 3) {
            table_grow(t);
            slot = table_find_slot(t, key, hash);
        }
        slot->used = true;
        slot->key = key;
        slot->hash = hash;
        t->count++;
    }
    slot->value = value;
}

// The key's value, or null when the key isn't there. The pointer stays
// valid until a table_put of a new key, which may move every value.
template<typename V>
V *table_get(Table<V> *t, String key) {
    if (t->capacity == 0) return nullptr;  // never used: no slots to look in
    Table_Slot<V> *slot = table_find_slot(t, key, hash_string(key));
    return slot->used ? &slot->value : nullptr;
}

// Frees the memory; the table is empty again. Fine on a table never used.
template<typename V>
void table_free(Table<V> *t) {
    free(t->slots);
    *t = {};
}

// An address as a Table key, for a table keyed by a node or a type: the 8
// bytes of the pointer at `pointer`, where they are. A lookup's key is
// needed only while it looks, so the caller's own pointer will do; the key
// table_put keeps must last as long as the table, so it's copied into an
// arena (string_copy), only when the lookup finds nothing.
String pointer_key(const void *const *pointer);

// ---------------------------------------------------------------------------
// Hash trees

// A hash tree finds a thing again among many that hang off one root, as a
// Table does: the array types of one element (types.cpp), the instances of
// one generic (check_generic.cpp). Its links are in the things themselves,
// two in each, so it takes no memory of its own: things that live in an
// arena are freed with it, where a Table's slots, on the heap, would have to
// be freed apart, and with one or two things under a root there's nothing
// more to make.
//
// A search starts at the root's link with the hash of what it looks for. At
// each thing that isn't it, the hash's top bit says which of the thing's two
// links to follow, and the next bit is the next thing's. The search ends at
// the link that holds what it looks for, or at an empty one, which is where
// that would go. Hashes that differ part ways sooner or later, and good ones
// at about every second thing, so n things are found in about log2 n steps.
// Those of one hash follow each other, as in a list.
template<typename T>
T **hash_tree_next(T *(&links)[2], u64 *hash) {
    T **next = &links[*hash >> 63];
    *hash <<= 1;
    return next;
}

// `value`, a number or an address, added to `hash` (0 to start), for a hash
// tree: multiplied as a Table's first slot is (table_first_slot), so its top
// bits depend on every bit of `value`, and those brought down to the low
// ones for the next value.
u64 hash_add(u64 hash, u64 value);

// ---------------------------------------------------------------------------
// Paths and checksums. The debug information (milestone 2c) names each
// source file of the program by its absolute path (path_absolute), so an
// editor's breakpoint (which names files that way) finds it, with the MD5
// of its bytes, so a debugger can tell the file has changed since the
// program was built. load_path finds the file a #load names (issue #112), and
// is_rig_file says whether a path names a source file.

// `path` made absolute: joined to `directory` (an absolute path, as
// os_current_directory gives) when it's relative, its "." segments dropped
// and each ".." taking away the segment before it, by the text alone (no
// link is followed, and the file needn't exist); ".." at the root stays at
// the root. On Windows (`windows`) both / and \ separate, and the result
// has \ only. A root there is a drive, "C:", or a network share's
// "\\server\share", with the \\?\ prefix or without it ("\\?\C:",
// "\\?\UNC\server\share"): a path with one is absolute, and a path that
// starts with a separator but has none takes directory's. A drive with no
// separator after it, "C:x.rig", is relative to that drive's current
// directory: on directory's drive that's directory; another drive's the
// process can't know, so its root stands for it ("D:x.rig" is "D:\x.rig").
// On Linux only / separates. The result has no separator doubled, and none
// at its end but a root's own ("C:\", "/").
String path_absolute(Arena *a, String directory, String path, bool windows);

// Where `#load "written"` in the file at `from` points (issue #112):
// `written` itself when it's absolute (on Linux, `windows` false, when it
// starts with '/'; on Windows when it starts with a drive, "C:", or with
// either separator); otherwise from's text up to and including its last
// separator (\ counts only on Windows), followed by `written`, so a file
// loaded from src/main.rig as "world/map.rig" is src/world/map.rig. On
// Windows each separator of `written`, '/' or '\', is written there as the
// one that ends from's directory, so the path isn't mixed by the join:
// src\main.rig's "world/map.rig" is src\world\map.rig, a module's paths,
// absolute with \, have \ only, and src/main.rig's keep '/'; from's own
// text is kept as it is. On Windows a `from` with a drive and no
// separator, "C:main.rig", is in that drive's current directory, so "C:"
// is its directory, which ends in no separator to follow: its "a.rig" is
// "C:a.rig", and its "lib/foo" "C:lib/foo". A `from` with the \\?\ prefix
// is a path Windows opens as it is, with no '/' taken for a separator and
// no ".." resolved, so there the joined path is resolved as path_absolute
// resolves one, with \ only: "\\?\C:\x\main.rig"'s "../sub/a.rig" is
// "\\?\C:\sub\a.rig". Like path_absolute, it works on the text alone:
// nothing is opened, and no link is followed. The result is the path
// messages name the file by. When it's relative, it's read from the
// directory rig runs in, as `from` is.
String load_path(Arena *a, String from, String written, bool windows);

// `directory`, then `name` after the host's separator, in the arena; with
// no separator doubled when the directory ends in one already, as a root
// does ("C:\", "/"). Nothing is looked at on the disk.
String path_join(Arena *a, String directory, String name);

// The last name of `path`, after its last separator: '/', and with
// `windows` '\' and a drive's ':' too, so "C:main.exe"'s is "main.exe".
// What comes before it, path.count less the name's count, is the
// directory, its separator included; a path with no separator is a name
// alone. Nothing is looked at on the disk.
String path_last_name(String path, bool windows);

// The directory `path` is in, by the text: what comes before its last name
// (path_last_name), without the separators that end it, so "nodir/prog"'s
// is "nodir" and "a//prog"'s "a". A root that would name something else
// without its separator keeps one: "/prog"'s is "/", "\prog"'s "\", and
// "C:\prog"'s "C:\", where "C:" would be the drive's current directory. A
// share's root, which names the same directory without it, drops it as any
// directory does: "\\server\share\prog"'s is "\\server\share". A directory
// that ends in no separator stays as it is: "C:prog.exe"'s is "C:". A path
// that is a name alone has none, "". Nothing is looked at on the disk.
String path_directory(String path, bool windows);

// Whether `path` names a directory, not a file, by its last name
// (path_last_name): none, as in "out/" ("out\" too with `windows`, and
// "C:"), or "." or "..", and with `windows` any name of dots, "...", or
// of dots and spaces with a dot among them, ". .": Windows drops the dots
// and spaces ending a name, so it names the directory it's in. rig build
// refuses such an output: no program can be written by that name. Nothing
// is looked at on the disk.
bool path_names_directory(String path, bool windows);

// Whether the path ends in .rig, in any case: on Windows HELLO.RIG and
// hello.rig are the same file, and on Linux .RIG is still plainly meant.
// rig build and rig check take only such a file, and a #load only names one.
bool is_rig_file(String path);

// The MD5 digest of `bytes` (RFC 1321) in `out`, its 16 bytes in the order
// they're written: printed as 32 hex digits from out[0], it's what md5sum
// shows. MD5 is no longer safe against someone forging a file to match, but
// as a checksum against an accidental change it's what debuggers ask for
// (DWARF 5's and CodeView's file checksums).
void md5(String bytes, u8 out[16]);

// The SHA-256 digest of `bytes` (FIPS 180-4) in `out`, its 32 bytes in the
// order they're written: printed as 64 hex digits from out[0], it's what
// sha256sum shows. A library's checksum in rig.lock is one (issue #253):
// unlike MD5, for which anyone can make two different files with one
// digest, no one is known to be able to make two files with the same
// SHA-256, so a library's author can't swap one tree for another under one
// checksum.
void sha256(String bytes, u8 out[32]);

// SHA-256 over bytes that come in pieces, as a file read a part at a time
// (the cache hashes a tree back from the disk so, holding one part of a
// file at a time, not the file): sha256_begin, then sha256_add with each
// piece in order, then sha256_end gives what sha256 would for them joined.
struct Sha256 {
    u32 state[8];
    u8 block[64];  // the bytes of a block not yet whole
    u64 count;     // the bytes added so far
};
void sha256_begin(Sha256 *s);
void sha256_add(Sha256 *s, String bytes);
void sha256_end(Sha256 *s, u8 out[32]);

// gzip's CRC-32 of `bytes` (RFC 1952: the reflected polynomial 0xEDB88320,
// the one zlib and PNG use too), continuing from `crc`, the CRC-32 of the
// bytes before them: crc32(b, crc32(a)) is the CRC-32 of a followed by b,
// so it can be taken over data that comes in pieces. Of nothing it's 0.
// A checksum against accidents only, which is what gzip asks of it.
u32 crc32(String bytes, u32 crc = 0);

// The length of the UTF-8 character that starts at s.data[at], 1 to 4
// bytes (at must be inside s), or 0 when the bytes there aren't one (RFC 3629): a byte no
// character starts with, a character cut short, one written in more bytes
// than it needs (an overlong form, which a careless reader would take for
// the shorter character, a '/' or a '.'), a UTF-16 surrogate, or a number
// past U+10FFFF. The lead byte rules out 2-byte overlong forms and anything
// past U+13FFFF; the second byte's range rules out the rest: 3- and 4-byte
// overlong forms, the surrogates, and U+110000 to U+13FFFF.
int utf8_length(String s, s64 at);

// Whether `s` is UTF-8 throughout: each of its characters utf8_length's.
// For names and words a user wrote, which messages show and a host's file
// system holds: a library's archive's names, and a lock's URLs and tags.
bool utf8_valid(String s);

// `count` bytes as 2 * count lowercase hex digits, each byte's high digit
// first, in the arena: how a digest is written. Zero-terminated (the zero
// isn't counted), as string_printf's results are.
String hex_lower(Arena *a, const u8 *bytes, s64 count);
