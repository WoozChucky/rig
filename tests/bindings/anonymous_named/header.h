// Anonymous members with a name of their own (spec 10.10), as Microsoft's
// C has them (clang's default for Windows, -fms-extensions in args for
// Linux), as windows.h's DUMMYSTRUCTNAME does: a struct or union held by
// its name, with no field's, whose fields the outer struct reaches as its
// own. The record is written as itself and in its place in the struct that
// holds it, its fields under the same names in both: a reserved name's _
// and a run of bit-fields' _bitfields_N, which a run of the outer struct's
// own then avoids.
typedef struct tagInner {
    int a;
    int context;
    unsigned flags : 3;
} Inner;

typedef union tagChoice {
    int i;
    float f;
} Choice;

typedef struct tagOuter {
    Inner;
    unsigned mode : 2;
    union {
        Choice;
        double d;
    };
    int c;
} Outer;

void use(Outer *o, Inner inner);
