// link.cpp: the linkers' command lines and the checks for their files, on
// both hosts (see link.h).

#include "link.h"

// Both libraries, side by side: libm.so.6 is glibc's own, installed with
// libc.so.6, so the program gets the two of one glibc. The candidates'
// order picks among directories that have both: a 64-bit one is listed
// ahead of /usr/lib, which holds a 32-bit glibc on Fedora with glibc.i686
// installed.
bool find_libc_directory(Arena *a, Array<String> candidates, String *dir, String *error) {
    const char *files[] = {"libc.so.6", "libm.so.6"};
    for (s64 i = 0; i < candidates.count; i++) {
        bool all_there = true;
        for (const char *file : files) {
            if (!os_file_exists(string_printf(a, STR_FMT "/%s", STR_ARG(candidates[i]), file))) all_there = false;
        }
        if (all_there) {
            *dir = candidates[i];
            return true;
        }
    }
    *error = string_printf(a,
                           "glibc's libc.so.6 and libm.so.6 weren't found side by side in " STR_FMT
                           "; Rig links programs against glibc, the C library of most Linux systems",
                           STR_ARG(string_list(a, candidates, " or ")));
    return false;
}

// Where distributions keep glibc's libraries, in order: Debian's and
// Ubuntu's multiarch directory, Fedora's and openSUSE's lib64, Arch's lib
// (where Fedora keeps 32-bit libraries, so after lib64), then the first
// two's places outside /usr, for a system whose /usr isn't merged with /
// (an older Debian keeps glibc in /lib/x86_64-linux-gnu).
Array<String> linux_libc_candidates() {
    Array<String> candidates = {};
    array_add(&candidates, str("/usr/lib/x86_64-linux-gnu"));
    array_add(&candidates, str("/usr/lib64"));
    array_add(&candidates, str("/usr/lib"));
    array_add(&candidates, str("/lib/x86_64-linux-gnu"));
    array_add(&candidates, str("/lib64"));
    return candidates;
}

Array<String> windows_rig_files(Arena *a, String runtime_dir) {
    Array<String> files = {};
    array_add(&files, string_printf(a, STR_FMT "\\lld-link.exe", STR_ARG(runtime_dir)));
    array_add(&files, string_printf(a, STR_FMT "\\rig_runtime.lib", STR_ARG(runtime_dir)));
    array_add(&files, string_printf(a, STR_FMT "\\ucrtbase.lib", STR_ARG(runtime_dir)));
    array_add(&files, string_printf(a, STR_FMT "\\kernel32.lib", STR_ARG(runtime_dir)));
    return files;
}

Array<String> linux_rig_files(Arena *a, String runtime_dir) {
    Array<String> files = {};
    array_add(&files, string_printf(a, STR_FMT "/ld.lld", STR_ARG(runtime_dir)));
    array_add(&files, string_printf(a, STR_FMT "/rig_runtime.o", STR_ARG(runtime_dir)));
    return files;
}

Array<String> macos_rig_files(Arena *a, String runtime_dir) {
    Array<String> files = {};
    array_add(&files, string_printf(a, STR_FMT "/ld64.lld", STR_ARG(runtime_dir)));
    return files;
}

bool check_rig_files(Arena *a, Array<String> paths, const char *build_script, String *error) {
    for (s64 i = 0; i < paths.count; i++) {
        if (os_file_exists(paths[i])) continue;
        *error = string_printf(a, STR_FMT " wasn't found; rebuild Rig with %s, which puts it beside rig, or install Rig again",
                               STR_ARG(paths[i]), build_script);
        return false;
    }
    return true;
}

String link_pdb_path(Arena *a, String output) {
    String stem = output;
    if (output.count >= 4) {
        String tail = string_slice(output, output.count - 4, 4);
        bool exe = tail.data[0] == '.';
        for (s64 i = 1; i < 4 && exe; i++) exe = (tail.data[i] | 0x20) == (u8)".exe"[i];
        if (exe) stem = string_slice(output, 0, output.count - 4);
    }
    return string_printf(a, STR_FMT ".pdb", STR_ARG(stem));
}

String link_dsym_path(Arena *a, String output) {
    return string_printf(a, STR_FMT ".dSYM", STR_ARG(output));
}

Array<String> link_command_windows(Arena *a, Array<String> rig_files, Array<String> objects,
                                   Array<Link_Library> libraries, String output) {
    Array<String> argv = {};
    array_add(&argv, rig_files[0]);
    array_add(&argv, str("/NOLOGO"));
    array_add(&argv, str("/INCREMENTAL:NO"));
    array_add(&argv, str("/SUBSYSTEM:CONSOLE"));
    array_add(&argv, str("/MACHINE:X64"));
    array_add(&argv, string_printf(a, "/OUT:" STR_FMT, STR_ARG(output)));
    // The debug information: the objects' CodeView records (.debug$S and
    // .debug$T sections), which the linker gathers into a PDB, a program
    // database beside the program, where debuggers look for it (the program
    // names it, with the PDB's own GUID, so a stale one is refused). FULL
    // copies every record into the PDB, so it's complete without the
    // objects.
    array_add(&argv, str("/DEBUG:FULL"));
    array_add(&argv, string_printf(a, "/PDB:" STR_FMT, STR_ARG(link_pdb_path(a, output))));
    // No library but those given by path below. lld-link, like
    // Microsoft's link.exe, also reads the libraries an object names as its
    // defaults; and lld-link, unlike link.exe, finds a library named
    // without a path in Visual Studio's and the Windows SDK's directories
    // when they're installed, even with no LIB variable set. /NODEFAULTLIB,
    // and every library by path, keep it from reading anything of theirs,
    // so a program links the same with them or without.
    array_add(&argv, str("/NODEFAULTLIB"));
    // Nothing from the environment either: without /lldignoreenv, lld-link
    // adds the options in LINK before its command line's and those in
    // _LINK_ after them, as link.exe does, and looks for libraries in LIB's
    // directories, so a user with one of them set would get another
    // program, or none.
    array_add(&argv, str("/lldignoreenv"));
    // The start-up, Rig's runtime's (runtime/windows.c). Named so that the
    // command line says where the program starts, whatever the linker's
    // default; lld-link would infer mainCRTStartup anyway for a console
    // program that defines main, as every Rig program does, so the object
    // defining it, and with it its directives, msvcrt.lib's aliases, is
    // linked either way.
    array_add(&argv, str("/ENTRY:mainCRTStartup"));
    for (s64 i = 0; i < objects.count; i++) array_add(&argv, objects[i]);
    // The program's libraries, in the order declared (spec 7.6), each a
    // static library or a DLL's import library: lld-link takes the two
    // alike, a static library's objects into the program and an import
    // library's names as the DLL's.
    for (s64 i = 0; i < libraries.count; i++) array_add(&argv, libraries[i].file);
    // Rig's runtime: the start-up, which runs the C objects' initialisers,
    // the stack probe, the printf family as functions, which the Universal C
    // Runtime doesn't export (spec 7.6), C's exit handlers, the stack
    // protector /GS code calls and the thread-local storage _Thread_local
    // variables need. Then the import libraries of the two DLLs every
    // program imports (besides its dynamic libraries' DLLs, above), made
    // from their exports (spec 10.6): the Universal C Runtime,
    // ucrtbase.dll, C's library (puts, malloc, memcpy and the runtime's own
    // entry points), and Windows', kernel32.dll. The order doesn't matter to
    // lld-link, which searches them all until nothing more resolves; the
    // runtime goes first only so that what it calls follows it.
    for (s64 i = 1; i < rig_files.count; i++) array_add(&argv, rig_files[i]);
    return argv;
}

// True when `l` goes on ld.lld's line by its directory and file name,
// -L DIR -l:FILE, as a dynamic library that isn't the system's and is
// copied as its file's name does (link_command_linux); *name is FILE, the
// last name of l->file, either way.
static bool linked_by_name(const Link_Library *l, String *name) {
    *name = path_last_name(l->file, false);
    return l->dynamic && !l->system && string_eq(l->copy_as, *name);
}

bool linux_linked_libraries(Arena *a, Array<Link_Library> libraries, String objects_dir, Array<Link_Library> *linked,
                            String *error) {
    *linked = {};
    for (s64 i = 0; i < libraries.count; i++) {
        Link_Library l = libraries[i];
        String name = {};
        if (linked_by_name(&l, &name)) {
            // Emptied first: a file an earlier build left there, another
            // library's then, would be on the line too.
            String dir = string_printf(a, STR_FMT "/libs/%lld", STR_ARG(objects_dir), (long long)i);
            String copy = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(dir), STR_ARG(name));
            if (!os_remove_tree(dir) || !os_make_directories(dir)) {
                *error = string_printf(a, "rig: error: cannot create '" STR_FMT "': " STR_FMT, STR_ARG(dir),
                                       STR_ARG(os_error_message(a)));
                array_free(linked);
                return false;
            }
            // Read into an arena of its own, freed once written, so a large
            // .so's bytes aren't kept in `a` through the link.
            Arena scratch = arena_make();
            String bytes = {};
            bool copied = os_read_file(&scratch, l.file, &bytes) && os_write_file(copy, bytes);
            if (!copied) {
                *error = string_printf(a, "rig: error: cannot copy '" STR_FMT "' to '" STR_FMT "': " STR_FMT,
                                       STR_ARG(l.file), STR_ARG(copy), STR_ARG(os_error_message(a)));
            }
            arena_free(&scratch);
            if (!copied) {
                array_free(linked);
                return false;
            }
            l.file = copy;
        }
        array_add(linked, l);
    }
    return true;
}

Array<String> link_command_linux(Arena *a, Array<String> rig_files, String libc_dir, Array<String> objects,
                                 Array<Link_Library> libraries, String output) {
    Array<String> argv = {};
    array_add(&argv, rig_files[0]);
    array_add(&argv, str("-o"));
    array_add(&argv, output);
    array_add(&argv, str("--eh-frame-hdr"));
    array_add(&argv, str("-m"));
    array_add(&argv, str("elf_x86_64"));
    // glibc's dynamic loader, which runs the program.
    array_add(&argv, str("-dynamic-linker"));
    array_add(&argv, str("/lib64/ld-linux-x86-64.so.2"));
    // Rig's runtime (runtime/linux.c): the start-up, _start, which calls
    // glibc's __libc_start_main with main, and atexit, at_quick_exit and
    // pthread_atfork, which libc.so.6 doesn't export. In place of glibc's
    // development files, crt1.o and the libc_nonshared.a that libc.so's
    // linker script adds, which a system needn't have.
    for (s64 i = 1; i < rig_files.count; i++) array_add(&argv, rig_files[i]);
    for (s64 i = 0; i < objects.count; i++) array_add(&argv, objects[i]);
    // The program's libraries, in the order declared (spec 7.6), before the
    // C library, so a name a library defines is its own and not libc's. A
    // shared library given by its path is recorded as needed by its SONAME
    // when it has one, the name it's copied beside the program as, and
    // else by that path, where it may not be on another machine. So one
    // copied as its file's name (copy_as), which has no other SONAME, goes
    // as -L DIR -l:FILE, recorded by FILE, the name the program then asks
    // the loader for, which finds the copy beside the program (-rpath,
    // below); every other by its path. Only those: the linker looks for
    // each -l:FILE in every -L directory of the line, in their order, so
    // any file of that name in an earlier library's directory would be
    // taken in its place. link_executable gives each such library in a
    // directory of its own holding it alone (linux_linked_libraries), and
    // two libraries copied as one name are refused before
    // (choose_linking), so no -L directory holds another's FILE. A system
    // library's file is given by its path, as libc.so.6 is: the system's
    // libraries have SONAMEs, and a libNAME.so linker script is read by
    // ld.lld.
    bool copied = false;
    for (s64 i = 0; i < libraries.count; i++) {
        const Link_Library *l = &libraries[i];
        if (l->copy_as.count) copied = true;
        String name = {};
        if (!linked_by_name(l, &name)) {
            array_add(&argv, l->file);
            continue;
        }
        s64 slash = l->file.count - name.count;
        array_add(&argv, str("-L"));
        array_add(&argv, slash > 1 ? string_slice(l->file, 0, slash - 1) : str("/"));
        array_add(&argv, string_printf(a, "-l:" STR_FMT, STR_ARG(name)));
    }
    // The C library, its shared libraries by path, as the dynamic loader
    // loads them: libc itself, and libm, where glibc keeps most of C's
    // <math.h> (sqrt, sin, pow), which libc doesn't export. Both are in
    // glibc's own package, so every program depends on libm.so.6 whether it
    // calls a math function or not, with nothing more to install (spec
    // 10.6). Not -lc -lm, which find libc.so and libm.so, the development
    // files' linker scripts. ld.lld takes shared libraries in any order, but
    // the order is the one the dynamic loader searches them in at run time,
    // so libc.so.6 goes before libm.so.6 (after the program's libraries,
    // above): a name both export (copysign, frexp, ldexp, modf, scalbn) is
    // libc's. Between the two, as libc.so's script has it
    // (AS_NEEDED), glibc's dynamic loader, for the few names only it exports
    // (__tls_get_addr, _r_debug), which the interpreter finds too (spec
    // 10.8): --as-needed makes it a library the program needs only when the
    // program uses one of them.
    array_add(&argv, string_printf(a, STR_FMT "/libc.so.6", STR_ARG(libc_dir)));
    array_add(&argv, str("--as-needed"));
    array_add(&argv, str("/lib64/ld-linux-x86-64.so.2"));
    array_add(&argv, str("--no-as-needed"));
    array_add(&argv, string_printf(a, STR_FMT "/libm.so.6", STR_ARG(libc_dir)));
    // A library copied next to the program is found there: the program's
    // RUNPATH is $ORIGIN, its own directory, wherever it's run from.
    // ld.lld writes RUNPATH (not RPATH), which LD_LIBRARY_PATH comes
    // before. Only then: a program with none keeps the line it had, since
    // a RUNPATH of $ORIGIN would have the loader take a libc.so.6 that
    // happens to be beside any program first.
    if (copied) {
        array_add(&argv, str("-rpath"));
        array_add(&argv, str("$ORIGIN"));
    }
    return argv;
}

Array<String> link_command_macos(Arena *a, Array<String> rig_files, String sdk, String sdk_version,
                                 Array<String> objects, Array<Link_Library> libraries, String output) {
    (void)a;  // as the other platforms' commands take it; nothing here is made in it
    Array<String> argv = {};
    array_add(&argv, rig_files[0]);
    array_add(&argv, str("-arch"));
    array_add(&argv, str("arm64"));
    // The oldest macOS the program runs on, and the SDK it's built against,
    // which the program records (LC_BUILD_VERSION).
    array_add(&argv, str("-platform_version"));
    array_add(&argv, str("macos"));
    array_add(&argv, str(MACOS_OLDEST));
    array_add(&argv, sdk_version);
    // The SDK's directory, where -lSystem and every system library is
    // found, as its usr/lib/*.tbd stubs: a Mac's own libraries are in the
    // dyld shared cache, not on disk.
    array_add(&argv, str("-syslibroot"));
    array_add(&argv, sdk);
    array_add(&argv, str("-o"));
    array_add(&argv, output);
    for (s64 i = 0; i < objects.count; i++) array_add(&argv, objects[i]);
    bool copied = false;
    for (s64 i = 0; i < libraries.count; i++) {
        if (libraries[i].copy_as.count) copied = true;
        array_add(&argv, libraries[i].file);
    }
    array_add(&argv, str("-lSystem"));
    if (copied) {
        array_add(&argv, str("-rpath"));
        array_add(&argv, str("@executable_path"));
    }
    return argv;
}

String macos_sdk_said(String said) {
    s64 start = 0, end = said.count;
    while (start < end && (said.data[start] == ' ' || said.data[start] == '\t' || said.data[start] == '\n' ||
                           said.data[start] == '\r')) {
        start++;
    }
    while (end > start && (said.data[end - 1] == ' ' || said.data[end - 1] == '\t' || said.data[end - 1] == '\n' ||
                           said.data[end - 1] == '\r')) {
        end--;
    }
    return string_slice(said, start, end - start);
}

String macos_sdk_message(Arena *a, String said) {
    return string_printf(a,
                         "rig needs Apple's Command Line Tools to link on macOS; install them with xcode-select "
                         "--install (xcrun said: " STR_FMT ")",
                         STR_ARG(macos_sdk_said(said)));
}

// Runs a linker's command line. False with `error` set to why it couldn't
// start, or to its own output when it failed.
static bool run_linker(Arena *a, Array<String> argv, String *error) {
    Process_Result result = {};
    if (!os_run(a, argv, &result)) {
        *error = string_printf(a, "couldn't run " STR_FMT ": " STR_FMT, STR_ARG(argv[0]), STR_ARG(os_error_message(a)));
        return false;
    }
    if (result.exit_code != 0) {
        // lld-link and ld.lld write their errors to stderr; stdout is taken
        // too, so that nothing a linker prints is lost. A \r before a \n
        // goes: lld-link on Windows ends its lines with \r\n, and rig prints
        // the text through the C runtime, which on Windows turns \n into
        // \r\n itself, so its lines would end in \r\r\n.
        String both = string_printf(a, STR_FMT STR_FMT, STR_ARG(result.out), STR_ARG(result.err));
        u8 *text = (u8 *)arena_alloc(a, both.count ? both.count : 1, 1);
        s64 n = 0;
        for (s64 i = 0; i < both.count; i++) {
            if (both.data[i] == '\r' && i + 1 < both.count && both.data[i + 1] == '\n') continue;
            text[n++] = both.data[i];
        }
        *error = {text, n};
        return false;
    }
    return true;
}
