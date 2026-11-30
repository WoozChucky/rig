// c_callbacks.c: C calling Rig's #c_call procedures with structs and
// tagged unions by value, for tests/run/c_callbacks.rig (issue #236, spec
// 7.6), built by the runner as c_by_value.c is. Each rig_test_call_X calls
// f, a Rig procedure, with v and 3, and is 1 when what f returns is v with
// each field + 3, else 0. One shape for each way C passes and returns an
// aggregate: Vector2 (on Linux an SSE piece, on Windows an integer one),
// Color (an integer piece), ID (rax and xmm0 on Linux), Rectangle (two SSE
// pieces on Linux, by reference on Windows), Matrix (in memory, and through
// a hidden pointer, on both), Tagged16 (two integer pieces on Linux), and
// rig_test_call_late, whose S16 runs out of registers on Linux.

typedef struct { float x, y; } Vector2;
typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { long long i; double d; } ID;
typedef struct { float x, y, width, height; } Rectangle;
typedef struct { float m[16]; } Matrix;
// Rig's union #tagged { d: float64; i: s64; }: its tag, then its members
// over each other (spec 3.20); d is member 0.
typedef struct { unsigned char tag; union { double d; long long i; }; } Tagged16;
typedef struct { long long a, b; } S16;
typedef struct { long long a; } S8;

RIG_TEST_EXPORT int rig_test_call_vector2(Vector2 (*f)(Vector2, int), Vector2 v) {
    Vector2 r = f(v, 3);
    return r.x == v.x + 3 && r.y == v.y + 3;
}

RIG_TEST_EXPORT int rig_test_call_color(Color (*f)(Color, int), Color v) {
    Color r = f(v, 3);
    return r.r == v.r + 3 && r.g == v.g + 3 && r.b == v.b + 3 && r.a == v.a + 3;
}

RIG_TEST_EXPORT int rig_test_call_id(ID (*f)(ID, int), ID v) {
    ID r = f(v, 3);
    return r.i == v.i + 3 && r.d == v.d + 3;
}

RIG_TEST_EXPORT int rig_test_call_rectangle(Rectangle (*f)(Rectangle, int), Rectangle v) {
    Rectangle r = f(v, 3);
    return r.x == v.x + 3 && r.y == v.y + 3 && r.width == v.width + 3 && r.height == v.height + 3;
}

RIG_TEST_EXPORT int rig_test_call_matrix(Matrix (*f)(Matrix, int), Matrix v) {
    Matrix r = f(v, 3);
    for (int k = 0; k < 16; k++) {
        if (r.m[k] != v.m[k] + 3) return 0;
    }
    return 1;
}

// The program calls it with each member, d and i: r must have v's tag, and
// v's tag must be `tag`, the one the program sent.
RIG_TEST_EXPORT int rig_test_call_tagged16(Tagged16 (*f)(Tagged16, int), Tagged16 v, int tag) {
    Tagged16 r = f(v, 3);
    if (v.tag != tag || r.tag != tag) return 0;
    return tag ? r.i == v.i + 3 : r.d == v.d + 3;
}

// After five integers, s needs two integer registers and only one is left,
// so on Linux C passes it on the stack whole, and t in r9. f returns the
// sum of every field it got, 36 for 1 to 8.
RIG_TEST_EXPORT int rig_test_call_late(long long (*f)(long long, long long, long long, long long, long long, S16,
                                                      S8)) {
    return f(1, 2, 3, 4, 5, (S16){6, 7}, (S8){8}) == 36;
}
