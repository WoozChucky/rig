// base.cpp: the containers that aren't templates (issue #3), making a path
// absolute (milestone 2c), the path a #load names and whether a path names
// a .rig file (issue #112), MD5 (milestone 2c), and joining a path,
// SHA-256, CRC-32, UTF-8 and hex digits (issue #253). The templates' bodies are in base.h, where C++
// needs them.

#include "base.h"

#include "os.h"  // os_zeroed_pages, os_free_pages

// ---------------------------------------------------------------------------
// Heap

void out_of_memory() {
    fprintf(stderr, "rig: out of memory\n");
    exit(1);
}

void *heap_realloc(void *p, u64 size) {
    void *q = realloc(p, (size_t)size);
    if (!q && size != 0) out_of_memory();
    return q;
}

// ---------------------------------------------------------------------------
// Arena

static const u64 DEFAULT_BLOCK_SIZE = 64 * 1024;

Arena arena_make(u64 block_size) {
    Arena a = {};
    a.block_size = block_size;
    return a;
}

// The first byte of a block's memory, right after its header.
static u8 *block_data(Arena_Block *b) {
    return (u8 *)(b + 1);
}

// Where an allocation of size bytes aligned to align would start in b, or
// null if it doesn't fit. Alignment is of the address itself, so it works
// for any power of two, even one larger than malloc's own alignment.
static u8 *fit_in_block(Arena_Block *b, u64 size, u64 align) {
    uintptr_t start = (uintptr_t)(block_data(b) + b->used);
    start = (start + (align - 1)) & ~(uintptr_t)(align - 1);  // round up to a multiple of align
    uintptr_t end = (uintptr_t)(block_data(b) + b->size);
    if (start > end || end - start < size) return nullptr;
    return (u8 *)start;
}

// A block for `size` bytes, on the heap or, with `pages`, from
// os_zeroed_pages: zero already, and taking no memory where nothing touches it.
static Arena_Block *new_block(u64 size, bool pages) {
    u64 total = sizeof(Arena_Block) + size;
    Arena_Block *b = (Arena_Block *)(pages ? os_zeroed_pages(total) : heap_realloc(nullptr, total));
    if (!b) out_of_memory();
    *b = {nullptr, size, 0, pages};
    return b;
}

void *arena_alloc(Arena *a, u64 size, u64 align) {
    RIG_ASSERT(align != 0 && (align & (align - 1)) == 0);  // a power of two
    // No machine has this much memory, and the sums below would wrap.
    if (size > UINT64_MAX - align - sizeof(Arena_Block)) out_of_memory();
    u64 block_size = a->block_size ? a->block_size : DEFAULT_BLOCK_SIZE;
    // Room for size bytes wherever the block's free space starts: at most
    // align - 1 bytes of padding come before them.
    u64 needed = size + align - 1;

    Arena_Block *b;
    if (needed > block_size) {
        // Too big for a block: it gets a block of its own, on a separate
        // chain, so the current block's free space is still there for the
        // next small request. One of 1 MiB or more is in pages, as a #run's
        // global of gigabytes should take only the memory the run uses.
        b = new_block(needed, needed >= 1024 * 1024);
        b->next = a->big;
        a->big = b;
    } else {
        b = a->current;
        if (!b || !fit_in_block(b, size, align)) {
            if (b && b->next) {
                // The current block is full, and arena_reset left the next
                // one empty. Every block holds block_size bytes, so it fits.
                b = b->next;
            } else {
                // No block left: make one, after the current one (or as the
                // first). Its leftover space is lost only now, when a request
                // doesn't fit, and it's less than one request.
                Arena_Block *fresh = new_block(block_size, false);
                if (b) {
                    b->next = fresh;
                } else {
                    a->first = fresh;
                }
                b = fresh;
            }
            a->current = b;
        }
    }

    u8 *p = fit_in_block(b, size, align);
    RIG_ASSERT(p != nullptr);
    b->used = (u64)(p + size - block_data(b));
    // Zeroed every time, not when the block is made: after arena_reset the
    // memory holds whatever was there before.
    if (!b->is_pages) memset(p, 0, (size_t)size);
    return p;
}

static void free_chain(Arena_Block *b) {
    while (b) {
        Arena_Block *next = b->next;
        if (b->is_pages) os_free_pages(b);
        else free(b);
        b = next;
    }
}

void arena_reset(Arena *a) {
    for (Arena_Block *b = a->first; b; b = b->next) b->used = 0;
    a->current = a->first;
    // The big requests' blocks go back to the system: their sizes vary, so
    // keeping them for later could only add up.
    free_chain(a->big);
    a->big = nullptr;
}

u64 arena_reserved(Arena *a) {
    u64 total = 0;
    for (Arena_Block *b = a->first; b; b = b->next) total += b->size;
    for (Arena_Block *b = a->big; b; b = b->next) total += b->size;
    return total;
}

String arena_adopt(Arena *a, Array<u8> *bytes) {
    RIG_ASSERT(bytes->count >= ARENA_ADOPT_ROOM);
    // The array's spare capacity goes back to the heap: realloc shrinks a
    // block in place, so the bytes aren't copied.
    u8 *data = (u8 *)heap_realloc(bytes->data, (u64)bytes->count);
    Arena_Block *b = (Arena_Block *)data;
    b->size = (u64)(bytes->count - ARENA_ADOPT_ROOM);
    b->used = b->size;
    b->is_pages = false;
    b->next = a->big;
    a->big = b;
    *bytes = {};
    return String{block_data(b), (s64)b->size};
}

void arena_free(Arena *a) {
    free_chain(a->first);
    free_chain(a->big);
    a->first = nullptr;
    a->current = nullptr;
    a->big = nullptr;  // block_size stays: it's as if new
}

// ---------------------------------------------------------------------------
// String

String str(const char *cstr) {
    return {(const u8 *)cstr, (s64)strlen(cstr)};
}

bool string_eq(String a, String b) {
    if (a.count != b.count) return false;
    // memcmp with a count of 0 is fine, but its pointers must not be null,
    // and an empty view's may be.
    return a.count == 0 || memcmp(a.data, b.data, (size_t)a.count) == 0;
}

String string_copy(Arena *a, String s) {
    u8 *data = (u8 *)arena_alloc(a, (u64)s.count, 1);
    if (s.count > 0) memcpy(data, s.data, (size_t)s.count);
    return {data, s.count};
}

const char *string_cstr(Arena *a, String s) {
    // The arena's memory is zeroed, so the byte after the copy is already 0.
    char *c = (char *)arena_alloc(a, (u64)s.count + 1, 1);
    if (s.count > 0) memcpy(c, s.data, (size_t)s.count);
    return c;
}

String string_printf(Arena *a, const char *fmt, ...) {
    // Twice through vsnprintf: once with no buffer, which only says how many
    // bytes the result needs, then into a buffer of exactly that size. A
    // va_list can be read only once, so the second pass reads a copy.
    va_list args, args2;
    va_start(args, fmt);
    va_copy(args2, args);
    int n = vsnprintf(nullptr, 0, fmt, args);
    va_end(args);
    // vsnprintf fails on a bad format, a bug in the compiler, or on a
    // result over INT_MAX bytes, which nothing Rig prints comes near.
    RIG_ASSERT(n >= 0);
    char *buffer = (char *)arena_alloc(a, (u64)n + 1, 1);
    vsnprintf(buffer, (size_t)n + 1, fmt, args2);
    va_end(args2);
    return {(const u8 *)buffer, n};
}

String string_slice(String s, s64 start, s64 count) {
    RIG_ASSERT(start >= 0 && count >= 0 && start <= s.count && count <= s.count - start);
    return {s.data + start, count};
}

String string_list(Arena *a, Array<String> items, const char *last) {
    String all = string_printf(a, "");
    for (s64 i = 0; i < items.count; i++) {
        const char *separator = i == 0 ? "" : i == items.count - 1 ? last : ", ";
        all = string_printf(a, STR_FMT "%s" STR_FMT, STR_ARG(all), separator, STR_ARG(items[i]));
    }
    return all;
}

// ---------------------------------------------------------------------------
// Table

u64 hash_string(String s) {
    u64 hash = 0xcbf29ce484222325ull;  // FNV's offset basis
    for (s64 i = 0; i < s.count; i++) {
        hash ^= s.data[i];
        hash *= 0x100000001b3ull;  // FNV's 64-bit prime; the product wraps
    }
    return hash;
}

String pointer_key(const void *const *pointer) {
    return {(const u8 *)pointer, (s64)sizeof *pointer};
}

u64 hash_add(u64 hash, u64 value) {
    hash = (hash ^ value) * 0x9E3779B97F4A7C15ull;
    return hash ^ (hash >> 32);
}

// ---------------------------------------------------------------------------
// Paths

static bool is_separator(u8 c, bool windows) {
    return c == '/' || (windows && c == '\\');
}

// Whether p starts with a drive letter and its colon, "C:".
static bool starts_with_drive(String p) {
    u8 c = p.count > 0 ? p.data[0] : 0;
    bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    return p.count >= 2 && letter && p.data[1] == ':';
}

// Whether p starts with \\?\, which has Windows open the path as it is:
// '/' doesn't separate in it, and "." and ".." aren't resolved. Only with
// backslashes: //?/ is normalised as any path is.
static bool starts_verbatim(String p) {
    return p.count >= 4 && p.data[0] == '\\' && p.data[1] == '\\' && p.data[2] == '?' && p.data[3] == '\\';
}

// How many of p's first bytes are a Windows root: 2 for a drive's "C:", all
// of "\\server\share" for a network share (either slash), 0 for none. After
// the \\?\ prefix the root is the drive, "\\?\C:", or the network share,
// "\\?\UNC\server\share".
static s64 windows_root_length(String p) {
    if (starts_with_drive(p)) return 2;
    if (p.count >= 2 && is_separator(p.data[0], true) && is_separator(p.data[1], true)) {
        // Two names after the two separators: the server's, then the share's.
        // In \\?\C: they're "?" and "C:", which ends the root where the
        // drive's does; in \\?\UNC\server\share (UNC in any case) they come
        // after the UNC.
        s64 i = 2;
        if (starts_verbatim(p) && p.count >= 8 && (p.data[4] | 0x20) == 'u' && (p.data[5] | 0x20) == 'n' &&
            (p.data[6] | 0x20) == 'c' && p.data[7] == '\\') {
            i = 8;
        }
        while (i < p.count && !is_separator(p.data[i], true)) i++;
        if (i < p.count) i++;
        while (i < p.count && !is_separator(p.data[i], true)) i++;
        return i;
    }
    return 0;
}

// Adds the segments of `s`, the names between its separators, to `segments`:
// empty ones (a doubled separator) and "." name nothing and are skipped, and
// ".." takes the last one away, if there's one (at the root there's nothing
// above to go to).
static void add_segments(Array<String> *segments, String s, bool windows) {
    s64 i = 0;
    while (i < s.count) {
        s64 start = i;
        while (i < s.count && !is_separator(s.data[i], windows)) i++;
        String name = string_slice(s, start, i - start);
        if (i < s.count) i++;  // past the separator
        if (name.count == 0 || string_eq(name, str("."))) continue;
        if (string_eq(name, str(".."))) {
            if (segments->count > 0) segments->count--;
            continue;
        }
        array_add(segments, name);
    }
}

String path_absolute(Arena *a, String directory, String path, bool windows) {
    // The root, as written (its separators made the host's below), and the
    // segments after it, resolved.
    String root = {};
    Array<String> segments = {};
    if (windows) {
        s64 own_root = windows_root_length(path);
        s64 directory_root = windows_root_length(directory);
        // "C:x.rig", a drive with no separator after it, is x.rig in that
        // drive's current directory. When the directory is on the same drive
        // (its letter in either case), that's the directory itself: the path
        // after its "C:" is relative to it. The letters are compared only
        // once both are known to have one: an empty path has no first byte.
        bool drive_relative = starts_with_drive(path) && (path.count == 2 || !is_separator(path.data[2], true));
        bool same_drive = drive_relative && starts_with_drive(directory) &&
                          (path.data[0] | 0x20) == (directory.data[0] | 0x20);
        if (same_drive) {
            root = string_slice(directory, 0, directory_root);
            add_segments(&segments, string_slice(directory, directory_root, directory.count - directory_root), true);
            add_segments(&segments, string_slice(path, own_root, path.count - own_root), true);
        } else if (own_root > 0) {
            // A path with a root of its own. Another drive's current
            // directory (a drive-relative path on another drive) isn't known
            // to the process, so that drive's root stands for it: "D:x.rig"
            // is taken as "D:\x.rig".
            root = string_slice(path, 0, own_root);
            add_segments(&segments, string_slice(path, own_root, path.count - own_root), true);
        } else {
            root = string_slice(directory, 0, directory_root);
            // "\x.rig" starts at the root of directory's drive; "x.rig" in
            // the directory itself.
            if (path.count == 0 || !is_separator(path.data[0], true)) {
                String below_root = string_slice(directory, directory_root, directory.count - directory_root);
                add_segments(&segments, below_root, true);
            }
            add_segments(&segments, path, true);
        }
    } else {
        if (path.count == 0 || path.data[0] != '/') add_segments(&segments, directory, false);
        add_segments(&segments, path, false);
    }

    u8 separator = windows ? '\\' : '/';
    Array<u8> out = {};
    for (s64 i = 0; i < root.count; i++) {
        array_add(&out, is_separator(root.data[i], windows) ? separator : root.data[i]);
    }
    for (s64 i = 0; i < segments.count; i++) {
        array_add(&out, separator);
        for (s64 k = 0; k < segments[i].count; k++) array_add(&out, segments[i].data[k]);
    }
    if (segments.count == 0) array_add(&out, separator);  // the root itself: "C:\", "/"
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    array_free(&segments);
    return result;
}

String load_path(Arena *a, String from, String written, bool windows) {
    bool absolute = written.count > 0 && is_separator(written.data[0], windows);
    if (windows && starts_with_drive(written)) absolute = true;
    // from's directory: everything up to its last separator, that included.
    // On Windows, a file with a drive and no separator after it, C:main.rig,
    // is in that drive's current directory, which its "C:" names. A file in
    // the current directory has none, and the path stays as written.
    s64 directory = from.count;
    while (directory > 0 && !is_separator(from.data[directory - 1], windows)) directory--;
    if (windows && directory == 0 && starts_with_drive(from)) directory = 2;
    if (absolute || directory == 0) return string_copy(a, written);
    u8 *out = arena_new_array<u8>(a, directory + written.count);
    memcpy(out, from.data, (size_t)directory);
    if (written.count) memcpy(out + directory, written.data, (size_t)written.count);
    // On Windows the joined part is written in the separator that ends
    // from's directory, so a path isn't mixed by the join: a module's,
    // absolute with \, gets \ only, "lib/foo" being lib\foo there (issue
    // #285), and a file named src/main.rig keeps '/'. A directory that is a
    // drive alone, "C:", ends in no separator, so there's none to follow,
    // and the joined part keeps its own: C:main.rig's "lib/foo" is
    // C:lib/foo.
    u8 separator = from.data[directory - 1];
    if (windows && is_separator(separator, true)) {
        for (s64 i = directory; i < directory + written.count; i++) {
            if (is_separator(out[i], true)) out[i] = separator;
        }
    }
    String joined = {out, directory + written.count};
    // Windows opens a path with the \\?\ prefix as it is, so the joined
    // path is resolved here, as Windows resolves any other: its '/' made
    // '\', and its "." and ".." taken away. Its root is \\?\ and the drive
    // or share after it, so path_absolute needs no directory.
    if (windows && starts_verbatim(from)) return path_absolute(a, String{}, joined, true);
    return joined;
}

String path_join(Arena *a, String directory, String name) {
    char separator = HOST_IS_WINDOWS ? '\\' : '/';
    bool ends_in_one = directory.count > 0 && is_separator(directory.data[directory.count - 1], HOST_IS_WINDOWS);
    if (ends_in_one) return string_printf(a, STR_FMT STR_FMT, STR_ARG(directory), STR_ARG(name));
    return string_printf(a, STR_FMT "%c" STR_FMT, STR_ARG(directory), separator, STR_ARG(name));
}

String path_last_name(String path, bool windows) {
    s64 start = path.count;
    while (start > 0 && !is_separator(path.data[start - 1], windows) && !(windows && path.data[start - 1] == ':')) {
        start--;
    }
    return string_slice(path, start, path.count - start);
}

// The separators are dropped from the end of what's before the last name;
// when that leaves nothing, or a name ending in a drive's ':' ("C:",
// "\\?\C:"), the first of them is kept, as the root's.
String path_directory(String path, bool windows) {
    s64 end = path.count - path_last_name(path, windows).count;
    s64 kept = end;
    while (kept > 0 && is_separator(path.data[kept - 1], windows)) kept--;
    bool root = kept == 0 || (windows && path.data[kept - 1] == ':');
    if (root && kept < end) kept++;
    return string_slice(path, 0, kept);
}

// On Windows, spaces alone don't name a directory: an output of them, with
// no dot, gets .exe (rig build's executable_path), and " .exe" is a file's
// name.
bool path_names_directory(String path, bool windows) {
    String name = path_last_name(path, windows);
    if (name.count == 0 || string_eq(name, str(".")) || string_eq(name, str(".."))) return true;
    if (!windows) return false;
    bool dot = false;
    for (s64 i = 0; i < name.count; i++) {
        if (name.data[i] != '.' && name.data[i] != ' ') return false;
        if (name.data[i] == '.') dot = true;
    }
    return dot;
}

bool is_rig_file(String path) {
    if (path.count < 4) return false;
    const u8 *end = path.data + path.count - 4;
    return end[0] == '.' && (end[1] | 0x20) == 'r' && (end[2] | 0x20) == 'i' && (end[3] | 0x20) == 'g';
}

// ---------------------------------------------------------------------------
// MD5 (RFC 1321)
//
// The message is padded to a whole number of 64-byte blocks: a 1 bit (the
// byte 0x80), then zeros, then the message's length in bits, a 64-bit
// little-endian number, in the last 8 bytes. A state of four 32-bit words,
// A B C D, starts at fixed values, and each block in turn is mixed into it:
// read as sixteen little-endian words M[0..15], it goes through 64 steps,
// in four rounds of 16, each of which changes one word of the state by a
// non-linear function of the other three, one word of the block, a
// constant and a rotation. The digest is the final A B C D, each written
// little-endian.

// The constant of each step: the integer part of 2^32 * |sin(i + 1)|, i in
// radians (RFC 1321's table T, written out so the result doesn't depend on
// the C library's sin).
static const u32 md5_constants[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
};

// How far each step rotates: four amounts per round, repeated four times.
static const u8 md5_rotations[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
};

static u32 rotate_left(u32 x, u32 n) {
    return (x << n) | (x >> (32 - n));
}

// Mixes one 64-byte block into the state.
static void md5_block(u32 state[4], const u8 *block) {
    u32 m[16];
    for (int i = 0; i < 16; i++) {
        const u8 *w = block + 4 * i;
        m[i] = (u32)w[0] | (u32)w[1] << 8 | (u32)w[2] << 16 | (u32)w[3] << 24;
    }
    u32 a = state[0], b = state[1], c = state[2], d = state[3];
    for (int i = 0; i < 64; i++) {
        // Each round has its own function of B, C and D, and its own order
        // of going through the block's words.
        u32 f;
        int g;
        if (i < 16) {
            f = (b & c) | (~b & d);  // F: where B is 1, C; elsewhere D
            g = i;
        } else if (i < 32) {
            f = (d & b) | (~d & c);  // G: where D is 1, B; elsewhere C
            g = (5 * i + 1) % 16;
        } else if (i < 48) {
            f = b ^ c ^ d;  // H: parity
            g = (3 * i + 5) % 16;
        } else {
            f = c ^ (b | ~d);  // I
            g = (7 * i) % 16;
        }
        u32 sum = a + f + md5_constants[i] + m[g];  // wrapping, as the RFC's sums
        a = d;
        d = c;
        c = b;
        b = b + rotate_left(sum, md5_rotations[i]);
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

void md5(String bytes, u8 out[16]) {
    u32 state[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    s64 whole = bytes.count / 64 * 64;
    for (s64 i = 0; i < whole; i += 64) md5_block(state, bytes.data + i);

    // The rest of the bytes, then the padding: one more block, or two when
    // the rest leaves fewer than 9 bytes for the 0x80 and the length.
    u8 tail[128] = {};
    s64 rest = bytes.count - whole;
    if (rest > 0) memcpy(tail, bytes.data + whole, (size_t)rest);
    tail[rest] = 0x80;
    s64 tail_size = rest + 9 <= 64 ? 64 : 128;
    u64 bits = (u64)bytes.count * 8;
    for (int i = 0; i < 8; i++) tail[tail_size - 8 + i] = (u8)(bits >> (8 * i));
    for (s64 i = 0; i < tail_size; i += 64) md5_block(state, tail + i);

    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 4; k++) out[4 * i + k] = (u8)(state[i] >> (8 * k));
    }
}

// ---------------------------------------------------------------------------
// SHA-256 (FIPS 180-4)
//
// Padded as MD5 is, to a whole number of 64-byte blocks (0x80, zeros, the
// length in bits in the last 8 bytes), but every number is big-endian: the
// length, the words a block is read as, and the digest. A state of eight
// 32-bit words, H0 to H7, starts at fixed values. Each block is spread
// into a schedule of 64 words (its own sixteen, then each further word
// mixed from four before it), and 64 rounds each mix one schedule word and
// one constant into a working copy of the state, which is added back into
// the state at the block's end. The digest is the final H0 to H7.

// The constant of each round: the first 32 bits of the fractional parts of
// the cube roots of the first 64 primes (FIPS 180-4, 4.2.2).
static const u32 sha256_constants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static u32 rotate_right(u32 x, u32 n) {
    return (x >> n) | (x << (32 - n));
}

// Mixes one 64-byte block into the state.
static void sha256_block(u32 state[8], const u8 *block) {
    u32 w[64];
    for (int i = 0; i < 16; i++) {
        const u8 *b = block + 4 * i;
        w[i] = (u32)b[0] << 24 | (u32)b[1] << 16 | (u32)b[2] << 8 | (u32)b[3];
    }
    for (int i = 16; i < 64; i++) {
        u32 s0 = rotate_right(w[i - 15], 7) ^ rotate_right(w[i - 15], 18) ^ (w[i - 15] >> 3);
        u32 s1 = rotate_right(w[i - 2], 17) ^ rotate_right(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;  // wrapping, as every sum here
    }
    u32 a = state[0], b = state[1], c = state[2], d = state[3];
    u32 e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; i++) {
        u32 sum1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
        u32 choose = (e & f) ^ (~e & g);  // where E is 1, F; elsewhere G
        u32 t1 = h + sum1 + choose + sha256_constants[i] + w[i];
        u32 sum0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
        u32 majority = (a & b) ^ (a & c) ^ (b & c);  // each bit as two of A, B and C have it
        u32 t2 = sum0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

void sha256_begin(Sha256 *s) {
    // The first 32 bits of the fractional parts of the square roots of the
    // first 8 primes (FIPS 180-4, 5.3.3).
    const u32 initial[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                            0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->state, initial, sizeof initial);
    s->count = 0;
}

// Whole blocks are hashed as they're filled; what's left of one waits in
// s->block for the next piece, or for the padding.
void sha256_add(Sha256 *s, String bytes) {
    if (bytes.count == 0) return;  // an empty view's data may be null, which memcpy mustn't be given
    s64 at = 0;
    s64 held = (s64)(s->count % 64);
    s->count += (u64)bytes.count;
    if (held > 0) {
        s64 take = bytes.count < 64 - held ? bytes.count : 64 - held;
        memcpy(s->block + held, bytes.data, (size_t)take);
        at = take;
        if (held + take < 64) return;
        sha256_block(s->state, s->block);
    }
    for (; bytes.count - at >= 64; at += 64) sha256_block(s->state, bytes.data + at);
    if (at < bytes.count) memcpy(s->block, bytes.data + at, (size_t)(bytes.count - at));
}

// The padding, as md5's: a 1 bit, zeros, and the message's length in bits,
// 64 of them, most significant first, to the end of a block, in the one
// block that's held or in two.
void sha256_end(Sha256 *s, u8 out[32]) {
    u8 tail[128] = {};
    s64 rest = (s64)(s->count % 64);
    if (rest > 0) memcpy(tail, s->block, (size_t)rest);
    tail[rest] = 0x80;
    s64 tail_size = rest + 9 <= 64 ? 64 : 128;
    u64 bits = s->count * 8;
    for (int i = 0; i < 8; i++) tail[tail_size - 1 - i] = (u8)(bits >> (8 * i));
    for (s64 i = 0; i < tail_size; i += 64) sha256_block(s->state, tail + i);
    for (int i = 0; i < 8; i++) {
        for (int k = 0; k < 4; k++) out[4 * i + k] = (u8)(s->state[i] >> (24 - 8 * k));
    }
}

void sha256(String bytes, u8 out[32]) {
    Sha256 s;
    sha256_begin(&s);
    sha256_add(&s, bytes);
    sha256_end(&s, out);
}

// ---------------------------------------------------------------------------
// CRC-32 (gzip's, RFC 1952)
//
// The remainder of the message, read as a polynomial over GF(2), divided by
// the CRC's polynomial. "Reflected": each byte's bits are taken from the
// least significant up, so the register shifts right and the polynomial is
// written bit-reversed, 0xEDB88320. The register starts as all ones and is
// inverted at the end, which is why continuing from a CRC inverts it first.
//
// Four bits at a time, from a table of 16: each entry is what shifting
// that 4-bit value out of the register's low end XORs into it, the CRC-32
// step done four times. Two lookups a byte, against eight shifts done bit
// by bit, and a table short enough to check by hand.
static const u32 crc32_nibbles[16] = {
    0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
    0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c,
};

u32 crc32(String bytes, u32 crc) {
    u32 c = ~crc;
    for (s64 i = 0; i < bytes.count; i++) {
        c ^= bytes.data[i];
        c = (c >> 4) ^ crc32_nibbles[c & 15];
        c = (c >> 4) ^ crc32_nibbles[c & 15];
    }
    return ~c;
}

// ---------------------------------------------------------------------------
// UTF-8 (RFC 3629)

int utf8_length(String s, s64 at) {
    u8 c = s.data[at];
    if (c < 0x80) return 1;
    int length;
    u8 low = 0x80, high = 0xbf;
    if (c >= 0xc2 && c <= 0xdf) {
        length = 2;  // 0xc0 and 0xc1 start only overlong forms
    } else if (c >= 0xe0 && c <= 0xef) {
        length = 3;
        if (c == 0xe0) low = 0xa0;   // below: overlong
        if (c == 0xed) high = 0x9f;  // above: the surrogates, U+D800 to U+DFFF
    } else if (c >= 0xf0 && c <= 0xf4) {
        length = 4;
        if (c == 0xf0) low = 0x90;   // below: overlong
        if (c == 0xf4) high = 0x8f;  // above: past U+10FFFF
    } else {
        return 0;
    }
    if (s.count - at < length) return 0;
    if (s.data[at + 1] < low || s.data[at + 1] > high) return 0;
    for (int i = 2; i < length; i++) {
        if ((s.data[at + i] & 0xc0) != 0x80) return 0;
    }
    return length;
}

bool utf8_valid(String s) {
    for (s64 i = 0; i < s.count;) {
        int length = utf8_length(s, i);
        if (length == 0) return false;
        i += length;
    }
    return true;
}

String hex_lower(Arena *a, const u8 *bytes, s64 count) {
    static const char digits[] = "0123456789abcdef";
    // One more for the zero at the end, which the arena's zeroed bytes give.
    u8 *out = arena_new_array<u8>(a, 2 * count + 1);
    for (s64 i = 0; i < count; i++) {
        out[2 * i] = (u8)digits[bytes[i] >> 4];
        out[2 * i + 1] = (u8)digits[bytes[i] & 15];
    }
    return String{out, 2 * count};
}
