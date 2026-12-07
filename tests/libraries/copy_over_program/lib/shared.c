// shared.c: the C of tests/libraries/copy_over_program's library, built
// both static and dynamic, its SONAME shared.dll on Linux.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int shared_value(void) {
    return 42;
}
