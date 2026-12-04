// A struct that holds an empty struct among other fields (spec 10.10),
// at any depth, in an array or in an anonymous member: a foreign procedure
// can't pass it, so a function passing it by value is skipped. GNU C makes
// the empty struct of size 0, as Rig does, so on Linux the rest is
// written; Windows' C makes it of 4 bytes, which the layout check says for
// each struct that holds one, and nothing is written.
struct E {};
struct HX { struct E e; int x; };
struct HA { int x; struct E es[2]; };
struct HH { int y; struct HX hx; };
struct HN { int x; struct { struct E e; }; };
int p_hx(struct HX s, int x);
int p_ha(struct HA s, int x);
struct HH r_hh(int x);
int p_hn(struct HN s, int x);
int p_ptr(struct HX *s);
