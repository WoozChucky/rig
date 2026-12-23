// link.h: turning object files into an executable with LLVM's linker and
// Rig's own runtime, all beside rig, so a user of rig needs nothing else
// installed (spec 10.6).
//
// Windows: lld-link.exe, with Rig's runtime, rig_runtime.lib (the start-up,
// the printf family as functions, and the rest of what Visual Studio's
// static libraries gave a program), and the import libraries of the
// Universal C Runtime, ucrtbase.dll, and of kernel32.dll, made from the
// names they export. build.bat puts all four beside rig.exe; a program
// imports the two DLLs, which every Windows 10 and later has, and besides
// them only the DLLs of the libraries it links dynamically (below).
//
// Linux: ld.lld, with Rig's runtime, rig_runtime.o (the start-up, _start,
// and the three functions glibc keeps out of libc.so.6), both beside rig,
// where build.sh puts them, against glibc's own shared libraries,
// libc.so.6 and libm.so.6, by path: what every glibc system has, without
// its development files (crt1.o, libc.so's linker script), which a program
// linked with until issue #125.
//
// A program's C libraries (spec 7.6, 10.6), which the driver finds and
// chooses static or dynamic (driver.cpp's choose_linking), go on the line
// after the program's objects, in the order declared. On Windows a static
// library is given by its path, and a dynamic one through the import
// library link_executable makes of its DLL, in the build's .build/imports;
// on Linux a static one by its path, a dynamic one by its directory and
// file name (-L DIR -l:FILE) when it has no SONAME but that name, the
// directory being one of its own that link_executable puts a copy of it
// in, .build/libs/K, else by its path too, and a system one by its path.
// A dynamic library the program ships is copied next to it by the
// driver, and on Linux the program then looks for it there (-rpath
// $ORIGIN).
//
// The command lines and the file checks (link.cpp) are compiled on both
// hosts, so both are tested everywhere; link_executable (link_windows.cpp,
// link_linux.cpp) only on its own.

#pragma once

#include "llvm_backend.h"
#include "os.h"

// The first candidate directory holding both libc.so.6 and libm.so.6,
// glibc's shared libraries. False with a sentence naming the candidates.
// link_linux.cpp passes linux_libc_candidates.
bool find_libc_directory(Arena *a, Array<String> candidates, String *dir, String *error);

// The directories Rig looks for glibc in, in order:
// /usr/lib/x86_64-linux-gnu, /usr/lib64, /usr/lib, /lib/x86_64-linux-gnu
// and /lib64 (spec 10.6). A #system_library is looked for in them too, in
// that order, by rig build and a #run alike (library_host_rules, spec
// 7.6), so changing the list changes where system libraries are found.
Array<String> linux_libc_candidates();

// The files rig links with on Windows, which build.bat puts in
// runtime_dir, rig.exe's directory: lld-link.exe, rig_runtime.lib,
// ucrtbase.lib and kernel32.lib, for check_rig_files to check and then
// link_command_windows, in its command line's order, the linker first.
Array<String> windows_rig_files(Arena *a, String runtime_dir);

// The files rig links with on Linux, which build.sh puts in runtime_dir,
// rig's directory: ld.lld and rig_runtime.o, for check_rig_files to check
// and then link_command_linux, in its command line's order, the linker
// first.
Array<String> linux_rig_files(Arena *a, String runtime_dir);

// What rig links with on macOS, beside it in runtime_dir: DIR/ld64.lld,
// LLVM's lld under the name that makes it Apple's linker. There is no
// runtime of Rig's: the start-up is the system's, in libSystem.
Array<String> macos_rig_files(Arena *a, String runtime_dir);

// True when every one of `paths`, files rig links with, exists. False at
// the first that doesn't, with a sentence naming it and how to get it back:
// `build_script` (build.bat, build.sh) puts it beside rig, as does
// installing Rig.
bool check_rig_files(Arena *a, Array<String> paths, const char *build_script, String *error);

// One of a program's libraries as it goes on the link line, chosen static
// or dynamic by driver.cpp's choose_linking (spec 7.6).
struct Link_Library {
    String file;     // absolute: the static library; a dynamic one's DLL (on Windows link_executable makes its
                     // import library and links that) or .so; a system one's file. A copied library is
                     // copied from it
    bool dynamic;    // linked dynamically
    bool system;     // a #system_library or a #system_framework: never copied
    String copy_as;  // the name it's copied next to the program as: STEM.dll on Windows, a .so's SONAME or
                     // else its file name on Linux; empty when it isn't copied (a static or system one)
};

// The PDB beside a program: its name with .pdb for its .exe (in any case),
// hello.exe's hello.pdb, or .pdb added to a name with another extension.
// link_command_windows names it so, and the driver lists it among the
// files a program writes (driver.cpp's program_writes), so that neither
// the program's library copies nor a later workspace's files are written
// over it (written_clash).
String link_pdb_path(Arena *a, String output);

// The .dSYM beside a program on macOS, a directory holding its debug
// information: its whole name with .dSYM added, hello's hello.dSYM and
// a.b's a.b.dSYM, where lldb looks for it. link_executable has it written
// (link_macos.cpp), and the driver lists it as it does the PDB.
String link_dsym_path(Arena *a, String output);

// lld-link's arguments, argv[0] included:
//   LLD_LINK /NOLOGO /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /MACHINE:X64
//            /OUT:OUTPUT /DEBUG:FULL /PDB:OUTPUT_WITHOUT_EXE.pdb
//            /NODEFAULTLIB /lldignoreenv /ENTRY:mainCRTStartup OBJECTS...
//            LIBRARIES... DIR\rig_runtime.lib DIR\ucrtbase.lib DIR\kernel32.lib
// LLD_LINK and the three libraries being rig_files, windows_rig_files'
// list, in its order, the paths check_rig_files checked; DIR is the
// directory of Rig's runtime, rig.exe's. LIBRARIES are the program's
// libraries' files in their order, as they go on the line: a static
// library's, or a dynamic one's import library, which link_executable has
// put in its DLL's place by then. The PDB, the program's debug
// information, is written beside it: hello.exe's is hello.pdb.
Array<String> link_command_windows(Arena *a, Array<String> rig_files, Array<String> objects,
                                   Array<Link_Library> libraries, String output);

// The libraries as link_executable gives link_command_linux them, into
// *linked, the caller's to free: each linked by its directory and file
// name (-L DIR -l:FILE, a dynamic one copied as its file's name) as a copy
// of its file, objects_dir/libs/K/FILE, K being its number on the line, a
// directory emptied first that holds it alone; the rest as they are.
// ld.lld looks for each -l:FILE in every -L directory of the line, in
// their order, so FILE in its own directory would lose to any file of
// that name in an earlier library's, one given by its path, linked
// statically or declared by nobody. False with `error` set, as rig's own
// error ("rig: error: cannot copy 'A' to 'B': MESSAGE"), and *linked
// empty, when a directory can't be made or a file copied.
bool linux_linked_libraries(Arena *a, Array<Link_Library> libraries, String objects_dir, Array<Link_Library> *linked,
                            String *error);

// ld.lld's arguments, argv[0] included:
//   LD_LLD -o OUTPUT --eh-frame-hdr -m elf_x86_64
//          -dynamic-linker /lib64/ld-linux-x86-64.so.2
//          DIR/rig_runtime.o OBJECTS... LIBRARIES... LIBC/libc.so.6
//          --as-needed /lib64/ld-linux-x86-64.so.2 --no-as-needed
//          LIBC/libm.so.6 [-rpath $ORIGIN]
// LD_LLD and DIR/rig_runtime.o being rig_files, linux_rig_files' list, in
// its order, the paths check_rig_files checked; DIR is the directory of
// Rig's runtime, rig's, and LIBC glibc's (find_libc_directory). LIBRARIES
// are the program's libraries in their order: a static one's file, a
// dynamic one's file when it has a SONAME (copy_as isn't its file's name),
// else its directory and name, -L LIBDIR -l:FILE, LIBDIR holding nothing
// but FILE (linux_linked_libraries), and a system one's file.
// -rpath $ORIGIN comes only when a library is copied next to the
// program (copy_as). The objects' DWARF (.debug_* sections) is kept in the
// executable as it is: ld.lld drops it only when told to (-S,
// --strip-debug).
Array<String> link_command_linux(Arena *a, Array<String> rig_files, String libc_dir, Array<String> objects,
                                 Array<Link_Library> libraries, String output);

// The oldest macOS Rig's programs run on: what they're compiled and linked
// for, and what rig bindings reads a header for there.
#define MACOS_OLDEST "14.0"

// The ld64.lld command line that links `objects` and `libraries` into the
// executable `output` on macOS, for Apple Silicon and MACOS_OLDEST or later:
//
//     LD64_LLD -arch arm64 -platform_version macos 14.0 SDK_VERSION
//              -syslibroot SDK -o OUTPUT OBJECTS... LIBRARIES... -lSystem
//              [-rpath @executable_path]
//
// LD64_LLD being rig_files' first (macos_rig_files), SDK the SDK's path and
// SDK_VERSION its version (macos_sdk). libSystem is C's library and the
// system's in one, which every program links. -rpath @executable_path
// comes only when a library is copied next to the program (copy_as).
// ld64.lld signs the program ad hoc, as an arm64 program must be to run.
Array<String> link_command_macos(Arena *a, Array<String> rig_files, String sdk, String sdk_version,
                                 Array<String> objects, Array<Link_Library> libraries, String output);

// What rig says when xcrun finds no SDK, which comes with Apple's Command
// Line Tools: how to install them, and what xcrun said, trimmed.
String macos_sdk_message(Arena *a, String said);

// `said`, what xcrun said, without the white space around it.
String macos_sdk_said(String said);

// macOS (link_macos.cpp): the SDK's path and version, from xcrun
// --show-sdk-path and --show-sdk-version, asked once per run of rig and
// kept. False with `error` set to macos_sdk_message of what xcrun said
// when either fails, and, when given, `said` to what xcrun said alone.
bool macos_sdk(Arena *a, String *path, String *version, String *error, String *said = nullptr);

// Links the objects and the libraries, in that order, into the executable
// `output` for target t, which must be the host's: checks rig's files,
// makes each dynamic library's import library on Windows, in
// objects_dir/imports (objects_dir being the build's .build directory),
// or on Linux the copies of those linked by name, in objects_dir/libs
// (linux_linked_libraries), and runs the linker; then, on macOS, writes the
// program's .dSYM beside it (link_dsym_path). False with `error` set:
// what's missing, a linker's own output, or, as rig's own error ("rig:
// error: 'PATH' isn't a 64-bit Windows DLL"), a DLL that can't be read or
// isn't one, or an import library's file or a .dSYM that can't be written.
bool link_executable(Arena *a, Target t, Array<String> objects, Array<Link_Library> libraries, String objects_dir,
                     String output, String *error);
