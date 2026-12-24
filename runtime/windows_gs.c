// windows_gs.c: the stack protector of Rig's runtime on Windows (spec
// 10.6), what C compiled with /GS needs to link and run.
//
// /GS is Visual Studio's stack protector, on by default in cl.exe and in
// clang-cl, which compiles C as cl.exe does (clang's own driver turns it on
// with -fstack-protector-strong). A function it protects keeps a copy of
// __security_cookie in its frame: in cl.exe, one with a buffer there (an
// array of more than two elements, and more than 4 bytes, that aren't
// pointers, a struct of more than 8 bytes holding no pointer, _alloca's
// memory, or a struct holding a buffer); in clang-cl, as
// -fstack-protector-strong, one with any array, or a local whose address
// is taken. The function XORs the copy with its stack pointer, or with its
// frame pointer when it has one, keeps it below its return address, and
// before it returns calls __security_check_cookie with the copy XORed
// back: an overrun of the array that reached the return address changed
// the copy on its way, and the program ends at once rather than return to
// where the overrun pointed. cl.exe also names __GSHandlerCheck as the
// language handler of each such function, __GSHandlerCheck_SEH for one
// with a __try, so that the cookie is checked before an exception that
// passes the frame runs anything of it, and calls
// __report_rangecheckfailure when an index it checks is outside its array.
// A program built with Visual Studio has these from vcruntime.lib, which
// Rig doesn't link, and its start-up sets the cookie; ucrtbase.dll exports
// none of them.
//
// The file is compiled once for each of its parts (build.bat), the macro
// naming the part, each into an object of its own in rig_runtime.lib, as
// vcruntime.lib and msvcrt.lib keep them, so that a link takes only the
// parts no object of its own defines (spec 10.6):
//   - RIG_GS_COOKIE, __security_cookie;
//   - RIG_GS_LOAD_CONFIG, _load_config_used, the load configuration, which
//     names the cookie;
//   - RIG_GS_INIT, __security_init_cookie, which the start-up calls;
//   - RIG_GS_CHECK, __security_check_cookie;
//   - RIG_GS_HANDLERS, __GSHandlerCheck and __GSHandlerCheck_SEH;
//   - RIG_GS_RANGE, __report_rangecheckfailure.
// lld-link, as Visual Studio's linker does, takes _load_config_used from a
// library when no object defines it, and the load configuration names
// __security_cookie: so every image linked with rig_runtime.lib, a
// program or a DLL, has the runtime's load configuration and cookie, but
// an object's own takes the place of either. C that brings its own cookie
// and check, as C linked without Visual Studio's libraries often does,
// links beside the runtime, whose load configuration and
// __security_init_cookie then set its cookie. None of the parts names
// main, the start-up's (windows.c), so a DLL linked with rig_runtime.lib
// and no start-up takes them too.
//
// Compiled without the stack protector, as the whole runtime is
// (build.bat): __security_init_cookie changes the cookie under the live
// frames of its callers, so none of them may hold a copy of it, the
// start-up included. And, as windows.c but unlike the rest of the runtime,
// with unwind information for each function: an unwind that starts under a
// handler, as __C_specific_handler's does, goes through the handler's
// frame, and a debugger walks the stack through it to the frame whose
// cookie failed its check.

typedef unsigned long long u64;

// Visual Studio's default cookie, the value the cookie has until it is
// set, which the loader and __security_init_cookie look for.
#define DEFAULT_COOKIE 0x00002B992DDFA232ull

#if defined(RIG_GS_COOKIE)

// The cookie. Windows' loader sets it when it loads the program, or a DLL,
// through the load configuration, and __security_init_cookie when the
// loader didn't.
u64 __security_cookie = DEFAULT_COOKIE;

#elif defined(RIG_GS_LOAD_CONFIG)

// The load configuration (winnt.h's IMAGE_LOAD_CONFIG_DIRECTORY64, up to
// SEHandlerCount, 112 bytes): the linker makes _load_config_used the
// image's, and Windows' loader then gives the cookie SecurityCookie points
// at a value of its own as it loads the program, or a DLL, when it is
// still the default, before any of its code runs: a TLS callback's, and a
// DLL's, which has no start-up to call __security_init_cookie. Only Size
// and SecurityCookie are given; 0 is every other field's default.
typedef struct {
    unsigned Size;
    unsigned TimeDateStamp;
    unsigned short MajorVersion;
    unsigned short MinorVersion;
    unsigned GlobalFlagsClear;
    unsigned GlobalFlagsSet;
    unsigned CriticalSectionDefaultTimeout;
    u64 DeCommitFreeBlockThreshold;
    u64 DeCommitTotalFreeThreshold;
    u64 LockPrefixTable;
    u64 MaximumAllocationSize;
    u64 VirtualMemoryThreshold;
    u64 ProcessAffinityMask;
    unsigned ProcessHeapFlags;
    unsigned short CSDVersion;
    unsigned short DependentLoadFlags;
    u64 EditList;
    u64 *SecurityCookie;
    u64 SEHandlerTable;
    u64 SEHandlerCount;
} Load_Config;

_Static_assert(sizeof(Load_Config) == 112, "IMAGE_LOAD_CONFIG_DIRECTORY64 up to SEHandlerCount is 112 bytes");

extern u64 __security_cookie;

const Load_Config _load_config_used = {
    .Size = sizeof(Load_Config),
    .SecurityCookie = &__security_cookie,
};

#elif defined(RIG_GS_INIT)

extern u64 __security_cookie;

// kernel32's. A FILETIME is two 32-bit halves, the low one first, so it is
// read as one 64-bit number.
void GetSystemTimeAsFileTime(u64 *time);
unsigned long GetCurrentThreadId(void);
unsigned long GetCurrentProcessId(void);
u64 GetTickCount64(void);
int QueryPerformanceCounter(long long *count);

// Sets the cookie, as Visual Studio's start-up does, when it is still the
// default: from what differs between two runs, the time, the thread's and
// the process's ids, the tick count, the performance counter and where the
// stack is, kept to 48 bits, its top two bytes zeros, as Visual Studio
// keeps it against overruns by C strings, which end at their first zero,
// and moved off the default should it come out as it. A cookie that is set
// already, by Windows' loader, an earlier call or an object that defines
// its own, is kept: a frame below this one may hold a copy of it.
void __security_init_cookie(void) {
    if (__security_cookie != DEFAULT_COOKIE) return;
    u64 time = 0;
    GetSystemTimeAsFileTime(&time);
    u64 cookie = time;
    cookie ^= GetCurrentThreadId();
    cookie ^= GetCurrentProcessId();
    cookie ^= GetTickCount64() << 56;
    cookie ^= GetTickCount64();
    long long counter = 0;
    QueryPerformanceCounter(&counter);
    cookie ^= ((u64)(unsigned)counter << 32) ^ (u64)counter;
    cookie ^= (u64)&cookie;
    cookie &= 0x0000FFFFFFFFFFFFull;
    if (cookie == DEFAULT_COOKIE) cookie++;
    __security_cookie = cookie;
}

#elif defined(RIG_GS_CHECK)

// The check, called with the frame's copy of the cookie, XORed back, in
// rcx: it returns when that is the cookie, all 64 bits of it, and
// otherwise ends the program at once,
// __fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE), which is int 0x29 with
// the code, 2, in ecx: the program's status is then
// STATUS_STACK_BUFFER_OVERRUN (0xC0000409), and no exception filter,
// vectored handler or __except of its own sees it. In assembly, as
// __chkstk is (windows.c), since it changes nothing but the flags: cl.exe
// calls it after it has put the function's result in rax, or xmm0, and
// returns right after, so a register C may use, rax included, must come
// back as it went in. The .seh_ directives give it unwind information, so
// a debugger walking the stack through it finds its caller.
__asm__(".text\n"
        ".globl __security_check_cookie\n"
        ".def __security_check_cookie; .scl 2; .type 32; .endef\n"
        ".seh_proc __security_check_cookie\n"
        "__security_check_cookie:\n"
        "    .seh_endprologue\n"
        "    cmpq __security_cookie(%rip), %rcx\n"
        "    jne 1f\n"
        "    retq\n"
        "1:  movl $2, %ecx\n"
        "    int $0x29\n"
        ".seh_endproc\n");

#elif defined(RIG_GS_HANDLERS)

void __security_check_cookie(u64 cookie);

// What an exception's handlers are given (winnt.h's EXCEPTION_RECORD, of
// which only the start is read): the exception's code, and flags that say
// whether it is being dispatched, its handlers searched, or unwound, its
// frames left.
typedef struct {
    unsigned long ExceptionCode;
    unsigned long ExceptionFlags;
} Exception_Record;

// A function's entry in the image's exception directory (.pdata): where
// its code starts and ends, and where its unwind information is, each
// from the image's base.
typedef struct {
    unsigned begin, end, unwind;
} Function_Entry;

// What Windows gives a language handler about the frame it handles
// (winnt.h's DISPATCHER_CONTEXT, of which only the start is read): where
// control is in the function (ControlPc: the faulting instruction in the
// frame where the exception happened, and in each frame above it the
// return address of the call the exception came through), the image it
// is in, its entry, the frame, and the data its unwind information has
// after the handler's address, HandlerData.
typedef struct {
    u64 ControlPc;
    u64 ImageBase;
    Function_Entry *FunctionEntry;
    u64 EstablisherFrame;
    u64 TargetIp;
    void *ContextRecord;
    void *LanguageHandler;
    void *HandlerData;
} Dispatcher_Context;

// ucrtbase.dll's: the language handler of a function with a __try, which
// finds the __except whose scope holds where control is in the frame
// (ControlPc) and runs its filter, and its __finally blocks as the
// exception unwinds.
int __C_specific_handler(void *record, void *frame, void *context, Dispatcher_Context *dc);

// What a language handler returns to have the search go on to the next
// frame (winnt.h's ExceptionContinueSearch).
#define EXCEPTION_CONTINUE_SEARCH 1
// ExceptionFlags while an exception unwinds: EXCEPTION_UNWINDING,
// EXCEPTION_EXIT_UNWIND, EXCEPTION_TARGET_UNWIND and
// EXCEPTION_COLLIDED_UNWIND. None of them while it is dispatched.
#define EXCEPTION_UNWIND 0x66
// The low bits of the first word of the cookie's data, which the rest of
// the word, the cookie's offset, has clear: the __try's handler is called
// while the exception is dispatched (EHANDLER) or while it unwinds
// (UHANDLER), and the frame is aligned (ALIGNED), two more words giving
// how.
#define GS_EHANDLER 1u
#define GS_UHANDLER 2u
#define GS_ALIGNED 4u

// Checks the cookie of `frame`, the frame of the function `dc` is about,
// with the cookie's data `data`, and ends the program when the frame's
// copy isn't the cookie. The first word, its low three bits aside, is
// where the copy is: its offset from the frame, or, with GS_ALIGNED, from
// (frame + data[1]) & -data[2]. The three words are signed, as Visual
// Studio's handler reads them (each a LONG), so the copy may be below the
// aligned base. The copy was XORed with the frame, plus, when the
// function's unwind information names a frame register, that register's
// offset from the frame: the information's fourth byte, the register in
// its low half and the offset, in units of 16, in its high half. cl.exe's
// three shapes:
//   - a plain frame: rsp is fixed after the prologue and is the frame, and
//     the copy is cookie ^ rsp, at rsp + offset;
//   - one with a frame pointer, as a function that calls _alloca has: the
//     frame is rbp less the register's offset, and the copy, at frame +
//     offset, is cookie ^ rbp;
//   - one with a local aligned past 16 bytes: rbp, which the unwind
//     information doesn't name, is (rsp + data[1]) & -data[2], and the
//     copy, at rbp + offset, is cookie ^ rsp, the frame.
static void gs_check(void *frame, Dispatcher_Context *dc, const unsigned *data) {
    const unsigned char *base = frame;
    if (data[0] & GS_ALIGNED) base = (const unsigned char *)(((u64)frame + (int)data[1]) & -(u64)(int)data[2]);
    const unsigned char *unwind = (const unsigned char *)(dc->ImageBase + dc->FunctionEntry->unwind);
    u64 key = (u64)frame;
    if (unwind[3] & 0x0F) key += (u64)(unwind[3] >> 4) * 16;
    __security_check_cookie(*(const u64 *)(base + (int)(data[0] & ~7u)) ^ key);
}

// The language handler cl.exe names for a function with a cookie and no
// __try: it checks the cookie as an exception passes the frame, both
// while the exception is dispatched and while it unwinds, and has the
// search go on. Its data is the cookie's.
int __GSHandlerCheck(void *record, void *frame, void *context, Dispatcher_Context *dc) {
    (void)record;
    (void)context;
    gs_check(frame, dc, dc->HandlerData);
    return EXCEPTION_CONTINUE_SEARCH;
}

// The language handler cl.exe names for a function with a cookie and a
// __try. Its data is __C_specific_handler's scope table, a count and then
// four words a scope, and after it the cookie's. It checks the cookie,
// then has __C_specific_handler find the __except, or run the __finally
// blocks, when the cookie's data asks for it at this stage: GS_EHANDLER
// while the exception is dispatched, GS_UHANDLER while it unwinds. When a
// filter says to handle the exception, __C_specific_handler unwinds the
// stack to its __except from where it is, through this handler's frame
// when the call left it there: so this file's functions have unwind
// information (build.bat), whatever the call is compiled as.
int __GSHandlerCheck_SEH(void *record, void *frame, void *context, Dispatcher_Context *dc) {
    const unsigned *scopes = dc->HandlerData;
    const unsigned *data = scopes + 1 + scopes[0] * 4;
    gs_check(frame, dc, data);
    unsigned stage =
        (((const Exception_Record *)record)->ExceptionFlags & EXCEPTION_UNWIND) ? GS_UHANDLER : GS_EHANDLER;
    if (data[0] & stage) return __C_specific_handler(record, frame, context, dc);
    return EXCEPTION_CONTINUE_SEARCH;
}

#elif defined(RIG_GS_RANGE)

// __fastfail's code for a failed range check, which ends the program as a
// smashed cookie does, with the same status.
#define FAST_FAIL_RANGE_CHECK_FAILURE 8

// What cl.exe calls when an index it checks against its array is outside
// it: the program ends at once, as when a cookie is smashed.
_Noreturn void __report_rangecheckfailure(void) {
    __fastfail(FAST_FAIL_RANGE_CHECK_FAILURE);
}

#else
#error "windows_gs.c is compiled once for each part, with RIG_GS_COOKIE, RIG_GS_INIT... (build.bat)"
#endif
