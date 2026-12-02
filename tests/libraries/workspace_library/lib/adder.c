// adder.c: the C of tests/libraries/workspace_library's static library,
// lib/adder.lib or lib/libadder.a.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int add(int a, int b) {
    return a + b;
}
