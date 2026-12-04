// Fields aligned beyond their types (spec 10.10), with GCC's attribute,
// and on Windows with Visual C's __declspec, which clang reads there: a
// short aligned to 4 that takes the padding Rig puts after the char behind
// it, so its struct's size and alignment are Rig's too, and its offset is
// the first that differs; an int aligned to 16, which makes its struct 32
// bytes; and one aligned to 16 in a struct of 16 bytes anyway, which only
// its alignment tells from Rig's. Each struct's first difference is said,
// on a line of its own, and nothing is written.
#ifdef _WIN32
#define ALIGNED(n) __declspec(align(n))
#else
#define ALIGNED(n) __attribute__((aligned(n)))
#endif

struct Moved {
    char a;
    ALIGNED(4) short b;
    char c;
    int d;
};

struct Padded {
    char c;
    ALIGNED(16) int x;
};

struct Wide {
    ALIGNED(16) int x;
    char rest[12];
};

void use(struct Moved *moved, struct Padded *padded, struct Wide *wide);
