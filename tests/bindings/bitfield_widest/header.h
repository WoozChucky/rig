// Runs whose later bit-field's type is wider than the first's, whose
// elements the widest of their bit-fields' types bounds (spec 10.10).
//
// System V's C packs CharThenInt's char a : 1 and int b : 3 into one int,
// and NibbleWord's and FlagBig's alike, so each run is one element of the
// wider type on Linux. Microsoft's C starts a new unit when the type's size
// changes, CharThenInt's b in an int of its own at byte 4, so the run is
// [2]u32 on Windows, and ShortThenLong's and CharThenLong's unnamed long
// long, which align them to 8 there, make them [2]u64. On Linux, where an
// unnamed bit-field doesn't align its struct, ShortThenLong is aligned to
// 2 by on and CharThenLong to 1, and their runs are no wider. SameType's
// bit-fields share one type, as before.
struct ShortThenLong { short on : 16; long long : 64; };
struct CharThenInt { char a : 1; int b : 3; };
struct NibbleWord { unsigned char lo : 4; unsigned hi : 28; };
struct FlagBig { _Bool f : 1; long long big : 40; };
struct CharThenLong { char a : 1; long long : 40; };
struct SameType { unsigned a : 3; unsigned b : 5; };

// A : 0's type counts too: Microsoft's C ends a unit of it there, which
// aligns the struct, so on Windows CharZeroInt's run is [1]u32 and
// CharZeroLong's [1]u64, before b at byte 4 or 8, and ZeroLong's, which
// ends with b : 1 at byte 8, [2]u64. On Linux the : 0 only moves b to its
// type's next unit, and the structs are aligned to 1: [4]u8, [8]u8 and
// [9]u8.
struct CharZeroInt { char a : 1; int : 0; char b; };
struct CharZeroLong { char a : 1; long long : 0; char b; };
struct ZeroLong { char a : 1; long long : 0; char b : 1; };

// Bindings written before #283 that the widest type widens: IntCharInt's
// run, struct { int x; char a : 1; int b : 3; }, was [4]u8 on Linux and
// [8]u8 on Windows, FlagThenLongLater's, struct { long long x; _Bool f : 1;
// long long big : 40; }, [8]u8 and [16]u8, and IntShortThenInt's, struct
// { int x; short s; char a : 2; int b : 20; }, [6]u8 on both, each bounded
// by its first bit-field's type. Now they're [1]u32 and [2]u32, [1]u64 and
// [2]u64, and [3]u16, whose start, byte 6, holds no u32. The run covers
// the same bytes at the same offset, and the struct is aligned by its other
// fields as before, so the layout, and how a function passes the struct,
// is the same: only the element a program indexes is wider.
struct IntCharInt { int x; char a : 1; int b : 3; };
struct FlagThenLongLater { long long x; _Bool f : 1; long long big : 40; };
struct IntShortThenInt { int x; short s; char a : 2; int b : 20; };

// A union's bit-field is a run of its own, bounded by its own type: a's
// [1]u8 and b's [1]u32 on Linux. Microsoft's C doesn't align a union by its
// bit-fields, so on Windows EitherWidth is aligned to 1, and b's run is in
// bytes.
union EitherWidth { char a : 1; int b : 3; };

void use(struct ShortThenLong *short_then_long, struct CharThenInt *char_then_int, struct NibbleWord *nibble_word,
         struct FlagBig *flag_big, struct CharThenLong *char_then_long, struct SameType *same_type,
         struct CharZeroInt *char_zero_int, struct CharZeroLong *char_zero_long, struct ZeroLong *zero_long,
         struct IntCharInt *int_char_int, struct FlagThenLongLater *flag_then_long_later,
         struct IntShortThenInt *int_short_then_int, union EitherWidth *either_width);
