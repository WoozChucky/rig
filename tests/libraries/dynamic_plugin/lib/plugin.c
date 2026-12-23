// plugin.c: the C of tests/libraries/dynamic_plugin's library, a plugin that
// no part of the program names when it is built, only as a dynamic library,
// lib/plugin.dll or lib/libplugin.so. It keeps a count of its own, which
// lives as long as it stays loaded.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

static int calls;

RIG_TEST_EXPORT int plugin_add(int a, int b) {
    calls += 1;
    return a + b;
}

RIG_TEST_EXPORT int plugin_calls(void) {
    return calls;
}
