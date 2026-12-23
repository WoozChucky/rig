// talk.c: the C of tests/libraries/foreign_output_order's library, built
// by the runner both ways. Each function writes its line with the C
// runtime's puts, the one a library built for Rig imports: ucrtbase.dll's
// on Windows, which isn't the compiler's own copy, so what it writes at
// compile time goes through that runtime's stdout buffer; glibc's on
// Linux and libSystem's on macOS, the compiler's own, whose one buffer both
// share.
// - say leaves its line in that buffer;
// - say_flushed flushes it after, as raylib's TraceLog does with each line
//   it logs;
// - leave ends the process from the library, with that runtime's exit.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang, so what it calls is declared here. stdout is a macro on Windows,
// __acrt_iob_func(1), on macOS one for the variable __stdoutp, and a
// variable in glibc. RIG_TEST_EXPORT is
// __declspec(dllexport) for the Windows DLL and empty otherwise.

int puts(const char *line);
int fflush(void *stream);
void exit(int status);
#ifdef _WIN32
void *__acrt_iob_func(unsigned index);
#define C_STDOUT __acrt_iob_func(1)
#elif defined(__APPLE__)
extern void *__stdoutp;
#define C_STDOUT __stdoutp
#else
extern void *stdout;
#define C_STDOUT stdout
#endif

RIG_TEST_EXPORT void say(const char *line) {
    puts(line);
}

RIG_TEST_EXPORT void say_flushed(const char *line) {
    puts(line);
    fflush(C_STDOUT);
}

RIG_TEST_EXPORT void leave(const char *line, int status) {
    puts(line);
    exit(status);
}
