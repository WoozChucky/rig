// An empty struct (spec 10.10), which GNU C makes of size 0 and Windows' C
// of 4 bytes, and Rig writes as a struct of size 0 either way: a function
// passing it by value is skipped, as no foreign procedure can pass it, and
// so is one passing a struct whose only field is an array of none. On
// Linux the rest is written; on Windows, where C's 4 bytes aren't Rig's 0,
// the layout check says so for each, and nothing is written.
struct E {};
void byval(struct E e, int x);
void byptr(struct E *e);
struct Z { int a[0]; };
void zero_byval(struct Z z);
