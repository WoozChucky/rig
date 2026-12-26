// huge.c: the C of tests/libraries/library_too_big's library, a variable of
// zeros, which takes no room in a file. Only Windows limits a program's
// whole size, so elsewhere it's small, and the program runs.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

#ifdef _WIN32
char huge[1997000000];
#else
char huge[1];
#endif

RIG_TEST_EXPORT int huge_first(void) {
    return huge[0];
}
