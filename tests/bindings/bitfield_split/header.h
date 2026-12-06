// Runs of bit-fields that no one field lays out as C does, split into one
// field per C storage unit (spec 10.10). Linux's C and Windows' lay these
// out alike, but for InsideUnit.
//
// ShortThenInt's char a : 2 is in the char at byte 2, and its int b : 20 in
// the int at byte 4, which aligns the struct to 4. One run from byte 2
// could be no wider than u16, aligned to 2, so the run is cut where b's
// unit starts: a's [2]u8, then b's [1]u32. CharThenShort's, ShortThenLong's
// and FloatThenLong's runs are cut alike, before the wider unit that aligns
// the struct, and ThreeUnits' twice, its bit-fields in a char at byte 1, a
// short at byte 2 and an int at byte 4. ZeroInSplit's int : 0 has no unit
// of its own: it stays in a's piece, whose element its int's size bounds,
// [1]u16, as for a run that isn't split.
struct ShortThenInt { short s; char a : 2; int b : 20; };
struct CharThenShort { char c; char a : 2; short b : 9; };
struct ShortThenLong { short s; char a : 2; long long b : 63; };
struct FloatThenLong { float f; char : 2; long long b : 60; };
struct ThreeUnits { char c; char a : 3; short b : 12; int d : 20; };
struct ZeroInSplit { short s; char a : 2; int : 0; int b : 20; };

// Not split, since another field aligns the struct as C does:
// IntShortThenInt's x, so its run stays one [3]u16, and AnonAligned's
// anonymous member, by its struct's alignment in C, holding an int.
struct IntShortThenInt { int x; short s; char a : 2; int b : 20; };
struct AnonAligned { struct { int x; }; short s; char a : 2; int b : 20; };

// Not split, since c's unit is inside a's int on Linux, which aligns the
// struct: [1]u32. Windows' C puts c in a char of its own at byte 4, and a's
// int still aligns the struct: [2]u32. That's why this case is one for
// each system.
struct InsideUnit { int a : 20; char c : 8; };

// An anonymous member is split only when the struct holding it would be
// refused without it. O's x puts its member at byte 4 in Rig too, and
// aligns O, so the member keeps its one run, [3]u16, though the member
// alone is aligned to 2 in Rig and 4 in C. So does OZ's: its z, at byte
// 12, leaves 3 bytes of padding at OZ's end, which Rig keeps too, rounding
// a struct's size up to its alignment, so OZ is 16 bytes in both. P's
// member would be at byte 2 in Rig, after t, and P 10 bytes, not 12; Q's at
// byte 6, not 8, though Q is as big and as aligned in Rig as in C: both
// members are split.
struct O { int x; struct { short s; char a : 2; int b : 20; }; };
struct OZ { int x; struct { short s; char a : 2; int b : 20; }; char z; };
struct P { short t; struct { short s; char a : 2; int b : 20; }; };
struct Q { int x; short t; struct { short s; char a : 2; int b : 20; }; };

// The struct or union holding a member is found through anonymous members,
// and a union puts each of its fields at 0. Deep's member, inside another
// after t, would be at byte 2 in Rig, as P's: it's split. DeepAligned's x
// and DeepInner's, in the member between, put it at byte 4 in Rig too: it
// keeps its one run. UnionHeld would be aligned to 2 in Rig and 4 in C, its
// member split, while UnionAligned's i aligns it to 4 with the member at 0,
// and InUnion's union, so aligned, is at byte 4 after t: neither member is
// split.
struct Deep { short t; struct { struct { short s; char a : 2; int b : 20; }; }; };
struct DeepAligned { int x; struct { struct { short s; char a : 2; int b : 20; }; }; };
struct DeepInner { short t; struct { int x; struct { short s; char a : 2; int b : 20; }; }; };
union UnionHeld { short t; struct { short s; char a : 2; int b : 20; }; };
union UnionAligned { struct { short s; char a : 2; int b : 20; }; int i; };
struct InUnion { short t; union { struct { short s; char a : 2; int b : 20; }; int i; }; };

void use(struct ShortThenInt *short_then_int, struct CharThenShort *char_then_short,
         struct ShortThenLong *short_then_long, struct FloatThenLong *float_then_long, struct ThreeUnits *three_units,
         struct ZeroInSplit *zero_in_split, struct IntShortThenInt *int_short_then_int,
         struct AnonAligned *anon_aligned, struct InsideUnit *inside_unit, struct O *o, struct OZ *oz, struct P *p,
         struct Q *q, struct Deep *deep, struct DeepAligned *deep_aligned, struct DeepInner *deep_inner,
         union UnionHeld *union_held, union UnionAligned *union_aligned, struct InUnion *in_union);
