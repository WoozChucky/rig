// bits.c: the C of tests/libraries/bindings_unnamed_bitfields' library,
// built by the runner both ways. bits_size and bits_align give C's size
// and alignment of struct Big (0), Small (1) and GapInt (2), which the
// program compares with its own bindings' (spec 10.10).
//
// The runner compiles it -ffreestanding, with nothing but clang, so
// big_make fills its struct's bytes in a loop: clang could make = {0} or
// memset a call to memset, which nothing here defines. RIG_TEST_EXPORT is
// __declspec(dllexport) for the Windows DLL and empty otherwise; BITS_API,
// which the header's declarations start with, is it here.
#define BITS_API RIG_TEST_EXPORT
#include "bits.h"

// A Big whose x is `x`, its unnamed bit-fields' bytes 0xAB rather than
// whatever the stack held.
BITS_API struct Big big_make(int x) {
    struct Big b;
    unsigned char *bytes = (unsigned char *)&b;
    for (unsigned long i = 0; i < sizeof b; i++) bytes[i] = 0xAB;
    b.x = x;
    return b;
}

BITS_API int big_take(struct Big b, int y) {
    return b.x * 1000 + y;
}

BITS_API int big_read(const struct Big *b) {
    return b->x;
}

BITS_API int small_take(struct Small s, int y) {
    return s.c * 100 + s.d * 10 + y;
}

// The bytes of s's unnamed short : 16, which C puts at byte 2 on both
// systems, as a little-endian short's: what a program wrote there.
BITS_API int small_pad(const struct Small *s) {
    const unsigned char *bytes = (const unsigned char *)s;
    return bytes[2] | bytes[3] << 8;
}

BITS_API int gap_read(const struct GapInt *g) {
    return g->x;
}

BITS_API int gap_take(struct GapInt g) {
    return g.x;
}

// A FloatBits whose f is `halves` / 2, its unnamed bit-field's bytes 0xAB.
BITS_API struct FloatBits float_bits_make(int halves) {
    struct FloatBits s;
    unsigned char *bytes = (unsigned char *)&s;
    for (unsigned long i = 0; i < sizeof s; i++) bytes[i] = 0xAB;
    s.f = (float)halves / 2;
    return s;
}

BITS_API int float_bits_read(struct FloatBits s, int after) {
    return (int)(s.f * 200) + after;
}

BITS_API int bits_size(int which) {
    if (which == 0) return (int)sizeof(struct Big);
    if (which == 1) return (int)sizeof(struct Small);
    return (int)sizeof(struct GapInt);
}

BITS_API int bits_align(int which) {
    if (which == 0) return (int)_Alignof(struct Big);
    if (which == 1) return (int)_Alignof(struct Small);
    return (int)_Alignof(struct GapInt);
}
