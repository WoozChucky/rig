// windows_tls.c: thread-local storage in Rig's runtime on Windows (spec
// 10.6), what C with _Thread_local or __declspec(thread) variables needs
// to link and run.
//
// Each such variable is compiled into a .tls$ section, and an access to it
// reads three things: the thread's array of thread-local blocks, whose
// address is in its thread environment block at gs:[0x58]; the entry of
// that array _tls_index names, this image's block; and, in the block, the
// variable's offset from the start of the image's .tls section. So the
// object names _tls_index, which Windows' loader sets to the image's index
// as it loads it.
//
// The linker sorts the parts of a section by the name after its '$', and
// puts those with none first: .tls comes before every object's .tls$ data,
// and .tls$ZZZ after it, so _tls_start and _tls_end below bound the image's
// thread-local data; .CRT$XLA comes before .CRT$XLB to .CRT$XLY, where
// objects put their TLS callbacks, and .CRT$XLZ after them, so __xl_a and
// __xl_z, each a null pointer, bound the callbacks, and __xl_z ends the
// array the system reads, which starts after __xl_a. _tls_used is the
// image's thread-local storage directory: lld-link makes it the image's
// once it is defined, and fills its Characteristics with the alignment
// of the .tls section, the largest a variable asks for. Windows' loader
// then gives each thread, the first and each one made later, its own copy
// of the data from _tls_start to _tls_end, as it was linked, aligned as
// the section is, and calls each callback as the process and each thread
// start and end: in the program, and in a DLL, one loaded when the program
// starts or later, by LoadLibrary, as a #run's library is.
//
// An object of its own in rig_runtime.lib, apart from the start-up's
// (windows.c): a program, or a DLL linked with rig_runtime.lib, takes it,
// and so has a thread-local storage directory, only when one of its
// objects names _tls_index, or _tls_used, as an object with TLS callbacks
// does with /include:_tls_used, as Visual Studio's users do. None of it is
// in a COMDAT (build.bat compiles the runtime without -fdata-sections): a
// linker that drops what nothing refers to (/OPT:REF), as a DLL's link
// may, keeps every section that isn't one, but would drop a COMDAT that
// nothing names, and nothing names __xl_z: the callbacks would run on
// into whatever follows them.
//
// C++'s __dyn_tls_init, the callback that runs the constructors of C++'s
// thread-local objects, isn't here: only C++ objects name it, and Rig
// links C.

// A TLS callback, as winnt.h's PIMAGE_TLS_CALLBACK: the image, the reason
// (DLL_PROCESS_ATTACH, DLL_THREAD_ATTACH...), and nothing.
typedef void (*Tls_Callback)(void *module, unsigned long reason, void *reserved);

// The image's index in each thread's array of thread-local blocks, which
// the loader sets.
unsigned long _tls_index = 0;

// The bounds of the image's thread-local data, readable and writable as
// the .tls$ data the objects put between them is.
#pragma section(".tls", read, write)
#pragma section(".tls$ZZZ", read, write)
__declspec(allocate(".tls")) char _tls_start = 0;
__declspec(allocate(".tls$ZZZ")) char _tls_end = 0;

// The bounds of the TLS callbacks, read-only as Visual Studio's are, and as
// the objects that put callbacks between them declare theirs.
#pragma section(".CRT$XLA", read)
#pragma section(".CRT$XLZ", read)
__declspec(allocate(".CRT$XLA")) const Tls_Callback __xl_a = 0;
__declspec(allocate(".CRT$XLZ")) const Tls_Callback __xl_z = 0;

// The thread-local storage directory (winnt.h's IMAGE_TLS_DIRECTORY64):
// where the data the loader copies for each thread starts and ends, where
// the loader puts the image's index, and where the callbacks start; then
// how many zeros follow the data in each copy, none, as zero-initialised
// variables are in the data too, and the Characteristics lld-link fills
// in. In .rdata$T, as Visual Studio's, after the other read-only data.
typedef struct {
    char *StartAddressOfRawData;
    char *EndAddressOfRawData;
    unsigned long *AddressOfIndex;
    const Tls_Callback *AddressOfCallBacks;
    unsigned SizeOfZeroFill;
    unsigned Characteristics;
} Tls_Directory;

_Static_assert(sizeof(Tls_Directory) == 40, "IMAGE_TLS_DIRECTORY64 is 40 bytes");

#pragma section(".rdata$T", read)
__declspec(allocate(".rdata$T")) const Tls_Directory _tls_used = {
    &_tls_start, &_tls_end, &_tls_index, &__xl_a + 1, 0, 0,
};
