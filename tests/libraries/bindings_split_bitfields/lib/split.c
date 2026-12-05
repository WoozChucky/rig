// split.c: the C of tests/libraries/bindings_split_bitfields' library,
// built by the runner both ways. split_size and split_align give C's size
// and alignment of struct ShortThenInt (0), ThreeUnits (1) and
// FloatThenLong (2), which the program compares with its own bindings'
// (spec 10.10).
//
// The runner compiles it -ffreestanding, with nothing but clang, so each
// function that makes a struct zeroes its bytes in a loop: clang could make
// = {0} or memset a call to memset, which nothing here defines.
// RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and empty
// otherwise; SPLIT_API, which the header's declarations start with, is it
// here.
#define SPLIT_API RIG_TEST_EXPORT
#include "split.h"

// Zeroes the `size` bytes at `p`, padding and unnamed bit-fields among
// them, rather than leave whatever the stack held.
static void zero_bytes(void *p, unsigned long size) {
    unsigned char *bytes = (unsigned char *)p;
    for (unsigned long i = 0; i < size; i++) bytes[i] = 0;
}

SPLIT_API struct ShortThenInt sti_make(int s, int a, int b) {
    struct ShortThenInt v;
    zero_bytes(&v, sizeof v);
    v.s = (short)s;
    v.a = (unsigned char)a;
    v.b = (unsigned int)b;
    return v;
}

SPLIT_API int sti_read(struct ShortThenInt v) {
    return v.s * 10000000 + v.a * 1000000 + (int)v.b;
}

SPLIT_API int sti_read_ptr(const struct ShortThenInt *v) {
    return v->s * 10000000 + v->a * 1000000 + (int)v->b;
}

SPLIT_API struct ThreeUnits tu_make(int c, int a, int b, int d) {
    struct ThreeUnits v;
    zero_bytes(&v, sizeof v);
    v.c = (char)c;
    v.a = (unsigned char)a;
    v.b = (unsigned short)b;
    v.d = (unsigned int)d;
    return v;
}

SPLIT_API int tu_read(struct ThreeUnits v) {
    return v.c * 100000000 + v.a * 10000000 + v.b * 1000 + (int)(v.d % 1000);
}

SPLIT_API void ftl_set(struct FloatThenLong *v, float f, long long b) {
    zero_bytes(v, sizeof *v);
    v->f = f;
    v->b = b;
}

SPLIT_API long long ftl_read(const struct FloatThenLong *v) {
    return (long long)v->f * 1000000000000LL + v->b;
}

SPLIT_API long long ftl_take(struct FloatThenLong v) {
    return (long long)v.f * 1000000000000LL + v.b;
}

SPLIT_API int split_size(int which) {
    if (which == 0) return (int)sizeof(struct ShortThenInt);
    if (which == 1) return (int)sizeof(struct ThreeUnits);
    return (int)sizeof(struct FloatThenLong);
}

SPLIT_API int split_align(int which) {
    if (which == 0) return (int)_Alignof(struct ShortThenInt);
    if (which == 1) return (int)_Alignof(struct ThreeUnits);
    return (int)_Alignof(struct FloatThenLong);
}
