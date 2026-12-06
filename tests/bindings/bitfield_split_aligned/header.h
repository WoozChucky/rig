// Runs of bit-fields beside a field of a typedef with an aligned attribute
// (spec 10.10). Rig writes such a typedef as its type, ll4 :: s64; and
// a8 :: s32;, aligned to 8 and 4 as Rig aligns those, whatever C aligns
// the typedef to, so in deciding whether a run is split, the field counts
// at the alignment of the type Rig writes for it, not at C's.
//
// Y3's y aligns it to 8 in Rig, as b's long long does in C, so its run
// from byte 12 stays one, [3]u32 (before #283, [12]u8), though clang aligns
// ll4 to 4. X's x is aligned to 4 in Rig, though to 8 in C: one run from
// byte 4 would be a [3]u32, aligned to 4 where C's X is to 8, so the run is
// split, a's [4]u8, then b's [1]u64. AY3's anonymous member counts at the
// alignment Rig gives it, its y's 8, so AY3's run stays one, as Y3's,
// though C aligns the member to 4 on Linux.
typedef long long ll4 __attribute__((aligned(4)));
typedef int a8 __attribute__((aligned(8)));

struct Y3 { ll4 y; int i; char a : 2; long long b : 60; };
struct X { a8 x; char a : 2; long long b : 40; };
struct AY3 { struct { ll4 y; }; int i; char a : 2; long long b : 60; };

#ifdef _WIN32
// Windows' C puts Y4's b in an int of its own at byte 12 and aligns y, and
// Y4, to 8, as Rig's ll4 is: its run from byte 10 stays one, [3]u16
// (before #283, [6]u8). Linux's C aligns y, and Y4, to 4, where Rig's s64
// is aligned to 8: the layout check refuses it there, so it's Windows'
// alone.
struct Y4 { ll4 y; short s; char a : 2; int b : 20; };
void use_y4(struct Y4 *y4);
#endif

void use(struct Y3 *y3, struct X *x, struct AY3 *ay3);
