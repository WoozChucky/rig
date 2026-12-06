// Fields of a type Rig has none for, given a type by the options file,
// beside runs of bit-fields (spec 10.10), read for Linux, as the args make
// clang do on either host. Each is laid out, in deciding where a run starts
// and whether it is split, as clang gives it, a _Complex float's 8 bytes
// aligned to 4, as its type line's [2]float32 is, so nothing that one
// field for each run lays out as C does is moved or split. S's z aligns
// it to 4, as T's x does, so each run stays one, [3]u16 (before #283,
// [6]u8, as the first bit-field's char bounded it). G's int : 0, at byte 4,
// leaves no padding that z's alignment doesn't, so its run keeps no byte.
// HZ's z, 8 bytes in C as its [2]float32 is, puts its anonymous member at
// byte 8 in Rig too, so the member isn't split, and keeps one [3]u16.
struct S { _Complex float z; short s; char a : 2; int b : 20; };
struct T { _Complex float z; int x; short s; char a : 2; int b : 20; };
struct G { char c; int : 0; _Complex float z; };
struct HZ { _Complex float z; struct { short s; char a : 2; int b : 20; }; };
void use(struct S *s, struct T *t, struct G *g, struct HZ *hz);
