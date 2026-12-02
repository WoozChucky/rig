// fast.c: the C of tests/libraries/library_dynamic_directive's library,
// built both ways, of which #library,dynamic links only the dynamic one.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int fast_square(int x) {
    return x * x;
}
