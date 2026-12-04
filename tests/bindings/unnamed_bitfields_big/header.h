// A struct whose only bit-fields are unnamed, of more than 16 bytes (spec
// 10.10): System V's C passes it in memory, as Rig does, so on Linux it is
// bound, where one of up to 16 bytes, which it passes as nothing, is
// skipped. On Windows both are bound.
struct B16 {
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
};
struct B17 {
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8; unsigned char : 8; unsigned char : 8; unsigned char : 8;
    unsigned char : 8;
};
int p_b16(struct B16 s, int x);
int p_b17(struct B17 s, int x);
