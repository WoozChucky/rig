// bindings_clang.cpp: libclang, clang's C API, which rig bindings reads C
// headers with (spec 10.10): where it is, beside rig, and its table of
// functions, loaded at run time (bindings.h).

#include "bindings.h"
#include "os.h"

String libclang_path(Arena *a) {
    return path_join(a, os_executable_directory(a), str(LIBCLANG_FILE));
}

String clang_resource_dir(Arena *a) {
    return path_join(a, os_executable_directory(a), str("clang"));
}

bool clang_api_load(Arena *a, String path, Clang_Api *api, String *error) {
    *api = {};
    void *library = nullptr;
    String reason = {};
    if (!os_load_library(a, path, &library, &reason)) {
        const char *script = HOST_IS_WINDOWS ? "build.bat" : "build.sh";
        *error = string_printf(a,
                               "rig bindings needs libclang, and " STR_FMT " can't be loaded: " STR_FMT
                               "; rebuild Rig with %s, which puts it beside rig, or install Rig again",
                               STR_ARG(path), STR_ARG(reason), script);
        return false;
    }
    // Each function by its name, into the field of that name, typed as the
    // field is: os_library_function gives a void *, which only a cast makes
    // the function's pointer. The first one missing stops the loading; the
    // library stays loaded, as os_load_library's always do, unused.
#define CLANG_LOAD(f)                                                                                         \
    api->f = (decltype(api->f))os_library_function(library, str(#f));                                       \
    if (!api->f) {                                                                                            \
        *api = {};                                                                                            \
        *error = string_printf(a, STR_FMT " isn't the libclang %d rig bindings needs: it has no " #f,         \
                               STR_ARG(path), LLVM_VERSION_MAJOR);                                            \
        return false;                                                                                         \
    }
    CLANG_FUNCTIONS(CLANG_LOAD)
#undef CLANG_LOAD
    return true;
}
