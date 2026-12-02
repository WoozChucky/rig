// greet.c: module a's dynamic library in tests/libraries/copied_name_clash,
// different C from module b's of the same name.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_value(void) {
    return 1;
}
