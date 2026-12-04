// An empty struct (spec 10.10), which GNU C makes of size 0 and Windows' C
// of 4 bytes, and Rig writes as a struct of size 0 either way: a function
// passing it by value is skipped, as no foreign procedure can pass it. On
// Linux the rest is written; on Windows, where C's 4 bytes aren't Rig's 0,
// the layout check says so, and nothing is written.
struct E {};
void byval(struct E e, int x);
void byptr(struct E *e);
