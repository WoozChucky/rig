// windows_stdio.c: the C runtime's printf and scanf families as functions,
// part of Rig's runtime on Windows (spec 7.6, 10.6).
//
// The Universal C Runtime, ucrtbase.dll, exports no printf, sprintf,
// snprintf, fprintf, scanf or the like: only the 26 entry points they call,
// __stdio_common_vfprintf and its kind, each taking the arguments as a
// va_list and a word of options, which the Windows SDK's headers wrap in
// inline functions for C code to call. A Rig program's #foreign printf
// needs a function to call, so here are those wrappers, compiled: the 219
// of Visual Studio's legacy_stdio_definitions.lib, which Rig programs
// linked against before Rig had a runtime of its own (issue #125), COMDATs
// as that library's are (LEGACY_STDIO, below). Each takes the parameters
// of its inline definition in the SDK's stdio.h, corecrt_wstdio.h, conio.h
// and corecrt_wconio.h, and passes its entry point what that definition
// passes, as the library's disassembly shows:
//   - the options, read at each call through __local_stdio_printf_options
//     and __local_stdio_scanf_options (PRINTF_OPTIONS and SCANF_OPTIONS,
//     below), windows.c's or a C object's copy, with a bit of the
//     function's own OR'd in for some;
//   - the stream, a buffer and its size, or neither, by the function's
//     kind: printf's stdout and scanf's stdin are __acrt_iob_func(1) and
//     (0), as the headers' stdout and stdin are;
//   - the format, an _l function's own locale or a null one, which is the
//     C runtime's current one, and the arguments: a variadic function
//     takes its own with __builtin_va_start and passes the list, as its v
//     twin passes the one it is given.
// The result is the entry point's, except that the sprintf kind, those
// writing into a buffer and those counting what they would write
// (_scprintf and its kind), give -1 for any negative one, as their inline
// definitions do.
//
// Compiled freestanding, with no header (build.bat): the SDK's headers
// define these same functions inline, and their pragmas would put
// Visual Studio's libraries in the object as default libraries, which a
// program's link no longer reads. So the types and the entry points are
// declared here by hand; only their sizes and order matter to the calls,
// which are the Windows x64 ABI's. wchar_t is UTF-16's unsigned short, as
// on Windows.

typedef unsigned long long size_t;
typedef unsigned short wchar_t;
typedef __builtin_va_list va_list;
typedef struct FILE FILE;
typedef struct __crt_locale_pointers *_locale_t;

// The options' bits that functions of the family OR in for themselves
// (corecrt_stdio_config.h's _CRT_INTERNAL_PRINTF_* and
// _CRT_INTERNAL_SCANF_*, shortened: LEGACY_TERMINATION is the SDK's
// PRINTF_LEGACY_VSPRINTF_NULL_TERMINATION, STANDARD_SNPRINTF its
// PRINTF_STANDARD_SNPRINTF_BEHAVIOR and SCANF_SECURE its SCANF_SECURECRT).
// The bits every C program starts with, which the start-up sets, are
// windows.c's.
#define LEGACY_TERMINATION 1ull  // _snprintf: no terminator when the text fills the buffer
#define STANDARD_SNPRINTF 2ull   // snprintf: always a terminator; the count it needed
#define SCANF_SECURE 1ull        // scanf_s: a size after each %s, %c or %[ buffer

// Where the options are: the storage of whichever copy of these two the
// linker kept, windows.c's, beside the start-up, which sets them, or a C
// object's. Each function here reads them through these at each call, as
// the SDK's inline definitions read _CRT_INTERNAL_LOCAL_PRINTF_OPTIONS, so
// C code compiled with the SDK's headers that changes them changes them
// for the program's calls too.
unsigned long long *__local_stdio_printf_options(void);
unsigned long long *__local_stdio_scanf_options(void);
#define PRINTF_OPTIONS (*__local_stdio_printf_options())
#define SCANF_OPTIONS (*__local_stdio_scanf_options())

// What each of the 219 functions is declared: a COMDAT of selection "any",
// as each of Visual Studio's legacy_stdio_definitions.lib is. An object
// compiled from C with the SDK's headers defines each function of the
// family it calls the same way, from the headers' inline definitions, and
// the two options functions too, as windows.c does. So a program may link
// such an object, or a static library holding it, and call functions of
// the family the object doesn't define, which take this file's object,
// all 219 of them, into the program: the linker keeps one copy of each
// name, the first it finds, the object's or this file's, and drops the
// rest. Every copy does the same and reads the one set of options. As
// ordinary definitions, which a linker may not drop, lld-link would stop
// with a duplicate symbol, printf, say; and still does for an object that
// defines a function of these names as an ordinary function, not a COMDAT,
// as with Visual Studio's library.
// __inline makes each definition a COMDAT, and __attribute__((used)) has
// clang emit it though nothing here calls it, as an __inline function is
// otherwise emitted only where it is called and not inlined. (On COFF,
// used also asks the linker to keep each, /INCLUDE in the object's
// directives, which it does anyway once the object is taken: a program's
// link keeps every section, /DEBUG:FULL implying /OPT:NOREF.) No noinline,
// as windows.c's options functions have: no function here calls another.
#define LEGACY_STDIO __inline __attribute__((used))

// The Universal C Runtime's: the stream of stdin (0), stdout (1) or stderr
// (2), and the entry points.
FILE *__acrt_iob_func(unsigned index);
int __stdio_common_vfprintf(unsigned long long options, FILE *stream, const char *format, _locale_t locale,
                            va_list arguments);
int __stdio_common_vfprintf_p(unsigned long long options, FILE *stream, const char *format, _locale_t locale,
                              va_list arguments);
int __stdio_common_vfprintf_s(unsigned long long options, FILE *stream, const char *format, _locale_t locale,
                              va_list arguments);
int __stdio_common_vfwprintf(unsigned long long options, FILE *stream, const wchar_t *format, _locale_t locale,
                             va_list arguments);
int __stdio_common_vfwprintf_p(unsigned long long options, FILE *stream, const wchar_t *format, _locale_t locale,
                               va_list arguments);
int __stdio_common_vfwprintf_s(unsigned long long options, FILE *stream, const wchar_t *format, _locale_t locale,
                               va_list arguments);
int __stdio_common_vsprintf(unsigned long long options, char *buffer, size_t count, const char *format,
                            _locale_t locale, va_list arguments);
int __stdio_common_vsprintf_p(unsigned long long options, char *buffer, size_t count, const char *format,
                              _locale_t locale, va_list arguments);
int __stdio_common_vsprintf_s(unsigned long long options, char *buffer, size_t count, const char *format,
                              _locale_t locale, va_list arguments);
int __stdio_common_vsnprintf_s(unsigned long long options, char *buffer, size_t count, size_t max_count,
                               const char *format, _locale_t locale, va_list arguments);
int __stdio_common_vswprintf(unsigned long long options, wchar_t *buffer, size_t count, const wchar_t *format,
                             _locale_t locale, va_list arguments);
int __stdio_common_vswprintf_p(unsigned long long options, wchar_t *buffer, size_t count, const wchar_t *format,
                               _locale_t locale, va_list arguments);
int __stdio_common_vswprintf_s(unsigned long long options, wchar_t *buffer, size_t count, const wchar_t *format,
                               _locale_t locale, va_list arguments);
int __stdio_common_vsnwprintf_s(unsigned long long options, wchar_t *buffer, size_t count, size_t max_count,
                                const wchar_t *format, _locale_t locale, va_list arguments);
int __stdio_common_vfscanf(unsigned long long options, FILE *stream, const char *format, _locale_t locale,
                           va_list arguments);
int __stdio_common_vfwscanf(unsigned long long options, FILE *stream, const wchar_t *format, _locale_t locale,
                            va_list arguments);
int __stdio_common_vsscanf(unsigned long long options, const char *buffer, size_t count, const char *format,
                           _locale_t locale, va_list arguments);
int __stdio_common_vswscanf(unsigned long long options, const wchar_t *buffer, size_t count, const wchar_t *format,
                            _locale_t locale, va_list arguments);
int __conio_common_vcprintf(unsigned long long options, const char *format, _locale_t locale, va_list arguments);
int __conio_common_vcprintf_p(unsigned long long options, const char *format, _locale_t locale, va_list arguments);
int __conio_common_vcprintf_s(unsigned long long options, const char *format, _locale_t locale, va_list arguments);
int __conio_common_vcwprintf(unsigned long long options, const wchar_t *format, _locale_t locale, va_list arguments);
int __conio_common_vcwprintf_p(unsigned long long options, const wchar_t *format, _locale_t locale,
                               va_list arguments);
int __conio_common_vcwprintf_s(unsigned long long options, const wchar_t *format, _locale_t locale,
                               va_list arguments);
int __conio_common_vcscanf(unsigned long long options, const char *format, _locale_t locale, va_list arguments);
int __conio_common_vcwscanf(unsigned long long options, const wchar_t *format, _locale_t locale, va_list arguments);

// printf and fprintf: to stdout, or to a stream.

LEGACY_STDIO int fprintf(FILE *stream, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfprintf(PRINTF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fprintf_l(FILE *stream, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfprintf(PRINTF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int printf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _printf_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vfprintf(FILE *stream, const char *format, va_list arguments) {
    return __stdio_common_vfprintf(PRINTF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfprintf_l(FILE *stream, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfprintf(PRINTF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int vprintf(const char *format, va_list arguments) {
    return __stdio_common_vfprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
}

LEGACY_STDIO int _vprintf_l(const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
}

// The same with positional arguments (%1$d).

LEGACY_STDIO int _fprintf_p(FILE *stream, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfprintf_p(PRINTF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fprintf_p_l(FILE *stream, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfprintf_p(PRINTF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _printf_p(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _printf_p_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vfprintf_p(FILE *stream, const char *format, va_list arguments) {
    return __stdio_common_vfprintf_p(PRINTF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfprintf_p_l(FILE *stream, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfprintf_p(PRINTF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int _vprintf_p(const char *format, va_list arguments) {
    return __stdio_common_vfprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
}

LEGACY_STDIO int _vprintf_p_l(const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
}

// The same, bounds-checked: a null format or a bad specifier is an
// invalid parameter, which ends the program.

LEGACY_STDIO int fprintf_s(FILE *stream, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfprintf_s(PRINTF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fprintf_s_l(FILE *stream, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfprintf_s(PRINTF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int printf_s(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _printf_s_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vfprintf_s(FILE *stream, const char *format, va_list arguments) {
    return __stdio_common_vfprintf_s(PRINTF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfprintf_s_l(FILE *stream, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfprintf_s(PRINTF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int vprintf_s(const char *format, va_list arguments) {
    return __stdio_common_vfprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
}

LEGACY_STDIO int _vprintf_s_l(const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
}

// wprintf and fwprintf: UTF-16 formats.

LEGACY_STDIO int fwprintf(FILE *stream, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwprintf(PRINTF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fwprintf_l(FILE *stream, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwprintf(PRINTF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vfwprintf(FILE *stream, const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwprintf(PRINTF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfwprintf_l(FILE *stream, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwprintf(PRINTF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int vwprintf(const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
}

LEGACY_STDIO int _vwprintf_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
}

LEGACY_STDIO int wprintf(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _wprintf_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwprintf(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

// The same with positional arguments.

LEGACY_STDIO int _fwprintf_p(FILE *stream, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwprintf_p(PRINTF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fwprintf_p_l(FILE *stream, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwprintf_p(PRINTF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vfwprintf_p(FILE *stream, const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwprintf_p(PRINTF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfwprintf_p_l(FILE *stream, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwprintf_p(PRINTF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int _vwprintf_p(const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
}

LEGACY_STDIO int _vwprintf_p_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
}

LEGACY_STDIO int _wprintf_p(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _wprintf_p_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwprintf_p(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

// The same, bounds-checked.

LEGACY_STDIO int fwprintf_s(FILE *stream, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwprintf_s(PRINTF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fwprintf_s_l(FILE *stream, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwprintf_s(PRINTF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vfwprintf_s(FILE *stream, const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwprintf_s(PRINTF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfwprintf_s_l(FILE *stream, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwprintf_s(PRINTF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int vwprintf_s(const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
}

LEGACY_STDIO int _vwprintf_s_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
}

LEGACY_STDIO int wprintf_s(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _wprintf_s_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwprintf_s(PRINTF_OPTIONS, __acrt_iob_func(1), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

// Into a buffer. sprintf, given no size, passes (size_t)-1, as good as
// none; _snprintf and _vsnprintf leave out the terminator when the text
// fills the buffer (LEGACY_TERMINATION), C's snprintf doesn't
// (STANDARD_SNPRINTF), and the count functions, _scprintf and its kind,
// pass no buffer, so write nothing and give the count.

LEGACY_STDIO int _scprintf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _scprintf_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snprintf(char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int snprintf(char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snprintf_c(char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snprintf_c_l(char *buffer, size_t count, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snprintf_l(char *buffer, size_t count, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int sprintf(char *buffer, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, (size_t)-1, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _sprintf_l(char *buffer, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, (size_t)-1, format, locale,
                                         arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscprintf(const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscprintf_l(const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnprintf(char *buffer, size_t count, const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int vsnprintf(char *buffer, size_t count, const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnprintf_c(char *buffer, size_t count, const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnprintf_c_l(char *buffer, size_t count, const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnprintf_l(char *buffer, size_t count, const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int vsprintf(char *buffer, const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, (size_t)-1, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsprintf_l(char *buffer, const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, (size_t)-1, format, locale,
                                         arguments);
    return result < 0 ? -1 : result;
}

// The same with positional arguments.

LEGACY_STDIO int _scprintf_p(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _scprintf_p_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _sprintf_p(char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _sprintf_p_l(char *buffer, size_t count, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscprintf_p(const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscprintf_p_l(const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsprintf_p(char *buffer, size_t count, const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsprintf_p_l(char *buffer, size_t count, const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf_p(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// The same, bounds-checked.

LEGACY_STDIO int sprintf_s(char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsprintf_s(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _sprintf_s_l(char *buffer, size_t count, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsprintf_s(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int vsprintf_s(char *buffer, size_t count, const char *format, va_list arguments) {
    int result = __stdio_common_vsprintf_s(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsprintf_s_l(char *buffer, size_t count, const char *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsprintf_s(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// The same, bounds-checked, with a count of characters to write at most.

LEGACY_STDIO int _snprintf_s(char *buffer, size_t count, size_t max_count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsnprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snprintf_s_l(char *buffer, size_t count, size_t max_count, const char *format, _locale_t locale,
                               ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsnprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnprintf_s(char *buffer, size_t count, size_t max_count, const char *format, va_list arguments) {
    int result = __stdio_common_vsnprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int vsnprintf_s(char *buffer, size_t count, size_t max_count, const char *format, va_list arguments) {
    int result = __stdio_common_vsnprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnprintf_s_l(char *buffer, size_t count, size_t max_count, const char *format, _locale_t locale,
                                va_list arguments) {
    int result = __stdio_common_vsnprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// Into a UTF-16 buffer, as the narrow ones above.

LEGACY_STDIO int _scwprintf(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _scwprintf_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snwprintf(wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snwprintf_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, locale,
                                          arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf(wchar_t *buffer, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, (size_t)-1, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int swprintf(wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf_c(wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf_c_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int __swprintf_l(wchar_t *buffer, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, (size_t)-1, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscwprintf(const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscwprintf_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnwprintf(wchar_t *buffer, size_t count, const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnwprintf_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                               va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS | LEGACY_TERMINATION, buffer, count, format, locale,
                                          arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf(wchar_t *buffer, const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, (size_t)-1, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int vswprintf(wchar_t *buffer, size_t count, const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf_c(wchar_t *buffer, size_t count, const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf_c_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                                va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int __vswprintf_l(wchar_t *buffer, const wchar_t *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, (size_t)-1, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                              va_list arguments) {
    int result = __stdio_common_vswprintf(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// The same with positional arguments.

LEGACY_STDIO int _scwprintf_p(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _scwprintf_p_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf_p(wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf_p_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscwprintf_p(const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vscwprintf_p_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS | STANDARD_SNPRINTF, 0, 0, format, locale, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf_p(wchar_t *buffer, size_t count, const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf_p_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                                va_list arguments) {
    int result = __stdio_common_vswprintf_p(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// The same, bounds-checked.

LEGACY_STDIO int swprintf_s(wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswprintf_s(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _swprintf_s_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswprintf_s(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int vswprintf_s(wchar_t *buffer, size_t count, const wchar_t *format, va_list arguments) {
    int result = __stdio_common_vswprintf_s(PRINTF_OPTIONS, buffer, count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vswprintf_s_l(wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                                va_list arguments) {
    int result = __stdio_common_vswprintf_s(PRINTF_OPTIONS, buffer, count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// The same, bounds-checked, with a count of characters to write at most.

LEGACY_STDIO int _snwprintf_s(wchar_t *buffer, size_t count, size_t max_count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsnwprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _snwprintf_s_l(wchar_t *buffer, size_t count, size_t max_count, const wchar_t *format,
                                _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsnwprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnwprintf_s(wchar_t *buffer, size_t count, size_t max_count, const wchar_t *format,
                               va_list arguments) {
    int result = __stdio_common_vsnwprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, 0, arguments);
    return result < 0 ? -1 : result;
}

LEGACY_STDIO int _vsnwprintf_s_l(wchar_t *buffer, size_t count, size_t max_count, const wchar_t *format,
                                 _locale_t locale, va_list arguments) {
    int result = __stdio_common_vsnwprintf_s(PRINTF_OPTIONS, buffer, count, max_count, format, locale, arguments);
    return result < 0 ? -1 : result;
}

// scanf and fscanf: from stdin, or from a stream. The _s ones are
// bounds-checked (SCANF_SECURE): each %s, %c or %[ takes its buffer's size
// after the buffer.

LEGACY_STDIO int fscanf(FILE *stream, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fscanf_l(FILE *stream, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int fscanf_s(FILE *stream, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fscanf_s_l(FILE *stream, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int scanf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _scanf_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int scanf_s(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _scanf_s_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vfscanf(FILE *stream, const char *format, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfscanf_l(FILE *stream, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int vfscanf_s(FILE *stream, const char *format, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfscanf_s_l(FILE *stream, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, locale, arguments);
}

LEGACY_STDIO int vscanf(const char *format, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, 0, arguments);
}

LEGACY_STDIO int _vscanf_l(const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, locale, arguments);
}

LEGACY_STDIO int vscanf_s(const char *format, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, 0, arguments);
}

LEGACY_STDIO int _vscanf_s_l(const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, locale, arguments);
}

// wscanf and fwscanf: UTF-16 formats.

LEGACY_STDIO int fwscanf(FILE *stream, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fwscanf_l(FILE *stream, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int fwscanf_s(FILE *stream, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _fwscanf_s_l(FILE *stream, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vfwscanf(FILE *stream, const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfwscanf_l(FILE *stream, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS, stream, format, locale, arguments);
}

LEGACY_STDIO int vfwscanf_s(FILE *stream, const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, 0, arguments);
}

LEGACY_STDIO int _vfwscanf_s_l(FILE *stream, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, stream, format, locale, arguments);
}

LEGACY_STDIO int vwscanf(const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, 0, arguments);
}

LEGACY_STDIO int _vwscanf_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, locale, arguments);
}

LEGACY_STDIO int vwscanf_s(const wchar_t *format, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, 0, arguments);
}

LEGACY_STDIO int _vwscanf_s_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, locale, arguments);
}

LEGACY_STDIO int wscanf(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _wscanf_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS, __acrt_iob_func(0), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int wscanf_s(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _wscanf_s_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vfwscanf(SCANF_OPTIONS | SCANF_SECURE, __acrt_iob_func(0), format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

// From a string. sscanf, given no length, passes (size_t)-1.

LEGACY_STDIO int _snscanf(const char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _snscanf_l(const char *buffer, size_t count, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _snscanf_s(const char *buffer, size_t count, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _snscanf_s_l(const char *buffer, size_t count, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int sscanf(const char *buffer, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _sscanf_l(const char *buffer, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int sscanf_s(const char *buffer, const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _sscanf_s_l(const char *buffer, const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vsscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int vsscanf(const char *buffer, const char *format, va_list arguments) {
    return __stdio_common_vsscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, 0, arguments);
}

LEGACY_STDIO int _vsscanf_l(const char *buffer, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vsscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, locale, arguments);
}

LEGACY_STDIO int vsscanf_s(const char *buffer, const char *format, va_list arguments) {
    return __stdio_common_vsscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, 0, arguments);
}

LEGACY_STDIO int _vsscanf_s_l(const char *buffer, const char *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vsscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, locale, arguments);
}

// From a UTF-16 string.

LEGACY_STDIO int _snwscanf(const wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _snwscanf_l(const wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _snwscanf_s(const wchar_t *buffer, size_t count, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, count, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _snwscanf_s_l(const wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, count, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int swscanf(const wchar_t *buffer, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _swscanf_l(const wchar_t *buffer, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int swscanf_s(const wchar_t *buffer, const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _swscanf_s_l(const wchar_t *buffer, const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vsnwscanf_l(const wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                              va_list arguments) {
    return __stdio_common_vswscanf(SCANF_OPTIONS, buffer, count, format, locale, arguments);
}

LEGACY_STDIO int _vsnwscanf_s_l(const wchar_t *buffer, size_t count, const wchar_t *format, _locale_t locale,
                                va_list arguments) {
    return __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, count, format, locale, arguments);
}

LEGACY_STDIO int vswscanf(const wchar_t *buffer, const wchar_t *format, va_list arguments) {
    return __stdio_common_vswscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, 0, arguments);
}

LEGACY_STDIO int _vswscanf_l(const wchar_t *buffer, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vswscanf(SCANF_OPTIONS, buffer, (size_t)-1, format, locale, arguments);
}

LEGACY_STDIO int vswscanf_s(const wchar_t *buffer, const wchar_t *format, va_list arguments) {
    return __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, 0, arguments);
}

LEGACY_STDIO int _vswscanf_s_l(const wchar_t *buffer, const wchar_t *format, _locale_t locale, va_list arguments) {
    return __stdio_common_vswscanf(SCANF_OPTIONS | SCANF_SECURE, buffer, (size_t)-1, format, locale, arguments);
}

// To the console, not stdout: cprintf and its kind.

LEGACY_STDIO int _cprintf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcprintf(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int cprintf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcprintf(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cprintf_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcprintf(PRINTF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcprintf(const char *format, va_list arguments) {
    return __conio_common_vcprintf(PRINTF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcprintf_l(const char *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcprintf(PRINTF_OPTIONS, format, locale, arguments);
}

// The same with positional arguments.

LEGACY_STDIO int _cprintf_p(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcprintf_p(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cprintf_p_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcprintf_p(PRINTF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcprintf_p(const char *format, va_list arguments) {
    return __conio_common_vcprintf_p(PRINTF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcprintf_p_l(const char *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcprintf_p(PRINTF_OPTIONS, format, locale, arguments);
}

// The same, bounds-checked.

LEGACY_STDIO int _cprintf_s(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcprintf_s(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cprintf_s_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcprintf_s(PRINTF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcprintf_s(const char *format, va_list arguments) {
    return __conio_common_vcprintf_s(PRINTF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcprintf_s_l(const char *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcprintf_s(PRINTF_OPTIONS, format, locale, arguments);
}

// To the console: UTF-16 formats.

LEGACY_STDIO int _cwprintf(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcwprintf(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cwprintf_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcwprintf(PRINTF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcwprintf(const wchar_t *format, va_list arguments) {
    return __conio_common_vcwprintf(PRINTF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcwprintf_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcwprintf(PRINTF_OPTIONS, format, locale, arguments);
}

// The same with positional arguments.

LEGACY_STDIO int _cwprintf_p(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcwprintf_p(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cwprintf_p_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcwprintf_p(PRINTF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcwprintf_p(const wchar_t *format, va_list arguments) {
    return __conio_common_vcwprintf_p(PRINTF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcwprintf_p_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcwprintf_p(PRINTF_OPTIONS, format, locale, arguments);
}

// The same, bounds-checked.

LEGACY_STDIO int _cwprintf_s(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcwprintf_s(PRINTF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cwprintf_s_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcwprintf_s(PRINTF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcwprintf_s(const wchar_t *format, va_list arguments) {
    return __conio_common_vcwprintf_s(PRINTF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcwprintf_s_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcwprintf_s(PRINTF_OPTIONS, format, locale, arguments);
}

// From the console: cscanf and its kind.

LEGACY_STDIO int _cscanf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcscanf(SCANF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int cscanf(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcscanf(SCANF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cscanf_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcscanf(SCANF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cscanf_s(const char *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcscanf(SCANF_OPTIONS | SCANF_SECURE, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cscanf_s_l(const char *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcscanf(SCANF_OPTIONS | SCANF_SECURE, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcscanf(const char *format, va_list arguments) {
    return __conio_common_vcscanf(SCANF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcscanf_l(const char *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcscanf(SCANF_OPTIONS, format, locale, arguments);
}

LEGACY_STDIO int _vcscanf_s(const char *format, va_list arguments) {
    return __conio_common_vcscanf(SCANF_OPTIONS | SCANF_SECURE, format, 0, arguments);
}

LEGACY_STDIO int _vcscanf_s_l(const char *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcscanf(SCANF_OPTIONS | SCANF_SECURE, format, locale, arguments);
}

// From the console: UTF-16 formats.

LEGACY_STDIO int _cwscanf(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcwscanf(SCANF_OPTIONS, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cwscanf_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcwscanf(SCANF_OPTIONS, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cwscanf_s(const wchar_t *format, ...) {
    va_list arguments;
    __builtin_va_start(arguments, format);
    int result = __conio_common_vcwscanf(SCANF_OPTIONS | SCANF_SECURE, format, 0, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _cwscanf_s_l(const wchar_t *format, _locale_t locale, ...) {
    va_list arguments;
    __builtin_va_start(arguments, locale);
    int result = __conio_common_vcwscanf(SCANF_OPTIONS | SCANF_SECURE, format, locale, arguments);
    __builtin_va_end(arguments);
    return result;
}

LEGACY_STDIO int _vcwscanf(const wchar_t *format, va_list arguments) {
    return __conio_common_vcwscanf(SCANF_OPTIONS, format, 0, arguments);
}

LEGACY_STDIO int _vcwscanf_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcwscanf(SCANF_OPTIONS, format, locale, arguments);
}

LEGACY_STDIO int _vcwscanf_s(const wchar_t *format, va_list arguments) {
    return __conio_common_vcwscanf(SCANF_OPTIONS | SCANF_SECURE, format, 0, arguments);
}

LEGACY_STDIO int _vcwscanf_s_l(const wchar_t *format, _locale_t locale, va_list arguments) {
    return __conio_common_vcwscanf(SCANF_OPTIONS | SCANF_SECURE, format, locale, arguments);
}
