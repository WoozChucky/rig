// sizes.h: the C header of tests/libraries/bindings_per_platform's
// library, whose bindings differ between the systems (spec 10.10): a long
// is 4 bytes on Windows and 8 on Linux and macOS, so rig bindings writes
// sizes_windows.rig on the first and sizes_linux.rig on the others.
//
// SIZES_API is empty here, and so rig bindings skips it; sizes.c defines
// it as RIG_TEST_EXPORT before including this file, which exports the
// functions from the Windows DLL.
#ifndef SIZES_API
#define SIZES_API
#endif

struct Sizes {
    long l;
    int i;
};

SIZES_API long sizes_twice(long x);
SIZES_API unsigned long sizes_size(void);
