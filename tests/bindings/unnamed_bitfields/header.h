// A struct whose only bit-fields are unnamed (spec 10.10), itself or in a
// struct it holds: System V's C passes it as nothing, where Rig would pass
// its bytes, so on Linux a function passing it by value is skipped; on
// Windows, whose C passes its bytes as Rig does, it is bound. One with a
// named bit-field too is passed on both.
struct B3 { int : 3; };
struct BH { struct B3 inner; };
struct BN { int : 3; int on : 2; };
int p_b3(struct B3 b, int x);
int p_bh(struct BH b, int x);
int p_bn(struct BN b, int x);
void p_ptr(struct B3 *b);
