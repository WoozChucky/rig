// strings, C's side: for i from 0 to N - 1 appends "item ", i in decimal
// and "\n" to a buffer that doubles with realloc, the text with memcpy and
// the number with snprintf into a small stack buffer, and then copies the
// buffer to a string of its own, as strings.rig's builder_to_string does.
// It prints the text's length in bytes and its FNV-1a 64-bit hash.
//
// This pair is the one exception to doing the same work the same way:
// strings.rig uses Basic's String_Builder. Both produce the same bytes,
// which is what the hash proves.
//
// It includes no header: the machine building it may have no C library's
// headers, so it declares what it calls, as the C library has them.

int printf(const char *format, ...);
int snprintf(char *buffer, unsigned long long size, const char *format, ...);
void *malloc(unsigned long long size);
void *realloc(void *memory, unsigned long long size);
void *memcpy(void *to, const void *from, unsigned long long count);

#define N 12000000

typedef long long s64;
typedef unsigned long long u64;
typedef unsigned char u8;

static u8 *data = 0;
static s64 count = 0;
static s64 capacity = 0;

// Appends count bytes of text, doubling the buffer, from 64 bytes, until
// they fit.
static void append(const char *text, s64 length) {
    if (length > capacity - count) {
        s64 new_capacity = capacity > 32 ? capacity * 2 : 64;
        while (new_capacity < count + length) new_capacity *= 2;
        data = realloc(data, new_capacity);
        capacity = new_capacity;
    }
    memcpy(data + count, text, length);
    count += length;
}

int main(void) {
    for (s64 i = 0; i < N; i++) {
        char number[24];
        append("item ", 5);
        int length = snprintf(number, sizeof number, "%lld", i);
        append(number, length);
        append("\n", 1);
    }
    u8 *text = malloc(count);
    memcpy(text, data, count);

    u64 hash = 14695981039346656037ULL;
    for (s64 i = 0; i < count; i++) {
        hash ^= text[i];
        hash *= 1099511628211ULL;
    }
    printf("%lld\n", count);
    printf("%llu\n", hash);
    return 0;
}
