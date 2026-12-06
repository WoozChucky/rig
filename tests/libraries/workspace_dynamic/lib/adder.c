// adder.c: the C of tests/libraries/workspace_dynamic's lib/adder, built
// both static, lib/adder.lib or lib/libadder.a, and dynamic, which the
// workspace's build options choose: so its DLL or .so is linked and copied.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int add(int a, int b) {
    return a + b;
}
