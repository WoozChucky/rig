// helper.c: the C of module helper's static library (tests/libraries/
// static_needs_system), which calls a function of a system library: on
// Windows shlwapi.dll's PathFindExtensionA, on Linux zlib's crc32. A
// static library's C links into the program, so the system library it
// needs is the program's to link, and the module declares it, with
// #system_library (spec 7.6).
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang, so the system's functions are declared here. RIG_TEST_EXPORT is
// empty for a static library.

#ifdef _WIN32
char *PathFindExtensionA(const char *path);

// 42 when the system finds notes.txt's extension, .txt, else 0.
RIG_TEST_EXPORT int helper_answer(void) {
    const char *extension = PathFindExtensionA("notes.txt");
    return extension[0] == '.' && extension[1] == 't' && extension[2] == 'x' && extension[3] == 't' ? 42 : 0;
}
#else
unsigned long crc32(unsigned long crc, const unsigned char *data, unsigned int length);

// 42 when zlib's CRC-32 of "hello" is the one it is, 3610a686, else 0.
RIG_TEST_EXPORT int helper_answer(void) {
    return crc32(0, (const unsigned char *)"hello", 5) == 0x3610a686ul ? 42 : 0;
}
#endif
