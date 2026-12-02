// stray.c: a library no #library of tests/libraries/stray_same_name
// declares, built as lib/second.dll or lib/libsecond.so, the name module
// m's library has, in the directory of the program's own library. It
// exports no second_value, so a program linked against it in m's place
// fails to link.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int stray_value(void) {
    return 3;
}
