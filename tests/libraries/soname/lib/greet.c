// greet.c: the C of tests/libraries/soname's library, a dynamic one that
// on Linux has a SONAME, libgreet.so.3: the name the program asks the
// loader for, and so the one it's copied next to the program as.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
