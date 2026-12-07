// stays.c: the C of tests/libraries/workspace_dynamic's lib/stays, built
// both static and dynamic, which the workspace's build options don't
// name: so it's linked statically, by the default rule, and its DLL or .so
// isn't copied.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int stays_put(void) {
    return 5;
}
