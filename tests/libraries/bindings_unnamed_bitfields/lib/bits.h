// bits.h: the C header of tests/libraries/bindings_unnamed_bitfields'
// library, whose structs hold unnamed bit-fields that C lays out otherwise
// on each system (spec 10.10). System V's C doesn't align a struct by its
// unnamed bit-fields, so on Linux Big is 20 bytes aligned to 4, its run
// [4]u32, and Small 5 aligned to 1, whose short : 16, which would straddle
// its unit after c, is at byte 2, its run [3]u8 from where c ends; GapInt's
// long long : 64 is at byte 8, after x's 4, its run [3]u32. On Windows
// they're 24, 6 and 16 bytes, aligned to 8, 2 and 8, and rig bindings
// writes bits_windows.rig on one and bits_linux.rig on the other. macOS's
// layouts are Linux's, but its C passes FloatBits and GapInt by value as
// Rig does, where System V's doesn't, so it has bits_macos.rig.
//
// BITS_API is empty here, and so rig bindings skips it; bits.c defines it
// as RIG_TEST_EXPORT before including this file, which exports the
// functions from the Windows DLL.
#ifndef BITS_API
#define BITS_API
#endif

struct Big { long long : 64; long long : 64; int x; };
struct Small { char c; short : 16; char d; };
struct GapInt { int x; long long : 64; };
struct FloatBits { float f; int : 32; };

BITS_API struct Big big_make(int x);
BITS_API int big_take(struct Big b, int y);
BITS_API int big_read(const struct Big *b);
BITS_API int small_take(struct Small s, int y);
BITS_API int small_pad(const struct Small *s);
BITS_API int gap_read(const struct GapInt *g);
BITS_API int gap_take(struct GapInt g);
BITS_API struct FloatBits float_bits_make(int halves);
BITS_API int float_bits_read(struct FloatBits s, int after);
BITS_API int bits_size(int which);
BITS_API int bits_align(int which);
