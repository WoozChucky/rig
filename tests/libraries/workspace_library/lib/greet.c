// greet.c: the C of tests/libraries/workspace_library's dynamic library,
// lib/greet.dll or lib/libgreet.so.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
