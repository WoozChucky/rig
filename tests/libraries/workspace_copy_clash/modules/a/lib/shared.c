// shared.c: module a's library in tests/libraries/workspace_copy_clash,
// different C from module b's of the same name, built both static and
// dynamic.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int a_value(void) {
    return 1;
}
