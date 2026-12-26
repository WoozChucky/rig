// library.h: where a C library's files are (spec 7.6, 10.6), and what Rig
// reads of them to link it: a DLL's export table, for the import library
// Rig makes of it on Windows; whether a .lib is a static library or a
// DLL's import library; and a Linux shared object's SONAME, the name a
// program asks the loader for. And of a program linked with it, how much
// memory it takes.
//
// `raylib :: #library "lib/raylib";` is lib/raylib.lib or lib/raylib.dll
// on Windows, lib/libraylib.a or lib/libraylib.so on Linux;
// `opengl :: #system_library "opengl32";` is opengl32.dll in Windows'
// system directory, or a libNAME.so (or libNAME.so.N) in one of the
// directories glibc is looked for in on Linux; `cocoa :: #system_framework
// "Cocoa";` is the stub macOS's SDK has of it. rig build finds every
// library a program declares once the program has checked; a #run, in rig
// check too, finds the one it calls into; rig check finds no other.
//
// Everything here is compiled on both hosts, and both hosts' rules are
// tested on either: the caller says which rules (Library_Host.windows) and
// where the system's libraries are. The reading works on bytes in memory,
// never past their end, so a damaged file is refused, with a reason, and
// never crashes rig.

#pragma once

#include "os.h"

// Which system's rules a library is found by, and where that system's own
// libraries are.
struct Library_Host {
    bool windows;                     // Windows' rules (PATH.lib, PATH.dll); Linux's otherwise
    String system_directory;          // Windows: os_system_directory(); unused by Linux's rules
    Array<String> linux_directories;  // Linux: linux_libc_candidates() (link.h); unused by Windows'
    bool macos = false;               // macOS's rules (libBASE.a, libBASE.dylib, the SDK's .tbd);
                                      // never with windows
    String sdk = {};                  // macOS: the SDK macos_sdk names (link.h); empty when it has none
    String sdk_error = {};            // macOS: why there's no SDK, macos_sdk's error; empty with one
};

// The rules the host rig runs on finds libraries by: its own, with
// Windows' system directory (os_system_directory), the directories glibc
// is looked for in (linux_libc_candidates), or macOS's SDK (macos_sdk). What rig build links by
// (driver.cpp) and what a #run loads by (interp.cpp). The caller frees
// linux_directories.
Library_Host library_host_rules(Arena *a);

// A library's files, as library_find, system_library_find and
// system_framework_find find them.
// Each path is absolute, in the host's form, for opening; `looked` names
// them as messages do.
struct Library_Files {
    String static_file;    // PATH.lib, DIR/libBASE.a; empty when none. Never an import library
    bool import_library;   // Windows: PATH.lib is there and is an import library (is_import_library), so
                           // it isn't static_file. Only for the message of an import library with no DLL
                           // beside it: a DLL is linked through the import library Rig makes of it
                           // (import_definition), never through this one
    String dynamic_file;   // PATH.dll, DIR/libBASE.so, a system library's file; empty when none
    bool not_elf;          // Linux: a #library's DIR/libBASE.so is there but isn't an ELF file, as a
                           // linker script isn't, so it isn't dynamic_file (library_find says why); not
                           // one that can't be read, which is dynamic_file. Only for the messages
    String run_file;       // what a #run loads: dynamic_file, or, for a Linux system library whose
                           // libNAME.so is a linker script, the highest libNAME.so.N beside it, or for a
                           // #library's libBASE.so that isn't ELF the file itself, so the loader says
                           // what's wrong with it; empty when none
    Array<String> looked;  // what was looked for, as messages name it, in order: a new array, the
                           // caller's to free
};

// A #library's files: `written_base` is Ast_Library.written_base, the path
// as messages show it, which is relative to the directory rig runs in when
// it isn't absolute; it's made absolute from `current_directory` for
// opening. Windows' rules: written_base.lib and written_base.dll, the
// .lib read whole to tell an import library from a static one. Linux's:
// DIR/libBASE.a and DIR/libBASE.so, DIR and BASE being written_base's
// directory, if it has one, and last name, split at the host's separators,
// written_base being the host's path. Each is taken when it's a file
// (os_is_file): a directory of the name isn't one. Under Linux's rules a
// libBASE.so that isn't an ELF file, a linker script as a development
// package's libNAME.so may be, is no dynamic file (not_elf): copied alone
// into .build/libs/K for linking, a script's relative INPUT isn't found,
// and the copy beside the program would be the script, which the loader
// can't load. (A system library's script is another matter: see
// system_library_find.) A libBASE.so that can't be read isn't taken for
// one that isn't ELF: it is the dynamic file, so its copy into
// .build/libs/K says why it can't be read, with the system's reason, and
// so does a #run's loader. *files is set whole.
void library_find(Arena *a, const Library_Host *host, String written_base, String current_directory,
                  Library_Files *files);

// A #system_library NAME's file, which is always dynamic. macOS's rules:
// the SDK's stub of it, host->sdk/usr/lib/libNAME.tbd, whose install name
// (tbd_install_name) is what a #run loads, run_file; empty when it has
// none, or can't be read. Windows' rules: NAME.dll in
// host->system_directory. Linux's: in each of
// host->linux_directories in order, libNAME.so, or else libNAME.so.N, N one
// or more digits and no more (the name ldconfig gives a library, so
// libGL.so.1 is one and libGL.so.1.7.0 isn't), the highest N by number;
// the first directory holding either is the one. A libNAME.so that isn't
// an ELF file, a linker script as glibc's libm.so is, is linked as it is
// (ld.lld reads the script), but a #run can't load it, so its run_file is
// the highest libNAME.so.N in its directory, if there's one. One that
// can't be read is no script: its run_file is itself, so the loader says
// why. *files is set whole.
void system_library_find(Arena *a, const Library_Host *host, String name, Library_Files *files);

// A #system_framework NAME's file, on macOS, the one system with
// frameworks: the SDK's stub of it, whole in `looked`,
// host->sdk/System/Library/Frameworks/NAME.framework/NAME.tbd. It's always
// dynamic, and its install name is what a #run loads, as a system
// library's stub's is. Under another system's rules, or with no SDK, there
// is none. *files is set whole.
void system_framework_find(Arena *a, const Library_Host *host, String name, Library_Files *files);

// The install name a text-based stub (.tbd) gives its library: the value
// of the first `install-name:` key, quotes removed; empty without one.
String tbd_install_name(String text);

// What was looked for, for a message saying a library wasn't found:
// files->looked joined by "and" ("lib/raylib.lib and lib/raylib.dll"), and
// for a Linux system library (`system` and Linux's rules) the directories
// too: "libGLX.so and libGLX.so.N in D1, D2, ... and D5"; for a macOS one
// the SDK's: "libz.tbd in SDK/usr/lib". A framework's (`system` false) is
// the stub's whole path.
String library_looked_text(Arena *a, const Library_Host *host, const Library_Files *files, bool system);

// One name a DLL exports, and whether it's data, which its import library
// gives only as __imp_NAME, a pointer to it (scripts/def_from_dll.ps1 says
// why).
struct Dll_Export {
    String name;
    bool is_data;
};

// A 64-bit x64 PE DLL's named exports, in its export table's order, which
// is by name, added to *exports, each name in the arena. An export whose
// RVA is in a section that isn't executable is data; one forwarded to
// another DLL (its RVA inside the export directory) is code, as the loader
// follows it; one exported by ordinal alone has no name, and is left out. A
// DLL with no export directory exports nothing. False for anything else,
// with *why what follows the file's name in a message ("'PATH' isn't ..."):
// "isn't a 64-bit Windows DLL" (no PE, a 32-bit or another machine's file,
// an executable that isn't a DLL), or "is a DLL whose export table is
// damaged" (a place in it no section holds, or whose bytes the file doesn't
// have, past its section's or the file's end, an ordinal past the table of
// functions, a name that is empty or has no end); *exports is then as it
// was. Never reads past `bytes`.
bool dll_exports(Arena *a, String bytes, Array<Dll_Export> *exports, String *why);

// The module-definition (.def) text lld-link /lib makes an import library
// of: LIBRARY "dll_name", EXPORTS, then each name four spaces in, in
// quotes, so that no name is taken for a keyword of the format (a function
// called DATA) and '?' and '@' in a C++ name are its own, with DATA after
// a data one; \n line ends. A name holding '"' can't be quoted, and is
// left out: no C name has one.
String import_definition(Arena *a, String dll_name, Array<Dll_Export> exports);

// Whether `bytes` is an archive ("!<arch>\n") holding an import object, the
// short form an import library describes each name with (sig1 0, sig2
// 0xFFFF, version 0): an import library, such as Visual Studio and
// lld-link write beside a DLL, and not a static library, though both are
// .lib. Version 0 matters: an object of a COFF form other than the usual,
// a /bigobj one, starts with the same two signatures and a higher version.
// The archive's linker members ("/", "//", "/<ECSYMBOLS>/") aren't objects
// and are passed over. A member that runs past the end, or whose header is
// damaged, ends the search: no import library.
bool is_import_library(String bytes);

// An ELF file's SONAME, its DT_SONAME (the name a program linked with it
// asks the loader for), in *soname, from the PT_DYNAMIC its program
// headers give and the string table DT_STRTAB names, through the PT_LOAD
// that maps it, and *named true. *named is false, and *soname empty, when
// it has none, also when its dynamic section or string table is damaged or
// past the file's end; so an empty SONAME, which ld.lld would record as
// the name the program needs, is told from none. False when `bytes` isn't
// a 64-bit little-endian ELF file, as a linker script (glibc's libm.so)
// isn't.
bool elf_soname(Arena *a, String bytes, String *soname, bool *named);

// A Mach-O dylib's install name, its LC_ID_DYLIB's (the name a program
// linked with it records, and the loader looks for), in *name, and *named
// true; of a universal file, its arm64 slice's. *named is false, and
// *name empty, when it has none, also when the command's name runs past
// the command. False when `bytes` isn't a 64-bit little-endian Mach-O file
// or a universal file with an arm64 one, or when its header, load commands
// or slice run past the end. Never reads past `bytes`.
bool macho_install_name(Arena *a, String bytes, String *name, bool *named);

// How many bytes of memory a program takes, its code, variables and
// constants, whose file starts with `bytes`, its headers at least: a Windows
// program's (PE) or a 64-bit Mach-O's; 0 when it's neither, or its headers
// run past the end. Never reads past `bytes`.
s64 program_image_size(String bytes);
