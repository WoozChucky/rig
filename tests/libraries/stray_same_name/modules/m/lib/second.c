// second.c: module m's dynamic library in tests/libraries/stray_same_name,
// the one the program links.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int second_value(void) {
    return 2;
}
