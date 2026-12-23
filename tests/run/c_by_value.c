// c_by_value.c: C functions that take and return structs, unions and
// tagged unions by value, for tests/run/c_by_value.rig (issue #236, spec
// 7.6). The runner builds it with the pinned clang, once into an object
// the program is linked with (rig build's --link) and once into a library
// the interpreted run loads (bin/unit-tests --interpret's --c-library), so
// what Rig passes and takes is held to what C's own compiler does, compiled
// and interpreted.
//
// For each shape X, as Rig declares it:
// - rig_test_check_X(v) is 1 when every field of v holds the values below,
//   which the program writes too, else 0: Rig passing it to C;
// - rig_test_make_X() returns those values: C returning it to Rig;
// - rig_test_next_X(v) returns v with each field + 1 (a bool flipped, a
//   pointer a byte on): both ways in one call.
// Then five functions that run out of registers on Linux (Fact 1 of the
// plan, Review Focus 1), each giving a checksum of every field it gets, in
// order, so a field lost, moved or swapped shows; and one struct before
// C's `...`.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is empty for the object and __declspec(dllexport)
// for the Windows DLL, so the program linked with the object exports
// nothing.

typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { float x, y, width, height; } Rectangle;
typedef struct { float m[16]; } Matrix;
typedef struct { unsigned char b[1]; } S1;
typedef struct { unsigned char b[2]; } S2;
typedef struct { unsigned char b[3]; } S3;
typedef struct { unsigned char b[5]; } S5;
typedef struct { short s[3]; } S6;
typedef struct { unsigned char b[7]; } S7;
typedef struct { long long a; } S8;
typedef struct { long long a; int b; } S12;
typedef struct { long long a, b; } S16;
typedef struct { long long a, b; int c; } S24;
typedef struct { long long a, b, c, d; } S32;
typedef struct { double d; } D1;
typedef struct { double a, b; } D2;
typedef struct { long long i; double d; } ID;
typedef struct { double d; long long i; } DI;
typedef struct { float f; int i; } FI;
typedef struct { int i; float f; double d; } IFD;
typedef struct { unsigned char c; double d; } Pad;
typedef union { int i; float f; } UIF;
typedef union { double d; long long i; } UDI;
typedef union { float f[2]; double d; } UFD;
typedef struct { union { float f; int i; }; float g; } SU;
typedef struct { Vector2 a, b; } NV;
// Rig's string, a count and a pointer to bytes (spec 7.6), as a field.
typedef struct { long long count; const unsigned char *data; } String;
typedef struct { String s; } Named;
// A tagged union is the C struct of its tag, the smallest unsigned type
// that numbers its members, and an anonymous union of its members (spec
// 3.20). Its members are numbered from 0: f is 0, i is 1.
typedef struct { unsigned char tag; union { float f; int i; }; } Tagged;
typedef struct { unsigned char tag; union { double d; long long i; }; } Tagged16;
typedef struct { void *p; long long n; } PN;
typedef struct { float f[3]; int i; } F3I;
typedef struct { _Bool b; float f; } BF;

RIG_TEST_EXPORT int rig_test_check_color(Color v) { return v.r == 10 && v.g == 20 && v.b == 30 && v.a == 40; }
RIG_TEST_EXPORT Color rig_test_make_color(void) { return (Color){10, 20, 30, 40}; }
RIG_TEST_EXPORT Color rig_test_next_color(Color v) {
    return (Color){(unsigned char)(v.r + 1), (unsigned char)(v.g + 1), (unsigned char)(v.b + 1),
                   (unsigned char)(v.a + 1)};
}

RIG_TEST_EXPORT int rig_test_check_vector2(Vector2 v) { return v.x == 1.5f && v.y == 2.5f; }
RIG_TEST_EXPORT Vector2 rig_test_make_vector2(void) { return (Vector2){1.5f, 2.5f}; }
RIG_TEST_EXPORT Vector2 rig_test_next_vector2(Vector2 v) { return (Vector2){v.x + 1, v.y + 1}; }

RIG_TEST_EXPORT int rig_test_check_vector3(Vector3 v) { return v.x == 1.5f && v.y == 2.5f && v.z == 3.5f; }
RIG_TEST_EXPORT Vector3 rig_test_make_vector3(void) { return (Vector3){1.5f, 2.5f, 3.5f}; }
RIG_TEST_EXPORT Vector3 rig_test_next_vector3(Vector3 v) { return (Vector3){v.x + 1, v.y + 1, v.z + 1}; }

RIG_TEST_EXPORT int rig_test_check_rectangle(Rectangle v) {
    return v.x == 1.5f && v.y == 2.5f && v.width == 3.5f && v.height == 4.5f;
}
RIG_TEST_EXPORT Rectangle rig_test_make_rectangle(void) { return (Rectangle){1.5f, 2.5f, 3.5f, 4.5f}; }
RIG_TEST_EXPORT Rectangle rig_test_next_rectangle(Rectangle v) {
    return (Rectangle){v.x + 1, v.y + 1, v.width + 1, v.height + 1};
}

// Field k is k + 0.5.
RIG_TEST_EXPORT int rig_test_check_matrix(Matrix v) {
    for (int k = 0; k < 16; k++) {
        if (v.m[k] != k + 0.5f) return 0;
    }
    return 1;
}
RIG_TEST_EXPORT Matrix rig_test_make_matrix(void) {
    Matrix v;
    for (int k = 0; k < 16; k++) v.m[k] = k + 0.5f;
    return v;
}
RIG_TEST_EXPORT Matrix rig_test_next_matrix(Matrix v) {
    for (int k = 0; k < 16; k++) v.m[k] += 1;
    return v;
}

// S1 to S7: byte k is 11 + k (S6's shorts are -300, 400, -500).
RIG_TEST_EXPORT int rig_test_check_s1(S1 v) { return v.b[0] == 11; }
RIG_TEST_EXPORT S1 rig_test_make_s1(void) { return (S1){{11}}; }
RIG_TEST_EXPORT S1 rig_test_next_s1(S1 v) {
    v.b[0]++;
    return v;
}

RIG_TEST_EXPORT int rig_test_check_s2(S2 v) { return v.b[0] == 11 && v.b[1] == 12; }
RIG_TEST_EXPORT S2 rig_test_make_s2(void) { return (S2){{11, 12}}; }
RIG_TEST_EXPORT S2 rig_test_next_s2(S2 v) {
    for (int k = 0; k < 2; k++) v.b[k]++;
    return v;
}

RIG_TEST_EXPORT int rig_test_check_s3(S3 v) { return v.b[0] == 11 && v.b[1] == 12 && v.b[2] == 13; }
RIG_TEST_EXPORT S3 rig_test_make_s3(void) { return (S3){{11, 12, 13}}; }
RIG_TEST_EXPORT S3 rig_test_next_s3(S3 v) {
    for (int k = 0; k < 3; k++) v.b[k]++;
    return v;
}

RIG_TEST_EXPORT int rig_test_check_s5(S5 v) {
    for (int k = 0; k < 5; k++) {
        if (v.b[k] != 11 + k) return 0;
    }
    return 1;
}
RIG_TEST_EXPORT S5 rig_test_make_s5(void) { return (S5){{11, 12, 13, 14, 15}}; }
RIG_TEST_EXPORT S5 rig_test_next_s5(S5 v) {
    for (int k = 0; k < 5; k++) v.b[k]++;
    return v;
}

RIG_TEST_EXPORT int rig_test_check_s6(S6 v) { return v.s[0] == -300 && v.s[1] == 400 && v.s[2] == -500; }
RIG_TEST_EXPORT S6 rig_test_make_s6(void) { return (S6){{-300, 400, -500}}; }
RIG_TEST_EXPORT S6 rig_test_next_s6(S6 v) {
    for (int k = 0; k < 3; k++) v.s[k]++;
    return v;
}

RIG_TEST_EXPORT int rig_test_check_s7(S7 v) {
    for (int k = 0; k < 7; k++) {
        if (v.b[k] != 11 + k) return 0;
    }
    return 1;
}
RIG_TEST_EXPORT S7 rig_test_make_s7(void) { return (S7){{11, 12, 13, 14, 15, 16, 17}}; }
RIG_TEST_EXPORT S7 rig_test_next_s7(S7 v) {
    for (int k = 0; k < 7; k++) v.b[k]++;
    return v;
}

// The integers past 32 bits, so a half lost shows.
RIG_TEST_EXPORT int rig_test_check_s8(S8 v) { return v.a == -5000000000; }
RIG_TEST_EXPORT S8 rig_test_make_s8(void) { return (S8){-5000000000}; }
RIG_TEST_EXPORT S8 rig_test_next_s8(S8 v) { return (S8){v.a + 1}; }

RIG_TEST_EXPORT int rig_test_check_s12(S12 v) { return v.a == 6000000000 && v.b == -7; }
RIG_TEST_EXPORT S12 rig_test_make_s12(void) { return (S12){6000000000, -7}; }
RIG_TEST_EXPORT S12 rig_test_next_s12(S12 v) { return (S12){v.a + 1, v.b + 1}; }

RIG_TEST_EXPORT int rig_test_check_s16(S16 v) { return v.a == 8000000000 && v.b == -9000000000; }
RIG_TEST_EXPORT S16 rig_test_make_s16(void) { return (S16){8000000000, -9000000000}; }
RIG_TEST_EXPORT S16 rig_test_next_s16(S16 v) { return (S16){v.a + 1, v.b + 1}; }

RIG_TEST_EXPORT int rig_test_check_s24(S24 v) { return v.a == 10000000001 && v.b == 10000000002 && v.c == -3; }
RIG_TEST_EXPORT S24 rig_test_make_s24(void) { return (S24){10000000001, 10000000002, -3}; }
RIG_TEST_EXPORT S24 rig_test_next_s24(S24 v) { return (S24){v.a + 1, v.b + 1, v.c + 1}; }

RIG_TEST_EXPORT int rig_test_check_s32(S32 v) {
    return v.a == 1000000000001 && v.b == 2 && v.c == 3 && v.d == -4;
}
RIG_TEST_EXPORT S32 rig_test_make_s32(void) { return (S32){1000000000001, 2, 3, -4}; }
RIG_TEST_EXPORT S32 rig_test_next_s32(S32 v) { return (S32){v.a + 1, v.b + 1, v.c + 1, v.d + 1}; }

RIG_TEST_EXPORT int rig_test_check_d1(D1 v) { return v.d == 0.25; }
RIG_TEST_EXPORT D1 rig_test_make_d1(void) { return (D1){0.25}; }
RIG_TEST_EXPORT D1 rig_test_next_d1(D1 v) { return (D1){v.d + 1}; }

RIG_TEST_EXPORT int rig_test_check_d2(D2 v) { return v.a == 0.25 && v.b == 0.75; }
RIG_TEST_EXPORT D2 rig_test_make_d2(void) { return (D2){0.25, 0.75}; }
RIG_TEST_EXPORT D2 rig_test_next_d2(D2 v) { return (D2){v.a + 1, v.b + 1}; }

RIG_TEST_EXPORT int rig_test_check_id(ID v) { return v.i == -42 && v.d == 3.5; }
RIG_TEST_EXPORT ID rig_test_make_id(void) { return (ID){-42, 3.5}; }
RIG_TEST_EXPORT ID rig_test_next_id(ID v) { return (ID){v.i + 1, v.d + 1}; }

RIG_TEST_EXPORT int rig_test_check_di(DI v) { return v.d == 4.5 && v.i == 43; }
RIG_TEST_EXPORT DI rig_test_make_di(void) { return (DI){4.5, 43}; }
RIG_TEST_EXPORT DI rig_test_next_di(DI v) { return (DI){v.d + 1, v.i + 1}; }

RIG_TEST_EXPORT int rig_test_check_fi(FI v) { return v.f == 5.5f && v.i == -44; }
RIG_TEST_EXPORT FI rig_test_make_fi(void) { return (FI){5.5f, -44}; }
RIG_TEST_EXPORT FI rig_test_next_fi(FI v) { return (FI){v.f + 1, v.i + 1}; }

RIG_TEST_EXPORT int rig_test_check_ifd(IFD v) { return v.i == 45 && v.f == 6.5f && v.d == 7.25; }
RIG_TEST_EXPORT IFD rig_test_make_ifd(void) { return (IFD){45, 6.5f, 7.25}; }
RIG_TEST_EXPORT IFD rig_test_next_ifd(IFD v) { return (IFD){v.i + 1, v.f + 1, v.d + 1}; }

RIG_TEST_EXPORT int rig_test_check_pad(Pad v) { return v.c == 65 && v.d == 8.75; }
RIG_TEST_EXPORT Pad rig_test_make_pad(void) { return (Pad){65, 8.75}; }
RIG_TEST_EXPORT Pad rig_test_next_pad(Pad v) { return (Pad){(unsigned char)(v.c + 1), v.d + 1}; }

// The unions hold their float members, whose bits cross in an integer
// register on Linux (Review Focus 2) as on Windows; UFD's in an SSE one on
// Linux.
RIG_TEST_EXPORT int rig_test_check_uif(UIF v) { return v.f == 9.5f; }
RIG_TEST_EXPORT UIF rig_test_make_uif(void) { return (UIF){.f = 9.5f}; }
RIG_TEST_EXPORT UIF rig_test_next_uif(UIF v) { return (UIF){.f = v.f + 1}; }

RIG_TEST_EXPORT int rig_test_check_udi(UDI v) { return v.d == 10.25; }
RIG_TEST_EXPORT UDI rig_test_make_udi(void) { return (UDI){.d = 10.25}; }
RIG_TEST_EXPORT UDI rig_test_next_udi(UDI v) { return (UDI){.d = v.d + 1}; }

RIG_TEST_EXPORT int rig_test_check_ufd(UFD v) { return v.f[0] == 11.5f && v.f[1] == 12.5f; }
RIG_TEST_EXPORT UFD rig_test_make_ufd(void) { return (UFD){.f = {11.5f, 12.5f}}; }
RIG_TEST_EXPORT UFD rig_test_next_ufd(UFD v) { return (UFD){.f = {v.f[0] + 1, v.f[1] + 1}}; }

RIG_TEST_EXPORT int rig_test_check_su(SU v) { return v.f == 13.5f && v.g == 14.5f; }
RIG_TEST_EXPORT SU rig_test_make_su(void) { return (SU){.f = 13.5f, .g = 14.5f}; }
RIG_TEST_EXPORT SU rig_test_next_su(SU v) { return (SU){.f = v.f + 1, .g = v.g + 1}; }

RIG_TEST_EXPORT int rig_test_check_nv(NV v) {
    return v.a.x == 15.5f && v.a.y == 16.5f && v.b.x == 17.5f && v.b.y == 18.5f;
}
RIG_TEST_EXPORT NV rig_test_make_nv(void) { return (NV){{15.5f, 16.5f}, {17.5f, 18.5f}}; }
RIG_TEST_EXPORT NV rig_test_next_nv(NV v) { return (NV){{v.a.x + 1, v.a.y + 1}, {v.b.x + 1, v.b.y + 1}}; }

// The string "hello" from Rig; "abc" from C, a literal's bytes; next drops
// the first byte, a count one less and the pointer a byte on.
RIG_TEST_EXPORT int rig_test_check_named(Named v) {
    const unsigned char *d = v.s.data;
    return v.s.count == 5 && d[0] == 'h' && d[1] == 'e' && d[2] == 'l' && d[3] == 'l' && d[4] == 'o';
}
RIG_TEST_EXPORT Named rig_test_make_named(void) { return (Named){{3, (const unsigned char *)"abc"}}; }
RIG_TEST_EXPORT Named rig_test_next_named(Named v) { return (Named){{v.s.count - 1, v.s.data + 1}}; }

// Tagged holds its float member, tag 0; Tagged16 its integer one, tag 1,
// so a tag that crosses as 0 shows. next reads the tag C was given and
// keeps it, + 1 to the member it names, which the program calls with
// either member.
RIG_TEST_EXPORT int rig_test_check_tagged(Tagged v) { return v.tag == 0 && v.f == 19.5f; }
RIG_TEST_EXPORT Tagged rig_test_make_tagged(void) { return (Tagged){0, {.f = 19.5f}}; }
RIG_TEST_EXPORT Tagged rig_test_next_tagged(Tagged v) {
    return v.tag ? (Tagged){1, {.i = v.i + 1}} : (Tagged){0, {.f = v.f + 1}};
}

RIG_TEST_EXPORT int rig_test_check_tagged16(Tagged16 v) { return v.tag == 1 && v.i == -6000000000; }
RIG_TEST_EXPORT Tagged16 rig_test_make_tagged16(void) { return (Tagged16){1, {.i = -6000000000}}; }
RIG_TEST_EXPORT Tagged16 rig_test_next_tagged16(Tagged16 v) {
    return v.tag ? (Tagged16){1, {.i = v.i + 1}} : (Tagged16){0, {.d = v.d + 1}};
}

// The pointer is an address no one reads, 0x1000, printed as a number.
RIG_TEST_EXPORT int rig_test_check_pn(PN v) { return v.p == (void *)0x1000 && v.n == 48; }
RIG_TEST_EXPORT PN rig_test_make_pn(void) { return (PN){(void *)0x1000, 48}; }
RIG_TEST_EXPORT PN rig_test_next_pn(PN v) { return (PN){(char *)v.p + 1, v.n + 1}; }

RIG_TEST_EXPORT int rig_test_check_f3i(F3I v) {
    return v.f[0] == 21.5f && v.f[1] == 22.5f && v.f[2] == 23.5f && v.i == 49;
}
RIG_TEST_EXPORT F3I rig_test_make_f3i(void) { return (F3I){{21.5f, 22.5f, 23.5f}, 49}; }
RIG_TEST_EXPORT F3I rig_test_next_f3i(F3I v) { return (F3I){{v.f[0] + 1, v.f[1] + 1, v.f[2] + 1}, v.i + 1}; }

RIG_TEST_EXPORT int rig_test_check_bf(BF v) { return v.b == 1 && v.f == 24.5f; }
RIG_TEST_EXPORT BF rig_test_make_bf(void) { return (BF){1, 24.5f}; }
RIG_TEST_EXPORT BF rig_test_next_bf(BF v) { return (BF){!v.b, v.f + 1}; }

// The checksum of the fields given so far, h, and the next one, v: h * 31
// + v, wrapping, so every field counts, and in its place.
static unsigned long long mix(unsigned long long h, long long v) { return h * 31 + (unsigned long long)v; }

// After five integers, s needs two integer registers and only one is
// left, so on Linux it goes on the stack whole, and t still takes r9.
RIG_TEST_EXPORT unsigned long long rig_test_late(long long a, long long b, long long c, long long d, long long e,
                                                 S16 s, S8 t) {
    unsigned long long h = 0;
    h = mix(h, a);
    h = mix(h, b);
    h = mix(h, c);
    h = mix(h, d);
    h = mix(h, e);
    h = mix(h, s.a);
    h = mix(h, s.b);
    return mix(h, t.a);
}

// After seven doubles and an integer, x takes xmm7 and rsi on Linux, and y,
// with no SSE register left, goes on the stack whole.
RIG_TEST_EXPORT unsigned long long rig_test_mixed(double a, double b, double c, double d, double e, double f,
                                                  double g, long long i, DI x, DI y) {
    double doubles[] = {a, b, c, d, e, f, g};
    unsigned long long h = 0;
    for (int k = 0; k < 7; k++) h = mix(h, (long long)doubles[k]);
    h = mix(h, i);
    h = mix(h, (long long)x.d);
    h = mix(h, x.i);
    h = mix(h, (long long)y.d);
    return mix(h, y.i);
}

// The result's hidden pointer takes rdi on Linux, and the five integers the
// other five, so s finds none left and goes on the stack. The result is the
// checksum, its negation and 24.
RIG_TEST_EXPORT S24 rig_test_sret_regs(long long a, long long b, long long c, long long d, long long e, S16 s) {
    unsigned long long h = 0;
    h = mix(h, a);
    h = mix(h, b);
    h = mix(h, c);
    h = mix(h, d);
    h = mix(h, e);
    h = mix(h, s.a);
    h = mix(h, s.b);
    return (S24){(long long)h, -(long long)h, 24};
}

// After the hidden pointer and four integers one register is left, r9, so
// on Linux s, which needs two, goes on the stack; were the pointer not
// counted, s would take r8 and r9, where C doesn't look. The result is as
// rig_test_sret_regs's.
RIG_TEST_EXPORT S24 rig_test_sret_four(long long a, long long b, long long c, long long d, S16 s) {
    unsigned long long h = 0;
    h = mix(h, a);
    h = mix(h, b);
    h = mix(h, c);
    h = mix(h, d);
    h = mix(h, s.a);
    h = mix(h, s.b);
    return (S24){(long long)h, -(long long)h, 24};
}

// Four Rectangles fill the eight SSE registers on Linux, so the fifth goes
// on the stack whole.
RIG_TEST_EXPORT unsigned long long rig_test_five_rects(Rectangle a, Rectangle b, Rectangle c, Rectangle d,
                                                       Rectangle e) {
    Rectangle rects[] = {a, b, c, d, e};
    unsigned long long h = 0;
    for (int k = 0; k < 5; k++) {
        h = mix(h, (long long)rects[k].x);
        h = mix(h, (long long)rects[k].y);
        h = mix(h, (long long)rects[k].width);
        h = mix(h, (long long)rects[k].height);
    }
    return h;
}

// After seven integers one integer register is left on Apple Silicon, x7,
// so s, which needs two, goes on the stack whole, and nothing after it may
// take x7. On Linux the seventh integer is already on the stack.
RIG_TEST_EXPORT unsigned long long rig_test_seven_then_pair(long long a, long long b, long long c, long long d,
                                                            long long e, long long f, long long g, S16 s) {
    unsigned long long h = 0;
    h = mix(h, a);
    h = mix(h, b);
    h = mix(h, c);
    h = mix(h, d);
    h = mix(h, e);
    h = mix(h, f);
    h = mix(h, g);
    h = mix(h, s.a);
    h = mix(h, s.b);
    return h;
}

// After six doubles two float registers are left on Apple Silicon, so v, a
// struct of three floats C passes in three of them, goes on the stack whole.
RIG_TEST_EXPORT unsigned long long rig_test_six_doubles_then_vector3(double a, double b, double c, double d,
                                                                     double e, double f, Vector3 v) {
    double all[] = {a, b, c, d, e, f, v.x, v.y, v.z};
    unsigned long long h = 0;
    for (int k = 0; k < 9; k++) h = mix(h, (long long)(all[k] * 2));
    return h;
}

// Integers narrower than 32 bits, widened by whoever C's convention says:
// the caller on Linux and Apple Silicon. 0 when one arrives changed.
RIG_TEST_EXPORT short rig_test_narrow(signed char a, short b, unsigned char c) {
    if (a != -5 || b != -300 || c != 255) return 0;
    return (short)(a + b + c);
}

// A struct before C's `...` is a fixed parameter like any other: on Linux
// in xmm0, on Windows in rcx. The variadic arguments are left unread.
RIG_TEST_EXPORT int rig_test_vfix(Vector2 v, const char *s, ...) {
    (void)s;
    return (int)v.x;
}
