// shared.c: the C of tests/libraries/workspace_shared_copy's library, built
// both static and dynamic, which both workspaces link dynamically.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int shared_twice(int x) {
    return 2 * x;
}
