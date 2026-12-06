// Types for parameters whose C structs hold runs of bit-fields (spec
// 10.10), read for Linux, as the args make clang do on either host. A
// type line's struct is compared with the fields Rig's bindings would
// write: a split run's pieces each one, and a run kept from where the
// field before it ends at that field's end. ShortThenInt's run is split,
// a's piece [2]u8 at byte 2 and b's [1]u32 at byte 4, so Pieces, with
// fields at those offsets of those sizes, passes; Small's unnamed short :
// 16, at byte 2, keeps its run from byte 1, where c ends, so Gap, whose
// pad is at byte 1, passes too. OneRun, whose array at byte 2 covers both
// pieces, doesn't: the check says it, with its options line, and nothing
// is written.
struct ShortThenInt { short s; char a : 2; int b : 20; };
struct Pieces { short s; unsigned char a[2]; unsigned int b; };
struct Small { char c; short : 16; char d; };
struct Gap { char c; unsigned char pad[3]; char d; };
struct OneRun { short s; unsigned short bits[3]; };
int take_split(struct ShortThenInt v);
int take_small(struct Small v);
int take_one_run(struct ShortThenInt v);
