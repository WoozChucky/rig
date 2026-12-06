// Runs of unnamed bit-fields, laid out as C aligns them (spec 10.10).
//
// System V's C doesn't align a struct by its unnamed bit-fields, so on
// Linux these are aligned to 1, or to their other fields' alignment, and
// their runs' elements are no wider: Only64's long long : 64 is [8]u8 there
// and [1]u64 on Windows, whose C aligns it to 8. Only48 keeps the 6 bytes
// its 48 bits take on Linux, ThenChar's char follows its 8 bytes there, and
// ThenInt's int aligns it to 4. ThenShort's named short aligns it to 2 on
// Linux.
struct Only64 { long long : 64; };
struct Only32 { int : 32; };
struct Only16 { short : 16; };
struct Only48 { long long : 48; };
struct Two64 { long long : 64; long long : 64; };
struct ThenChar { long long : 64; char c; };
struct ThenInt { long long : 64; int x; };
struct ThenShort { long long : 64; short on : 16; short : 16; int : 32; };

// An unnamed bit-field that would straddle its type's unit moves, under
// System V, to the next unit's start, leaving padding the struct's
// alignment doesn't explain: AfterInt's long long : 64 is at byte 8, after
// x's 4, and AfterChar's int : 32 at byte 4. Each run starts where the
// field before it ends, its bytes C's padding and the bit-field's.
struct AfterInt { int x; long long : 64; };
struct AfterChar { char c; int : 32; };

// A zero-width bit-field moves what follows it to its type's next unit
// under System V, its padding kept by a run of its own: ZeroWidth's d is
// at byte 4, after c's 1, and ZeroEnd is 4 bytes. ZeroThenInt's x, aligned
// to 4, is at byte 4 in Rig too, so its int : 0 keeps no byte. Microsoft's
// C puts a : 0 after a field that isn't a bit-field right after it: there
// ZeroWidth's d is at byte 1, ZeroEnd is 1 byte, and ZeroThenInt's int : 0
// is at byte 1, before x's padding, which its run keeps. OnlyZero's int : 0
// follows a bit-field, and joins its run.
struct ZeroWidth { char c; int : 0; char d; };
struct ZeroEnd { char c; int : 0; };
struct ZeroThenInt { char c; int : 0; int x; };
struct OnlyZero { int : 32; int : 0; };

// The same holds for whatever follows a : 0 alone, at its own alignment in
// C: a float, a pointer after a long long : 0, a typedef's int or an enum
// is at byte 4 or 8 on Linux, where Rig puts it too, so the : 0 keeps no
// byte; on Windows each : 0 is at byte 1, its run keeping the padding to
// what follows, as ZeroThenInt's does.
typedef int zint;
enum Mode { MODE_A };
struct ZeroThenFloat { char c; int : 0; float f; };
struct ZeroThenPointer { char c; long long : 0; void *p; };
struct ZeroThenTypedef { char c; int : 0; zint t; };
struct ZeroThenEnum { char c; int : 0; enum Mode m; };

// ShortGap's long long : 64 is at byte 8 on Linux, after s's 2, so its run
// from byte 2 is [7]u16: u32s, which the struct's alignment allows, can't
// start there. A run of : 0 alone keeps the padding before what follows it
// where that one's own alignment in C doesn't explain it: LongZero's char d
// is at byte 12, so its run keeps the 3 bytes after c, though the struct
// is aligned to 8, while EndZero's end, at byte 8, is where its alignment
// of 4 puts it in Rig too. On Windows, ShortGap's run is a u64 at byte 8,
// and LongZero's and EndZero's int : 0 are right after c, EndZero's run
// keeping the padding to the struct's end, as ZeroThenInt's keeps x's.
struct ShortGap { short s; long long : 64; int y; };
struct LongZero { long long y; char c; int : 0; char d; };
struct EndZero { int x; char c; int : 0; };

// An unnamed bit-field aligns a union on neither system: EitherByte is
// aligned to 1, by its char, and its run is in bytes. An anonymous member's
// run is no wider than the member's alignment in C, 1 on Linux, 8 on
// Windows; and a packed struct's bit-field, named, is in bytes on both.
union EitherByte { long long : 64; char c; };
struct HeldOnly64 { struct { long long : 64; }; char c; };
struct __attribute__((packed)) Packed64 { long long a : 64; };

void use(struct Only64 *only64, struct Only32 *only32, struct Only16 *only16, struct Only48 *only48,
         struct Two64 *two64, struct ThenChar *then_char, struct ThenInt *then_int, struct ThenShort *then_short,
         struct AfterInt *after_int, struct AfterChar *after_char, struct ZeroWidth *zero_width,
         struct ZeroEnd *zero_end, struct ZeroThenInt *zero_then_int, struct OnlyZero *only_zero,
         struct ZeroThenFloat *zero_then_float, struct ZeroThenPointer *zero_then_pointer,
         struct ZeroThenTypedef *zero_then_typedef, struct ZeroThenEnum *zero_then_enum, struct ShortGap *short_gap,
         struct LongZero *long_zero, struct EndZero *end_zero,
         union EitherByte *either_byte, struct HeldOnly64 *held_only64, struct Packed64 *packed64);
