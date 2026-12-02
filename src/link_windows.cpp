// link_windows.cpp: link_executable on Windows, with the lld-link.exe and
// Rig's runtime beside rig.exe (see link.h). Nothing of Visual Studio's or
// of the Windows SDK's is read: build.bat puts everything a link needs
// beside rig.exe, and the installers copy it there too. A DLL the program
// links is linked through an import library Rig makes of it here.

#include "library.h"
#include "link.h"

// The import library of the DLL at `dll`, the program's library number
// `index` on the link line, in *library: K-STEM.lib in the directory
// `imports`, K being `index` and STEM the DLL's name without .dll, made by
// `lld_link` /lib from K-STEM.def beside it, the module-definition text of
// the names the DLL exports (dll_exports, import_definition), so the
// program imports the DLL by its own name, which is what it's copied next
// to the program as. A .def whose text is the one on disk, with its .lib
// there, isn't made again: a rebuild doesn't run lld-link /lib for each
// system DLL. The .lib is removed before lld-link runs, so one it failed
// to make is never taken for a good one next time. False with `error` set:
// rig's own error, as "rig: error: ...", when the DLL can't be read or
// isn't one ("rig: error: 'PATH' isn't a 64-bit Windows DLL", "rig: error:
// 'PATH' is a DLL whose export table is damaged": dll_exports) or a file
// can't be removed or written, or else lld-link's own output.
//
// The DLL is read whole into an arena of its own, freed once the .def text
// is made in `a`, so a large DLL's bytes aren't kept through the link.
static bool make_import_library(Arena *a, String lld_link, String dll, s64 index, String imports, String *library,
                                String *error) {
    Arena scratch = arena_make();
    String bytes = {};
    if (!os_read_file(&scratch, dll, &bytes)) {
        *error = string_printf(a, "rig: error: cannot read '" STR_FMT "': " STR_FMT, STR_ARG(dll),
                               STR_ARG(os_error_message(a)));
        arena_free(&scratch);
        return false;
    }
    Array<Dll_Export> exports = {};
    String why = {};
    if (!dll_exports(&scratch, bytes, &exports, &why)) {
        *error = string_printf(a, "rig: error: '" STR_FMT "' " STR_FMT, STR_ARG(dll), STR_ARG(why));
        array_free(&exports);
        arena_free(&scratch);
        return false;
    }
    s64 start = dll.count;
    while (start > 0 && dll.data[start - 1] != '\\' && dll.data[start - 1] != '/') start--;
    String name = string_slice(dll, start, dll.count - start);
    String stem = name.count > 4 ? string_slice(name, 0, name.count - 4) : name;
    String text = import_definition(a, name, exports);
    array_free(&exports);
    arena_free(&scratch);

    String base = path_join(a, imports, string_printf(a, "%lld-" STR_FMT, (long long)index, STR_ARG(stem)));
    String definition = string_printf(a, STR_FMT ".def", STR_ARG(base));
    *library = string_printf(a, STR_FMT ".lib", STR_ARG(base));
    String old = {};
    if (os_read_file(a, definition, &old) && string_eq(old, text) && os_is_file(*library)) return true;
    if (!os_remove_tree(*library)) {
        *error = string_printf(a, "rig: error: cannot remove '" STR_FMT "': " STR_FMT, STR_ARG(*library),
                               STR_ARG(os_error_message(a)));
        return false;
    }
    if (!os_write_file(definition, text)) {
        *error = string_printf(a, "rig: error: cannot write '" STR_FMT "': " STR_FMT, STR_ARG(definition),
                               STR_ARG(os_error_message(a)));
        return false;
    }
    Array<String> argv = {};
    array_add(&argv, lld_link);
    array_add(&argv, str("/lib"));
    array_add(&argv, str("/nologo"));
    array_add(&argv, str("/machine:x64"));
    array_add(&argv, string_printf(a, "/def:" STR_FMT, STR_ARG(definition)));
    array_add(&argv, string_printf(a, "/out:" STR_FMT, STR_ARG(*library)));
    bool ok = run_linker(a, argv, error);
    array_free(&argv);
    return ok;
}

bool link_executable(Arena *a, Target t, Array<String> objects, Array<Link_Library> libraries, String objects_dir,
                     String output, String *error) {
    RIG_ASSERT(t == TARGET_WINDOWS_X64);  // no cross-linking yet
    Array<String> files = windows_rig_files(a, os_executable_directory(a));
    if (!check_rig_files(a, files, "build.bat", error)) {
        array_free(&files);
        return false;
    }
    // The libraries as they go on the line: each dynamic one's import
    // library in its DLL's place.
    Array<Link_Library> linked = {};
    String imports = path_join(a, objects_dir, str("imports"));
    bool ok = true;
    for (s64 i = 0; i < libraries.count && ok; i++) {
        Link_Library l = libraries[i];
        if (l.dynamic) {
            if (!os_make_directory(imports)) {
                *error = string_printf(a, "rig: error: cannot create '" STR_FMT "': " STR_FMT, STR_ARG(imports),
                                       STR_ARG(os_error_message(a)));
                ok = false;
                break;
            }
            ok = make_import_library(a, files[0], l.file, i, imports, &l.file, error);
        }
        array_add(&linked, l);
    }
    if (ok) {
        Array<String> argv = link_command_windows(a, files, objects, linked, output);
        ok = run_linker(a, argv, error);
        array_free(&argv);
    }
    array_free(&linked);
    array_free(&files);
    return ok;
}
