// windows.c: Rig's runtime on Windows, what a program needs besides its own
// objects and Windows' DLLs (spec 10.6): its start-up, with the printf and
// scanf families' options it sets and the C objects' initialisers it runs,
// the stack probe, floating point's mark, C's exit handlers and
// msvcrt.lib's other names. windows_stdio.c has the printf family,
// windows_wide.c what C that chooses a wide format's %s asks the linker
// for, windows_gs.c the stack protector (one object for each of its parts),
// and windows_tls.c thread-local storage, each in objects of its own.
//
// A C program built with Visual Studio gets these from its static
// libraries, msvcrt.lib and vcruntime.lib, which only Visual Studio
// installs and whose licence doesn't let Rig ship them. Rig programs linked
// with them until issue #125; now build.bat compiles these files into
// rig_runtime.lib, beside rig.exe, and rig links every program with it and
// the import libraries of the Universal C Runtime, ucrtbase.dll, and of
// kernel32.dll, which every Windows 10 and later has. So a user of rig
// needs nothing installed besides Rig, and a program imports those two DLLs
// alone: not VCRUNTIME140.dll, which only Visual Studio's redistributable
// installs (ucrtbase.dll exports memcpy, memset and the rest of what a
// program took from it).
//
// Compiled freestanding, with no header and no C runtime of its own
// (build.bat): this is the C runtime's static part. The functions it calls
// are declared here by hand, from Microsoft's documentation.

typedef unsigned long long size_t;
typedef unsigned short wchar_t;

// The Universal C Runtime's.
void _set_app_type(int type);
int _configure_narrow_argv(int mode);
int _configure_wide_argv(int mode);
int _initialize_narrow_environment(void);
int *__p___argc(void);
char ***__p___argv(void);
wchar_t ***__p___wargv(void);
void *malloc(size_t size);
void free(void *block);
_Noreturn void exit(int status);
_Noreturn void _exit(int status);
struct _EXCEPTION_POINTERS;
int _seh_filter_exe(unsigned long code, struct _EXCEPTION_POINTERS *pointers);
int _crt_atexit(void (*function)(void));
int _crt_at_quick_exit(void (*function)(void));
// Each calls the functions of an array of pointers, in order, from the one
// at `first` to the one before `last`, skipping the null ones; _initterm_e
// stops at the first that returns other than 0 and returns that.
typedef int (*Fallible_Initialiser)(void);
typedef void (*Initialiser)(void);
int _initterm_e(const Fallible_Initialiser *first, const Fallible_Initialiser *last);
void _initterm(const Initialiser *first, const Initialiser *last);

// windows_gs.c's: sets the stack protector's cookie when Windows' loader
// hasn't.
void __security_init_cookie(void);

// kernel32's.
int WideCharToMultiByte(unsigned code_page, unsigned long flags, const wchar_t *wide, int wide_count, char *bytes,
                        int byte_count, const char *default_char, int *used_default);

// The program's main, Rig's own (spec 10.4): its prologue saves the
// arguments it is given as __command_line_arguments, through Preload's
// __save_command_line. It takes no environment.
int main(int argc, char **argv);

// _set_app_type's _crt_console_app, and _configure_*_argv's
// _crt_argv_unexpanded_arguments: the arguments split from the command
// line as given, no wildcard expanded, as a program built with Visual
// Studio has them by default.
#define CONSOLE_APP 1
#define UNEXPANDED_ARGUMENTS 1
// WideCharToMultiByte's code page for UTF-8.
#define CP_UTF8 65001
// __fastfail's code when the C runtime can't be started:
// FAST_FAIL_FATAL_APP_EXIT, as msvcrt.lib's start-up ends the program.
#define FAST_FAIL_FATAL_APP_EXIT 7

// main's arguments in UTF-8, and their count in *count: the C runtime's
// wide arguments, converted. Null when they can't be had, *count then
// unchanged.
//
// The C runtime's argv isn't UTF-8: it converts the command line, which
// Windows keeps in UTF-16, to the ANSI code page, so Wörld's ö is one byte
// (F6 in code page 1252) and 日本 is ??, lost. Its wide arguments are
// split from the line in UTF-16 by the same rules (the rules rig's own
// os_arguments has, os_windows.cpp), not by shell32's CommandLineToArgvW,
// which would add a DLL and splits "a""b" otherwise. Each is converted
// with flags 0, so an unpaired surrogate, which no UTF-8 holds, becomes
// U+FFFD, the rest of its argument kept.
//
// The narrow argv was split from the line in the ANSI code page, so the
// two counts can differ: U+FF02, a fullwidth quote, is " in code page
// 1252. _configure_wide_argv sets the C runtime's __argc to the wide
// count, which is read; then __argc gets the narrow count back, so that C
// code that walks __argv up to __argc reads no null. __argv stays the
// narrow array, as a C program has it.
//
// The arguments are one block from the C runtime's heap: the pointers, a
// null after the last as C's argv has, then each argument's bytes and
// zero. Its size is reckoned in size_t, which no count of ints can wrap.
// It is never freed: the arguments are the program's for the whole run.
static char **utf8_arguments(int *count) {
    int narrow_count = *__p___argc();
    int configured = _configure_wide_argv(UNEXPANDED_ARGUMENTS) == 0;
    int wide_count = *__p___argc();
    *__p___argc() = narrow_count;
    wchar_t **wide = *__p___wargv();
    if (!configured || !wide || wide_count < 0) return 0;

    // Each argument's size in UTF-8, its zero counted (WideCharToMultiByte
    // given -1 for its length converts the wide zero too).
    size_t bytes = 0;
    for (int i = 0; i < wide_count; i++) {
        int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, 0, 0, 0, 0);
        if (size <= 0) return 0;
        bytes += (size_t)size;
    }
    char **argv = malloc(((size_t)wide_count + 1) * sizeof(char *) + bytes);
    if (!argv) return 0;
    // Each argument into the room left. A command line holds at most 32767
    // UTF-16 units, each at most 3 bytes of UTF-8, so the room fits an int.
    char *next = (char *)(argv + wide_count + 1);
    for (int i = 0; i < wide_count; i++) {
        int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, next, (int)bytes, 0, 0);
        if (size <= 0) {
            free(argv);
            return 0;
        }
        argv[i] = next;
        next += size;
        bytes -= (size_t)size;
    }
    argv[wide_count] = 0;
    *count = wide_count;
    return argv;
}

// The options the printf and scanf families start with in a C program
// (corecrt_stdio_config.h's _CRT_INTERNAL_PRINTF_* and
// _CRT_INTERNAL_SCANF_*, printf's without their PRINTF_), which Visual
// Studio's start-up code (msvcrt.lib's) sets: a %s in a wide format,
// wprintf's or swscanf's, is a UTF-16 string, as Microsoft's C has always
// read it, and %.0f of 2.5 is 2, rounded to even as C says. The bits a
// function of the family ORs in for itself are windows_stdio.c's.
#define LEGACY_WIDE_SPECIFIERS 4ull        // printf's: a wide format's %s is a wide string
#define STANDARD_ROUNDING 32ull            // printf's: %f and %e round to even
#define SCANF_LEGACY_WIDE_SPECIFIERS 2ull  // scanf's: a wide format's %s is a wide string

// Where the options are, as the Windows SDK's headers have them: each
// function gives the address of a word of its own, which starts at 0. The
// printf and scanf families (windows_stdio.c) read the options through
// these at each call, and C code compiled with the SDK's headers reads and
// changes them through them too, so all share one set.
//
// Such C defines these two itself, as the SDK's headers declare them,
// __declspec(noinline) __inline: each a COMDAT of selection "any" in its
// object, whose storage, outside the COMDAT, is the object's own as clang
// compiles it (cl.exe makes the storage a common symbol instead, which the
// linker merges by name with every other cl.exe object's, which changes
// nothing here). These are declared the same, so that the linker keeps one
// copy of each name, the first it finds, and drops the rest: the whole
// program, the runtime and every such object, then uses that copy's
// storage, which starts at 0 whichever it is. So the start-up sets the
// defaults through the functions, never into a word of its own. noinline
// keeps them called: inlined into the start-up, a function would set this
// file's word, which the copy the linker kept may not read.
// __attribute__((used)) has clang emit each whatever calls it here, as an
// __inline function is otherwise emitted only where it is called and not
// inlined.
//
// Here, beside the start-up, which every program links, rather than in
// windows_stdio.c: the start-up's call would otherwise take
// windows_stdio.c's object, and its 219 functions, into every program.
__declspec(noinline) __inline __attribute__((used)) unsigned long long *__local_stdio_printf_options(void) {
    static unsigned long long storage;
    return &storage;
}

__declspec(noinline) __inline __attribute__((used)) unsigned long long *__local_stdio_scanf_options(void) {
    static unsigned long long storage;
    return &storage;
}

// The initialisers and destructors of the program's C objects. An object
// has a function run before main by putting a pointer to it in a section
// whose name says when: .CRT$XI and more letters for one that returns an
// int, 0 when all is well, and .CRT$XC and more for one that returns
// nothing. clang puts a function marked __attribute__((constructor)) in
// .CRT$XCU, as cl.exe and clang do the function that runs a C++ file's
// constructors, and a constructor with a priority in a section that sorts
// earlier (.CRT$XCA00101 for 101). A function marked
// __attribute__((destructor)), to run as the program exits, goes in
// .CRT$XTX, or .CRT$XTA00101 and its kind.
//
// The linker sorts the parts of a section by the name after its '$', and
// keeps those of one name in the objects' order, so the null pointers
// here, in parts that sort before and after every other of their kind,
// bound three arrays, as __xi_a and __xi_z, __xc_a and __xc_z do in Visual
// Studio's start-up. What is between two parts is zeros, more null
// pointers, which are skipped. The start-up reads only what is between its
// own six, which are static, so that a C object that brings markers of
// those names itself still links. Read-only, as compilers make the
// sections; lld-link makes one section of all the parts, a writable one's
// too.
#pragma section(".CRT$XIA", read)
#pragma section(".CRT$XIZ", read)
#pragma section(".CRT$XCA", read)
#pragma section(".CRT$XCZ", read)
#pragma section(".CRT$XTA", read)
#pragma section(".CRT$XTZ", read)
__declspec(allocate(".CRT$XIA")) static const Fallible_Initialiser fallible_initialisers_start = 0;
__declspec(allocate(".CRT$XIZ")) static const Fallible_Initialiser fallible_initialisers_end = 0;
__declspec(allocate(".CRT$XCA")) static const Initialiser initialisers_start = 0;
__declspec(allocate(".CRT$XCZ")) static const Initialiser initialisers_end = 0;
__declspec(allocate(".CRT$XTA")) static const Initialiser destructors_start = 0;
__declspec(allocate(".CRT$XTZ")) static const Initialiser destructors_end = 0;

// The program's status when an initialiser of .CRT$XI* fails, as Visual
// Studio's start-up gives it.
#define INITIALISER_FAILED 255

// Runs the destructors, the last first, as glibc does: of two in one file
// the later, and one with a priority, whose section sorts earlier, after
// those without. The start-up registers it as the first exit handler,
// before any initialiser runs, so it is the last to run, after every
// handler the program registered, and before C's streams are flushed.
static void run_destructors(void) {
    const Initialiser *first = &destructors_start;
    const Initialiser *next = &destructors_end;
    // Assembly that does nothing, but that may have changed the two for all
    // the compiler knows: it could otherwise take each for the one null
    // pointer it is declared as, with nothing beside it to read.
    __asm__("" : "+r"(first), "+r"(next));
    while (next != first) {
        next--;
        if (*next) (*next)();
    }
}

// The program's entry point, which the linker is told to start it at
// (/ENTRY:mainCRTStartup, link.cpp). It starts the C runtime as Visual
// Studio's start-up does for a console program, in this order: first the
// stack protector's cookie (windows_gs.c), when Windows' loader hasn't set
// it, before any function that checks it is called (the start-up itself
// checks none, compiled without the protector as the whole runtime is,
// build.bat, so its frame holds no copy the change would smash); the
// printf and scanf families' options, set to a C program's defaults; the
// app type, which says where the C runtime's own error messages go; the
// narrow argv, which C code reads as __argv; and the narrow environment,
// which getenv reads (main gets none: Rig's main takes no envp, and Basic
// reads the environment wide, through GetEnvironmentVariableW). The narrow
// argv failing (memory) ends the program at once, as there; so does the
// narrow environment failing, which is Rig's own choice: Visual Studio's
// start-up ignores that result and goes on without it. Then the exit
// handler that runs the C objects' destructors (run_destructors), Rig's
// own choice too, as on Linux: Visual Studio's start-up runs none in a
// program that uses the C runtime's DLL. Failing to register it (memory)
// ends the program at once as well. Then the C objects' initialisers,
// first those that can fail (.CRT$XI*), then the rest (.CRT$XC*): after
// all of the above, so that they may use the whole of C's library, and so
// that what one changes, the printf options say (windows_wide.c), stays
// changed. One that fails ends the program at once with status 255, no
// exit handler run, as there. Then main, with the arguments in UTF-8 when
// they can be had, and the narrow ones as given when they can't; and exit
// with main's result, which runs the exit handlers, then the C objects'
// destructors, and flushes C's streams. A program's own procedure named
// mainCRTStartup is the program's alone (tests/run/own_start_names): Rig's
// procedures aren't visible to the linker by their names.
//
// The initialisers, main and exit run inside the C runtime's exception
// filter, _seh_filter_exe, as there: a hardware exception, an access
// violation, an illegal instruction or a floating-point one, reaches the
// handler C's signal installed for SIGSEGV, SIGILL or SIGFPE only through
// it. The filter calls that handler and has the program go on where the
// exception was; with none installed it lets the exception pass, and the
// program dies of it as it would without the filter. When the filter has
// the exception handled here instead, the program ends at once, the
// exception's code its exit status, as there.
void mainCRTStartup(void) {
    __security_init_cookie();
    // OR'd in, as Visual Studio's start-up does, through the functions:
    // whichever copy of each the linker kept, this file's or a C object's,
    // its word starts at 0.
    *__local_stdio_printf_options() |= LEGACY_WIDE_SPECIFIERS | STANDARD_ROUNDING;
    *__local_stdio_scanf_options() |= SCANF_LEGACY_WIDE_SPECIFIERS;
    _set_app_type(CONSOLE_APP);
    if (_configure_narrow_argv(UNEXPANDED_ARGUMENTS) != 0) __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    if (_initialize_narrow_environment() != 0) __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    int argc;
    char **argv = utf8_arguments(&argc);
    if (!argv) {
        argc = *__p___argc();
        argv = *__p___argv();
    }
    if (_crt_atexit(run_destructors) != 0) __fastfail(FAST_FAIL_FATAL_APP_EXIT);
    __try {
        if (_initterm_e(&fallible_initialisers_start, &fallible_initialisers_end) != 0) _exit(INITIALISER_FAILED);
        _initterm(&initialisers_start, &initialisers_end);
        exit(main(argc, argv));
    } __except (_seh_filter_exe(_exception_code(), _exception_info())) {
        _exit((int)_exception_code());
    }
}

// The mark of floating point. Microsoft's C compiler, and LLVM targeting
// Windows, make every object that uses floating point refer to _fltused,
// so that a C runtime once linked its floating-point support only into
// programs that need it. Nothing reads it; it only has to be defined, with
// the value msvcrt.lib's fltused.obj gives it.
int _fltused = 0x9875;

// The stack probe. Windows commits a thread's stack a page at a time, as
// each guard page below the committed part is touched, so a function
// whose frame is bigger than a page (4096 bytes) must touch its pages in
// order, from the top down, before it uses them; LLVM calls __chkstk to do
// it at the start of every such function (llvm_backend.cpp), with the
// frame's size in rax. It touches each page from the caller's stack
// pointer, above its own return address and the two registers it saves, down
// to that pointer less rax, and changes nothing but the flags: rax, which
// the caller then subtracts from rsp itself, and rcx come back as they
// went in. The .seh_ directives give it unwind information, so a debugger
// or an exception walking the stack through it finds the caller.
__asm__(".text\n"
        ".globl __chkstk\n"
        ".def __chkstk; .scl 2; .type 32; .endef\n"
        ".seh_proc __chkstk\n"
        "__chkstk:\n"
        "    pushq %rcx\n"
        "    .seh_pushreg %rcx\n"
        "    pushq %rax\n"
        "    .seh_pushreg %rax\n"
        "    .seh_endprologue\n"
        // rcx: the caller's stack pointer, above the return address and the
        // two registers pushed here.
        "    leaq 24(%rsp), %rcx\n"
        "    cmpq $0x1000, %rax\n"
        "    jb 2f\n"
        // A page at a time: the first when a page or more is left, each
        // after it while more than a page is.
        "1:  subq $0x1000, %rcx\n"
        "    testq %rcx, (%rcx)\n"
        "    subq $0x1000, %rax\n"
        "    cmpq $0x1000, %rax\n"
        "    ja 1b\n"
        // What is left, at most a page, reaches the frame's lowest byte.
        "2:  subq %rax, %rcx\n"
        "    testq %rcx, (%rcx)\n"
        "    popq %rax\n"
        "    popq %rcx\n"
        "    retq\n"
        ".seh_endproc\n");

// C's exit handlers. The Universal C Runtime keeps the program's tables of
// them and runs them, the last registered first: atexit's when the program
// exits (main returning included), at_quick_exit's on quick_exit. It
// exports them under its own names, which Visual Studio's start-up wraps
// as these.
int atexit(void (*function)(void)) {
    return _crt_atexit(function);
}

int at_quick_exit(void (*function)(void)) {
    return _crt_at_quick_exit(function);
}

// Microsoft's older atexit, whose handler returns an int, which is
// ignored: the handler given back when it is registered, null when it
// can't be. Registered as atexit's, which is called the same way on x64.
typedef int (*_onexit_t)(void);

_onexit_t _onexit(_onexit_t function) {
    return _crt_atexit((void (*)(void))function) == 0 ? function : 0;
}

// msvcrt.lib's aliases: names a C program has always had for functions
// the Universal C Runtime exports under others, _stat for _stat32 and its
// kind. Each is a weak name for its target, which the linker takes when
// nothing defines the name itself. ucrtbase.dll exports _mbsdup itself, so
// that one is never taken, its export linked instead, as with msvcrt.lib:
// it is kept as msvcrt.lib has it. The directive goes into this object,
// which every program links, mainCRTStartup being its entry point. (The
// time functions' C names, time for _time64 and the like, are the
// compiler's own: ir.cpp's ir_windows_c_name.)
#pragma comment(linker, "/alternatename:_findfirst=_findfirst32")
#pragma comment(linker, "/alternatename:_findfirsti64=_findfirst32i64")
#pragma comment(linker, "/alternatename:_findnext=_findnext32")
#pragma comment(linker, "/alternatename:_findnexti64=_findnext32i64")
#pragma comment(linker, "/alternatename:_fstat=_fstat32")
#pragma comment(linker, "/alternatename:_fstati64=_fstat32i64")
#pragma comment(linker, "/alternatename:_getdcwd_nolock=_getdcwd")
#pragma comment(linker, "/alternatename:_mbscat=strcat")
#pragma comment(linker, "/alternatename:_mbscpy=strcpy")
#pragma comment(linker, "/alternatename:_mbsdup=_strdup")
#pragma comment(linker, "/alternatename:_stat=_stat32")
#pragma comment(linker, "/alternatename:_stati64=_stat32i64")
#pragma comment(linker, "/alternatename:_strcmpi=_stricmp")
#pragma comment(linker, "/alternatename:_wfindfirst=_wfindfirst32")
#pragma comment(linker, "/alternatename:_wfindfirsti64=_wfindfirst32i64")
#pragma comment(linker, "/alternatename:_wfindnext=_wfindnext32")
#pragma comment(linker, "/alternatename:_wfindnexti64=_wfindnext32i64")
#pragma comment(linker, "/alternatename:_wgetdcwd_nolock=_wgetdcwd")
#pragma comment(linker, "/alternatename:_wstat=_wstat32")
#pragma comment(linker, "/alternatename:_wstati64=_wstat32i64")
