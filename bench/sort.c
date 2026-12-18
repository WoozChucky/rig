// sort, C's side: sorts COUNT ints, as sort.rig does, with a hand
// copy of Basic's sort, sort_by_merging and sort_by_insertion
// (modules/Basic/sort.rig), the same algorithm and constants: the
// insertion cutoff SORT_INSERTION_MAX of 4, the scratch of half the items
// from one allocation, the merge skipped when the halves are in order, a
// left half copied out to scratch and merged back, the right taken only
// when it is less. The comparison is a function passed by pointer, as
// Basic's less is a procedure value passed to sort; at -O2 the optimiser
// inlines it, here as in the Rig side, so neither makes an indirect call.
// The items are a view, a data pointer and a count, passed by value as
// Rig's []int is. The program prints the count, the first and the last of
// the sorted items and a checksum, the sum of items[i] * (i + 1) by
// wrapping u64 arithmetic. The ints come from the generator sort.rig
// describes.
//
// It includes no header: the machine building it may have no C library's
// headers, so it declares what it calls, as the C library has them.

int printf(const char *format, ...);
void *malloc(unsigned long long size);
void free(void *memory);

#define COUNT 12000000
#define SEED 42
#define SORT_INSERTION_MAX 4

typedef long long s64;
typedef unsigned long long u64;

// A view of ints: Rig's []int.
struct view {
    s64 *data;
    s64 count;
};

typedef int (*less_fn)(s64 a, s64 b);

static int less_int(s64 a, s64 b) {
    return a < b;
}

// Sort_by_insertion: each element is taken out, and the ones before it
// that it is less than move up one place.
static void sort_by_insertion(struct view items, less_fn less) {
    if (items.count <= 1) return;
    for (s64 i = 1; i < items.count; i++) {
        s64 item = items.data[i];
        s64 j = i;
        while (j > 0) {
            if (!less(item, items.data[j - 1])) break;
            items.data[j] = items.data[j - 1];
            j -= 1;
        }
        items.data[j] = item;
    }
}

// Sort_by_merging: the halves are sorted, each with the same scratch, and
// merged unless they are in order already.
static void sort_by_merging(struct view items, struct view scratch, less_fn less) {
    s64 count = items.count;
    if (count <= 1) return;
    if (count <= SORT_INSERTION_MAX) {
        sort_by_insertion(items, less);
        return;
    }
    s64 half = count / 2;
    struct view left = items;
    left.count = half;
    struct view right = items;
    right.data = items.data + half;
    right.count = count - half;
    sort_by_merging(left, scratch, less);
    sort_by_merging(right, scratch, less);
    if (!less(items.data[half], items.data[half - 1])) return;

    for (s64 it = 0; it < half; it++) scratch.data[it] = items.data[it];
    s64 i = 0;
    s64 j = half;
    s64 k = 0;
    while (i < half && j < count) {
        if (less(items.data[j], scratch.data[i])) {
            items.data[k] = items.data[j];
            j += 1;
        } else {
            items.data[k] = scratch.data[i];
            i += 1;
        }
        k += 1;
    }
    while (i < half) {
        items.data[k] = scratch.data[i];
        i += 1;
        k += 1;
    }
}

// Sort: up to SORT_INSERTION_MAX items are sorted by insertion, more by
// merging with a scratch of half the items, asked for once and given back.
static void sort(struct view items, less_fn less) {
    s64 count = items.count;
    if (count <= 1) return;
    if (count <= SORT_INSERTION_MAX) {
        sort_by_insertion(items, less);
        return;
    }
    s64 half = count / 2;
    struct view scratch;
    scratch.data = malloc(half * sizeof(s64));
    if (scratch.data == 0) {
        sort_by_insertion(items, less);
        return;
    }
    scratch.count = half;
    sort_by_merging(items, scratch, less);
    free(scratch.data);
}

int main(void) {
    struct view items;
    items.data = malloc(COUNT * sizeof(s64));
    items.count = COUNT;

    u64 x = SEED;
    for (s64 i = 0; i < COUNT; i++) {
        x = x * 6364136223846793005ULL + 1442695040888963407ULL;
        items.data[i] = (s64)(x >> 33);
    }

    sort(items, less_int);

    u64 checksum = 0;
    for (s64 i = 0; i < COUNT; i++) {
        checksum += (u64)items.data[i] * (u64)(i + 1);
    }
    printf("%lld\n", items.count);
    printf("%lld\n", items.data[0]);
    printf("%lld\n", items.data[COUNT - 1]);
    printf("%llu\n", checksum);
    return 0;
}
