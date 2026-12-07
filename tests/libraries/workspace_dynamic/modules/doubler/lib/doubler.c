// doubler.c: the C of module doubler's library, lib/doubler
// (tests/libraries/workspace_dynamic), built both static and dynamic, the
// .so with the SONAME libdoubler.so.2, which is the name it's copied as on
// Linux when the workspace's build options make it dynamic.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int double_it(int x) {
    return 2 * x;
}
