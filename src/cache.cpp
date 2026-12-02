// cache.cpp: the cache of libraries' trees (see cache.h): where it is, and
// where a tree is in it.

#include "cache.h"

#include "os.h"

// The host the paths are for, as load.cpp has it (it comes after this file
// in the unity build, so its HOST_IS_WINDOWS isn't declared yet here).
#ifdef _WIN32
static const bool CACHE_HOST_IS_WINDOWS = true;
#else
static const bool CACHE_HOST_IS_WINDOWS = false;
#endif

// Whether `path` is absolute for `windows`' rules, by its text: on Windows
// a drive followed by a separator, "C:\x", or a network share's two
// separators, "\\server\share" (the \\?\ forms among them), but not "C:x",
// which is relative to that drive's current directory, nor "\x", relative
// to the current drive's root; on Linux one starting with '/'. An
// environment variable that isn't absolute by these rules is taken as not
// set, as the XDG spec says of its own, so the cache never moves with the
// directory rig runs in.
static bool cache_path_is_absolute(String path, bool windows) {
    if (!windows) return path.count > 0 && path.data[0] == '/';
    if (starts_with_drive(path)) return path.count > 2 && is_separator(path.data[2], true);
    return path.count >= 2 && is_separator(path.data[0], true) && is_separator(path.data[1], true);
}

bool cache_directory_from(Arena *a, bool windows, String current_directory, String rig_cache, String local_app_data,
                          String xdg_cache_home, String home, String *directory, String *why) {
    // RIG_CACHE, even relative: it's set on purpose, for rig alone, so
    // from where rig runs is what it means.
    if (rig_cache.count) {
        *directory = path_absolute(a, current_directory, rig_cache, windows);
        return true;
    }
    if (windows) {
        if (cache_path_is_absolute(local_app_data, true)) {
            *directory = path_absolute(a, local_app_data, str("rig\\cache"), true);
            return true;
        }
        *why = str("there's no cache directory: RIG_CACHE and LOCALAPPDATA aren't set");
        return false;
    }
    if (cache_path_is_absolute(xdg_cache_home, false)) {
        *directory = path_absolute(a, xdg_cache_home, str("rig"), false);
        return true;
    }
    if (cache_path_is_absolute(home, false)) {
        *directory = path_absolute(a, home, str(".cache/rig"), false);
        return true;
    }
    *why = str("there's no cache directory: RIG_CACHE, XDG_CACHE_HOME and HOME aren't set");
    return false;
}

bool cache_directory(Arena *a, String *directory, String *why) {
    // A variable that isn't set reads as empty, which the rules take for
    // not set: the same, for a cache, as one set to "".
    String rig_cache = {}, local_app_data = {}, xdg_cache_home = {}, home = {};
    os_environment(a, str("RIG_CACHE"), &rig_cache);
    if (CACHE_HOST_IS_WINDOWS) {
        os_environment(a, str("LOCALAPPDATA"), &local_app_data);
    } else {
        os_environment(a, str("XDG_CACHE_HOME"), &xdg_cache_home);
        os_environment(a, str("HOME"), &home);
    }
    return cache_directory_from(a, CACHE_HOST_IS_WINDOWS, os_current_directory(a), rig_cache, local_app_data,
                                xdg_cache_home, home, directory, why);
}

String cache_tree_path(Arena *a, String cache, String checksum) {
    // A cache at a root ends in its separator already ("C:\", "/"), which
    // isn't doubled.
    char separator = CACHE_HOST_IS_WINDOWS ? '\\' : '/';
    bool ends_in_one = cache.count > 0 && is_separator(cache.data[cache.count - 1], CACHE_HOST_IS_WINDOWS);
    if (ends_in_one) return string_printf(a, STR_FMT STR_FMT, STR_ARG(cache), STR_ARG(checksum));
    return string_printf(a, STR_FMT "%c" STR_FMT, STR_ARG(cache), separator, STR_ARG(checksum));
}
