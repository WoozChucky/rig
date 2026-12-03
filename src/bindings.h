// bindings.h: rig bindings (spec 10.10), the C bindings generator: a C
// header's declarations written as Rig, read through libclang, clang's C
// API. libclang is loaded at run time from beside rig, never linked: rig
// has no import of it, so every other command works on a machine without
// it, and only command_bindings loads it (bindings_clang.cpp).
//
// bindings.cpp holds the command; bindings_clang.cpp, libclang's table of
// functions and its loading.

#pragma once

#include "base.h"

// libclang's C API, for its functions' and types' declarations alone: the
// table below takes each function's type from its declaration
// (decltype(&clang_xxx)), which references nothing, so nothing of libclang
// is linked or imported. Without CINDEX_NO_EXPORTS, clang-c/Platform.h
// would declare them __declspec(dllimport) on Windows; with it, they are
// plain declarations on both hosts, and a direct call made by mistake fails
// to link, since no libclang is on the link line.
#define CINDEX_NO_EXPORTS
#include <clang-c/Index.h>
// LLVM_VERSION_MAJOR and LLVM_VERSION_MINOR, the pinned LLVM's (get_llvm
// keeps the header), for libclang's file name.
#include <llvm/Config/llvm-config.h>

// A macro's value as a string literal: BINDINGS_STRINGIZE(LLVM_VERSION_MAJOR)
// is "23". Two levels, so the argument is expanded before # makes it a
// string (one level would give "LLVM_VERSION_MAJOR").
#define BINDINGS_STRINGIZE_TEXT(x) #x
#define BINDINGS_STRINGIZE(x) BINDINGS_STRINGIZE_TEXT(x)

// libclang's file beside rig, as build.bat and build.sh copy it there and
// the release archives carry it: libclang.dll on Windows; on Linux its
// SONAME, libclang.so.MAJOR.MINOR (libclang.so.23.1), the name the library
// gives itself (the pinned release's file is libclang.so.23.1.5, with
// libclang.so.23.1 a link to it). Made from the pinned LLVM's version, so
// changing the version moves it. The runner's no_libclang_test names it
// too.
#ifdef _WIN32
#define LIBCLANG_FILE "libclang.dll"
#else
#define LIBCLANG_FILE \
    "libclang.so." BINDINGS_STRINGIZE(LLVM_VERSION_MAJOR) "." BINDINGS_STRINGIZE(LLVM_VERSION_MINOR)
#endif

// rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [--
// CLANG_ARGS...] (spec 10.10), from main.cpp, `words` being the words
// after "bindings". Returns the exit status: 2 with the usage for a
// malformed command line (bindings_parse_command); 1 with `rig: error: `
// and the reason on stderr for any other failure, nothing written; 0 when
// the bindings are written. In order, before libclang is loaded: the output
// must end in .rig, so the header is never written over; --library's name
// must be an ASCII identifier (spec 2.5) that Rig doesn't keep for itself
// (a keyword, one of Rig's own types, another predeclared name, size_of,
// type_info, or one of Preload's public names, preload_public_names), and
// not libc, the C library's, main, nor one starting with __rig_; then the
// header must be readable and the options file read; and only then is
// libclang loaded (clang_api_load), the last of the checks before the
// header is parsed.
int command_bindings(Arena *a, Array<String> words, void (*print_usage)());

// rig bindings' command line, parsed (bindings_parse_command).
struct Bindings_Command {
    String header, output, library, options;  // options empty when not given
    Array<String> clang_args;                 // after the first --, in the arena
};

// The words after "bindings" into *command, in any order: one header, -o
// OUT, --library NAME, an optional --options FILE, and every word after the
// first -- for clang, verbatim and in order, a second -- or a -o among
// them. The word after -o, --library or --options is its value whatever it
// is, as rig build's -o takes its name. False for a malformed line, which
// the caller answers with the usage and status 2: no header or two, -o or
// --library missing, any of the three given twice, without a value or with
// an empty one, or a word starting with '-' before -- that is none of them.
// *command's strings are the words' own; clang_args is an array of the
// arena's, never grown or freed.
bool bindings_parse_command(Arena *a, Array<String> words, Bindings_Command *command);

// Preload's public top-level names (ast_public_names), sorted, as the
// loader finds Preload from this rig (module_places): what every program
// sees, so neither --library's name nor a binding's may be one of them. The
// loader reads Preload behind an empty main file of no project. Empty when
// there's no Preload to read. The list and its names are in the arena.
Array<String> preload_public_names(Arena *a);

// libclang's functions, loaded at run time (never linked): CLANG_FUNCTIONS(X)
// lists every one rig bindings calls, X(name) each, and the table holds a
// pointer of each one's own type per name, filled by clang_api_load. A
// function used anywhere is added here; clang_api_load then requires it of
// the file it loads, so a libclang without it is refused before anything is
// read. clang_getClangVersion is first, so a file that isn't libclang at all
// is said to lack it.
#define CLANG_FUNCTIONS(X)                                                                            \
    X(clang_getClangVersion) X(clang_getCString) X(clang_disposeString) X(clang_createIndex)          \
    X(clang_disposeIndex) X(clang_parseTranslationUnit2) X(clang_disposeTranslationUnit)

struct Clang_Api {
// ::f, the declaration's, whose type the field takes; the field takes its
// name, so a call reads api.clang_createIndex(0, 0).
#define CLANG_FIELD(f) decltype(&::f) f;
    CLANG_FUNCTIONS(CLANG_FIELD)
#undef CLANG_FIELD
};

// libclang's path beside the running executable, in the arena:
// DIR/libclang.dll, DIR/libclang.so.23.1 (LIBCLANG_FILE), DIR being
// os_executable_directory's, absolute.
String libclang_path(Arena *a);

// clang's resource directory beside the running executable, DIR/clang, in
// the arena: clang's own headers (stddef.h, stdarg.h, stdbool.h...) are in
// DIR/clang/include, where build.bat and build.sh copy them and the release
// archives carry them. libclang is given it as -resource-dir: its default,
// found from its own file as an LLVM tree has it (bin/../lib/clang/MAJOR),
// isn't there beside rig.
String clang_resource_dir(Arena *a);

// Loads the library at `path` (os_load_library, for the process's life) and
// looks up every function of the table (os_library_function) into *api.
// False with the whole message in *error, in the arena, without the
// "rig: error: " the command prints before it:
//   rig bindings needs libclang, and PATH can't be loaded: REASON; rebuild Rig with build.bat, which puts it beside rig, or install Rig again
//   PATH isn't the libclang 23 rig bindings needs: it has no clang_getClangVersion
// the first when the file isn't there or isn't a library (REASON the
// system's, os_load_library's; build.sh on Linux), the second, naming the
// first function of CLANG_FUNCTIONS it lacks, for a library that isn't
// libclang, or a release of it that lacks one of the functions (another
// release's may).
bool clang_api_load(Arena *a, String path, Clang_Api *api, String *error);
