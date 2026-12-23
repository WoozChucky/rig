// split.h: the C header of tests/libraries/bindings_split_bitfields'
// library, whose structs' bit-field runs no one field lays out as C does
// (spec 10.10). Linux's C and Windows' lay them out alike: ShortThenInt's
// a in the char at byte 2 and b in the int at byte 4, 8 bytes aligned to
// 4; ThreeUnits' a, b and d in a char at byte 1, a short at byte 2 and an
// int at byte 4, 8 bytes aligned to 4; FloatThenLong's unnamed bit-field in
// the char at byte 4 and b in the long long at byte 8, 16 bytes aligned to
// 8. One run from where the first bit-field starts would leave each less
// aligned in Rig than in C, so rig bindings splits it where each unit
// starts, one _bitfields_N for each.
//
// ftl_take is never called on Linux: FloatThenLong's first eightbyte holds
// f and its unnamed bit-field, which System V's C passes as a float alone,
// so rig bindings skips it there. Windows' C and arm64's, macOS's, pass it
// as Rig does. The systems' bindings differ by that alone, and rig bindings
// writes split_windows.rig, split_linux.rig and split_macos.rig, on each its
// own.
//
// SPLIT_API is empty here, and so rig bindings skips it; split.c defines
// it as RIG_TEST_EXPORT before including this file, which exports the
// functions from the Windows DLL.
#ifndef SPLIT_API
#define SPLIT_API
#endif

struct ShortThenInt { short s; unsigned char a : 2; unsigned int b : 20; };
struct ThreeUnits { char c; unsigned char a : 3; unsigned short b : 12; unsigned int d : 20; };
struct FloatThenLong { float f; char : 2; long long b : 60; };

SPLIT_API struct ShortThenInt sti_make(int s, int a, int b);
SPLIT_API int sti_read(struct ShortThenInt v);
SPLIT_API int sti_read_ptr(const struct ShortThenInt *v);
SPLIT_API struct ThreeUnits tu_make(int c, int a, int b, int d);
SPLIT_API int tu_read(struct ThreeUnits v);
SPLIT_API void ftl_set(struct FloatThenLong *v, float f, long long b);
SPLIT_API long long ftl_read(const struct FloatThenLong *v);
SPLIT_API long long ftl_take(struct FloatThenLong v);
SPLIT_API int split_size(int which);
SPLIT_API int split_align(int which);
