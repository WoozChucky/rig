// greet.c: the C of tests/libraries/import_library's library, a dynamic
// one whose Windows DLL is linked without /noimplib, so lld-link leaves its
// import library, lib/greet.lib, beside it, as Visual Studio's linker does.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
