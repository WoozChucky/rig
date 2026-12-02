// greet.c: module a's library in tests/libraries/same_name, different C
// from module b's of the same name, built both ways.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int a_value(void) {
    return 1;
}
