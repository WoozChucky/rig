// shared.c: the C of tests/libraries/ambiguous_dynamic's two libraries,
// each module's lib/shared, built both ways from this one file.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int shared_value(void) {
    return 1;
}
