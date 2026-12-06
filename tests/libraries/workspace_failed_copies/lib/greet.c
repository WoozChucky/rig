// greet.c: workspace one's second library in
// tests/libraries/workspace_failed_copies, built both static and dynamic,
// whose copy beside the executable fails.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
