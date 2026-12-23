// wide.h: the C header of tests/libraries/bindings_wide_bitfields'
// library, whose structs' bit-field runs hold a later bit-field wider than
// the first, which C lays out otherwise on each system (spec 10.10).
// System V's C packs CharThenInt's and NibbleWord's bit-fields into one
// int, 4 bytes aligned to 4, and FlagBig's into one long long, 8 aligned
// to 8, their runs [1]u32 and [1]u64; ShortThenLong is 16 bytes aligned to
// 2 by on, its unnamed bit-field aligning nothing, its run [8]u16.
// Microsoft's C starts a new unit where the type's size changes, so on
// Windows they're 8, 8, 16 and 16 bytes, aligned to 4, 4, 8 and 8, their
// runs [2]u32, [2]u32, [2]u64 and [2]u64, and rig bindings writes
// wide_windows.rig on Windows and wide_linux.rig on Linux and macOS.
//
// IntCharInt's run was [4]u8 on Linux and [8]u8 on Windows before #283,
// bounded by a's char, and is [1]u32 and [2]u32 now: the struct is 8 bytes
// on Linux and 12 on Windows, aligned to 4 by x on both, as before, and
// passed by value as before.
//
// ShortThenLong is passed by pointer only: its second eightbyte holds only
// its unnamed bit-field, which System V's C doesn't pass, so rig bindings
// would skip a function taking it by value on Linux.
//
// WIDE_API is empty here, and so rig bindings skips it; wide.c defines it
// as RIG_TEST_EXPORT before including this file, which exports the
// functions from the Windows DLL.
#ifndef WIDE_API
#define WIDE_API
#endif

struct CharThenInt { unsigned char a : 1; unsigned int b : 3; };
struct NibbleWord { unsigned char lo : 4; unsigned int hi : 28; };
struct FlagBig { _Bool f : 1; long long big : 40; };
struct ShortThenLong { short on : 16; long long : 64; };
struct IntCharInt { int x; unsigned char a : 1; unsigned int b : 3; };

WIDE_API struct CharThenInt cti_make(int a, int b);
WIDE_API int cti_read(struct CharThenInt s);
WIDE_API int cti_read_ptr(const struct CharThenInt *s);
WIDE_API struct NibbleWord nw_make(int lo, int hi);
WIDE_API int nw_read(struct NibbleWord s);
WIDE_API struct FlagBig fb_make(int f, long long big);
WIDE_API long long fb_read(struct FlagBig s);
WIDE_API void stl_set(struct ShortThenLong *s, short on);
WIDE_API int stl_read(const struct ShortThenLong *s);
WIDE_API struct IntCharInt ici_make(int x, int a, int b);
WIDE_API int ici_read(struct IntCharInt s);
WIDE_API int wide_size(int which);
WIDE_API int wide_align(int which);
