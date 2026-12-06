// A run that splitting can't lay out as C does (spec 10.10). Linux's C
// puts b in the int at byte 0, which s starts, a bit-field sharing its
// storage with the field before the run, as bitfield_shared_unit's does:
// no Rig field can start inside s, so nothing holds b's int at its
// alignment, the run from byte 2 is a [1]u16, and Rig's struct is aligned
// to 2 where C's is to 4. The check says so, and nothing is written.
// Windows' C puts b in an int of its own at byte 4: the run is split where
// that int starts, a's [2]u8, then b's [1]u32, which Rig lays out as C
// does, and the bindings are written.
struct SharedLater { short s; char a : 2; int b : 12; };

void use(struct SharedLater *p);
