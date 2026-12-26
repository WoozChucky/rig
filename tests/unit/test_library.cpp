// test_library.cpp: finding a library's files (spec 7.6, 10.6), and reading
// what Rig needs of them: a DLL's export table, the .def text an import
// library is made from, whether a .lib is an import library, an ELF
// file's SONAME, and a linked program's size in memory (library.h). Each rule is tested on both hosts, by the
// Library_Host it's given, over files the tests write under
// .build/tests/library/NAME/; the DLLs, archives and ELF files they read are
// made here, byte by byte, so no tool of either system is needed but where
// a test says so.

#include "test.h"

#ifndef _WIN32
#include <unistd.h>  // symlink
#endif

// .build/tests/library/NAME, emptied of what an earlier run left and made
// again, as an absolute path in the host's form, for a test's files.
static String library_test_directory(Arena *a, const char *name) {
    String relative = string_printf(a, ".build/tests/library/%s", name);
    os_remove_tree(relative);
    CHECK(os_make_directories(relative));
    return path_absolute(a, os_current_directory(a), relative, HOST_IS_WINDOWS);
}

// `relative` under `dir`, in the host's form: where library_find says a
// file is.
static String library_test_path(Arena *a, String dir, const char *relative) {
    return path_absolute(a, dir, str(relative), HOST_IS_WINDOWS);
}

// `path` with '/' for each '\': an absolute path that Linux's rules split
// at its separators, on either host, since Windows takes '/' for one too.
static String library_test_slashes(Arena *a, String path) {
    String copy = string_copy(a, path);
    for (s64 i = 0; i < copy.count; i++) {
        if (copy.data[i] == '\\') ((u8 *)copy.data)[i] = '/';
    }
    return copy;
}

// A directory rig could run in that holds none of a test's files, for
// finding them by absolute paths.
static String library_test_elsewhere() {
    return str(HOST_IS_WINDOWS ? "C:\\nonexistent" : "/nonexistent");
}

// Writes `bytes` to `relative` under `dir`, making its directories.
static void library_test_write(Arena *a, String dir, const char *relative, String bytes) {
    String path = library_test_path(a, dir, relative);
    s64 end = path.count;
    while (end > 0 && path.data[end - 1] != '/' && path.data[end - 1] != '\\') end--;
    CHECK(os_make_directories(string_slice(path, 0, end - 1)));
    CHECK(os_write_file(path, bytes));
}

// `value`'s low `size` bytes at `at`, least significant first, as PE and
// ELF files on x64 hold their numbers.
static void put_le(u8 *at, u64 value, int size) {
    for (int i = 0; i < size; i++) at[i] = (u8)(value >> (8 * i));
}

// ---------------------------------------------------------------------------
// Archives, as lld-link /lib writes them: "!<arch>\n", then each member's
// 60-byte header (its name, then decimal fields, its size at 48) and its
// bytes, padded to an even length.

static void add_archive_member(Array<u8> *out, const char *name, String data) {
    char header[61];
    snprintf(header, sizeof header, "%-16s%-12s%-6s%-6s%-8s%-10lld`\n", name, "0", "0", "0", "644",
             (long long)data.count);
    for (int i = 0; i < 60; i++) array_add(out, (u8)header[i]);
    for (s64 i = 0; i < data.count; i++) array_add(out, data.data[i]);
    if (data.count % 2) array_add(out, (u8)'\n');
}

static String archive_bytes(Arena *a, Array<u8> *bytes) {
    String s = string_copy(a, {bytes->data, bytes->count});
    array_free(bytes);
    return s;
}

// The 20-byte header every object of an import library starts with
// (IMPORT_OBJECT_HEADER), with its names after it: sig1 0, sig2 0xFFFF,
// version `version`, the machine x64. A version other than 0 is no import
// object but an object of another kind with the same two signatures, as
// a /bigobj object's header (version 2) is.
static String import_object(Arena *a, const char *symbol, const char *dll, u16 version) {
    s64 names = (s64)strlen(symbol) + 1 + (s64)strlen(dll) + 1;
    u8 *b = arena_new_array<u8>(a, 20 + names);
    put_le(b + 2, 0xFFFF, 2);
    put_le(b + 4, version, 2);
    put_le(b + 6, 0x8664, 2);
    put_le(b + 12, (u64)names, 4);
    memcpy(b + 20, symbol, strlen(symbol));
    memcpy(b + 20 + strlen(symbol) + 1, dll, strlen(dll));
    return {b, 20 + names};
}

// The start of a first linker member ("/") whose symbol count, big-endian,
// is 65535, then zeros: its first six bytes are an import object's two
// signatures and version 0, and it's as long as an import object's header,
// so only its name keeps it from counting as one.
static String linker_member(Arena *a) {
    u8 *b = arena_new_array<u8>(a, 24);
    b[2] = 0xFF;
    b[3] = 0xFF;
    return {b, 24};
}

// An import library of the kind lld-link writes beside a DLL: a linker
// member, then a short import object for greet_twice from greet.dll.
static String test_import_library(Arena *a) {
    Array<u8> bytes = {};
    for (const char *c = "!<arch>\n"; *c; c++) array_add(&bytes, (u8)*c);
    add_archive_member(&bytes, "/", linker_member(a));
    add_archive_member(&bytes, "greet.dll/", import_object(a, "greet_twice", "greet.dll", 0));
    return archive_bytes(a, &bytes);
}

// ---------------------------------------------------------------------------
// A PE32+ x64 DLL with an export table and nothing else, 0x800 bytes: the
// headers, then .text (executable, RVA 0x1000, in the file at 0x200) and
// .rdata (data, RVA 0x2000, in the file at 0x400), whose start is the
// export directory, then the table of functions, of names and of
// ordinals, then the names. `names` must be in order, as a linker sorts
// them. The functions are listed in the reverse of the names' order, so a
// reader that skips the ordinals gets the wrong functions, and one more,
// exported by ordinal alone, ends the list. A code export points into
// .text, and a forwarded one at its "NTDLL.RtlAllocateHeap", inside the
// export directory. A data one points into .rdata's last 0x200 bytes in
// memory (RVA 0x2400 on), which the file doesn't hold, as a zero-initialised
// global is in the tail lld-link gives .data with no bytes in the file.

enum Test_Export { TEST_EXPORT_CODE, TEST_EXPORT_DATA, TEST_EXPORT_FORWARDED };

static const s64 TEST_DLL_SIZE = 0x800;
static const u32 TEST_DLL_NAMES_RVA_AT = 0x400 + 32;     // in the file: the export directory's AddressOfNames
static const u32 TEST_DLL_ORDINALS_RVA_AT = 0x400 + 36;  // and AddressOfNameOrdinals

static String make_test_dll(Arena *a, const char *const *names, const Test_Export *kinds, s64 count) {
    u8 *b = arena_new_array<u8>(a, TEST_DLL_SIZE);
    b[0] = 'M';
    b[1] = 'Z';
    put_le(b + 0x3C, 0x40, 4);                // e_lfanew: the PE signature's place
    memcpy(b + 0x40, "PE\0\0", 4);
    u8 *coff = b + 0x44;
    put_le(coff + 0, 0x8664, 2);              // Machine: x64
    put_le(coff + 2, 2, 2);                   // NumberOfSections
    put_le(coff + 16, 0xF0, 2);               // SizeOfOptionalHeader
    put_le(coff + 18, 0x2022, 2);             // Characteristics: an executable image, large-address aware, a DLL
    u8 *optional = b + 0x58;
    put_le(optional + 0, 0x20B, 2);           // Magic: PE32+
    put_le(optional + 108, 16, 4);            // NumberOfRvaAndSizes
    u8 *sections = optional + 0xF0;
    memcpy(sections, ".text", 5);
    put_le(sections + 8, 0x200, 4);           // VirtualSize
    put_le(sections + 12, 0x1000, 4);         // VirtualAddress
    put_le(sections + 16, 0x200, 4);          // SizeOfRawData
    put_le(sections + 20, 0x200, 4);          // PointerToRawData
    put_le(sections + 36, 0x60000020, 4);     // code, executable, readable
    memcpy(sections + 40, ".rdata", 6);
    put_le(sections + 48, 0x600, 4);          // bigger in memory than in the file
    put_le(sections + 52, 0x2000, 4);
    put_le(sections + 56, 0x400, 4);
    put_le(sections + 60, 0x400, 4);
    put_le(sections + 76, 0x40000040, 4);     // initialised data, readable

    // RVAs in .rdata are at RVA - 0x2000 + 0x400 in the file.
    u8 *rdata = b + 0x400 - 0x2000;
    u32 functions = 0x2028, name_table = functions + 4 * (u32)(count + 1), ordinals = name_table + 4 * (u32)count;
    u32 cursor = ordinals + 2 * (u32)count;
    u8 *directory = rdata + 0x2000;
    put_le(directory + 16, 1, 4);                    // Base
    put_le(directory + 20, (u64)count + 1, 4);       // NumberOfFunctions
    put_le(directory + 24, (u64)count, 4);           // NumberOfNames
    put_le(directory + 28, functions, 4);
    put_le(directory + 32, name_table, 4);
    put_le(directory + 36, ordinals, 4);
    for (s64 i = 0; i < count; i++) {
        s64 function = count - 1 - i;
        put_le(rdata + ordinals + 2 * i, (u64)function, 2);
        put_le(rdata + name_table + 4 * i, cursor, 4);
        memcpy(rdata + cursor, names[i], strlen(names[i]));
        cursor += (u32)strlen(names[i]) + 1;
        u32 rva = 0;
        if (kinds[i] == TEST_EXPORT_CODE) rva = 0x1000 + 16 * (u32)i;
        if (kinds[i] == TEST_EXPORT_DATA) rva = 0x2400 + 8 * (u32)i;
        if (kinds[i] == TEST_EXPORT_FORWARDED) {
            const char *target = "NTDLL.RtlAllocateHeap";
            rva = cursor;
            memcpy(rdata + cursor, target, strlen(target));
            cursor += (u32)strlen(target) + 1;
        }
        put_le(rdata + functions + 4 * function, rva, 4);
    }
    put_le(rdata + functions + 4 * count, 0x1100, 4);  // the export by ordinal alone
    put_le(directory + 12, cursor, 4);                 // Name: the DLL's
    memcpy(rdata + cursor, "test.dll", 8);
    cursor += 9;
    RIG_ASSERT(cursor < 0x2400);
    put_le(optional + 112, 0x2000, 4);                 // the export directory's RVA
    put_le(optional + 116, cursor - 0x2000, 4);        // and size
    return {b, TEST_DLL_SIZE};
}

// The names and kinds the DLL tests export: a C++ name with '?' and '@',
// a data export, a forwarded one and a code one, in a linker's order.
static const char *const TEST_DLL_NAMES[] = {"?f@@YAXXZ", "greet_counter", "greet_heap", "greet_twice"};
static const Test_Export TEST_DLL_KINDS[] = {TEST_EXPORT_CODE, TEST_EXPORT_DATA, TEST_EXPORT_FORWARDED,
                                             TEST_EXPORT_CODE};

static String test_dll(Arena *a) {
    return make_test_dll(a, TEST_DLL_NAMES, TEST_DLL_KINDS, 4);
}

// ---------------------------------------------------------------------------
// A shared object as small as ELF allows, 0x300 bytes: the header, two
// PT_LOADs, a PT_DYNAMIC at 0x100 in the file, and the string table at
// 0x200 that DT_STRTAB names by its address. The first PT_LOAD maps the
// file's first 0x100 bytes at 0x10000, and so doesn't hold the string
// table; the second maps the rest, from 0x100 in the file, at 0x20000, so
// the table's address is 0x20100, and a reader must find the PT_LOAD that
// holds it and add that one's place in the file. With `soname`, DT_SONAME
// names it in the string table; without, there's none.
static void put_test_segment(u8 *header, u64 type, u64 place, u64 address, u64 size) {
    put_le(header + 0, type, 4);
    put_le(header + 4, 4, 4);         // readable
    put_le(header + 8, place, 8);     // p_offset
    put_le(header + 16, address, 8);  // p_vaddr
    put_le(header + 24, address, 8);  // p_paddr
    put_le(header + 32, size, 8);     // p_filesz
    put_le(header + 40, size, 8);     // p_memsz
    put_le(header + 48, 8, 8);        // p_align
}

static String make_test_elf(Arena *a, const char *soname) {
    u8 *b = arena_new_array<u8>(a, 0x300);
    memcpy(b, "\x7f" "ELF", 4);
    b[4] = 2;                         // ELFCLASS64
    b[5] = 1;                         // little-endian
    b[6] = 1;                         // EV_CURRENT
    put_le(b + 16, 3, 2);             // ET_DYN
    put_le(b + 18, 62, 2);            // EM_X86_64
    put_le(b + 20, 1, 4);
    put_le(b + 32, 64, 8);            // e_phoff
    put_le(b + 52, 64, 2);            // e_ehsize
    put_le(b + 54, 56, 2);            // e_phentsize
    put_le(b + 56, 3, 2);             // e_phnum
    put_test_segment(b + 64, 1, 0, 0x10000, 0x100);           // PT_LOAD
    put_test_segment(b + 120, 1, 0x100, 0x20000, 0x200);      // PT_LOAD
    put_test_segment(b + 176, 2, 0x100, 0x20000, 0x40);       // PT_DYNAMIC
    u8 *entry = b + 0x100;
    put_le(entry + 0, 5, 8);          // DT_STRTAB
    put_le(entry + 8, 0x20100, 8);
    entry += 16;
    if (soname) {
        put_le(entry + 0, 14, 8);     // DT_SONAME
        put_le(entry + 8, 1, 8);      // its name's offset in the string table
        memcpy(b + 0x201, soname, strlen(soname));
    }
    return {b, 0x300};
}

// A 64-bit Mach-O dylib for `cputype` (CPU_TYPE_ARM64 0x0100000C, x86-64
// 0x01000007): its header, an LC_UUID, then, when install_name isn't
// null, an LC_ID_DYLIB naming it, and nothing after the load commands.
static String make_test_macho(Arena *a, const char *install_name, u32 cputype = 0x0100000C) {
    u64 name_size = install_name ? strlen(install_name) + 1 : 0;
    u64 id_size = install_name ? (24 + name_size + 7) / 8 * 8 : 0;
    u64 commands = 24 + id_size;
    u8 *b = arena_new_array<u8>(a, 32 + commands);
    memset(b, 0, 32 + commands);
    put_le(b + 0, 0xFEEDFACF, 4);       // MH_MAGIC_64
    put_le(b + 4, cputype, 4);
    put_le(b + 12, 6, 4);               // MH_DYLIB
    put_le(b + 16, install_name ? 2 : 1, 4);
    put_le(b + 20, commands, 4);        // sizeofcmds
    put_le(b + 32, 0x1B, 4);            // LC_UUID
    put_le(b + 36, 24, 4);
    if (install_name) {
        u8 *id = b + 56;
        put_le(id + 0, 0xD, 4);         // LC_ID_DYLIB
        put_le(id + 4, id_size, 4);
        put_le(id + 8, 24, 4);          // the name's offset in the command
        memcpy(id + 24, install_name, name_size - 1);
    }
    return {b, (s64)(32 + commands)};
}

// A universal (fat) file of the two slices, as lipo makes one: its
// big-endian header and two fat_arch entries, each slice at a multiple of
// 16, the first said to be x86-64's and the second `cputype`'s.
static String make_test_fat(Arena *a, String x86_64, String arm64, u32 cputype = 0x0100000C) {
    u64 first = 64, second = (first + (u64)x86_64.count + 15) / 16 * 16;
    u64 size = second + (u64)arm64.count;
    u8 *b = arena_new_array<u8>(a, size);
    memset(b, 0, size);
    auto put_be = [](u8 *at, u64 value) {
        for (int i = 0; i < 4; i++) at[i] = (u8)(value >> (24 - 8 * i));
    };
    put_be(b + 0, 0xCAFEBABE);          // FAT_MAGIC
    put_be(b + 4, 2);
    put_be(b + 8, 0x01000007);          // the x86-64 slice
    put_be(b + 16, first);
    put_be(b + 20, (u64)x86_64.count);
    put_be(b + 24, 4);
    put_be(b + 28, cputype);            // the arm64 slice, unless the caller says otherwise
    put_be(b + 36, second);
    put_be(b + 40, (u64)arm64.count);
    put_be(b + 44, 4);
    memcpy(b + first, x86_64.data, (size_t)x86_64.count);
    memcpy(b + second, arm64.data, (size_t)arm64.count);
    return {b, (s64)size};
}

TEST(macho_install_name_reads_lc_id_dylib) {
    Arena a = arena_make();
    String name = {};
    bool named = false;
    String thin = make_test_macho(&a, "@rpath/libfoo.dylib");
    CHECK(macho_install_name(&a, thin, &name, &named));
    CHECK_STR(name, "@rpath/libfoo.dylib");
    CHECK(named);
    // A Mach-O with no LC_ID_DYLIB, as a program is, has none.
    name = str("left over");
    CHECK(macho_install_name(&a, make_test_macho(&a, nullptr), &name, &named));
    CHECK_STR(name, "");
    CHECK(!named);
    // A universal file's is its arm64 slice's.
    String fat = make_test_fat(&a, make_test_macho(&a, "@rpath/libx86.dylib", 0x01000007), thin);
    CHECK(macho_install_name(&a, fat, &name, &named));
    CHECK_STR(name, "@rpath/libfoo.dylib");
    CHECK(named);
    // Cut anywhere, neither is read: no Mach-O.
    for (s64 n = 0; n < thin.count; n++) CHECK(!macho_install_name(&a, string_slice(thin, 0, n), &name, &named));
    for (s64 n = 0; n < fat.count; n++) CHECK(!macho_install_name(&a, string_slice(fat, 0, n), &name, &named));
    // Nor an ELF file, a universal file with no arm64 slice, or text.
    CHECK(!macho_install_name(&a, make_test_elf(&a, "libfoo.so"), &name, &named));
    String x86 = make_test_macho(&a, "@rpath/libx86.dylib", 0x01000007);
    CHECK(!macho_install_name(&a, make_test_fat(&a, x86, x86, 0x01000007), &name, &named));
    CHECK(!macho_install_name(&a, str("!<arch>\n"), &name, &named));
    // An LC_ID_DYLIB whose name runs past its command is no name.
    String damaged = string_copy(&a, thin);
    put_le((u8 *)damaged.data + 56 + 8, 200, 4);
    CHECK(macho_install_name(&a, damaged, &name, &named));
    CHECK(!named);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// Finding a library's files.

static void check_looked(Arena *a, const Library_Host *host, Library_Files *files, const char *first,
                         const char *second, const char *text) {
    CHECK_EQ(files->looked.count, 2);
    if (files->looked.count == 2) {
        CHECK_STR(files->looked[0], first);
        CHECK_STR(files->looked[1], second);
    }
    CHECK_STR(library_looked_text(a, host, files, false), text);
}

TEST(library_files_windows) {
    Arena a = arena_make();
    String dir = library_test_directory(&a, "library_files_windows");
    Library_Host host = {true, {}, {}};
    String lib = library_test_path(&a, dir, "d/lib/greet.lib");
    String dll = library_test_path(&a, dir, "d/lib/greet.dll");

    // A .lib alone: static. Any archive that isn't an import library is one.
    library_test_write(&a, dir, "d/lib/greet.lib", str("!<arch>\n"));
    Library_Files files = {};
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, lib));
    CHECK(!files.import_library);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    check_looked(&a, &host, &files, "d/lib/greet.lib", "d/lib/greet.dll", "d/lib/greet.lib and d/lib/greet.dll");
    array_free(&files.looked);

    // Both.
    library_test_write(&a, dir, "d/lib/greet.dll", test_dll(&a));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, lib));
    CHECK_STR(files.dynamic_file, string_cstr(&a, dll));
    CHECK_STR(files.run_file, string_cstr(&a, dll));
    array_free(&files.looked);

    // The DLL alone.
    CHECK(os_remove_tree(lib));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK(!files.import_library);
    CHECK_STR(files.dynamic_file, string_cstr(&a, dll));
    CHECK_STR(files.run_file, string_cstr(&a, dll));
    array_free(&files.looked);

    // Neither, which a directory of the .lib's name doesn't change.
    CHECK(os_remove_tree(dll));
    CHECK(os_make_directories(lib));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    check_looked(&a, &host, &files, "d/lib/greet.lib", "d/lib/greet.dll", "d/lib/greet.lib and d/lib/greet.dll");
    array_free(&files.looked);

    // A base with no directory is the current directory's.
    library_test_write(&a, dir, "greet.lib", str("!<arch>\n"));
    library_find(&a, &host, str("greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, library_test_path(&a, dir, "greet.lib")));
    check_looked(&a, &host, &files, "greet.lib", "greet.dll", "greet.lib and greet.dll");
    array_free(&files.looked);

    // An absolute base, as a module's library has (spec 7.6), is opened
    // as it is, wherever rig runs, and named so.
    const char *lib_name = string_cstr(&a, library_test_path(&a, dir, "greet.lib"));
    const char *dll_name = string_cstr(&a, library_test_path(&a, dir, "greet.dll"));
    library_find(&a, &host, library_test_path(&a, dir, "greet"), library_test_elsewhere(), &files);
    CHECK_STR(files.static_file, lib_name);
    CHECK_STR(files.dynamic_file, "");
    check_looked(&a, &host, &files, lib_name, dll_name,
                 string_cstr(&a, string_printf(&a, "%s and %s", lib_name, dll_name)));
    array_free(&files.looked);
    arena_free(&a);
}

TEST(library_files_windows_import_library) {
    // A PATH.lib that is an import library, as lld-link and Visual Studio
    // write beside a DLL, is no static file (spec 10.6). With its DLL the
    // library is the DLL's; without, the import library is all there is,
    // for choose_linking's message saying so.
    Arena a = arena_make();
    String dir = library_test_directory(&a, "library_files_windows_import_library");
    Library_Host host = {true, {}, {}};
    String dll = library_test_path(&a, dir, "d/lib/greet.dll");
    library_test_write(&a, dir, "d/lib/greet.lib", test_import_library(&a));
    library_test_write(&a, dir, "d/lib/greet.dll", test_dll(&a));

    Library_Files files = {};
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK(files.import_library);
    CHECK_STR(files.dynamic_file, string_cstr(&a, dll));
    CHECK_STR(files.run_file, string_cstr(&a, dll));
    array_free(&files.looked);

    CHECK(os_remove_tree(dll));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK(files.import_library);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    check_looked(&a, &host, &files, "d/lib/greet.lib", "d/lib/greet.dll", "d/lib/greet.lib and d/lib/greet.dll");
    array_free(&files.looked);

    // Linux's rules never ask: a libgreet.a holding the same bytes is static.
    Library_Host linux = {false, {}, {}};
    library_test_write(&a, dir, "d/lib/libgreet.a", test_import_library(&a));
    library_find(&a, &linux, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, library_test_path(&a, dir, "d/lib/libgreet.a")));
    CHECK(!files.import_library);
    array_free(&files.looked);
    arena_free(&a);
}

TEST(library_files_linux) {
    Arena a = arena_make();
    String dir = library_test_directory(&a, "library_files_linux");
    Library_Host host = {false, {}, {}};
    String archive = library_test_path(&a, dir, "d/lib/libgreet.a");
    String shared = library_test_path(&a, dir, "d/lib/libgreet.so");

    library_test_write(&a, dir, "d/lib/libgreet.a", str("!<arch>\n"));
    Library_Files files = {};
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, archive));
    CHECK(!files.import_library);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    check_looked(&a, &host, &files, "d/lib/libgreet.a", "d/lib/libgreet.so",
                 "d/lib/libgreet.a and d/lib/libgreet.so");
    array_free(&files.looked);

    library_test_write(&a, dir, "d/lib/libgreet.so", make_test_elf(&a, nullptr));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, archive));
    CHECK_STR(files.dynamic_file, string_cstr(&a, shared));
    CHECK_STR(files.run_file, string_cstr(&a, shared));
    array_free(&files.looked);

    CHECK(os_remove_tree(archive));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, string_cstr(&a, shared));
    CHECK_STR(files.run_file, string_cstr(&a, shared));
    array_free(&files.looked);

    CHECK(os_remove_tree(shared));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, "");
    check_looked(&a, &host, &files, "d/lib/libgreet.a", "d/lib/libgreet.so",
                 "d/lib/libgreet.a and d/lib/libgreet.so");
    array_free(&files.looked);

    // A base with no directory: libgreet.a and libgreet.so in the current
    // directory.
    library_test_write(&a, dir, "libgreet.so", make_test_elf(&a, nullptr));
    library_find(&a, &host, str("greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "libgreet.so")));
    check_looked(&a, &host, &files, "libgreet.a", "libgreet.so", "libgreet.a and libgreet.so");
    array_free(&files.looked);

    // An absolute base, as a module's library has (spec 7.6): lib goes
    // before its last name, and the file is opened as it is, wherever rig
    // runs. Its separators are '/', which Linux's rules split at.
    String so = library_test_path(&a, dir, "libgreet.so");
    const char *a_name = string_cstr(&a, library_test_slashes(&a, library_test_path(&a, dir, "libgreet.a")));
    const char *so_name = string_cstr(&a, library_test_slashes(&a, so));
    library_find(&a, &host, library_test_slashes(&a, library_test_path(&a, dir, "greet")), library_test_elsewhere(),
                 &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, string_cstr(&a, so));
    CHECK_STR(files.run_file, string_cstr(&a, so));
    check_looked(&a, &host, &files, a_name, so_name,
                 string_cstr(&a, string_printf(&a, "%s and %s", a_name, so_name)));
    array_free(&files.looked);
    arena_free(&a);
}

TEST(library_files_linux_not_elf) {
    // Under Linux's rules a libBASE.so that isn't ELF, a development
    // package's linker script, is no dynamic file (not_elf): the library is
    // its static file's then, or isn't found. A #run still loads it, for
    // the loader to say what's wrong with it. One that can't be read is
    // another matter.
    Arena a = arena_make();
    String dir = library_test_directory(&a, "library_files_linux_not_elf");
    Library_Host host = {false, {}, {}};
    String shared = library_test_path(&a, dir, "lib/libgreet.so");
    library_test_write(&a, dir, "lib/libgreet.so", str("INPUT(libreal.so.1)\n"));
    Library_Files files = {};
    library_find(&a, &host, str("lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, "");
    CHECK(files.not_elf);
    CHECK_STR(files.run_file, string_cstr(&a, shared));
    array_free(&files.looked);

    library_test_write(&a, dir, "lib/libgreet.so", make_test_elf(&a, nullptr));
    library_find(&a, &host, str("lib/greet"), dir, &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, shared));
    CHECK(!files.not_elf);
    array_free(&files.looked);

#if !defined(_WIN32) && !defined(__APPLE__)
    // A libBASE.so that can't be read isn't said to be no ELF file: it's
    // the dynamic file, and its copy says why it can't be read, with the
    // system's reason. Here it's a link to /proc/self/mem, a file to stat
    // but not to read at its start, where nothing is mapped (EIO), which
    // holds for root too, as a file chmod 000 doesn't.
    CHECK(os_remove_tree(shared));
    CHECK(symlink("/proc/self/mem", string_cstr(&a, shared)) == 0);
    CHECK(os_is_file(shared));
    CHECK(!os_read_file_parts(shared, [](void *, String) { return true; }, nullptr));
    library_find(&a, &host, str("lib/greet"), dir, &files);
    CHECK(!files.not_elf);
    CHECK_STR(files.dynamic_file, string_cstr(&a, shared));
    CHECK_STR(files.run_file, string_cstr(&a, shared));
    array_free(&files.looked);
#endif
    arena_free(&a);
}

TEST(system_library_windows) {
    Arena a = arena_make();
    String dir = library_test_directory(&a, "system_library_windows");
    library_test_write(&a, dir, "opengl32.dll", test_dll(&a));
    Library_Host host = {true, dir, {}};

    Library_Files files = {};
    system_library_find(&a, &host, str("opengl32"), &files);
    String dll = library_test_path(&a, dir, "opengl32.dll");
    CHECK_STR(files.static_file, "");
    CHECK(!files.import_library);
    CHECK_STR(files.dynamic_file, string_cstr(&a, dll));
    CHECK_STR(files.run_file, string_cstr(&a, dll));
    array_free(&files.looked);

    // Not found: the path is Windows', with a backslash, on either host.
    system_library_find(&a, &host, str("opengl33"), &files);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    String looked = string_printf(&a, STR_FMT "\\opengl33.dll", STR_ARG(dir));
    CHECK_EQ(files.looked.count, 1);
    if (files.looked.count == 1) CHECK_STR(files.looked[0], string_cstr(&a, looked));
    CHECK_STR(library_looked_text(&a, &host, &files, true), string_cstr(&a, looked));
    array_free(&files.looked);

    // The real one is Windows' own, and Linux has none.
    String system = os_system_directory(&a);
    CHECK_EQ(system.count > 0, HOST_IS_WINDOWS);
    if (HOST_IS_WINDOWS) CHECK(os_is_file(path_join(&a, system, str("kernel32.dll"))));
    arena_free(&a);
}

TEST(library_find_takes_macos_names) {
    // macOS's names: DIR/libBASE.a and DIR/libBASE.dylib, a .so beside them
    // no matter. A #run loads the dylib.
    Arena a = arena_make();
    String dir = library_test_directory(&a, "library_find_takes_macos_names");
    Library_Host host = {};
    host.macos = true;
    library_test_write(&a, dir, "d/lib/libgreet.so", make_test_elf(&a, nullptr));
    Library_Files files = {};
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, "");
    check_looked(&a, &host, &files, "d/lib/libgreet.a", "d/lib/libgreet.dylib",
                 "d/lib/libgreet.a and d/lib/libgreet.dylib");
    array_free(&files.looked);
    library_test_write(&a, dir, "d/lib/libgreet.a", str("!<arch>\n"));
    library_test_write(&a, dir, "d/lib/libgreet.dylib", make_test_macho(&a, "@rpath/libgreet.dylib"));
    library_find(&a, &host, str("d/lib/greet"), dir, &files);
    CHECK_STR(files.static_file, string_cstr(&a, library_test_path(&a, dir, "d/lib/libgreet.a")));
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "d/lib/libgreet.dylib")));
    CHECK(!files.not_elf);
    CHECK_STR(files.run_file, string_cstr(&a, library_test_path(&a, dir, "d/lib/libgreet.dylib")));
    array_free(&files.looked);
    arena_free(&a);
}

TEST(system_library_find_takes_the_sdks_tbd) {
    // A #system_library on macOS is the SDK's stub, SDK/usr/lib/libNAME.tbd.
    Arena a = arena_make();
    String dir = library_test_directory(&a, "system_library_find_takes_the_sdks_tbd");
    Library_Host host = {};
    host.macos = true;
    host.sdk = library_test_path(&a, dir, "sdk");
    Library_Files files = {};
    system_library_find(&a, &host, str("z"), &files);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(library_looked_text(&a, &host, &files, true),
              string_cstr(&a, string_printf(&a, "libz.tbd in " STR_FMT "/usr/lib", STR_ARG(host.sdk))));
    array_free(&files.looked);
    library_test_write(&a, dir, "sdk/usr/lib/libz.tbd", str("--- !tapi-tbd\n"));
    system_library_find(&a, &host, str("z"), &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "sdk/usr/lib/libz.tbd")));
    CHECK_STR(files.run_file, "");
    array_free(&files.looked);
    // A #run loads the file the stub's install-name names, which dlopen
    // finds in the system's shared cache.
    library_test_write(&a, dir, "sdk/usr/lib/libz.tbd",
                       str("--- !tapi-tbd\ntbd-version:     4\ntargets:         [ arm64-macos ]\n"
                           "install-name:    '/usr/lib/libz.1.dylib'\n"));
    system_library_find(&a, &host, str("z"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "sdk/usr/lib/libz.tbd")));
    CHECK_STR(files.run_file, "/usr/lib/libz.1.dylib");
    array_free(&files.looked);
    arena_free(&a);
}

TEST(system_framework_find_takes_the_sdks_tbd) {
    // A #system_framework is the SDK's stub too, in the framework's own
    // directory, SDK/System/Library/Frameworks/NAME.framework/NAME.tbd,
    // which messages name whole. A #run loads the file its install name
    // names, as a system library's.
    Arena a = arena_make();
    String dir = library_test_directory(&a, "system_framework_find_takes_the_sdks_tbd");
    Library_Host host = {};
    host.macos = true;
    host.sdk = library_test_path(&a, dir, "sdk");
    const char *stub = "sdk/System/Library/Frameworks/Cocoa.framework/Cocoa.tbd";
    Library_Files files = {};
    system_framework_find(&a, &host, str("Cocoa"), &files);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    CHECK_EQ(files.looked.count, 1);
    CHECK_STR(files.looked[0],
              string_cstr(&a, string_printf(&a, STR_FMT "/System/Library/Frameworks/Cocoa.framework/Cocoa.tbd",
                                            STR_ARG(host.sdk))));
    array_free(&files.looked);
    library_test_write(&a, dir, stub, str("--- !tapi-tbd\n"));
    system_framework_find(&a, &host, str("Cocoa"), &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, stub)));
    CHECK_STR(files.run_file, "");
    array_free(&files.looked);
    library_test_write(&a, dir, stub,
                       str("--- !tapi-tbd\ntbd-version:     4\n"
                           "install-name:    '/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa'\n"));
    system_framework_find(&a, &host, str("Cocoa"), &files);
    CHECK_STR(files.run_file, "/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa");
    array_free(&files.looked);
    // No SDK, or another system's rules: none is found.
    host.sdk = {};
    system_framework_find(&a, &host, str("Cocoa"), &files);
    CHECK_STR(files.dynamic_file, "");
    array_free(&files.looked);
    host.sdk = library_test_path(&a, dir, "sdk");
    host.macos = false;
    system_framework_find(&a, &host, str("Cocoa"), &files);
    CHECK_STR(files.dynamic_file, "");
    array_free(&files.looked);
    arena_free(&a);
}

TEST(tbd_install_name_takes_the_first) {
    // The first install-name: key's value, its quotes taken off, single or
    // double or none; a stub's later documents name the libraries it
    // re-exports. None: empty.
    CHECK_STR(tbd_install_name(str("--- !tapi-tbd\ntbd-version:     4\ninstall-name:    '/usr/lib/libz.1.dylib'\n")),
              "/usr/lib/libz.1.dylib");
    CHECK_STR(tbd_install_name(str("install-name: \"/usr/lib/a.dylib\"\n")), "/usr/lib/a.dylib");
    CHECK_STR(tbd_install_name(str("install-name: /usr/lib/b.dylib\r\n")), "/usr/lib/b.dylib");
    CHECK_STR(tbd_install_name(str("install-name: '/a.dylib'\n--- !tapi-tbd\ninstall-name: '/b.dylib'\n")),
              "/a.dylib");
    CHECK_STR(tbd_install_name(str("install-name: '/last.dylib'")), "/last.dylib");
    CHECK_STR(tbd_install_name(str("--- !tapi-tbd\n")), "");
    CHECK_STR(tbd_install_name(str("")), "");
}

TEST(system_library_linux) {
    Arena a = arena_make();
    String dir = library_test_directory(&a, "system_library_linux");
    String first = library_test_path(&a, dir, "a"), second = library_test_path(&a, dir, "b");
    Library_Host host = {false, {}, {}};
    array_add(&host.linux_directories, first);
    array_add(&host.linux_directories, second);
    String elf = make_test_elf(&a, nullptr);
    Library_Files files = {};

    // Nothing in a; b has three numbered ones, the highest by number, not
    // by text (12 after 9).
    CHECK(os_make_directories(first));
    library_test_write(&a, dir, "b/libz.so.1", elf);
    library_test_write(&a, dir, "b/libz.so.9", elf);
    library_test_write(&a, dir, "b/libz.so.12", elf);
    system_library_find(&a, &host, str("z"), &files);
    CHECK_STR(files.static_file, "");
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "b/libz.so.12")));
    CHECK_STR(files.run_file, string_cstr(&a, library_test_path(&a, dir, "b/libz.so.12")));
    array_free(&files.looked);

    // libGL.so.1.7.0's N isn't one number, and libGL.so.x's is no number
    // at all: neither is the soname form ldconfig makes.
    library_test_write(&a, dir, "a/libGL.so.1.7.0", elf);
    library_test_write(&a, dir, "a/libGL.so.x", elf);
    system_library_find(&a, &host, str("GL"), &files);
    CHECK_STR(files.dynamic_file, "");
    CHECK_STR(files.run_file, "");
    array_free(&files.looked);
    // Nor is libGL.so., with no N, which is asked directly: Windows drops a
    // name's last dot, so no file of that name can be made there.
    String number = {};
    CHECK(!numbered_library(str("libGL.so."), str("libGL.so."), &number));
    CHECK(numbered_library(str("libGL.so.1"), str("libGL.so."), &number));
    CHECK_STR(number, "1");

    // libm.so is a linker script: it's what links, and a #run loads the
    // highest libm.so.N beside it.
    library_test_write(&a, dir, "a/libm.so", str("/* GNU ld script */\nGROUP ( libm.so.6 )\n"));
    library_test_write(&a, dir, "a/libm.so.6", elf);
    system_library_find(&a, &host, str("m"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "a/libm.so")));
    CHECK_STR(files.run_file, string_cstr(&a, library_test_path(&a, dir, "a/libm.so.6")));
    array_free(&files.looked);

    // A linker script with no libNAME.so.N beside it links, but a #run has
    // nothing to load: never the script.
    library_test_write(&a, dir, "a/libscript.so", str("/* GNU ld script */\nGROUP ( libscript.so.1 )\n"));
    system_library_find(&a, &host, str("script"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "a/libscript.so")));
    CHECK_STR(files.run_file, "");
    array_free(&files.looked);

#if !defined(_WIN32) && !defined(__APPLE__)
    // A libNAME.so that can't be read (a link to /proc/self/mem, as in
    // library_files_linux_not_elf) is no script: a #run tries it, for the
    // loader to say why, not a libNAME.so.N beside it.
    String unreadable = library_test_path(&a, dir, "a/libdenied.so");
    CHECK(symlink("/proc/self/mem", string_cstr(&a, unreadable)) == 0);
    library_test_write(&a, dir, "a/libdenied.so.1", elf);
    system_library_find(&a, &host, str("denied"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, unreadable));
    CHECK_STR(files.run_file, string_cstr(&a, unreadable));
    array_free(&files.looked);
#endif

    // The numbers are compared without their leading zeros: 2 is higher
    // than 01, whichever is listed first, and 007 is 7.
    library_test_write(&a, dir, "a/libq.so.2", elf);
    library_test_write(&a, dir, "a/libq.so.01", elf);
    system_library_find(&a, &host, str("q"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "a/libq.so.2")));
    array_free(&files.looked);
    CHECK(higher_number(str("2"), str("01")));
    CHECK(!higher_number(str("01"), str("2")));
    CHECK(!higher_number(str("007"), str("7")));
    CHECK(!higher_number(str("7"), str("007")));

    // The first directory with either form wins: a's libz.so.1 over b's
    // libz.so.
    library_test_write(&a, dir, "a/libz.so.1", elf);
    library_test_write(&a, dir, "b/libz.so", elf);
    system_library_find(&a, &host, str("z"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "a/libz.so.1")));
    CHECK_STR(files.run_file, string_cstr(&a, library_test_path(&a, dir, "a/libz.so.1")));
    array_free(&files.looked);

    // A libNAME.so that is ELF is both what links and what a #run loads.
    library_test_write(&a, dir, "b/libpng.so", elf);
    library_test_write(&a, dir, "b/libpng.so.16", elf);
    system_library_find(&a, &host, str("png"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, library_test_path(&a, dir, "b/libpng.so")));
    CHECK_STR(files.run_file, string_cstr(&a, library_test_path(&a, dir, "b/libpng.so")));
    array_free(&files.looked);

#ifndef _WIN32
    // As a real system has them: libsym.so.1 a symlink to the file,
    // libsym.so.1.2.3, which isn't the soname form. The link is what's
    // found, and with a libsym.so link to the same ELF file, that one.
    String sym_one = library_test_path(&a, dir, "a/libsym.so.1");
    String sym_plain = library_test_path(&a, dir, "a/libsym.so");
    library_test_write(&a, dir, "a/libsym.so.1.2.3", elf);
    CHECK(symlink("libsym.so.1.2.3", string_cstr(&a, sym_one)) == 0);
    system_library_find(&a, &host, str("sym"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, sym_one));
    CHECK_STR(files.run_file, string_cstr(&a, sym_one));
    array_free(&files.looked);
    CHECK(symlink("libsym.so.1.2.3", string_cstr(&a, sym_plain)) == 0);
    system_library_find(&a, &host, str("sym"), &files);
    CHECK_STR(files.dynamic_file, string_cstr(&a, sym_plain));
    CHECK_STR(files.run_file, string_cstr(&a, sym_plain));
    array_free(&files.looked);
#endif

    // Not found, with every directory in the message; a directory that
    // isn't there is passed over.
    array_add(&host.linux_directories, library_test_path(&a, dir, "c"));
    system_library_find(&a, &host, str("GLX"), &files);
    CHECK_STR(files.dynamic_file, "");
    String text = string_printf(&a, "libGLX.so and libGLX.so.N in " STR_FMT ", " STR_FMT " and " STR_FMT,
                                STR_ARG(first), STR_ARG(second), STR_ARG(host.linux_directories[2]));
    CHECK_STR(library_looked_text(&a, &host, &files, true), string_cstr(&a, text));
    array_free(&files.looked);
    array_free(&host.linux_directories);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// A DLL's exports.

TEST(dll_exports_reads_names) {
    Arena a = arena_make();
    Array<Dll_Export> exports = {};
    String why = {};
    // Added after what the array holds already.
    array_add(&exports, Dll_Export{str("held"), false});
    CHECK(dll_exports(&a, test_dll(&a), &exports, &why));
    // The four named ones, in the table's order; the one by ordinal alone
    // is left out; the forwarded one is code; the data one, in its
    // section's part with no bytes in the file, is data.
    CHECK_EQ(exports.count, 5);
    if (exports.count == 5) {
        CHECK_STR(exports[0].name, "held");
        for (s64 i = 0; i < 4; i++) CHECK_STR(exports[i + 1].name, TEST_DLL_NAMES[i]);
        CHECK(!exports[1].is_data);
        CHECK(exports[2].is_data);
        CHECK(!exports[3].is_data);
        CHECK(!exports[4].is_data);
    }
    array_free(&exports);

    // A DLL with no export directory exports nothing, which is no error.
    String bare = string_copy(&a, test_dll(&a));
    put_le((u8 *)bare.data + 0x58 + 112, 0, 8);
    CHECK(dll_exports(&a, bare, &exports, &why));
    CHECK_EQ(exports.count, 0);
    array_free(&exports);

    // Nor does one whose optional header has no directories, its count
    // (NumberOfRvaAndSizes) 0: the export directory's slot, with bytes in
    // it still, isn't one.
    String no_directories = string_copy(&a, test_dll(&a));
    put_le((u8 *)no_directories.data + 0x58 + 108, 0, 4);
    CHECK(dll_exports(&a, no_directories, &exports, &why));
    CHECK_EQ(exports.count, 0);
    array_free(&exports);

    // Nor one whose optional header ends before the export directory's
    // slot: what follows it, the section table, isn't read for one.
    String short_optional = string_copy(&a, test_dll(&a));
    put_le((u8 *)short_optional.data + 0x44 + 16, 112, 2);
    CHECK(dll_exports(&a, short_optional, &exports, &why));
    CHECK_EQ(exports.count, 0);
    array_free(&exports);
    arena_free(&a);
}

// Whether dll_exports refuses `bytes` with `expected`, leaving the array it
// adds to, which holds one export already, as it was.
static void check_refused(Arena *a, String bytes, const char *expected) {
    Array<Dll_Export> exports = {};
    array_add(&exports, Dll_Export{str("held"), false});
    String why = {};
    CHECK(!dll_exports(a, bytes, &exports, &why));
    CHECK_STR(why, expected);
    CHECK_EQ(exports.count, 1);
    if (exports.count >= 1) CHECK_STR(exports[0].name, "held");
    array_free(&exports);
}

TEST(dll_exports_refuses) {
    Arena a = arena_make();
    const char *not_a_dll = "isn't a 64-bit Windows DLL";
    const char *damaged = "is a DLL whose export table is damaged";
    check_refused(&a, {}, not_a_dll);

    // MZ, with e_lfanew pointing at the end of the file: no PE signature.
    String mz = string_copy(&a, string_slice(test_dll(&a), 0, 0x40));
    check_refused(&a, mz, not_a_dll);
    // e_lfanew pointing well past the end.
    String distant = string_copy(&a, test_dll(&a));
    put_le((u8 *)distant.data + 0x3C, 0xFFFFFFF0u, 4);
    check_refused(&a, distant, not_a_dll);

    String pe32 = string_copy(&a, test_dll(&a));
    put_le((u8 *)pe32.data + 0x58, 0x10B, 2);
    check_refused(&a, pe32, not_a_dll);

    String x86 = string_copy(&a, test_dll(&a));
    put_le((u8 *)x86.data + 0x44, 0x14C, 2);
    check_refused(&a, x86, not_a_dll);

    // An executable, not a DLL.
    String exe = string_copy(&a, test_dll(&a));
    put_le((u8 *)exe.data + 0x44 + 18, 0x0022, 2);
    check_refused(&a, exe, not_a_dll);

    // Cut off in its section table.
    check_refused(&a, string_copy(&a, string_slice(test_dll(&a), 0, 0x160)), not_a_dll);

    // A name's RVA in no section.
    String name_rva = string_copy(&a, test_dll(&a));
    u32 names = (u32)name_rva.data[TEST_DLL_NAMES_RVA_AT] | (u32)name_rva.data[TEST_DLL_NAMES_RVA_AT + 1] << 8;
    put_le((u8 *)name_rva.data + names - 0x2000 + 0x400, 0x9000, 4);
    check_refused(&a, name_rva, damaged);
    // The last name's, so the names before it are read first: they go
    // too.
    String last_name_rva = string_copy(&a, test_dll(&a));
    put_le((u8 *)last_name_rva.data + names - 0x2000 + 0x400 + 4 * 3, 0x9000, 4);
    check_refused(&a, last_name_rva, damaged);

    // A name's RVA in .rdata, but past the file's end: the section says it
    // is bigger than the file holds.
    String past = string_copy(&a, test_dll(&a));
    put_le((u8 *)past.data + 0x148 + 40 + 8, 0x10000, 4);
    put_le((u8 *)past.data + names - 0x2000 + 0x400, 0x3000, 4);
    check_refused(&a, past, damaged);

    // An ordinal past the table of functions.
    String ordinal = string_copy(&a, test_dll(&a));
    u32 ordinals = (u32)ordinal.data[TEST_DLL_ORDINALS_RVA_AT] | (u32)ordinal.data[TEST_DLL_ORDINALS_RVA_AT + 1] << 8;
    put_le((u8 *)ordinal.data + ordinals - 0x2000 + 0x400, 100, 2);
    check_refused(&a, ordinal, damaged);

    // An export directory in no section, and one cut short by the file's end.
    String directory = string_copy(&a, test_dll(&a));
    put_le((u8 *)directory.data + 0x58 + 112, 0x8000, 4);
    check_refused(&a, directory, damaged);
    check_refused(&a, string_copy(&a, string_slice(test_dll(&a), 0, 0x410)), damaged);

    // A name with no zero byte before the file's end.
    String unended = string_copy(&a, test_dll(&a));
    put_le((u8 *)unended.data + names - 0x2000 + 0x400, 0x2000 + TEST_DLL_SIZE - 0x400 - 2, 4);
    memset((u8 *)unended.data + TEST_DLL_SIZE - 2, 'x', 2);
    check_refused(&a, unended, damaged);

    // An empty name: its RVA at a zero byte, the export directory's first
    // (Characteristics, which is 0).
    String empty = string_copy(&a, test_dll(&a));
    put_le((u8 *)empty.data + names - 0x2000 + 0x400, 0x2000, 4);
    check_refused(&a, empty, damaged);

    // A name's RVA in .rdata's tail that the file has no bytes of, when
    // the file goes on after the section's bytes: what's there in the
    // file isn't the section's, which the loader fills with zeros. .rdata
    // here holds 0x200 bytes in the file, and the name's place would be
    // 0x100 past them, where "tail" is written.
    String tail = string_copy(&a, test_dll(&a));
    put_le((u8 *)tail.data + 0x148 + 40 + 16, 0x200, 4);
    put_le((u8 *)tail.data + names - 0x2000 + 0x400, 0x2300, 4);
    memcpy((u8 *)tail.data + 0x700, "tail", 5);
    check_refused(&a, tail, damaged);
    arena_free(&a);
}

#ifdef _WIN32
TEST(dll_exports_real) {
    // Windows' own kernel32.dll against runtime/kernel32.def, which
    // def_from_dll.ps1 made from one: each name the .def has that this
    // Windows still exports, in the same order and of the same kind. A
    // newer Windows adds names and may drop a few, so the first 50 of
    // those both have are compared, and the counts within 5%.
    Arena a = arena_make();
    String bytes = {};
    CHECK(os_read_file(&a, path_join(&a, os_system_directory(&a), str("kernel32.dll")), &bytes));
    Array<Dll_Export> exports = {};
    String why = {};
    CHECK(dll_exports(&a, bytes, &exports, &why));

    String def = {};
    CHECK(os_read_file(&a, str("runtime/kernel32.def"), &def));
    Table<bool> listed = {};  // the .def's names, each with whether it's DATA
    Array<String> listed_order = {};
    bool in_exports = false;
    for (s64 start = 0; start < def.count;) {
        s64 end = start;
        while (end < def.count && def.data[end] != '\n') end++;
        String line = string_slice(def, start, end - start);
        start = end + 1;
        if (string_eq(line, str("EXPORTS"))) {
            in_exports = true;
            continue;
        }
        if (!in_exports || line.count < 5) continue;
        String name = string_slice(line, 4, line.count - 4);
        bool data = name.count > 5 && string_eq(string_slice(name, name.count - 5, 5), str(" DATA"));
        if (data) name.count -= 5;
        table_put(&listed, name, data);
        array_add(&listed_order, name);
    }
    Table<bool> exported = {};
    for (s64 i = 0; i < exports.count; i++) table_put(&exported, exports[i].name, exports[i].is_data);

    Array<String> both_def = {}, both_dll = {};
    for (s64 i = 0; i < listed_order.count; i++) {
        if (table_get(&exported, listed_order[i])) array_add(&both_def, listed_order[i]);
    }
    for (s64 i = 0; i < exports.count; i++) {
        bool *data = table_get(&listed, exports[i].name);
        if (!data) continue;
        array_add(&both_dll, exports[i].name);
        CHECK_EQ(*data, exports[i].is_data);
    }
    CHECK(both_dll.count >= 50);
    for (s64 i = 0; i < 50 && i < both_dll.count && i < both_def.count; i++) {
        CHECK_STR(both_dll[i], string_cstr(&a, both_def[i]));
    }
    s64 difference = exports.count - listed_order.count;
    if (difference < 0) difference = -difference;
    CHECK(difference * 20 <= listed_order.count);
    array_free(&both_def);
    array_free(&both_dll);
    array_free(&listed_order);
    table_free(&listed);
    table_free(&exported);
    array_free(&exports);
    arena_free(&a);
}
#endif

TEST(import_definition_text) {
    Arena a = arena_make();
    Array<Dll_Export> exports = {};
    array_add(&exports, Dll_Export{str("greet_counter"), true});
    array_add(&exports, Dll_Export{str("?f@@YAXXZ"), false});
    CHECK_STR(import_definition(&a, str("greet.dll"), exports),
              "LIBRARY \"greet.dll\"\nEXPORTS\n    \"greet_counter\" DATA\n    \"?f@@YAXXZ\"\n");
    // A name holding '"' can't be quoted in a .def, and no C name has one.
    array_add(&exports, Dll_Export{str("bad\"name"), false});
    array_add(&exports, Dll_Export{str("DATA"), false});
    CHECK_STR(import_definition(&a, str("my lib.dll"), exports),
              "LIBRARY \"my lib.dll\"\nEXPORTS\n    \"greet_counter\" DATA\n    \"?f@@YAXXZ\"\n    \"DATA\"\n");
    array_free(&exports);
    arena_free(&a);
}

TEST(import_library_detection) {
    Arena a = arena_make();
    CHECK(is_import_library(test_import_library(&a)));
    CHECK(!is_import_library({}));
    CHECK(!is_import_library(str("!<arch>\n")));
    CHECK(!is_import_library(test_dll(&a)));

    // A linker member whose bytes look like an import object, then an x64
    // object: a static library.
    Array<u8> bytes = {};
    for (const char *c = "!<arch>\n"; *c; c++) array_add(&bytes, (u8)*c);
    add_archive_member(&bytes, "/", linker_member(&a));
    u8 *object = arena_new_array<u8>(&a, 20);
    put_le(object, 0x8664, 2);
    add_archive_member(&bytes, "greet.obj/", {object, 20});
    CHECK(!is_import_library(archive_bytes(&a, &bytes)));

    // A DLL whose name is longer than a member's 16 bytes: its import
    // objects are named "/N", N being their name's place in the long names
    // ("//"). "/0" is an object, no linker member.
    for (const char *c = "!<arch>\n"; *c; c++) array_add(&bytes, (u8)*c);
    add_archive_member(&bytes, "/", linker_member(&a));
    add_archive_member(&bytes, "//", str("a_long_library_name.dll/\n"));
    add_archive_member(&bytes, "/0", import_object(&a, "greet_twice", "a_long_library_name.dll", 0));
    CHECK(is_import_library(archive_bytes(&a, &bytes)));

    // A /bigobj object's header: the same two signatures, version 2.
    for (const char *c = "!<arch>\n"; *c; c++) array_add(&bytes, (u8)*c);
    add_archive_member(&bytes, "big.obj/", import_object(&a, "x", "x", 2));
    CHECK(!is_import_library(archive_bytes(&a, &bytes)));

    // A member whose size runs past the file's end, or isn't a number, or
    // is one followed by something other than spaces.
    String cut = test_import_library(&a);
    CHECK(!is_import_library(string_slice(cut, 0, cut.count - 30)));
    String wrong_size = string_copy(&a, test_import_library(&a));
    memcpy((u8 *)wrong_size.data + 8 + 48, "x         ", 10);
    CHECK(!is_import_library(wrong_size));
    String unpadded_size = string_copy(&a, test_import_library(&a));
    memcpy((u8 *)unpadded_size.data + 8 + 48, "24x       ", 10);
    CHECK(!is_import_library(unpadded_size));

#ifdef _WIN32
    // What lld-link itself writes: an import library from import_definition's
    // .def, for a DLL of a short name and for one of a long name, whose
    // import objects are "/N", and a static one from an object.
    String dir = library_test_directory(&a, "import_library_detection");
    String lld_link = path_join(&a, os_executable_directory(&a), str("lld-link.exe"));
    Array<Dll_Export> exports = {};
    array_add(&exports, Dll_Export{str("greet_counter"), true});
    array_add(&exports, Dll_Export{str("?f@@YAXXZ"), false});
    array_add(&exports, Dll_Export{str("greet_twice"), false});
    Array<String> argv = {};
    Process_Result result = {};
    const char *dll_names[] = {"greet", "a_long_library_name"};
    for (s64 n = 0; n < 2; n++) {
        const char *dll_name = dll_names[n];
        String def = string_printf(&a, STR_FMT "\\%s.def", STR_ARG(dir), dll_name);
        CHECK(os_write_file(def, import_definition(&a, string_printf(&a, "%s.dll", dll_name), exports)));
        String made = string_printf(&a, STR_FMT "\\%s.lib", STR_ARG(dir), dll_name);
        array_add(&argv, lld_link);
        array_add(&argv, str("/lib"));
        array_add(&argv, str("/nologo"));
        array_add(&argv, str("/machine:x64"));
        array_add(&argv, string_printf(&a, "/def:" STR_FMT, STR_ARG(def)));
        array_add(&argv, string_printf(&a, "/out:" STR_FMT, STR_ARG(made)));
        CHECK(os_run(&a, argv, &result));
        if (result.exit_code != 0) fprintf(stderr, "  " STR_FMT STR_FMT "\n", STR_ARG(result.out), STR_ARG(result.err));
        CHECK_EQ(result.exit_code, 0);
        String library = {};
        CHECK(os_read_file(&a, made, &library));
        CHECK(is_import_library(library));
        array_free(&argv);
    }

    String object_path = path_join(&a, dir, str("hello.obj"));
    String error = {};
    bool emitted = llvm_emit_object(lower_tokens(&a, HELLO), target_host(), object_path, false, &a, &error);
    if (!emitted) fprintf(stderr, "  " STR_FMT "\n", STR_ARG(error));
    CHECK(emitted);
    String archive = path_join(&a, dir, str("hello.lib"));
    array_add(&argv, lld_link);
    array_add(&argv, str("/lib"));
    array_add(&argv, str("/nologo"));
    array_add(&argv, string_printf(&a, "/out:" STR_FMT, STR_ARG(archive)));
    array_add(&argv, object_path);
    CHECK(os_run(&a, argv, &result));
    CHECK_EQ(result.exit_code, 0);
    String static_library = {};
    CHECK(os_read_file(&a, archive, &static_library));
    CHECK(static_library.count > 8);
    CHECK(!is_import_library(static_library));
    array_free(&argv);
    array_free(&exports);
#endif
    arena_free(&a);
}

TEST(elf_soname_reads) {
    Arena a = arena_make();
    String soname = {};
    bool named = false;
    CHECK(elf_soname(&a, make_test_elf(&a, "libgreet.so.3"), &soname, &named));
    CHECK_STR(soname, "libgreet.so.3");
    CHECK(named);
    soname = str("left over");
    CHECK(elf_soname(&a, make_test_elf(&a, nullptr), &soname, &named));
    CHECK_STR(soname, "");
    CHECK(!named);
    // An empty SONAME is one, told from none.
    CHECK(elf_soname(&a, make_test_elf(&a, ""), &soname, &named));
    CHECK_STR(soname, "");
    CHECK(named);

    // Not little-endian ELF64: a linker script, nothing, a 32-bit ELF, a
    // big-endian one.
    CHECK(!elf_soname(&a, str("/* GNU ld script */\nGROUP ( libm.so.6 )\n"), &soname, &named));
    CHECK(!elf_soname(&a, {}, &soname, &named));
    String elf32 = string_copy(&a, make_test_elf(&a, "libgreet.so.3"));
    ((u8 *)elf32.data)[4] = 1;
    CHECK(!elf_soname(&a, elf32, &soname, &named));
    String big_endian = string_copy(&a, make_test_elf(&a, "libgreet.so.3"));
    ((u8 *)big_endian.data)[5] = 2;
    CHECK(!elf_soname(&a, big_endian, &soname, &named));

    // Program headers 40 bytes apart (e_phentsize), fewer than ELF64's 56:
    // no SONAME is read through them, though each holds the fields read.
    String narrow = string_copy(&a, make_test_elf(&a, "libgreet.so.3"));
    u8 *headers = (u8 *)narrow.data;
    put_le(headers + 54, 40, 2);
    for (int i = 1; i < 3; i++) memmove(headers + 64 + 40 * i, headers + 64 + 56 * i, 40);
    soname = str("left over");
    CHECK(elf_soname(&a, narrow, &soname, &named));
    CHECK_STR(soname, "");
    CHECK(!named);

    // Damaged past the header: DT_SONAME past the string table's end, and
    // a PT_DYNAMIC past the file's. ELF still, with no SONAME to give.
    String distant = string_copy(&a, make_test_elf(&a, "libgreet.so.3"));
    put_le((u8 *)distant.data + 0x118, 0x1000, 8);
    CHECK(elf_soname(&a, distant, &soname, &named));
    CHECK_STR(soname, "");
    CHECK(!named);
    String cut = string_slice(make_test_elf(&a, "libgreet.so.3"), 0, 0x108);
    CHECK(elf_soname(&a, cut, &soname, &named));
    CHECK_STR(soname, "");
    CHECK(!named);
    arena_free(&a);
}

// The headers of a Windows program that takes `size` bytes of memory.
static String make_test_pe_program(Arena *a, u32 size) {
    u8 *b = arena_new_array<u8>(a, 0x200);
    memcpy(b, "MZ", 2);
    put_le(b + 0x3C, 0x80, 4);  // where the PE header is
    memcpy(b + 0x80, "PE", 2);
    put_le(b + 0x80 + 80, size, 4);
    return {b, 0x200};
}

// The headers of a macOS program that takes `size` bytes of memory: the
// segments of one ld64.lld linked on a Mac, __PAGEZERO's 4 GiB first,
// __DATA as large as that takes, with another load command among them.
static String make_test_macho_program(Arena *a, u64 size) {
    const u64 start = (u64)1 << 32;
    const struct { const char *name; u64 address, size; } segments[] = {
        {"__PAGEZERO", 0, start},
        {"__TEXT", start, 0x30000},
        {"__DATA_CONST", start + 0x30000, 0x4000},
        {"", 0, 0},  // an LC_UUID
        {"__DATA", start + 0x34000, size - 0x34000 - 0x4750},
        {"__LINKEDIT", start + size - 0x4750, 0x4750},
    };
    u8 *b = arena_new_array<u8>(a, 32 + 5 * 72 + 24);
    put_le(b + 0, 0xFEEDFACF, 4);   // MH_MAGIC_64
    put_le(b + 4, 0x0100000C, 4);   // CPU_TYPE_ARM64
    put_le(b + 12, 2, 4);           // MH_EXECUTE
    put_le(b + 16, 6, 4);
    put_le(b + 20, 5 * 72 + 24, 4);  // sizeofcmds
    u8 *at = b + 32;
    for (const auto &segment : segments) {
        bool uuid = !*segment.name;
        put_le(at, uuid ? 0x1B : 0x19, 4);  // LC_UUID, LC_SEGMENT_64
        put_le(at + 4, uuid ? 24 : 72, 4);
        if (!uuid) {
            memcpy(at + 8, segment.name, strlen(segment.name));
            put_le(at + 24, segment.address, 8);
            put_le(at + 32, segment.size, 8);
        }
        at += uuid ? 24 : 72;
    }
    return {b, at - b};
}

TEST(program_image_size_of_a_windows_and_a_macos_program) {
    // What a program takes in memory, from its headers alone (spec 9.4). A
    // file that's neither, or whose headers are cut short, says nothing.
    Arena a = arena_make();
    CHECK_EQ(program_image_size(make_test_pe_program(&a, 0x77001000)), 0x77001000);
    CHECK_EQ(program_image_size(make_test_pe_program(&a, 0xfffff000)), 0xfffff000);
    CHECK_EQ(program_image_size(make_test_macho_program(&a, 0x78044750)), 0x78044750);  // the Mac's
    CHECK_EQ(program_image_size(make_test_macho_program(&a, 5000003584)), 5000003584);  // past 4 GiB
    String pe = make_test_pe_program(&a, 0x10000), macho = make_test_macho_program(&a, 0x40000);
    for (s64 n = 0; n < 0x80 + 84; n++) CHECK_EQ(program_image_size(string_slice(pe, 0, n)), 0);
    for (s64 n = 0; n < macho.count - 32; n++) CHECK_EQ(program_image_size(string_slice(macho, 0, n)), 0);
    memcpy((u8 *)pe.data + 0x80, "NE", 2);  // a 16-bit Windows program's
    CHECK_EQ(program_image_size(pe), 0);
    put_le((u8 *)macho.data + 36, 0, 4);  // a command of no size
    CHECK_EQ(program_image_size(macho), 0);
    CHECK_EQ(program_image_size(make_test_elf(&a, "libgreet.so.3")), 0);
    arena_free(&a);
}
