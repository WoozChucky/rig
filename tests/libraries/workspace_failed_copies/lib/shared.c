// shared.c: workspace one's library in
// tests/libraries/workspace_failed_copies, different C from other/shared.c
// of the same name, built both static and dynamic.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int shared_value(void) {
    return 1;
}
