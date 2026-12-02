// greet.c: the C of tests/libraries/debug_frames's library, built both
// ways, with -g, so a debugger shows its frame from the library's own
// symbols: those gathered into the program's when it's linked statically,
// and the DLL's PDB or the .so's DWARF when it's linked dynamically.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows DLL and
// empty otherwise.

RIG_TEST_EXPORT int greet_twice(int x) {
    return 2 * x;
}
