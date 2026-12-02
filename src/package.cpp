// package.cpp: the commands that fetch a project's libraries (see
// package.h): where a file:// URL's archive is, fetching a library's files,
// and rig fetch.

#include "package.h"

#include "cache.h"
#include "load.h"
#include "os.h"

// The value of hex digit `c`, of either case; -1 when it isn't one.
static int hex_digit_value(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool starts_with_text(String s, const char *prefix) {
    String p = str(prefix);
    return s.count >= p.count && string_eq(string_slice(s, 0, p.count), p);
}

bool file_url_archive(Arena *a, String project_directory, String url, String tag, String *archive, String *why) {
    String shown = load_shown_name(a, url);
    if (!starts_with_text(url, "file://")) {
        *why = string_printf(a, "'" STR_FMT "' isn't a file:// URL", STR_ARG(shown));
        return false;
    }
    // The directory, its escapes decoded: never longer than the URL's
    // rest, as an escape's three bytes become one.
    String rest = string_slice(url, 7, url.count - 7);
    u8 *directory = arena_new_array<u8>(a, rest.count + 1);
    s64 count = 0;
    for (s64 i = 0; i < rest.count; i++) {
        u8 c = rest.data[i];
        if (c == '%') {
            int high = i + 2 < rest.count ? hex_digit_value(rest.data[i + 1]) : -1;
            int low = i + 2 < rest.count ? hex_digit_value(rest.data[i + 2]) : -1;
            if (high < 0 || low < 0) {
                *why = string_printf(a, "'" STR_FMT "' has a bad escape", STR_ARG(shown));
                return false;
            }
            c = (u8)(high * 16 + low);
            i += 2;
        }
        // The system reads a path up to its first zero byte, so one would
        // name another file than the URL does.
        if (c == 0) {
            *why = string_printf(a, "'" STR_FMT "' holds a zero byte, which no path can", STR_ARG(shown));
            return false;
        }
        directory[count++] = c;
    }
    // Nothing would be the project's own directory, or with the tag's '/'
    // the root: neither is a place anyone means. Nor is a directory of
    // separators alone, which is the root too, and on Windows, written
    // "//TAG.tar.gz", a share on a server the tag names, reached over the
    // network.
    s64 separators = 0;
    while (separators < count && is_separator(directory[separators], HOST_IS_WINDOWS)) separators++;
    if (separators == count) {
        *why = string_printf(a, "'" STR_FMT "' names no directory", STR_ARG(shown));
        return false;
    }
    String path = {directory, count};
    // file:///C:/m: the '/' that file:/// puts before an absolute path is
    // no part of a Windows one, which starts with its drive.
    if (HOST_IS_WINDOWS && count >= 3 && is_separator(directory[0], true) &&
        starts_with_drive(string_slice(path, 1, count - 1))) {
        path = string_slice(path, 1, count - 1);
    }
    String file = string_printf(a, STR_FMT "/" STR_FMT ".tar.gz", STR_ARG(path), STR_ARG(tag));
    *archive = path_absolute(a, project_directory, file, HOST_IS_WINDOWS);
    return true;
}

bool fetch_files(Arena *a, String project_directory, String url, String tag, Array<Archive_File> *files,
                 String *source, String *why) {
    *source = {};
    // #254 fetches these; until then they're read and kept, never fetched.
    if (starts_with_text(url, "https://")) {
        *why = string_printf(a, " is at " STR_FMT "; rig can't fetch https:// URLs yet, only file:// ones",
                             STR_ARG(load_shown_name(a, url)));
        return false;
    }
    String archive = {}, reason = {};
    if (!file_url_archive(a, project_directory, url, tag, &archive, &reason)) {
        *why = string_printf(a, ": " STR_FMT, STR_ARG(reason));
        return false;
    }
    String bytes = {};
    if (!os_read_file(a, archive, &bytes)) {
        *why = string_printf(a, ": cannot read '" STR_FMT "': " STR_FMT, STR_ARG(archive),
                             STR_ARG(os_error_message(a)));
        return false;
    }
    *source = archive;
    return archive_files(a, bytes, files, why);
}

// "rig: error: " and the message, on stderr: the form of every error a
// command says on its own, with no file and line of a program's.
static void package_error(String message) {
    fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(message));
}

// A line of what a command did, on stdout, flushed at once, so it comes
// before the errors that follow it when both streams are one pipe or one
// terminal.
static void package_said(const char *verb, const Lock_Dependency *dependency) {
    printf("%s " STR_FMT " " STR_FMT "\n", verb, STR_ARG(dependency->name), STR_ARG(dependency->tag));
    fflush(stdout);
}

// rig fetch's work for one dependency line (command_fetch): verifies its
// tree when the cache holds it (with --verify), else fetches, checks and
// installs it, saying what it did or why it couldn't. False when it failed.
// Everything is in `a`, which the caller frees once the line is done.
static bool fetch_dependency(Arena *a, String project_directory, String cache, const Lock_Dependency *dependency,
                             bool verify) {
    // How the messages name the library: by its name and tag, as the lock
    // and a build's message name it. Both are a lock's checked words, so
    // they need no showing.
    String shown = string_printf(a, "'" STR_FMT "' (" STR_FMT ")", STR_ARG(dependency->name),
                                 STR_ARG(dependency->tag));
    String tree = cache_tree_path(a, cache, dependency->checksum);
    String why = {};

    // A tree is trusted by its name (cache.h), so one that's there is the
    // library already: fetching it again would change nothing. Only
    // --verify looks inside.
    if (os_file_kind(tree) == FILE_KIND_DIRECTORY) {
        if (!verify) return true;
        String checksum = {};
        if (!tree_hash_directory(a, tree, &checksum, &why)) {
            package_error(string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(shown), STR_ARG(why)));
            return false;
        }
        if (!string_eq(checksum, dependency->checksum)) {
            package_error(string_printf(a,
                                        STR_FMT " has changed in the cache, at " STR_FMT ": its files' checksum is "
                                                STR_FMT "; delete it and run rig fetch",
                                        STR_ARG(shown), STR_ARG(tree), STR_ARG(checksum)));
            return false;
        }
        package_said("verified", dependency);
        return true;
    }

    Array<Archive_File> files = {};
    String source = {};
    bool ok = fetch_files(a, project_directory, dependency->url, dependency->tag, &files, &source, &why);
    if (!ok) {
        if (source.count) {
            package_error(string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(source), STR_ARG(why)));
        } else {
            package_error(string_printf(a, STR_FMT STR_FMT, STR_ARG(shown), STR_ARG(why)));
        }
    }
    // The files are checked against the lock before anything is written:
    // a tree whose checksum isn't the lock's never reaches the cache, so
    // nothing is stored under a name its files don't have.
    if (ok) {
        String checksum = tree_hash(a, files);
        if (!string_eq(checksum, dependency->checksum)) {
            package_error(string_printf(a,
                                        STR_FMT " from " STR_FMT " has the checksum " STR_FMT
                                                ", but rig.lock says " STR_FMT "; nothing was stored",
                                        STR_ARG(shown), STR_ARG(load_shown_name(a, dependency->url)),
                                        STR_ARG(checksum), STR_ARG(dependency->checksum)));
            ok = false;
        }
    }
    if (ok && !cache_install(a, cache, dependency->checksum, files, &why)) {
        package_error(string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(shown), STR_ARG(why)));
        ok = false;
    }
    if (ok) package_said("fetched", dependency);
    array_free(&files);
    return ok;
}

int command_fetch(Arena *a, Array<String> words, void (*print_usage)()) {
    bool verify = false;
    for (s64 i = 0; i < words.count; i++) {
        if (string_eq(words[i], str("--verify")) && !verify) {
            verify = true;
            continue;
        }
        print_usage();
        return 2;
    }

    Project project = {};
    String why = {};
    if (!project_find_in(a, str("."), &project, &why)) {
        package_error(why);
        return 1;
    }
    if (!project.lock_path.count) {
        package_error(string_printf(a, "there's no rig.lock in '" STR_FMT "' or above it; rig get makes one",
                                    STR_ARG(project.directory)));
        return 1;
    }
    // A lock with nothing to fetch needs no cache, as a build of it doesn't.
    if (!project.dependencies.count) return 0;
    String cache = {};
    if (!cache_directory(a, &cache, &why)) {
        package_error(why);
        return 1;
    }

    // Each line's archive, files and checks in an arena of its own, freed
    // once the line is done, so a lock of many libraries holds one's bytes
    // at a time, not all of theirs.
    int status = 0;
    for (s64 i = 0; i < project.dependencies.count; i++) {
        Arena scratch = arena_make();
        if (!fetch_dependency(&scratch, project.directory, cache, &project.dependencies[i], verify)) status = 1;
        arena_free(&scratch);
    }
    return status;
}
