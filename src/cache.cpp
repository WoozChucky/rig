// cache.cpp: the cache of libraries' trees (see cache.h): where it is,
// where a tree is in it, installing a tree whole or not at all, and
// hashing one from the disk.

#include "cache.h"

#include "os.h"

// Whether `path` is absolute for `windows`' rules, by its text: on Windows
// a drive followed by a separator, "C:\x", or a network share's two
// separators, "\\server\share" (the \\?\ forms among them), but not "C:x",
// which is relative to that drive's current directory, nor "\x", relative
// to the current drive's root; on Linux one starting with '/'. A relative
// RIG_CACHE is refused, and any other variable that isn't absolute by
// these rules is taken as not set, as the XDG spec says of its own, so the
// cache never moves with the directory rig runs in.
static bool cache_path_is_absolute(String path, bool windows) {
    if (!windows) return path.count > 0 && path.data[0] == '/';
    if (starts_with_drive(path)) return path.count > 2 && is_separator(path.data[2], true);
    return path.count >= 2 && is_separator(path.data[0], true) && is_separator(path.data[1], true);
}

bool cache_directory_from(Arena *a, bool windows, String rig_cache, String local_app_data, String xdg_cache_home,
                          String home, String *directory, String *why) {
    // RIG_CACHE, set on purpose for rig alone, must be absolute: a relative
    // one would be another cache in each directory rig runs in, so a tree
    // rig fetch put in it from the project's top would be missing for a
    // build run from below it. It's refused, not passed over, as it's
    // there to be used.
    if (rig_cache.count) {
        if (!cache_path_is_absolute(rig_cache, windows)) {
            *why = str(windows ? "RIG_CACHE must be an absolute path, as in C:\\rig-cache"
                               : "RIG_CACHE must be an absolute path, as in /var/tmp/rig-cache");
            return false;
        }
        *directory = path_absolute(a, rig_cache, str(""), windows);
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
    if (HOST_IS_WINDOWS) {
        os_environment(a, str("LOCALAPPDATA"), &local_app_data);
    } else {
        os_environment(a, str("XDG_CACHE_HOME"), &xdg_cache_home);
        os_environment(a, str("HOME"), &home);
    }
    return cache_directory_from(a, HOST_IS_WINDOWS, rig_cache, local_app_data, xdg_cache_home, home, directory,
                                why);
}

String cache_tree_path(Arena *a, String cache, String checksum) {
    return path_join(a, cache, checksum);
}

void (*cache_install_after_write)(String partial) = nullptr;

// `relative`, a path with '/' between its names (an Archive_File's), below
// `directory`: joined as cache_tree_path joins, each '/' turned into the
// host's separator, so the paths messages name are as the host writes
// them.
static String cache_join(Arena *a, String directory, String relative) {
    String joined = cache_tree_path(a, directory, relative);
    if (HOST_IS_WINDOWS) {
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
        while (end > partial.count && !is_separator(path.data[end - 1], HOST_IS_WINDOWS)) end--;
        bool written = (end <= partial.count + 1 || os_make_directories(string_slice(path, 0, end - 1))) &&
                       os_write_file(path, files[i].data);
        if (!written) {
            *why = cache_cannot_write(a, path);
            return false;
        }
    }
    return true;
}

// The number this process gives its next temporary directory in a cache
// (cache_partial_name), counted up for each one it names.
static u64 cache_partials = 0;

// How old a temporary directory must be before a rig other than the one
// that made it removes it, in seconds: an hour. An install takes seconds,
// so one that old was left by a rig that was killed, and the cache only
// needs not to grow with them.
static const s64 CACHE_STALE_SECONDS = 60 * 60;

// The most of this machine's name a temporary directory's name holds, in
// bytes: a DNS label's most, 63.
static const s64 CACHE_HOST_MAX = 63;

// This machine's name (os_host_name) as a temporary directory's name holds
// it: ASCII letters in lower case, digits, '-' and '.', any other byte
// made '_', at most CACHE_HOST_MAX bytes; empty when the system gives
// none.
static String cache_host(Arena *a) {
    String name = os_host_name(a);
    s64 count = name.count < CACHE_HOST_MAX ? name.count : CACHE_HOST_MAX;
    u8 *out = arena_new_array<u8>(a, count ? count : 1);
    for (s64 i = 0; i < count; i++) {
        u8 c = name.data[i];
        if (c >= 'A' && c <= 'Z') c = (u8)(c - 'A' + 'a');
        bool kept = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
        out[i] = kept ? c : (u8)'_';
    }
    return String{out, count};
}

// A name for a temporary directory of this process's, for the tree with
// `checksum`: CHECKSUM.partial-HOST-PID-N, HOST this machine's name
// (cache_host), PID this process's id, N the next number; at most about
// 190 bytes. Longer than the tree's own name, CHECKSUM, so any path below
// it is longer than the same path below the tree: a tree too deep for the
// host to write or read fails while it's written or hashed back, before
// it's renamed, never after.
static String cache_partial_name(Arena *a, String checksum) {
    return string_printf(a, STR_FMT ".partial-" STR_FMT "-%llu-%llu", STR_ARG(checksum), STR_ARG(cache_host(a)),
                         (unsigned long long)os_process_id(), (unsigned long long)cache_partials++);
}

// Whether `c` is an ASCII digit.
static bool cache_digit(u8 c) {
    return c >= '0' && c <= '9';
}

// The machine and the process in `name` when it's a temporary directory's,
// sha256-HEX.partial-HOST-PID-N (cache_partial_name); false for any other
// name. HOST is all between ".partial-" and the '-' before PID, so a '-'
// in it is its own; it may be empty. A PID of more than 19 digits, past
// what a u64 holds, is no partial's.
static bool cache_partial_owner(String name, String *host, u64 *pid) {
    String start = str(".partial-");
    s64 at = 7 + 64;
    if (name.count <= at + start.count || memcmp(name.data, "sha256-", 7) != 0) return false;
    if (!string_eq(string_slice(name, at, start.count), start)) return false;
    at += start.count;
    // N, from the end, then PID before it.
    s64 end = name.count;
    while (end > at && cache_digit(name.data[end - 1])) end--;
    if (end == name.count || end == at || name.data[end - 1] != '-') return false;
    s64 pid_end = --end;
    while (end > at && cache_digit(name.data[end - 1])) end--;
    if (end == pid_end || pid_end - end > 19 || end == at || name.data[end - 1] != '-') return false;
    u64 id = 0;
    for (s64 i = end; i < pid_end; i++) id = id * 10 + (u64)(name.data[i] - '0');
    *host = string_slice(name, at, end - 1 - at);
    *pid = id;
    return true;
}

// Removes the temporary directories of `cache` that rigs killed while they
// installed left behind, so a cache doesn't grow with them: those more
// than CACHE_STALE_SECONDS old by their own time (os_file_age: when the
// directory was made, or last had a name added in it, which an install
// does only while it writes), and, of those of this machine's, only those
// whose process is gone (os_process_alive). The processes of another
// machine sharing the cache (a network file system) can't be seen from
// here, nor those of another PID namespace (another container sharing it,
// when it has this machine's name), so one of theirs is taken for left
// behind by its age alone. Each is first renamed to a name of this
// process's own, then removed: the rename is one step, so of two rigs
// removing it at once one gets it, and a rig that still had it (one whose
// install has taken more than an hour, unseen from here) finds it gone and
// fails as when its writing fails, storing nothing, never with a tree
// renamed into place while it's removed. One that can't be removed is
// left, under this process's name, for a later rig. Nothing here is a
// failure of the install.
static void cache_remove_stale(Arena *a, String cache) {
    Array<String> names = {};
    if (os_list_directory(a, cache, &names)) {
        String here = cache_host(a);
        u64 own = os_process_id();
        for (s64 i = 0; i < names.count; i++) {
            String host = {};
            u64 pid = 0;
            if (!cache_partial_owner(names[i], &host, &pid)) continue;
            bool this_machine = string_eq(host, here);
            if (this_machine && pid == own) continue;
            String path = cache_tree_path(a, cache, names[i]);
            s64 age = 0;
            if (!os_file_age(path, &age) || age < CACHE_STALE_SECONDS) continue;
            if (this_machine && os_process_alive(pid)) continue;
            String claimed = cache_tree_path(a, cache, cache_partial_name(a, string_slice(names[i], 0, 7 + 64)));
            if (os_rename_directory(path, claimed)) os_remove_tree(claimed);
        }
    }
    array_free(&names);
}

// Why the tree's name `target` can't be installed, when something other
// than a directory is there: the rename would never replace it.
static String cache_not_a_tree(Arena *a, String target, File_Kind kind) {
    if (kind == FILE_KIND_LINK) return string_printf(a, "'" STR_FMT "' in the cache is a link", STR_ARG(target));
    return string_printf(a, "'" STR_FMT "' in the cache isn't a directory", STR_ARG(target));
}

bool cache_install(Arena *a, String cache, String checksum, Array<Archive_File> files, String *why) {
    String target = cache_tree_path(a, cache, checksum);
    File_Kind kind = os_file_kind(target);
    if (kind == FILE_KIND_DIRECTORY) return true;
    if (kind != FILE_KIND_NONE) {
        *why = cache_not_a_tree(a, target, kind);
        return false;
    }
    if (!os_make_directories(cache)) {
        *why = cache_cannot_write(a, cache);
        return false;
    }
    cache_remove_stale(a, cache);

    // A temporary directory nothing else has, claimed by making it, which
    // fails when its name is taken: no two rigs ever share one. The
    // machine's name, the process's id and a count make names that are
    // seldom taken; one is when a killed rig left it under an id this
    // process has now, or when a rig on a machine of the same name, or in
    // another PID namespace (a container sharing the cache and this
    // machine's name), has the same id. A taken name is passed over, never
    // reused, as what's in it is unknown.
    String partial = {};
    for (;;) {
        partial = cache_tree_path(a, cache, cache_partial_name(a, checksum));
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
    if (ok) ok = tree_hash_directory(a, partial, {}, str("in the cache"), &written, why);
    if (ok && !string_eq(written, checksum)) {
        *why = string_printf(a, "what was written has the checksum " STR_FMT ", not " STR_FMT, STR_ARG(written),
                             STR_ARG(checksum));
        ok = false;
    }
    if (ok) {
        if (os_rename_directory(partial, target)) return true;
        // The rename's reason, before anything else asks the system.
        String failure = cache_cannot_write(a, target);
        kind = os_file_kind(target);
        if (kind != FILE_KIND_DIRECTORY) {
            *why = kind == FILE_KIND_NONE ? failure : cache_not_a_tree(a, target, kind);
            ok = false;
        }
    }
    // Failed, or another rig's tree is in place: this one's goes. Should it
    // not go, it's a temporary directory, which nothing reads, and which a
    // later rig removes once this one has ended (cache_remove_stale).
    os_remove_tree(partial);
    return ok;
}

// os_read_file_parts' `take` for a file being hashed: each part goes into
// the hash, and the reading goes on to the end.
static bool cache_hash_part(void *context, String part) {
    sha256_add((Sha256 *)context, part);
    return true;
}

// Adds the regular files below `directory` to *lines, each named by
// `prefix` (its path from the tree's top, '/' after each name, empty at the
// top) and its name, with its bytes' SHA-256, read a part at a time. An
// entry named `skip` at the top, of any kind, is left out
// (tree_hash_directory's), and `where` goes after the path of a link or of
// anything that isn't a file or a directory, never in `cannot read 'PATH'`
// (tree_hash_directory's too).
static bool cache_collect_files(Arena *a, String directory, String prefix, String skip, String where,
                                Array<Tree_Hash_Line> *lines, String *why) {
    Array<String> names = {};
    if (!os_list_directory(a, directory, &names)) {
        *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(directory),
                             STR_ARG(os_error_message(a)));
        array_free(&names);
        return false;
    }
    bool ok = true;
    // "in the cache" after a path, or nothing: "'PATH' in the cache is a
    // link", or "'PATH' is a link".
    String after = where.count ? string_printf(a, " " STR_FMT, STR_ARG(where)) : String{};
    for (s64 i = 0; ok && i < names.count; i++) {
        if (!prefix.count && skip.count && string_eq(names[i], skip)) continue;
        String path = cache_tree_path(a, directory, names[i]);
        String relative = string_printf(a, STR_FMT STR_FMT, STR_ARG(prefix), STR_ARG(names[i]));
        Tree_Hash_Line line = {relative, {}};
        Sha256 hash;
        switch (os_file_kind(path)) {
        case FILE_KIND_FILE:
            sha256_begin(&hash);
            ok = os_read_file_parts(path, cache_hash_part, &hash);
            if (ok) {
                sha256_end(&hash, line.digest);
                array_add(lines, line);
            } else {
                *why = string_printf(a, "cannot read '" STR_FMT "': " STR_FMT, STR_ARG(path),
                                     STR_ARG(os_error_message(a)));
            }
            break;
        case FILE_KIND_DIRECTORY:
            ok = cache_collect_files(a, path, string_printf(a, STR_FMT "/", STR_ARG(relative)), skip, where, lines,
                                     why);
            break;
        case FILE_KIND_LINK:
            *why = string_printf(a, "'" STR_FMT "'" STR_FMT " is a link", STR_ARG(path), STR_ARG(after));
            ok = false;
            break;
        case FILE_KIND_OTHER:
            *why = string_printf(a, "'" STR_FMT "'" STR_FMT " isn't a file or a directory", STR_ARG(path),
                                 STR_ARG(after));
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

// Each file is hashed as it's read, a part at a time (os_read_file_parts),
// so what's held is one part and each file's digest, never a file's bytes:
// a tree is hashed back while the archive it came from, up to 1 GiB, is
// still held, and holding the tree too would take that twice. The paths
// are in an arena of the call's own, freed once they're hashed.
bool tree_hash_directory(Arena *a, String directory, String skip, String where, String *checksum, String *why) {
    Arena scratch = arena_make();
    Array<Tree_Hash_Line> lines = {};
    String reason = {};
    bool ok = cache_collect_files(&scratch, directory, str(""), skip, where, &lines, &reason);
    if (ok) {
        *checksum = string_copy(a, tree_hash_lines(&scratch, lines));
    } else {
        *why = string_copy(a, reason);
    }
    array_free(&lines);
    arena_free(&scratch);
    return ok;
}
