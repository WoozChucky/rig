// A bit-field that shares its unsigned int's storage with the char before
// it (spec 10.10), as Linux's C lays it out: a at bit 8, the struct 4 bytes
// aligned to 4. Its run keeps bytes 1, 2 and 3 as [3]u8, so Rig's struct is
// aligned to 1: the check says so, and nothing is written. Windows' C never
// puts a bit-field in the storage of a field that isn't one: there a is in
// an unsigned int of its own, at byte 4, kept as [1]u32, which Rig lays out
// as C does, and the bindings are written.
struct Shared {
    char c;
    unsigned a : 3;
};

void use(struct Shared *shared);
