// windows_wide.c: what C that chooses how a wide format reads %s asks the
// linker for, part of Rig's runtime on Windows (spec 10.6).
//
// In a wide format, wprintf's or swscanf's, %s, %c and %[ are wide text to
// Microsoft's C, and narrow text to ISO C, which writes wide text as %ls.
// Which of the two is an option the whole program shares, wide text by
// default, which the start-up sets (windows.c). C compiled against the
// Windows SDK's headers chooses with a macro, _CRT_STDIO_ISO_WIDE_SPECIFIERS
// or _CRT_STDIO_LEGACY_WIDE_SPECIFIERS, for which the headers have the
// linker look for a symbol that names a library of Visual Studio's:
// __PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib, or the same with
// legacy. So the file is compiled once for each (build.bat), with
// RIG_WIDE_ISO or RIG_WIDE_LEGACY, into an object of its own in
// rig_runtime.lib, which defines that symbol, and which a program takes
// only when its C asks for it.
//
// The choice is the program's, so two C objects can't make both: each
// object tells the linker its value of _CRT_STDIO_ISO_WIDE_SPECIFIERS, as
// Visual Studio's two libraries do, and the linker stops at a mismatch.

#if defined(RIG_WIDE_ISO)

#pragma comment(linker, "/failifmismatch:_CRT_STDIO_ISO_WIDE_SPECIFIERS=1")
const char iso_wide_specifiers __asm__("__PLEASE_LINK_WITH_iso_stdio_wide_specifiers.lib") = 0;

// The options' bits by which a wide format's %s is wide text, printf's and
// scanf's, and the functions that say where the options are, all as in
// windows.c.
#define LEGACY_WIDE_SPECIFIERS 4ull
#define SCANF_LEGACY_WIDE_SPECIFIERS 2ull
unsigned long long *__local_stdio_printf_options(void);
unsigned long long *__local_stdio_scanf_options(void);

// Clears the two bits. An initialiser, which the start-up runs after it
// has set them and before main: .CRT$XIC, where Visual Studio's library has
// its own, comes before the sections other C puts initialisers in, so a
// constructor that prints does so the ISO way too.
static int use_iso_wide_specifiers(void) {
    *__local_stdio_printf_options() &= ~LEGACY_WIDE_SPECIFIERS;
    *__local_stdio_scanf_options() &= ~SCANF_LEGACY_WIDE_SPECIFIERS;
    return 0;
}

#pragma section(".CRT$XIC", read)
__declspec(allocate(".CRT$XIC")) __attribute__((used)) static int (*const initialiser)(void) = use_iso_wide_specifiers;

#elif defined(RIG_WIDE_LEGACY)

// The symbol alone: the start-up has set the two bits already.
#pragma comment(linker, "/failifmismatch:_CRT_STDIO_ISO_WIDE_SPECIFIERS=0")
const char legacy_wide_specifiers __asm__("__PLEASE_LINK_WITH_legacy_stdio_wide_specifiers.lib") = 0;

#else
#error "windows_wide.c is compiled twice, with RIG_WIDE_ISO and with RIG_WIDE_LEGACY (build.bat)"
#endif
