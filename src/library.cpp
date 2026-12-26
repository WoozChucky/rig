// library.cpp: finding a library's files, and reading DLLs, archives and
// ELF files for what linking them needs (see library.h).

#include "library.h"
#include "link.h"

// ---------------------------------------------------------------------------
// Finding the files

Library_Host library_host_rules(Arena *a) {
    Library_Host host = {};
    host.windows = HOST_IS_WINDOWS;
    host.macos = HOST_IS_MACOS;
    if (HOST_IS_WINDOWS) {
        host.system_directory = os_system_directory(a);
    } else if (!HOST_IS_MACOS) {
        host.linux_directories = linux_libc_candidates();
    }
#ifdef __APPLE__
    // Without the SDK no system library is found: sdk_error says why, at
    // each #system_library, and linking says it too.
    String version = {};
    if (!macos_sdk(a, &host.sdk, &version, &host.sdk_error)) host.sdk = {};
#endif
    return host;
}

// `path` as the host opens it: itself when it's absolute, else after
// `directory`. On Windows that's path_absolute's, whose ".." the system
// takes away by the text too; on Linux `path` is joined as it is, its ".."
// left for the system to follow, as it does when rig opens the file by the
// relative path (os_absolute_path says why).
static String opened_path(Arena *a, String directory, String path) {
    if (HOST_IS_WINDOWS) return path_absolute(a, directory, path, true);
    if (path.count > 0 && path.data[0] == '/') return path;
    return path_join(a, directory, path);
}

// Whether `path` is a file and an import library. One that can't be read
// is taken for a static library: the linker then says what's wrong with it.
// The file is read whole into an arena of its own, freed before returning,
// so a large static library's bytes aren't kept through the build.
static bool file_is_import_library(String path) {
    Arena scratch = arena_make();
    String bytes = {};
    bool import = os_read_file(&scratch, path, &bytes) && is_import_library(bytes);
    arena_free(&scratch);
    return import;
}

// The first bytes of a file, os_read_file_parts' context in is_elf_file.
struct File_Start {
    u8 bytes[4];
    s64 count;
};

// Takes a part's bytes until there are four, then stops the reading.
static bool take_file_start(void *context, String part) {
    File_Start *start = (File_Start *)context;
    for (s64 i = 0; i < part.count && start->count < 4; i++) start->bytes[start->count++] = part.data[i];
    return start->count < 4;
}

// Whether the file starts as ELF does, "\x7fELF". Only its first part is
// read, so a big library (libLLVM.so's hundreds of megabytes) costs no more
// than a small one. *read says whether its first bytes could be read: one
// that can't be (EACCES, EIO) isn't taken for ELF either, but says nothing
// of what it is, where an empty file's bytes do.
static bool is_elf_file(String path, bool *read) {
    File_Start start = {};
    *read = os_read_file_parts(path, take_file_start, &start) || start.count == 4;
    return start.count == 4 && memcmp(start.bytes, "\x7f" "ELF", 4) == 0;
}

void library_find(Arena *a, const Library_Host *host, String written_base, String current_directory,
                  Library_Files *files) {
    *files = {};
    String static_name, dynamic_name;
    if (host->windows) {
        static_name = string_printf(a, STR_FMT ".lib", STR_ARG(written_base));
        dynamic_name = string_printf(a, STR_FMT ".dll", STR_ARG(written_base));
    } else {
        // Linux's names put lib before the last name: lib/raylib's are
        // lib/libraylib.a and lib/libraylib.so. written_base is the host's
        // path, as load_path made it, so its last name is split at the
        // host's separators: on Linux only '/', and on Windows, where Linux's
        // rules are only tested, '\' too, as a module's library there is
        // ...\modules\foo\lib\foo with no '/' at all.
        String base = path_last_name(written_base, HOST_IS_WINDOWS);
        String directory = string_slice(written_base, 0, written_base.count - base.count);
        // macOS's are lib/libraylib.a and lib/libraylib.dylib.
        static_name = string_printf(a, STR_FMT "lib" STR_FMT ".a", STR_ARG(directory), STR_ARG(base));
        dynamic_name = string_printf(a, STR_FMT "lib" STR_FMT "%s", STR_ARG(directory), STR_ARG(base),
                                     host->macos ? ".dylib" : ".so");
    }
    array_add(&files->looked, static_name);
    array_add(&files->looked, dynamic_name);

    String static_path = opened_path(a, current_directory, static_name);
    String dynamic_path = opened_path(a, current_directory, dynamic_name);
    if (os_is_file(static_path)) {
        // Windows: a .lib may be the DLL's import library, as Visual Studio
        // and lld-link write one beside a DLL. That one is no static library:
        // the library is then the DLL's, linked dynamically.
        if (host->windows && file_is_import_library(static_path)) {
            files->import_library = true;
        } else {
            files->static_file = static_path;
        }
    }
    if (os_is_file(dynamic_path)) {
        // Linux: a libBASE.so that isn't ELF is no shared library rig can
        // link or copy (library.h). A #run still tries it, and the loader
        // says why it can't load it. One that can't be read is taken as it
        // is, its copy saying why with the system's reason (link.cpp), as
        // a #run's loader does.
        bool read = true;
        files->not_elf = !host->windows && !host->macos && !is_elf_file(dynamic_path, &read) && read;
        if (!files->not_elf) files->dynamic_file = dynamic_path;
        files->run_file = dynamic_path;
    }
}

// Whether `name` is "libNAME.so.N", `prefix` being "libNAME.so.", with N
// one or more digits, in *number.
static bool numbered_library(String name, String prefix, String *number) {
    if (name.count <= prefix.count || !string_eq(string_slice(name, 0, prefix.count), prefix)) return false;
    *number = string_slice(name, prefix.count, name.count - prefix.count);
    for (s64 i = 0; i < number->count; i++) {
        if (number->data[i] < '0' || number->data[i] > '9') return false;
    }
    return true;
}

// Whether the digits `x` are a higher number than the digits `y`, compared
// as numbers of any length: with no leading zeros, a longer one is higher,
// and one as long is compared digit by digit.
static bool higher_number(String x, String y) {
    while (x.count > 1 && x.data[0] == '0') x = string_slice(x, 1, x.count - 1);
    while (y.count > 1 && y.data[0] == '0') y = string_slice(y, 1, y.count - 1);
    if (x.count != y.count) return x.count > y.count;
    return memcmp(x.data, y.data, (size_t)x.count) > 0;
}

// The highest libNAME.so.N in `directory` (`prefix` being "libNAME.so."),
// its path; empty when there's none, or the directory can't be read.
static String highest_numbered(Arena *a, String directory, String prefix) {
    Array<String> names = {};
    String best = {}, best_number = {};
    if (os_list_directory(a, directory, &names)) {
        for (s64 i = 0; i < names.count; i++) {
            String number = {};
            if (!numbered_library(names[i], prefix, &number)) continue;
            String path = path_join(a, directory, names[i]);
            if (!os_is_file(path)) continue;
            if (best.count == 0 || higher_number(number, best_number)) {
                best = path;
                best_number = number;
            }
        }
    }
    array_free(&names);
    return best;
}

// The SDK's stub at `path`, when it's there, as the dynamic file of
// *files. A #run loads the file the stub's install name names, which dlopen
// finds in the system's shared cache, though no such file is on disk. A
// stub that can't be read, or names none, leaves run_file empty, and a #run
// says so (interp_no_run_file).
static void take_stub(Arena *a, String path, Library_Files *files) {
    if (!os_is_file(path)) return;
    files->dynamic_file = path;
    String text = {};
    if (os_read_file(a, path, &text)) files->run_file = tbd_install_name(text);
}

void system_library_find(Arena *a, const Library_Host *host, String name, Library_Files *files) {
    *files = {};
    if (host->windows) {
        // The message names Windows' path, with Windows' separator, whatever
        // the host; the file is opened by the host's.
        String file = string_printf(a, STR_FMT ".dll", STR_ARG(name));
        array_add(&files->looked, string_printf(a, STR_FMT "\\" STR_FMT, STR_ARG(host->system_directory),
                                                STR_ARG(file)));
        String path = path_join(a, host->system_directory, file);
        if (os_is_file(path)) {
            files->dynamic_file = path;
            files->run_file = path;
        }
        return;
    }
    if (host->macos) {
        String file = string_printf(a, "lib" STR_FMT ".tbd", STR_ARG(name));
        array_add(&files->looked, file);
        String path = path_join(a, path_join(a, path_join(a, host->sdk, str("usr")), str("lib")), file);
        if (host->sdk.count) take_stub(a, path, files);
        return;
    }
    String plain = string_printf(a, "lib" STR_FMT ".so", STR_ARG(name));
    String prefix = string_printf(a, "lib" STR_FMT ".so.", STR_ARG(name));
    array_add(&files->looked, plain);
    array_add(&files->looked, string_printf(a, "lib" STR_FMT ".so.N", STR_ARG(name)));
    for (s64 i = 0; i < host->linux_directories.count; i++) {
        String directory = host->linux_directories.data[i];
        String path = path_join(a, directory, plain);
        if (os_is_file(path)) {
            files->dynamic_file = path;
            // One that can't be read isn't taken for a script: a #run
            // tries it, and the loader says why it can't be read, with the
            // system's reason, as library_find's does.
            bool read = true;
            bool elf = is_elf_file(path, &read);
            files->run_file = elf || !read ? path : highest_numbered(a, directory, prefix);
            return;
        }
        String numbered = highest_numbered(a, directory, prefix);
        if (numbered.count) {
            files->dynamic_file = numbered;
            files->run_file = numbered;
            return;
        }
    }
}

void system_framework_find(Arena *a, const Library_Host *host, String name, Library_Files *files) {
    *files = {};
    array_add(&files->looked, string_printf(a, STR_FMT "/System/Library/Frameworks/" STR_FMT ".framework/" STR_FMT
                                            ".tbd", STR_ARG(host->sdk), STR_ARG(name), STR_ARG(name)));
    if (!host->macos || !host->sdk.count) return;
    String path = host->sdk;
    const char *directories[] = {"System", "Library", "Frameworks"};
    for (const char *directory : directories) path = path_join(a, path, str(directory));
    path = path_join(a, path, string_printf(a, STR_FMT ".framework", STR_ARG(name)));
    take_stub(a, path_join(a, path, string_printf(a, STR_FMT ".tbd", STR_ARG(name))), files);
}

String tbd_install_name(String text) {
    // A stub is YAML, one key to a line; a document's own keys start at
    // the line's start. Its later documents are the libraries it
    // re-exports, so the first install-name is its own.
    static const char key[] = "install-name:";
    const s64 key_count = (s64)sizeof key - 1;
    for (s64 at = 0; at < text.count;) {
        s64 end = at;
        while (end < text.count && text.data[end] != '\n') end++;
        String line = string_slice(text, at, end - at);
        if (line.count >= key_count && memcmp(line.data, key, (size_t)key_count) == 0) {
            s64 first = key_count, last = line.count;
            while (first < last && (line.data[first] == ' ' || line.data[first] == '\t')) first++;
            while (last > first && (line.data[last - 1] == ' ' || line.data[last - 1] == '\t' ||
                                    line.data[last - 1] == '\r')) {
                last--;
            }
            char quote = (char)line.data[first];
            if (last - first >= 2 && (quote == '\'' || quote == '"') && line.data[last - 1] == quote) {
                first++;
                last--;
            }
            return string_slice(line, first, last - first);
        }
        at = end + 1;
    }
    return {};
}

String library_looked_text(Arena *a, const Library_Host *host, const Library_Files *files, bool system) {
    String text = string_list(a, files->looked, " and ");
    if (system && host->macos) {
        return string_printf(a, STR_FMT " in " STR_FMT "/usr/lib", STR_ARG(text), STR_ARG(host->sdk));
    }
    if (system && !host->windows) {
        String directories = string_list(a, host->linux_directories, " and ");
        text = string_printf(a, STR_FMT " in " STR_FMT, STR_ARG(text), STR_ARG(directories));
    }
    return text;
}

// ---------------------------------------------------------------------------
// Reading files' bytes. Every number is read through file_number, which
// refuses a place past the end; places are u64, and every number added to
// one is at most 32 bits, or checked against the file's size first, so no
// sum wraps.

// The little-endian number of `size` bytes at `at` in `bytes`, in *value.
// False when any of its bytes is past the end.
static bool file_number(String bytes, u64 at, int size, u64 *value) {
    if (at > (u64)bytes.count || (u64)bytes.count - at < (u64)size) return false;
    u64 v = 0;
    for (int i = size - 1; i >= 0; i--) v = v << 8 | bytes.data[at + (u64)i];
    *value = v;
    return true;
}

// The zero-terminated string at `at` in `bytes`, without its zero, in
// *text, pointing into `bytes`. False when no zero comes before the end.
static bool file_text(String bytes, u64 at, String *text) {
    if (at >= (u64)bytes.count) return false;
    u64 end = at;
    while (end < (u64)bytes.count && bytes.data[end] != 0) end++;
    if (end == (u64)bytes.count) return false;
    *text = string_slice(bytes, (s64)at, (s64)(end - at));
    return true;
}

// ---------------------------------------------------------------------------
// A DLL's exports, as scripts/def_from_dll.ps1 reads them, which says what
// each place holds.
//
// The DOS header's e_lfanew, at 0x3C, is where "PE\0\0" is. The 20-byte
// COFF header after it has the machine (at 0), the number of sections (2),
// the optional header's size (16) and the characteristics (18), which say
// whether the file is a DLL (IMAGE_FILE_DLL, 0x2000). The optional header
// follows it: PE32+'s starts with 0x20B, has the number of data directories
// at 108, and the first of them, the export directory's RVA and size, at
// 112. The section table follows the optional header, 40 bytes a section.

// IMAGE_FILE_DLL and IMAGE_SCN_MEM_EXECUTE, which windows.h names as
// macros, so these are named otherwise.
static const u64 PE_FILE_DLL = 0x2000;
static const u64 PE_SECTION_EXECUTE = 0x20000000;

// A PE file and where its section table is.
struct Pe_File {
    String bytes;
    u64 sections;       // the section table's place in the file
    u64 section_count;  // all of whose entries are in the file
};

// The section holding the RVA `rva`, its entry's place in *entry: the one
// whose RVA (at 12) and size, the larger of its sizes in memory (8) and in
// the file (16), cover it. False when none does.
static bool pe_section(const Pe_File *pe, u64 rva, u64 *entry) {
    for (u64 i = 0; i < pe->section_count; i++) {
        u64 at = pe->sections + 40 * i, start = 0, virtual_size = 0, raw_size = 0;
        file_number(pe->bytes, at + 12, 4, &start);
        file_number(pe->bytes, at + 8, 4, &virtual_size);
        file_number(pe->bytes, at + 16, 4, &raw_size);
        u64 size = virtual_size > raw_size ? virtual_size : raw_size;
        if (rva >= start && rva < start + size) {
            *entry = at;
            return true;
        }
    }
    return false;
}

// Where the RVA `rva` is in the file: its offset in its section, after the
// section's place in the file (at 20). False when no section holds it, or
// it's in the section's tail that the file has no bytes of (past its size
// in the file, at 16), which the loader fills with zeros: the file's bytes
// at that place are whatever follows the section's. A place past the
// file's end is refused when it's read.
static bool pe_place(const Pe_File *pe, u64 rva, u64 *place) {
    u64 entry = 0, start = 0, raw_size = 0, file_offset = 0;
    if (!pe_section(pe, rva, &entry)) return false;
    file_number(pe->bytes, entry + 12, 4, &start);
    file_number(pe->bytes, entry + 16, 4, &raw_size);
    file_number(pe->bytes, entry + 20, 4, &file_offset);
    if (rva - start >= raw_size) return false;
    *place = rva - start + file_offset;
    return true;
}

// The `size`-byte number at the RVA `rva`.
static bool pe_number(const Pe_File *pe, u64 rva, int size, u64 *value) {
    u64 place = 0;
    return pe_place(pe, rva, &place) && file_number(pe->bytes, place, size, value);
}

bool dll_exports(Arena *a, String bytes, Array<Dll_Export> *exports, String *why) {
    s64 first = exports->count;
    u64 mz = 0, pe_at = 0, signature = 0, machine = 0, section_count = 0, optional_size = 0,
        characteristics = 0, magic = 0;
    bool headers = file_number(bytes, 0, 2, &mz) && mz == 0x5A4D &&  // "MZ"
                   file_number(bytes, 0x3C, 4, &pe_at) && file_number(bytes, pe_at, 4, &signature) &&
                   signature == 0x00004550 &&  // "PE\0\0"
                   file_number(bytes, pe_at + 4, 2, &machine) && machine == 0x8664 &&
                   file_number(bytes, pe_at + 6, 2, &section_count) &&
                   file_number(bytes, pe_at + 20, 2, &optional_size) &&
                   file_number(bytes, pe_at + 22, 2, &characteristics) && (characteristics & PE_FILE_DLL) &&
                   file_number(bytes, pe_at + 24, 2, &magic) && magic == 0x20B;
    Pe_File pe = {bytes, pe_at + 24 + optional_size, section_count};
    // The whole section table must be in the file.
    if (headers) headers = pe.sections + 40 * section_count <= (u64)bytes.count;
    if (!headers) {
        *why = str("isn't a 64-bit Windows DLL");
        return false;
    }

    // No export directory, which a DLL may lack: it exports nothing.
    u64 optional = pe_at + 24, directories = 0, directory = 0, directory_size = 0;
    if (optional_size < 120 || !file_number(bytes, optional + 108, 4, &directories) || directories < 1) return true;
    file_number(bytes, optional + 112, 4, &directory);
    file_number(bytes, optional + 116, 4, &directory_size);
    if (directory == 0) return true;

    // The export directory: the number of functions (at 20) and of names
    // (24), and the RVAs of the table of functions (28), of names (32) and
    // of ordinals (36). The i-th name's function is the one at its
    // ordinal.
    u64 function_count = 0, name_count = 0, functions = 0, names = 0, ordinals = 0;
    bool ok = pe_number(&pe, directory + 20, 4, &function_count) && pe_number(&pe, directory + 24, 4, &name_count) &&
              pe_number(&pe, directory + 28, 4, &functions) && pe_number(&pe, directory + 32, 4, &names) &&
              pe_number(&pe, directory + 36, 4, &ordinals);
    for (u64 i = 0; ok && i < name_count; i++) {
        u64 name_rva = 0, name_place = 0, ordinal = 0, function = 0, entry = 0, flags = 0;
        String name = {};
        ok = pe_number(&pe, names + 4 * i, 4, &name_rva) && pe_place(&pe, name_rva, &name_place) &&
             file_text(bytes, name_place, &name) && name.count > 0 && pe_number(&pe, ordinals + 2 * i, 2, &ordinal) &&
             ordinal < function_count && pe_number(&pe, functions + 4 * ordinal, 4, &function);
        if (!ok) break;
        // A function inside the export directory is a forwarder's name,
        // "NTDLL.RtlAllocateHeap": code, which the loader finds in the
        // other DLL. Any other is in a section, executable or not.
        bool forwarded = function >= directory && function < directory + directory_size;
        bool is_data = false;
        if (!forwarded) {
            ok = pe_section(&pe, function, &entry) && file_number(bytes, entry + 36, 4, &flags);
            is_data = !(flags & PE_SECTION_EXECUTE);
        }
        if (ok) array_add(exports, Dll_Export{string_copy(a, name), is_data});
    }
    if (!ok) {
        exports->count = first;
        *why = str("is a DLL whose export table is damaged");
        return false;
    }
    return true;
}

String import_definition(Arena *a, String dll_name, Array<Dll_Export> exports) {
    String text = string_printf(a, "LIBRARY \"" STR_FMT "\"\nEXPORTS\n", STR_ARG(dll_name));
    for (s64 i = 0; i < exports.count; i++) {
        String name = exports.data[i].name;
        bool quotable = true;
        for (s64 j = 0; j < name.count; j++) {
            if (name.data[j] == '"') quotable = false;
        }
        if (!quotable) continue;
        text = string_printf(a, STR_FMT "    \"" STR_FMT "\"%s\n", STR_ARG(text), STR_ARG(name),
                             exports.data[i].is_data ? " DATA" : "");
    }
    return text;
}

// ---------------------------------------------------------------------------
// Archives. "!<arch>\n", then each member: a 60-byte header, its name (16
// bytes), date, owner, group and mode, its size in decimal (10 bytes, at
// 48) padded with spaces, and "`\n" (at 58), then its bytes, then a '\n'
// when their count is odd, so the next header starts at an even place.

bool is_import_library(String bytes) {
    if (bytes.count < 8 || memcmp(bytes.data, "!<arch>\n", 8) != 0) return false;
    u64 count = (u64)bytes.count;
    for (u64 at = 8; at < count;) {
        if (count - at < 60) return false;
        const u8 *header = bytes.data + at;
        if (header[58] != '`' || header[59] != '\n') return false;
        u64 size = 0;
        int digits = 0;
        for (int i = 48; i < 58 && header[i] >= '0' && header[i] <= '9'; i++, digits++) {
            size = size * 10 + (u64)(header[i] - '0');
        }
        if (digits == 0) return false;
        for (int i = 48 + digits; i < 58; i++) {
            if (header[i] != ' ') return false;
        }
        u64 data = at + 60;
        if (size > count - data) return false;
        // A linker member's name is '/' and something that isn't a digit:
        // "/" (the symbol tables), "//" (the long names), "/<ECSYMBOLS>/".
        // "/123" is an object's long name, at 123 in "//".
        bool linker_member = header[0] == '/' && !(header[1] >= '0' && header[1] <= '9');
        u64 sig1 = 0, sig2 = 0, version = 0;
        if (!linker_member && size >= 20) {
            file_number(bytes, data, 2, &sig1);
            file_number(bytes, data + 2, 2, &sig2);
            file_number(bytes, data + 4, 2, &version);
            if (sig1 == 0 && sig2 == 0xFFFF && version == 0) return true;
        }
        at = data + size + (size & 1);
    }
    return false;
}

// ---------------------------------------------------------------------------
// ELF. The 64-byte header: "\x7fELF", the class (at 4, 2 for 64 bits), the
// byte order (5, 1 for little-endian), and the program headers' place
// (32), size (54) and number (56). Each program header: its type (at 0;
// PT_LOAD 1, PT_DYNAMIC 2), and its place in the file (8), its address in
// memory (16) and its size in the file (32). The dynamic section is a list
// of 16-byte entries, a tag and a value, ended by DT_NULL (0): DT_STRTAB
// (5) is the string table's address, and DT_SONAME (14) the SONAME's
// place in it.

// With ELF_ before them: <elf.h>, which a Linux build may include, has
// macros of the plain names.
static const u64 ELF_PT_LOAD = 1, ELF_PT_DYNAMIC = 2;
static const u64 ELF_DT_NULL = 0, ELF_DT_STRTAB = 5, ELF_DT_SONAME = 14;

bool elf_soname(Arena *a, String bytes, String *soname, bool *named) {
    if (bytes.count < 64 || memcmp(bytes.data, "\x7f" "ELF", 4) != 0 || bytes.data[4] != 2 || bytes.data[5] != 1) {
        return false;
    }
    *soname = {};
    *named = false;
    u64 headers = 0, header_size = 0, header_count = 0;
    file_number(bytes, 32, 8, &headers);
    file_number(bytes, 54, 2, &header_size);
    file_number(bytes, 56, 2, &header_count);
    if (headers > (u64)bytes.count || header_size < 56) return true;

    // The dynamic section's entries: the string table's address and the
    // SONAME's place in it.
    u64 strtab = 0, name_at = 0;
    bool has_strtab = false, has_soname = false;
    for (u64 i = 0; i < header_count; i++) {
        u64 at = headers + header_size * i, type = 0, place = 0, size = 0;
        if (!file_number(bytes, at, 4, &type) || type != ELF_PT_DYNAMIC) continue;
        if (!file_number(bytes, at + 8, 8, &place) || !file_number(bytes, at + 32, 8, &size)) continue;
        if (place > (u64)bytes.count) continue;
        for (u64 entry = 0; entry + 16 <= size; entry += 16) {
            u64 tag = 0, value = 0;
            if (!file_number(bytes, place + entry, 8, &tag) || tag == ELF_DT_NULL) break;
            if (!file_number(bytes, place + entry + 8, 8, &value)) break;
            if (tag == ELF_DT_STRTAB) {
                strtab = value;
                has_strtab = true;
            }
            if (tag == ELF_DT_SONAME) {
                name_at = value;
                has_soname = true;
            }
        }
        break;
    }
    if (!has_strtab || !has_soname || name_at > (u64)bytes.count) return true;

    // The string table's place in the file: through the PT_LOAD whose part
    // of the file is mapped at its address.
    for (u64 i = 0; i < header_count; i++) {
        u64 at = headers + header_size * i, type = 0, place = 0, address = 0, size = 0;
        if (!file_number(bytes, at, 4, &type) || type != ELF_PT_LOAD) continue;
        if (!file_number(bytes, at + 8, 8, &place) || !file_number(bytes, at + 16, 8, &address) ||
            !file_number(bytes, at + 32, 8, &size)) {
            continue;
        }
        if (strtab < address || strtab - address >= size) continue;
        // Each part is at most the file's size, so the sum can't wrap.
        if (strtab - address > (u64)bytes.count || place > (u64)bytes.count) return true;
        String name = {};
        if (file_text(bytes, strtab - address + place + name_at, &name)) {
            *soname = string_copy(a, name);
            *named = true;
        }
        return true;
    }
    return true;
}

// ---------------------------------------------------------------------------
// A Mach-O dylib's install name. A 64-bit Mach-O starts with MH_MAGIC_64,
// 0xFEEDFACF, little-endian; its 32-byte header has the number of load
// commands at 16 and their size at 20, and they follow it, each starting
// with its cmd and cmdsize. LC_ID_DYLIB (0xD) gives, at 8, the offset of
// its name in the command. A universal file starts with FAT_MAGIC,
// 0xCAFEBABE, big-endian, then the number of slices, then a 20-byte
// fat_arch for each: cputype, cpusubtype, offset, size, align.

static const u64 MACHO_MAGIC_64 = 0xFEEDFACF;
static const u64 MACHO_FAT_MAGIC = 0xCAFEBABE;
static const u64 MACHO_CPU_ARM64 = 0x0100000C;
static const u64 MACHO_LC_ID_DYLIB = 0xD;
static const u64 MACHO_LC_SEGMENT_64 = 0x19;

// The big-endian u32 at `at` in `bytes`, in *value. False past the end.
static bool file_number_be32(String bytes, u64 at, u64 *value) {
    if (at > (u64)bytes.count || (u64)bytes.count - at < 4) return false;
    *value = (u64)bytes.data[at] << 24 | (u64)bytes.data[at + 1] << 16 | (u64)bytes.data[at + 2] << 8 |
             (u64)bytes.data[at + 3];
    return true;
}

// A thin 64-bit Mach-O's install name (macho_install_name).
static bool thin_install_name(Arena *a, String bytes, String *name, bool *named) {
    u64 magic = 0, count = 0, size = 0;
    if (!file_number(bytes, 0, 4, &magic) || magic != MACHO_MAGIC_64) return false;
    if (!file_number(bytes, 16, 4, &count) || !file_number(bytes, 20, 4, &size)) return false;
    if ((u64)bytes.count < 32 || (u64)bytes.count - 32 < size) return false;
    *name = {};
    *named = false;
    u64 at = 32, end = 32 + size;
    for (u64 i = 0; i < count; i++) {
        u64 cmd = 0, cmd_size = 0;
        if (end - at < 8 || !file_number(bytes, at, 4, &cmd) || !file_number(bytes, at + 4, 4, &cmd_size)) {
            return false;
        }
        if (cmd_size < 8 || cmd_size > end - at) return false;
        if (cmd == MACHO_LC_ID_DYLIB) {
            u64 offset = 0;
            String text = {};
            String command = string_slice(bytes, (s64)at, (s64)cmd_size);
            if (file_number(command, 8, 4, &offset) && offset >= 12 && file_text(command, offset, &text)) {
                *name = string_copy(a, text);
                *named = true;
            }
        }
        at += cmd_size;
    }
    return true;
}

bool macho_install_name(Arena *a, String bytes, String *name, bool *named) {
    u64 magic = 0;
    if (!file_number_be32(bytes, 0, &magic)) return false;
    if (magic != MACHO_FAT_MAGIC) return thin_install_name(a, bytes, name, named);
    u64 count = 0;
    if (!file_number_be32(bytes, 4, &count)) return false;
    for (u64 i = 0; i < count; i++) {
        u64 entry = 8 + 20 * i, cputype = 0, offset = 0, size = 0;
        if (!file_number_be32(bytes, entry, &cputype) || !file_number_be32(bytes, entry + 8, &offset) ||
            !file_number_be32(bytes, entry + 12, &size)) {
            return false;
        }
        if (cputype != MACHO_CPU_ARM64) continue;
        if (offset > (u64)bytes.count || (u64)bytes.count - offset < size) return false;
        return thin_install_name(a, string_slice(bytes, (s64)offset, (s64)size), name, named);
    }
    return false;
}

// ---------------------------------------------------------------------------
// A program's size in memory. A PE's header has it, SizeOfImage, 80 bytes
// after its "PE\0\0". A Mach-O's is from its __TEXT segment's address to
// where its last segment ends: an LC_SEGMENT_64 has its segment's name at 8,
// its address at 24 and its size in memory at 32. The one before __TEXT,
// __PAGEZERO, only keeps the addresses under 4 GiB unused.

s64 program_image_size(String bytes) {
    u64 pe_at = 0, magic = 0, count = 0, size = 0;
    if (file_number(bytes, 0, 2, &magic) && magic == 0x5A4D) {  // "MZ"
        if (!file_number(bytes, 0x3C, 4, &pe_at) || !file_number(bytes, pe_at, 4, &magic)) return 0;
        return magic == 0x00004550 && file_number(bytes, pe_at + 80, 4, &size) ? (s64)size : 0;  // "PE\0\0"
    }
    if (!file_number(bytes, 0, 4, &magic) || magic != MACHO_MAGIC_64 || !file_number(bytes, 16, 4, &count)) return 0;
    u64 at = 32, start = 0, end = 0;
    for (u64 i = 0; i < count; i++) {
        u64 cmd = 0, cmd_size = 0, address = 0;
        if (!file_number(bytes, at, 4, &cmd) || !file_number(bytes, at + 4, 4, &cmd_size) || cmd_size < 8) return 0;
        if (cmd == MACHO_LC_SEGMENT_64) {
            if (!file_number(bytes, at + 24, 8, &address) || !file_number(bytes, at + 32, 8, &size)) return 0;
            if (memcmp(bytes.data + at + 8, "__TEXT", 7) == 0) start = address;
            end = address + size;  // the linker puts them in order
        }
        at += cmd_size;
    }
    return (s64)(end - start);
}
