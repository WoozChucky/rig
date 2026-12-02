// cache.cpp: the cache of libraries' trees (see cache.h): where it is,
// where a tree is in it, installing a tree whole or not at all, and
// hashing one from the disk.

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

void (*cache_install_after_write)(String partial) = nullptr;

// `relative`, a path with '/' between its names (an Archive_File's), below
// `directory`: joined as cache_tree_path joins, each '/' then the host's
// separator, so the paths messages name are as the host writes them.
static String cache_join(Arena *a, String directory, String relative) {
    String joined = cache_tree_path(a, directory, relative);
    if (CACHE_HOST_IS_WINDOWS) {
        u8 *bytes = (u8 *)joined.data;  // string_printf's, in the arena, so ours to change
        for (s64 i = joined.count - relative.count; i < joined.count; i++) {
            if (bytes[i] == '/') bytes[i] = '\\';
        }
    }
    return joined;
}

// "cannot write 'PATH': MESSAGE", with the last os_ function's reason.
static String cache_cannot_write(Arena *a, String path) {
    return string_printf(a, "cannot write '" STR_FMT "': " STR_FMT, STR_ARG(path), STR_ARG(os_error_message(a)));
}

// Writes `files` into the directory `partial`, which is there and empty,
// making the directories each needs. False with *why at the first that
// can't be written.
static bool cache_write_files(Arena *a, String partial, Array<Archive_File> files, String *why) {
    for (s64 i = 0; i < files.count; i++) {
        String path = cache_join(a, partial, files[i].path);
        // Its directory, when it's below `partial`: the path up to its last
        // separator, which is past partial's own.
        s64 end = path.count;
        while (end > partial.count && !is_separator(path.data[end - 1], CACHE_HOST_IS_WINDOWS)) end--;
        bool written = (end <= partial.count + 1 || os_make_directories(string_slice(path, 0, end - 1))) &&
                       os_write_file(path, files[i].data);
        if (!written) {
            *why = cache_cannot_write(a, path);
            return false;
        }
    }
    return true;
}

bool cache_install(Arena *a, String cache, String checksum, Array<Archive_File> files, String *why) {
    String target = cache_tree_path(a, cache, checksum);
    if (os_file_kind(target) == FILE_KIND_DIRECTORY) return true;
    if (!os_make_directories(cache)) {
        *why = cache_cannot_write(a, cache);
        return false;
    }

    // A temporary directory nothing else has, claimed by making it, which
    // fails when its name is taken: no two rigs ever share one. The
    // process's id and a count make names that are seldom taken; one is
    // when a killed rig left it under an id this process has now, or when
    // a rig in another PID namespace (a container sharing the cache) has
    // the same id. A taken name is passed over, never reused, as what's in
    // it is unknown.
    static u64 installs = 0;
    String partial = {};
    for (;;) {
        String name = string_printf(a, ".partial-%llu-%llu", (unsigned long long)os_process_id(),
                                    (unsigned long long)installs++);
        partial = cache_tree_path(a, cache, name);
        bool taken = false;
        if (os_make_new_directory(partial, &taken)) break;
        if (!taken) {
            *why = cache_cannot_write(a, partial);
            return false;
        }
    }

    bool ok = cache_write_files(a, partial, files, why);
    if (ok && cache_install_after_write) cache_install_after_write(partial);
    String written = {};
    if (ok) ok = tree_hash_directory(a, partial, &written, why);
    if (ok && !string_eq(written, checksum)) {
        *why = string_printf(a, "what was written has the checksum " STR_FMT ", not " STR_FMT, STR_ARG(written),
                             STR_ARG(checksum));
        ok = false;
    }
    if (ok) {
        if (os_rename_directory(partial, target)) return true;
        // The rename's reason, before anything else asks the system.
        String failure = cache_cannot_write(a, target);
        if (os_file_kind(target) != FILE_KIND_DIRECTORY) {
            *why = failure;
            ok = false;
        }
    }
    // Failed, or another rig's tree is in place: this one's goes. Should it
    // not go, it's a .partial-* directory, which nothing reads.
    os_remove_tree(partial);
    return ok;
}

// Adds the regular files below `directory` to *files, each named by
// `prefix` (its path from the tree's top, '/' after each name, empty at the
// top) and its name.
static bool cache_collect_files(Arena *a, String directory, String prefix, Array<Archive_File> *files,
                                String *why) {
    Array<String> names = {};
    if (!os_list_directory(a, directory, &names)) {
        *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(directory),
                             STR_ARG(os_error_message(a)));
        array_free(&names);
        return false;
    }
    bool ok = true;
    for (s64 i = 0; ok && i < names.count; i++) {
        String path = cache_tree_path(a, directory, names[i]);
        String relative = string_printf(a, STR_FMT STR_FMT, STR_ARG(prefix), STR_ARG(names[i]));
        Archive_File file = {relative, {}};
        switch (os_file_kind(path)) {
        case FILE_KIND_FILE:
            ok = os_read_file(a, path, &file.data);
            if (ok) {
                array_add(files, file);
            } else {
                *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(path),
                                     STR_ARG(os_error_message(a)));
            }
            break;
        case FILE_KIND_DIRECTORY:
            ok = cache_collect_files(a, path, string_printf(a, STR_FMT "/", STR_ARG(relative)), files, why);
            break;
        case FILE_KIND_LINK:
            *why = string_printf(a, "'" STR_FMT "' in the cache is a link", STR_ARG(path));
            ok = false;
            break;
        case FILE_KIND_OTHER:
            *why = string_printf(a, "'" STR_FMT "' in the cache isn't a file or a directory", STR_ARG(path));
            ok = false;
            break;
        case FILE_KIND_NONE:  // listed, then gone, or not to be looked at
            *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(path),
                                 STR_ARG(os_error_message(a)));
            ok = false;
            break;
        }
    }
    array_free(&names);
    return ok;
}

// The files' bytes are read into an arena of the call's own, freed once
// they're hashed, so a tree's bytes (up to what an archive may unpack to,
// 1 GiB) are held only while it's hashed, not for as long as `a` lives.
bool tree_hash_directory(Arena *a, String directory, String *checksum, String *why) {
    Arena scratch = arena_make();
    Array<Archive_File> files = {};
    String reason = {};
    bool ok = cache_collect_files(&scratch, directory, str(""), &files, &reason);
    if (ok) {
        *checksum = string_copy(a, tree_hash(&scratch, files));
    } else {
        *why = string_copy(a, reason);
    }
    array_free(&files);
    arena_free(&scratch);
    return ok;
}
