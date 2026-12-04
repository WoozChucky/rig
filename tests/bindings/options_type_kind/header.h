// Types for parameters, results and fields of C's size but of another
// kind than C's (spec 10.10), which C passes otherwise: a float for an int,
// an integer for a float, an integer for a struct of two floats; and of
// C's kind, but whose contents aren't C's, where they first differ: a
// struct of floats for one of ints, one of ints for an int and a float
// (at byte 4), an array of other elements, and a string for a struct of
// two doubles. A struct of the same kinds at the same offsets, Q2 for S,
// passes. The check says each that doesn't, with its options line, and
// nothing is written.
typedef struct P2 {
    float x, y;
} P2;
typedef struct S {
    int a, b;
} S;
typedef struct Q2 {
    int left, right;
} Q2;
typedef struct M {
    int a;
    float b;
} M;
typedef struct D2 {
    double lo, hi;
} D2;
typedef struct Named {
    char text[4];
    D2 range;
} Named;
int twice(int x);
float halve(float x);
int px(P2 p);
int sum(S s);
int sum_same(S s);
int mixed(M m);
void name(Named *n);
