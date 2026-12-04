// sizes.c: the C of tests/libraries/bindings_per_platform's library, built
// by the runner both ways. sizes_size gives C's size of struct Sizes,
// which the program compares with its own bindings' (spec 10.10).
//
// The runner compiles it -ffreestanding, with nothing but clang.
// RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and empty
// otherwise; SIZES_API, which the header's declarations start with, is it
// here.
#define SIZES_API RIG_TEST_EXPORT
#include "sizes.h"

SIZES_API long sizes_twice(long x) {
    return 2 * x;
}

SIZES_API unsigned long sizes_size(void) {
    return sizeof(struct Sizes);
}
