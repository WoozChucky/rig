// solo.c: the C of tests/libraries/dynamic_only's library, built only as
// a dynamic library, lib/solo.dll or lib/libsolo.so.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int solo_add(int a, int b) {
    return a + b;
}
