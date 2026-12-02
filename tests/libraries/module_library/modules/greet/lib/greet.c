// greet.c: the C of module greet's library, lib/greet (tests/libraries/
// module_library), built by the runner both ways: into a static library
// and into a dynamic one. One function takes and returns a number, the
// other a struct by value, so a struct crosses into a library's C, static
// or dynamic, as it does into any C (spec 7.6, 10.4).
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

typedef struct { float x, y; } V2;

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}

RIG_TEST_EXPORT V2 greet_scale(V2 v, float k) {
    V2 scaled = {v.x * k, v.y * k};
    return scaled;
}
