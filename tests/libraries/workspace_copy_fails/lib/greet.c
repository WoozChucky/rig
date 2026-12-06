// greet.c: the C of tests/libraries/workspace_copy_fails's library, built
// both static and dynamic, which the workspace's build options make
// dynamic: so its copy beside the workspace's executable is made, and fails.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
