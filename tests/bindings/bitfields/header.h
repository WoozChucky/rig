// Bit-fields (spec 10.10): each run of them one field that keeps their
// bytes, an unnamed one among them, _Bool's, and a union's, each its own.
typedef struct Bits {
    int x;
    unsigned a : 3;
    unsigned b : 5;
    int y;
    unsigned char z : 1;
} Bits;

typedef struct Gap {
    int a;
    int : 4;
    int b : 2;
    int c : 2;
} Gap;

typedef struct Flags {
    _Bool on : 1;
    _Bool visible : 1;
    unsigned short level;
} Flags;

typedef union Either {
    unsigned flags : 3;
    int i;
} Either;

void set_bits(Bits *bits, Flags flags);
