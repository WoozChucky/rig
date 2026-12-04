// Types for parameters and results of C's size but of another kind than
// C's (spec 10.10), which C passes otherwise: a float for an int, an
// integer for a float, an integer for a struct of two floats. The check
// says each, with its options line, and nothing is written.
typedef struct P2 {
    float x, y;
} P2;
int twice(int x);
float halve(float x);
int px(P2 p);
