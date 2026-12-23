// guarded.c: the C of tests/libraries/stack_protector_thread_locals'
// library, built by the runner both ways with the stack protector (the
// stack-protector word of its libraries line: -fstack-protector-strong,
// what clang-cl's /GS turns on), and with thread-local
// variables. On Windows the protector's cookie and check, and the
// thread-local storage, are Rig's runtime's, rig_runtime.lib's: the
// program's when it links this statically, the DLL's own when it is
// built as one. On Linux they are glibc's, on macOS libSystem's.
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang, so what it calls is declared here. A thread is started with
// kernel32.dll's CreateThread on Windows, and pthread_create on
// Linux and macOS (pthread_t is an unsigned long in glibc, and a pointer,
// passed the same, on macOS). RIG_TEST_EXPORT is
// __declspec(dllexport) for the Windows DLL and empty otherwise.

// Nothing the case prints tells a protected guarded_sum from an
// unprotected one, so the library's build stops here when the runner
// compiled it without the protector: clang defines __SSP_STRONG__ with
// -fstack-protector-strong, on every host, and not without it.
#ifndef __SSP_STRONG__
#error "guarded.c is compiled with the stack protector (its libraries line's stack-protector)"
#endif

#ifdef _WIN32
extern unsigned long long __security_cookie;
void *CreateThread(void *attributes, unsigned long long stack_size, unsigned long (*start)(void *), void *parameter,
                   unsigned long flags, unsigned long *id);
unsigned long WaitForSingleObject(void *handle, unsigned long milliseconds);
int CloseHandle(void *handle);
#else
#ifdef __APPLE__
extern unsigned long long __stack_chk_guard;
#endif
int pthread_create(unsigned long *thread, const void *attributes, void *(*start)(void *), void *argument);
int pthread_join(unsigned long thread, void **result);
#endif

// 0 to n - 1 into b, past its end when n is larger. Never inlined, so the
// caller's array stays in its frame. (Not __declspec(noinline), which
// Linux's clang refuses without -fdeclspec.)
__attribute__((noinline)) static void fill(volatile char *b, int n) {
    for (int i = 0; i < n; i++) b[i] = (char)i;
}

// The sum of 0 to n - 1 again, by way of an array larger than a page, so
// on Windows the function probes its frame's pages with __chkstk before
// it uses them: in the DLL, kernel32.dll's, which a DLL linked with
// rig_runtime.lib after the import libraries still imports, not the
// start-up's (spec 10.6). Never inlined, so the frame stays its own.
__attribute__((noinline)) static int far_sum(int n) {
    char b[8192];
    fill(b, n);
    int sum = 0;
    for (int i = 0; i < n && i < 8192; i++) sum += b[i];
    return sum;
}

// The sum of 0 to n - 1, by way of an array of 64, whose frame keeps a
// copy of the stack protector's cookie, checked before it returns; -1
// when far_sum gives another.
RIG_TEST_EXPORT int guarded_sum(int n) {
    char b[64];
    fill(b, n);
    int sum = 0;
    for (int i = 0; i < n && i < 64; i++) sum += b[i];
    return far_sum(n) == sum ? sum : -1;
}

// 1 when the stack protector's cookie is set: on Windows neither Visual
// Studio's default, 0x2B992DDFA232, nor 0 (the program's cookie, or the
// DLL's own, which the system set as it loaded it); on Linux, glibc's
// canary, at %fs:0x28, and on macOS libSystem's __stack_chk_guard, isn't 0.
RIG_TEST_EXPORT int guarded_cookie_set(void) {
#ifdef _WIN32
    unsigned long long cookie = __security_cookie;
    return cookie != 0x2B992DDFA232ull && cookie != 0;
#elif defined(__APPLE__)
    return __stack_chk_guard != 0;
#else
    unsigned long long canary;
    __asm__ volatile("movq %%fs:0x28, %0" : "=r"(canary));
    return canary != 0;
#endif
}

// Thread-local variables: one with a value, one zero-initialised and one
// aligned past 16 bytes, each a copy of its own on every thread.
_Thread_local int counter = 5;
_Thread_local int zeroed;
_Alignas(64) _Thread_local char line[64] = {7};

// What the new thread sees of its own copies.
typedef struct {
    int start, zero, aligned;
} Seen;

// Records the thread's own counter and zeroed, and whether its line is
// 64-byte aligned and starts at 7, then changes its counter, which must
// leave the starting thread's alone.
static void look(Seen *seen) {
    seen->start = counter;
    seen->zero = zeroed;
    seen->aligned = ((unsigned long long)line & 63) == 0 && line[0] == 7;
    counter++;
}

#ifdef _WIN32
static unsigned long on_thread(void *seen) {
    look(seen);
    return 0;
}
#else
static void *on_thread(void *seen) {
    look(seen);
    return 0;
}
#endif

// Gives whether this thread's own copies are as compiled, zeroed 0 and
// line 64-byte aligned and starting at 7: the copy the system made for a
// thread that was running already when the library was loaded (the
// program's main thread, or the compiler's in a #run), which isn't made
// as a new thread's is. Then sets this thread's counter to 42, starts a
// thread that looks at its own copies (look) and waits for it, and gives
// what that thread saw, and this thread's counter after it. The thread
// starts with the values the variables were compiled with, whatever an
// earlier call left in this thread's, as a #run and the interpreted main
// share the library; and nothing writes zeroed or line: so what it gives
// never depends on an earlier call.
RIG_TEST_EXPORT void guarded_thread_locals(int *here, int *start, int *zero, int *aligned, int *ours) {
    *here = ((unsigned long long)line & 63) == 0 && line[0] == 7 && zeroed == 0;
    counter = 42;
    Seen seen;
    seen.start = -1;
    seen.zero = -1;
    seen.aligned = 0;
#ifdef _WIN32
    void *thread = CreateThread(0, 0, on_thread, &seen, 0, 0);
    if (thread) {
        WaitForSingleObject(thread, 0xFFFFFFFF);
        CloseHandle(thread);
    }
#else
    unsigned long thread;
    if (pthread_create(&thread, 0, on_thread, &seen) == 0) pthread_join(thread, 0);
#endif
    *start = seen.start;
    *zero = seen.zero;
    *aligned = seen.aligned;
    *ours = counter;
}
