// Macros (spec 10.10): integers, signed and unsigned; floats, a float's at
// a float's precision; strings; compound literals, nested, through a
// function-like macro, with float fields; expressions and macros naming
// macros and enum members; and the ones skipped, each with its reason:
// an infinite float and a NaN among them, and an array given fewer
// elements than it has.
typedef struct Pair_s {
    int a;
} Pair_t;
typedef struct Vec {
    int x, y;
} Vec;
typedef struct Rect {
    Vec min, max;
} Rect;
typedef struct Color {
    unsigned char r, g, b, a;
} Color;
typedef struct Row {
    int v[3];
} Row;
typedef struct Vector2 {
    float x, y;
} Vector2;
enum Member { MEMBER_A, MEMBER_B };
int some_function(int x);

#define ANSWER 42
#define HEXVAL 0xFFu
#define NEGV (-3)
#define BIGV 0xFFFFFFFFFFFFFFFFull
#define NEGHEX -0x80000000
#define RATIO 0.5
#define PI 3.14159265358979323846f
#define DEG2RAD (PI / 180.0f)
#define THIRD (1.0f / 3)
#define PRECISE 0.1
#define BIG_FLOAT 1e300
#define TINY 1e-5
#define NAME "rules"
#define ESCAPES "tab\there \"quoted\" back\\slash\n"
#define UTF8 "caf\xc3\xa9"
#define CTRL "a\x01"
#define ZERO "a\0b"
#define WIDE L"ab"
#define INFINITE __builtin_inff()
#define NOT_A_NUMBER __builtin_nanf("")
#define PAIR (Pair_t){ 3 }
#define NESTED (Rect){ { 1, 2 }, { 3, 4 } }
#define CLITERAL(type) (type)
#define RED CLITERAL(Color){ 230, 41, 55, 255 }
#define ROW (Row){ { 4, 5, 6 } }
#define ROW1 (Row){ { 7 } }
#define ORIGIN (Vector2){ 0.5f, 2 }
#define DESIG (Vec){ .y = 1 }
#define ELIDED (Rect){ 1, 2, 3, 4 }
#define WRAPS (Color){ -1, 0, 0, 0 }
#define EXPR (ANSWER * 2)
#define ALIAS ANSWER
#define ENUMV MEMBER_B
#define TYPEISH int
#define FNNAME some_function
#define PTR ((void *)0)
#define LD 1.0L
#define WHERE __LINE__
#define EMPTY
#define FL(x) (x)
