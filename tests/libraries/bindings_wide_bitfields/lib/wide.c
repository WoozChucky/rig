// wide.c: the C of tests/libraries/bindings_wide_bitfields' library, built
// by the runner both ways. wide_size and wide_align give C's size and
// alignment of struct CharThenInt (0), NibbleWord (1), FlagBig (2),
// ShortThenLong (3) and IntCharInt (4), which the program compares with its
// own bindings' (spec 10.10).
//
// The runner compiles it -ffreestanding, with nothing but clang, so each
// function that makes a struct zeroes its bytes in a loop: clang could make
// = {0} or memset a call to memset, which nothing here defines.
// RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and empty
// otherwise; WIDE_API, which the header's declarations start with, is it
// here.
#define WIDE_API RIG_TEST_EXPORT
#include "wide.h"

// Zeroes the `size` bytes at `p`, padding and unnamed bit-fields among
// them, rather than leave whatever the stack held.
static void zero_bytes(void *p, unsigned long size) {
    unsigned char *bytes = (unsigned char *)p;
    for (unsigned long i = 0; i < size; i++) bytes[i] = 0;
}

WIDE_API struct CharThenInt cti_make(int a, int b) {
    struct CharThenInt s;
    zero_bytes(&s, sizeof s);
    s.a = (unsigned char)a;
    s.b = (unsigned int)b;
    return s;
}

WIDE_API int cti_read(struct CharThenInt s) {
    return s.a * 10 + (int)s.b;
}

WIDE_API int cti_read_ptr(const struct CharThenInt *s) {
    return s->a * 10 + (int)s->b;
}

WIDE_API struct NibbleWord nw_make(int lo, int hi) {
    struct NibbleWord s;
    zero_bytes(&s, sizeof s);
    s.lo = (unsigned char)lo;
    s.hi = (unsigned int)hi;
    return s;
}

WIDE_API int nw_read(struct NibbleWord s) {
    return s.lo * 1000 + (int)s.hi;
}

WIDE_API struct FlagBig fb_make(int f, long long big) {
    struct FlagBig s;
    zero_bytes(&s, sizeof s);
    s.f = f != 0;
    s.big = big;
    return s;
}

WIDE_API long long fb_read(struct FlagBig s) {
    return s.f * 1000000000000LL + s.big;
}

WIDE_API void stl_set(struct ShortThenLong *s, short on) {
    zero_bytes(s, sizeof *s);
    s->on = on;
}

WIDE_API int stl_read(const struct ShortThenLong *s) {
    return s->on;
}

WIDE_API struct IntCharInt ici_make(int x, int a, int b) {
    struct IntCharInt s;
    zero_bytes(&s, sizeof s);
    s.x = x;
    s.a = (unsigned char)a;
    s.b = (unsigned int)b;
    return s;
}

WIDE_API int ici_read(struct IntCharInt s) {
    return s.x * 100 + s.a * 10 + (int)s.b;
}

WIDE_API int wide_size(int which) {
    if (which == 0) return (int)sizeof(struct CharThenInt);
    if (which == 1) return (int)sizeof(struct NibbleWord);
    if (which == 2) return (int)sizeof(struct FlagBig);
    if (which == 3) return (int)sizeof(struct ShortThenLong);
    return (int)sizeof(struct IntCharInt);
}

WIDE_API int wide_align(int which) {
    if (which == 0) return (int)_Alignof(struct CharThenInt);
    if (which == 1) return (int)_Alignof(struct NibbleWord);
    if (which == 2) return (int)_Alignof(struct FlagBig);
    if (which == 3) return (int)_Alignof(struct ShortThenLong);
    return (int)_Alignof(struct IntCharInt);
}
