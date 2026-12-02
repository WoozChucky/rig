// greet.c: the C of tests/libraries/run_constant's library, built only as
// a static library, lib/greet.lib or lib/libgreet.a, which a #run can't
// load.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
