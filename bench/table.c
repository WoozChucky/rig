// table, C's side: inserts COUNT keys into a hand copy of Basic's Table
// (modules/Basic/table.rig), as table.rig does, each key's value its
// index, and then looks up COUNT keys, half of them keys it set: an even
// lookup is the next key of the seed-42 stream restarted, an odd one the
// next of the seed-7 stream, mostly not there. It copies hash_bytes, hash for an
// int key (the 64-bit FNV-1a of the key's 8 bytes, in memory's order),
// Table_Entry, table_probe, table_make_room, table_set and table_find,
// with the same constants and steps: open addressing with linear probing,
// the probe starting at hash & (capacity - 1) and stepping one entry,
// wrapping, past removed ones until it finds the key or an empty entry; a
// set first rehashes the table unless one more key leaves at most three
// quarters of the entries used or removed, to a capacity of 16 at first
// and then twice as much when the keys and the new one would fill more
// than half; a rehash allocates the new entries, zeroes them with a byte
// loop as set_memory does, copies each used entry to where its stored hash
// puts it, and gives the old entries back once the set is done. The table
// is passed to table_probe and table_find by value, as Rig passes it. The
// keys come from the generator table.rig describes. The program prints the
// table's count, the number of lookups that found their key, and the sum
// of the values found, by wrapping u64 arithmetic.
//
// It includes no header: the machine building it may have no C library's
// headers, so it declares what it calls, as the C library has them.

int printf(const char *format, ...);
void *malloc(unsigned long long size);
void free(void *memory);

#define COUNT 4800000

typedef long long s64;
typedef unsigned long long u64;
typedef unsigned char u8;

enum { EMPTY, USED, REMOVED };

// An entry of a Table(int, int): the key's full hash, the entry's state,
// the key and its value, laid out as Rig lays out a struct's fields.
struct entry {
    u64 hash;
    s64 state;
    s64 key;
    s64 value;
};

// A Table(int, int): count, removed, capacity, entries and the allocator,
// a procedure and its data, 48 bytes as in Rig, passed by value as Rig
// passes it. The allocator's two pointers stay zero: C's malloc stands for
// the context's allocator, which Rig's first set takes.
struct table {
    s64 count;
    s64 removed;
    s64 capacity;
    struct entry *entries;
    void *allocator_proc;
    void *allocator_data;
};

// The 64-bit FNV-1a hash of count bytes from data.
static u64 hash_bytes(const u8 *data, s64 count) {
    u64 hash = 14695981039346656037ULL;
    if (count <= 0) return hash;
    for (s64 i = 0; i < count; i++) {
        hash ^= data[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

// Hash of an int key: its 8 bytes, read from a copy.
static u64 hash(s64 key) {
    s64 copy = key;
    return hash_bytes((const u8 *)&copy, sizeof(s64));
}

// What table_probe gives: the index of the key's entry or -1, and where
// the key would go if it were set.
struct probed {
    s64 found;
    s64 slot;
};

static struct probed table_probe(struct table table, u64 key_hash, s64 key) {
    s64 found = -1;
    s64 slot = -1;
    struct probed result;
    if (table.capacity == 0) {
        result.found = found;
        result.slot = slot;
        return result;
    }
    s64 mask = table.capacity - 1;
    s64 index = (s64)(key_hash & (u64)mask);
    for (s64 n = 1; n <= table.capacity; n++) {
        struct entry *entry = table.entries + index;
        if (entry->state == EMPTY) {
            if (slot < 0) slot = index;
            result.found = found;
            result.slot = slot;
            return result;
        }
        if (entry->state == REMOVED) {
            if (slot < 0) slot = index;
        } else if (entry->hash == key_hash && entry->key == key) {
            result.found = index;
            result.slot = slot;
            return result;
        }
        index = (index + 1) & mask;
    }
    result.found = found;
    result.slot = slot;
    return result;
}

// Makes room for a set's key: nothing changes while one more key leaves at
// most three quarters of the entries used or removed; otherwise the table
// is rehashed into new entries. The old entries are returned, for the set
// to give back.
static struct entry *table_make_room(struct table *table) {
    if ((table->count + table->removed + 1) * 4 <= table->capacity * 3) return 0;
    s64 new_capacity = table->capacity;
    if (table->capacity == 0) {
        new_capacity = 16;
    } else if ((table->count + 1) * 2 > table->capacity) {
        new_capacity = table->capacity * 2;
    }
    s64 bytes = new_capacity * sizeof(struct entry);
    struct entry *new_entries = malloc(bytes);
    u8 *to = (u8 *)new_entries;
    for (s64 i = 0; i < bytes; i++) to[i] = 0;

    s64 mask = new_capacity - 1;
    for (s64 i = 0; i < table->capacity; i++) {
        struct entry *from = table->entries + i;
        if (from->state == USED) {
            s64 index = (s64)(from->hash & (u64)mask);
            while ((new_entries + index)->state != EMPTY) {
                index = (index + 1) & mask;
            }
            *(new_entries + index) = *from;
        }
    }
    struct entry *old_entries = table->entries;
    table->entries = new_entries;
    table->capacity = new_capacity;
    table->removed = 0;
    return old_entries;
}

static s64 *table_set(struct table *table, s64 key, s64 value) {
    u64 key_hash = hash(key);
    struct entry *old_entries = table_make_room(table);
    struct probed probed = table_probe(*table, key_hash, key);
    s64 at = probed.found;
    if (probed.found < 0) {
        at = probed.slot;
        struct entry *entry = table->entries + at;
        if (entry->state == REMOVED) table->removed -= 1;
        entry->hash = key_hash;
        entry->state = USED;
        entry->key = key;
        table->count += 1;
    }
    struct entry *entry = table->entries + at;
    entry->value = value;
    free(old_entries);
    return &entry->value;
}

static s64 *table_find(struct table table, s64 key) {
    s64 found = table_probe(table, hash(key), key).found;
    if (found < 0) return 0;
    return &(table.entries + found)->value;
}

int main(void) {
    struct table table = {0, 0, 0, 0, 0, 0};

    u64 x = 42;
    for (s64 i = 0; i < COUNT; i++) {
        x = x * 6364136223846793005ULL + 1442695040888963407ULL;
        table_set(&table, (s64)(x >> 33), i);
    }

    s64 hits = 0;
    u64 sum = 0;
    x = 42;
    u64 y = 7;
    for (s64 i = 0; i < COUNT; i++) {
        s64 key;
        if (i % 2 == 0) {
            x = x * 6364136223846793005ULL + 1442695040888963407ULL;
            key = (s64)(x >> 33);
        } else {
            y = y * 6364136223846793005ULL + 1442695040888963407ULL;
            key = (s64)(y >> 33);
        }
        s64 *found = table_find(table, key);
        if (found != 0) {
            hits += 1;
            sum += (u64)*found;
        }
    }
    printf("%lld\n", table.count);
    printf("%lld\n", hits);
    printf("%llu\n", sum);
    return 0;
}
